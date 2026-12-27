/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Stadiums of later games (PES 2021, Football Life), translated while the game loads them.
 *
 * Included by runtime_sidest.c, whose archive helpers it uses. The original archive or folder is read as it is;
 * packages (.fpk, .fpkd) are translated in memory, textures are passed on from where they are. The steps are those of
 * scripts/fl_stadium.py and scripts/fl_light.py, where the reason for each is written down; the tests compare
 * the two. See docs/modding/stadiums-native.md.
 *
 * Everything read is checked against its length: `lt_fail` ends the translation (longjmp) with a reason. Memory comes
 * from one arena that is freed at the end, so nothing is freed on the way. One translation runs at a time. */
#ifndef SIDEST_LATER_H
#define SIDEST_LATER_H

#include <math.h>
#include <setjmp.h>
#include <stdarg.h>

/* ---- memory and checks ---- */
typedef struct { uint8_t *p; size_t n; } Span;
static struct { void **blocks; size_t n, cap; jmp_buf *out; char why[200]; } lt;

static _Noreturn void lt_fail(const char *form,...) {
    va_list a; va_start(a,form); vsnprintf(lt.why,sizeof(lt.why),form,a); va_end(a);
    longjmp(*lt.out,1);
}
static void *lt_get(size_t n) {
    if (lt.n==lt.cap) {
        const size_t cap=lt.cap ? lt.cap*2 : 1024;
        void **b=realloc(lt.blocks,cap*sizeof(*b));
        if (!b) lt_fail("not enough memory");
        lt.blocks=b; lt.cap=cap;
    }
    void *p=calloc(1,n ? n : 1);
    if (!p) lt_fail("not enough memory");
    lt.blocks[lt.n++]=p;
    return p;
}
static void lt_free(void) { for (size_t i=0;i<lt.n;++i) free(lt.blocks[i]); free(lt.blocks); lt.blocks=NULL; lt.n=lt.cap=0; }
static Span span_copy(Span s) { Span c={lt_get(s.n),s.n}; if (s.n) memcpy(c.p,s.p,s.n); return c; }
static char *lt_text(const char *form,...) {
    char b[1024]; va_list a; va_start(a,form); const int n=vsnprintf(b,sizeof(b),form,a); va_end(a);
    if (n<0 || (size_t)n>=sizeof(b)) lt_fail("a path is too long");
    char *p=lt_get((size_t)n+1); memcpy(p,b,(size_t)n); return p;
}
/* a buffer that grows; its old places stay valid until the end */
typedef struct { uint8_t *p; size_t n, cap; } Grow;
static void *grow(Grow *g,size_t n) {
    if (g->n+n>g->cap) {
        size_t cap=g->cap ? g->cap : 256;
        while (cap<g->n+n) cap*=2;
        uint8_t *p=lt_get(cap);
        if (g->n) memcpy(p,g->p,g->n);
        g->p=p; g->cap=cap;
    }
    void *at=g->p+g->n; g->n+=n; return at;
}
static void gput(Grow *g,const void *p,size_t n) { if (n) memcpy(grow(g,n),p,n); }
static void gpad(Grow *g) { const size_t n=(size_t)-g->n%16; if (n) memset(grow(g,n),0,n); }
static void g16(Grow *g,uint32_t v) { ftex_put16(grow(g,2),v); }
static void g32(Grow *g,uint32_t v) { ftex_put32(grow(g,4),v); }
static uint8_t *at(Span s,uint64_t o,uint64_t n) { if (o>s.n || n>s.n-o) lt_fail("data ends early (%llu of %llu)",(unsigned long long)(o+n),(unsigned long long)s.n); return s.p+o; }
static uint32_t r8(Span s,uint64_t o) { return *at(s,o,1); }
static uint32_t r16(Span s,uint64_t o) { return ftex_u16(at(s,o,2)); }
static uint32_t r32(Span s,uint64_t o) { return ftex_u32(at(s,o,4)); }
static uint64_t u64(const uint8_t *p) { return ftex_u32(p)|(uint64_t)ftex_u32(p+4)<<32; }
static uint64_t r64(Span s,uint64_t o) { return u64(at(s,o,8)); }
static float rf(Span s,uint64_t o) { float f; memcpy(&f,at(s,o,4),4); return f; }
static void w16(Span s,uint64_t o,uint32_t v) { ftex_put16(at(s,o,2),v); }
static void w32(Span s,uint64_t o,uint32_t v) { ftex_put32(at(s,o,4),v); }
static void p64(uint8_t *p,uint64_t v) { ftex_put32(p,(uint32_t)v); ftex_put32(p+4,(uint32_t)(v>>32)); }
static void w64(Span s,uint64_t o,uint64_t v) { p64(at(s,o,8),v); }
static void wf(Span s,uint64_t o,double v) { float f=(float)v; memcpy(at(s,o,4),&f,4); }
static Span cut(Span s,uint64_t o,uint64_t n) { return (Span){at(s,o,n),(size_t)n}; }
static int same(Span s,const char *t) { const size_t n=strlen(t); return s.n==n && !memcmp(s.p,t,n); }
static int ends(const char *s,const char *tail) { const size_t n=strlen(s), k=strlen(tail); return n>=k && !ci_cmp(s+n-k,tail); }
static int starts(const char *s,const char *head) { for (;*head;++s,++head) if (lower((unsigned char)*s)!=lower((unsigned char)*head)) return 0; return 1; }
static const char *base_name(const char *path) { const char *s=strrchr(path,'/'); return s ? s+1 : path; }
/* Every `o` in the bytes becomes `n`, of the same length. Returns how many. */
static size_t replace(Span s,const char *o,const char *n) {
    const size_t k=strlen(o); size_t count=0;
    if (!strcmp(o,n) || s.n<k) return 0;
    for (uint8_t *p=s.p, *end=s.p+s.n-k+1;p<end && (p=memchr(p,o[0],(size_t)(end-p)));) {
        if (memcmp(p,o,k)) { ++p; continue; }
        memcpy(p,n,k); p+=k; ++count;
    }
    return count;
}
static int contains(const char *s,const char *part) { char low[1024]; snprintf(low,sizeof(low),"%s",s); lowercase(low); return strstr(low,part)!=NULL; }

/* ---- hashes ---- */
static void md5(const void *data,size_t n,uint8_t out[16]) {
    static const uint8_t turn[16]={7,12,17,22,5,9,14,20,4,11,16,23,6,10,15,21};
    static uint32_t k[64];
    if (!k[0]) for (int i=63;i>=0;--i) k[i]=(uint32_t)(fabs(sin(i+1.0))*4294967296.0);
    uint32_t h[4]={0x67452301,0xefcdab89,0x98badcfe,0x10325476};
    const size_t total=(n+8)/64*64+64;
    for (size_t b=0;b<total;b+=64) {
        uint8_t m[64]={0};
        if (b<n) memcpy(m,(const uint8_t *)data+b,n-b<64 ? n-b : 64);
        if (n>=b && n<b+64) m[n-b]=0x80;
        if (b+64==total) p64(m+56,(uint64_t)n*8);
        uint32_t a=h[0], c1=h[1], c=h[2], d=h[3];
        for (int i=0;i<64;++i) {
            uint32_t f; int g;
            if (i<16) { f=(c1&c)|(~c1&d); g=i; } else if (i<32) { f=(d&c1)|(~d&c); g=(5*i+1)%16; }
            else if (i<48) { f=c1^c^d; g=(3*i+5)%16; } else { f=c^(c1|~d); g=7*i%16; }
            f+=a+k[i]+ftex_u32(m+4*g); a=d; d=c; c=c1;
            const int r=turn[i/16*4+i%4]; c1+=f<<r|f>>(32-r);
        }
        h[0]+=a; h[1]+=c1; h[2]+=c; h[3]+=d;
    }
    for (int i=0;i<4;++i) ftex_put32(out+4*i,h[i]);
}
#define CK0 0xc3a5c85c97cb3127u
#define CK1 0xb492b66fbe98f273u
#define CK2 0x9ae16a3b2f90404fu
#define CK3 0xc949d7c7509e6557u
static uint64_t rot(uint64_t v,int s) { return s ? v>>s|v<<(64-s) : v; }
static uint64_t mix(uint64_t v) { return v^v>>47; }
static uint64_t hash16(uint64_t u,uint64_t v) {
    const uint64_t m=0x9ddfea08eb382d69u;
    uint64_t a=(u^v)*m; a^=a>>47;
    uint64_t b=(v^a)*m; b^=b>>47;
    return b*m;
}
static void weak(const uint8_t *s,uint64_t a,uint64_t b,uint64_t out[2]) {
    const uint64_t w=u64(s), x=u64(s+8), y=u64(s+16), z=u64(s+24);
    a+=w; b=rot(b+a+z,21); const uint64_t c=a; a+=x+y;
    out[0]=a+z; out[1]=b+c+rot(a,44);
}
static uint64_t city64(const uint8_t *s,size_t n) {
    if (n>64) {
        uint64_t x=u64(s+n-40), y=u64(s+n-16)+u64(s+n-56), z=hash16(u64(s+n-48)+n,u64(s+n-24)), v[2], w[2];
        weak(s+n-64,n,z,v); weak(s+n-32,y+CK1,x,w);
        x=x*CK1+u64(s);
        for (size_t i=0;i<((n-1)&~(size_t)63);i+=64) {
            x=rot(x+y+v[0]+u64(s+i+8),37)*CK1; y=rot(y+v[1]+u64(s+i+48),42)*CK1;
            x^=w[1]; y+=v[0]+u64(s+i+40); z=rot(z+w[0],33)*CK1;
            uint64_t v2[2], w2[2];
            weak(s+i,v[1]*CK1,x+w[0],v2); weak(s+i+32,z+w[1],y+u64(s+i+16),w2);
            memcpy(v,v2,16); memcpy(w,w2,16);
            const uint64_t t=z; z=x; x=t;
        }
        return hash16(hash16(v[0],w[0])+mix(y)*CK1+z,hash16(v[1],w[1])+x);
    }
    if (n>32) {
        uint64_t z=u64(s+24), a=u64(s)+(n+u64(s+n-16))*CK0, b=rot(a+z,52), c=rot(a,37);
        a+=u64(s+8); c+=rot(a,7); a+=u64(s+16);
        const uint64_t vf=a+z, vs=b+rot(a,31)+c;
        a=u64(s+16)+u64(s+n-32); z=u64(s+n-8); b=rot(a+z,52); c=rot(a,37);
        a+=u64(s+n-24); c+=rot(a,7); a+=u64(s+n-16);
        const uint64_t wff=a+z, ws=b+rot(a,31)+c, r=mix((vf+ws)*CK2+(wff+vs)*CK0);
        return mix(r*CK0+vs)*CK2;
    }
    if (n>16) {
        const uint64_t a=u64(s)*CK1, b=u64(s+8), c=u64(s+n-8)*CK2, d=u64(s+n-16)*CK0;
        return hash16(rot(a-b,43)+rot(c,30)+d,a+rot(b^CK3,20)-c+n);
    }
    if (n>8) { const uint64_t a=u64(s), b=u64(s+n-8); return hash16(a,rot(b+n,(int)n))^b; }
    if (n>=4) return hash16(n+((uint64_t)ftex_u32(s)<<3),ftex_u32(s+n-4));
    if (n) { const uint64_t y=s[0]+((uint64_t)s[n>>1]<<8), z=n+((uint64_t)s[n-1]<<2); return mix(y*CK2^z*CK3)*CK2; }
    return CK2;
}
/* The 48-bit hash a scene stores for each of its strings. */
static uint64_t strcode_n(const uint8_t *s,size_t n) {
    uint8_t small[256], *t=n<sizeof(small) ? small : lt_get(n+1);
    if (n) memcpy(t,s,n);
    t[n]=0;
    return hash16(city64(t,n+1)-CK2,n ? ((uint64_t)s[0]<<16)+n : 0)&0xffffffffffffu;
}
static uint64_t code(const char *s) { return strcode_n((const uint8_t *)s,strlen(s)); }

/* ---- archives ---- */
typedef struct { char *key, *path; int64_t off, size; const char *host; } CpkFile; /* off: in the host file; host: NULL for the archive's */
typedef struct { char *host; CpkFile *f; size_t n; } Cpk;
static int cmp_cpk(const void *a,const void *b) { return strcmp(((const CpkFile *)a)->key,((const CpkFile *)b)->key); }
static int host_read(const char *host,void *out,size_t n,int64_t off) {
    const int fd=open(host,O_RDONLY|O_BINARY);
    if (fd<0) return -1;
    const int bad=read_all(fd,out,n,off);
    close(fd);
    return bad;
}
/* The archive at `base` of a host file (0, or where an archive holds another one). 0 when it cannot be read. */
static int cpk_open(Cpk *c,const char *host,int64_t base) {
    uint8_t b[16]; Utf h, t; uint64_t toc=0, content=0;
    memset(c,0,sizeof(*c));
    if (host_read(host,b,16,base) || memcmp(b,"CPK ",4) || u64(b+8)>(1<<20)) return 0;
    size_t n=(size_t)u64(b+8); uint8_t *d=lt_get(n);
    if (host_read(host,d,n,base+16)) return 0;
    if (memcmp(d,"@UTF",4)) xor_stream(d,n);
    if (utf_parse(&h,d,n) || utf_number(&h,utf_find(&h,"TocOffset"),0,&toc) || !toc) return 0;
    if (utf_number(&h,utf_find(&h,"ContentOffset"),0,&content)) content=0;
    if (host_read(host,b,16,base+(int64_t)toc) || memcmp(b,"TOC ",4) || u64(b+8)>(256<<20)) return 0;
    n=(size_t)u64(b+8); d=lt_get(n);
    if (host_read(host,d,n,base+(int64_t)toc+16)) return 0;
    if (memcmp(d,"@UTF",4)) xor_stream(d,n);
    if (utf_parse(&t,d,n)) return 0;
    const int cd=utf_find(&t,"DirName"), cf=utf_find(&t,"FileName"), co=utf_find(&t,"FileOffset"), cs=utf_find(&t,"FileSize"), ce=utf_find(&t,"ExtractSize");
    const int64_t from=base+(int64_t)(content && content<toc ? content : toc);
    c->f=lt_get((t.nrows+(size_t)1)*sizeof(*c->f)); c->host=lt_text("%s",host);
    for (uint32_t r=0;r<t.nrows;++r) {
        const char *dir=cd>=0 ? utf_string(&t,cd,r) : NULL, *file=utf_string(&t,cf,r);
        uint64_t off=0, size=0, whole=0;
        if (!file || utf_number(&t,co,r,&off) || utf_number(&t,cs,r,&size)) continue;
        if (ce>=0 && !utf_number(&t,ce,r,&whole) && whole!=size) continue; /* packed by the archive: none of these is */
        CpkFile *f=&c->f[c->n++];
        f->path=dir && *dir ? lt_text("%s/%s",dir,file) : lt_text("%s",file);
        f->key=lt_text("%s",f->path); lowercase(f->key);
        f->off=from+(int64_t)off; f->size=(int64_t)size;
    }
    qsort(c->f,c->n,sizeof(*c->f),cmp_cpk);
    return 1;
}
static const CpkFile *cpk_get(const Cpk *c,const char *path) {
    char low[1024]; snprintf(low,sizeof(low),"%s",path); lowercase(low);
    const CpkFile want={low,NULL,0,0,NULL};
    return c->n ? bsearch(&want,c->f,c->n,sizeof(want),cmp_cpk) : NULL;
}
/* A file on its way to the game: in memory (d.p set) or still where it is. */
typedef struct { char *path; Span d; const char *host; int64_t off, size; } LaterFile;
typedef struct { LaterFile *f; size_t n, cap; } LaterList;
static LaterFile *list_add(LaterList *l,const char *path) {
    if (l->n==l->cap) {
        l->cap=l->cap ? l->cap*2 : 1024;
        LaterFile *f=lt_get(l->cap*sizeof(*f));
        if (l->n) memcpy(f,l->f,l->n*sizeof(*f));
        l->f=f;
    }
    LaterFile *f=&l->f[l->n++]; memset(f,0,sizeof(*f));
    f->path=lt_text("%s",path);
    return f;
}
static LaterFile *list_ref(LaterList *l,const char *path,const char *host,int64_t off,int64_t size) {
    LaterFile *f=list_add(l,path); f->host=host; f->off=off; f->size=size; return f;
}
static LaterFile *list_find(LaterList *l,const char *path) {
    for (size_t i=0;i<l->n;++i) if (!ci_cmp(l->f[i].path,path)) return &l->f[i];
    return NULL;
}
static LaterFile cpk_file(const Cpk *c,const CpkFile *f) { return (LaterFile){f->path,{NULL,0},f->host ? f->host : c->host,f->off,f->size}; }
/* What decides which files of a pack's "AddOn" folder are used. scenes: for the scenes, which this game lists once at its
 * start: day, night and rain then come from the scene's name, and nothing depends on the season or the competition. */
typedef struct { int competition, final, night, rain, winter, scenes; } LaterMatch;
/* The files of a mod folder, as if they were an archive; `skip` is a folder at its top to leave out. */
static void folder_files(LaterList *l,const char *dir,size_t root,const char *skip) {
    DIR *d=opendir(dir);
    if (!d) return;
    for (struct dirent *e;(e=readdir(d));) {
        if (e->d_name[0]=='.' || (skip && strlen(dir)==root && !ci_cmp(e->d_name,skip))) continue;
        const char *child=lt_text("%s/%s",dir,e->d_name); int64_t size;
        if (is_dir(child)) folder_files(l,child,root,skip);
        else if (is_file(child,&size) && !ends(child,".cpk")) list_ref(l,child+root+1,child,0,size);
    }
    closedir(d);
}
/* Goes past the folder `name` at the start of a path. */
static int addon_past(const char **path,const char *name) {
    const size_t n=strlen(name); char low[64];
    if (n>=sizeof(low) || strlen(*path)<=n || (*path)[n]!='/') return 0;
    memcpy(low,*path,n); low[n]=0;
    if (ci_cmp(low,name)) return 0;
    *path+=n+1; return 1;
}
#define ADDON_OTHER 100 /* a scene of another season, time or weather: only when the pack has no other */
/* The step at which Football Life looks at a file of an add-on (its StadiumServer goes through them in this order and takes
 * the first it finds), or -1 when it is not for this match. `path` then is the file's own path. A competition is known here
 * by its number alone, there also by its stages; every pack has a folder for the number itself. */
static int addon_step(const char **path,const char *from,const LaterMatch *m) {
    static const char *const time[]={"Summer_Day","Winter_Day","Summer_Night","Winter_Night"}, *const sky[]={"Fine","Rainy","Snowy"};
    if (addon_past(path,"Global")) return 5;
    if (addon_past(path,from+2)) {
        char *file=lt_text("%s",base_name(*path)); int night=m->night, rain=m->rain, named=0, winter=m->winter, when=-1, wet=-1, other=0;
        if (m->scenes) {
            static const char *const mark[]={"_df","_dr","_nf","_nr"}; winter=0; lowercase(file);
            for (int i=0;i<4;++i) { const char *at=strstr(file,mark[i]); if (at && (at[3]=='.' || at[3]=='_')) { named=1; night=i/2; rain=i%2; } }
        }
        const int any=addon_past(path,"Any_Weather");
        for (int i=0;!any && i<4 && when<0;++i) if (addon_past(path,time[i])) when=i;
        if (!any && when<0) return -1;
        for (int i=0;i<3 && wet<0;++i) if (addon_past(path,sky[i])) wet=i;
        if (when>=0 && (when/2!=night || (when%2!=winter && !m->scenes))) other=2;
        if (wet>=0 && wet!=rain) ++other;
        if (other && (!m->scenes || named || wet==2)) return -1;
        return (any ? 3 : 1)+(wet<0)+(when>0 && when%2!=winter ? 10 : 0)+other*ADDON_OTHER;
    }
    if (m->scenes || m->competition<0 || !addon_past(path,"Comp") || !addon_past(path,lt_text("%d",m->competition))) return -1;
    if (addon_past(path,"Finals")) return m->final ? 6 : -1;
    return starts(*path,"team/") ? -1 : 7;
}
/* The add-ons of a pack in use: the lines "number = folder" of its addon_config.ini, by number. */
typedef struct { int number; const char *name; } Addon;
static int cmp_addon(const void *a,const void *b) { const Addon *x=a,*y=b; return (x->number>y->number)-(x->number<y->number); }
static size_t addon_list(const char *dir,Addon *out,size_t most) {
    char line[256]; size_t n=0; FILE *f=fopen(lt_text("%s/addon_config.ini",dir),"r");
    if (!f) return 0;
    while (n<most && fgets(line,sizeof(line),f)) {
        char *end, *name=strchr(line,'='); const long number=strtol(line,&end,10);
        if (!name || end==line || number<0) continue;
        while (*++name==' ' || *name=='\t') {}
        size_t len=strcspn(name,"\r\n#;"); while (len && (name[len-1]==' ' || name[len-1]=='\t')) --len;
        name[len]=0;
        if (!len || strstr(name,"..") || strpbrk(name,"/\\:")) continue;
        out[n++]=(Addon){(int)number,lt_text("%s",name)};
    }
    fclose(f);
    qsort(out,n,sizeof(*out),cmp_addon);
    return n;
}
typedef struct { CpkFile f; int rank; } AddonFile;
static int cmp_addon_file(const void *a,const void *b) { const AddonFile *x=a,*y=b; const int c=strcmp(x->f.key,y->f.key); return c ? c : (x->rank>y->rank)-(x->rank<y->rank); }
#define ADDON_MOST 64
/* The files of a mod folder for a match (NULL: without its AddOn folder), where `from` is the stadium's id in the pack. Of the
 * files with one path the add-ons' come first, in Football Life's order. Returns a number that stands for the choice, scenes aside. */
