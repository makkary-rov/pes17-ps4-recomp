// SPDX-License-Identifier: GPL-2.0-or-later
/* Sidest loader: scan the Sidest folder and present game archives with replacement files.
 * Layout and rules: Sidest/README.md. Design: docs/sidest-design.md.
 * Milestone 1 replaces files that already exist in an archive. Adding new entries needs a larger
 * table of contents and is reported as "not applied". */
#define _GNU_SOURCE
#include "runtime.h"
#include "runtime_sidest.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <dirent.h>
#include <unistd.h>
#include <sys/stat.h>
#ifdef _WIN32
typedef struct _stat64 HostStat;
#define host_stat _stat64
#define host_fstat _fstat64
#else
typedef struct stat HostStat;
#define host_stat stat
#define host_fstat fstat
#endif
#ifndef O_BINARY
#define O_BINARY 0
#endif

#define ALIGN 0x800
#define MAX_COLUMNS 64

typedef struct { char *key, *host; int64_t size; int rank; int matched, served; } Override;
typedef struct { char *category, *name, *path; int rank; } Mod;
static Override *overrides;
static size_t override_total;
/* archive size cache (see sidest_archive_size) */
static struct { char path[512]; int64_t size; } cache[64];
static size_t used;
static volatile int busy;

static int lower(int c) { return c>='A' && c<='Z' ? c+32 : c; }
static int ci_cmp(const char *a,const char *b) {
    for (;*a && *b;++a,++b) { int d=lower((unsigned char)*a)-lower((unsigned char)*b); if (d) return d; }
    return lower((unsigned char)*a)-lower((unsigned char)*b);
}
static char *copy_string(const char *s) { size_t n=strlen(s)+1; char *p=malloc(n); if (p) memcpy(p,s,n); return p; }
static int64_t align_up(int64_t v) { return (v+ALIGN-1)/ALIGN*ALIGN; }

/* ---- scan ---------------------------------------------------------------------------------- */
static void free_overrides(void) {
    for (size_t i=0;i<override_total;++i) { free(overrides[i].key); free(overrides[i].host); }
    free(overrides); overrides=NULL; override_total=0;
}
static int is_dir(const char *path) { HostStat s; return !host_stat(path,&s) && S_ISDIR(s.st_mode); }
static int is_file(const char *path,int64_t *size) {
    HostStat s;
    if (host_stat(path,&s) || !S_ISREG(s.st_mode)) return 0;
    *size=(int64_t)s.st_size; return 1;
}
typedef struct { Override *items; size_t count, capacity; } Collect;
static int add_override(Collect *c,const char *relative,const char *host,int64_t size,int rank) {
    if (c->count==c->capacity) {
        size_t n=c->capacity ? c->capacity*2 : 256;
        Override *p=realloc(c->items,n*sizeof(*p)); if (!p) return -1;
        c->items=p; c->capacity=n;
    }
    char *key=copy_string(relative), *path=copy_string(host);
    if (!key || !path) { free(key); free(path); return -1; }
    for (char *p=key;*p;++p) { if (*p=='\\') *p='/'; *p=(char)lower((unsigned char)*p); }
    c->items[c->count++]=(Override){key,path,size,rank,0,0};
    return 0;
}
static int walk(Collect *c,const char *root,size_t root_len,const char *dir,int rank) {
    DIR *d=opendir(dir);
    if (!d) return 0;
    int result=0;
    for (struct dirent *e;!result && (e=readdir(d));) {
        if (!strcmp(e->d_name,".") || !strcmp(e->d_name,"..")) continue;
        char child[2048];
        if ((size_t)snprintf(child,sizeof(child),"%s/%s",dir,e->d_name)>=sizeof(child)) continue;
        int64_t size;
        if (is_dir(child)) result=walk(c,root,root_len,child,rank);
        else if (is_file(child,&size)) result=add_override(c,child+root_len+1,child,size,rank);
    }
    closedir(d);
    return result;
}
static int cmp_mod(const void *a,const void *b) {
    const Mod *x=a,*y=b;
    int d=ci_cmp(x->name,y->name);
    return d ? d : ci_cmp(x->category,y->category);
}
static int cmp_override(const void *a,const void *b) {
    const Override *x=a,*y=b;
    int d=strcmp(x->key,y->key);
    return d ? d : (x->rank>y->rank)-(x->rank<y->rank);
}
static void free_mods(Mod *mods,size_t n) {
    for (size_t i=0;i<n;++i) { free(mods[i].category); free(mods[i].name); free(mods[i].path); }
    free(mods);
}
/* load-order.txt: one "<category>\<ModName>" per line, lowest priority first. Listed mods win over
 * unlisted ones; a missing file means "last mod name wins". */
