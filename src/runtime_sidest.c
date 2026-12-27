// SPDX-License-Identifier: GPL-2.0-or-later
/* Sidest loader: scan the Sidest folder and present game archives with replacement files.
 * Layout and rules: Sidest/README.md. Design: docs/sidest-design.md.
 * - Replaces files that exist in an archive.
 * - Adds new entries from "@<archive>/" folders by placing a larger table of contents after the end
 *   of the archive.
 * - Stadium packs (Sidest/stadiums/<Name>/Asset/model/bg/stNNN/...) are used as they come: the model
 *   files become a generated stNNN.cpk, the stadium gets a row in Stadium.bin and an id in the
 *   stadium list, and the pack's other stadium files go where the game keeps those of other stadiums.
 *   Of a pack's walk-out table (table_ent.bin) only the rows for its stadium are used.
 * - A pack made for a later game is replaced by its converted copy in Sidest/_converted/<Name>, which
 *   the launcher makes (scripts/sidest_stadiums.py); without one it is not used. */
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
#include <zlib.h>
#include "sidest_ftex.h"
#ifdef _WIN32
#include <windows.h>
#define let_others_run() SwitchToThread()
#else
#include <sched.h>
#define let_others_run() sched_yield()
#endif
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
#define STADIUM_ROW 272
/* The stadium menu keeps an id in 6 bits (guest 0x15bdbb0, 0x15bd950) and has room for 40 stadiums; a 41st would be
 * written over the first (guest 0x1595b70). */
#define STADIUM_LAST_ID 63
#define STADIUM_ROOM 40
static char scene_log[1100];

typedef struct Pack Pack;
/* name keeps the original case. pack: id of the stadium pack the file came from (0: none).
 * synth: a generated stadium archive; mem: generated or translated bytes. */
typedef struct { char *key, *name, *host; int64_t size; int rank; int matched, served; int pack; Pack *synth; unsigned char *mem;
                 int64_t at; /* where in host the file starts */ } Override;
typedef struct { char *category, *name, *path; int rank; } Mod;
/* mend: a texture with a wrong size table (sidest_ftex.h); size is then that of the mended copy.
 * mem: the bytes themselves, of a translated stadium; else host has them, from its byte `at` on. */
typedef struct { char *dir, *file, *host; int64_t size, off; int mend; unsigned char *mem; int64_t at; } SynthFile;
struct Pack {
    int id; char tag[8]; char name[64]; int rank;
    SynthFile *files; size_t count, cap, ignored;
    unsigned char *head; int64_t head_len, total;
    int has_hit, served;
    size_t mended;
    int hot_lock; const SynthFile *hot; unsigned char *hot_mem; size_t hot_len; /* the generated file read last */
    char *scenes; int scenes_rank; /* its table_ent.bin */
    Override archive; /* Asset/model/bg/stNNN.cpk */
    int64_t later_at; /* where in `later` the archive starts */
    char *later, *home; char from[8]; int state; /* a later game's own archive, its mod folder and its id there: translated when read (0 not yet, 1 done, -1 failed) */
};
static Override *overrides;
static size_t override_total;
static Pack **packs;
static size_t pack_total;
/* Teams whose home stadium is a stadium pack (Sidest/_maps/stadiums.txt). */
static struct { uint32_t team; int stadium; } *homes;
static size_t home_total;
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
static void slashes(char *p) { for (;*p;++p) if (*p==92) *p='/'; }
static void lowercase(char *p) { for (;*p;++p) *p=(char)lower((unsigned char)*p); }
/* "st" and three digits, as a whole path segment or a part of one */
static int stadium_tag_at(const char *p) {
    return (p[0]=='s' || p[0]=='S') && (p[1]=='t' || p[1]=='T') && p[2]>='0' && p[2]<='9' && p[3]>='0' && p[3]<='9' && p[4]>='0' && p[4]<='9';
}

/* ---- scan ---------------------------------------------------------------------------------- */
static void free_files(Pack *p) {
    for (size_t i=0;i<p->count;++i) { free(p->files[i].dir); free(p->files[i].file); free(p->files[i].host); free(p->files[i].mem); }
    free(p->files); p->files=NULL; p->count=p->cap=0;
}
static void free_pack(Pack *p) {
    if (!p) return;
    free_files(p);
    free(p->later); free(p->home); free(p->hot_mem); free(p->head); free(p->scenes); free(p->archive.key); free(p->archive.name); free(p->archive.host); free(p);
}
static Pack *later_kept;
static void free_overrides(void) {
    later_kept=NULL;
    for (size_t i=0;i<override_total;++i) {
        free(overrides[i].key); free(overrides[i].name); free(overrides[i].host); free(overrides[i].mem);
    }
    free(overrides); overrides=NULL; override_total=0;
    free(homes); homes=NULL; home_total=0;
    for (size_t i=0;i<pack_total;++i) free_pack(packs[i]);
    free(packs); packs=NULL; pack_total=0;
}
static int is_dir(const char *path) { HostStat s; return !host_stat(path,&s) && S_ISDIR(s.st_mode); }
static int is_file(const char *path,int64_t *size) {
    HostStat s;
    if (host_stat(path,&s) || !S_ISREG(s.st_mode)) return 0;
    *size=(int64_t)s.st_size; return 1;
}
typedef struct { Override *items; size_t count, capacity; } Collect;
static int add_override(Collect *c,const char *relative,const char *host,int64_t size,int rank,int pack) {
    if (c->count==c->capacity) {
        size_t n=c->capacity ? c->capacity*2 : 256;
        Override *p=realloc(c->items,n*sizeof(*p)); if (!p) return -1;
        c->items=p; c->capacity=n;
    }
    char *key=copy_string(relative), *name=copy_string(relative), *path=copy_string(host);
    if (!key || !name || !path) { free(key); free(name); free(path); return -1; }
    slashes(name); slashes(key); lowercase(key);
    c->items[c->count++]=(Override){key,name,path,size,rank,0,0,pack,NULL,NULL,0};
    return 0;
}
#define SCENE_TABLE "common/demo/fixdemo/ent/table_ent.bin"
static int is_scene_table(const char *relative) { /* "@<archive>/" + SCENE_TABLE */
    const char *slash=relative[0]=='@' ? strpbrk(relative,"/\\") : NULL;
    char low[64];
    if (!slash || strlen(slash+1)>=sizeof(low)) return 0;
    snprintf(low,sizeof(low),"%s",slash+1); slashes(low); lowercase(low);
    return !strcmp(low,SCENE_TABLE);
}
/* In a stadium pack only the stadium's own files are used: the model folder and the stadium's files
 * elsewhere under Asset/model/bg go into the generated archive (-1), and so do its settings under
 * common/bg/model/bg (tv/stNNN, draw_parameter/stNNN, bill/stNNN: this game keeps other stadiums'
 * in Asset/model/bg/common.cpk, which a loose path cannot reach); AddOn (a Sider feature) and
 * shared files (no stNNN in the path) are left alone (0). */
static int pack_keeps(const Pack *p,const char *relative) {
    char low[1024]; snprintf(low,sizeof(low),"%s",relative); slashes(low); lowercase(low);
    if (low[0]=='@') return 1;
    if (!strncmp(low,"addon/",6)) return 0;
    int named=strstr(low,p->tag)!=NULL;
    char model[64]; snprintf(model,sizeof(model),"asset/model/bg/%s/",p->tag);
    if (!strncmp(low,model,strlen(model)) || (named && !strncmp(low,"asset/model/bg/",15))) return -1; /* in the generated archive */
    if (named && !strncmp(low,"common/bg/model/bg/",19)) return -1;
    return named;
}
static int walk(Collect *c,const char *root,size_t root_len,const char *dir,int rank,Pack *pack) {
    DIR *d=opendir(dir);
    if (!d) return 0;
    int result=0;
    for (struct dirent *e;!result && (e=readdir(d));) {
        if (!strcmp(e->d_name,".") || !strcmp(e->d_name,"..")) continue;
        char child[2048];
        if ((size_t)snprintf(child,sizeof(child),"%s/%s",dir,e->d_name)>=sizeof(child)) continue;
        int64_t size;
        if (is_dir(child)) result=walk(c,root,root_len,child,rank,pack);
        else if (is_file(child,&size)) {
            const char *relative=child+root_len+1;
            int keep=pack ? pack_keeps(pack,relative) : 1;
            if (keep<=0) { if (!keep) pack->ignored++; continue; }
            if (pack && is_scene_table(relative)) { /* combined with the other packs', see merge_scenes */
                if (!pack->scenes || rank>=pack->scenes_rank) {
                    free(pack->scenes); pack->scenes=copy_string(child); pack->scenes_rank=rank;
                    if (!pack->scenes) result=-1;
                }
                continue;
            }
            result=add_override(c,relative,child,size,rank,pack ? pack->id : 0);
        }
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
        slashes(line);
        char *slash=strchr(line,'/');
        if (!slash) continue;
        *slash=0; ++index;
        for (size_t i=0;i<n;++i)
            if (!ci_cmp(mods[i].category,line) && !ci_cmp(mods[i].name,slash+1)) mods[i].rank=1000000+index;
    }
    fclose(f);
}
static int build_synth(Pack *p);
static int cmp_synth(const void *a,const void *b);
/* Same path twice (an ad board both in stNNN/ad/#Win and copied there from common/ad): keep the one
 * collected first, from the model folder. */
static void drop_synth_duplicates(Pack *p) {
    for (size_t i=0;i<p->count;++i) p->files[i].off=(int64_t)i;
    qsort(p->files,p->count,sizeof(*p->files),cmp_synth);
    size_t out=0;
    for (size_t i=0;i<p->count;++i) {
        if (out && !ci_cmp(p->files[out-1].dir,p->files[i].dir) && !ci_cmp(p->files[out-1].file,p->files[i].file)) {
            SynthFile *keep=&p->files[out-1], *drop=&p->files[i];
            if (drop->off<keep->off) { SynthFile t=*keep; *keep=*drop; *drop=t; }
            free(drop->dir); free(drop->file); free(drop->host);
            continue;
        }
        p->files[out++]=p->files[i];
    }
    p->count=out;
}
/* A stadium pack: a mod in "stadiums" with Asset/model/bg/stNNN (NNN 001 to 255). */
static Pack *detect_pack(const Mod *m) {
    if (ci_cmp(m->category,"stadiums")) return NULL;
    char bg[2100]; snprintf(bg,sizeof(bg),"%s/Asset/model/bg",m->path);
    DIR *d=opendir(bg);
    if (!d) return NULL;
    Pack *p=NULL;
    for (struct dirent *e;!p && (e=readdir(d));) {
        if (strlen(e->d_name)!=5 || !stadium_tag_at(e->d_name)) continue;
        int id=atoi(e->d_name+2);
        /* the folder with the model (#Win); a pack may also carry other stadiums' texture folders */
        char path[2200]; snprintf(path,sizeof(path),"%s/%s/#Win",bg,e->d_name);
        if (id<1 || id>255 || !is_dir(path)) continue;
        p=calloc(1,sizeof(*p));
        if (!p) break;
        p->id=id; p->rank=m->rank;
        snprintf(p->tag,sizeof(p->tag),"st%03d",id);
        snprintf(p->name,sizeof(p->name),"%s",m->name);
    }
    closedir(d);
    return p;
}
static unsigned char *read_host(const char *path,size_t *len);
static const char *base_name(const char *path);
/* Was the pack made for a later game (PES 2019 and up)? Its scene then has StadiumModel entries of a
 * newer version than this game's 2, or EnlightenStadiumModel ones; the game crashes on such a pack. An
 * entity: "ent" at +6, version u16 at +0x1a, class hash u64 at +0x1c. */
static int later_scene(const unsigned char *d,size_t n) {
    static const unsigned char model[8]={0xab,0x42,0xce,0x37,0x2d,0x21}, enlighten[8]={0x4a,0x74,0x44,0x61,0xf2,0xf9};
    int later=0;
    for (size_t i=0x1c;d && !later && i+8<=n;++i) {
        int plain=!memcmp(d+i,model,8);
        if ((!plain && memcmp(d+i,enlighten,8)) || memcmp(d+i-0x1c+6,"ent",3)) continue;
        later=!plain || (d[i-2]|d[i-1]<<8)>2;
    }
    return later;
}
static int is_later_pack(const Pack *p,const char *mod_path) {
    char path[2300]; snprintf(path,sizeof(path),"%s/Asset/model/bg/%s/#Win/%s.fpkd",mod_path,p->tag,p->tag);
    size_t n=0;
    unsigned char *d=read_host(path,&n);
    const int later=later_scene(d,n);
    free(d);
    return later;
}
static Pack *later_pack(const Mod *m);
static int later_id(Pack *p,const char *dir,unsigned char taken[256]);
static int later_loose(Collect *c,const Pack *p);
static void later_scenes(Collect *c,const Pack *p);
static void later_presets(Collect *c,const Pack *p);
static int name_archive(Pack *p);
/* The pack to use for a mod in "stadiums": the mod itself, or its converted copy, whose path then
 * takes the place of the mod's. NULL when there is none to use. */
static Pack *choose_pack(Mod *m,const char *dir) {
    Pack *p=detect_pack(m);
    if (!p && (p=later_pack(m))) return p;
    int later=p && is_later_pack(p,m->path);
    if ((p && !later) || ci_cmp(m->category,"stadiums")) return p;
    Mod made=*m; char path[2048];
    int fits=(size_t)snprintf(path,sizeof(path),"%s/_converted/%s",dir,m->name)<sizeof(path);
    made.path=path;
    Pack *copy=fits ? detect_pack(&made) : NULL;
    free_pack(p);
    if (copy) {
        char *own=copy_string(path);
        if (!own) { free_pack(copy); return NULL; }
        free(m->path); m->path=own;
    } else if (later)
        printf("Sidest: stadiums/%s is made for a later game and not converted: start the game from the launcher, which converts it\n",m->name);
    return copy;
}
static int read_all(int fd,void *buf,size_t n,int64_t off);
/* The mended copy of a texture, or NULL when it needs none. */
static unsigned char *mended_texture(const char *host,size_t *len) {
    unsigned char head[0x40+16*FTEX_MOST_MIPS];
    int fd=open(host,O_RDONLY|O_BINARY);
    if (fd<0) return NULL;
    int64_t got=pread(fd,head,sizeof(head),0);
    close(fd);
    if (got<=0 || !ftex_is_short(head,(size_t)got)) return NULL;
    int64_t n=0; unsigned char *d=is_file(host,&n) && n<=(256<<20) ? malloc((size_t)n) : NULL, *out=NULL;
    if (d && (fd=open(host,O_RDONLY|O_BINARY))>=0) {
        if (!read_all(fd,d,(size_t)n,0)) out=ftex_mend(d,(size_t)n,len);
        close(fd);
    }
    free(d);
    if (!out) printf("Sidest: %s: the texture's size table is wrong and cannot be mended\n",host);
    return out;
}
static int synth_push(Pack *p,const char *dir,const char *file,const char *host,int64_t size) {
    if (p->count==p->cap) {
        size_t n=p->cap ? p->cap*2 : 256;
        SynthFile *f=realloc(p->files,n*sizeof(*f));
        if (!f) return -1;
        p->files=f; p->cap=n;
    }
    SynthFile *f=&p->files[p->count];
    f->dir=copy_string(dir); f->file=copy_string(file); f->host=copy_string(host); f->size=size; f->off=0; f->mend=0; f->mem=NULL; f->at=0;
    if (!f->dir || !f->file || !f->host) { free(f->dir); free(f->file); free(f->host); return -1; }
    const size_t name=strlen(file);
    if (name>5 && !ci_cmp(file+name-5,".ftex")) {
        size_t len=0; unsigned char *made=mended_texture(host,&len);
        if (made) { f->mend=1; f->size=(int64_t)len; ++p->mended; free(made); }
    }
    ++p->count;
    return 0;
}
/* Files under Asset/model/bg: the model folder whole (all=1), elsewhere only files that name the
 * stadium. Ad boards in common/ad/#Win (where later games keep them) also go to stNNN/ad/#Win,
 * where this game looks for them. */