static uint64_t folder_match(Cpk *c,const char *dir,const char *from,const LaterMatch *m) {
    LaterList l={0}; Grow all={0}; uint64_t mark=14695981039346656037ull; Addon in[ADDON_MOST]; const char *home=lt_text("%s/AddOn",dir);
    const size_t adds=m && is_dir(home) ? addon_list(home,in,ADDON_MOST) : 0;
    folder_files(&l,dir,strlen(dir),"addon");
    const size_t own=l.n;
    for (size_t i=0;i<own;++i) { const AddonFile a={{NULL,l.f[i].path,0,l.f[i].size,l.f[i].host},ADDON_OTHER*ADDON_MOST-1}; gput(&all,&a,sizeof(a)); }
    for (size_t a=0;a<adds;++a) {
        const size_t was=l.n; const char *one=lt_text("%s/%s",home,in[a].name); folder_files(&l,one,strlen(one),NULL);
        for (size_t i=was;i<l.n;++i) {
            const char *path=l.f[i].path; const int step=addon_step(&path,from,m);
            if (step<0) continue;
            const AddonFile f={{NULL,lt_text("%s",path),0,l.f[i].size,l.f[i].host},step*ADDON_MOST+(int)a}; gput(&all,&f,sizeof(f));
        }
    }
    AddonFile *f=(AddonFile *)(void *)all.p; const size_t n=all.n/sizeof(*f); size_t k=0;
    for (size_t i=0;i<n;++i) { f[i].f.key=lt_text("%s",f[i].f.path); lowercase(f[i].f.key); }
    if (n) qsort(f,n,sizeof(*f),cmp_addon_file);
    *c=(Cpk){lt_text("%s",dir),lt_get((n+1)*sizeof(*c->f)),0};
    for (size_t i=0;i<n;++i) {
        if (k && !strcmp(c->f[k-1].key,f[i].f.key)) continue;
        c->f[k++]=f[i].f;
        if (f[i].rank!=ADDON_OTHER*ADDON_MOST-1 && starts(f[i].f.key,"asset/")) for (const char *t=f[i].f.host;*t;++t) mark=(mark^(uint8_t)*t)*1099511628211ull;
    }
    c->n=k;
    return mark;
}
/* What the add-ons can add to the size of the stadium, whatever the match: for each path its largest file. */
static int64_t addon_room(const char *dir,const char *from) {
    Addon in[ADDON_MOST]; const char *home=lt_text("%s/AddOn",dir); LaterList l={0}; Grow all={0}; int64_t room=0;
    const size_t adds=is_dir(home) ? addon_list(home,in,ADDON_MOST) : 0;
    for (size_t a=0;a<adds;++a) { const char *one=lt_text("%s/%s",home,in[a].name); folder_files(&l,one,strlen(one),NULL); }
    for (size_t i=0;i<l.n;++i) {
        char *key=lt_text("%s",l.f[i].path); lowercase(key); const char *at=strstr(key,"asset/model/bg/");
        if (!at) continue;
        const AddonFile f={{(char *)at,NULL,0,l.f[i].size,NULL},(int)-(l.f[i].size>>10)}; gput(&all,&f,sizeof(f)); /* the largest first */
    }
    AddonFile *f=(AddonFile *)(void *)all.p; const size_t n=all.n/sizeof(*f);
    if (n) qsort(f,n,sizeof(*f),cmp_addon_file);
    for (size_t i=0;i<n;++i) if (!i || strcmp(f[i].f.key,f[i-1].f.key)) {
        int64_t was=0; const int here=is_file(lt_text("%s/%s",dir,f[i].f.key),&was);
        if (strstr(f[i].f.key,lt_text("/%s/",from)) && here) room+=f[i].f.size>was ? f[i].f.size-was : 0; else room+=f[i].f.size;
    }
    return room;
}
static Span load(LaterFile *f) {
    if (f->d.p) return f->d;
    if (f->size<0 || f->size>((int64_t)1<<30)) lt_fail("%s is too large",f->path);
    Span d={lt_get((size_t)f->size),(size_t)f->size};
    if (d.n && host_read(f->host,d.p,d.n,f->off)) lt_fail("cannot read %s",f->path);
    return f->d=d;
}

/* ---- packages ---- */
typedef struct { char *name; Span d; } PkFile;
typedef struct { char *path; uint8_t head[0x30]; PkFile *f; size_t n; } Pk;
typedef struct { Pk *k; size_t n, cap; } PkList;
static Pk *pk_add(PkList *l,const char *path,Span d) {
    if (l->n==l->cap) {
        l->cap=l->cap ? l->cap*2 : 256;
        Pk *k=lt_get(l->cap*sizeof(*k));
        if (l->n) memcpy(k,l->k,l->n*sizeof(*k));
        l->k=k;
    }
    Pk *k=&l->k[l->n++]; memset(k,0,sizeof(*k));
    k->path=lt_text("%s",path); memcpy(k->head,at(d,0,0x30),0x30);
    const uint32_t n=r32(d,0x24);
    at(d,0x30,0x30*(uint64_t)n);
    k->f=lt_get((n+(size_t)1)*sizeof(*k->f)); k->n=n;
    for (uint32_t i=0;i<n;++i) {
        const uint64_t e=0x30+0x30*(uint64_t)i;
        k->f[i].d=cut(d,r64(d,e),r64(d,e+8));
        const Span name=cut(d,r64(d,e+16),r64(d,e+24));
        k->f[i].name=lt_text("%.*s",(int)(name.n<900 ? name.n : 900),(char *)name.p);
    }
    return k;
}
static Pk *pk_find(PkList *l,const char *path) { for (size_t i=0;i<l->n;++i) if (!ci_cmp(l->k[i].path,path)) return &l->k[i]; return NULL; }
static Span pk_write(const Pk *k) {
    size_t names=0x30+0x30*k->n, total;
    for (size_t i=0;i<k->n;++i) names+=strlen(k->f[i].name)+1;
    total=names=(names+15)&~(size_t)15;
    for (size_t i=0;i<k->n;++i) total+=(k->f[i].d.n+15)&~(size_t)15;
    Span out={lt_get(total),total};
    memcpy(out.p,k->head,0x30);
    size_t name=0x30+0x30*k->n, data=names;
    for (size_t i=0;i<k->n;++i) {
        const PkFile *f=&k->f[i]; const size_t n=strlen(f->name), e=0x30+0x30*i;
        memcpy(out.p+name,f->name,n);
        w64(out,e,data); w64(out,e+8,f->d.n); w64(out,e+16,name); w64(out,e+24,n); md5(f->name,n,out.p+e+0x20);
        if (f->d.n) memcpy(out.p+data,f->d.p,f->d.n);
        name+=n+1; data+=(f->d.n+15)&~(size_t)15;
    }
    w32(out,0x24,(uint32_t)k->n); w32(out,0x0a,(uint32_t)total);
    return out;
}
static int is_fox(Span d) { return d.n>=20 && !memcmp(d.p,"\xf2""box",4); }

/* a set of 64-bit numbers, each with another one */
typedef struct { uint64_t *k, *v; size_t n, cap; } Map;
static uint64_t *map_at(Map *m,uint64_t key,int add) {
    if (add && 2*(m->n+1)>m->cap) {
        Map b={lt_get((m->cap ? 2*m->cap : 64)*8),lt_get((m->cap ? 2*m->cap : 64)*8),0,m->cap ? 2*m->cap : 64};
        for (size_t i=0;i<m->cap;++i) if (m->k[i]) *map_at(&b,m->k[i],1)=m->v[i];
        *m=b;
    }
    if (!key) return add ? lt_get(sizeof(uint64_t)) : NULL; /* a damaged scene may have nameless things: they are not found again */
    if (!m->cap) return NULL;
    size_t i=(size_t)((key*CK2)>>32)&(m->cap-1);
    while (m->k[i] && m->k[i]!=key) i=(i+1)&(m->cap-1);
    if (!m->k[i]) { if (!add) return NULL; m->k[i]=key; ++m->n; }
    return &m->v[i];
}
/* The next entry of a scene's string table: hash u64, length u32, text. 0 at the end. */
static int fox_string(Span fox,size_t *o,uint64_t *h,Span *text) {
    if (*o+12>fox.n || !(*h=u64(fox.p+*o))) return 0;
    *text=cut(fox,*o+12,r32(fox,*o+8)); *o+=12+text->n;
    return 1;
}
/* `o` becomes `n` (same length) in every name and string, with the hashes of the strings. */
static size_t pk_rename(Pk *k,const char *o,const char *n) {
    size_t count=0;
    if (!strcmp(o,n)) return 0;
    for (size_t i=0;i<k->n;++i) {
        const Span d=k->f[i].d;
        count+=replace((Span){(uint8_t *)k->f[i].name,strlen(k->f[i].name)},o,n);
        if (is_fox(d)) {
            Map swap={0}; Span text; uint64_t h; const size_t table=r32(d,12);
            for (size_t p=table, was=p;fox_string(d,&p,&h,&text);was=p) {
                const Span fresh=span_copy(text);
                if (!replace(fresh,o,n) || strcode_n(text.p,text.n)!=h) continue;
                const uint64_t to=strcode_n(fresh.p,fresh.n);
                *map_at(&swap,h,1)=to; p64(d.p+was,to);
            }
            for (size_t p=0;swap.n && p+8<=table && p+8<=d.n;p+=8) {
                const uint64_t *to=map_at(&swap,u64(d.p+p),0);
                if (to) p64(d.p+p,*to);
            }
        }
        count+=replace(d,o,n);
    }
    return count;
}

/* ---- scenes (.fox2) ---- */
typedef struct { uint64_t name; Span d; int fixed; } Prop;
typedef struct { uint64_t addr, cls; Span head; Prop *p; uint32_t n; int gone; } Ent;
typedef struct { Span fox; size_t start, table; Ent *e; size_t n, cap; } Fox;
enum { FOX_FILE=20, FOX_POINTER=13, FOX_HANDLE=21, FOX_LINK=22 };
static Fox fox_read(Span fox) {
    Fox s={.fox=fox,.start=r32(fox,16),.table=r32(fox,12),.n=r32(fox,8)};
    if (s.n>fox.n/0x40) lt_fail("a scene's entity count is wrong");
    s.cap=s.n; s.e=lt_get((s.n+1)*sizeof(*s.e));
    size_t o=s.start;
    for (size_t i=0;i<s.n;++i) {
        Ent *e=&s.e[i]; const uint32_t fixed=r16(fox,o+0x24), more=r16(fox,o+0x26), first=r32(fox,o+0x28);
        e->addr=r64(fox,o+0x0a); e->cls=r64(fox,o+0x1c); e->n=fixed+more; e->head=span_copy(cut(fox,o,first));
        if (first<0x34) lt_fail("a scene's entity has no head");
        e->p=lt_get((e->n+(size_t)1)*sizeof(*e->p));
        size_t p=o+first;
        for (uint32_t k=0;k<e->n;++k) {
            const uint32_t size=r16(fox,p+14);
            if (size<16) lt_fail("a scene's property is too short");
            e->p[k]=(Prop){r64(fox,p),span_copy(cut(fox,p,size)),k<fixed}; p+=size;
        }
        o=p;
    }
    return s;
}
static Prop *prop(const Ent *e,uint64_t name) { for (uint32_t i=0;i<e->n;++i) if (e->p[i].name==name) return &e->p[i]; return NULL; }
static void ent_write(Grow *out,Ent *e) {
    size_t size[2]={0,0}, count[2]={0,0};
    for (uint32_t i=0;i<e->n;++i) { size[!e->p[i].fixed]+=e->p[i].d.n; ++count[!e->p[i].fixed]; }
    w16(e->head,0x24,(uint32_t)count[0]); w16(e->head,0x26,(uint32_t)count[1]);
    w32(e->head,0x2c,(uint32_t)(e->head.n+size[0])); w32(e->head,0x30,(uint32_t)(e->head.n+size[0]+size[1]));
    gput(out,e->head.p,e->head.n);
    for (int fixed=1;fixed>=0;--fixed) for (uint32_t i=0;i<e->n;++i) if (e->p[i].fixed==fixed) gput(out,e->p[i].d.p,e->p[i].d.n);
}
/* A list property with other rows. */
static void set_rows(Prop *p,const void *rows,size_t n,size_t each) {
    const size_t size=32+((n*each+15)&~(size_t)15);
    if (size>0xffff) lt_fail("a scene's list is too long");
    Span d={lt_get(size),size}; memcpy(d.p,at(p->d,0,32),32);
    if (n) memcpy(d.p+32,rows,n*each);
    w16(d,10,(uint32_t)n); w16(d,14,(uint32_t)size); p->d=d;
}
/* The later games keep the exposure in TimeOfDaySettings, which this game does not have: here it is an entity per group
 * (0 match, 1 scenes), in the same units (exposure_entities). Adds the two behind `address`, and their rows of the list. */
static const char *const exposure_names[]={"PesExposureSettings","PesExposureSettings_Demo","PesExposureSettings_Game","dataSet","exposureCompensation","groupId",
    "initialExposureValue","keyValue","maxExposure","maxLuminanceValue","minExposure","name"};
static void exposure_ents(const Ent *day,uint64_t address,Grow *ents,Grow *rows) {
    static const char *const value[6]={"ExposureCompensation","MinExposure","MaxExposure","KeyValue","MaxLuminanceValue","InitialExposureValue"};
    const Prop *own=prop(day,code("overrideDemoExposure")), *set=prop(day,code("dataSet")); int demo=0;
    for (uint64_t i=32;own && i<48;++i) demo|=r8(own->d,i);
    for (uint32_t group=0;group<2;++group,address+=0x70) {
        const uint64_t name=code(group ? "PesExposureSettings_Demo" : "PesExposureSettings_Game"); uint8_t v[9][16]={{0}}; const size_t from=ents->n;
        ftex_put32(v[0],(uint32_t)name); ftex_put32(v[0]+4,(uint32_t)(name>>32)); ftex_put32(v[2],group);
        if (set) memcpy(v[1],at(set->d,32,16),16);
        for (int i=0;i<6;++i) { const Prop *p=prop(day,code(lt_text("%s%s",group && demo ? "demo" : "game",value[i]))); if (!p) lt_fail("a scene's exposure is not complete"); memcpy(v[3+i],at(p->d,32,16),16); }
        if (rf((Span){v[4],16},0)>rf((Span){v[5],16},0)) { uint8_t t[16]; memcpy(t,v[4],16); memcpy(v[4],v[5],16); memcpy(v[5],t,16); } /* some packs swap them */
        memset(grow(ents,0x40+9*48),0,0x40+9*48); const Span e={ents->p+from,0x40+9*48};
        w16(e,0,0x40); w16(e,2,0x90); memcpy(e.p+6,"ent",3); w64(e,0x0a,address); w64(e,0x1c,code("PesExposureSettings")); w16(e,0x24,9); w32(e,0x28,0x40); w32(e,0x2c,(uint32_t)e.n); w32(e,0x30,(uint32_t)e.n);
        static const char *const names[9]={"name","dataSet","groupId","exposureCompensation","minExposure","maxExposure","keyValue","maxLuminanceValue","initialExposureValue"};
        for (uint32_t i=0;i<9;++i) { const uint64_t o=0x40+48*(uint64_t)i; w64(e,o,code(names[i])); e.p[o+8]=i==0 ? 11 : i==1 ? 21 : i==2 ? 4 : 8; w16(e,o+10,1); w16(e,o+12,32); w16(e,o+14,48); memcpy(e.p+o+32,v[i],16); }
        p64(grow(rows,8),name); p64(grow(rows,8),address);
    }
}
/* A model later games leave out of scenes has a demoGroup, here a kind: this game's tunnel covers have 14 for the one of
 * play and 15 for the one of scenes. Without it players walk through the closed cover of the Allianz Arena's stairs. */
#define NOT_IN_SCENES 6
#define PLAY_ONLY 14
#define SCENES_ONLY 15
/* One property of one value. */
static void one_value(Grow *g,const char *name,int kind,const void *value,size_t n) {
    const size_t from=g->n; memset(grow(g,48),0,48); const Span p={g->p+from,48};
    w64(p,0,code(name)); p.p[8]=(uint8_t)kind; w16(p,10,1); w16(p,12,32); w16(p,14,48); memcpy(p.p+32,value,n);
}
static void put_ent(Grow *g,const char *cls,uint32_t size,uint64_t address,const Grow *props,uint32_t fixed) {
    const size_t from=g->n; memset(grow(g,0x40),0,0x40); const Span e={g->p+from,0x40}; const uint32_t end=(uint32_t)(0x40+props->n);
    w16(e,0,0x40); w16(e,2,size); memcpy(e.p+6,"ent",3); w64(e,0x0a,address); w64(e,0x1c,code(cls)); w16(e,0x24,fixed); w32(e,0x28,0x40); w32(e,0x2c,end); w32(e,0x30,end);
    gput(g,props->p,props->n);
}
/* A matrix of 16 floats, a row per axis and the place last, as size, turn (a quaternion) and place. 0: it has no size. */
static int matrix_parts(const float *m,float size[4],float turn[4],float place[4]) {
    double r[3][3]; memset(size,0,16); memset(place,0,16);
    for (int i=0;i<3;++i) {
        const double n=sqrt((double)m[4*i]*m[4*i]+(double)m[4*i+1]*m[4*i+1]+(double)m[4*i+2]*m[4*i+2]); if (!(n>0) || !isfinite(n)) return 0;
        size[i]=(float)n; place[i]=m[12+i]; for (int k=0;k<3;++k) r[i][k]=m[4*i+k]/n;
    }
    if (r[0][0]*(r[1][1]*r[2][2]-r[1][2]*r[2][1])-r[0][1]*(r[1][0]*r[2][2]-r[1][2]*r[2][0])+r[0][2]*(r[1][0]*r[2][1]-r[1][1]*r[2][0])<0) { size[0]=-size[0]; for (int k=0;k<3;++k) r[0][k]=-r[0][k]; }
    double q[4]={1+r[0][0]-r[1][1]-r[2][2],1-r[0][0]+r[1][1]-r[2][2],1-r[0][0]-r[1][1]+r[2][2],1+r[0][0]+r[1][1]+r[2][2]}; int b=0; /* four times the square of each part */
    for (int i=1;i<4;++i) if (q[i]>q[b]) b=i;
    const double xy=r[0][1]+r[1][0], xz=r[0][2]+r[2][0], yz=r[1][2]+r[2][1], xw=r[1][2]-r[2][1], yw=r[2][0]-r[0][2], zw=r[0][1]-r[1][0], big=q[b];
    const double part[4][4]={{big,xy,xz,xw},{xy,big,yz,yw},{xz,yz,big,zw},{xw,yw,zw,big}};
    for (int i=0;i<4;++i) turn[i]=(float)(part[b][i]/(2*sqrt(big)));
    return 1;
}
/* The later games keep the places of a model's copies as a list of matrices in it (`transforms`). This game does not know
 * the word: it has an entity for each, a Locator, that the model and the scene name. Without them every tree, lamp, car and
 * house around the Allianz Arena stood there once instead of 3,342 times. */