static void apply_load_order(const char *dir,Mod *mods,size_t n) {
    char path[2048]; snprintf(path,sizeof(path),"%s/load-order.txt",dir);
    FILE *f=fopen(path,"r");
    if (!f) return;
    char line[512]; int index=0;
    while (fgets(line,sizeof(line),f)) {
        size_t len=strlen(line);
        while (len && (line[len-1]=='\n' || line[len-1]=='\r' || line[len-1]==' ')) line[--len]=0;
        if (!len || line[0]=='#') continue;
        for (char *p=line;*p;++p) if (*p=='\\') *p='/';
        char *slash=strchr(line,'/');
        if (!slash) continue;
        *slash=0; ++index;
        for (size_t i=0;i<n;++i)
            if (!ci_cmp(mods[i].category,line) && !ci_cmp(mods[i].name,slash+1)) mods[i].rank=1000000+index;
    }
    fclose(f);
}
int sidest_configure(const char *dir) {
    free_overrides();
    used=0;
    if (!dir || !*dir) return 0;
    DIR *root=opendir(dir);
    if (!root) return 0;
    Mod *mods=NULL; size_t n=0,cap=0; int bad=0;
    for (struct dirent *cat;!bad && (cat=readdir(root));) {
        if (cat->d_name[0]=='.' || cat->d_name[0]=='_') continue;
        /* Edit data is applied over the player's edit save, plugins are a later stage. */
        if (!ci_cmp(cat->d_name,"edit-data") || !ci_cmp(cat->d_name,"plugins")) continue;
        char cpath[2048];
        if ((size_t)snprintf(cpath,sizeof(cpath),"%s/%s",dir,cat->d_name)>=sizeof(cpath) || !is_dir(cpath)) continue;
        DIR *cd=opendir(cpath);
        if (!cd) continue;
        for (struct dirent *m;!bad && (m=readdir(cd));) {
            if (m->d_name[0]=='.' || m->d_name[0]=='_') continue; /* switched off */
            char mpath[2048];
            if ((size_t)snprintf(mpath,sizeof(mpath),"%s/%s",cpath,m->d_name)>=sizeof(mpath) || !is_dir(mpath)) continue;
            if (n==cap) {
                Mod *p=realloc(mods,(cap?cap*2:32)*sizeof(*p));
                if (!p) { bad=1; break; }
                mods=p; cap=cap?cap*2:32;
            }
            mods[n]=(Mod){copy_string(cat->d_name),copy_string(m->d_name),copy_string(mpath),0};
            if (!mods[n].category || !mods[n].name || !mods[n].path) { bad=1; break; }
            ++n;
        }
        closedir(cd);
    }
    closedir(root);
    if (bad) { free_mods(mods,n); return -1; }
    qsort(mods,n,sizeof(*mods),cmp_mod);
    for (size_t i=0;i<n;++i) mods[i].rank=(int)i;
    apply_load_order(dir,mods,n);
    Collect c={0};
    for (size_t i=0;i<n && !bad;++i) bad=walk(&c,mods[i].path,strlen(mods[i].path),mods[i].path,mods[i].rank);
    free_mods(mods,n);
    if (bad) { for (size_t i=0;i<c.count;++i) { free(c.items[i].key); free(c.items[i].host); } free(c.items); return -1; }
    /* Same path from several mods: keep the highest rank. */
    qsort(c.items,c.count,sizeof(*c.items),cmp_override);
    size_t out=0;
    for (size_t i=0;i<c.count;++i) {
        if (i+1<c.count && !strcmp(c.items[i].key,c.items[i+1].key)) { free(c.items[i].key); free(c.items[i].host); continue; }
        c.items[out++]=c.items[i];
    }
    overrides=c.items; override_total=out;
    return (int)out;
}
size_t sidest_override_count(void) { return override_total; }
int sidest_enabled(const char *env_value,const char *ini_path) {
    if (env_value && env_value[0]=='0') return 0;
    if (env_value && env_value[0]=='1') return 1;
    int enabled=1;
    FILE *f=ini_path ? fopen(ini_path,"r") : NULL;
    if (!f) return enabled;
    char line[256];
    while (fgets(line,sizeof(line),f)) {
        char *p=line; while (*p==' ' || *p=='\t') ++p;
        if (strncmp(p,"sidest",6)) continue;
        p+=6; while (*p==' ' || *p=='\t') ++p;
        if (*p!='=') continue;
        ++p; while (*p==' ' || *p=='\t') ++p;
        if (*p=='0') enabled=0; else if (*p=='1') enabled=1;
    }
    fclose(f);
    return enabled;
}
static Override *find_override(const char *key) {
    size_t lo=0,hi=override_total;
    while (lo<hi) {
        size_t mid=(lo+hi)/2; int d=strcmp(key,overrides[mid].key);
        if (!d) return &overrides[mid];
        if (d<0) hi=mid; else lo=mid+1;
    }
    return NULL;
}