static int collect_synth(Pack *p,const char *root,size_t root_len,const char *dir,int all) {
    DIR *d=opendir(dir);
    if (!d) return 0;
    int result=0;
    for (struct dirent *e;!result && (e=readdir(d));) {
        if (!strcmp(e->d_name,".") || !strcmp(e->d_name,"..")) continue;
        char child[2048];
        if ((size_t)snprintf(child,sizeof(child),"%s/%s",dir,e->d_name)>=sizeof(child)) continue;
        int64_t size;
        if (is_dir(child)) {
            if (!all && !ci_cmp(e->d_name,p->tag)) continue; /* the model folder, collected whole */
            result=collect_synth(p,root,root_len,child,all);
            continue;
        }
        if (!is_file(child,&size)) continue;
        char rel[2048]; snprintf(rel,sizeof(rel),"%s",child+root_len+1); slashes(rel);
        char *last=strrchr(rel,'/');
        if (!last) continue;
        *last=0;
        char low[2048]; snprintf(low,sizeof(low),"%s",last+1); lowercase(low);
        if (!all && !strstr(low,p->tag)) continue;
        result=synth_push(p,rel,last+1,child,size);
        char lowdir[2048]; snprintf(lowdir,sizeof(lowdir),"%s",rel); lowercase(lowdir);
        if (!result && !all && !strcmp(lowdir,"asset/model/bg/common/ad/#win")) {
            char ad[64]; snprintf(ad,sizeof(ad),"Asset/model/bg/%s/ad/#Win",p->tag);
            result=synth_push(p,ad,last+1,child,size);
        }
    }
    closedir(d);
    return result;
}
/* Files under common/bg/model/bg whose path names the stadium, path kept. */
static int collect_settings(Pack *p,const char *root,size_t root_len,const char *dir) {
    DIR *d=opendir(dir);
    if (!d) return 0;
    int result=0;
    for (struct dirent *e;!result && (e=readdir(d));) {
        if (!strcmp(e->d_name,".") || !strcmp(e->d_name,"..")) continue;
        char child[2048];
        if ((size_t)snprintf(child,sizeof(child),"%s/%s",dir,e->d_name)>=sizeof(child)) continue;
        int64_t size;
        if (is_dir(child)) { result=collect_settings(p,root,root_len,child); continue; }
        if (!is_file(child,&size)) continue;
        char rel[2048]; snprintf(rel,sizeof(rel),"%s",child+root_len+1); slashes(rel);
        char low[2048]; snprintf(low,sizeof(low),"%s",rel); lowercase(low);
        char *last=strrchr(rel,'/');
        if (!last || !strstr(low,p->tag)) continue;
        *last=0;
        result=synth_push(p,rel,last+1,child,size);
    }
    closedir(d);
    return result;
}
/* ---- home stadiums of teams ---- */
/* Sidest/_maps/<file>: "<word> <id> = <pack folder>", one line for each team (stadiums.txt). Lines that do not read
 * so are ignored. */