static Span scene_copies(Span fox) {
    static const char *const words[]={"Locator","TransformEntity","children","dataSet","flags","name","owner","parent","pivotTransform","shearTransform","size","transform",
        "transform_rotation_quat","transform_scale","transform_translation"};
    const uint64_t cls=code("StadiumModelArray"), list=code("transforms"), most=(0xffff-32)/16;
    Fox s=fox_read(fox); uint64_t next=0; int any=0; Ent *set=NULL;
    for (size_t i=0;i<s.n;++i) { if (s.e[i].addr>next) next=s.e[i].addr; if (s.e[i].cls==code("DataSet") && !set) set=&s.e[i]; any|=s.e[i].cls==cls && prop(&s.e[i],list); }
    Prop *rows=set ? prop(set,code("dataList")) : NULL; if (!any || !rows) return fox;
    Grow ents={0}, text={0}, all={0}; uint32_t made=0, left_out=0; const uint32_t had=r16(rows->d,10);
    gput(&all,at(rows->d,32,16*(uint64_t)had),16*(size_t)had); next=(next+0xff)&~(uint64_t)0xf;
    for (size_t i=0;i<s.n;++i) {
        Ent *e=&s.e[i]; Prop *t=e->cls==cls ? prop(e,list) : NULL, *own=t ? prop(e,code("locators")) : NULL; if (!t) continue;
        const uint32_t n=r16(t->d,10), from=r16(t->d,12); Grow named={0}; const uint32_t first=own ? r16(own->d,10) : 0;
        if (n && (!own || t->d.p[8]!=18)) lt_fail("the copies of a model are not understood");
        if (first) gput(&named,at(own->d,32,8*(uint64_t)first),8*(size_t)first);
        for (uint32_t k=0;k<n;++k) {
            float m[16], size[4], turn[4], place[4]; memcpy(m,at(t->d,from+64*(uint64_t)k,64),64);
            if (!matrix_parts(m,size,turn,place)) continue;
            if (all.n/16>=most) { ++left_out; continue; }
            const uint64_t locator=next, where=next+0x70, none[2]={0,0}, shown=7; next+=0xe0; const char *name=lt_text("Locator_copy_%05u",made); const uint64_t called=code(name);
            Grow p={0}, q={0}; const Prop *home=prop(e,code("dataSet"));
            one_value(&p,"name",11,&called,8); one_value(&p,"dataSet",FOX_HANDLE,home ? at(home->d,32,8) : (const uint8_t *)none,8); one_value(&p,"parent",FOX_HANDLE,none,8);
            one_value(&p,"transform",FOX_POINTER,&where,8); one_value(&p,"shearTransform",FOX_POINTER,none,8); one_value(&p,"pivotTransform",FOX_POINTER,none,8);
            const size_t empty=p.n; memset(grow(&p,32),0,32); const Span kids={p.p+empty,32}; w64(kids,0,code("children")); kids.p[8]=FOX_HANDLE; kids.p[9]=3; w16(kids,12,32); w16(kids,14,32);
            one_value(&p,"flags",5,&shown,4); one_value(&p,"size",8,none,4); put_ent(&ents,"Locator",0x140,locator,&p,9);
            one_value(&q,"owner",FOX_HANDLE,&locator,8); one_value(&q,"transform_scale",14,size,16); one_value(&q,"transform_rotation_quat",16,turn,16); one_value(&q,"transform_translation",14,place,16);
            put_ent(&ents,"TransformEntity",0x60,where,&q,4);
            p64(grow(&named,8),locator); p64(grow(&all,8),called); p64(grow(&all,8),locator);
            p64(grow(&text,8),called); g32(&text,(uint32_t)strlen(name)); gput(&text,name,strlen(name)); ++made;
        }
        if (named.n>8*(size_t)first) set_rows(own,named.p,named.n/8,8);
        uint32_t keep=0; for (uint32_t j=0;j<e->n;++j) if (e->p[j].name!=list) e->p[keep++]=e->p[j];
        e->n=keep;
    }
    if (made) set_rows(rows,all.p,all.n/16,16);
    if (left_out) printf("Sidest: %u copies of models are left out: this game's scenes hold %u things\n",left_out,(uint32_t)most);
    Grow out={0}; gput(&out,at(fox,0,s.start),s.start);
    for (size_t i=0;i<s.n;++i) ent_write(&out,&s.e[i]);
    gput(&out,ents.p,ents.n); const size_t table=out.n; size_t end=s.table; Span word; uint64_t h; Map have={0};
    while (fox_string(fox,&end,&h,&word)) map_at(&have,h,1);
    gput(&out,at(fox,s.table,end-s.table),end-s.table); gput(&out,text.p,text.n);
    for (size_t i=0;made && i<sizeof(words)/sizeof(*words);++i) if (!map_at(&have,code(words[i]),0)) { p64(grow(&out,8),code(words[i])); g32(&out,(uint32_t)strlen(words[i])); gput(&out,words[i],strlen(words[i])); }
    gput(&out,fox.p+end,fox.n-end);
    ftex_put32(out.p+8,(uint32_t)s.n+2*made); ftex_put32(out.p+12,(uint32_t)table);
    return (Span){out.p,out.n};
}
/* Classes newer than this game's become its own version, bounce light goes (fox2_older). */
static Span scene_older(Span fox) {
    static const char *const drop_model[]={"demoGroup","customBits",NULL}, *const drop_enlighten[]={"demoGroup","customBits","guid","enlightenQuality",
        "enlightenModelType","outputPixelSize","clusterSize","simpMaxDistance","simpMaxInitialNormalDeviation","simpMaxGeneralNormalDeviation",
        "simpExpansionFactor","simpSignificantAreaRatio",NULL};
    static const char *const no_class[]={"EnlightenProbeSet","EnlightenSystemContainer","TimeOfDay","TimeOfDaySettings","GrShadowSettings","AtmosphericFogParams"};
    const struct { uint64_t cls, to; uint32_t version, size; const char *const *drop; } older[3]={
        {code("StadiumModel"),code("StadiumModel"),2,0x190,drop_model}, {code("StadiumModelArray"),code("StadiumModelArray"),0,0x1a0,drop_model},
        {code("EnlightenStadiumModel"),code("StadiumModel"),2,0x190,drop_enlighten}};
    const uint64_t transform=code("transform"), list=code("dataList");
    const Span given=fox; fox=scene_copies(fox); Fox s=fox_read(fox); Map gone={0}; int changed=fox.p!=given.p, added=0, exposed=0; const Ent *day=NULL; uint64_t top=0; Grow ents={0}, more={0};
    for (size_t i=0;i<s.n;++i) for (size_t k=0;k<sizeof(no_class)/sizeof(*no_class);++k) if (s.e[i].cls==code(no_class[k])) {
        const Prop *t=prop(&s.e[i],transform);
        map_at(&gone,s.e[i].addr,1);
        if (t && r64(t->d,32)) map_at(&gone,r64(t->d,32),1);
    }
    changed|=gone.n>0;
    for (size_t i=0;i<s.n;++i) {
        if (s.e[i].addr>top) top=s.e[i].addr;
        exposed|=s.e[i].cls==code("PesExposureSettings");
        if (s.e[i].cls==code("TimeOfDaySettings")) day=&s.e[i];
    }
    if (day && !exposed && prop(day,code("demoKeyValue"))) exposure_ents(day,(top+0xff)&~(uint64_t)0xf,&ents,&more);
    Grow out={0}; uint32_t left=0;
    gput(&out,at(fox,0,s.start),s.start);
    for (size_t i=0;i<s.n;++i) {
        Ent *e=&s.e[i];
        if (map_at(&gone,e->addr,0)) continue;
        ++left;
        for (int k=0;k<3;++k) if (e->cls==older[k].cls && (older[k].to!=e->cls || r16(e->head,0x1a)>older[k].version)) {
            if (older[k].to!=e->cls || k==1) w16(e->head,2,older[k].size);
            w16(e->head,0x1a,older[k].version); w64(e->head,0x1c,older[k].to);
            uint32_t n=0; const Prop *group=prop(e,code("demoGroup")); Prop *kind=prop(e,code("kind"));
            if (group && kind && r32(group->d,32)==NOT_IN_SCENES) { kind->d=span_copy(kind->d); w32(kind->d,32,PLAY_ONLY); }
            for (uint32_t j=0;j<e->n;++j) {
                int drop=0;
                for (const char *const *d=older[k].drop;*d;++d) drop|=e->p[j].name==code(*d);
                if (!drop) e->p[n++]=e->p[j];
            }
            e->n=n; changed=1; added|=older[k].to!=older[k].cls;
            break;
        }
        Prop *l=gone.n ? prop(e,list) : NULL;
        if (l) {
            const uint32_t n=r16(l->d,10); uint32_t keep=0; uint8_t *rows=lt_get(16*(size_t)n+more.n+1);
            for (uint32_t j=0;j<n;++j) if (!map_at(&gone,r64(l->d,40+16*j),0)) memcpy(rows+16*keep++,at(l->d,32+16*j,16),16);
            if (more.n) { memcpy(rows+16*keep,more.p,more.n); keep+=(uint32_t)(more.n/16); }
            set_rows(l,rows,keep,16);
        }
        ent_write(&out,e);
    }
    if (!changed) return fox;
    if (ents.n) { gput(&out,ents.p,ents.n); left+=(uint32_t)(more.n/16); }
    const size_t table=out.n; size_t end=s.table; Span text; uint64_t h; int known=0; Map have={0};
    while (fox_string(fox,&end,&h,&text)) { known|=h==code("StadiumModel"); map_at(&have,h,1); }
    gput(&out,at(fox,s.table,end-s.table),end-s.table);
    for (size_t i=0;ents.n && i<sizeof(exposure_names)/sizeof(*exposure_names);++i) if (!map_at(&have,code(exposure_names[i]),0)) { const uint32_t n=(uint32_t)strlen(exposure_names[i]); p64(grow(&out,8),code(exposure_names[i])); g32(&out,n); gput(&out,exposure_names[i],n); map_at(&have,code(exposure_names[i]),1); }
    if (added && !known) { p64(grow(&out,8),code("StadiumModel")); g32(&out,12); gput(&out,"StadiumModel",12); }
    gput(&out,fox.p+end,fox.n-end);
    ftex_put32(out.p+8,left); ftex_put32(out.p+12,(uint32_t)table);
    return (Span){out.p,out.n};
}
/* A cover closed in a match and open in scenes: what the closed one is made of (`hidden`, by the hash of the file's path)
 * goes, and what shows only in scenes is of the kind `always`. The later game has the closed one hidden from the start (flag
 * bit 0) and shows it for play. Here both show at once, and nothing found hides the closed one in a scene. */
static Span scene_uncovered(Span fox,uint32_t always,Map *hidden) {
    const Fox s=fox_read(fox); Map seen={0}, off={0}; int closed=0;
    for (size_t i=0;i<s.n;++i) if (s.e[i].cls==code("StadiumModel")) {
        const Prop *kind=prop(&s.e[i],code("kind")), *flags=prop(&s.e[i],code("flags")), *file=prop(&s.e[i],code("modelFile")); if (!kind || !flags || !file) continue;
        const int shown=r32(flags->d,32)&1; map_at(shown ? &seen : &off,r64(file->d,32),1); closed|=!shown && r32(kind->d,32)==PLAY_ONLY;
    }
    if (!closed) return fox;
    for (size_t i=0;i<off.cap;++i) if (off.k[i] && !map_at(&seen,off.k[i],0)) map_at(hidden,off.k[i],1);
    Grow out={0}; gput(&out,at(fox,0,s.start),s.start);
    for (size_t i=0;i<s.n;++i) {
        const Prop *kind=s.e[i].cls==code("StadiumModel") ? prop(&s.e[i],code("kind")) : NULL;
        if (kind && r32(kind->d,32)==SCENES_ONLY) w32(kind->d,32,always);
        ent_write(&out,&s.e[i]);
    }
    const size_t table=out.n; gput(&out,at(fox,s.table,fox.n-s.table),fox.n-s.table); ftex_put32(out.p+12,(uint32_t)table);
    return (Span){out.p,out.n};
}
/* Skeletons (.ask) of version 2 as version 1 (ask_older). */
static Span ask_older(Span d) {
    if (d.n<8 || r32(d,0)!=2) return d;
    const uint32_t n=r32(d,4); const uint64_t turns=(16+28*(uint64_t)n+15)&~15ull, names=turns+16*(uint64_t)n;
    Grow out={0}; at(d,names,0);
    g32(&out,1); g32(&out,n);
    for (uint32_t i=0;i<n;++i) {
        const uint64_t o=16+28*(uint64_t)i;
        g32(&out,r32(d,o)); g32(&out,(uint32_t)(8+44*n+(r32(d,o+4)+o+4-names)-(12+44*i)));
        gput(&out,at(d,o+8,20),20); gput(&out,at(d,turns+16*(uint64_t)i,16),16);
    }
    gput(&out,d.p+names,d.n-names);
    return (Span){out.p,out.n};
}

/* ---- seats (crowd_ends, plain_shares) ---- */
typedef struct { int side; uint64_t at; } Seat;
static Seat *seats(Span d,size_t *n) {
    Grow g={0};
    for (int s=0;s<12;++s) {
        const uint32_t sec=r32(d,8+4*(uint64_t)s);
        for (uint32_t a=0, areas=sec ? r16(d,sec+2) : 0;a<areas;++a) {
            const uint64_t area=r32(d,sec+4+4*(uint64_t)a);
            for (uint32_t i=0, blocks=r32(d,area+24);i<blocks;++i) { const Seat b={(int)r8(d,sec),area+28+0x60*(uint64_t)i+8}; at(d,b.at,8); gput(&g,&b,sizeof(b)); }
        }
    }
    *n=g.n/sizeof(Seat);
    return (Seat *)(void *)g.p;
}
static Span plain_shares(Span d) {
    if (r32(d,0)>=8) return d;
    size_t n; const Seat *b=seats(d,&n); const Span out=span_copy(d);
    for (size_t i=0;i<n;++i) for (int k=0;k<2;++k) { const double v=rf(d,b[i].at+4*k); if (v>=2) wf(out,b[i].at+4*k,v-(v>=4 ? 4 : 2)); }
    return out;
}
static double clampd(double v,double lo,double hi) { return v<lo ? lo : v>hi ? hi : v; }
static Span crowd_ends(Span raw) {
    static const uint8_t away[8]={1<<3,1<<2,1<<1,1<<0,1<<1|1<<3,1<<0|1<<3,1<<1|1<<2,1<<0|1<<2};
    const Span d=plain_shares(raw), out=span_copy(d);
    size_t n; const Seat *b=seats(d,&n); const uint32_t first=r32(d,0); uint32_t best=0; long low=-1;
    for (uint32_t a=0;a<8;++a) {
        long cost=0;
        for (size_t i=0;i<n;++i) cost+=rf(d,b[i].at)<0.499 && !(away[a]>>b[i].side&1);
        cost=cost*4+(a!=first)*2+(a>=4);
        if (low<0 || cost<low) { low=cost; best=a; }
    }
    w32(out,0,best);
    const int end=r32(d,4) ? 2 : 3;
    for (size_t i=0;i<n;++i) {
        const double one=rf(d,b[i].at), two=rf(d,b[i].at+4);
        if (!(away[best]>>b[i].side&1) && one<0.499) wf(out,b[i].at,clampd(1-one,0.6,0.9));
        if (b[i].side==end) { if (two>0.401) wf(out,b[i].at+4,clampd(1-two,0.1,0.4)); }
        else if (b[i].side==5-end && two<0.499) wf(out,b[i].at+4,clampd(1-two,0.6,0.9));
    }
    return out;
}

/* ---- models (.fmdl) ---- */
typedef struct { int has; uint32_t count, row; uint64_t at; } Block;
typedef struct { Span m; uint32_t n0, n1, s0, z0, s1, z1; Block b[24]; struct { int has; uint32_t row, off, size; } s[8]; } Fm;
static Fm fm_read(Span m) {
    Fm f={.m=m,.n0=r32(m,0x20),.n1=r32(m,0x24),.s0=r32(m,0x28),.z0=r32(m,0x2c),.s1=r32(m,0x30),.z1=r32(m,0x34)};
    for (uint32_t i=0;i<f.n0;++i) {
        const uint32_t row=0x40+8*i, id=r16(m,row);
        if (id<24) f.b[id]=(Block){1,r16(m,row+2),row,(uint64_t)f.s0+r32(m,row+4)};
    }
    for (uint32_t i=0;i<f.n1;++i) {
        const uint32_t row=0x40+8*f.n0+12*i, id=r32(m,row);
        if (id<8 && !f.s[id].has) { f.s[id].has=1; f.s[id].row=row; f.s[id].off=r32(m,row+4); f.s[id].size=r32(m,row+8); }
    }
    return f;
}
static Span fm_name(const Fm *f,uint32_t i) {
    const uint64_t r=f->b[12].at+8*(uint64_t)i;
    if (!f->b[12].has || !f->s[3].has) lt_fail("a model has no names");
    return cut(f->m,(uint64_t)f->s1+f->s[3].off+r32(f->m,r+4),r16(f->m,r+2));
}
static int fm_empty(Span m) { if (!m.n) return 1; if (m.n<0x40 || memcmp(m.p,"FMDL",4)) return 0; const Fm f=fm_read(m); return !f.b[3].count; }
static Span fm_invisible(Span m) {
    const Fm f=fm_read(m); const Span out=span_copy(m);
    for (uint32_t i=0;i<f.b[14].count;++i) {
        const uint64_t e=f.b[14].at+16*(uint64_t)i;
        if (r32(m,e)==1) { const uint32_t n=r32(m,e+4); memset(at(out,(uint64_t)f.s1+f.s[2].off+r32(m,e+8),n),0,n); }
    }
    return out;
}
/* names that may grow: records (block 12) and text (section 3) */
typedef struct { Grow rec, text; } Names;
static Names names_of(const Fm *f) {
    Names n={0};
    gput(&n.rec,at(f->m,f->b[12].at,8*(uint64_t)f->b[12].count),8*(size_t)f->b[12].count);
    gput(&n.text,at(f->m,(uint64_t)f->s1+f->s[3].off,f->s[3].size),f->s[3].size);
    return n;
}
static Span name_at(const Names *n,uint32_t i) { const Span rec={n->rec.p,n->rec.n}, text={n->text.p,n->text.n}; return cut(text,r32(rec,8*(uint64_t)i+4),r16(rec,8*(uint64_t)i+2)); }
static uint32_t name_index(Names *n,const char *s) {
    const uint32_t count=(uint32_t)(n->rec.n/8), size=(uint32_t)strlen(s);
    for (uint32_t i=0;i<count;++i) if (same(name_at(n,i),s)) return i;
    g16(&n->rec,3); g16(&n->rec,size); g32(&n->rec,(uint32_t)n->text.n); gput(&n->text,s,size+1);
    return count;
}
/* The model with new materials: blocks 6, 7, 8 and 12 and the text anew, `more` values (a multiple of 64 floats, so that the
 * vertices keep their place) behind the others. */
static Span fm_put(Span m,const Fm *f,Span mats,const Grow *shown,const Grow *links,const Grow *pairs,const Names *nm,const Grow *more) {
    Grow out={0}, tail={0}; gput(&out,at(m,0,f->s1),f->s1);
    memcpy(out.p+f->b[4].at,mats.p,mats.n);
    for (uint32_t i=0;i<f->n0;++i) {
        const uint32_t id=r16(m,0x40+8*(uint64_t)i); const Grow *g=id==6 ? shown : id==7 ? links : id==8 ? pairs : id==12 ? &nm->rec : NULL;
        if (!g) continue;
        gpad(&out); ftex_put16(out.p+0x42+8*i,(uint32_t)(g->n/(id==12 ? 8 : 4))); ftex_put32(out.p+0x44+8*i,(uint32_t)(out.n-f->s0)); gput(&out,g->p,g->n);
    }
    gpad(&out); const uint32_t s1=(uint32_t)out.n;
    for (uint32_t i=0;i<f->n1;++i) {
        const uint64_t row=0x40+8*(uint64_t)f->n0+12*(uint64_t)i; const uint32_t id=r32(m,row), from=(uint32_t)tail.n;
        if (id==3) gput(&tail,nm->text.p,nm->text.n); else gput(&tail,at(m,(uint64_t)f->s1+r32(m,row+4),r32(m,row+8)),r32(m,row+8));
        if (id==0) { gput(&tail,more->p,more->n); if (more->n%256) memset(grow(&tail,256-more->n%256),0,256-more->n%256); }
        ftex_put32(out.p+row,id); ftex_put32(out.p+row+4,from); ftex_put32(out.p+row+8,(uint32_t)tail.n-from);
        if (id!=3) gpad(&tail);
    }
    ftex_put32(out.p+0x2c,s1-f->s0); ftex_put32(out.p+0x30,s1); ftex_put32(out.p+0x34,(uint32_t)tail.n);
    gput(&out,tail.p,tail.n);
    return (Span){out.p,out.n};
}
/* Meshes that show a material of `glows` are drawn with the see-through ones. This game does that with every unlit material of
 * its own (some 300 meshes); among the solid ones it takes the picture for a surface and lights it, so nothing glows. */