/* ---- CRI UTF table (big endian) ------------------------------------------------------------ */
typedef struct { const char *name; int storage, type; size_t row_offset, const_pos; } Column;
typedef struct {
    unsigned char *b; size_t len;
    uint32_t rows_off, str_off, data_off, rowlen, nrows; unsigned ncols;
    Column col[MAX_COLUMNS];
} Utf;
static uint32_t be32(const unsigned char *p) { return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3]; }
static uint16_t be16(const unsigned char *p) { return (uint16_t)(p[0]<<8|p[1]); }
static uint64_t be64(const unsigned char *p) { return (uint64_t)be32(p)<<32|be32(p+4); }
static size_t type_size(int t) {
    switch (t) { case 0: case 1: return 1; case 2: case 3: return 2; case 4: case 5: case 8: case 0xA: return 4;
                 case 6: case 7: case 0xB: return 8; default: return 0; }
}
static int utf_parse(Utf *u,unsigned char *b,size_t len) {
    if (len<32 || memcmp(b,"@UTF",4)) return -1;
    u->b=b; u->len=len;
    u->rows_off=be32(b+8); u->str_off=be32(b+12); u->data_off=be32(b+16);
    u->ncols=be16(b+24); u->rowlen=be16(b+26); u->nrows=be32(b+28);
    if (u->ncols>MAX_COLUMNS) return -1;
    size_t pos=32, row=0;
    for (unsigned i=0;i<u->ncols;++i) {
        if (pos+5>len) return -1;
        int flags=b[pos]; uint32_t name=be32(b+pos+1); pos+=5;
        Column *c=&u->col[i];
        c->storage=flags&0xF0; c->type=flags&0x0F; c->const_pos=0; c->row_offset=0;
        if (8+(uint64_t)u->str_off+name>=len) return -1;
        c->name=(const char *)b+8+u->str_off+name;
        size_t sz=type_size(c->type);
        if (!sz) return -1;
        if (c->storage==0x30) { c->const_pos=pos; pos+=sz; }
        else if (c->storage==0x50) { c->row_offset=row; row+=sz; }
    }
    if (row>u->rowlen || 8+(uint64_t)u->rows_off+(uint64_t)u->rowlen*u->nrows>len || 8+(uint64_t)u->data_off>len) return -1;
    return 0;
}
static int utf_find(const Utf *u,const char *name) {
    for (unsigned i=0;i<u->ncols;++i) if (!strcmp(u->col[i].name,name)) return (int)i;
    return -1;
}
/* Buffer position of a cell; 0 if the column is not stored per row. */
static size_t utf_cell(const Utf *u,int col,uint32_t row) {
    if (col<0 || u->col[col].storage!=0x50) return 0;
    return 8+(size_t)u->rows_off+(size_t)u->rowlen*row+u->col[col].row_offset;
}
static int utf_number(const Utf *u,int col,uint32_t row,uint64_t *out) {
    if (col<0) return -1;
    size_t p=u->col[col].storage==0x30 ? u->col[col].const_pos : utf_cell(u,col,row);
    if (!p) return -1;
    switch (u->col[col].type) {
        case 0: case 1: *out=u->b[p]; return 0;
        case 2: case 3: *out=be16(u->b+p); return 0;
        case 4: case 5: *out=be32(u->b+p); return 0;
        case 6: case 7: *out=be64(u->b+p); return 0;
        default: return -1;
    }
}
static const char *utf_string(const Utf *u,int col,uint32_t row) {
    if (col<0 || u->col[col].type!=0xA) return NULL;
    size_t p=u->col[col].storage==0x30 ? u->col[col].const_pos : utf_cell(u,col,row);
    if (!p) return NULL;
    uint64_t off=8+(uint64_t)u->str_off+be32(u->b+p);
    return off<u->len ? (const char *)u->b+off : NULL;
}
/* Write a big-endian number into a per-row numeric cell; fails if the column is too narrow. */
static int utf_store(Utf *u,int col,uint32_t row,uint64_t v) {
    size_t p=utf_cell(u,col,row), sz=col<0 ? 0 : type_size(u->col[col].type);
    if (!p || sz>8 || sz==0 || u->col[col].type==8 || u->col[col].type==0xA || u->col[col].type==0xB) return -1;
    if (sz<8 && (v>>(sz*8))) return -1;
    for (size_t i=0;i<sz;++i) u->b[p+i]=(unsigned char)(v>>(8*(sz-1-i)));
    return 0;
}