typedef struct { int id; char name[128]; } MapLine;
static MapLine *read_map_file(const char *dir,const char *file,const char *word,size_t *count) {
    *count=0;
    char path[2048]; snprintf(path,sizeof(path),"%s/_maps/%s",dir,file);
    const size_t word_len=strlen(word);
    FILE *f=fopen(path,"r");
    if (!f) return NULL;
    MapLine *lines=NULL; size_t n=0,cap=0;
    char line[512];
    while (fgets(line,sizeof(line),f)) {
        char *p=line; while (*p==' ' || *p=='\t') ++p;
        if (strncmp(p,word,word_len)) continue;
        p+=word_len;
        if (*p!=' ' && *p!='\t') continue;
        char *end; long id=strtol(p,&end,10);
        if (end==p || id<0 || id>65535) continue;
        while (*end==' ' || *end=='\t') ++end;
        if (*end!='=') continue;
        ++end; while (*end==' ' || *end=='\t') ++end;
        size_t len=strlen(end);
        while (len && (end[len-1]=='\n' || end[len-1]=='\r' || end[len-1]==' ' || end[len-1]=='\t')) end[--len]=0;
        if (!len || len>=sizeof(lines[0].name)) continue;
        if (n==cap) { MapLine *q=realloc(lines,(cap?cap*2:16)*sizeof(*q)); if (!q) { free(lines); fclose(f); return NULL; } lines=q; cap=cap?cap*2:16; }
        lines[n].id=(int)id; memcpy(lines[n].name,end,len+1); ++n;
    }
    fclose(f);
    *count=n;
    return lines;
}
int sidest_configure(const char *dir) {
    free_overrides();
    used=0;
    scene_log[0]=0;
    if (!dir || !*dir) return 0;
    DIR *root=opendir(dir);
    if (!root) return 0;
    if ((size_t)snprintf(scene_log,sizeof(scene_log),"%s/stadium-scenes.log",dir)>=sizeof(scene_log)) scene_log[0]=0;
    else remove(scene_log);
    Mod *mods=NULL; size_t n=0,cap=0; int bad=0;
    for (struct dirent *cat;!bad && (cat=readdir(root));) {
        if (cat->d_name[0]=='.' || cat->d_name[0]=='_') continue;
        /* Edit data is applied over the player's edit save, plugins are a later stage, music holds MP3s (runtime_music). */
        if (!ci_cmp(cat->d_name,"edit-data") || !ci_cmp(cat->d_name,"plugins") || !ci_cmp(cat->d_name,"music")) continue;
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
    unsigned char taken[256]={0}; /* the ids of the other packs, for stadiums that get theirs here */
    for (size_t i=0;i<n;++i) for (int k=0;k<2;++k) {
        char made[2048]; Mod m=mods[i];
        if (k) { if ((size_t)snprintf(made,sizeof(made),"%s/_converted/%s",dir,m.name)>=sizeof(made)) continue; m.path=made; }
        Pack *p=detect_pack(&m);
        if (p) taken[p->id]=1;
        free_pack(p);
    }
    for (size_t i=0;i<n && !bad;++i) {
        Pack *p=choose_pack(&mods[i],dir);
        if (p) {
            char model[2200]; snprintf(model,sizeof(model),"%s/Asset/model/bg/%s",mods[i].path,p->tag);
            /* collect_synth keeps paths relative to the mod folder: Asset/model/bg/stNNN/... */
            char bg[2200]; snprintf(bg,sizeof(bg),"%s/Asset/model/bg",mods[i].path);
            if (p->id>STADIUM_LAST_ID && !p->later) printf("Sidest: stadium pack %s: the game's menu cannot show %s, its ids end at st0%d\n",mods[i].name,p->tag,STADIUM_LAST_ID);
            int bad_scan=p->later ? later_id(p,dir,taken) || name_archive(p) : collect_synth(p,mods[i].path,strlen(mods[i].path),model,1);
            size_t own_model=p->later ? 1 : p->count;
            if (!bad_scan && !p->later) bad_scan=collect_synth(p,mods[i].path,strlen(mods[i].path),bg,0);
            char settings[2200]; snprintf(settings,sizeof(settings),"%s/common/bg/model/bg",mods[i].path);
            if (!bad_scan && !p->later) bad_scan=collect_settings(p,mods[i].path,strlen(mods[i].path),settings);
            if (!bad_scan && !p->later) drop_synth_duplicates(p);
            if (bad_scan || !own_model || (!p->later && build_synth(p))) {
                printf("Sidest: stadium pack %s: cannot read its model folder\n",mods[i].name);
                free_pack(p); p=NULL;
            } else {
                size_t same=pack_total;
                for (size_t k=0;k<pack_total;++k) if (packs[k]->id==p->id) same=k;
                if (same<pack_total) {
                    Pack *lose=packs[same]->rank>p->rank ? p : packs[same];
                    printf("Sidest: stadium packs %s and %s both use %s; %s is used\n",packs[same]->name,p->name,p->tag,lose==p ? packs[same]->name : p->name);
                    if (lose==packs[same]) packs[same]=p;
                    free_pack(lose);
                    p=packs[same];
                } else {
                    Pack **q=realloc(packs,(pack_total+1)*sizeof(*q));
                    if (!q) { free_pack(p); bad=1; break; }
                    packs=q; packs[pack_total++]=p;
                }
            }
        }
        /* A folder in "stadiums" that is not a usable pack (no Asset/model/bg/stNNN/#Win, as in
         * packs for other game versions) changes nothing: its loose files would otherwise replace
         * files every stadium shares. */
        if (!p && !ci_cmp(mods[i].category,"stadiums")) {
            printf("Sidest: stadiums/%s is not used: no stadium model in Asset/model/bg/stNNN/#Win (the layout of stadiums made for this game)\n",mods[i].name);
            continue;
        }
        bad=p && p->later ? later_loose(&c,p) : walk(&c,mods[i].path,strlen(mods[i].path),mods[i].path,mods[i].rank,p);
        if (p && p->later && !bad) later_scenes(&c,p);
    }
    for (size_t k=0;!bad && k<pack_total;++k) if (packs[k]->later) { later_presets(&c,packs[k]); break; }
    free_mods(mods,n);
    if (bad) { for (size_t i=0;i<c.count;++i) { free(c.items[i].key); free(c.items[i].name); free(c.items[i].host); free(c.items[i].mem); } free(c.items); return -1; }
    /* Same path from several mods: keep the highest rank. */
    qsort(c.items,c.count,sizeof(*c.items),cmp_override);
    size_t out=0;
    for (size_t i=0;i<c.count;++i) {
        if (i+1<c.count && !strcmp(c.items[i].key,c.items[i+1].key)) { free(c.items[i].key); free(c.items[i].name); free(c.items[i].host); free(c.items[i].mem); continue; }
        c.items[out++]=c.items[i];
    }
    overrides=c.items; override_total=out;
    size_t team_lines=0;
    MapLine *teams=read_map_file(dir,"stadiums.txt","team",&team_lines);
    if (team_lines && (homes=malloc(team_lines*sizeof(*homes)))) {
        for (size_t i=0;i<team_lines;++i)
            for (size_t k=0;k<pack_total;++k) if (!ci_cmp(packs[k]->name,teams[i].name)) {
                homes[home_total].team=(uint32_t)teams[i].id; homes[home_total++].stadium=packs[k]->id;
                break;
            }
    }
    free(teams);
    for (size_t k=0;k<pack_total;++k) {
        Pack *p=packs[k];
        char hit[64]; snprintf(hit,sizeof(hit),"common/render/model/bg/hit/stadium/%s/",p->tag);
        size_t own=0;
        for (size_t i=0;i<override_total;++i) if (overrides[i].pack==p->id) {
            ++own;
            if (strstr(overrides[i].key,hit)) p->has_hit=1;
        }
        if (p->later) { printf("Sidest: stadium pack %s (%s): a later game's %s%s, translated when the game reads it\n",p->name,p->tag,p->from,p->later_at ? " from that game" : ".cpk"); continue; }
        printf("Sidest: stadium pack %s (%s): %zu files in a generated %s.cpk (%lld bytes), %zu other stadium files, %zu shared or AddOn files not used\n",
               p->name,p->tag,p->count,p->tag,(long long)p->total,own,p->ignored);
    }
    return (int)out;
}
size_t sidest_override_count(void) { return override_total; }
static int64_t scene_room(const Override *o);
int64_t sidest_largest_scene(void) {
    int64_t most=0;
    for (size_t i=0;i<override_total;++i) if (strstr(overrides[i].key,"common/demo/fixdemoobj/")) {
        const int64_t need=scene_room(&overrides[i]); if (need>most) most=need;
    }
    return most;
}
int64_t sidest_largest_stadium(void) {
    int64_t most=0;
    for (size_t i=0;i<pack_total;++i) if (packs[i]->total>most) most=packs[i]->total;
    for (size_t i=0;i<override_total;++i) {
        const char *key=overrides[i].key;
        if (!strncmp(key,"asset/model/bg/st",17) && strlen(key)==24 && !strcmp(key+20,".cpk") && overrides[i].size>most) most=overrides[i].size;
    }
    return most;
}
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
static uint32_t le32(const unsigned char *p) { return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24; }
static void put_le32(unsigned char *p,uint32_t v) { for (int i=0;i<4;++i) p[i]=(unsigned char)(v>>(8*i)); }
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
/* Like utf_store, but also accepts a constant column (used for the one-row archive header). */
static int utf_store_any(Utf *u,int col,uint64_t v) {
    if (col<0) return -1;
    size_t p=u->col[col].storage==0x30 ? u->col[col].const_pos : utf_cell(u,col,0), sz=type_size(u->col[col].type);
    if (!p || sz>8 || sz==0 || u->col[col].type==8 || u->col[col].type==0xA || u->col[col].type==0xB) return -1;
    if (sz<8 && (v>>(sz*8))) return -1;
    for (size_t i=0;i<sz;++i) u->b[p+i]=(unsigned char)(v>>(8*(sz-1-i)));
    return 0;
}
static void put_be32(unsigned char *p,uint32_t v) { p[0]=(unsigned char)(v>>24); p[1]=(unsigned char)(v>>16); p[2]=(unsigned char)(v>>8); p[3]=(unsigned char)v; }
static long find_pool_string(const unsigned char *pool,size_t len,const char *s,size_t n) {
    for (size_t p=0;p<len;) {
        size_t l=strnlen((const char *)pool+p,len-p);
        if (l==n && !memcmp(pool+p,s,n)) return (long)p;
        p+=l+1;
    }
    return -1;
}

/* ---- writing tables (generated stadium archives) ------------------------------------------- */
typedef struct { unsigned char *b; size_t n, cap; int bad; } Buf;
static void bput(Buf *x,const void *p,size_t n) {
    if (x->bad) return;
    if (x->n+n>x->cap) {
        size_t c=x->cap ? x->cap*2 : 256;
        while (c<x->n+n) c*=2;
        unsigned char *q=realloc(x->b,c);
        if (!q) { x->bad=1; return; }
        x->b=q; x->cap=c;
    }
    memcpy(x->b+x->n,p,n); x->n+=n;
}
static void bnum(Buf *x,uint64_t v,size_t sz) {
    unsigned char t[8];
    for (size_t i=0;i<sz;++i) t[i]=(unsigned char)(v>>(8*(sz-1-i)));
    bput(x,t,sz);
}
static uint32_t pool_add(Buf *pool,const char *s) {
    size_t n=strlen(s);
    long at=pool->b ? find_pool_string(pool->b,pool->n,s,n) : -1;
    if (at>=0) return (uint32_t)at;
    at=(long)pool->n; bput(pool,s,n+1);
    return (uint32_t)at;
}
typedef struct { const char *name; int storage, type; } ColDef;
typedef union { uint64_t n; const char *s; } Val;
/* Same layout as the game's own tables: pool starts with "<NULL>", the table name, the column names. */
static unsigned char *utf_write(const char *table,const ColDef *cols,int ncols,const Val *vals,uint32_t nrows,size_t *out_len) {
    Buf pool={0}, defs={0}, body={0}, out={0};
    pool_add(&pool,"<NULL>");
    uint32_t name_at=pool_add(&pool,table);
    int per=0; size_t rowlen=0;
    for (int i=0;i<ncols;++i) {
        unsigned char f=(unsigned char)(cols[i].storage|cols[i].type);
        bput(&defs,&f,1); bnum(&defs,pool_add(&pool,cols[i].name),4);
        if (cols[i].storage==0x30) bnum(&defs,0,type_size(cols[i].type));
        else if (cols[i].storage==0x50) { ++per; rowlen+=type_size(cols[i].type); }
    }
    for (uint32_t r=0;r<nrows;++r) {
        int k=0;
        for (int i=0;i<ncols;++i) {
            if (cols[i].storage!=0x50) continue;
            Val v=vals[(size_t)r*per+k++];
            if (cols[i].type==0xA) bnum(&body,pool_add(&pool,v.s ? v.s : "<NULL>"),4);
            else bnum(&body,v.n,type_size(cols[i].type));
        }
    }
    size_t rows_off=24+defs.n, str_off=rows_off+body.n, data_off=str_off+pool.n;
    while ((8+data_off)%8) { unsigned char z=0; bput(&pool,&z,1); ++data_off; }
    bput(&out,"@UTF",4);
    bnum(&out,data_off,4); bnum(&out,rows_off,4); bnum(&out,str_off,4); bnum(&out,data_off,4); bnum(&out,name_at,4);
    bnum(&out,(uint64_t)ncols,2); bnum(&out,rowlen,2); bnum(&out,nrows,4);
    bput(&out,defs.b,defs.n); bput(&out,body.b,body.n); bput(&out,pool.b,pool.n);
    int bad=pool.bad || defs.bad || body.bad || out.bad;
    free(pool.b); free(defs.b); free(body.b);
    if (bad) { free(out.b); return NULL; }
    *out_len=out.n;
    return out.b;
}
static const ColDef header_cols[]={
    {"UpdateDateTime",0x50,6},{"FileSize",0x10,6},{"ContentOffset",0x50,6},{"ContentSize",0x50,6},{"TocOffset",0x50,6},
    {"TocSize",0x50,6},{"TocCrc",0x10,4},{"EtocOffset",0x10,6},{"EtocSize",0x10,6},{"ItocOffset",0x10,6},{"ItocSize",0x10,6},
    {"ItocCrc",0x10,4},{"GtocOffset",0x10,6},{"GtocSize",0x10,6},{"GtocCrc",0x10,4},{"EnabledPackedSize",0x50,6},
    {"EnabledDataSize",0x50,6},{"TotalDataSize",0x10,6},{"Tocs",0x10,4},{"Files",0x50,4},{"Groups",0x50,4},{"Attrs",0x50,4},
    {"TotalFiles",0x10,4},{"Directories",0x10,4},{"Updates",0x10,4},{"Version",0x50,2},{"Revision",0x50,2},{"Align",0x50,2},
    {"Sorted",0x50,2},{"EID",0x10,2},{"CpkMode",0x50,4},{"Tvers",0x50,0xA},{"Comment",0x10,0xA},{"Codec",0x50,4},{"DpkItoc",0x50,4}};
static const ColDef toc_cols[]={
    {"DirName",0x50,0xA},{"FileName",0x50,0xA},{"FileSize",0x50,4},{"ExtractSize",0x50,4},{"FileOffset",0x50,6},{"ID",0x50,4},{"UserString",0x30,0xA}};
static void xor_stream(unsigned char *b,size_t n);
/* Table order of the game's stNNN.cpk files: the whole path "dir/file" compared upper-cased (so '_'
 * sorts after letters). CRI finds entries by binary search in this order; sorted any other way,
 * names like stNNNdf_FILTERLUT and stNNN_xxx swap places and some files are silently not found
 * (a stadium then renders washed-out grey) [V, stock st001.cpk order 2026-12-10]. */
static int upper(int c) { return c>='a' && c<='z' ? c-32 : c; }
static int cmp_synth(const void *a,const void *b) {
    const SynthFile *x=a,*y=b;
    const char *p=x->dir, *q=y->dir;
    int pd=1, qd=1;                       /* still in the directory part (then '/', then the file) */
    for (;;) {
        int c=*p ? upper((unsigned char)*p) : pd ? '/' : 0;
        int e=*q ? upper((unsigned char)*q) : qd ? '/' : 0;
        if (c!=e) return c-e;
        if (!c) return 0;
        if (*p) ++p; else if (pd) { pd=0; p=x->file; }
        if (*q) ++q; else if (qd) { qd=0; q=y->file; }
    }
}
/* The stadium archive: header at 16, table of contents at 0x800, files from the next aligned offset,
 * entry offsets relative to the table of contents (the layout of the game's stNNN.cpk files). */
static int lay_synth(Pack *p) {
    qsort(p->files,p->count,sizeof(*p->files),cmp_synth);
    Val *v=calloc(p->count*6,sizeof(*v));
    if (!v) return -1;
    for (size_t i=0;i<p->count;++i) {
        if (p->files[i].size>=((int64_t)1<<32)) { free(v); return -1; }
        v[i*6].s=p->files[i].dir; v[i*6+1].s=p->files[i].file;
        v[i*6+2].n=v[i*6+3].n=(uint64_t)p->files[i].size; v[i*6+5].n=i+1;
    }
    size_t tl=0;
    unsigned char *toc=utf_write("CpkTocInfo",toc_cols,7,v,(uint32_t)p->count,&tl);
    if (!toc) { free(v); return -1; }
    free(toc);
    int64_t content=align_up(ALIGN+16+(int64_t)tl), cursor=content; uint64_t data=0;
    for (size_t i=0;i<p->count;++i) {
        p->files[i].off=cursor; v[i*6+4].n=(uint64_t)(cursor-ALIGN);
        cursor=align_up(cursor+p->files[i].size); data+=(uint64_t)p->files[i].size;
    }
    toc=utf_write("CpkTocInfo",toc_cols,7,v,(uint32_t)p->count,&tl);
    free(v);
    Val hv[18];
    uint64_t values[18]={0,(uint64_t)content,(uint64_t)(cursor-content),ALIGN,16+tl,2*data,2*data,p->count,0,0,7,0,ALIGN,1,1,0,0,0};
    for (int i=0;i<18;++i) hv[i].n=values[i];
    hv[15].s="CPKMC2.21.10, DLL3.00.00"; /* Tvers */
    size_t hl=0;
    unsigned char *hdr=utf_write("CpkHeader",header_cols,35,hv,1,&hl);
    if (!toc || !hdr || 16+hl>ALIGN) { free(toc); free(hdr); return -1; }
    xor_stream(hdr,hl); xor_stream(toc,tl);
    free(p->head); p->head=calloc(1,(size_t)content);
    if (!p->head) { free(toc); free(hdr); return -1; }
    memcpy(p->head,"CPK ",4); for (int i=0;i<8;++i) p->head[8+i]=(unsigned char)((uint64_t)hl>>(8*i));
    memcpy(p->head+16,hdr,hl);
    memcpy(p->head+ALIGN,"TOC ",4); for (int i=0;i<8;++i) p->head[ALIGN+8+i]=(unsigned char)((uint64_t)tl>>(8*i));
    memcpy(p->head+ALIGN+16,toc,tl);
    free(toc); free(hdr);
    p->head_len=content; p->total=cursor;
    return 0;
}
static int name_archive(Pack *p) {
    char name[64]; snprintf(name,sizeof(name),"Asset/model/bg/%s.cpk",p->tag);
    p->archive=(Override){copy_string(name),copy_string(name),NULL,p->total,p->rank,0,0,p->id,p,NULL,0};
    p->archive.host=copy_string("(generated from the stadium pack)");
    lowercase(p->archive.key);
    return p->archive.key && p->archive.name && p->archive.host ? 0 : -1;
}
static int build_synth(Pack *p) { return lay_synth(p) || name_archive(p) ? -1 : 0; }
#include "sidest_later.h"
#include "sidest_later_scenes.h"
#include "title/cusa04957_scene_blocks.h"
/* What a scene package needs in the game: itself and the things built from it. 0 for any other file. */
static int64_t scene_room(const Override *o) {
    const size_t n=strlen(o->key); if (n<6 || strcmp(o->key+n-5,".fpkd") || o->size<=0) return 0;
    jmp_buf *outer=lt.out, inner; volatile int64_t things=0; lt.out=&inner;
    if (!setjmp(inner)) {
        LaterFile f={o->key,{o->mem,o->mem ? (size_t)o->size : 0},o->host,o->at,o->size}; PkList list={0}; const Pk *k=pk_add(&list,"a.fpkd",load(&f));
        for (size_t i=0;i<k->n;++i) if (is_fox(k->f[i].d)) things+=r32(k->f[i].d,8);
    }
    lt.out=outer; lt_free();
    return pes_scene_need(o->size,things);
}
/* Part of a file that is generated when the game reads it. The game reads a stadium from start to end, so the
 * last one is kept until the next is wanted. */
static void read_generated(Pack *p,const SynthFile *f,unsigned char *out,size_t n,int64_t off) {
    while (__atomic_exchange_n(&p->hot_lock,1,__ATOMIC_ACQUIRE)) let_others_run();
    if (p->hot!=f) {
        free(p->hot_mem);
        p->hot_len=0; p->hot_mem=mended_texture(f->host,&p->hot_len); p->hot=f;
    }
    if (p->hot_mem && (uint64_t)off<p->hot_len)
        memcpy(out,p->hot_mem+off,n<p->hot_len-(size_t)off ? n : p->hot_len-(size_t)off);
    __atomic_store_n(&p->hot_lock,0,__ATOMIC_RELEASE);
}

/* ---- stadiums of later games, as they are ---- */
#define LATER_ROOM ((int64_t)80<<20) /* what a translation may add: shared pictures, this game's pitch, larger models */
static char game_dir[1024], later_dir[1024];
void sidest_game_folder(const char *game) { snprintf(game_dir,sizeof(game_dir),"%s",game ? game : ""); }
/* An installed Football Life (2) or PES 2021 (1), 0 for any other folder. */
static int later_kind(const char *dir) {
    char data[1200]; int kind=0, has=0; int64_t size;
    snprintf(data,sizeof(data),"%s/Data",dir);
    DIR *d=opendir(data);
    if (!d) return 0;
    for (struct dirent *e;!has && (e=readdir(d));) has=starts(e->d_name,"dt30") && ends(e->d_name,".cpk");
    closedir(d);
    if (!has || !(d=opendir(dir))) return 0;
    for (struct dirent *e;(e=readdir(d));) if (starts(e->d_name,"FL_2") && ends(e->d_name,".exe")) kind=2;
    closedir(d);
    snprintf(data,sizeof(data),"%s/PES2021.exe",dir);
    return kind ? kind : is_file(data,&size);
}
/* The later game stadiums take shared pictures from: PES_LATER_GAME, else looked for on the drives. */
static const char *later_game(void) {
    static int looked;
    const char *env=getenv("PES_LATER_GAME");
    if (env) return *env ? env : NULL;
    if (!looked) {
        looked=1;
#ifdef _WIN32
        static const char *const in[]={"","Games/","Program Files/","Program Files (x86)/","SteamLibrary/steamapps/common/","Program Files (x86)/Steam/steamapps/common/"};
        int best=0;
        for (char c='A';c<='Z' && best<2;++c) {
            char root[80]; snprintf(root,sizeof(root),"%c:/",c);
            if (GetDriveTypeA(root)!=DRIVE_FIXED) continue;
            for (size_t i=0;i<sizeof(in)/sizeof(*in) && best<2;++i) {
                snprintf(root,sizeof(root),"%c:/%s",c,in[i]);
                DIR *d=opendir(root);
                if (!d) continue;
                for (struct dirent *e;best<2 && (e=readdir(d));) {
                    char dir[1024];
                    if (e->d_name[0]=='.' || (size_t)snprintf(dir,sizeof(dir),"%s%s",root,e->d_name)>=sizeof(dir)) continue;
                    const int kind=later_kind(dir);
                    if (kind>best) { best=kind; memcpy(later_dir,dir,sizeof(dir)); }
                }
                closedir(d);
            }
        }
#endif
        if (*later_dir) printf("Sidest: shared stadium pictures come from %s\n",later_dir);
        else printf("Sidest: Football Life or PES 2021 was not found: pictures stadiums share with others are missing\n");
    }
    return *later_dir ? later_dir : NULL;
}
/* Is the archive at byte `at` of `host` a later game's stadium `tag`? */
static int later_archive(const char *host,int64_t at,const char *tag) {
    jmp_buf out; volatile int later=0;
    lt.out=&out;
    if (!setjmp(out)) {
        Cpk c; const CpkFile *f=cpk_open(&c,host,at) ? cpk_get(&c,lt_text("asset/model/bg/%s/#win/%s.fpkd",tag,tag)) : NULL;
        if (f) { LaterFile x={f->path,{NULL,0},c.host,f->off,f->size}; const Span s=load(&x); later=later_scene(s.p,s.n); }
    }
    lt_free();
    return later;
}
static Pack *later_new(const Mod *m,const char *tag,const char *host,int64_t at,int64_t size) {
    Pack *p=calloc(1,sizeof(*p));
    if (!p) return NULL;
    p->rank=m->rank; p->total=align_up(size+LATER_ROOM); p->later=copy_string(host); p->later_at=at; p->home=copy_string(m->path);
    snprintf(p->from,sizeof(p->from),"%s",tag); snprintf(p->name,sizeof(p->name),"%s",m->name);
    if (!p->later || !p->home) { free_pack(p); p=NULL; }
    return p;
}
/* The number of the later game's own stadium that a folder without a model adds to (Football Life's stadiums/common hold
 * little more than a menu picture): from that game's stadium lists, "team, 011, name, common/Folder", else from the picture. */
static int extra_tag(const Mod *m,const char *game,char tag[8]) {
    char path[2300], line[1024]; int found=0;
    snprintf(path,sizeof(path),"%s/SiderAddons/content/stadiums",game);
    DIR *d=opendir(path);
    for (struct dirent *e;d && !found && (e=readdir(d));) {
        const char *map=strstr(e->d_name,"map_");
        if (!map || !ends(e->d_name,".txt")) continue;
        snprintf(path,sizeof(path),"%s/SiderAddons/content/stadiums/%s",game,e->d_name);
        FILE *f=fopen(path,"r");
        while (f && !found && fgets(line,sizeof(line),f)) {
            char *cell[4]={line,NULL,NULL,NULL}; int n=1; line[strcspn(line,"#\r\n")]=0;
            for (char *c=line;n<4 && (c=strchr(c,','));) { *c++=0; cell[n++]=c; }
            if (n<4) continue;
            cell[3][strcspn(cell[3],",")]=0; char *folder=cell[3]+strspn(cell[3]," \t"); size_t len=strlen(folder);
            while (len && (folder[len-1]==' ' || folder[len-1]=='\t')) folder[--len]=0;
            const int id=atoi(cell[1]);
            if (id<1 || id>999 || !starts(folder,"common") || (folder[6]!='\\' && folder[6]!='/') || ci_cmp(folder+7,m->name)) continue;
            snprintf(tag,8,"st%03d",id); found=1;
        }
        if (f) fclose(f);
    }
    if (d) closedir(d);
    if (found) return 1;
    snprintf(path,sizeof(path),"%s/common/render/thumbnail/stadium",m->path);
    if (!(d=opendir(path))) return 0;
    for (struct dirent *e;(e=readdir(d));) {
        if (!stadium_tag_at(e->d_name) || e->d_name[5]!='.') continue;
        char t[8]; snprintf(t,sizeof(t),"%.5s",e->d_name); lowercase(t);
        if (found && strcmp(t,tag)) { found=0; break; }
        memcpy(tag,t,sizeof(t)); found=1;
    }
    closedir(d);
    return found;
}
static Pack *later_extra(const Mod *m) {
    const char *game=later_game(); char tag[8], data[1200], host[2300]=""; int64_t at=0, size=0;
    if (!game || !extra_tag(m,game,tag)) return NULL;
    snprintf(data,sizeof(data),"%s/Data",game);
    DIR *d=opendir(data); jmp_buf out;
    for (struct dirent *e;d && !*host && (e=readdir(d));) {
        char path[2300];
        if ((!starts(e->d_name,"dt30") && !starts(e->d_name,"dt19")) || !ends(e->d_name,".cpk")) continue;
        snprintf(path,sizeof(path),"%s/%s",data,e->d_name);
        lt.out=&out;
        if (!setjmp(out)) {
            Cpk c; const CpkFile *f=cpk_open(&c,path,0) ? cpk_get(&c,lt_text("asset/model/bg/%s.cpk",tag)) : NULL;
            if (f) { at=f->off; size=f->size; memcpy(host,path,sizeof(host)); }
        }
        lt_free();
    }
    if (d) closedir(d);
    if (!*host || !later_archive(host,at,tag)) return NULL;
    return later_new(m,tag,host,at,size);
}
/* A mod in "stadiums" that is a later game's archive as it is (Asset/model/bg/stNNN.cpk), or that only adds to a stadium
 * the installed later game has. The id is given later. */
static Pack *later_pack(const Mod *m) {
    if (ci_cmp(m->category,"stadiums")) return NULL;
    char bg[2100]; snprintf(bg,sizeof(bg),"%s/Asset/model/bg",m->path);
    DIR *d=opendir(bg); Pack *p=NULL; int model=0;
    for (struct dirent *e;d && !p && (e=readdir(d));) {
        if (!stadium_tag_at(e->d_name)) continue;
        model=1; /* a stadium of its own, in whatever form */
        if (strlen(e->d_name)!=9 || ci_cmp(e->d_name+5,".cpk")) continue;
        char path[2300], tag[8]; snprintf(path,sizeof(path),"%s/%s",bg,e->d_name); snprintf(tag,sizeof(tag),"%.5s",e->d_name); lowercase(tag);
        int64_t size=0;
        if (later_archive(path,0,tag) && is_file(path,&size)) p=later_new(m,tag,path,0,size);
    }
    if (d) closedir(d);
    return p || model ? p : later_extra(m);
}
/* Stadiums keep their id in the player's saves: Sidest/_maps/stadium-ids.txt remembers it. New ones come from this
 * list: first those up to 50 that this game has no file or scene row for (its stadium lists end at 50, and st061 got the
 * default opening and tunnel), then those with a few files left, then the rest the menu can show. When all are kept for
 * some stadium, one goes whose stadium is not there now. */
static const unsigned char later_ids[]={37,33,10,47,41,21,9,3,8,32,26,25,5,63,62,61,60,59,58,57,56,55,54,53,52};
static int free_id(const unsigned char used[256]) {
    for (size_t i=0;i<sizeof(later_ids);++i) if (!used[later_ids[i]]) return later_ids[i];
    return 0;
}
static int later_id(Pack *p,const char *dir,unsigned char taken[256]) {
    unsigned char others[256]; memcpy(others,taken,sizeof(others)); /* and those kept for stadiums that are not there now */
    size_t n=0; int id=0; MapLine *known=read_map_file(dir,"stadium-ids.txt","stadium",&n);
    for (size_t i=0;i<n;++i) if (known[i].id>0 && known[i].id<=STADIUM_LAST_ID) {
        if (!ci_cmp(known[i].name,p->name) && !taken[known[i].id]) id=known[i].id;
    }
    for (size_t i=0;i<n;++i) if (known[i].id>0 && known[i].id<256 && known[i].id!=id) others[known[i].id]=1;
    free(known);
    if (!id) {
        id=free_id(others);
        if (!id) id=free_id(taken);
        if (!id) { printf("Sidest: no stadium id left for %s\n",p->name); return -1; }
        char path[2048]; snprintf(path,sizeof(path),"%s/_maps",dir); mkdir(path,0777);
        snprintf(path,sizeof(path),"%s/_maps/stadium-ids.txt",dir);
        FILE *f=fopen(path,"a");
        if (f) { fprintf(f,"stadium %d = %s\n",id,p->name); fclose(f); }
    }
    taken[id]=1; p->id=id; snprintf(p->tag,sizeof(p->tag),"st%03d",id);
    return 0;
}
/* One file with the stadium's id in its path: the mod's own, else the later game's, from its archive `cpk`. */
static int later_file(Collect *c,const Pack *p,const char *form,const char *cpk) {
    char mine[96], theirs[96], path[2200]; int64_t size; jmp_buf out; volatile int bad=0;
    snprintf(mine,sizeof(mine),form,p->tag); snprintf(theirs,sizeof(theirs),form,p->from);
    snprintf(path,sizeof(path),"%s/%s",p->home,theirs);
    if (is_file(path,&size)) return add_override(c,mine,path,size,p->rank,p->id);
    const char *game=later_game();
    if (!game) return 0;
    lt.out=&out;
    if (!setjmp(out)) {
        Cpk a; const CpkFile *f;
        if (cpk_open(&a,lt_text("%s/Data/%s",game,cpk),0) && (f=cpk_get(&a,theirs))) {
            bad=add_override(c,mine,a.host,f->size,p->rank,p->id);
            if (!bad) c->items[c->count-1].at=f->off;
        }
    }
    lt_free();
    return bad;
}
/* What a later stadium has outside its archive in this game's data archive: the picture for the menu, and the shape of
 * the stands for the ball (without it another stadium's is borrowed). */
static int later_loose(Collect *c,const Pack *p) {
    return later_file(c,p,"common/render/thumbnail/stadium/%s.dds","dt15_x64.cpk") || later_file(c,p,"common/render/model/bg/hit/stadium/%s/hit_stand.geom","dt15_x64.cpk") ? -1 : 0;
}
/* Its opening, walk-out, tunnel and other scenes. Without them, or without the later game, this game's default ones play. */
static void later_scenes(Collect *c,const Pack *p) {
    const char *game=later_game(); jmp_buf out; const size_t before=c->count; static Demo d;
    if (!game) return;
    memset(&d,0,sizeof(d)); d.p=p; lt.out=&out;
    if (!setjmp(out)) demo_all(&d,c,game_dir,game);
    else { drop_items(c,before); printf("Sidest: %s: the default scenes play: %s\n",p->name,lt.why); }
    lt_free();
}
static void later_presets(Collect *c,const Pack *p) {
    const char *game=later_game(); jmp_buf out; const size_t before=c->count;
    if (!game) return;
    lt.out=&out;
    if (!setjmp(out)) presets_add(c,p,game_dir,game);
    else { drop_items(c,before); printf("Sidest: the later game's material presets were not added: %s\n",lt.why); }
    lt_free();
}
static int later_push(Pack *p,const char *path,LaterFile *f) {
    char dir[1024]; snprintf(dir,sizeof(dir),"%s",path);
    char *file=strrchr(dir,'/');
    if (!file) return 0;
    *file++=0;
    if (p->count==p->cap) {
        const size_t cap=p->cap ? p->cap*2 : 1024; SynthFile *q=realloc(p->files,cap*sizeof(*q));
        if (!q) return -1;
        p->files=q; p->cap=cap;
    }
    SynthFile *s=&p->files[p->count]; memset(s,0,sizeof(*s));
    s->dir=copy_string(dir); s->file=copy_string(file); s->host=copy_string(f->host ? f->host : ""); s->at=f->off; s->size=f->d.p ? (int64_t)f->d.n : f->size;
    if (f->d.p && (s->mem=malloc(f->d.n+1))) memcpy(s->mem,f->d.p,f->d.n);
    ++p->count;
    return !s->dir || !s->file || !s->host || (f->d.p && !s->mem) ? -1 : 0;
}
/* Fills the pack's archive: the stadium translated, or, when that fails, this game's st001 under its id, since a
 * match in a stadium without files crashes. */
static int later_fill(Pack *p,int plain) {
    static Later l; jmp_buf out; const int64_t room=p->total;
    const LaterStadium s={p->home,p->later,p->from,p->tag,game_dir,later_game(),p->later_at};
    free_files(p);
    lt.out=&out;
    if (setjmp(out)) { printf("Sidest: %s: %s\n",p->name,lt.why); lt_free(); p->total=room; return -1; }
    if (plain) later_plain(&l,&s); else later_translate(&l,&s);
    for (size_t i=0;i<l.pk.n;++i) { LaterFile f={l.pk.k[i].path,pk_write(&l.pk.k[i]),NULL,0,0}; if (later_push(p,f.path,&f)) lt_fail("not enough memory"); }
    for (int k=0;k<2;++k) { LaterList *q=k ? &l.rest : &l.tex; for (size_t i=0;i<q->n;++i) if (later_push(p,q->f[i].path,&q->f[i])) lt_fail("not enough memory"); }
    if (lay_synth(p)) lt_fail("its archive cannot be made");
    if (p->total>room) lt_fail("it needs %lld MB, more than the %lld expected",(long long)(p->total>>20),(long long)(room>>20));
    printf("Sidest: %s (%s): translated from the original %s: %zu files, %lld MB\n",p->name,p->tag,plain ? "of this game" : p->from,p->count,(long long)(p->total>>20));
    p->total=room;
    lt_free();
    return 0;
}
/* One stadium at a time is kept: a match uses one, and its packages take some 100 MB. */
static volatile int later_lock;
static void later_hold(Pack *p) {
    while (__atomic_exchange_n(&later_lock,1,__ATOMIC_ACQUIRE)) let_others_run();
    if (later_kept==p) return;
    if (later_kept) { free_files(later_kept); free(later_kept->head); later_kept->head=NULL; later_kept->head_len=0; }
    later_kept=p;
    if (p->state>=0) p->state=later_fill(p,0) ? -1 : 1;
    if (p->state<0) { printf("Sidest: %s cannot be shown: this game's first stadium takes its place\n",p->name); if (later_fill(p,1)) { free_files(p); free(p->head); p->head=NULL; p->head_len=0; } }
}
static void synth_read_files(Pack *p,unsigned char *out,uint64_t n,int64_t off);
static void synth_read(Pack *p,unsigned char *out,uint64_t n,int64_t off) {
    if (!p->later) { synth_read_files(p,out,n,off); return; }
    later_hold(p);
    synth_read_files(p,out,n,off);
    __atomic_store_n(&later_lock,0,__ATOMIC_RELEASE);
}
static void synth_read_files(Pack *p,unsigned char *out,uint64_t n,int64_t off) {
    memset(out,0,(size_t)n);
    if (!p->count) return;
    uint64_t done=0;
    while (done<n) {
        int64_t o=off+(int64_t)done; uint64_t chunk=n-done;
        if (o<p->head_len) {
            if ((uint64_t)(p->head_len-o)<chunk) chunk=(uint64_t)(p->head_len-o);
            memcpy(out+done,p->head+o,(size_t)chunk);
        } else {
            size_t lo=0,hi=p->count;
            while (hi-lo>1) { size_t mid=(lo+hi)/2; if (p->files[mid].off<=o) lo=mid; else hi=mid; }
            const SynthFile *f=&p->files[lo];
            if (o<f->off+f->size) {
                if ((uint64_t)(f->off+f->size-o)<chunk) chunk=(uint64_t)(f->off+f->size-o);
                if (f->mem) memcpy(out+done,f->mem+(o-f->off),(size_t)chunk);
                else if (f->mend) read_generated(p,f,out+done,(size_t)chunk,o-f->off);
                else {
                    int fd=open(f->host,O_RDONLY|O_BINARY);
                    if (fd>=0) { int64_t r=pread(fd,out+done,(size_t)chunk,o-f->off+f->at); (void)r; close(fd); }
                }
            } else {
                int64_t next=lo+1<p->count ? p->files[lo+1].off : p->total;
                if (next>o && (uint64_t)(next-o)<chunk) chunk=(uint64_t)(next-o);
            }
        }
        done+=chunk;
    }
}

/* ---- generated tables: the stadium list and Stadium.bin ------------------------------------ */
/* Database tables are wrapped: 3 bytes, "WESYS", u32 packed size, u32 size, zlib data (or plain). */
static unsigned char *unwrap(const unsigned char *raw,size_t len,size_t *size,int *zipped) {
    if (len<16 || memcmp(raw+3,"WESYS",5)) return NULL;
    uint32_t unc=le32(raw+12);
    if (!unc || unc>(16u<<20)) return NULL;
    unsigned char *data=malloc(unc);
    if (!data) return NULL;
    uLongf dl=unc;
    *zipped=1;
    if (uncompress(data,&dl,raw+16,(uLong)(len-16))!=Z_OK || dl!=unc) {
        if (len-16<unc) { free(data); return NULL; }
        memcpy(data,raw+16,unc); *zipped=0;
    }
    *size=unc;
    return data;
}
static unsigned char *wrap(const unsigned char *head3,const unsigned char *data,size_t n,int zipped,size_t *out_len) {
    uLongf cl=zipped ? compressBound((uLong)n) : (uLongf)n;
    unsigned char *out=malloc(16+cl);
    if (!out) return NULL;
    if (zipped) { if (compress2(out+16,&cl,data,(uLong)n,6)!=Z_OK) { free(out); return NULL; } }
    else memcpy(out+16,data,n);
    memcpy(out,head3,3); memcpy(out+3,"WESYS",5); put_le32(out+8,(uint32_t)cl); put_le32(out+12,(uint32_t)n);
    *out_len=16+cl;
    return out;
}
static void put_text(unsigned char *rec,size_t off,size_t size,const char *text) {
    memset(rec+off,0,size);
    size_t n=strlen(text); if (n>=size) n=size-1;
    memcpy(rec+off,text,n);
}
/* One row per stadium pack whose id is missing; the first row is the template for the unknown fields. */
static unsigned char *patch_stadium_table(const unsigned char *raw,size_t len,size_t *out_len) {
    size_t n; int zipped;
    unsigned char *data=unwrap(raw,len,&n,&zipped);
    if (!data) return NULL;
    if (!n || n%STADIUM_ROW) { free(data); return NULL; }
    unsigned char *rows=malloc(n+STADIUM_ROW*pack_total);
    if (!rows) { free(data); return NULL; }
    memcpy(rows,data,n); free(data);
    size_t count=n/STADIUM_ROW, added=0;
    for (size_t k=0;k<pack_total;++k) {
        const Pack *p=packs[k];
        size_t at=count; int present=0;
        for (size_t i=0;i<count;++i) {
            unsigned id=rows[i*STADIUM_ROW+4]|rows[i*STADIUM_ROW+5]<<8;
            if ((int)id==p->id) present=1;
            if ((int)id>p->id && at==count) at=i;
        }
        if (present) continue;
        if (count>=STADIUM_ROOM) { printf("Sidest: stadium pack %s is left out: the game's menu holds %d stadiums\n",p->name,STADIUM_ROOM); continue; }
        unsigned char rec[STADIUM_ROW];
        memcpy(rec,rows,STADIUM_ROW);
        rec[4]=(unsigned char)p->id; rec[5]=0;
        put_text(rec,8,121,p->name); put_text(rec,0x81,121,p->name);
        char key[22]; size_t kn=0;
        for (const char *s=p->name;*s && kn<21;++s) { int ch=(unsigned char)*s; key[kn++]=(char)(ch>='a' && ch<='z' ? ch-32 : ((ch>='A' && ch<='Z') || (ch>='0' && ch<='9')) ? ch : '_'); }
        key[kn]=0;
        put_text(rec,250,22,key);
        memmove(rows+(at+1)*STADIUM_ROW,rows+at*STADIUM_ROW,(count-at)*STADIUM_ROW);
        memcpy(rows+at*STADIUM_ROW,rec,STADIUM_ROW);
        ++count; ++added;
    }
    unsigned char *out=added ? wrap(raw,rows,count*STADIUM_ROW,zipped,out_len) : NULL;
    free(rows);
    return out;
}
static int cmp_u32(const void *a,const void *b) { uint32_t x=*(const uint32_t *)a,y=*(const uint32_t *)b; return (x>y)-(x<y); }
/* data_st_list.bin: a count, then the ids that may be chosen (the menus show only these). */
static unsigned char *patch_stadium_list(const unsigned char *raw,size_t len,size_t *out_len) {
    if (len<4) return NULL;
    uint32_t count=le32(raw);
    if ((uint64_t)count*4+4>len || count>4096) return NULL;
    uint32_t *ids=malloc((count+pack_total)*sizeof(uint32_t));
    if (!ids) return NULL;
    for (uint32_t i=0;i<count;++i) ids[i]=le32(raw+4+4*i);
    size_t total=count;
    for (size_t k=0;k<pack_total;++k) {
        int present=0;
        for (size_t i=0;i<total;++i) if ((int)ids[i]==packs[k]->id) present=1;
        if (!present) ids[total++]=(uint32_t)packs[k]->id;
    }
    if (total==count) { free(ids); return NULL; }
    qsort(ids,total,sizeof(*ids),cmp_u32);
    unsigned char *out=malloc(4+4*total);
    if (out) { put_le32(out,(uint32_t)total); for (size_t i=0;i<total;++i) put_le32(out+4+4*i,ids[i]); *out_len=4+4*total; }
    free(ids);
    return out;
}

/* The stadium menu lists the stadiums of StadiumOrder.bin (8-byte slots: u32 (id<<16)|slot, u32
 * (mode<<7)|position, 0 when unused; the game picks one of four modes, see FUN_025cba20), so each pack
 * gets an entry after the last one of every mode. StadiumOrderInConfederation.bin (u32 (slot<<16)|id,
 * u32 (slot<<8)|flags, 0 when unused) gets one entry. */
static unsigned char *patch_stadium_order(const unsigned char *raw,size_t len,int confederation,size_t *out_len) {
    size_t n; int zipped;
    unsigned char *data=unwrap(raw,len,&n,&zipped);
    if (!data) return NULL;
    if (!n || n%8) { free(data); return NULL; }
    size_t slots=n/8, added=0;
    for (size_t k=0;k<pack_total;++k)
        for (uint32_t mode=0;mode<(confederation ? 1u : 4u);++mode) {
            uint32_t id=(uint32_t)packs[k]->id, top=0; size_t free_slot=slots, last=slots;
            int present=0;
            for (size_t i=0;i<slots;++i) {
                uint32_t a=le32(data+8*i), b=le32(data+8*i+4);
                if (!b) { if (free_slot==slots) free_slot=i; continue; }
                if (confederation) { last=i; if ((a&0xFFFF)==id) present=1; continue; }
                if (((b>>7)&3)!=mode) continue;
                if ((a>>16)==id) present=1;
                if ((b&0x7F)>top) top=b&0x7F;
            }
            if (present || free_slot==slots || top>=0x7F) continue;
            uint32_t slot=confederation ? le32(data+8*free_slot)>>16 : le32(data+8*free_slot)&0xFFFF;
            if (confederation) {
                uint32_t flags=last<slots ? le32(data+8*last+4)&0xFF : 0;
                put_le32(data+8*free_slot,slot<<16|id); put_le32(data+8*free_slot+4,slot<<8|flags);
            } else {
                put_le32(data+8*free_slot,id<<16|slot); put_le32(data+8*free_slot+4,mode<<7|(top+1));
            }
            ++added;
        }
    unsigned char *out=added ? wrap(raw,data,n,zipped,out_len) : NULL;
    free(data);
    return out;
}

/* table_ent.bin: which scene files a walk-out uses (docs/modding/stadiums.md). u32 header: rows, strings,
 * 0, u32 values, u16 values, bytes, pool size, then the offsets of the rows' last u32, the string ends, 0,
 * the u32s, the u16s, the bytes and the pool. The u16s: scene count, unknown, (rows, running end) per
 * scene, 5 conditions per row. A condition is type<<8|value; type 1 is the stadium, 0x100 any without a
 * row. The strings: scene names, 8 file names per row. What follows the rows is kept as it is. */
typedef struct { const unsigned char *s; uint32_t n; } Text;
typedef struct { uint32_t scene; Text file[8]; uint16_t cond[5]; unsigned char a[8], last[4]; } SceneRow;
typedef struct {
    uint32_t scenes, count, total, strings, na, nb, nc; uint16_t b1;
    Text *text; SceneRow *rows; const unsigned char *a, *b, *c, *last;
} SceneTable;
static uint16_t le16(const unsigned char *p) { return (uint16_t)(p[0]|p[1]<<8); }
static void free_scenes(SceneTable *t) { free(t->text); free(t->rows); t->text=NULL; t->rows=NULL; }
static int parse_scenes(SceneTable *t,const unsigned char *d,size_t len) {
    memset(t,0,sizeof(*t));
    if (len<0x38) return -1;
    uint32_t h[14];
    for (int i=0;i<14;++i) h[i]=le32(d+4*i);
    if ((uint64_t)h[7]+4ull*h[0]>len || (uint64_t)h[8]+4ull*h[1]>len || (uint64_t)h[10]+4ull*h[3]>len ||
        (uint64_t)h[11]+2ull*h[4]>len || (uint64_t)h[12]+h[5]>len || (uint64_t)h[13]+h[6]>len || h[4]<2) return -1;
    t->total=h[0]; t->strings=h[1]; t->na=h[3]; t->nb=h[4]; t->nc=h[5];
    t->last=d+h[7]; t->a=d+h[10]; t->b=d+h[11]; t->c=d+h[12];
    t->scenes=le16(t->b); t->b1=le16(t->b+2);
    if (2+2*t->scenes>t->nb) return -1;
    for (uint32_t i=0;i<t->scenes;++i) t->count+=le16(t->b+4+4*i);
    if (!t->count || t->count>t->total || 2ull*t->count>t->na || 2ull+2ull*t->scenes+5ull*t->count>t->nb ||
        t->scenes+8ull*t->count>t->strings) return -1;
    t->text=malloc(t->strings*sizeof(Text)); t->rows=malloc(t->count*sizeof(SceneRow));
    uint32_t start=0;
    for (uint32_t i=0;t->text && i<t->strings;++i) {
        uint32_t end=le32(d+h[8]+4*i);
        if (end<start || end>h[6]) { free_scenes(t); return -1; }
        t->text[i]=(Text){d+h[13]+start,end-start}; start=end;
    }
    if (!t->text || !t->rows) { free_scenes(t); return -1; }
    uint32_t r=0;
    for (uint32_t s=0;s<t->scenes;++s)
        for (uint32_t k=le16(t->b+4+4*s);k;--k,++r) {
            SceneRow *row=&t->rows[r];
            row->scene=s;
            memcpy(row->file,t->text+t->scenes+8*r,sizeof(row->file));
            for (int i=0;i<5;++i) row->cond[i]=le16(t->b+2*(2+2*t->scenes+5*r+i));
            memcpy(row->a,t->a+8*r,8); memcpy(row->last,t->last+4*r,4);
        }
    return 0;
}
static int same_conditions(const SceneRow *x,const SceneRow *y) { /* but for the stadium */
    for (int i=0;i<5;++i)
        if ((x->cond[i]>>8==1 ? 0x100 : x->cond[i])!=(y->cond[i]>>8==1 ? 0x100 : y->cond[i])) return 0;
    return x->scene==y->scene;
}
static int row_for(const SceneRow *r,int id) { for (int i=0;i<5;++i) if (r->cond[i]==(0x100|id)) return 1; return 0; }
static unsigned char *write_scenes(const SceneTable *t,const SceneRow *rows,uint32_t count,size_t *out_len) {
    uint32_t rest_text=t->strings-t->scenes-8*t->count, rest_a=t->na-2*t->count, rest_last=t->total-t->count,
             rest_b=t->nb-2-2*t->scenes-5*t->count;
    Buf ends={0},last={0},a={0},b={0},pool={0}; uint16_t end=0;
    #define U16(v) do { uint16_t v_=(uint16_t)(v); unsigned char w_[2]={(unsigned char)v_,(unsigned char)(v_>>8)}; bput(&b,w_,2); } while (0)
    #define STR(x) do { bput(&pool,(x).s,(x).n); unsigned char w_[4]; put_le32(w_,(uint32_t)pool.n); bput(&ends,w_,4); } while (0)
    U16(t->scenes); U16(t->b1);
    for (uint32_t s=0,r=0;s<t->scenes;++s) {
        uint16_t n=0;
        while (r<count && rows[r].scene==s) { ++r; ++n; }
        end=(uint16_t)(end+n); U16(n); U16(end);
        STR(t->text[s]);
    }
    for (uint32_t r=0;r<count;++r) {
        for (int i=0;i<8;++i) STR(rows[r].file[i]);
        for (int i=0;i<5;++i) U16(rows[r].cond[i]);
        bput(&a,rows[r].a,8); bput(&last,rows[r].last,4);
    }
    for (uint32_t i=0;i<rest_text;++i) STR(t->text[t->strings-rest_text+i]);
    #undef U16
    #undef STR
    bput(&b,t->b+2*(size_t)(t->nb-rest_b),2*(size_t)rest_b);
    bput(&a,t->a+4*(size_t)(t->na-rest_a),4*(size_t)rest_a);
    bput(&last,t->last+4*(size_t)t->count,4*(size_t)rest_last);
    const Buf *part[6]={&ends,&last,&a,&b,NULL,&pool};
    uint32_t at[6], pos=0x38;
    for (int i=0;i<6;++i) { at[i]=pos; pos+=part[i] ? (uint32_t)part[i]->n : t->nc; }
    const uint32_t h[14]={(uint32_t)last.n/4,(uint32_t)ends.n/4,0,(uint32_t)a.n/4,(uint32_t)b.n/2,t->nc,(uint32_t)pool.n,
                          at[1],at[0],0,at[2],at[3],at[4],at[5]};
    unsigned char *out=ends.bad||last.bad||a.bad||b.bad||pool.bad ? NULL : malloc(pos);
    if (out) {
        for (int i=0;i<14;++i) put_le32(out+4*i,h[i]);
        for (int i=0;i<6;++i) if (part[i] ? part[i]->n : t->nc) memcpy(out+at[i],part[i] ? part[i]->b : t->c,part[i] ? part[i]->n : t->nc);
        *out_len=pos;
    }
    free(ends.b); free(last.b); free(a.b); free(b.b); free(pool.b);
    return out;
}
static unsigned char *read_host(const char *path,size_t *len) {
    int64_t size=0;
    if (!is_file(path,&size) || size<=0 || size>(16<<20)) return NULL;
    int fd=open(path,O_RDONLY|O_BINARY);
    unsigned char *b=fd>=0 ? malloc((size_t)size) : NULL;
    if (b && read_all(fd,b,(size_t)size,0)) { free(b); b=NULL; }
    if (fd>=0) close(fd);
    *len=(size_t)size;
    return b;
}
static unsigned char *merge_scenes(const unsigned char *raw,size_t len,size_t *out_len) {
    SceneTable base;
    if (parse_scenes(&base,raw,len)) { printf("Sidest: the game's table_ent.bin is not understood: no stadium pack gets its own walk-out\n"); return NULL; }
    uint32_t count=base.count; size_t added=0;
    SceneRow *rows=malloc(count*sizeof(*rows));
    unsigned char **bytes=calloc(pack_total,sizeof(*bytes)), *out=NULL; /* the rows point into these */
    int bad=!rows || !bytes;
    if (!bad) memcpy(rows,base.rows,count*sizeof(*rows));
    for (size_t k=0;!bad && k<pack_total;++k) {
        const Pack *p=packs[k];
        if (!p->scenes) continue;
        SceneTable t; size_t n=0;
        bytes[k]=read_host(p->scenes,&n);
        if (!bytes[k] || parse_scenes(&t,bytes[k],n)) {
            printf("Sidest: stadium pack %s: its table_ent.bin is not understood: the default walk-out is used\n",p->name);
            continue;
        }
        uint32_t own_rows=0;
        for (uint32_t i=0;i<t.count;++i) own_rows+=(uint32_t)row_for(&t.rows[i],p->id);
        if (!own_rows || (uint64_t)count+own_rows>0xFFFF) { free_scenes(&t); continue; }
        uint32_t kept=0;
        for (uint32_t i=0;i<count;++i) if (!row_for(&rows[i],p->id)) rows[kept++]=rows[i];
        count=kept;
        SceneRow *q=realloc(rows,((size_t)count+own_rows)*sizeof(*rows));
        if (!q) { bad=1; free_scenes(&t); break; }
        rows=q;
        for (uint32_t i=0;i<t.count;++i) {
            if (!row_for(&t.rows[i],p->id)) continue;
            SceneRow row=t.rows[i]; const Text name=t.text[row.scene];
            uint32_t s=0;
            while (s<base.scenes && (base.text[s].n!=name.n || memcmp(base.text[s].s,name.s,name.n))) ++s;
            if (s==base.scenes) continue;
            row.scene=s;
            uint32_t at=0; int same=0;
            for (uint32_t j=0;j<count;++j) {
                if (same_conditions(&rows[j],&row)) { at=j+1; same=1; }
                else if (!same && rows[j].scene<=s) at=j+1;
            }
            memmove(rows+at+1,rows+at,(count-at)*sizeof(*rows));
            rows[at]=row; ++count; ++added;
        }
        free_scenes(&t);
    }
    if (!bad && added) out=write_scenes(&base,rows,count,out_len);
    for (size_t k=0;bytes && k<pack_total;++k) free(bytes[k]);
    free(bytes); free(rows); free_scenes(&base);
    return out;
}
/* ---- scene tables for later games' stadiums ---- */
/* Which moments have a table, by its path: 0 for any other file, else the moment's name in `moment`. */
static int scene_moment(const char *key,char moment[16]) {
    static const char head[]="common/demo/fixdemo/"; char want[96];
    if (strncmp(key,head,sizeof(head)-1)) return 0;
    const char *m=key+sizeof(head)-1; size_t n=0;
    while (m[n] && m[n]!='/' && n<15) { moment[n]=m[n]; ++n; }
    moment[n]=0;
    snprintf(want,sizeof(want),"%s%s/table_%s.bin",head,moment,moment);
    return !strcmp(key,want);
}
static const char *tag_in(const char *s) { for (;*s;++s) if (stadium_tag_at(s) && (s[5]<'0' || s[5]>'9')) return s; return NULL; }
/* A later pack's own scene for the one a row of this game names: 1 with its name in `out`, 0 to keep the row's, -1 to
 * leave it out. The same name with the stadium's id; tunnels, goal cameras and the stands at the end are called
 * otherwise in the later games. */
static int own_scene(const Pack *p,const char *moment,Text t,char out[96]) {
    char f[96], key[200]; const int entrance=!strcmp(moment,"ent");
    #define HAS(...) (snprintf(out,96,__VA_ARGS__),snprintf(key,sizeof(key),"@dt12_ps4.cpk/common/demo/fixdemo/%s/cut_data/%s",moment,out),find_override(key)!=NULL)
    if (!t.n || t.n>=sizeof(f)) return 0;
    memcpy(f,t.s,t.n); f[t.n]=0; lowercase(f);
    if (entrance && !strncmp(f,"ent_007_",8)) {
        if (!HAS("ent_obj_passage_%s.fdc",p->tag)) return 0;
        if (strstr(f,"_obj")) return 1;
        return HAS("ent_007_%s%s",p->tag,strstr(f,"_mob") ? "_mob.fdc" : strstr(f,"cam.fdc") ? "_cmn_cam.fdc" : strstr(f,"_pl.fdc") ? "_cmn_pl.fdc" : "_cmn_judge.fdc") ? 1 : -1;
    }
    const char *tag=tag_in(f);
    if (!tag) return 0;
    if (HAS("%.*s%s%s",(int)(tag-f),f,p->tag,tag+5)) return 1;
    if (!strcmp(moment,"goal") && starts(f,"goal_ins_st")) {
        const char *kind=!strncmp(tag+5,"_home_",6) ? "home_g4" : !strncmp(tag+5,"_away_",6) ? "away_g4" : !strcmp(tag+5,"_tv.fdc") ? "tv" : NULL;
        return kind && HAS("goal_%s_%s.fdc",p->tag,kind);
    }
    if (!strcmp(moment,"end") && !strncmp(f,"end_audience_st",15)) return HAS("end_audience_%s_ha%s",p->tag,tag+5);
    return 0;
    #undef HAS
}
/* The rows of the later packs. A stadium this game also has gets a copy of its rows; any other one copies of the rows
 * for stadiums without their own, where the pack has a scene of its own. Either gets st002's for an aerial opening only
 * the later game has. */
typedef struct { char **s; size_t n; } NameList;
static int text_has(Text t,const char *what) { const size_t n=strlen(what); for (size_t i=0;i+n<=t.n;++i) if (!memcmp(t.s+i,what,n)) return 1; return 0; }
/* `around`: it shows the pack's own surroundings and no camera of another stadium, which would fly elsewhere. */
static int own_row(const Pack *p,const char *moment,const SceneRow *r,SceneRow *q,NameList *names,int *around) { /* how many scenes are the pack's, -1 without memory */
    int own=0, k=0, strange=0; *q=*r;
    for (int i=0;i<5;++i) if (q->cond[i]>>8==1) q->cond[i]=(uint16_t)(0x100|p->id);
    memset(q->file,0,sizeof(q->file));
    for (int i=0;i<8;++i) {
        char name[96]; const int what=own_scene(p,moment,r->file[i],name);
        if (what<0) continue;
        if (!what && text_has(r->file[i],"_cam")) strange=1;
        q->file[k]=r->file[i];
        if (what) {
            char **more=realloc(names->s,(names->n+1)*sizeof(*more)), *copy=copy_string(name);
            if (more) names->s=more;
            if (!more || !copy) { free(copy); return -1; }
            names->s[names->n++]=copy; q->file[k]=(Text){(unsigned char *)copy,(uint32_t)strlen(copy)}; ++own;
            if (strstr(copy,"_stadiumbg_")) *around=1;
        }
        ++k;
    }
    if (strange) *around=0;
    return own;
}
static unsigned char *later_rows(const unsigned char *raw,size_t len,const char *moment,size_t *out_len) {
    SceneTable t;
    if (parse_scenes(&t,raw,len)) { printf("Sidest: the game's table_%s.bin is not understood: later stadiums get its default scenes\n",moment); return NULL; }
    SceneRow *rows=malloc(t.count*sizeof(*rows)); uint32_t count=t.count, added=0; NameList names={0}; int bad=!rows; unsigned char *out=NULL;
    if (!bad) memcpy(rows,t.rows,count*sizeof(*rows));
    for (size_t k=0;!bad && k<pack_total;++k) {
        const Pack *p=packs[k]; const int from=atoi(p->from+2); int has=0; uint32_t n=0, mine=0;
        if (!p->later) continue;
        for (uint32_t i=0;i<t.count;++i) { has|=row_for(&t.rows[i],from); mine+=(uint32_t)row_for(&t.rows[i],p->id); }
        SceneRow *more=mine ? NULL : malloc(2*(size_t)count*sizeof(*more));
        if (mine) continue; /* the game's own table has this id */
        if (!more) { bad=1; break; }
        for (uint32_t i=0;i<count && !bad;++i) {
            SceneRow q; int around=0; const int copied=has && row_for(&rows[i],from), open=!has && row_for(&rows[i],0), aerial=from!=2 && row_for(&rows[i],2);
            more[n++]=rows[i];
            if (!copied && !open && !aerial) continue;
            const int own=own_row(p,moment,&rows[i],&q,&names,&around);
            if (own<0) { bad=1; break; }
            int use=copied || (open && own) || (aerial && around);
            for (uint32_t j=0;use && aerial && has && j<count;++j) { /* its own row has one already */
                SceneRow a; int over=0;
                if (!row_for(&rows[j],from) || !same_conditions(&rows[j],&rows[i])) continue;
                if (own_row(p,moment,&rows[j],&a,&names,&over)<0) bad=1;
                use=!over;
            }
            for (uint32_t j=0;use && from!=2 && (open || (copied && !around)) && j<count;++j) { /* the aerial opening takes its place */
                SceneRow a; int over=0;
                if (!row_for(&rows[j],2) || !same_conditions(&rows[j],&rows[i])) continue;
                if (own_row(p,moment,&rows[j],&a,&names,&over)<0) bad=1;
                use=!over;
            }
            if (use) { more[n++]=q; ++added; }
        }
        free(rows); rows=more; count=n;
        if (count>0xFFFF) bad=1;
    }
    if (!bad && added) out=write_scenes(&t,rows,count,out_len);
    if (out) printf("Sidest: table_%s.bin: %u rows for later games' stadiums\n",moment,added);
    for (size_t i=0;i<names.n;++i) free(names.s[i]);
    free(names.s); free(rows); free_scenes(&t);
    return out;
}

/* ---- views --------------------------------------------------------------------------------- */
typedef struct { int64_t start,len; Override *o; } Ext;
typedef struct { int64_t off,len; unsigned char *buf; } Mem; /* bytes the loader serves from memory */
struct SidestView {
    int64_t real_size, aligned, total;
    Mem mem[2]; int nmem;
    Ext *ext; size_t next;
    Override **owned; size_t nowned; /* generated files */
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
static void free_owned(Override *o) { if (o) { free(o->key); free(o->name); free(o->host); free(o->mem); free(o); } }
static void free_view(SidestView *v) {
    if (!v) return;
    for (int i=0;i<v->nmem;++i) free(v->mem[i].buf);
    for (size_t i=0;i<v->nowned;++i) free_owned(v->owned[i]);
    free(v->owned); free(v->ext); free(v);
}
void sidest_view_free(SidestView *v) { free_view(v); }
int64_t sidest_view_size(const SidestView *v) { return v->total; }
static Override *own(SidestView *v,const char *name,const char *host,unsigned char *mem,int64_t size) {
    Override *o=calloc(1,sizeof(*o));
    Override **list=realloc(v->owned,(v->nowned+1)*sizeof(*list));
    if (!o || !list) { free(o); free(mem); if (list) v->owned=list; return NULL; }
    v->owned=list;
    o->name=copy_string(name); o->key=copy_string(name); o->host=copy_string(host); o->mem=mem; o->size=size;
    if (!o->name || !o->key || !o->host) { free_owned(o); return NULL; }
    lowercase(o->key);
    v->owned[v->nowned++]=o;
    return o;
}
/* Bytes of an existing entry (stored, not compressed); NULL otherwise. */
static unsigned char *entry_bytes(const Utf *t,uint32_t r,int csize,int cext,int coff,int fd,int64_t base,size_t *len) {
    uint64_t size=0,ext=0,off=0;
    if (utf_number(t,csize,r,&size) || utf_number(t,cext,r,&ext) || utf_number(t,coff,r,&off) || size!=ext || !size || size>(16u<<20)) return NULL;
    unsigned char *b=malloc((size_t)size);
    if (!b || read_all(fd,b,(size_t)size,base+(int64_t)off)) { free(b); return NULL; }
    *len=(size_t)size;
    return b;
}
/* Team.bin: the u16 at 16 of a team's 1,400-byte row is its home stadium. NULL when no team in it is changed. */
#define TEAM_ROW 1400
static unsigned char *patch_team_table(const unsigned char *raw,size_t len,size_t *out_len) {
    size_t n; int zipped;
    unsigned char *data=unwrap(raw,len,&n,&zipped);
    if (!data) return NULL;
    size_t changed=0;
    for (size_t at=0;n%TEAM_ROW==0 && at+TEAM_ROW<=n;at+=TEAM_ROW) {
        const uint32_t id=data[at+8]|(uint32_t)data[at+9]<<8|(uint32_t)data[at+10]<<16|(uint32_t)data[at+11]<<24;
        for (size_t i=0;i<home_total;++i) if (homes[i].team==id) {
            data[at+16]=(unsigned char)homes[i].stadium; data[at+17]=(unsigned char)(homes[i].stadium>>8);
            ++changed;
        }
    }
    unsigned char *out=changed ? wrap(raw,data,n,zipped,out_len) : NULL;
    free(data);
    return out;
}
/* The stadium list, Stadium.bin and the walk-out table get the rows of the stadium packs; the last
 * one also when a mod of another kind replaces it. */
static Override *generated_for(SidestView *v,const char *key,const Override *mod,const Utf *t,uint32_t r,int csize,int cext,int coff,int fd,int64_t base) {
    char moment[16];
    if (scene_moment(key,moment)) {
        size_t len=0,out_len=0, with=0, later=0; const int entrance=!strcmp(key,SCENE_TABLE);
        for (size_t k=0;k<pack_total;++k) { with+=entrance && packs[k]->scenes; later+=packs[k]->later!=NULL; }
        unsigned char *orig=!with && !later ? NULL : mod ? read_host(mod->host,&len) : entry_bytes(t,r,csize,cext,coff,fd,base,&len);
        unsigned char *out=orig && with ? merge_scenes(orig,len,&out_len) : NULL;
        if (orig && later) {
            size_t n=0; unsigned char *more=later_rows(out ? out : orig,out ? out_len : len,moment,&n);
            if (more) { free(out); out=more; out_len=n; }
        }
        free(orig);
        return out ? own(v,key,"(stadium packs: scene rows added)",out,(int64_t)out_len) : NULL;
    }
    if (home_total && !strcmp(key,"common/etc/pesdb/team.bin")) { /* a mod's table too */
        size_t len=0,out_len=0;
        unsigned char *orig=mod ? read_host(mod->host,&len) : entry_bytes(t,r,csize,cext,coff,fd,base,&len);
        unsigned char *out=orig ? patch_team_table(orig,len,&out_len) : NULL;
        free(orig);
        return out ? own(v,key,"(stadium packs: home teams set)",out,(int64_t)out_len) : NULL;
    }
    if (mod) return NULL;
    int stadiums=!strcmp(key,"common/etc/pesdb/stadium.bin"), list=!strcmp(key,"common/etc/data_st_list.bin"),
        order=!strcmp(key,"common/etc/pesdb/stadiumorder.bin"), conf=!strcmp(key,"common/etc/pesdb/stadiumorderinconfederation.bin");
    if (!pack_total || (!stadiums && !list && !order && !conf)) return NULL;
    size_t len=0,out_len=0;
    unsigned char *orig=entry_bytes(t,r,csize,cext,coff,fd,base,&len);
    if (!orig) return NULL;
    unsigned char *out=stadiums ? patch_stadium_table(orig,len,&out_len) : list ? patch_stadium_list(orig,len,&out_len) :
                       patch_stadium_order(orig,len,conf,&out_len);
    free(orig);
    if (!out) return NULL;
    char name[1100]; snprintf(name,sizeof(name),"%s",key);
    return own(v,name,stadiums ? "(stadium packs: rows added)" : list ? "(stadium packs: ids added)" : "(stadium packs: menu slots added)",out,(int64_t)out_len);
}

/* ---- the soundtrack ------------------------------------------------------------------------ */
int (*sidest_cue_sheet)(const uint8_t *,size_t,FILE *,int64_t,int64_t,char *,char *,size_t);
#define CUE_SHEET "common/sound/menu/acb/bgm_p2p.acb"
#define WAVE_BANK "common/sound/menu/awb/bgm_p2p.awb"
/* The music cue sheet and its wave bank with the songs of Sidest/music added, made from the archive's pair or a
 * mod's, for the two rows of the table that hold them. Both are made before any row is patched; left NULL when the
 * archive has no soundtrack or they cannot be made. */
static void music_pair(SidestView *v,const Utf *t,int cdir,int cfile,int csize,int cext,int coff,
                       const char *host_path,int fd,int64_t base,uint32_t row[2],Override *made[2]) {
    static const char *const want[2]={CUE_SHEET,WAVE_BANK};
    row[0]=row[1]=UINT32_MAX; made[0]=made[1]=NULL;
    if (!sidest_cue_sheet) return;
    for (uint32_t r=0;r<t->nrows;++r) {
        const char *dir=utf_string(t,cdir,r), *file=utf_string(t,cfile,r);
        char k[1024];
        if (!file || (size_t)snprintf(k,sizeof(k),"%s%s%s",dir ? dir : "",dir && *dir ? "/" : "",file)>=sizeof(k)) continue;
        lowercase(k);
        for (int i=0;i<2;++i) if (!strcmp(k,want[i])) row[i]=r;
    }
    if (row[0]==UINT32_MAX || row[1]==UINT32_MAX) return;
    const Override *mod[2];
    for (int i=0;i<2;++i) {
        char scoped[1100];
        snprintf(scoped,sizeof(scoped),"@%s/%s",v->name,want[i]);
        lowercase(scoped);
        mod[i]=find_override(scoped);
        if (!mod[i]) mod[i]=find_override(want[i]);
    }
    size_t acb_len=0;
    unsigned char *acb=mod[0] ? read_host(mod[0]->host,&acb_len) : entry_bytes(t,row[0],csize,cext,coff,fd,base,&acb_len);
    FILE *awb=acb ? fopen(mod[1] ? mod[1]->host : host_path,"rb") : NULL;
    uint64_t off=0,len=0;
    int bad=!awb;
    if (!bad && mod[1]) len=(uint64_t)mod[1]->size;
    else if (!bad) { bad=utf_number(t,coff,row[1],&off) || utf_number(t,csize,row[1],&len); off+=(uint64_t)base; }
    char paths[2][1100];
    int64_t size[2]={0,0};
    if (!bad) bad=sidest_cue_sheet(acb,acb_len,awb,(int64_t)off,(int64_t)len,paths[0],paths[1],sizeof(paths[0]));
    if (!bad) bad=!is_file(paths[0],&size[0]) || !is_file(paths[1],&size[1]);
    if (!bad) for (int i=0;i<2;++i) made[i]=own(v,want[i],paths[i],NULL,size[i]);
    if (bad || !made[0] || !made[1]) {
        made[0]=made[1]=NULL; /* one without the other would not match */
        printf("Sidest: music: the soundtrack of %s cannot be extended\n",v->name);
    }
    if (awb) fclose(awb);
    free(acb);
}

/* ---- new entries --------------------------------------------------------------------------- */
/* A file in a mod folder named "@<archive>/<path>" that the archive does not hold becomes a new entry.
 * The table of contents then needs more rows than the file has room for, so a complete new table is
 * placed after the end of the archive and the header is patched to point at it. */
typedef struct { Override *o; const char *dir, *file; size_t dir_len; int64_t rel; const char *path; } Add;
/* Same order as cmp_add_row: the adds are merged into the table in one pass, so any other order among
 * them leaves some where the game's binary search does not look, and it waits for those for ever [V]. */
static int cmp_add(const void *a,const void *b) {
    const char *p=((const Add *)a)->path, *q=((const Add *)b)->path;
    while (*p && upper((unsigned char)*p)==upper((unsigned char)*q)) { ++p; ++q; }
    return upper((unsigned char)*p)-upper((unsigned char)*q);
}
/* The game's archives keep the same order as its stadium archives (see cmp_synth): the whole path
 * "dir/file" compared upper-cased [V, dt00/dt03/dt15/dt30 2026-12-10]. */
static int cmp_add_row(const Add *a,const char *dir,const char *file) {
    const char *p=a->dir, *q=dir ? dir : "";
    size_t pn=a->dir_len;
    int pd=1, qd=1;
    for (;;) {
        int c=pd ? (pn ? upper((unsigned char)*p) : '/') : upper((unsigned char)*p);
        int e=*q ? upper((unsigned char)*q) : qd ? '/' : 0;
        if (c!=e) return c-e;
        if (!c) return 0;
        if (pd) { if (pn) { ++p; --pn; } else { pd=0; p=a->file; } } else ++p;
        if (*q) ++q; else if (qd) { qd=0; q=file ? file : ""; }
    }
}
static int push_add(Add **adds,size_t *n,Override *o,const char *path) {
    Add *a=realloc(*adds,(*n+1)*sizeof(*a));
    if (!a) return -1;
    *adds=a;
    const char *last=strrchr(path,'/');
    a[(*n)++]=(Add){o,last ? path : path+strlen(path),last ? last+1 : path,last ? (size_t)(last-path) : 0,0,path};
    return 0;
}
static int store_cell(const Column *c,unsigned char *row,uint64_t v) {
    size_t sz=type_size(c->type);
    if (c->storage!=0x50 || !sz || sz>8 || c->type==8 || c->type==0xA || c->type==0xB) return -1;
    if (sz<8 && (v>>(sz*8))) return -1;
    for (size_t i=0;i<sz;++i) row[c->row_offset+i]=(unsigned char)(v>>(8*(sz-1-i)));
    return 0;
}
static int store_string(const Column *c,unsigned char *row,uint32_t offset) {
    if (c->storage!=0x50 || c->type!=0xA) return -1;
    put_be32(row+c->row_offset,offset);
    return 0;
}
/* The table with the adds merged into the sorted row order; NULL if a field is too narrow. */
static unsigned char *grow_table(const Utf *t,Add *adds,size_t k,int cdir,int cfile,int csize,int cext,int coff,int cid,size_t *out_len) {
    uint32_t n=t->nrows; size_t total=(size_t)n+k;
    size_t pool_len=t->data_off-t->str_off, extra=16;
    for (size_t i=0;i<k;++i) extra+=adds[i].dir_len+strlen(adds[i].file)+2;
    size_t data_len=t->len-8-t->data_off;
    unsigned char *pool=malloc(pool_len+extra);
    uint32_t *dir_at=malloc(k*sizeof(uint32_t)), *file_at=malloc(k*sizeof(uint32_t));
    int *order=malloc(total*sizeof(int));
    if (!pool || !dir_at || !file_at || !order) { free(pool); free(dir_at); free(file_at); free(order); return NULL; }
    memcpy(pool,t->b+8+t->str_off,pool_len);
    size_t pl=pool_len;
    for (size_t i=0;i<k;++i) {
        long at=find_pool_string(pool,pl,adds[i].dir,adds[i].dir_len);
        if (at<0) { at=(long)pl; memcpy(pool+pl,adds[i].dir,adds[i].dir_len); pl+=adds[i].dir_len; pool[pl++]=0; }
        dir_at[i]=(uint32_t)at;
        size_t fl=strlen(adds[i].file);
        at=find_pool_string(pool,pl,adds[i].file,fl);
        if (at<0) { at=(long)pl; memcpy(pool+pl,adds[i].file,fl); pl+=fl; pool[pl++]=0; }
        file_at[i]=(uint32_t)at;
    }
    while (pl&7) pool[pl++]=0;
    size_t ai=0, w=0;
    for (uint32_t j=0;j<=n;++j) {
        while (ai<k && (j==n || cmp_add_row(&adds[ai],utf_string(t,cdir,j),utf_string(t,cfile,j))<0)) order[w++]=-(int)(++ai);
        if (j<n) order[w++]=(int)j;
    }
    size_t rows_at=8+(size_t)t->rows_off, rows_bytes=(size_t)t->rowlen*total;
    size_t len=rows_at+rows_bytes+pl+data_len;
    unsigned char *out=calloc(1,(len+7)&~(size_t)7);
    if (!out) { free(pool); free(dir_at); free(file_at); free(order); return NULL; }
    memcpy(out,t->b,rows_at);
    int bad=0, prev=0;
    for (size_t r=0;r<total && !bad;++r) {
        unsigned char *row=out+rows_at+r*t->rowlen;
        if (order[r]>=0) { memcpy(row,t->b+rows_at+(size_t)order[r]*t->rowlen,t->rowlen); prev=order[r]; continue; }
        size_t i=(size_t)(-order[r]-1);
        memcpy(row,t->b+rows_at+(size_t)prev*t->rowlen,t->rowlen);
        bad=store_string(&t->col[cdir],row,dir_at[i]) || store_string(&t->col[cfile],row,file_at[i]) ||
            store_cell(&t->col[csize],row,(uint64_t)adds[i].o->size) || store_cell(&t->col[cext],row,(uint64_t)adds[i].o->size) ||
            store_cell(&t->col[coff],row,(uint64_t)adds[i].rel) || (cid>=0 && store_cell(&t->col[cid],row,n+i));
    }
    if (!bad) {
        memcpy(out+rows_at+rows_bytes,pool,pl);
        memcpy(out+rows_at+rows_bytes+pl,t->b+8+t->data_off,data_len);
        len=(len+7)&~(size_t)7;
        put_be32(out+4,(uint32_t)(len-8));
        put_be32(out+12,(uint32_t)(t->rows_off+rows_bytes));
        put_be32(out+16,(uint32_t)(t->rows_off+rows_bytes+pl));
        put_be32(out+28,(uint32_t)total);
        *out_len=len;
    }
    free(pool); free(dir_at); free(file_at); free(order);
    if (bad) { free(out); return NULL; }
    return out;
}
static int header_ok(const Utf *h) {
    static const char *const need[]={"TocOffset","ContentOffset","Files"};
    for (int i=0;i<3;++i) {
        int c=utf_find(h,need[i]);
        if (c<0 || (h->col[c].storage!=0x50 && h->col[c].storage!=0x30) || !type_size(h->col[c].type) || h->col[c].type==8 || h->col[c].type==0xA) return 0;
    }
    return 1;
}
/* "stNNN" in a path replaced by "st###", so the folders of different stadiums compare equal. */
static void stadium_pattern(char *s) {
    for (char *p=s;p[0] && p[1] && p[2] && p[3] && p[4];++p)
        if (stadium_tag_at(p)) { p[2]=p[3]=p[4]='#'; p+=4; }
}
/* Does the archive keep other stadiums' files in the folder this path belongs to? */
static int has_sibling_folder(const Utf *t,int cdir,const char *path) {
    char want[1024]; snprintf(want,sizeof(want),"%s",path);
    char *last=strrchr(want,'/');
    if (!last) return 0;
    *last=0; lowercase(want); stadium_pattern(want);
    char prev[1024]="";
    for (uint32_t r=0;r<t->nrows;++r) {
        const char *dir=utf_string(t,cdir,r);
        if (!dir || !strcmp(dir,prev)) continue;
        snprintf(prev,sizeof(prev),"%s",dir);
        char d[1024]; snprintf(d,sizeof(d),"%s",dir); lowercase(d); stadium_pattern(d);
        if (!strcmp(d,want)) return 1;
    }
    return 0;
}

static SidestView *build_view(const char *host_path,int host_fd,int verbose) {
    if ((!override_total && !pack_total && !sidest_cue_sheet) || !host_path || !ends_with_cpk(host_path)) return NULL;
    HostStat st;
    if (host_fd<0 || host_fstat(host_fd,&st)) return NULL;
    int64_t real=(int64_t)st.st_size;
    if (real<64) return NULL;
    int64_t hdr_off,toc_table_off; size_t hdr_len,toc_len;
    unsigned char *hdr=read_block(host_fd,0,"CPK ",real,&hdr_off,&hdr_len);
    if (!hdr) return NULL;
    Utf h; uint64_t toc_pos=0,content=0;
    int hdr_encrypted=memcmp(hdr,"@UTF",4)!=0;
    if (hdr_encrypted) xor_stream(hdr,hdr_len);
    if (utf_parse(&h,hdr,hdr_len) || h.nrows<1 ||
        utf_number(&h,utf_find(&h,"TocOffset"),0,&toc_pos) || !toc_pos) { free(hdr); return NULL; }
    int cc=utf_find(&h,"ContentOffset");
    if (cc>=0) utf_number(&h,cc,0,&content);
    unsigned char toc_head[16];
    if (read_all(host_fd,toc_head,16,(int64_t)toc_pos)) { free(hdr); return NULL; }
    unsigned char *toc=read_block(host_fd,(int64_t)toc_pos,"TOC ",real,&toc_table_off,&toc_len);
    if (!toc) { free(hdr); return NULL; }
    Utf t;
    int encrypted=memcmp(toc,"@UTF",4)!=0;
    if (encrypted) xor_stream(toc,toc_len);
    if (utf_parse(&t,toc,toc_len)) { free(hdr); free(toc); return NULL; }
    int cdir=utf_find(&t,"DirName"), cfile=utf_find(&t,"FileName"), csize=utf_find(&t,"FileSize"),
        cext=utf_find(&t,"ExtractSize"), coff=utf_find(&t,"FileOffset"), cid=utf_find(&t,"ID");
    if (cdir<0 || cfile<0 || csize<0 || cext<0 || coff<0 ||
        !utf_cell(&t,csize,0) || !utf_cell(&t,cext,0) || !utf_cell(&t,coff,0)) { free(hdr); free(toc); return NULL; }
    int64_t base=(content && content<toc_pos) ? (int64_t)content : (int64_t)toc_pos;
    SidestView *v=calloc(1,sizeof(*v));
    unsigned char *claimed=calloc(override_total+1,1), *pack_seen=calloc(pack_total+1,1);
    if (!v || !claimed || !pack_seen) { free(v); free(claimed); free(pack_seen); free(hdr); free(toc); return NULL; }
    const char *slash=strrchr(host_path,'/'), *back=strrchr(host_path,92);
    if (back && (!slash || back>slash)) slash=back;
    snprintf(v->name,sizeof(v->name),"%s",slash ? slash+1 : host_path);
    v->real_size=real; v->aligned=align_up(real);
    char prefix[100];
    snprintf(prefix,sizeof(prefix),"@%s/",v->name);
    lowercase(prefix);
    size_t prefix_len=strlen(prefix);
    int64_t cursor=v->aligned;
    size_t replaced=0;
    int stadium_archives=0; /* the archive keeps Asset/model/bg/stNNN.cpk files */
    uint32_t hit_donor=UINT32_MAX;
    uint32_t music_row[2];
    Override *music[2];
    music_pair(v,&t,cdir,cfile,csize,cext,coff,host_path,host_fd,base,music_row,music);
    for (uint32_t r=0;r<t.nrows;++r) {
        const char *dir=utf_string(&t,cdir,r), *file=utf_string(&t,cfile,r);
        if (!file) continue;
        char key[1024];
        if ((size_t)snprintf(key,sizeof(key),"%s%s%s",dir ? dir : "",dir && *dir ? "/" : "",file)>=sizeof(key)) continue;
        lowercase(key);
        if (!strncmp(key,"asset/model/bg/st",17) && strlen(key)==24 && stadium_tag_at(key+15) && !strcmp(key+20,".cpk")) stadium_archives=1;
        if (hit_donor==UINT32_MAX && !strncmp(key,"common/render/model/bg/hit/stadium/st",37) && strstr(key,"/hit_stand.geom")) hit_donor=r;
        /* "@<archive>/<path>" (a folder named @dt04_ps4.cpk in the mod) applies to that archive only and
         * wins over the same path without a prefix. */
        char scoped[1100];
        snprintf(scoped,sizeof(scoped),"@%s/%s",v->name,key);
        lowercase(scoped);
        Override *o=find_override(scoped);
        if (!o) o=find_override(key);
        if (o) claimed[o-overrides]=1;
        for (size_t k=0;!o && k<pack_total;++k) if (!strcmp(key,packs[k]->archive.key)) { o=&packs[k]->archive; pack_seen[k]=1; }
        Override *made=r==music_row[0] ? music[0] : r==music_row[1] ? music[1] : NULL;
        if (!made) made=generated_for(v,key,o,&t,r,csize,cext,coff,host_fd,base);
        if (made) o=made;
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
        if (!e) { free_view(v); free(claimed); free(pack_seen); free(hdr); free(toc); return NULL; }
        v->ext=e;
        v->ext[v->next++]=(Ext){cursor,o->size,o};
        ++replaced;
        __atomic_store_n(&o->matched,1,__ATOMIC_RELAXED);
        if (verbose) printf("Sidest: replace %s in %s: %llu -> %lld bytes, from %s\n",key,host_path,(unsigned long long)old_size,(long long)o->size,o->host);
        cursor=align_up(cursor+o->size);
    }
    /* New entries. */
    Add *adds=NULL; size_t nadds=0;
    for (size_t i=0;i<override_total;++i) {
        if (claimed[i]) continue;
        if (!strncmp(overrides[i].key,prefix,prefix_len)) push_add(&adds,&nadds,&overrides[i],overrides[i].name+prefix_len);
        /* A stadium pack's own file goes where the archive keeps the same file of other stadiums. */
        else if (overrides[i].pack && overrides[i].key[0]!='@' && has_sibling_folder(&t,cdir,overrides[i].key))
            push_add(&adds,&nadds,&overrides[i],overrides[i].name);
    }
    for (size_t k=0;k<pack_total;++k) {
        Pack *p=packs[k];
        if (stadium_archives && !pack_seen[k]) push_add(&adds,&nadds,&p->archive,p->archive.name);
        /* No collision data in the pack: borrow another stadium's, so the game finds the file. */
        if (!p->has_hit && hit_donor!=UINT32_MAX) {
            size_t len=0;
            unsigned char *b=entry_bytes(&t,hit_donor,csize,cext,coff,host_fd,base,&len);
            const char *donor=utf_string(&t,cdir,hit_donor);
            char name[200]; snprintf(name,sizeof(name),"common/render/model/bg/hit/stadium/%s/hit_stand.geom",p->tag);
            char note[200]; snprintf(note,sizeof(note),"(collision data of %s: the pack has none)",donor ? donor+35 : "another stadium");
            Override *g=b ? own(v,name,note,b,(int64_t)len) : NULL;
            if (g) push_add(&adds,&nadds,g,g->name);
        }
    }
    free(claimed); free(pack_seen);
    unsigned char *new_toc=NULL; size_t new_toc_len=0; int64_t toc_virt=0;
    if (nadds) {
        if (!header_ok(&h)) {
            printf("Sidest: %s: cannot add files (the archive header lacks TocOffset, ContentOffset or Files)\n",host_path);
            nadds=0;
        } else {
            qsort(adds,nadds,sizeof(*adds),cmp_add);
            int64_t at=cursor;
            for (size_t i=0;i<nadds;++i) { adds[i].rel=at-base; at=align_up(at+adds[i].o->size); }
            new_toc=grow_table(&t,adds,nadds,cdir,cfile,csize,cext,coff,cid,&new_toc_len);
            if (!new_toc) {
                printf("Sidest: %s: cannot add files (a table field is too narrow)\n",host_path);
                nadds=0;
            }
        }
    }
    if (nadds) {
        for (size_t i=0;i<nadds;++i) {
            Ext *e=realloc(v->ext,(v->next+1)*sizeof(*e));
            if (!e) { free_view(v); free(adds); free(new_toc); free(hdr); free(toc); return NULL; }
            v->ext=e;
            v->ext[v->next++]=(Ext){cursor,adds[i].o->size,adds[i].o};
            __atomic_store_n(&adds[i].o->matched,1,__ATOMIC_RELAXED);
            if (verbose) printf("Sidest: add %s to %s: %lld bytes, from %s\n",adds[i].path,host_path,(long long)adds[i].o->size,adds[i].o->host);
            cursor=align_up(cursor+adds[i].o->size);
        }
        toc_virt=cursor;
        int64_t block=16+(int64_t)new_toc_len;
        unsigned char *blk=malloc((size_t)block);
        if (!blk) { free_view(v); free(adds); free(new_toc); free(hdr); free(toc); return NULL; }
        memcpy(blk,toc_head,16);
        for (int i=0;i<8;++i) blk[8+i]=(unsigned char)((uint64_t)new_toc_len>>(8*i));
        memcpy(blk+16,new_toc,new_toc_len);
        if (encrypted) xor_stream(blk+16,new_toc_len);
        free(new_toc);
        /* The header points at the new table; entry offsets stay relative to the old base. */
        if (utf_store_any(&h,utf_find(&h,"TocOffset"),(uint64_t)toc_virt) || utf_store_any(&h,cc,(uint64_t)base) ||
            utf_store_any(&h,utf_find(&h,"Files"),(uint64_t)t.nrows+nadds)) {
            printf("Sidest: %s: cannot patch the archive header\n",host_path);
            free(blk); free_view(v); free(adds); free(hdr); free(toc); return NULL;
        }
        utf_store_any(&h,utf_find(&h,"TocSize"),(uint64_t)block); /* optional column */
        if (hdr_encrypted) xor_stream(hdr,hdr_len);
        v->mem[0]=(Mem){hdr_off,(int64_t)hdr_len,hdr};
        v->mem[1]=(Mem){toc_virt,block,blk};
        v->nmem=2;
        hdr=NULL;
        v->total=toc_virt+block;
        if (verbose) printf("Sidest: %s: %zu file(s) added, table of contents moved to offset %lld\n",host_path,nadds,(long long)toc_virt);
        free(toc);
    } else {
        if (!v->next) { free_view(v); free(adds); free(hdr); free(toc); return NULL; }
        if (encrypted) xor_stream(toc,toc_len);
        v->mem[0]=(Mem){toc_table_off,(int64_t)toc_len,toc};
        v->nmem=1;
        v->total=cursor;
    }
    free(adds); free(hdr);
    if (verbose && replaced) printf("Sidest: %s: %zu file(s) replaced from the Sidest folder\n",host_path,replaced);
    return v;
}

SidestView *sidest_view_open(const char *host_path,int host_fd) { return build_view(host_path,host_fd,1); }

/* The game may stat an archive before opening it; both must report the same size. Cached per path;
 * sidest_configure clears the cache. */
int64_t sidest_archive_size(const char *host_path,int64_t real_size) {
    if ((!override_total && !pack_total && !sidest_cue_sheet) || !ends_with_cpk(host_path)) return real_size;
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

/* Sidest/stadium-scenes.log: the stadiums and cut scene files of mods the game opened since it started, each once. A
 * scene that is missing there while its stadium is listed was not chosen: the game's own played. */
static void note_scene(const char *key) {
    const char *k=key[0]=='@' && strchr(key,'/') ? strchr(key,'/')+1 : key; const size_t n=strlen(k);
    if (!scene_log[0] || !((!strncmp(k,"common/demo/",12) && n>4 && strcmp(k+n-4,"ftex")) || !strncmp(k,"asset/model/bg/",15))) return;
    FILE *f=fopen(scene_log,"ab");
    if (f) { fprintf(f,"%s\n",k); fclose(f); }
}
static int64_t read_extra(const SidestView *v,const Ext *e,void *buf,uint64_t n,int64_t off_in_ext) {
    Override *o=e->o;
    /* generated files belong to the view: logged once per opened archive */
    if (!__atomic_exchange_n(&o->served,1,__ATOMIC_RELAXED)) {
        printf("Sidest: the game is reading %s%s from %s\n",o->synth ? "the generated " : o->mem ? "generated " : "replacement ",o->key,v->name);
        note_scene(o->key);
    }
    memset(buf,0,(size_t)n);
    if (off_in_ext>=e->len) return (int64_t)n;
    uint64_t want=n;
    if ((uint64_t)(e->len-off_in_ext)<want) want=(uint64_t)(e->len-off_in_ext);
    if (o->synth) { synth_read(o->synth,buf,want,off_in_ext); return (int64_t)n; }
    if (o->mem) { memcpy(buf,o->mem+off_in_ext,(size_t)want); return (int64_t)n; }
    int fd=open(o->host,O_RDONLY|O_BINARY);
    if (fd<0) return (int64_t)n; /* file vanished: zeros rather than an error mid-read */
    int64_t r=pread(fd,buf,(size_t)want,off_in_ext+o->at);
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
        const Mem *m=NULL;
        for (int i=0;i<v->nmem;++i) if (o>=v->mem[i].off && o<v->mem[i].off+v->mem[i].len) m=&v->mem[i];
        if (m) {
            chunk=(uint64_t)(m->off+m->len-o); if (chunk>left) chunk=left;
            memcpy(out+done,m->buf+(o-m->off),(size_t)chunk);
        } else if (o<v->real_size) {
            int64_t end=v->real_size;
            for (int i=0;i<v->nmem;++i) if (v->mem[i].off>o && v->mem[i].off<end) end=v->mem[i].off;
            chunk=(uint64_t)(end-o); if (chunk>left) chunk=left;
            int64_t r=pread(host_fd,out+done,(size_t)chunk,o);
            if (r<0) return -errno;
            if (r==0) return done ? (int64_t)done : 0;
            chunk=(uint64_t)r;
        } else if (o<v->aligned) {
            chunk=(uint64_t)(v->aligned-o); if (chunk>left) chunk=left;
            memset(out+done,0,(size_t)chunk);
        } else {
            int64_t area_end=v->next ? align_up(v->ext[v->next-1].start+v->ext[v->next-1].len) : v->aligned;
            if (o>=area_end) { /* padding up to a table placed after the last file */
                int64_t end=v->total;
                for (int i=0;i<v->nmem;++i) if (v->mem[i].off>o && v->mem[i].off<end) end=v->mem[i].off;
                chunk=(uint64_t)(end-o); if (chunk>left) chunk=left;
                memset(out+done,0,(size_t)chunk);
            } else {
                size_t lo=0,hi=v->next;
                while (hi-lo>1) { size_t mid=(lo+hi)/2; if (v->ext[mid].start<=o) lo=mid; else hi=mid; }
                const Ext *e=&v->ext[lo];
                int64_t end=align_up(e->start+e->len);
                chunk=(uint64_t)(end-o); if (chunk>left) chunk=left;
                read_extra(v,e,out+done,chunk,o-e->start);
            }
        }
        done+=chunk;
    }
    return (int64_t)done;
}

void sidest_report(void) {
    if (!override_total && !pack_total) return;
    size_t matched=0,served=0,shown=0;
    for (size_t i=0;i<override_total;++i) { matched+=overrides[i].matched; served+=overrides[i].served; }
    printf("Sidest: %zu override file(s), %zu applied to an archive that was opened, %zu read by the game\n",override_total,matched,served);
    for (size_t k=0;k<pack_total;++k)
        printf("Sidest: stadium pack %s (%s): archive %s, %s by the game\n",packs[k]->name,packs[k]->tag,
               packs[k]->archive.matched ? "added" : "not added (no archive keeps stadium archives)",packs[k]->archive.served ? "read" : "not read");
    for (size_t i=0;i<override_total && shown<10;++i)
        if (!overrides[i].matched) { printf("Sidest: not applied (no such file in an opened archive; a new file goes in a folder named @<archive>): %s\n",overrides[i].key); ++shown; }
}