#define SEE_THROUGH 0x410u
static Span fm_see_through(Span m,const uint8_t *glows) {
    const Fm f=fm_read(m);
    for (uint32_t i=0;i<f.b[3].count;++i) { const uint64_t o=f.b[3].at+0x30*(uint64_t)i; const uint32_t mat=r16(m,o+4); if (mat<f.b[4].count && glows[mat]) w32(m,o,r32(m,o)|SEE_THROUGH); }
    return m;
}
/* The brightest a glow gets: at the exposure of the surroundings at night, 1/128, a picture's full colour is just past white.
 * The later game's glow of 5000 is 39 times white there; its tone curve keeps that red, here it turned pink. */
#define GLOW_MOST 160.0f
/* Some packs have models whose last few bytes, the zeros after the names, are missing. */
static Span fm_whole(Span m) {
    const uint64_t end=(uint64_t)r32(m,0x30)+r32(m,0x34); if (end<=m.n || end>m.n+16) return m;
    const Span out={lt_get((size_t)end),(size_t)end}; memset(out.p,0,out.n); memcpy(out.p,m.p,m.n); return out;
}
/* Glowing materials as this game's unlit one that shows a picture as it is (fmdl_glow). Its ConstantSRGB darkens the
 * picture first, and with that the red shell of the Allianz Arena was dull but for its brightest rows. */
static Span fm_glow(Span m) {
    m=fm_whole(m); const Fm f=fm_read(m); static const int need[]={4,6,7,8,12};
    for (int i=0;i<5;++i) if (!f.b[need[i]].has) return m;
    if (!f.s[0].has || !f.s[3].has || f.s[3].off+f.s[3].size!=f.z1) return m;
    Names nm=names_of(&f); Grow links={0}, pairs={0}, more={0}; int unlit=-1; static const float ones[4]={1,1,1,1}, most[4]={GLOW_MOST,0,0,0}; gput(&more,ones,16); gput(&more,most,16);
    const Span mats=span_copy(cut(m,f.b[4].at,16*(uint64_t)f.b[4].count));
    gput(&links,at(m,f.b[7].at,4*(uint64_t)f.b[7].count),4*(size_t)f.b[7].count);
    gput(&pairs,at(m,f.b[8].at,4*(uint64_t)f.b[8].count),4*(size_t)f.b[8].count);
    const uint32_t white=f.s[0].size/16; uint8_t *glows=lt_get(f.b[4].count+(size_t)1); memset(glows,0,f.b[4].count+(size_t)1);
    for (uint32_t i=0;i<f.b[4].count;++i) {
        const uint64_t e=16*(uint64_t)i+4; const Span p={pairs.p,pairs.n}, l={links.p,links.n};
        const Span variant=name_at(&nm,r16(p,4*(uint64_t)r16(mats,e)+2));
        const int scroll=same(variant,"fox3DDF_GGX_Emissive_UVScroll");
        if (!scroll && !same(variant,"fox3DDF_GGX_Emissive")) continue;
        long glow=-1, level=-1, base=-1;
        for (uint32_t k=0;k<r8(mats,e+2);++k) {
            const uint64_t o=4*(uint64_t)(r16(mats,e+4)+k); const Span s=name_at(&nm,r16(l,o));
            if (same(s,"EmissiveMap_Tex_LIN")) glow=(long)r16(l,o+2);
            if (same(s,"Base_Tex_SRGB")) base=(long)r16(l,o+2);
        }
        for (uint32_t k=0;k<r8(mats,e+3);++k) { const uint64_t o=4*(uint64_t)(r16(mats,e+6)+k); if (same(name_at(&nm,r16(l,o)),"EmissiveIntensity")) level=(long)r16(l,o+2); }
        if (glow<0 || level<0 || (scroll && r32(m,f.b[6].at+4*(uint64_t)glow)!=r32(m,f.b[6].at+4*(uint64_t)(base<0 ? glow : base)))) continue;
        if (unlit<0) {
            unlit=(int)(pairs.n/4);
            const uint32_t a=name_index(&nm,"fox_3dfw_constant"), b=name_index(&nm,"fox3DFW_Constant");
            g16(&pairs,a); g16(&pairs,b);
        }
        if (rf(m,(uint64_t)f.s1+f.s[0].off+16*(uint64_t)level)>GLOW_MOST) level=(long)white+1;
        const uint32_t first=(uint32_t)(links.n/4);
        w16(mats,e,(uint32_t)unlit); *at(mats,e+2,1)=1; *at(mats,e+3,1)=2; w16(mats,e+4,first); w16(mats,e+6,first+1);
        const uint32_t row[6]={name_index(&nm,"Mask_Tex_LIN"),(uint32_t)glow,name_index(&nm,"SelfColor"),white,name_index(&nm,"SelfColorIntensity"),(uint32_t)level};
        for (int k=0;k<6;++k) g16(&links,row[k]);
        glows[i]=1;
    }
    if (unlit<0) return m;
    return fm_see_through(fm_put(m,&f,mats,NULL,&links,&pairs,&nm,&more),glows);
}
/* A later pitch in the surroundings shows its second picture, the grass (fmdl_far_pitch). */
static Span fm_far_pitch(Span m) {
    const Fm f=fm_read(m); Span out=m;
    if (!f.s[3].has || !f.b[4].has || !f.b[7].has || !f.b[8].has || !f.b[12].has) return m;
    for (uint32_t i=0;i<f.b[4].count;++i) {
        const uint64_t e=f.b[4].at+16*(uint64_t)i+4; uint64_t slot[2]={0,0};
        if (!same(fm_name(&f,r16(m,f.b[8].at+4*(uint64_t)r16(m,e)+2)),"pes3DDF_Pitch2020")) continue;
        for (uint32_t k=0;k<r8(m,e+2);++k) {
            const uint64_t o=f.b[7].at+4*(uint64_t)(r16(m,e+4)+k); const Span s=fm_name(&f,r16(m,o));
            if (same(s,"Base_Tex_SRGB")) slot[0]=o+2;
            if (same(s,"Base_Tex_2_SRGB")) slot[1]=o+2;
        }
        if (slot[0] && slot[1]) { if (out.p==m.p) out=span_copy(m); w16(out,slot[0],r16(m,slot[1])); }
    }
    return out;
}
/* Mesh entries with a group the model does not have go to its first one (fmdl_groups). */
static Span fm_groups(Span m) {
    const Fm f=fm_read(m); Span out=m;
    for (uint32_t i=0;f.b[1].count && i<f.b[2].count;++i) {
        const uint64_t o=f.b[2].at+32*(uint64_t)i+4;
        if (r16(m,o)>=f.b[1].count) { if (out.p==m.p) out=span_copy(m); w16(out,o,0); }
    }
    return out;
}
/* Shader names: {name, this game's family, variant, the name is a later game's}. From fl_stadium.py. */
static const struct { const char *name, *family, *variant; int later; } fm_shader_names[]={
    {"fox3DDF_GGX_LayerSRGBBl","fox_3ddf_layer","fox3DDF_Blin_LayerSRGBBl_LNM",1},
    {"pes3DDF_Pitch2020","fox_3ddf_basic_nrmuv","fox3DDF_Blin",1},
    {"fox3DDF_GGX_SubNorm","fox_3ddf_ggx_nrmuv","fox3DDF_GGX_LNM",1},
    {"fox3DDF_GGX_Emissive","fox_3ddf_ggx_nrmuv","fox3DDF_GGX_LNM",1},
    {"fox3DDF_GGX_Emissive_UVScroll","fox_3ddf_ggx_nrmuv","fox3DDF_GGX_LNM",1},
    {"fox3DDF_GGX_NrmUV_LR","fox_3ddf_ggx_nrmuv","fox3DDF_GGX_LNM",1},
    {"pes3DDC_Adjust_GGX","pes_3ddc_adjust","pes3DDC_Adjust_LNM",1},
    {"pes3DDC_Adjust_110_GGX","pes_3ddc_adjust","pes3DDC_Adjust_110_LNM",1},
    {"fox3DDF_GGX_SubNorm_LR","fox_3ddf_ggx_nrmuv","fox3DDF_GGX_LNM",1},
    {"fox3DDF_GGX_TexAnim_NC","fox_3ddf_ggx_nrmuv","fox3DDF_GGX_NC_LNM",1},
    {"fox3DDC_GGX","fox_3ddc_basic","fox3DDC_Blin_LNM",1},
    {"fox3DDC_GGX_AlphaMask","fox_3ddc_basic","fox3DDC_Blin_LNM",1},
    {"pes3DDC_Puddle_GGX","pes_3ddc_puddle","pes3DDC_Puddle_LNM",1},
    {"pes3DFW_Glass2","pes_3dfw_glass","pes3DFW_Glass_LNM",1},
    {"pes3DFW_Glass2_NrmUV","pes_3dfw_glass_nrmuv","pes3DFW_Glass_NrmUV_LNM",1},
    {"pes3DFW_Glass2_ShadowLayer_ShadowUV","pes_3dfw_glass","pes3DFW_Glass_LNM",1},
    {"pes3DFW_Glass3_NrmUV","fox_3dfw_glass_commonref","fox3DFW_Glass_CommonRef_LNM",1},
    {"fox3DDF_Blin_Translucent_SubTrm","fox_3ddf_translucent","fox3DDF_Blin_Translucent_LNM",1},
    {"fox3DDF_GGX_LayerBl_MaskUV","fox_3ddf_layer_maskuv","fox3DDF_Blin_LayerBl_MaskUV_LNM",1},
    {"pes3DFW_Glass3","fox_3dfw_glass_commonref","fox3DFW_Glass_CommonRef_LNM",1},
    {"fox3DDF_GGX_LayerMul","fox_3ddf_layer","fox3DDF_Blin_LayerMul_LNM",1},
    {"fox3DDF_GGX_LayerBl_SubNorm_MaskUV","fox_3ddf_layer_subnorm_maskuv","fox3DDF_Blin_LayerBl_SubNorm_MaskUV_LNM",1},
    {"pes3DDC_Adjust_100_GGX","pes_3ddc_adjust","pes3DDC_Adjust_100_LNM",1},
    {"fox3DDF_Blin_LayerSRGBBl","fox_3ddf_layer","fox3DDF_Blin_LayerSRGBBl_LNM",0},
    {"fox3DDF_Blin","fox_3ddf_basic_nrmuv","fox3DDF_Blin",0},
    {"fox3DDF_Blin_LNM","fox_3ddf_basic_nrmuv","fox3DDF_Blin_LNM",0},
    {"fox3DDF_GGX","fox_3ddf_ggx_nrmuv","fox3DDF_GGX_LNM",0},
    {"fox3DDF_GGX_LNM","fox_3ddf_ggx_nrmuv","fox3DDF_GGX_LNM",0},
    {"fox3DDF_GGX_NC","fox_3ddf_ggx_nrmuv","fox3DDF_GGX_NC_LNM",0},
    {"fox3DDF_Blin_4MT","fox_3ddf_basic_multimt","fox3DDF_Blin_4MT_LNM",0},
    {"fox3DDF_Blin_Translucent","fox_3ddf_translucent","fox3DDF_Blin_Translucent_LNM",0},
    {"fox3DFW_Constant","fox_3dfw_constant","fox3DFW_Constant",0},
    {"fox3DFW_ConstantSRGB","fox_3dfw_constant_srgb","fox3DFW_ConstantSRGB",0},
    {"pes3DFW_GlassColor","pes_3dfw_glass","pes3DFW_GlassColor_LNM",0},
    {"pes3DFW_GlassColor_LNM","pes_3dfw_glass","pes3DFW_GlassColor_LNM",0},
    {"pes3DDC_Adjust","pes_3ddc_adjust","pes3DDC_Adjust_LNM",0},
    {"pes3DDC_Adjust_100","pes_3ddc_adjust","pes3DDC_Adjust_100_LNM",0},
    {"pes3DDC_Adjust_110","pes_3ddc_adjust","pes3DDC_Adjust_110_LNM",0},
    {"fox3DDF_Blin_NC_LNM","fox_3ddf_basic_nrmuv","fox3DDF_Blin_NC_LNM",0},
    {"fox3DDF_Blin_LayerBl_SubNorm_MaskUV","fox_3ddf_layer_subnorm_maskuv","fox3DDF_Blin_LayerBl_SubNorm_MaskUV_LNM",0},
    {"pes3DFW_Constant_SRGB_Bill","pes_3dfw_const_srgb_bill","pes3DFW_Constant_SRGB_Bill",0},
    {"pes3DFW_Glass","pes_3dfw_glass","pes3DFW_Glass_LNM",0},
    {"pes3DFW_Glass_NrmUV","pes_3dfw_glass_nrmuv","pes3DFW_Glass_NrmUV_LNM",0},
    {"fox3DDC_Blin","fox_3ddc_basic","fox3DDC_Blin_LNM",0},
    {"fox3DDF_Blin_NC","fox_3ddf_basic_nrmuv","fox3DDF_Blin_NC_LNM",0},
    {"fox3DDF_Blin_Translucent_NC","fox_3ddf_translucent","fox3DDF_Blin_Translucent_NC_LNM",0},
    {"pes3DDC_Puddle","pes_3ddc_puddle","pes3DDC_Puddle_LNM",0},
    {"fox3DDF_Blin_LayerMul","fox_3ddf_layer","fox3DDF_Blin_LayerMul_LNM",0},
    {"fox3DFW_Glass_CommonRef","fox_3dfw_glass_commonref","fox3DFW_Glass_CommonRef_LNM",0},
    {"fox3DDF_Blin_LayerBl_MaskUV","fox_3ddf_layer_maskuv","fox3DDF_Blin_LayerBl_MaskUV_LNM",0},
};
static Span fm_shaders(Span m) {
    const Fm f=fm_read(m);
    if (!f.b[8].has || !f.b[12].has || !f.s[3].has || f.s[3].off+f.s[3].size!=f.z1) return m;
    Names nm=names_of(&f); Grow set={0};
    for (uint32_t i=0;i<f.b[8].count;++i) {
        const uint64_t o=f.b[8].at+4*(uint64_t)i; const Span a=name_at(&nm,r16(m,o)), b=name_at(&nm,r16(m,o+2));
        int twice=a.n && a.n==b.n;
        for (size_t k=0;twice && k<a.n;++k) twice=lower(a.p[k])==lower(b.p[k]);
        for (size_t k=0;k<sizeof(fm_shader_names)/sizeof(*fm_shader_names);++k) {
            if (!same(b,fm_shader_names[k].name) || !(fm_shader_names[k].later || twice)) continue;
            const uint32_t fam=name_index(&nm,fm_shader_names[k].family), var=name_index(&nm,fm_shader_names[k].variant);
            g32(&set,(uint32_t)o); g16(&set,fam); g16(&set,var);
            break;
        }
    }
    if (!set.n) return m;
    Grow out={0}; gput(&out,at(m,0,(uint64_t)f.s0+f.z0),(size_t)f.s0+f.z0);
    for (size_t i=0;i<set.n;i+=8) memcpy(at((Span){out.p,out.n},ftex_u32(set.p+i),4),set.p+i+4,4);
    gpad(&out); ftex_put16(out.p+f.b[12].row+2,(uint32_t)(nm.rec.n/8)); ftex_put32(out.p+f.b[12].row+4,(uint32_t)(out.n-f.s0));
    gput(&out,nm.rec.p,nm.rec.n); gpad(&out);
    const uint32_t s1=(uint32_t)out.n;
    gput(&out,at(m,f.s1,f.s[3].off),f.s[3].off); gput(&out,nm.text.p,nm.text.n);
    ftex_put32(out.p+f.s[3].row+8,(uint32_t)nm.text.n);
    ftex_put32(out.p+0x2c,s1-f.s0); ftex_put32(out.p+0x30,s1); ftex_put32(out.p+0x34,(uint32_t)(f.s[3].off+nm.text.n));
    return (Span){out.p,out.n};
}
static Span fm_no_bones(Span m) {
    const Fm f=fm_read(m); Span out=m;
    if (f.b[5].has) return m;
    for (uint32_t i=0;i<f.b[3].count;++i) { const uint64_t o=f.b[3].at+0x30*(uint64_t)i+6; if (r16(m,o)) { if (out.p==m.p) out=span_copy(m); w16(out,o,0); } }
    return out;
}
/* One detail level becomes the 8 every stadium model of this game has (fmdl_lod8). */
static Span fm_lod8(Span m) {
    const Fm f=fm_read(m);
    if (!f.b[2].has || !f.b[3].has || !f.b[16].has || !f.b[17].has || !f.b[20].has || r32(m,f.b[16].at)!=1) return m;
    Grow out={0}; gput(&out,at(m,0,(uint64_t)f.s0+f.z0),(size_t)f.s0+f.z0); gpad(&out);
    const size_t faces=out.n;
    for (uint32_t i=0;i<f.b[3].count;++i) { const uint8_t *row=at(m,f.b[17].at+8*r64(m,f.b[3].at+0x30*(uint64_t)i+0x18),8); for (int k=0;k<8;++k) gput(&out,row,8); }
    gpad(&out);
    const Span o={out.p,out.n};
    w16(o,f.b[17].row+2,f.b[3].count*8); w32(o,f.b[17].row+4,(uint32_t)(faces-f.s0));
    for (uint32_t i=0;i<f.b[3].count;++i) w64(o,f.b[3].at+0x30*(uint64_t)i+0x18,8*(uint64_t)i);
    for (uint32_t i=0;i<f.b[2].count;++i) { const uint64_t g=f.b[2].at+0x20*(uint64_t)i; w16(o,g+16,8*r16(o,g+8)); }
    w32(o,f.b[16].at,8);
    for (int k=0;k<4;++k) w32(o,f.b[20].at+16+4*(uint64_t)k,k==3 ? 0xffffffffu : 0);
    const uint32_t s1=(uint32_t)out.n;
    ftex_put32(out.p+0x2c,s1-f.s0); ftex_put32(out.p+0x30,s1); ftex_put32(out.p+0x34,f.z1);
    gput(&out,at(m,f.s1,f.z1),f.z1);
    return (Span){out.p,out.n};
}
/* Advertising boards no brighter than this game's own (fmdl_leds). */
static Span fm_leds(Span m) {
    const Fm f=fm_read(m); Span out=m;
    if (!f.s[0].has || !f.s[3].has || !f.b[4].has || !f.b[7].has || !f.b[12].has) return m;
    for (uint32_t i=0;i<f.b[4].count;++i) {
        const uint64_t e=f.b[4].at+16*(uint64_t)i+4;
        for (uint32_t k=0;k<r8(m,e+3);++k) {
            const uint64_t o=f.b[7].at+4*(uint64_t)(r16(m,e+6)+k);
            if (!same(fm_name(&f,r16(m,o)),"SelfColorIntensity")) continue;
            const uint64_t v=(uint64_t)f.s1+f.s[0].off+16*(uint64_t)r16(m,o+2);
            if (rf(m,v)>10000) { if (out.p==m.p) out=span_copy(m); wf(out,v,10000); }
        }
    }
    return out;
}
/* GGX metals of a tunnel with a preset this game uses with that shader. Its own GGX surfaces never have a metal preset (their
 * metalness picture says what is metal; about 900 were counted); Camp Nou's handrail has one and was bright red in the game. */
#define METAL_PRESET(v) (((v)>=1 && (v)<=4) || (v)==48 || (v)>=256) /* red on these; 48 is an empty row, 256 is behind the last */
#define GGX_PRESET 26 /* what most of this game's GGX surfaces have */
static Span fm_metal(Span m) {
    const Fm f=fm_read(m); Span out=m;
    if (!f.s[0].has || !f.s[3].has || !f.b[4].has || !f.b[7].has || !f.b[8].has || !f.b[12].has) return m;
    const uint32_t values=f.s[0].size/16; uint8_t *use=lt_get(values+1); memset(use,0,values+1); /* bit 0: such a metal, bit 1: anything else */
    for (int pass=0;pass<2;++pass) for (uint32_t i=0;i<f.b[4].count;++i) {
        const uint64_t e=f.b[4].at+16*(uint64_t)i+4; int metalness=0;
        const Span variant=fm_name(&f,r16(m,f.b[8].at+4*(uint64_t)r16(m,e)+2));
        for (uint32_t k=0;k<r8(m,e+2);++k) metalness|=same(fm_name(&f,r16(m,f.b[7].at+4*(uint64_t)(r16(m,e+4)+k))),"MetalnessMap_Tex_LIN");
        const int ggx=metalness && variant.n>=11 && !memcmp(variant.p,"fox3DDF_GGX",11);
        for (uint32_t k=0;k<r8(m,e+3);++k) {
            const uint64_t o=f.b[7].at+4*(uint64_t)(r16(m,e+6)+k); const uint32_t value=r16(m,o+2);
            if (value>=values) continue;
            const uint64_t v=(uint64_t)f.s1+f.s[0].off+16*(uint64_t)value;
            const int metal=ggx && same(fm_name(&f,r16(m,o)),"MatParamIndex_0") && (pass || METAL_PRESET(rf(m,v)));
            if (!pass) use[value]|=metal ? 1 : 2;
            else if (metal && use[value]==1) { if (out.p==m.p) out=span_copy(m); wf(out,v,GGX_PRESET); }
        }
    }
    return out;
}
static int is_model(const PkFile *f) { return ends(f->name,".fmdl") && f->d.n>=0x40 && !memcmp(f->d.p,"FMDL",4); }