/* ---- views --------------------------------------------------------------------------------- */
typedef struct { int64_t start,len; Override *o; } Ext;
struct SidestView {
    int64_t real_size, aligned, total, toc_off, toc_len;
    unsigned char *toc;
    Ext *ext; size_t next;
    char name[64]; /* archive file name, for the log */
};
static int ends_with_cpk(const char *p) {
    size_t n=strlen(p);
    return n>4 && !ci_cmp(p+n-4,".cpk");
}
static int read_all(int fd,void *buf,size_t n,int64_t off) {
    unsigned char *p=buf;
    while (n) {
        int64_t r=pread(fd,p,n,off);
        if (r<=0) return -1;
        p+=r; n-=(size_t)r; off+=r;
    }
    return 0;
}
/* Read a "<magic> <16-byte head> <@UTF table>" block: sets *table_off (file offset of the @UTF data). */
static unsigned char *read_block(int fd,int64_t at,const char *magic,int64_t real_size,int64_t *table_off,size_t *table_len) {
    unsigned char head[16];
    if (at<0 || at+16>real_size || read_all(fd,head,16,at) || memcmp(head,magic,4)) return NULL;
    uint64_t len=0;
    for (int i=7;i>=0;--i) len=len<<8|head[8+i];
    if (len<32 || len>(64u<<20) || (int64_t)len>real_size-(at+16)) return NULL;
    unsigned char *buf=malloc((size_t)len);
    if (!buf) return NULL;
    if (read_all(fd,buf,(size_t)len,at+16)) { free(buf); return NULL; }
    *table_off=at+16; *table_len=(size_t)len;
    return buf;
}
/* The game's tables of contents are obfuscated with a fixed XOR stream (the same function encrypts
 * and decrypts); a table that already starts with "@UTF" is plain. */
static void xor_stream(unsigned char *b,size_t n) {
    uint32_t m=0x655F;
    for (size_t i=0;i<n;++i) { b[i]^=(unsigned char)(m&0xFF); m=(m*0x4115)&0xFFFF; }
}
static void free_view(SidestView *v) { if (v) { free(v->toc); free(v->ext); free(v); } }
void sidest_view_free(SidestView *v) { free_view(v); }
int64_t sidest_view_size(const SidestView *v) { return v->total; }

static SidestView *build_view(const char *host_path,int host_fd,int verbose) {
    if (!override_total || !host_path || !ends_with_cpk(host_path)) return NULL;
    HostStat st;
    if (host_fd<0 || host_fstat(host_fd,&st)) return NULL;
    int64_t real=(int64_t)st.st_size;
    if (real<64) return NULL;
    int64_t hdr_off,toc_table_off; size_t hdr_len,toc_len;
    unsigned char *hdr=read_block(host_fd,0,"CPK ",real,&hdr_off,&hdr_len);
    if (!hdr) return NULL;
    Utf h; uint64_t toc_pos=0,content=0;
    if (memcmp(hdr,"@UTF",4)) xor_stream(hdr,hdr_len);
    if (utf_parse(&h,hdr,hdr_len) || h.nrows<1 ||
        utf_number(&h,utf_find(&h,"TocOffset"),0,&toc_pos) || !toc_pos) { free(hdr); return NULL; }
    int cc=utf_find(&h,"ContentOffset");
    if (cc>=0) utf_number(&h,cc,0,&content);
    free(hdr);
    unsigned char *toc=read_block(host_fd,(int64_t)toc_pos,"TOC ",real,&toc_table_off,&toc_len);
    if (!toc) return NULL;
    Utf t;
    int encrypted=memcmp(toc,"@UTF",4)!=0;
    if (encrypted) xor_stream(toc,toc_len);
    if (utf_parse(&t,toc,toc_len)) { free(toc); return NULL; }
    int cdir=utf_find(&t,"DirName"), cfile=utf_find(&t,"FileName"), csize=utf_find(&t,"FileSize"),
        cext=utf_find(&t,"ExtractSize"), coff=utf_find(&t,"FileOffset");
    if (cdir<0 || cfile<0 || csize<0 || cext<0 || coff<0 ||
        !utf_cell(&t,csize,0) || !utf_cell(&t,cext,0) || !utf_cell(&t,coff,0)) { free(toc); return NULL; }
    int64_t base=(content && content<toc_pos) ? (int64_t)content : (int64_t)toc_pos;
    SidestView *v=calloc(1,sizeof(*v));
    if (!v) { free(toc); return NULL; }
    const char *slash=strrchr(host_path,'/'), *back=strrchr(host_path,'\\');
    if (back && (!slash || back>slash)) slash=back;
    snprintf(v->name,sizeof(v->name),"%s",slash ? slash+1 : host_path);
    v->real_size=real; v->aligned=align_up(real); v->toc_off=toc_table_off; v->toc_len=(int64_t)toc_len; v->toc=toc;
    int64_t cursor=v->aligned;
    for (uint32_t r=0;r<t.nrows;++r) {
        const char *dir=utf_string(&t,cdir,r), *file=utf_string(&t,cfile,r);
        if (!file) continue;
        char key[1024];
        if ((size_t)snprintf(key,sizeof(key),"%s%s%s",dir ? dir : "",dir && *dir ? "/" : "",file)>=sizeof(key)) continue;
        for (char *p=key;*p;++p) *p=(char)lower((unsigned char)*p);
        /* "@<archive>/<path>" (a folder named @dt04_ps4.cpk in the mod) applies to that archive only and
         * wins over the same path without a prefix. */
        char scoped[1100];
        snprintf(scoped,sizeof(scoped),"@%s/%s",v->name,key);
        for (char *p=scoped;*p;++p) *p=(char)lower((unsigned char)*p);
        Override *o=find_override(scoped);
        if (!o) o=find_override(key);
        if (!o) continue;
        int64_t rel=cursor-base;
        uint64_t old_size=0;
        utf_number(&t,csize,r,&old_size);
        if (rel<0 || utf_store(&t,csize,r,(uint64_t)o->size) || utf_store(&t,cext,r,(uint64_t)o->size) ||
            utf_store(&t,coff,r,(uint64_t)rel)) {
            printf("Sidest: %s: cannot patch entry %s (field too narrow)\n",host_path,key);
            continue;
        }
        Ext *e=realloc(v->ext,(v->next+1)*sizeof(*e));
        if (!e) { free_view(v); return NULL; }
        v->ext=e;
        v->ext[v->next++]=(Ext){cursor,o->size,o};
        __atomic_store_n(&o->matched,1,__ATOMIC_RELAXED);
        if (verbose) printf("Sidest: replace %s in %s: %llu -> %lld bytes, from %s\n",key,host_path,(unsigned long long)old_size,(long long)o->size,o->host);
        cursor=align_up(cursor+o->size);
    }
    if (!v->next) { free_view(v); return NULL; }
    if (encrypted) xor_stream(v->toc,toc_len);
    v->total=cursor;
    if (verbose) printf("Sidest: %s: %zu file(s) replaced from the Sidest folder\n",host_path,v->next);
    return v;
}

SidestView *sidest_view_open(const char *host_path,int host_fd) { return build_view(host_path,host_fd,1); }

/* The game may stat an archive before opening it; both must report the same size. Cached per path;
 * sidest_configure clears the cache. */