/* ---- lights (scripts/fl_light.py) ---- */
static struct { int ready; uint64_t spot, point, cube, locator, set, span, proxy, array, sun, clock, shadow, later_shadow, transform, shear, pivot, name, parent, children, list, dataset; } lc;
typedef struct { Fox s; Map ent; Map name; Grow order; } Light; /* ent: address -> index + 1; name: hash -> index + 1 in order */
typedef struct { uint64_t h; Span text; } LightName;
static void light_name(Light *l,uint64_t h,Span text,int keep) {
    uint64_t *v=map_at(&l->name,h,1);
    if (*v) { if (!keep) ((LightName *)(void *)l->order.p)[*v-1].text=text; return; }
    const LightName n={h,text}; gput(&l->order,&n,sizeof(n)); *v=l->order.n/sizeof(n);
}
static Span *light_text(Light *l,uint64_t h) { const uint64_t *v=map_at(&l->name,h,0); return v ? &((LightName *)(void *)l->order.p)[*v-1].text : NULL; }
static Ent *light_ent(Light *l,uint64_t a) { const uint64_t *v=map_at(&l->ent,a,0); return v && !l->s.e[*v-1].gone ? &l->s.e[*v-1] : NULL; }
static Light light_read(Span fox) {
    Light l={.s=fox_read(fox)}; Span t; uint64_t h; size_t o=l.s.table;
    for (size_t i=0;i<l.s.n;++i) *map_at(&l.ent,l.s.e[i].addr,1)=i+1;
    while (fox_string(fox,&o,&h,&t)) light_name(&l,h,t,0);
    return l;
}
static Ent *light_add(Light *l,const Ent *from,uint64_t addr) {
    if (l->s.n==l->s.cap) { l->s.cap=l->s.cap*2+16; Ent *e=lt_get(l->s.cap*sizeof(*e)); memcpy(e,l->s.e,l->s.n*sizeof(*e)); l->s.e=e; }
    Ent *e=&l->s.e[l->s.n++]; *e=*from; e->addr=addr; e->head=span_copy(from->head); w64(e->head,0x0a,addr);
    e->p=lt_get((e->n+(size_t)1)*sizeof(*e->p));
    for (uint32_t i=0;i<e->n;++i) { e->p[i]=from->p[i]; e->p[i].d=span_copy(from->p[i].d); }
    *map_at(&l->ent,addr,1)=l->s.n;
    return e;
}
/* the places in a property that name other entities */
static uint32_t slots(const Prop *p,uint32_t *step,uint32_t *first) {
    const uint32_t kind=r8(p->d,8), box=r8(p->d,9);
    *step=kind==FOX_LINK ? 32 : box==2 ? 16 : 8; *first=32+(kind==FOX_LINK ? 24 : box==2 ? 8 : 0);
    return kind==FOX_POINTER || kind==FOX_HANDLE || kind==FOX_LINK ? r16(p->d,10) : 0;
}
static uint64_t handle(const Ent *e,uint64_t name) { const Prop *p=prop(e,name); return p && p->d.n>=40 ? r64(p->d,32) : 0; }
static uint64_t *handles(const Ent *e,const char *name,uint32_t *n) {
    const Prop *p=prop(e,code(name)); uint32_t step, first;
    *n=p ? slots(p,&step,&first) : 0;
    uint64_t *out=lt_get(8*(size_t)*n+8);
    for (uint32_t i=0;i<*n;++i) out[i]=r64(p->d,first+(uint64_t)step*i);
    return out;
}
static double number(const Ent *e,const char *name,double none) { const Prop *p=prop(e,code(name)); return p && p->d.n>=36 ? rf(p->d,32) : none; }
static uint32_t whole(const Ent *e,const char *name) { const Prop *p=prop(e,code(name)); return p && p->d.n>=36 ? r32(p->d,32) : 0; }
static void floats(const Ent *e,const char *name,int n,double *out) { const Prop *p=prop(e,code(name)); for (int i=0;i<n;++i) out[i]=p && p->d.n>=32+4*(size_t)n ? rf(p->d,32+4*(uint64_t)i) : 0; }
static void turned(const double a[4],const double b[4],double out[4]) {
    const double r[4]={a[3]*b[0]+a[0]*b[3]+a[1]*b[2]-a[2]*b[1],a[3]*b[1]-a[0]*b[2]+a[1]*b[3]+a[2]*b[0],
                       a[3]*b[2]+a[0]*b[1]-a[1]*b[0]+a[2]*b[3],a[3]*b[3]-a[0]*b[0]-a[1]*b[1]-a[2]*b[2]};
    memcpy(out,r,sizeof(r));
}
static void rotate(const double q[4],const double v[3],double out[3]) {
    const double p[4]={v[0],v[1],v[2],0}, back[4]={-q[0],-q[1],-q[2],q[3]}; double t[4];
    turned(q,p,t); turned(t,back,t); memcpy(out,t,3*sizeof(double));
}
typedef struct { double at[3], turn[4], size[3]; } Place;
static Place world(Light *l,uint64_t a,int depth) {
    Place w={{0,0,0},{0,0,0,1},{1,1,1}}; const Ent *e=light_ent(l,a);
    if (!e) lt_fail("a light's group is missing");
    const Ent *t=light_ent(l,handle(e,lc.transform)), *up=depth<64 ? light_ent(l,handle(e,lc.parent)) : NULL;
    if (t) { floats(t,"transform_translation",3,w.at); floats(t,"transform_rotation_quat",4,w.turn); floats(t,"transform_scale",3,w.size); }
    if (up) {
        const Place u=world(l,up->addr,depth+1); double v[3];
        for (int i=0;i<3;++i) v[i]=w.at[i]*u.size[i];
        rotate(u.turn,v,v); turned(u.turn,w.turn,w.turn);
        for (int i=0;i<3;++i) { w.at[i]=v[i]+u.at[i]; w.size[i]*=u.size[i]; }
    }
    return w;
}
static double on_pitch(Light *l,const Ent *e) {
    if (e->cls!=lc.spot) return 0;
    const double pi=3.14159265358979323846; const Place w=world(l,e->addr,0); double reach[3], aim[3], total=0;
    floats(e,"reachPoint",3,reach); rotate(w.turn,reach,aim);
    const double size=sqrt(aim[0]*aim[0]+aim[1]*aim[1]+aim[2]*aim[2]), edge=cos(number(e,"umbraAngle",0)/2*pi/180);
    if (size==0 || edge>0.99999) return 0;
    const double strength=number(e,"lumen",0)*number(e,"powerScale",1)/(2*pi*(1-edge)), range=1.3*number(e,"outerRange",0);
    for (int x=-40;x<=40;x+=40) for (int z=-25;z<=25;z+=25) {
        const double to[3]={x-w.at[0],-w.at[1],z-w.at[2]}, gap=sqrt(to[0]*to[0]+to[1]*to[1]+to[2]*to[2]);
        if (gap>1 && gap<=range && (to[0]*aim[0]+to[1]*aim[1]+to[2]*aim[2])/gap/size>=edge) total+=strength/(gap*gap)*fabs(to[1])/gap;
    }
    return total/9;
}
static Ent *first_of(Light *l,uint64_t cls) { for (size_t i=0;i<l->s.n;++i) if (!l->s.e[i].gone && l->s.e[i].cls==cls) return &l->s.e[i]; return NULL; }
static Ent *settings_of(Light *l,const Ent *span) { uint32_t n; const uint64_t *h=handles(span,"settings",&n); for (uint32_t i=0;i<n;++i) { Ent *e=light_ent(l,h[i]); if (e) return e; } return NULL; }
/* the `day` or `night` time of a later scene */
static Ent *time_span(Light *l,int night) {
    Ent *best=NULL; double most=0; int best_named=0;
    for (size_t i=0;i<l->s.n;++i) {
        Ent *e=&l->s.e[i];
        if (e->cls!=lc.span) continue;
        const Ent *s=settings_of(l,e); const Span *t=light_text(l,handle(e,lc.name));
        const double hour=s ? whole(s,"dateTimeHour")+whole(s,"dateTimeMinute")/60.0 : 0, score=night ? hour : -fabs(hour-15);
        char low[128]=""; if (t) snprintf(low,sizeof(low),"%.*s",(int)(t->n<127 ? t->n : 127),(char *)t->p);
        lowercase(low);
        const int named=strstr(low,night ? "night" : "day")!=NULL;
        if (!best || named>best_named || (named==best_named && score>most)) { best=e; most=score; best_named=named; }
    }
    return best;
}
typedef struct { Ent *e; uint64_t addr; double lit, lumen; int flood; size_t order; } Lamp;
static int cmp_lamp(const void *a,const void *b) {
    const Lamp *x=a, *y=b;
    if (x->flood!=y->flood) return y->flood-x->flood;
    if (x->lit!=y->lit) return x->lit>y->lit ? -1 : 1;
    if (x->lumen!=y->lumen) return x->lumen>y->lumen ? -1 : 1;
    return (x->order>y->order)-(x->order<y->order);
}
/* the lamps switched on at a time of day */
static Lamp *lamps_on(Light *l,const Ent *span,size_t *count) {
    Map on={0}; Grow out={0}; int more=1;
    for (size_t i=0;i<l->s.n;++i) if (l->s.e[i].cls==lc.proxy && handle(&l->s.e[i],lc.parent)==span->addr) {
        uint32_t n; const uint64_t *h=handles(&l->s.e[i],"targetObjects",&n);
        for (uint32_t k=0;k<n;++k) if (light_ent(l,h[k])) map_at(&on,h[k],1);
    }
    while (more) { /* what hangs under a group that is on is on */
        more=0;
        for (size_t i=0;i<l->s.n;++i) { const Ent *e=&l->s.e[i]; if (!map_at(&on,e->addr,0) && map_at(&on,handle(e,lc.parent),0)) { map_at(&on,e->addr,1); more=1; } }
    }
    for (size_t i=0;i<l->s.n;++i) {
        Ent *e=&l->s.e[i]; const Prop *p=prop(e,code("enable"));
        if ((e->cls!=lc.spot && e->cls!=lc.point) || light_ent(l,e->addr)!=e /* some packs use an address twice */ || !map_at(&on,e->addr,0) || (p && !r8(p->d,32))) continue;
        const Lamp a={e,e->addr,on_pitch(l,e),number(e,"lumen",0),0,i}; gput(&out,&a,sizeof(a));
    }
    *count=out.n/sizeof(Lamp);
    return (Lamp *)(void *)out.p;
}
static void leave_out(Light *l,Map *out) {
    const uint64_t part[3]={lc.transform,lc.shear,lc.pivot};
    const size_t n=out->cap; const Map start={out->k,out->v,out->n,n};
    for (size_t i=0;i<n;++i) if (start.k[i]) { const Ent *e=light_ent(l,start.k[i]); for (int k=0;e && k<3;++k) if (handle(e,part[k])) map_at(out,handle(e,part[k]),1); }
    for (size_t i=0;i<l->s.n;++i) if (map_at(out,l->s.e[i].addr,0)) l->s.e[i].gone=1;
    for (size_t i=0;i<l->s.n;++i) {
        Ent *e=&l->s.e[i];
        for (uint32_t k=0;!e->gone && k<e->n;++k) {
            Prop *p=&e->p[k]; const uint32_t kind=r8(p->d,8), box=r8(p->d,9); uint32_t step, first, count=slots(p,&step,&first), keep=0;
            const int list=e->cls==lc.set && p->name==lc.list;
            if (list) { step=16; first=40; count=r16(p->d,10); }
            if (list || ((kind==FOX_POINTER || kind==FOX_HANDLE) && (box==1 || box==3))) {
                uint8_t *rows=lt_get((size_t)count*step+1);
                for (uint32_t j=0;j<count;++j) if (!map_at(out,r64(p->d,first+(uint64_t)step*j),0)) memcpy(rows+(size_t)step*keep++,at(p->d,32+(uint64_t)step*j,step),step);
                if (keep!=count) set_rows(p,rows,keep,step);
                continue;
            }
            for (uint32_t j=0;j<count;++j) if (map_at(out,r64(p->d,first+(uint64_t)step*j),0)) w64(p->d,first+(uint64_t)step*j,0);
        }
    }
}
/* Adds the pack's entities `todo` to `mine`, each at its own place without the groups above it. Returns
 * {address in the pack: address in mine}. */
static Map carry(Light *mine,Light *pack,Grow todo) {
    const uint64_t part[3]={lc.transform,lc.shear,lc.pivot}; static const char *const points[3]={"lightArea","innerArea","lookAtPoint"};
    Map new={0}; uint64_t top=0; const size_t before=mine->s.n;
    for (size_t i=0;i<before;++i) if (!mine->s.e[i].gone && mine->s.e[i].addr>top) top=mine->s.e[i].addr;
    uint64_t next=(top+0xfff)&~(uint64_t)0xf;
    Prop *list=prop(first_of(mine,lc.set),lc.list); Grow rows={0}; Map names={0};
    gput(&rows,at(list->d,32,16*(uint64_t)r16(list->d,10)),16*(size_t)r16(list->d,10));
    for (size_t i=0;i<rows.n;i+=16) map_at(&names,u64(rows.p+i),1);
    for (size_t q=0;q<todo.n;q+=8) {
        const uint64_t a=u64(todo.p+q); const Ent *e=light_ent(pack,a);
        if (!e || map_at(&new,a,0)) continue;
        const uint64_t to=next; next+=0x10; light_add(mine,e,to); *map_at(&new,a,1)=to;
        const Place w=world(pack,a,0);
        for (int k=0;k<3;++k) {
            const Ent *t=light_ent(pack,handle(e,part[k]));
            if (!t || map_at(&new,t->addr,0)) continue;
            Ent *c=light_add(mine,t,next); *map_at(&new,t->addr,1)=next; next+=0x10;
            if (k) continue;
            Prop *p[3]={prop(c,code("transform_translation")),prop(c,code("transform_rotation_quat")),prop(c,code("transform_scale"))};
            if (!p[0] || !p[1] || !p[2]) lt_fail("a light's place cannot be read");
            for (int i=0;i<4;++i) { if (i<3) { wf(p[0]->d,32+4*(uint64_t)i,w.at[i]); wf(p[2]->d,32+4*(uint64_t)i,w.size[i]); } wf(p[1]->d,32+4*(uint64_t)i,w.turn[i]); }
        }
        Ent *c=light_ent(mine,to); Prop *p=prop(c,lc.parent);
        if (p) w64(p->d,32,0);
        if ((p=prop(c,lc.children))) { Span d=span_copy(cut(p->d,0,32)); w16(d,10,0); w16(d,14,32); p->d=d; }
        for (int k=0;k<3;++k) { uint32_t n; const uint64_t *h=handles(e,points[k],&n); for (uint32_t i=0;i<n;++i) p64(grow(&todo,8),h[i]); }
        const Span *old=light_text(pack,handle(e,lc.name)); Grow text={0};
        if (old && old->n) gput(&text,old->p,old->n); else gput(&text,"Later",5);
        while (map_at(&names,strcode_n(text.p,text.n),0)) gput(&text,"_later",6);
        const uint64_t h=strcode_n(text.p,text.n);
        if ((p=prop(c,lc.name))) w64(p->d,32,h);
        map_at(&names,h,1); light_name(mine,h,(Span){text.p,text.n},0);
        p64(grow(&rows,8),h); p64(grow(&rows,8),to);
    }
    Ent *home=first_of(mine,lc.set);
    for (size_t i=before;i<mine->s.n;++i) {
        Ent *c=&mine->s.e[i];
        for (uint32_t k=0;k<c->n;++k) {
            Prop *p=&c->p[k]; uint32_t step, first; const uint32_t count=slots(p,&step,&first);
            for (uint32_t j=0;j<count;++j) {
                const uint64_t o=first+(uint64_t)step*j; const uint64_t *to=map_at(&new,r64(p->d,o),0);
                if (p->name==lc.dataset) { w64(p->d,o,home->addr); continue; }
                w64(p->d,o,to ? *to : 0);
                if (r8(p->d,8)==FOX_LINK && to) { const Prop *n=prop(light_ent(mine,*to),lc.name); if (!n) lt_fail("a light names something without a name"); w64(p->d,o-8,r64(n->d,32)); }
            }
        }
        for (uint32_t k=0;k<c->n;++k) for (uint64_t o=32;o+8<=c->p[k].d.n;o+=8) { const uint64_t h=r64(c->p[k].d,o); const Span *t=h ? light_text(pack,h) : NULL; if (t) light_name(mine,h,*t,1); }
        const Span *t=light_text(pack,c->cls);
        if (t) light_name(mine,c->cls,*t,1);
        for (uint32_t k=0;k<c->n;++k) if ((t=light_text(pack,c->p[k].name))) light_name(mine,c->p[k].name,*t,1);
    }
    set_rows(prop(home,lc.list),rows.p,rows.n/16,16);
    return new;
}
static void take_values(Light *mine,Light *pack,uint64_t theirs,uint64_t ours,const char *const *names) {
    const Ent *a=first_of(pack,theirs); Ent *b=first_of(mine,ours);
    for (;a && b && *names;++names) { const Prop *p=prop(a,code(*names)); Prop *q=prop(b,code(*names)); if (p && q && p->d.n==q->d.n) memcpy(q->d.p+32,at(p->d,32,p->d.n-32),p->d.n-32); }
}
static Span light_write(Light *l) {
    Grow out={0}; uint32_t count=0;
    gput(&out,l->s.fox.p,l->s.start);
    for (size_t i=0;i<l->s.n;++i) if (!l->s.e[i].gone) { ent_write(&out,&l->s.e[i]); ++count; }
    ftex_put32(out.p+8,count); ftex_put32(out.p+12,(uint32_t)out.n);
    size_t end=l->s.table; Span t; uint64_t h; Map have={0};
    while (fox_string(l->s.fox,&end,&h,&t)) map_at(&have,h,1);
    const LightName *n=(const LightName *)(const void *)l->order.p; const size_t names=l->order.n/sizeof(*n);
    if (names==have.n) { gput(&out,l->s.fox.p+l->s.table,l->s.fox.n-l->s.table); return (Span){out.p,out.n}; }
    gput(&out,l->s.fox.p+l->s.table,end-l->s.table);
    for (size_t i=0;i<names;++i) if (!map_at(&have,n[i].h,0)) { p64(grow(&out,8),n[i].h); g32(&out,(uint32_t)n[i].text.n); gput(&out,n[i].text.p,n[i].text.n); }
    memset(grow(&out,8),0,8); gpad(&out);
    gput(&out,"\0\0end\0\0\0\0\0\0\0\0\0\0\0",16);
    return (Span){out.p,out.n};
}
static void light_names(void) {
    if (lc.ready) return;
    lc.spot=code("SpotLight"); lc.point=code("PointLight"); lc.cube=code("LightOccludeCube"); lc.locator=code("Locator"); lc.set=code("DataSet"); lc.span=code("TimeSpan");
    lc.proxy=code("TimeOfDayObjectProxy"); lc.array=code("GlobalLightArray"); lc.sun=code("TppAtmosphere"); lc.clock=code("TimeController");
    lc.shadow=code("GrPrecomputeShadowSettings"); lc.later_shadow=code("GrShadowSettings"); lc.transform=code("transform"); lc.shear=code("shearTransform");
    lc.pivot=code("pivotTransform"); lc.name=code("name"); lc.parent=code("parent"); lc.children=code("children"); lc.list=code("dataList"); lc.dataset=code("dataSet"); lc.ready=1;
}
#define MOST_LAMPS 317 /* as many as this game's fullest stadium has */
/* How much brighter the lamps of a later game are here. Camp Nou, which both have, gets 852 on its pitch there and 9.4
 * times as much here; one that gets more there would be too bright here, where the exposure is this game's. */
#define LIGHT_FULL 853
static double lamp_scale(double lit) { return lit>LIGHT_FULL ? 9.4*LIGHT_FULL/lit : 9.4; }
/* How high the sun of a scene stands, in degrees; from its place, day and hour. */
static double sun_height(Light *l,const Ent *clock) {
    static const int before[12]={0,31,59,90,120,151,181,212,243,273,304,334}; const Ent *a=first_of(l,lc.sun); if (!a || !clock) return 90;
    const double turn=3.14159265358979/180; const uint32_t month=(uint32_t)whole(a,"month"); const int day=(month-1<12 ? before[month-1] : 0)+(int)whole(a,"day");
    const double tilt=23.45*sin(turn*360*(284+day)/365)*turn, place=number(a,"latitude",0)*turn, hour=whole(clock,"hour")+whole(clock,"minute")/60.0-(double)(int32_t)whole(a,"gmtTimeDifference")+number(a,"longitude",0)/15;
    return asin(sin(place)*sin(tilt)+cos(place)*cos(tilt)*cos(turn*15*(hour-12)))/turn;
}
/* Below this the stands keep the sun off the whole pitch. The light here is made for a sun of 64 degrees and lets the
 * picture open up no further than -11; the later game goes to its own limit then, as do this game's st002 and st049 (-7).
 * All of it is brighter by the step the later game gives Camp Nou's day. */
#define SUN_LOW 20
#define SHADE_STEP 0.66f
static void open_up(Light *mine,Light *pack,const Ent *settings) {
    if (!settings || !whole(settings,"overrideGameExposure")) { /* the scene's common settings, those of no time of day, hold then */
        Map used={0}; settings=NULL;
        for (size_t i=0;i<pack->s.n;++i) if (pack->s.e[i].cls==lc.span) { const Ent *s=settings_of(pack,&pack->s.e[i]); if (s) map_at(&used,s->addr,1); }
        for (size_t i=0;i<pack->s.n && !settings;++i) { const Ent *e=&pack->s.e[i]; if (e->cls==code("TimeOfDaySettings") && !map_at(&used,e->addr,0) && whole(e,"overrideGameExposure")) settings=e; }
    }
    const double most=settings ? number(settings,"gameMaxExposure",0) : 0;
    static const char *const up[]={"minExposure","initialExposureValue","exposureCompensation"};
    for (size_t i=0;i<mine->s.n;++i) if (mine->s.e[i].cls==code("PesExposureSettings")) {
        Prop *p=prop(&mine->s.e[i],code("maxExposure")); if (most<0 && p && rf(p->d,32)<most) wf(p->d,32,most<-7 ? most : -7);
        for (int k=0;k<3;++k) { Prop *q=prop(&mine->s.e[i],code(up[k])); if (q) wf(q->d,32,rf(q->d,32)+SHADE_STEP); }
    }
}
/* This game's light scene for `part` (df, dr, nf, nr) with the later scene's lights. */
static Span light_scene(Span fox,Span later,const char *part,const char *tag) {
    static const char *const sun[]={"northAngle","latitude","longitude","gmtTimeDifference","year","month","day","fixedFallingMoonDir","fixedFallingSunDir",
        "fixedLightDirMoonRise","fixedLightDirMoonSet","fixedLightDirSunRise","fixedLightDirSunSet","fixedRisingMoonDir","fixedRisingSunDir",NULL};
    static const char *const shadow[]={"shadowOpacity","shadowContrast","shadowBlurRadius","maskedShadowOpacity","maskedShadowContrast","maskedShadowBlurRadius",NULL};
    light_names();
    Light mine=light_read(fox), pack=light_read(later);
    const Ent *span=time_span(&pack,part[0]=='n');
    if (!span) return fox;
    if (part[0]=='d') {
        take_values(&mine,&pack,lc.sun,lc.sun,sun); take_values(&mine,&pack,lc.later_shadow,lc.shadow,shadow);
        const Ent *s=settings_of(&pack,span);
        for (size_t i=0;s && i<mine.s.n;++i) if (mine.s.e[i].cls==lc.clock) {
            Prop *h=prop(&mine.s.e[i],code("hour")), *m=prop(&mine.s.e[i],code("minute"));
            if (h) w32(h->d,32,whole(s,"dateTimeHour"));
            if (m) w32(m->d,32,whole(s,"dateTimeMinute"));
        }
        if (sun_height(&mine,first_of(&mine,lc.clock))<SUN_LOW) open_up(&mine,&pack,s);
    }
    size_t n=0; Lamp *lamp=strcmp(part,"df") ? lamps_on(&pack,span,&n) : NULL;
    if (!n) return light_write(&mine);
    double lit=0, here=0; Map keep={0}, flood={0}, gone={0}; size_t kept=0;
    for (size_t i=0;i<n;++i) lit+=lamp[i].lit;
    const int own=lit>=300;
    if (!first_of(&mine,lc.set)) lt_fail("the game's light scene has no list");
    if (!own) {
        for (size_t i=0;i<mine.s.n;++i) if (mine.s.e[i].cls==lc.array) { uint32_t k; const uint64_t *h=handles(&mine.s.e[i],"spotLights",&k); while (k--) if (h[k]) map_at(&keep,h[k],1); }
        for (size_t i=0;i<mine.s.n;++i) here+=on_pitch(&mine,&mine.s.e[i]);
        for (size_t i=0;i<mine.s.n;++i) if (mine.s.e[i].cls==lc.spot && on_pitch(&mine,&mine.s.e[i])>0.005*here) map_at(&keep,mine.s.e[i].addr,1);
    }
    for (size_t i=0;i<mine.s.n;++i) {
        const Ent *e=&mine.s.e[i];
        if (e->cls!=lc.spot && e->cls!=lc.point && e->cls!=lc.cube) continue;
        if (map_at(&keep,e->addr,0)) ++kept; else map_at(&gone,e->addr,1);
    }
    leave_out(&mine,&gone);
    Grow rows={0};
    if (own) for (size_t i=0;i<pack.s.n;++i) if (pack.s.e[i].cls==lc.array) { uint32_t k; const uint64_t *h=handles(&pack.s.e[i],"spotLights",&k); for (uint32_t j=0;j<k;++j) if (h[j] && !map_at(&flood,h[j],0)) { map_at(&flood,h[j],1); gput(&rows,&h[j],8); } }
    for (size_t i=0;i<n;++i) lamp[i].flood=map_at(&flood,lamp[i].addr,0)!=NULL;
    qsort(lamp,n,sizeof(*lamp),cmp_lamp);
    const size_t room=kept<MOST_LAMPS ? MOST_LAMPS-kept : 0, used=n<room ? n : room;
    Grow todo={0};
    for (size_t i=0;i<used;++i) p64(grow(&todo,8),lamp[i].addr);
    for (size_t i=0;i<pack.s.n;++i) if (pack.s.e[i].cls==lc.cube) p64(grow(&todo,8),pack.s.e[i].addr);
    Map new=carry(&mine,&pack,todo); const double scale=lamp_scale(lit);
    for (size_t i=0;i<used;++i) { Prop *p=prop(light_ent(&mine,*map_at(&new,lamp[i].addr,0)),code("lumen")); if (!p) lt_fail("a lamp has no brightness"); wf(p->d,32,lamp[i].lumen*scale); }
    if (own) {
        uint64_t *f=(uint64_t *)(void *)rows.p; size_t k=rows.n/8, m=0;
        for (size_t i=1;i<k;++i) for (size_t j=i;j && f[j]<f[j-1];--j) { const uint64_t t=f[j]; f[j]=f[j-1]; f[j-1]=t; }
        for (size_t i=0;i<k;++i) { const uint64_t *to=map_at(&new,f[i],0); if (to) f[m++]=*to; }
        for (size_t i=0;i<mine.s.n;++i) if (!mine.s.e[i].gone && mine.s.e[i].cls==lc.array) { Prop *p=prop(&mine.s.e[i],code("spotLights")); if (p) set_rows(p,f,m,8); }
    }
    printf("Sidest: %s: light %s: %zu of %zu lamps, floodlights %s\n",tag,part,used,n,own ? "its own" : "of this game");
    return light_write(&mine);
}

/* ---- pictures ---- */
/* The content of one mip, unpacked. */
static Span tex_level(Span d,uint32_t mip) {
    const uint64_t row=0x40+16*(uint64_t)mip; const uint32_t table=r32(d,row), size=r32(d,row+4), chunks=r16(d,row+14); uint32_t done=0;
    if (size>(256u<<20)) lt_fail("a picture is too large");
    Span out={lt_get(size),size};
    for (uint32_t i=0;i<chunks;++i) {
        const uint64_t c=(uint64_t)table+8*(uint64_t)i; const uint32_t packed=r16(d,c), off=r32(d,c+4); uint32_t n=r16(d,c+2); if (!n) n=0x10000;
        if (n>size-done) lt_fail("a picture's pieces do not add up");
        const uint8_t *from=at(d,(uint64_t)table+(off&0x7fffffff),off>>31 ? n : packed); uLongf got=n;
        if (off>>31) memcpy(out.p+done,from,n);
        else if (uncompress(out.p+done,&got,from,packed)!=Z_OK || got!=n) { if (packed!=n) lt_fail("a picture cannot be unpacked"); memcpy(out.p+done,from,n); }
        done+=n;
    }
    if (done!=size) lt_fail("a picture's pieces do not add up");
    return out;
}
/* A texture with the head of `like` and the given mips, stored as they are. */
static Span tex_write(Span like,uint32_t format,uint32_t w,uint32_t h,const Span *mip,uint32_t mips) {
    Grow out={0}; gput(&out,at(like,0,0x40),0x40);
    ftex_put16(out.p+8,format); ftex_put16(out.p+10,w); ftex_put16(out.p+12,h); out.p[16]=(uint8_t)mips;
    memset(grow(&out,16*(size_t)mips),0,16*(size_t)mips); gpad(&out);
    for (uint32_t m=0;m<mips;++m) {
        const uint32_t from=(uint32_t)out.n, n=(uint32_t)mip[m].n, chunks=(n+16383)/16384; uint8_t *row=out.p+0x40+16*m;
        ftex_put32(row,from); ftex_put32(row+4,n); ftex_put32(row+8,8*chunks+n); row[12]=(uint8_t)m; ftex_put16(row+14,chunks);
        for (uint32_t i=0;i<chunks;++i) { const uint32_t k=n-16384*i<16384 ? n-16384*i : 16384; g16(&out,k); g16(&out,k); g32(&out,(8*chunks+16384*i)|1u<<31); }
        gput(&out,mip[m].p,n); gpad(&out);
    }
    return (Span){out.p,out.n};
}
/* A block of a DXT1, DXT3 or DXT5 picture as 16 RGBA pixels. */
static void block_read(const uint8_t *b,uint32_t format,uint8_t px[16][4]) {
    const uint8_t *c=format==2 ? b : b+8; const uint32_t a=ftex_u16(c), z=ftex_u16(c+2), bits=ftex_u32(c+4); int col[4][3];
    for (int i=0;i<2;++i) { const uint32_t v=i ? z : a; col[i][0]=(int)((v>>11)*527+23)>>6; col[i][1]=(int)((v>>5&63)*259+33)>>6; col[i][2]=(int)((v&31)*527+23)>>6; }
    for (int k=0;k<3;++k) {
        const int four=format!=2 || a>z;
        col[2][k]=four ? (2*col[0][k]+col[1][k])/3 : (col[0][k]+col[1][k])/2; col[3][k]=four ? (col[0][k]+2*col[1][k])/3 : 0;
    }
    for (int i=0;i<16;++i) { for (int k=0;k<3;++k) px[i][k]=(uint8_t)col[bits>>(2*i)&3][k]; px[i][3]=255; }
    if (format==3) for (int i=0;i<16;++i) px[i][3]=(uint8_t)((b[i/2]>>(i%2*4)&15)*17);
    if (format==4) {
        int al[8]={b[0],b[1]}; const uint64_t idx=u64(b)>>16;
        for (int i=1;i<7;++i) al[i+1]=al[0]>al[1] ? ((7-i)*al[0]+i*al[1])/7 : i<5 ? ((5-i)*al[0]+i*al[1])/5 : i==5 ? 0 : 255;
        for (int i=0;i<16;++i) px[i][3]=(uint8_t)al[idx>>(3*i)&7];
    }
}
static void block_write(const uint8_t px[16][4],uint8_t *out) { /* DXT1, colours along the block's longest direction */
    int lo[3]={255,255,255}, hi[3]={0,0,0}, mean[3]={0,0,0};
    for (int i=0;i<16;++i) for (int k=0;k<3;++k) { const int v=px[i][k]; if (v<lo[k]) lo[k]=v; if (v>hi[k]) hi[k]=v; mean[k]+=v; }
    int wide=0; for (int k=1;k<3;++k) if (hi[k]-lo[k]>hi[wide]-lo[wide]) wide=k;
    int a[3], b[3];
    for (int k=0;k<3;++k) { int with=0; for (int i=0;i<16;++i) with+=(16*px[i][k]-mean[k])*(16*px[i][wide]-mean[wide])/16; a[k]=with<0 ? lo[k] : hi[k]; b[k]=with<0 ? hi[k] : lo[k]; }
    uint32_t c0=(uint32_t)((a[0]*31+127)/255<<11|(a[1]*63+127)/255<<5|(a[2]*31+127)/255), c1=(uint32_t)((b[0]*31+127)/255<<11|(b[1]*63+127)/255<<5|(b[2]*31+127)/255), bits=0;
    if (c0<c1) { const uint32_t t=c0; c0=c1; c1=t; }
    uint8_t probe[8]; ftex_put16(probe,c0); ftex_put16(probe+2,c1); ftex_put32(probe+4,0xe4); uint8_t pal[16][4]; block_read(probe,2,pal);
    for (int i=0;c0!=c1 && i<16;++i) {
        int best=0; long low=-1;
        for (int j=0;j<4;++j) { long d=0; for (int k=0;k<3;++k) { const long e=px[i][k]-pal[j][k]; d+=e*e; } if (low<0 || d<low) { low=d; best=j; } }
        bits|=(uint32_t)best<<(2*i);
    }
    ftex_put16(out,c0); ftex_put16(out+2,c1); ftex_put32(out+4,bits);
}
static uint8_t byte_of(double v) { return (uint8_t)(v<0 ? 0 : v>255 ? 255 : v+0.5); }
/* The later game's pitch pictures in this game's channels. Lines, wear and field edge: there alpha, green, blue; here
 * red, green, blue. Mowing: the same stripes at 0.4 of the contrast, one direction the other way round. The numbers
 * are from stadiums both games have (docs/modding/stadiums-native.md). Returns an empty span for other formats. */
static Span pitch_picture(Span d,Span like,int mowing) {
    const uint32_t f=r16(d,8), w=r16(d,10), h=r16(d,12), all=r8(d,16); Span mip[16]; uint32_t mips=mowing ? 1 : all;
    if (f<2 || f>4 || !w || !h || !all || all>16 || w%4 || h%4) return (Span){NULL,0};
    for (uint32_t m=0;m<mips;++m) {
        const Span s=tex_level(d,m); const size_t step=f==2 ? 8 : 16, blocks=s.n/step; mip[m]=(Span){lt_get(8*blocks),8*blocks};
        for (size_t i=0;i<blocks;++i) {
            uint8_t px[16][4]; block_read(s.p+step*i,f,px);
            for (int k=0;k<16;++k) {
                uint8_t *q=px[k]; const double r=q[0], g=q[1], b=q[2], a=q[3];
                if (mowing) { q[0]=byte_of(113.6+(r-127)*0.4); q[1]=byte_of(131-(g-127.7)*0.4); q[2]=byte_of(246+(b-244.7)*0.3); }
                else { q[0]=byte_of(a); q[1]=byte_of(g*(0.65+0.35*b/255)); }
            }
            block_write((const uint8_t (*)[4])px,mip[m].p+8*i);
        }
    }
    return tex_write(like,2,w,h,mip,mips);
}
static double half(uint32_t v) { const int e=(int)(v>>10&31); const double m=v&1023, r=e ? (e==31 ? 65504 : ldexp(1+m/1024,e-15)) : ldexp(m,-24); return v>>15 ? -r : r; }
/* A later colour table (33 x 33 x 33 half floats, from scene brightness to screen) without its tone curve, as this
 * game's (16 x 16 x 16 BGRA, screen to screen). The curve is the table's own grey line, so a table without any colour
 * change becomes one that changes nothing. */
static Span colour_table(Span d,Span like) {
    const uint32_t n=r16(d,10); double line[64];
    if (r16(d,8)!=12 || n<2 || n>64 || r16(d,12)!=n || r16(d,14)!=n || r16(like,8) || r16(like,10)!=16 || r16(like,12)!=16 || r16(like,14)!=16) return (Span){NULL,0};
    const Span s=tex_level(d,0), out={lt_get(16384),16384};
    if (s.n!=8*(size_t)n*n*n) return (Span){NULL,0};
    for (uint32_t i=0;i<n;++i) {
        const uint8_t *p=s.p+8*(size_t)i*(n*n+n+1); line[i]=(half(ftex_u16(p))+half(ftex_u16(p+2))+half(ftex_u16(p+4)))/3;
        if (i && line[i]<line[i-1]) line[i]=line[i-1];
    }
    if (!(line[n-1]>0)) return (Span){NULL,0};
    double back[16];
    for (int i=0;i<16;++i) { /* where the grey line reaches each step of the screen's brightness */
        double c=i/15.0*line[n-1]; uint32_t j=1;
        if (c<line[0]) c=line[0];
        while (j<n-1 && line[j]<c) ++j;
        const double wide=line[j]-line[j-1];
        back[i]=j-1+(wide>1e-9 ? (c-line[j-1])/wide : 0);
    }
    for (int b=0;b<16;++b) for (int g=0;g<16;++g) for (int r=0;r<16;++r) {
        const double p[3]={back[r],back[g],back[b]}; uint32_t i[3]; double part[3], sum[3]={0,0,0};
        for (int k=0;k<3;++k) { i[k]=(uint32_t)p[k]; if (i[k]>n-2) i[k]=n-2; part[k]=p[k]-i[k]; }
        for (int c=0;c<8;++c) {
            double w=1; for (int k=0;k<3;++k) w*=c>>k&1 ? part[k] : 1-part[k];
            const uint8_t *q=s.p+8*((size_t)(i[0]+(c&1))+(size_t)(i[1]+(c>>1&1))*n+(size_t)(i[2]+(c>>2))*n*n);
            for (int k=0;k<3;++k) sum[k]+=w*half(ftex_u16(q+2*k));
        }
        uint8_t *q=out.p+4*(r+16*g+256*b);
        for (int k=0;k<3;++k) q[2-k]=byte_of(255*sum[k]/line[n-1]);
        q[3]=255;
    }
    return tex_write(like,0,16,16,&out,1);
}