int64_t sidest_archive_size(const char *host_path,int64_t real_size) {
    if (!override_total || !ends_with_cpk(host_path)) return real_size;
    while (__atomic_exchange_n(&busy,1,__ATOMIC_ACQUIRE)) {}
    int64_t result=-1;
    for (size_t i=0;i<used;++i) if (!strcmp(cache[i].path,host_path)) { result=cache[i].size; break; }
    if (result<0) {
        result=real_size;
        int fd=open(host_path,O_RDONLY|O_BINARY);
        if (fd>=0) {
            SidestView *v=build_view(host_path,fd,0);
            if (v) { result=v->total; free_view(v); }
            close(fd);
        }
        if (used<64 && strlen(host_path)<sizeof(cache[0].path)) {
            snprintf(cache[used].path,sizeof(cache[used].path),"%s",host_path); cache[used++].size=result;
        }
    }
    __atomic_store_n(&busy,0,__ATOMIC_RELEASE);
    return result;
}

static int64_t read_extra(const SidestView *v,const Ext *e,void *buf,uint64_t n,int64_t off_in_ext) {
    if (!__atomic_exchange_n(&e->o->served,1,__ATOMIC_RELAXED))
        printf("Sidest: the game is reading replacement %s from %s\n",e->o->key,v->name);
    memset(buf,0,(size_t)n);
    if (off_in_ext>=e->len) return (int64_t)n;
    uint64_t want=n;
    if ((uint64_t)(e->len-off_in_ext)<want) want=(uint64_t)(e->len-off_in_ext);
    int fd=open(e->o->host,O_RDONLY|O_BINARY);
    if (fd<0) return (int64_t)n; /* file vanished: zeros rather than an error mid-read */
    int64_t r=pread(fd,buf,(size_t)want,off_in_ext);
    close(fd);
    (void)r; /* a short read leaves the rest zero */
    return (int64_t)n;
}
int64_t sidest_view_pread(const SidestView *v,int host_fd,void *buffer,uint64_t size,int64_t offset) {
    if (offset<0) return -EINVAL;
    if (offset>=v->total) return 0;
    if ((uint64_t)(v->total-offset)<size) size=(uint64_t)(v->total-offset);
    unsigned char *out=buffer; uint64_t done=0;
    while (done<size) {
        int64_t o=offset+(int64_t)done; uint64_t left=size-done, chunk;
        if (o>=v->toc_off && o<v->toc_off+v->toc_len) {
            chunk=(uint64_t)(v->toc_off+v->toc_len-o); if (chunk>left) chunk=left;
            memcpy(out+done,v->toc+(o-v->toc_off),(size_t)chunk);
        } else if (o<v->real_size) {
            int64_t end=o<v->toc_off ? v->toc_off : v->real_size;
            chunk=(uint64_t)(end-o); if (chunk>left) chunk=left;
            int64_t r=pread(host_fd,out+done,(size_t)chunk,o);
            if (r<0) return -errno;
            if (r==0) return done ? (int64_t)done : 0;
            chunk=(uint64_t)r;
        } else if (o<v->aligned) {
            chunk=(uint64_t)(v->aligned-o); if (chunk>left) chunk=left;
            memset(out+done,0,(size_t)chunk);
        } else {
            size_t lo=0,hi=v->next;
            while (hi-lo>1) { size_t mid=(lo+hi)/2; if (v->ext[mid].start<=o) lo=mid; else hi=mid; }
            const Ext *e=&v->ext[lo];
            int64_t end=align_up(e->start+e->len);
            chunk=(uint64_t)(end-o); if (chunk>left) chunk=left;
            read_extra(v,e,out+done,chunk,o-e->start);
        }
        done+=chunk;
    }
    return (int64_t)done;
}

void sidest_report(void) {
    if (!override_total) return;
    size_t matched=0,served=0,shown=0;
    for (size_t i=0;i<override_total;++i) { matched+=overrides[i].matched; served+=overrides[i].served; }
    printf("Sidest: %zu override file(s), %zu applied to an archive that was opened, %zu read by the game\n",override_total,matched,served);
    for (size_t i=0;i<override_total && shown<10;++i)
        if (!overrides[i].matched) { printf("Sidest: not applied (no such file in an opened archive): %s\n",overrides[i].key); ++shown; }
}