/* ---- the pitch's shape (fmdl_grass, split_triangles, fmdl_pitch) ---- */
typedef struct { double v[3]; } Point;
typedef struct { Point p[3]; } Tri;
static int point_same(const Point *a,const Point *b) { return a->v[0]==b->v[0] && a->v[1]==b->v[1] && a->v[2]==b->v[2]; }
/* Adds the triangles of a pitch model's grass; returns a bit for each mesh that is grass (the first 32). */
static uint32_t fm_grass(Span m,Grow *out) {
    const Fm f=fm_read(m); uint32_t found=0; uint64_t index=0;
    if (!f.s[2].has || !f.b[3].has || !f.b[4].has || !f.b[8].has || !f.b[9].has || !f.b[10].has || !f.b[14].has) return 0;
    const uint64_t data=(uint64_t)f.s1+f.s[2].off;
    for (uint32_t i=0;!index && i<f.b[14].count;++i) if (r32(m,f.b[14].at+16*(uint64_t)i)==1) index=data+r32(m,f.b[14].at+16*(uint64_t)i+8);
    for (uint32_t i=0;index && i<f.b[3].count;++i) {
        const uint64_t e=f.b[3].at+0x30*(uint64_t)i; const uint32_t shader=r16(m,f.b[4].at+16*(uint64_t)r16(m,e+4)+4);
        const Span name=fm_name(&f,r16(m,f.b[8].at+4*(uint64_t)shader+2)); char text[64]; snprintf(text,sizeof(text),"%.*s",(int)(name.n<63 ? name.n : 63),(char *)name.p);
        if (strncmp(text,"pes3DDF_Pitch20",15) && strncmp(text,"pes3DDF_Turf",12)) continue;
        if (i<32) found|=1u<<i;
        const uint64_t s=f.b[10].at+8*(uint64_t)r16(m,f.b[9].at+8*(uint64_t)i+4); const uint32_t stride=r8(m,s+2);
        const uint64_t from=data+r32(m,f.b[14].at+16*(uint64_t)r8(m,s)+8)+r32(m,s+4); const uint32_t first=r32(m,e+16), count=r32(m,e+20);
        for (uint32_t k=0;k+2<count;k+=3) {
            Tri t;
            for (int j=0;j<3;++j) { const uint64_t v=from+(uint64_t)stride*r16(m,index+2*((uint64_t)first+k+(uint64_t)j)); for (int a=0;a<3;++a) t.p[j].v[a]=rf(m,v+4*(uint64_t)a); }
            if (!point_same(&t.p[0],&t.p[1]) && !point_same(&t.p[1],&t.p[2]) && !point_same(&t.p[0],&t.p[2])) gput(out,&t,sizeof(t));
        }
    }
    return found;
}
static Grow split_triangles(Grow in,double longest) {
    Grow out={0};
    for (int pass=0;in.n;++pass) {
        Grow rest={0};
        if (pass>12) lt_fail("the pitch is too large");
        for (size_t i=0;i<in.n;i+=sizeof(Tri)) {
            Tri t; memcpy(&t,in.p+i,sizeof(t)); Point mid[3]; int is[3], cuts=0, first=-1;
            for (int k=0;k<3;++k) {
                const Point *a=&t.p[k], *b=&t.p[(k+1)%3]; double d=0;
                for (int j=0;j<3;++j) { mid[k].v[j]=(a->v[j]+b->v[j])/2; d+=(a->v[j]-b->v[j])*(a->v[j]-b->v[j]); }
                is[k]=sqrt(d)>longest; cuts+=is[k]; if (is[k] && first<0) first=k;
            }
            if (!cuts) { gput(&out,&t,sizeof(t)); continue; }
            if (cuts==3) { const Tri four[4]={{{t.p[0],mid[0],mid[2]}},{{mid[0],t.p[1],mid[1]}},{{mid[2],mid[1],t.p[2]}},{{mid[0],mid[1],mid[2]}}}; gput(&rest,four,sizeof(four)); continue; }
            const int k=cuts==1 || is[first+1>2 ? 0 : first+1] ? first : 2; const Point p=t.p[k], r=t.p[(k+1)%3], s=t.p[(k+2)%3], a=mid[k], b=mid[(k+1)%3];
            if (!is[(k+1)%3]) { const Tri two[2]={{{p,a,s}},{{a,r,s}}}; gput(&rest,two,sizeof(two)); }
            else { const Tri three[3]={{{a,r,b}},{{p,a,b}},{{p,b,s}}}; gput(&rest,three,sizeof(three)); }
        }
        in=rest;
    }
    return out;
}
static int faces_up(const Tri *t) { return (t->p[1].v[2]-t->p[0].v[2])*(t->p[2].v[0]-t->p[0].v[0])>(t->p[1].v[0]-t->p[0].v[0])*(t->p[2].v[2]-t->p[0].v[2]); }
/* This game's pitch model with its grass laid on the triangles. Empty for a model of another layout. */
static Span fm_pitch(Span m,Grow tris) {
    const Fm f=fm_read(m); const Span none={NULL,0}; Grow old={0}; uint32_t buf[3][4]; static const uint32_t kinds[3]={0,0,1};
    if (!tris.n || fm_grass(m,&old)!=1 || !old.n || f.b[14].count!=3 || !f.b[16].has || !f.b[17].has || !f.b[13].has || f.b[9].count<1) return none;
    for (int i=0;i<3;++i) { for (int k=0;k<4;++k) buf[i][k]=r32(m,f.b[14].at+16*(uint64_t)i+4*(uint64_t)k); if (buf[i][0]!=kinds[i]) return none; }
    const uint32_t levels=r32(m,f.b[16].at), count=r16(m,f.b[3].at+10), gone_index=f.b[3].count>1 ? r32(m,f.b[3].at+0x30+16) : buf[2][1]/2;
    if (f.b[17].count!=levels*f.b[3].count || r8(m,f.b[9].at)!=3) return none;
    const uint32_t stream0=r16(m,f.b[9].at+4), stride=r8(m,f.b[10].at+8*(uint64_t)(stream0+1)+2);
    for (uint32_t i=0;i<3;++i) { const uint64_t s=f.b[10].at+8*(uint64_t)(stream0+i); if (r8(m,s)!=(i>0) || r32(m,s+4) || (!i && r8(m,s+2)!=12)) return none; }
    if (stride!=24 && stride!=32) return none;
    const uint64_t data=(uint64_t)f.s1+f.s[2].off; const uint8_t *flat=at(m,data+buf[1][2],16); const int side=faces_up((Tri *)(void *)old.p);
    Grow add[3]={{0}}, points={0}; const size_t n=tris.n/sizeof(Tri); size_t cap=64; while (cap<8*n) cap*=2;
    uint32_t *seen=lt_get(cap*4);
    double hi[2]={52.95,34.08}, lo[2]={-52.95,-34.08}, low=0;
    for (size_t i=0;i<n;++i) {
        Tri t; memcpy(&t,tris.p+i*sizeof(t),sizeof(t));
        if (faces_up(&t)!=side) { const Point p=t.p[0]; t.p[0]=t.p[2]; t.p[2]=p; }
        for (int k=0;k<3;++k) {
            const Point key={{t.p[k].v[0]+0.0,t.p[k].v[1]+0.0,t.p[k].v[2]+0.0}}; size_t h=(size_t)(city64((const uint8_t *)&key,sizeof(key)))&(cap-1);
            while (seen[h] && !point_same(&((Point *)(void *)points.p)[seen[h]-1],&t.p[k])) h=(h+1)&(cap-1);
            if (!seen[h]) { gput(&points,&t.p[k],sizeof(Point)); seen[h]=(uint32_t)(points.n/sizeof(Point)); }
            if (seen[h]>0xffff) return none;
            g16(&add[2],seen[h]-1);
        }
    }
    const size_t np=points.n/sizeof(Point);
    for (size_t i=0;i<np;++i) {
        const double *p=((Point *)(void *)points.p)[i].v; const float v[3]={(float)p[0],(float)p[1],(float)p[2]}, uv[2]={(float)(.5+0.00715*p[0]),(float)(.5+0.01267*p[2])};
        gput(&add[0],v,12); gput(&add[1],flat,16); for (uint32_t k=16;k<stride;k+=8) gput(&add[1],uv,8);
        for (int k=0;k<2;++k) { const double c=p[2*k]; if (c>hi[k]) hi[k]=c; if (c<lo[k]) lo[k]=c; }
        if (!i || p[1]<low) low=p[1];
    }
    const uint32_t indices=(uint32_t)(add[2].n/2); uint32_t gone[3]={12*count,stride*count,2*gone_index}; int64_t moved[3]; Grow body={0}, out={0}, tail={0};
    gput(&out,at(m,0,f.s1),f.s1); const Span o={out.p,out.n};
    for (int i=0;i<3;++i) {
        if (i<2) gone[i]=(gone[i]+15)&~15u;
        gpad(&add[i]);
        const uint32_t start=(uint32_t)body.n;
        if (gone[i]>buf[i][1]) return none;
        gput(&body,add[i].p,add[i].n); gput(&body,at(m,data+buf[i][2]+gone[i],buf[i][1]-gone[i]),buf[i][1]-gone[i]); gpad(&body);
        moved[i]=(int64_t)add[i].n-gone[i];
        const uint64_t e=f.b[14].at+16*(uint64_t)i; w32(o,e+4,(uint32_t)body.n-start); w32(o,e+8,start);
    }
    uint32_t first=f.b[10].count;
    for (uint32_t i=1;i<f.b[3].count;++i) { const uint32_t s=r16(m,f.b[9].at+8*(uint64_t)i+4); if (s<first) first=s; }
    for (uint32_t i=first;i<f.b[10].count;++i) { const uint64_t e=f.b[10].at+8*(uint64_t)i; if (r8(m,e)>1) return none; w32(o,e+4,(uint32_t)(r32(m,e+4)+moved[r8(m,e)])); }
    w16(o,f.b[3].at+10,(uint32_t)np); w32(o,f.b[3].at+16,0); w32(o,f.b[3].at+20,indices);
    for (uint32_t i=1;i<f.b[3].count;++i) { const uint64_t e=f.b[3].at+0x30*(uint64_t)i+16; w32(o,e,(uint32_t)(r32(m,e)+moved[2]/2)); }
    for (uint32_t i=0;i<levels;++i) { w32(o,f.b[17].at+8*(uint64_t)i,0); w32(o,f.b[17].at+8*(uint64_t)i+4,indices); }
    const uint64_t box=f.b[13].at; if (rf(m,box+20)<low) low=rf(m,box+20);
    wf(o,box,hi[0]); wf(o,box+8,hi[1]); wf(o,box+16,lo[0]); wf(o,box+20,low); wf(o,box+24,lo[1]);
    for (uint32_t i=0;i<f.n1;++i) {
        const uint64_t e=0x40+8*(uint64_t)f.n0+12*(uint64_t)i; const uint32_t id=r32(m,e), size=r32(m,e+8); gpad(&tail);
        w32(o,e+4,(uint32_t)tail.n);
        if (id==2) { w32(o,e+8,(uint32_t)body.n); gput(&tail,body.p,body.n); } else gput(&tail,at(m,(uint64_t)f.s1+r32(m,e+4),size),size);
    }
    w32(o,0x34,(uint32_t)tail.n); gput(&out,tail.p,tail.n);
    return (Span){out.p,out.n};
}

/* ---- the stadium ---- */
typedef struct { const char *mod, *cpk, *from, *tag, *game; const LaterMatch *match; } LaterStadium; /* cpk: its archive, NULL when its files lie in the mod's folder; match: which add-ons, NULL: none */
typedef struct { LaterList tex, rest; PkList pk; Pk *light[2]; Cpk game, donor, pitch, common, mod; const LaterStadium *s; } Later;
static const char *swap_tag(const char *path,const char *from,const char *to) { char *p=lt_text("%s",path); replace((Span){(uint8_t *)p,strlen(p)},from,to); return p; }
/* The spelling packs use: "Asset/", "/#Win/". */
static const char *nice(const char *path) {
    char *p=lt_text("%s",path);
    if (starts(p,"asset/")) p[0]='A';
    if (starts(p,"asset/")) memcpy(p+1,"sset/",5);
    for (char *w=p;(w=strchr(w,'/'));++w) if (starts(w,"/#win/")) memcpy(w,"/#Win/",6);
    return p;
}
static int game_archive(Later *l,Cpk *c,const char *name) {
    const CpkFile *f=cpk_get(&l->game,lt_text("asset/model/bg/%s.cpk",name));
    return f && cpk_open(c,l->game.host,f->off);
}
/* A shared file, from the mod: its name may hold the stadium's first id. */
static LaterFile *shared(Later *l,const char *path) {
    static LaterFile from; const CpkFile *c=cpk_get(&l->mod,path); if (!c) c=cpk_get(&l->mod,swap_tag(path,l->s->tag,l->s->from));
    return c ? from=cpk_file(&l->mod,c), &from : NULL;
}
static uint32_t tex_format(LaterFile *f) {
    uint8_t h[0x20];
    if (f->d.p) return f->d.n>=0x20 ? ftex_u16(f->d.p+8) : 0xffff;
    return f->size<0x50 || host_read(f->host,h,sizeof(h),f->off) || memcmp(h,"FTEX",4) ? 0xffff : ftex_u16(h+8);
}
static const char *tex_path(const char *tag,const char *name) { return lt_text("Asset/model/bg/%s/sourceimages/tga/#windx11/%s",tag,name); }
static LaterFile *tex_named(Later *l,const char *name) { for (size_t i=0;i<l->tex.n;++i) if (!ci_cmp(base_name(l->tex.f[i].path),name)) return &l->tex.f[i]; return NULL; }
/* The donor's textures a package names that the stadium lacks; `force`: also those it has. */
static void donor_textures(Later *l,const Pk *k,const Cpk *donor,const char *source,int force) {
    const char *tag=l->s->tag; Map done={0}; const Span whole=pk_write(k);
    for (size_t i=0;i<whole.n;) {
        size_t j=i;
        while (j<whole.n && ((lower(whole.p[j])>='a' && lower(whole.p[j])<='z') || (whole.p[j]>='0' && whole.p[j]<='9') || whole.p[j]=='_')) ++j;
        const size_t n=j-i;
        if (n>=4 && n<120) {
            const uint64_t h=city64(whole.p+i,n);
            if (!map_at(&done,h ? h : 1,0)) {
                map_at(&done,h ? h : 1,1);
                const char *want=lt_text("%.*s.ftex",(int)n,(char *)whole.p+i); LaterFile *have=tex_named(l,want);
                const CpkFile *c=!have || force ? cpk_get(donor,lt_text("asset/model/bg/%s/sourceimages/tga/#windx11/%s",source,swap_tag(want,tag,source))) : NULL;
                if (c) {
                    if (!have) have=list_add(&l->tex,tex_path(tag,swap_tag(base_name(c->path),source,tag)));
                    have->path=lt_text("%s",tex_path(tag,swap_tag(base_name(c->path),source,tag))); have->d=(Span){NULL,0}; have->host=donor->host; have->off=c->off; have->size=c->size;
                }
            }
        }
        i=j>i ? j : i+1;
    }
}
static Pk *donor_package(Later *l,const Cpk *donor,const CpkFile *c,const char *source,const char *sub) {
    const char *tag=l->s->tag, *path=lt_text("Asset/model/bg/%s/%s#Win/%s",tag,sub,swap_tag(base_name(c->path),source,tag));
    if (pk_find(&l->pk,path)) return NULL;
    LaterFile f={(char *)path,{NULL,0},donor->host,c->off,c->size}; Pk *k=pk_add(&l->pk,path,load(&f));
    pk_rename(k,source,tag);
    return k;
}
static int condition(const char *path) {
    static const char *const parts[]={"_df","_dr","_nf","_nr","_acl","_cl","_el","_normal","_olc","_sc"}; char low[1024]; snprintf(low,sizeof(low),"%s",path); lowercase(low);
    char *dot=strrchr(low,'.'); if (!dot || (strcmp(dot,".fpk") && strcmp(dot,".fpkd"))) return 0;
    *dot=0;
    for (size_t i=0;i<sizeof(parts)/sizeof(*parts);++i) if (ends(low,parts[i])) return 1;
    return 0;
}
/* Light, board and main folder scenes the pack does not have, from this game's st001 (fill_from_game). */
static void fill_parts(Later *l) {
    static const char *const parts[]={"light/","ad/",""};
    for (int i=0;i<3;++i) {
        const char *mine=lt_text("asset/model/bg/%s/%s#win/",l->s->tag,parts[i]), *theirs=lt_text("asset/model/bg/st001/%s#win/",parts[i]); int has=0;
        for (size_t k=0;k<l->pk.n;++k) has|=starts(l->pk.k[k].path,mine) && condition(l->pk.k[k].path);
        if (has && i!=1) continue;
        for (size_t c=0;c<l->donor.n;++c) {
            const CpkFile *f=&l->donor.f[c];
            if (!starts(f->key,theirs) || !(ends(f->key,".fpk") || ends(f->key,".fpkd")) || strstr(f->key,"test.") || (!*parts[i] && !condition(f->key))) continue;
            const Pk *k=donor_package(l,&l->donor,f,"st001",parts[i]);
            if (k) donor_textures(l,k,&l->donor,"st001",0);
        }
    }
}
/* The pitch: this game's grass (st015's) in the pack's shape, with the pack's lines, wear, edge and mowing. */
static void lay_pitch(Later *l) {
    const char *tag=l->s->tag, *root=lt_text("asset/model/bg/%s/pitch/#win/",tag); Grow tris={0}; size_t n=0;
    LaterFile *mask=tex_named(l,"pitch_alp.ftex"), *mowing=tex_named(l,"pitch_grain_alp.ftex");
    if (mask) { load(mask); LaterFile *c=lt_get(sizeof(*c)); *c=*mask; mask=c; }
    if (mowing) { load(mowing); LaterFile *c=lt_get(sizeof(*c)); *c=*mowing; mowing=c; }
    for (size_t i=0;i<l->pk.n;++i) {
        Pk *k=&l->pk.k[i];
        if (!starts(k->path,root)) { l->pk.k[n++]=*k; continue; }
        if (!ci_cmp(base_name(k->path),lt_text("pitch_%s.fpk",tag))) for (size_t j=0;j<k->n;++j) if (is_model(&k->f[j])) fm_grass(k->f[j].d,&tris);
    }
    l->pk.n=n;
    for (size_t c=0;c<l->pitch.n;++c) {
        const CpkFile *f=&l->pitch.f[c];
        if (!starts(f->key,"asset/model/bg/st015/pitch/#win/") || !(ends(f->key,".fpk") || ends(f->key,".fpkd")) || strstr(f->key,"test.")) continue;
        Pk *k=donor_package(l,&l->pitch,f,"st015","pitch/");
        if (!k) continue;
        donor_textures(l,k,&l->pitch,"st015",1);
        for (size_t j=0;tris.n && j<k->n;++j) if (is_model(&k->f[j])) {
            const Span laid=fm_pitch(k->f[j].d,split_triangles(tris,5.0));
            if (!laid.p) lt_fail("this game's pitch is laid out in an unknown way");
            k->f[j].d=laid;
        }
    }
    LaterFile *to[2]={tex_named(l,"pitch_wide.ftex"),tex_named(l,"pitch_grain_nomip.ftex")}, *from[2]={mask,mowing}; int done=0;
    for (int i=0;i<2;++i) if (to[i] && from[i]) { const Span d=pitch_picture(from[i]->d,load(to[i]),i); if (d.p) { to[i]->d=d; ++done; } }
    printf("Sidest: %s: pitch in the stadium's own shape%s\n",tag,done==2 ? ", with its own lines, wear and mowing" : done ? ", with part of its own pictures" : "");
}
/* The pack's lights in this game's four scenes, and the colour tables that go with them. */
static void lay_lights(Later *l) {
    static const char *const part[]={"df","dr","nf","nr"}, *const table[]={"day","cloudy","night","night"}; int tables=0;
    for (int i=0;i<4;++i) {
        Pk *k=pk_find(&l->pk,lt_text("Asset/model/bg/%s/light/#Win/light_%s_%s.fpkd",l->s->tag,l->s->tag,part[i])), *pack=l->light[i&1] ? l->light[i&1] : l->light[0] ? l->light[0] : l->light[1];
        const Span *scene=NULL;
        for (size_t j=0;pack && j<pack->n && !scene;++j) if (is_fox(pack->f[j].d)) scene=&pack->f[j].d;
        if (!k || !scene) continue;
        jmp_buf *outer=lt.out, inner; lt.out=&inner; /* lights that cannot be read leave this game's */
        if (!setjmp(inner)) for (size_t j=0;j<k->n;++j) { if (is_fox(k->f[j].d)) k->f[j].d=light_scene(k->f[j].d,*scene,part[i],l->s->tag); }
        else printf("Sidest: %s: light %s: %s; this game's is kept\n",l->s->tag,part[i],lt.why);
        lt.out=outer;
        LaterFile *own=tex_named(l,lt_text("%s%s_FILTERLUT.ftex",l->s->tag,part[i])), *theirs=shared(l,lt_text("Asset/model/bg/common/lut/#windx11/lut_s_%s_game.ftex",table[i]));
        if (!own || !theirs) continue;
        const Span d=colour_table(load(theirs),load(own));
        if (d.p) { own->d=d; ++tables; }
    }
    if (tables) printf("Sidest: %s: %d colour tables of its own\n",l->s->tag,tables);
}
/* Pictures the models take from folders this game does not have go into the stadium (own_textures). */
typedef struct { const char *folder; uint8_t *record, *text; const char *name; } FolderUse;
static int cmp_use(const void *a,const void *b) { return strcmp(((const FolderUse *)a)->folder,((const FolderUse *)b)->folder); }
static int same_file(LaterFile *a,LaterFile *b) {
    if (a->d.p==NULL && b->d.p==NULL && a->size!=b->size) return 0;
    const Span x=load(a), y=load(b); return x.n==y.n && !memcmp(x.p,y.p,x.n);
}
/* This game's picture for one a pack leaves to its own game: that game has newer clothes and cameras beside the pitch. The
 * same thing without the year in its name, else the closest name, of the same kind. */
static const char *plain_name(const char *name,char kind[4]) {
    char *p=lt_text("%s",name), *w=p; lowercase(p); snprintf(kind,4,"%s","");
    static const char *const kinds[]={"_bsm","_nrm","_srm","_mtl","_mtm"};
    for (int i=0;i<5;++i) { char *k=strstr(p,kinds[i]); if (k) { snprintf(kind,4,"%s",i>2 ? "mt" : kinds[i]+1); *k=0; } }
    for (const char *r=p;*r;) {
        if (r[0]=='2' && r[1]=='0' && isdigit((uint8_t)r[2]) && isdigit((uint8_t)r[3])) { r+=4; if (isalpha((uint8_t)*r) && (!r[1] || r[1]=='_')) ++r; if (w>p && w[-1]=='_') --w; continue; }
        *w++=*r++;
    }
    *w=0; return p;
}
static const CpkFile *closest_picture(const Cpk *c,const char *folder,const char *name) {
    char kind[4], other[4]; const char *want=plain_name(name,kind); const CpkFile *best=NULL; size_t most=2, extra=0; const size_t len=strlen(want);
    if (!*kind) return NULL;
    char *dir=lt_text("%s",folder); lowercase(dir);
    for (size_t i=0;i<c->n;++i) {
        const char *key=c->f[i].key; if (!starts(key,dir) || strchr(key+strlen(dir),'/') || !ends(key,".ftex")) continue;
        const char *has=plain_name(key+strlen(dir),other); size_t n=0; const size_t all=strlen(has);
        if (strcmp(kind,other)) continue;
        while (n<len && has[n]==want[n]) ++n;
        if (n==len && all==len) return &c->f[i];
        if (n>most || (n==most && best && all<extra)) { best=&c->f[i]; most=n; extra=all; }
    }
    return best;
}
static void own_pictures(Later *l) {
    static const char common[]="/Assets/pes16/model/bg/common/", demo[]="/Assets/pes16/demo/"; const char *tag=l->s->tag, *own=lt_text("/Assets/pes16/model/bg/%s/sourceimages/tga/",tag);
    Grow uses={0}; size_t copied=0, absent=0, instead=0;
    for (size_t i=0;i<l->pk.n;++i) for (size_t j=0;ends(l->pk.k[i].path,".fpk") && j<l->pk.k[i].n;++j) {
        const Span m=l->pk.k[i].f[j].d;
        if (!is_model(&l->pk.k[i].f[j])) continue;
        const Fm f=fm_read(m);
        for (uint32_t t=0;f.b[12].has && f.s[3].has && t<f.b[6].count;++t) {
            const uint32_t name=r16(m,f.b[6].at+4*(uint64_t)t), folder=r16(m,f.b[6].at+4*(uint64_t)t+2); const Span s=fm_name(&f,folder), file=fm_name(&f,name);
            const char *text=lt_text("%.*s",(int)(s.n<900 ? s.n : 900),(char *)s.p);
            if ((!starts(text,common) && !starts(text,demo)) || strlen(text)<strlen(own)) continue;
            char *bare=lt_text("%.*s",(int)(file.n<200 ? file.n : 200),(char *)file.p), *dot=strrchr(bare,'.'); if (dot) *dot=0;
            const FolderUse u={text,m.p+f.b[12].at+8*(uint64_t)folder,s.p,bare}; gput(&uses,&u,sizeof(u));
        }
    }
    FolderUse *u=(FolderUse *)(void *)uses.p; const size_t n=uses.n/sizeof(*u);
    if (n) qsort(u,n,sizeof(*u),cmp_use);
    for (size_t a=0,b;a<n;a=b) {
        LaterList found={0}; int all=1; const int is_demo=starts(u[a].folder,demo);
        const char *inner=lt_text("%s%s#windx11/",is_demo ? "common/" : "asset/",u[a].folder+strlen("/Assets/pes16/"));
        for (b=a;b<n && !strcmp(u[b].folder,u[a].folder);++b) all&=cpk_get(&l->common,lt_text("%s%s.ftex",inner,u[b].name))!=NULL;
        if (all) continue;
        for (size_t i=a;i<b;++i) {
            const char *file=lt_text("%s.ftex",u[i].name);
            if (list_find(&found,file)) continue;
            LaterFile *f=shared(l,lt_text("%s%s",inner,file)); const CpkFile *c=f ? NULL : cpk_get(&l->common,lt_text("%s%s",inner,file));
            if (!f && !c && (c=closest_picture(&l->common,inner,u[i].name))) ++instead;
            if (f && tex_format(f)<12) list_ref(&found,file,f->host,f->off,f->size); else if (c) list_ref(&found,file,l->common.host,c->off,c->size); else ++absent;
        }
        const char *to=own, *second=is_demo ? lt_text("/Assets/pes16/model/bg/%s/demo/sourceimages/tga/",tag) : lt_text("/Assets/pes16/model/bg/%s/%s",tag,u[a].folder+strlen(common));
        for (int again=0;;++again) {
            int clash=0;
            for (size_t i=0;i<found.n && !clash;++i) { LaterFile *h=list_find(&l->tex,lt_text("Asset/%s#windx11/%s",to+strlen("/Assets/pes16/"),found.f[i].path)); clash=h && !same_file(h,&found.f[i]); }
            if (!clash) break;
            if (again || strlen(second)>strlen(u[a].folder)) lt_fail("the pictures of %s clash with the stadium's own",u[a].folder);
            to=second;
        }
        for (size_t i=0;i<found.n;++i) {
            const char *path=lt_text("Asset/%s#windx11/%s",to+strlen("/Assets/pes16/"),found.f[i].path);
            if (!list_find(&l->tex,path)) { LaterFile *f=list_ref(&l->tex,path,found.f[i].host,found.f[i].off,found.f[i].size); f->d=found.f[i].d; ++copied; }
        }
        const size_t len=strlen(to), room=strlen(u[a].folder);
        for (size_t i=a;i<b;++i) { memset(u[i].text,0,room); memcpy(u[i].text,to,len); ftex_put16(u[i].record+2,(uint32_t)len); }
    }
    if (copied || absent) printf("Sidest: %s: %zu shared pictures added, %zu of them this game's for ones the pack does not bring, %zu not found\n",tag,copied,instead,absent);
}
#define GOAL_POST "Asset/model/bg/common/goal/#Win/goal_post.fpk"
/* Files every stadium of this game reads from its shared archive, under the same path and in the same form as in a pack: goal
 * posts, the look of the nets, seat plans, the crowd's flags, the light on wet grass, blades of grass, screens. In the stadium's
 * archive they come before the shared ones, since the archive opened last is searched first. Only what this game has
 * there: the nets' shapes, the 3D grass and the snow of later games stay out. */
static void shared_files(Later *l) {
    static const char *const kinds[]={"goal/sourceimages/","effect/texture/","turf3d/sourceimages/#windx11/grassfin_","tv/common/sourceimages/#windx11/bg_basic_",
        "pitch/sourceimages/#windx11/pitch_effects_","cheer/","edit/audi/sourceimages/au_seat_ed"}; static const char root[]="asset/model/bg/common/"; size_t n=0; int post=0;
    for (size_t i=0;i<l->mod.n;++i) {
        const CpkFile *f=&l->mod.f[i], *here=starts(f->key,root) ? cpk_get(&l->common,f->key) : NULL; LaterFile x=cpk_file(&l->mod,f);
        if (!here) continue;
        if (!ci_cmp(f->key,GOAL_POST) || !ci_cmp(f->key,GOAL_POST "d")) { pk_add(&l->pk,lt_text("%s",here->path),load(&x)); ++post; continue; }
        int kind=0; for (size_t k=0;k<sizeof(kinds)/sizeof(*kinds);++k) kind|=starts(f->key+strlen(root),kinds[k]);
        if (!kind || !(ends(f->key,".ftex") ? tex_format(&x)<12 : ends(f->key,".png"))) continue;
        const Span d=load(&x);
        if (ends(f->key,".ftex") ? !ftex_u16(d.p+0x0A) || !ftex_u16(d.p+0x0C) : d.n<33 || memcmp(d.p,"\x89PNG\r\n\x1a\n",8) || d.p[25]!=3) continue; /* one pack has an empty picture; the game reads pictures with a palette */
        LaterFile *to=list_add(&l->rest,here->path); to->d=d; ++n;
        if (ends(f->key,".ftex") && ftex_is_short(d.p,d.n<0x40+16*FTEX_MOST_MIPS ? d.n : 0x40+16*FTEX_MOST_MIPS)) { size_t len=0; uint8_t *made=ftex_mend(d.p,d.n,&len); if (made) { to->d=span_copy((Span){made,len}); free(made); } }
    }
    for (int scene=0;post==1 && scene<2;++scene) { /* one half of the goal posts: the other is this game's */
        const char *path=scene ? GOAL_POST "d" : GOAL_POST; const CpkFile *c=cpk_get(&l->common,path);
        if (c && !pk_find(&l->pk,path)) { LaterFile x=cpk_file(&l->common,c); pk_add(&l->pk,c->path,load(&x)); }
    }
    if (n || post) printf("Sidest: %s: %zu shared files of its own%s\n",l->s->tag,n,post ? ", and its goal posts" : "");
}
/* An invisible model for each one a scene names and its package lacks: a missing one crashes the game. */
static void missing_models(Later *l) {
    for (size_t i=0;i<l->pk.n;++i) {
        Pk *scene=&l->pk.k[i];
        if (!ends(scene->path,".fpkd") || !(starts(scene->path,lt_text("asset/model/bg/%s/",l->s->tag)) || starts(scene->path,GOAL_POST))) continue;
        char *path=lt_text("%s",scene->path); path[strlen(path)-1]=0;
        Pk *k=pk_find(&l->pk,path); Grow add={0}; const Span *small=NULL; size_t n=0;
        if (!k) continue;
        for (size_t j=0;j<k->n;++j) if (!(ends(k->f[j].name,".fmdl") && fm_empty(k->f[j].d))) k->f[n++]=k->f[j];
        k->n=n;
        for (size_t j=0;j<scene->n;++j) if (is_fox(scene->f[j].d)) {
            Light s=light_read(scene->f[j].d); /* for its strings */
            for (size_t e=0;e<s.s.n;++e) for (uint32_t p=0;p<s.s.e[e].n;++p) {
                const Span d=s.s.e[e].p[p].d; const Span *t=r8(d,8)==FOX_FILE && !r8(d,9) ? light_text(&s,r64(d,r16(d,12))) : NULL;
                if (!t || t->n<6 || t->n>900) continue;
                char *name=lt_text("%.*s",(int)t->n,(char *)t->p); int have=!ends(name,".fmdl");
                for (size_t q=0;q<k->n;++q) have|=!strcmp(k->f[q].name,name);
                for (size_t q=0;q<add.n;q+=sizeof(char *)) { char *was; memcpy(&was,add.p+q,sizeof(was)); have|=!strcmp(was,name); }
                if (!have) gput(&add,&name,sizeof(name));
            }
        }
        if (!add.n) continue;
        for (size_t j=0;j<k->n;++j) if (is_model(&k->f[j]) && (!small || k->f[j].d.n<small->n)) small=&k->f[j].d;
        for (size_t q=0;!small && q<l->pk.n;++q) for (size_t j=0;j<l->pk.k[q].n;++j) if (is_model(&l->pk.k[q].f[j]) && !fm_empty(l->pk.k[q].f[j].d) && (!small || l->pk.k[q].f[j].d.n<small->n)) small=&l->pk.k[q].f[j].d;
        if (!small) lt_fail("%s names models and the stadium has none",scene->path);
        const Span blank=fm_invisible(*small); const size_t more=add.n/sizeof(char *); PkFile *f=lt_get((k->n+more)*sizeof(*f));
        memcpy(f,k->f,k->n*sizeof(*f));
        for (size_t j=0;j<more;++j) { char *name; memcpy(&name,add.p+j*sizeof(name),sizeof(name)); f[k->n+j]=(PkFile){name,blank}; }
        k->f=f; k->n+=more;
        printf("Sidest: %s: %zu invisible models added to %s\n",l->s->tag,more,base_name(k->path));
    }
}
static void older_packages(Later *l) {
    const char *tag=l->s->tag, *main=lt_text("/#Win/%s.fpk",tag), *boards=lt_text("/ad/#Win/ad_%s_",tag); char low[64]; snprintf(low,sizeof(low),"%s",boards); lowercase(low);
    for (size_t i=0;i<l->pk.n;++i) {
        Pk *k=&l->pk.k[i]; const int crowd=contains(k->path,"/audiarea_"), flags=contains(k->path,"/flagarea_"), is_main=ends(k->path,main), ads=contains(k->path,low);
        for (size_t j=0;j<k->n;++j) {
            PkFile *f=&k->f[j];
            if (is_fox(f->d)) {
                f->d=scene_older(f->d);
                if (ends(k->path,lt_text("/#Win/%s.fpkd",tag)) && ends(f->name,lt_text("/%s_modelset.fox2",tag))) f->name=lt_text("/Assets/pes16/model/bg/%s/%s.fox2",tag,tag);
            } else if (ends(f->name,".ask")) f->d=ask_older(f->d);
            else if (crowd && ends(f->name,"audiarea.bin")) f->d=crowd_ends(f->d);
            else if (flags && ends(f->name,"flagarea.bin")) f->d=plain_shares(f->d);
            else if (is_model(f)) {
                Span m=f->d;
                if (ends(f->name,"_snow.fmdl") && !fm_empty(m)) m=fm_invisible(m);
                m=fm_metal(fm_shaders(fm_groups(fm_far_pitch(fm_glow(m)))));
                if (is_main) m=fm_lod8(fm_no_bones(m));
                if (ads) m=fm_leds(m);
                f->d=m;
            }
        }
    }
}
/* The cover over a tunnel's stairs is open at all times, in the stadium's own package and in its boards. */
static void covers_open(Later *l) {
    const char *tag=l->s->tag; char low[64]; int open=0; snprintf(low,sizeof(low),"/ad/#Win/ad_%s_",tag); lowercase(low);
    for (size_t i=0;i<l->pk.n;++i) {
        Pk *k=&l->pk.k[i]; const int boards=contains(k->path,low); if (!ends(k->path,".fpkd") || !(boards || ends(k->path,lt_text("/#Win/%s.fpkd",tag)))) continue;
        Map hidden={0}; Pk *own=pk_find(&l->pk,lt_text("%.*s",(int)strlen(k->path)-1,k->path)); if (!own) continue;
        for (size_t j=0;j<k->n;++j) if (is_fox(k->f[j].d)) k->f[j].d=scene_uncovered(k->f[j].d,boards ? 17 : 0,&hidden); /* the kind of plain boards, and of the stands */
        for (size_t j=0;hidden.n && j<own->n;++j) if (map_at(&hidden,code(own->f[j].name),0) && !fm_empty(own->f[j].d)) { own->f[j].d=fm_invisible(own->f[j].d); ++open; }
    }
    if (open) printf("Sidest: %s: its tunnel cover stays open\n",tag);
}
static int enlighten_file(const char *name) { static const char *const e[]={".sse",".caw",".pat",".puv",".rnt",".vis"}; for (int i=0;i<6;++i) if (ends(name,e[i])) return 1; return 0; }
/* One file of the pack to where it belongs. */
static void sort_file(Later *l,LaterFile *f) {
    static const char *const sets[]={"acl","cl","el","normal","olc","sc"}; const char *tag=l->s->tag, *path=nice(swap_tag(f->path,l->s->from,tag)), *home=lt_text("asset/model/bg/%s/",tag);
    const int package=ends(path,".fpk") || ends(path,".fpkd");
    if (starts(path,"asset/model/bg/common/ad/#win/")) { /* later games keep the boards' scenes outside the stadium */
        const char *to=NULL;
        for (int i=0;i<6;++i) if (starts(base_name(path),lt_text("ad_%s_%s.fpk",tag,sets[i]))) to=lt_text("Asset/model/bg/%s/ad/#Win/%s",tag,base_name(path));
        if (!to) return;
        path=to;
    }
    if (!starts(path,home)) {
        if (starts(path,"common/bg/model/bg/") && contains(path,tag) && !list_find(&l->rest,path)) { LaterFile *n=list_add(&l->rest,path); n->d=span_copy(load(f)); replace(n->d,l->s->from,tag); }
        return;
    }
    if (starts(path+strlen(home),"pitch/") ? 0 : starts(path,lt_text("asset/model/bg/%s/#win/pitch_",tag))) return; /* a second pitch, Wembley */
    if (package) {
        if (pk_find(&l->pk,path)) return;
        Pk *k=pk_add(&l->pk,path,load(f)); size_t n=0;
        for (size_t i=0;i<k->n;++i) if (!enlighten_file(k->f[i].name)) k->f[n++]=k->f[i];
        k->n=n; pk_rename(k,l->s->from,tag);
        for (int r=0;r<2;++r) if (!ci_cmp(base_name(path),lt_text("light_%s_a%c.fpkd",tag,"fr"[r]))) { l->light[r]=lt_get(sizeof(Pk)); *l->light[r]=*k; }
        if (starts(base_name(path),lt_text("light_%s_a",tag))) --l->pk.n; /* this game has df, dr, nf and nr instead */
    } else if (ends(path,".ftex")) {
        if (!list_find(&l->tex,path) && tex_format(f)<12) list_ref(&l->tex,path,f->host,f->off,f->size);
    } else if (!list_find(&l->rest,path)) {
        LaterFile *n=list_ref(&l->rest,path,f->host,f->off,f->size);
        if (!ends(path,".dds") && !ends(path,".png") && !ends(path,".awb")) { n->d=span_copy(load(f)); replace(n->d,l->s->from,tag); }
    }
}
static void later_open(Later *l,const LaterStadium *s) {
    memset(l,0,sizeof(*l)); l->s=s;
    if (!cpk_open(&l->game,lt_text("%s/dt30_g4.cpk",s->game),0) || !game_archive(l,&l->donor,"st001") || !game_archive(l,&l->pitch,"st015") || !game_archive(l,&l->common,"common")) lt_fail("the game's dt30_g4.cpk cannot be read");
}
/* This game's st001 under the pack's id. */
static void later_plain(Later *l,const LaterStadium *s) {
    later_open(l,s);
    for (size_t i=0;i<l->donor.n;++i) {
        const CpkFile *c=&l->donor.f[i]; const char *path=swap_tag(c->path,"st001",s->tag); LaterFile f={(char *)path,{NULL,0},l->donor.host,c->off,c->size};
        if (ends(path,".fpk") || ends(path,".fpkd")) pk_rename(pk_add(&l->pk,path,load(&f)),"st001",s->tag);
        else list_ref(&l->tex,path,f.host,f.off,f.size);
    }
    for (size_t i=0;i<l->common.n;++i) if (starts(l->common.f[i].key,"common/bg/model/bg/") && strstr(l->common.f[i].key,"st001")) {
        const CpkFile *c=&l->common.f[i]; LaterFile f={c->path,{NULL,0},l->common.host,c->off,c->size}, *n=list_add(&l->rest,swap_tag(c->path,"st001",s->tag)); n->d=load(&f); replace(n->d,"st001",s->tag);
    }
}
static void later_translate(Later *l,const LaterStadium *s) {
    later_open(l,s);
    folder_match(&l->mod,s->mod,s->from,s->match);
    for (size_t i=0;i<l->mod.n;++i) { LaterFile f=cpk_file(&l->mod,&l->mod.f[i]); sort_file(l,&f); }
    Cpk own;
    if (s->cpk) {
        if (!cpk_open(&own,s->cpk,0)) lt_fail("%s cannot be read",base_name(s->cpk));
        for (size_t i=0;i<own.n;++i) { LaterFile f=cpk_file(&own,&own.f[i]); sort_file(l,&f); }
    }
    if (!pk_find(&l->pk,lt_text("Asset/model/bg/%s/#Win/%s.fpk",s->tag,s->tag))) lt_fail("it has no stadium model");
    int tv=0;
    for (size_t i=0;i<l->rest.n;++i) tv|=contains(l->rest.f[i].path,"tv_condition.xml");
    for (size_t i=0;!tv && i<l->common.n;++i) if (starts(l->common.f[i].key,"common/bg/model/bg/") && strstr(l->common.f[i].key,"st001")) { /* without them the match crashes */
        const CpkFile *c=&l->common.f[i]; LaterFile f={c->path,{NULL,0},l->common.host,c->off,c->size}, *n=list_add(&l->rest,swap_tag(c->path,"st001",s->tag)); n->d=load(&f); replace(n->d,"st001",s->tag);
    }
    int donor_names=0;
    for (size_t i=0;i<l->tex.n;++i) donor_names|=contains(base_name(l->tex.f[i].path),"st001");
    for (size_t i=0, n=l->pk.n;!donor_names && i<n;++i) if (pk_rename(&l->pk.k[i],"st001",s->tag)) donor_textures(l,&l->pk.k[i],&l->donor,"st001",0);
    fill_parts(l); lay_pitch(l); lay_lights(l); own_pictures(l); older_packages(l); covers_open(l); shared_files(l); missing_models(l);
    for (size_t i=0;i<l->tex.n;++i) { /* a wrong size table, see sidest_ftex.h */
        LaterFile *f=&l->tex.f[i]; uint8_t head[0x40+16*FTEX_MOST_MIPS]; size_t n=f->d.p ? f->d.n : (size_t)f->size; if (n>sizeof(head)) n=sizeof(head);
        if (f->d.p) memcpy(head,f->d.p,n); else if (host_read(f->host,head,n,f->off)) lt_fail("cannot read %s",f->path);
        if (!ftex_is_short(head,n)) continue;
        const Span whole=load(f); size_t len=0; uint8_t *made=ftex_mend(whole.p,whole.n,&len);
        if (made) { f->d=span_copy((Span){made,len}); free(made); }
    }
}
#endif
