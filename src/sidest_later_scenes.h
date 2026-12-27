/* SPDX-License-Identifier: GPL-2.0-or-later */
/* What Football Life and PES 2021 keep outside a stadium's archive, for their stadiums as they are
 * (docs/modding/stadiums-native.md): the scenes of its aerial opening, walk-out, goals and end of the match (.fdc),
 * its tunnel and what lies around it. They are translated when the game starts, since its archives list the size of
 * every file. The scene part is scripts/fl_scene.py; what a track holds is told there.
 * Included by runtime_sidest.c after sidest_later.h. */
#ifndef SIDEST_LATER_SCENES_H
#define SIDEST_LATER_SCENES_H

#include "sidest_probes.h"

/* A file the loader made, of which `c` keeps a copy. */
static int add_bytes(Collect *c,const char *relative,Span d,const Pack *p) {
    unsigned char *mem=malloc(d.n+1);
    if (!mem || add_override(c,relative,"(a later game's, translated)",(int64_t)d.n,p->rank,p->id)) { free(mem); return -1; }
    if (d.n) memcpy(mem,d.p,d.n);
    c->items[c->count-1].mem=mem;
    return 0;
}

/* ---- a .fdc: a scene and the files it uses ---- */
typedef struct { const char *name; Span d; } Part;
typedef struct { uint32_t kind; Span d; } Track;
static const char *text_at(Span s,uint64_t o) {
    size_t n=0; at(s,o,1);
    while (o+n<s.n && s.p[o+n]) ++n;
    if (o+n==s.n || n>900) lt_fail("a name in a scene does not end");
    return lt_text("%s",(char *)s.p+o);
}
static uint32_t rows_of(Span s) { const uint32_t n=r32(s,0); at(s,4,12*(uint64_t)n); return n; }
static Part *parts_read(Span s,size_t *count) {
    const uint32_t n=rows_of(s); Part *p=lt_get((n+(size_t)1)*sizeof(*p));
    for (uint32_t i=0;i<n;++i) { const uint64_t e=4+12*(uint64_t)i; p[i]=(Part){text_at(s,r32(s,e+8)),cut(s,r32(s,e),r32(s,e+4))}; }
    if (!n) lt_fail("a scene file is empty");
    *count=n; return p;
}
static Span parts_write(const Part *p,size_t n) {
    Grow out={0}, names={0}; size_t where=4+12*n, name=where;
    for (size_t i=0;i<n;++i) name+=p[i].d.n;
    g32(&out,(uint32_t)n);
    for (size_t i=0;i<n;++i) { g32(&out,(uint32_t)where); g32(&out,(uint32_t)p[i].d.n); g32(&out,(uint32_t)(name+names.n)); where+=p[i].d.n; gput(&names,p[i].name,strlen(p[i].name)+1); }
    for (size_t i=0;i<n;++i) gput(&out,p[i].d.p,p[i].d.n);
    gput(&out,names.p,names.n);
    return (Span){out.p,out.n};
}
static Track *tracks_read(Span s,size_t *count) {
    const uint32_t n=rows_of(s); Track *t=lt_get((n+(size_t)1)*sizeof(*t));
    for (uint32_t i=0;i<n;++i) { const uint64_t e=4+12*(uint64_t)i; t[i]=(Track){r8(s,r32(s,e+8)),cut(s,r32(s,e),r32(s,e+4))}; }
    *count=n; return t;
}
static Span tracks_write(const Track *t,size_t n) {
    Grow out={0}, kinds={0}; size_t where=4+12*n, kind=where;
    for (size_t i=0;i<n;++i) kind+=t[i].d.n;
    g32(&out,(uint32_t)n);
    for (size_t i=0;i<n;++i) {
        const uint8_t k[2]={(uint8_t)t[i].kind,0};
        g32(&out,(uint32_t)where); g32(&out,(uint32_t)t[i].d.n); g32(&out,(uint32_t)(kind+kinds.n)); where+=t[i].d.n; gput(&kinds,k,k[0] ? 2 : 1);
    }
    for (size_t i=0;i<n;++i) gput(&out,t[i].d.p,t[i].d.n);
    gput(&out,kinds.p,kinds.n);
    while (out.n&3) *(uint8_t *)grow(&out,1)=0;
    return (Span){out.p,out.n};
}

/* ---- tracks (track_older) ---- */
enum { TRACK_FADE=0, TRACK_PICTURE=1, TRACK_PERSON=4, TRACK_THING=5, TRACK_CAMERA=6, TRACK_LAST=7 };
#define PEOPLE_GROUP 10 /* people the later games fade in and out together */
static void take(Grow *g,Span q,size_t from,size_t to) { gput(g,at(q,from,to-from),to-from); }
static void none(Grow *g,size_t n) { memset(grow(g,n),0,n); }
static int group_track(const Track *t) { const uint32_t n=r32(t->d,0); return (t->kind==TRACK_FADE && n==PEOPLE_GROUP) || (t->kind==TRACK_LAST && (!n || n==PEOPLE_GROUP)); }
static Span track_older(uint32_t kind,Span q) {
    static const uint16_t sizes[8]={64,156,92,188,364,444,284,324}; Grow o={0};
    if (kind==TRACK_FADE && (q.n==56 || q.n==60)) { take(&o,q,0,4); none(&o,4); take(&o,q,4,q.n); none(&o,60-q.n); q=(Span){o.p,o.n}; o=(Grow){0}; }
    const int shorter=kind==TRACK_THING && q.n==440; /* PES 2018's: only the numbers in front differ */
    if (kind>TRACK_LAST || (q.n!=sizes[kind] && !shorter)) lt_fail("track type %u with %zu bytes is not known",kind,q.n);
    if (kind==2 || kind==TRACK_PERSON || kind==TRACK_THING) { g32(&o,r16(q,0)); g32(&o,r16(q,2)); }
    switch (kind) {
    case TRACK_FADE: take(&o,q,0,4); take(&o,q,8,16); take(&o,q,20,44); none(&o,12); break;
    case TRACK_PICTURE: { /* one byte for each switch here, one bit there: byte, bit */
        static const uint8_t bits[20][2]={{130,0},{131,0},{131,1},{131,2},{131,3},{132,0},{135,1},{136,0},{136,1},{136,2},{136,3},{139,0},{139,0},{140,0},{135,1},{142,0},{142,0},{138,0},{143,1},{143,0}};
        g32(&o,r16(q,0)); take(&o,q,2,130);
        for (int i=0;i<20;++i) *(uint8_t *)grow(&o,1)=q.p[bits[i][0]]>>bits[i][1]&1;
        take(&o,q,144,156); break; }
    case TRACK_PERSON:
        take(&o,q,4,364);
        if (o.p[292+2]==PEOPLE_GROUP) { o.p[292+2]=0; if (!o.p[292+1]) o.p[292+1]=1; }
        break;
    case TRACK_THING:
        if (shorter) { take(&o,q,4,440); break; }
        take(&o,q,4,424);
        { char *path=lt_text("%.127s",(char *)o.p+36); const size_t n=strlen(path); /* models are named by their .xml here */
          if (n>4 && !strcmp(path+n-4,".fpk")) { memset(o.p+36+n,0,128-n); memcpy(o.p+36+n-4,".xml",4); } }
        none(&o,1); take(&o,q,428,429); none(&o,2); take(&o,q,432,444); break;
    case TRACK_CAMERA: { /* two sets of lens values, interleaved there */
        static const uint8_t lens[9]={28,30,32,34,35,0,29,31,33};
        take(&o,q,0,8); g32(&o,r16(q,10)); take(&o,q,12,164);
        take(&o,q,165,166); none(&o,1); take(&o,q,168,169); none(&o,7); take(&o,q,176,182); take(&o,q,184,248);
        for (int i=0;i<9;++i) { if (lens[i]) take(&o,q,140+4*(size_t)lens[i],144+4*(size_t)lens[i]); else none(&o,8); }
        break; }
    default: if (kind==2) take(&o,q,4,92); else take(&o,q,0,q.n);
    }
    return (Span){o.p,o.n};
}

/* ---- the motion of a body (animation_older) ---- */
#define MOTION 0x90
static void still(Grow *g,uint32_t frames) { /* a rotation piece without rotation */
    uint32_t n=1, end=0;
    while (frames>255*n) n*=2;
    const size_t keys=frames ? n : 0; size_t size=(39+47*keys+7)/8; size+=size&1;
    uint8_t *p=grow(g,size); memset(p,0,size);
    for (size_t i=0;i<keys;++i) {
        const uint32_t next=(uint32_t)(((uint64_t)frames*(i+1)+n-1)/n), step=next-end; const size_t bit=39+47*i; end=next;
        const uint32_t v=step<<(bit&7); p[bit/8]|=(uint8_t)v; if (v>>8) p[bit/8+1]|=(uint8_t)(v>>8);
    }
}
static Span motion_older(Span d) {
    enum { JOINTS=15, PIECES=27 };
    typedef struct { uint32_t from, to, kind, bits; } Piece;
    static const int arms[2]={3,5}, legs[2]={11,13};
    if (d.n<MOTION+20 || r32(d,MOTION)!=JOINTS || r32(d,MOTION+4)!=PIECES) return d;
    Piece p[JOINTS][256]; uint32_t n[JOINTS], joint[JOINTS], total=0; Grow starts={0};
    for (int i=0;i<JOINTS;++i) {
        joint[i]=r32(d,MOTION+20+4*(uint64_t)i)+MOTION; n[i]=r8(d,joint[i]+(uint64_t)4); total+=n[i];
        for (uint32_t k=0;k<n[i];++k) { const uint64_t e=joint[i]+8+8*(uint64_t)k; p[i][k]=(Piece){(uint32_t)e+r32(d,e),0,r8(d,e+6),r8(d,e+7)}; g32(&starts,p[i][k].from); }
    }
    if (n[arms[0]]!=3 || n[arms[1]]!=3 || n[legs[0]]!=4 || n[legs[1]]!=4) return d;
    const uint32_t end=MOTION+r32(d,0x70), frames=r32(d,MOTION+12), first=joint[0]-MOTION;
    for (int i=0;i<JOINTS;++i) for (uint32_t k=0;k<n[i];++k) {
        Piece *q=&p[i][k]; q->to=end;
        for (uint32_t s=0;s<total;++s) { const uint32_t v=ftex_u32(starts.p+4*s); if (v>q->from && v<q->to) q->to=v; }
        cut(d,q->from,q->to>=q->from ? q->to-q->from : d.n+1);
    }
    Grow rows={0}, data={0}, out={0}; uint32_t offsets[JOINTS], index=0; const uint32_t pieces=first+8*JOINTS+8*total; /* two more and two fewer */
    for (int i=0;i<JOINTS;++i) {
        const int arm=i==arms[0] || i==arms[1], leg=i==legs[0] || i==legs[1]; const uint32_t count=n[i]+(uint32_t)arm-(uint32_t)leg;
        offsets[i]=first+(uint32_t)rows.n;
        take(&rows,d,joint[i],joint[i]+4); *(uint8_t *)grow(&rows,1)=(uint8_t)count; take(&rows,d,joint[i]+5,joint[i]+8);
        for (uint32_t k=0;k<count;++k) {
            const int fresh=arm && k==1; const Piece *q=&p[i][arm && k>1 ? k-1 : leg && k ? k+1 : k];
            g32(&rows,pieces+(uint32_t)data.n-first-(uint32_t)rows.n); g16(&rows,index++);
            uint8_t *t=grow(&rows,2); t[0]=fresh ? 0x80 : (uint8_t)q->kind; t[1]=fresh ? 12 : (uint8_t)q->bits;
            if (fresh) still(&data,frames); else take(&data,d,q->from,q->to);
        }
    }
    take(&out,d,0,MOTION+20);
    for (int i=0;i<JOINTS;++i) g32(&out,offsets[i]);
    take(&out,d,out.n,MOTION+first); gput(&out,rows.p,rows.n); gput(&out,data.p,data.n);
    gpad(&out); /* MOTION is a multiple of 16 */
    ftex_put32(out.p+8,(uint32_t)out.n); ftex_put32(out.p+0x70,(uint32_t)(out.n-MOTION));
    return (Span){out.p,out.n};
}

/* ---- the scenes of a stadium ---- */
#define SCENES "common/demo/fixdemo/"
#define THINGS "common/demo/fixdemoobj/"
#define DEMO_ARCHIVE "dt12_ps4.cpk"
typedef struct { const char *key; int64_t off, size; } Event; /* a .seq inside one of this game's scenes; off: in the archive */
typedef struct {
    Cpk here, later[1]; size_t laters; const Pack *p; /* later: the mod's own files */
    const char *moment; Event *event; size_t events; /* of the moment looked up last */
    int around, tunnel; /* it has surroundings and a tunnel of its own */
    int day; /* what lies around it has another look by day */
    int shared; /* what is being read goes by a name all stadiums share: SHARED_... */
} Demo;
/* Packs made for Football Life mostly do not name their scenes and tunnel after the stadium: they replace those every
 * stadium shares, as its tools use the pack for that stadium only. Here they get names of the stadium's own. */
enum { SHARED_TUNNEL=1, SHARED_AROUND, SHARED_SCENE };
static Span demo_find(Demo *d,const char *path) {
    for (size_t i=0;i<d->laters;++i) { const CpkFile *f=cpk_get(&d->later[i],path); if (f) { LaterFile x=cpk_file(&d->later[i],f); return load(&x); } }
    return (Span){NULL,0};
}
static int demo_file(Demo *d,const char *path,LaterFile *file) {
    for (size_t i=0;i<d->laters;++i) { const CpkFile *f=cpk_get(&d->later[i],path); if (f) { *file=cpk_file(&d->later[i],f); return 1; } }
    return 0;
}
static Span demo_here(Demo *d,const char *path) {
    const CpkFile *f=cpk_get(&d->here,path); if (!f) return (Span){NULL,0};
    LaterFile x={f->path,{NULL,0},d->here.host,f->off,f->size}; return load(&x);
}
static int cmp_event(const void *a,const void *b) { return strcmp(((const Event *)a)->key,((const Event *)b)->key); }
/* The event files are only inside this game's scenes: this lists them, from the ends of the scenes, where the names are. */
static void demo_events(Demo *d,const char *moment) {
    if (d->moment && !strcmp(d->moment,moment)) return;
    const char *dir=lt_text(SCENES "%s/cut_data/",moment); Grow all={0}; const int fd=open(d->here.host,O_RDONLY|O_BINARY);
    if (fd<0) lt_fail("cannot read %s",d->here.host);
    for (size_t i=0;i<d->here.n;++i) {
        const CpkFile *f=&d->here.f[i]; uint8_t head[4];
        if (!starts(f->key,dir) || !ends(f->key,".fdc") || f->size<4 || read_all(fd,head,4,f->off)) continue;
        const uint32_t n=ftex_u32(head); if (!n || (int64_t)n*12+4>f->size) continue;
        const Span rows={lt_get(12*(size_t)n),12*(size_t)n}; if (read_all(fd,rows.p,rows.n,f->off+4)) continue;
        const int64_t from=ftex_u32(rows.p+8); if (from>=f->size) continue;
        const Span names={lt_get((size_t)(f->size-from)+1),(size_t)(f->size-from)}; if (read_all(fd,names.p,names.n,f->off+from)) continue;
        for (uint32_t k=1;k<n;++k) {
            const int64_t name=ftex_u32(rows.p+12*k+8)-from; const uint32_t off=ftex_u32(rows.p+12*k), size=ftex_u32(rows.p+12*k+4);
            if (name<0 || (uint64_t)name>=names.n || !ends((char *)names.p+name,".seq") || (int64_t)off+size>f->size) continue;
            const Event e={(char *)names.p+name,f->off+off,size}; lowercase((char *)names.p+name); gput(&all,&e,sizeof(e));
        }
    }
    close(fd);
    d->moment=moment; d->event=(Event *)(void *)all.p; d->events=all.n/sizeof(Event);
    if (d->events) qsort(d->event,d->events,sizeof(Event),cmp_event);
}
/* This game's events for an animation; for one it lacks those of the one with the closest name, since the numbers of
 * the events differ between the games. */
static Span demo_event(Demo *d,const char *moment,const char *name) {
    demo_events(d,moment);
    char *low=lt_text("%s",name); lowercase(low); const Event *best=NULL; size_t most=0;
    for (size_t i=0;i<d->events;++i) {
        size_t n=0; const char *k=d->event[i].key;
        while (low[n] && low[n]==k[n]) ++n;
        if (!low[n] && !k[n]) { best=&d->event[i]; break; }
        if (!best || n>=most) { best=&d->event[i]; most=n; }
    }
    if (!best) lt_fail("%s not found",name);
    LaterFile x={(char *)name,{NULL,0},d->here.host,best->off,best->size}; return load(&x);
}
/* The first "/fixdemoobj/stNNN_bg/" of a text, or NULL. */
static const char *bg_folder(const char *s) {
    static const char at[]="/fixdemoobj/";
    for (;(s=strstr(s,at));++s) if (stadium_tag_at(s+sizeof(at)-1) && !strncmp(s+sizeof(at)+4,"_bg/",4)) return s;
    return NULL;
}
/* What a motion moves, by its (lower case) name: a body, the eyes, someone of the crowd; -1 for a ball, a cup, a hand and
 * other things. Each has bones of its own: one with more of them than expected writes over other memory of the game. */
static int motion_kind(const char *name) {
    static const char *const things[]={"_ball","_cup_","_prop_","gadget","flagboard","leutor","_face","lhand","rhand"};
    for (size_t i=0;i<sizeof(things)/sizeof(*things);++i) if (strstr(name,things[i])) return ends(name,"_eyes_target.gani") ? 1 : -1;
    return ends(name,"_eyes_target.gani") ? 1 : starts(name,"dml_mobh") ? 2 : 0;
}
/* This game's motion for one a pack leaves to its own game: the closest name in the same folder that moves the same, then
 * the closest number. */
static Span demo_motion(Demo *d,const char *path) {
    char *want=lt_text("%s",path); lowercase(want); const size_t dir=(size_t)(base_name(want)-want); const CpkFile *best=NULL; size_t most=dir+8; long off=0; const int kind=motion_kind(want+dir);
    if (kind<0) return (Span){NULL,0};
    for (size_t i=0;i<d->here.n;++i) {
        const char *key=d->here.f[i].key; size_t n=0; if (strncmp(key,want,dir) || !ends(key,".gani") || motion_kind(key+dir)!=kind) continue;
        while (want[n] && want[n]==key[n]) ++n;
        while (n>dir && isdigit((uint8_t)want[n-1])) --n;
        const long away=labs(strtol(want+n,NULL,10)-strtol(key+n,NULL,10));
        if (n>most || (n==most && best && away<off)) { best=&d->here.f[i]; most=n; off=away; }
    }
    if (!best) return (Span){NULL,0};
    LaterFile x=cpk_file(&d->here,best); return load(&x);
}
/* The path of a track's thing or light as this stadium has it; 0 when neither game's file can be used. */
static int demo_path(Demo *d,Track *t) {
    char *path=(char *)t->d.p+(t->kind==TRACK_THING ? 36 : 4), was[129]; const Pack *p=d->p;
    snprintf(was,sizeof(was),"%.128s",path);
    if (!*was) return 1;
    if (d->shared==SHARED_TUNNEL && strstr(was,"/fixdemoobj/passage/")) return 0; /* the stadium's own scene puts it there, and lights it */
    if (d->shared==SHARED_SCENE && bg_folder(was)) return 0;
    const int around=strstr(was,lt_text("/%s_bg/",p->from))!=NULL, tunnel=strstr(was,lt_text("/passage_%s/",p->from))!=NULL;
    if ((around && d->around && t->kind==TRACK_THING) || (tunnel && d->tunnel)) { replace((Span){(uint8_t *)path,strlen(was)},p->from,p->tag); return 1; }
    if (t->kind!=TRACK_THING) return 1;
    const char *in=starts(was,"cpk_dat/") ? was+8 : was, *file=base_name(in), *dot=strrchr(file,'.');
    return file>in && dot && cpk_get(&d->here,lt_text("%.*s#win/%.*s.fpk",(int)(file-in),in,(int)(dot-file),file))!=NULL;
}
/* A scene with cameras needs the track with its end: without one the game stays in it until the player skips. The later
 * games leave that and the picture settings out of many; `own`, a scene of this game for the same part, has both. */
static void scene_end(Track *t,size_t *n,Span own) {
    size_t parts, tracks; Part *part=parts_read(own,&parts); Track *o=tracks_read(part[0].d,&tracks); size_t put=0;
    for (uint32_t kind=TRACK_FADE;kind<=TRACK_PICTURE;++kind) {
        int has=0;
        for (size_t i=0;i<*n;++i) has|=t[i].kind==kind;
        for (size_t i=0;i<tracks && !has;++i) if (o[i].kind==kind && (kind!=TRACK_PICTURE || !r8(o[i].d,4))) { /* no light of its own */
            memmove(t+put+1,t+put,(*n-put)*sizeof(*t)); t[put]=o[i]; ++*n; has=1;
        }
        put+=(size_t)has;
    }
}
static int has_kind(const Track *t,size_t n,uint32_t kind) { for (size_t i=0;i<n;++i) if (t[i].kind==kind) return 1; return 0; }
/* This game's scene for the same part of the opening: the same stadium's, else any with an end. ent_014 and ent_020 have none. */
static Span demo_ending(Demo *d,const char *moment,const char *own) {
    const Span same_one=demo_here(d,lt_text(SCENES "%s/cut_data/%s",moment,swap_tag(own,d->p->tag,d->p->from)));
    const char *part=lt_text(SCENES "%s/cut_data/%.8s",moment,own); size_t n, tracks;
    if (same_one.p) { Part *p=parts_read(same_one,&n); Track *t=tracks_read(p[0].d,&tracks); if (has_kind(t,tracks,TRACK_FADE)) return same_one; }
    if (!starts(own,"ent_")) return (Span){NULL,0};
    for (size_t i=0;i<d->here.n;++i) {
        const char *key=d->here.f[i].key; if (!starts(key,part) || !strstr(key,"cam") || !ends(key,".fdc")) continue;
        const Span fdc=demo_here(d,key); if (!fdc.p) continue;
        Part *p=parts_read(fdc,&n); Track *t=tracks_read(p[0].d,&tracks);
        return has_kind(t,tracks,TRACK_FADE) ? fdc : (Span){NULL,0};
    }
    return (Span){NULL,0};
}
/* A camera without a path can name another shot of its scene there, whose path it then flies. Here nothing can be named, so
 * it gets that path itself: the second cameras of the Allianz Arena's aerial all fly the one of shot 10. */
static void camera_paths(Track *t,size_t n) {
    enum { SHOT=0, OTHER=8, PATH=12, VALUES_END=164 };
    for (size_t i=0;i<n;++i) if (t[i].kind==TRACK_CAMERA && t[i].d.n==284 && !r8(t[i].d,PATH) && r16(t[i].d,OTHER)!=0xffff)
        for (size_t j=0;j<n;++j) if (t[j].kind==TRACK_CAMERA && t[j].d.n==284 && r32(t[j].d,SHOT)==r16(t[i].d,OTHER) && r8(t[j].d,PATH)) {
            t[i].d=span_copy(t[i].d); memcpy(t[i].d.p+PATH,at(t[j].d,PATH,VALUES_END-PATH),VALUES_END-PATH); break;
        }
}
/* The packages around a stadium as they look by day have names of their own, of the same length. */
#define DAY_NAMES 2
static const char *const day_was[DAY_NAMES]={"/%s_bg_main","/%s_bg_all"}, *const day_is[DAY_NAMES]={"/%s_dy_main","/%s_dy_all"};
static void by_day(Demo *d,char *path) { for (int i=0;i<DAY_NAMES;++i) replace((Span){(uint8_t *)path,strlen(path)},lt_text(day_was[i],d->p->tag),lt_text(day_is[i],d->p->tag)); }
/* A scene of the later game for this one, called `own`. `settings`: what a tunnel's cameras show, which the later games
 * keep with the tunnel. */
static Span demo_scene(Demo *d,Span fdc,const char *moment,const char *own,Span settings,Collect *c) {
    size_t n, tracks, m=0; Part *part=parts_read(fdc,&n); Track *t=tracks_read(part[0].d,&tracks), *out=lt_get((tracks+3)*sizeof(*out));
    const int camera_only=contains(own,"aerial"), tunnel=contains(own,"obj_passage"); camera_paths(t,tracks);
    for (size_t i=0;i<tracks;++i) {
        if (group_track(&t[i])) continue;
        Track x={t[i].kind,track_older(t[i].kind,t[i].d)};
        if (x.kind==TRACK_PICTURE && (camera_only || tunnel)) continue; /* another file of the row has the light */
        const int known=(x.kind!=TRACK_THING && x.kind!=TRACK_PICTURE) || demo_path(d,&x);
        if (!known && (d->shared==SHARED_TUNNEL || d->shared==SHARED_AROUND)) continue; /* the rest of the scene can do without */
        if (!known) lt_fail("it shows %.128s, which this game lacks",(char *)x.d.p+(x.kind==TRACK_THING ? 36 : 4));
        if (d->day && x.kind==TRACK_THING && ends(own,"_df.fdc")) by_day(d,(char *)x.d.p+36);
        if (x.kind==TRACK_CAMERA && settings.p) { out[m++]=(Track){TRACK_PICTURE,settings}; settings.p=NULL; }
        out[m++]=x;
    }
    if (!m) lt_fail("nothing of it can be used");
    if (!camera_only && has_kind(out,m,TRACK_CAMERA) && !has_kind(out,m,TRACK_FADE)) { const Span end=demo_ending(d,moment,own); if (end.p) scene_end(out,&m,end); }
    part[0]=(Part){lt_text("cpk_dat/" SCENES "%s/cut_data/%s",moment,own),tracks_write(out,m)};
    for (size_t i=1;i<n;++i) {
        const char *name=part[i].name, *path=starts(name,"cpk_dat/") ? name+8 : name; const int event=ends(name,".seq"), motion=ends(name,".gani"); int instead=0;
        Span x=part[i].d;
        if (event) x=demo_event(d,moment,name);
        else if (x.n==4) { /* left out of the scene there: this game waits for ever for the whole file */
            x=demo_here(d,path); if (!x.p) x=demo_find(d,path);
            if (!x.p && motion) { x=demo_motion(d,path); instead=x.p!=NULL; }
            if (!x.p) lt_fail("%s not found",name);
        }
        if (motion) x=motion_older(x);
        if (x.n&3) { Grow g={0}; gput(&g,x.p,x.n); while (g.n&3) *(uint8_t *)grow(&g,1)=0; x=(Span){g.p,g.n}; }
        part[i].d=x;
        /* the game reads these as files of their own as well */
        if ((motion || ends(name,".ask")) && !cpk_get(&d->here,path) && add_bytes(c,lt_text("@" DEMO_ARCHIVE "/%s",path),x,d->p)) lt_fail("not enough memory");
        if (instead && c->count && ends(c->items[c->count-1].key,".gani")) c->items[c->count-1].rank=-1; /* another pack may bring it */
    }
    return parts_write(part,n);
}
/* ---- the glass of what lies around a stadium ---- */
typedef struct { Collect *c; const char *root, *cube; int tried; } Glass; /* cube: the picture all of it reflects, made when first asked for */
static void glass_cube(Demo *d,Glass *g);
static const char *const glass_later[2]={"pes3DFW_Glass3","pes3DFW_Glass3_NrmUV"};
static Span demo_picture(Demo *d,const char *folder,const char *name) { /* one of the later game, by what a model here calls it */
    static const char demo[]="/Assets/pes16/demo/"; const char *dot=strrchr(name,'.'); if (!starts(folder,demo) || !dot) return (Span){NULL,0};
    const char *path=lt_text("common/demo/%s/#windx11/%.*s.ftex",folder+strlen(demo),(int)(dot-name),name), *slashes=strstr(path,"//"); if (slashes) path=lt_text("%.*s%s",(int)(slashes-path),path,slashes+1);
    path=swap_tag(path,d->p->tag,d->p->from);
    for (size_t a=0;a<d->laters;++a) { const CpkFile *f=cpk_get(&d->later[a],path); if (f) { LaterFile x=cpk_file(&d->later[a],f); return load(&x); } }
    return (Span){NULL,0};
}
static void add_picture(Demo *d,Collect *c,const char *folder,const char *stem,Span made) {
    static const char demo[]="/Assets/pes16/demo/"; const size_t n=strlen(folder)-(folder[strlen(folder)-1]=='/');
    const char *full=lt_text("%.*s/%s.ftex",(int)n,folder,stem), *to=lt_text("@" DEMO_ARCHIVE "/common/demo/%.*s/#windx11/%s.ftex",(int)(n-strlen(demo)),folder+strlen(demo),stem);
    char *key=lt_text("%s",to); lowercase(key);
    for (size_t i=0;i<c->count;++i) if (!strcmp(c->items[i].key,key)) return;
    w64(made,0x30,code(full)); w64(made,0x38,~code(full));
    if (add_bytes(c,to,made,d->p)) lt_fail("not enough memory");
}
/* The glass's picture with its transparency and white everywhere, since this game's glass colours its reflection with it. */
static Span glass_white(Span d) {
    const uint32_t mips=d.p[16]; Span level[FTEX_MOST_MIPS]; if ((r16(d,8)!=3 && r16(d,8)!=4) || !mips || mips>FTEX_MOST_MIPS) return (Span){NULL,0};
    for (uint32_t m=0;m<mips;++m) { level[m]=tex_level(d,m); for (size_t i=0;i+16<=level[m].n;i+=16) { memset(level[m].p+i+8,0xff,4); memset(level[m].p+i+12,0,4); } }
    return tex_write(d,r16(d,8),r16(d,10),r16(d,12),level,mips);
}
static double glass_mask(Span d) { /* how much of the reflection the mask leaves, on average */
    if (!d.p || !d.p[16] || r16(d,8)<2 || r16(d,8)>4) return 1;
    const Span m=tex_level(d,d.p[16]-1u); uint8_t px[16][4]; double sum=0; if (m.n<(r16(d,8)==2 ? 8 : 16)) return 1;
    block_read(m.p,r16(d,8),px); for (int i=0;i<16;++i) sum+=px[i][0]+px[i][1]+px[i][2];
    return sum/(48*255);
}
/* The later games' glass as this game's own around its stadiums. fox3DFW_Glass_CommonRef, which the stadium itself has,
 * lights up its reflection with every lamp and is clearer the steeper one looks at it: half the roof of the Allianz Arena
 * was a flat grey glare. pes3DFW_GlassColor takes a picture for each material and does neither, as the later one. */
static Span fm_glass(Demo *d,Glass *g,Span m) {
    const Fm f=fm_read(m); static const int need[]={4,6,7,8,12}; static const float shared[3][4]={{1,1,1,1},{0,0,0,1},{10000,10000,10000,1}};
    for (int i=0;i<5;++i) if (!f.b[need[i]].has) return m;
    if (!f.s[0].has || !f.s[3].has || f.s[3].off+f.s[3].size!=f.z1) return m;
    Names nm=names_of(&f); Grow shown={0}, links={0}, pairs={0}, more={0}; const uint32_t values=f.s[0].size/16; int any=0;
    const Span mats=span_copy(cut(m,f.b[4].at,16*(uint64_t)f.b[4].count));
    gput(&shown,at(m,f.b[6].at,4*(uint64_t)f.b[6].count),4*(size_t)f.b[6].count);
    gput(&links,at(m,f.b[7].at,4*(uint64_t)f.b[7].count),4*(size_t)f.b[7].count);
    gput(&pairs,at(m,f.b[8].at,4*(uint64_t)f.b[8].count),4*(size_t)f.b[8].count);
    gput(&more,shared,sizeof(shared));
    for (uint32_t i=0;i<f.b[4].count;++i) {
        const uint64_t e=f.b[4].at+16*(uint64_t)i+4; const Span variant=fm_name(&f,r16(m,f.b[8].at+4*(uint64_t)r16(m,e)+2)); const int uv=same(variant,glass_later[1]);
        if (!uv && !same(variant,glass_later[0])) continue;
        long base=-1, normal=-1, mask=-1, preset=-1, rough=-1, flat=-1; double strength=1;
        for (uint32_t k=0;k<r8(m,e+2);++k) {
            const uint64_t o=f.b[7].at+4*(uint64_t)(r16(m,e+4)+k); const Span s=fm_name(&f,r16(m,o)); const long v=(long)r16(m,o+2);
            if (same(s,"Base_Tex_LIN")) base=v;
            if (same(s,"NormalMap_Tex_NRM")) normal=v;
            if (same(s,"GlassReflectionMask_Tex_LIN")) mask=v;
        }
        for (uint32_t k=0;k<r8(m,e+3);++k) {
            const uint64_t o=f.b[7].at+4*(uint64_t)(r16(m,e+6)+k); const Span s=fm_name(&f,r16(m,o)); const long v=(long)r16(m,o+2); if ((uint32_t)v>=values) continue;
            if (same(s,"MatParamIndex_0")) preset=v;
            if (same(s,"GlassRoughness")) rough=v;
            if (same(s,"GlassFlatness")) flat=v;
            if (same(s,"ReflectionIntensity")) strength=rf(m,(uint64_t)f.s1+f.s[0].off+16*(uint64_t)v);
        }
        if (base<0 || normal<0 || preset<0 || rough<0 || flat<0) continue;
        if (!g->tried) { g->tried=1; glass_cube(d,g); }
        if (!g->cube) return m;
        const uint64_t row=f.b[6].at+4*(uint64_t)base; const Span n=fm_name(&f,r16(m,row)), at_=fm_name(&f,r16(m,row+2)); const char *name=lt_text("%.*s",(int)n.n,(char *)n.p), *folder=lt_text("%.*s",(int)at_.n,(char *)at_.p), *dot=strrchr(name,'.');
        const Span picture=demo_picture(d,folder,name), white=picture.p ? glass_white(picture) : picture; if (!white.p) continue;
        if (mask>=0) { const uint64_t r=f.b[6].at+4*(uint64_t)mask; const Span a=fm_name(&f,r16(m,r)), b=fm_name(&f,r16(m,r+2)); strength*=glass_mask(demo_picture(d,lt_text("%.*s",(int)b.n,(char *)b.p),lt_text("%.*s",(int)a.n,(char *)a.p))); }
        const char *stem=lt_text("%.*s_white",(int)(dot-name),name); add_picture(d,g->c,folder,stem,white);
        const uint32_t first=(uint32_t)(shown.n/4), link=(uint32_t)(links.n/4), level=values+(uint32_t)(more.n/16); const float colour[4]={(float)strength,(float)strength,(float)strength,1};
        g16(&shown,name_index(&nm,lt_text("%s%s",stem,dot))); g16(&shown,r16(m,row+2)); g16(&shown,name_index(&nm,lt_text("%s.dds",g->cube))); g16(&shown,r16(m,row+2));
        gput(&more,colour,sizeof(colour));
        const struct { const char *name; uint32_t v; } use[10]={{"Base_Tex_LIN",first},{"NormalMap_Tex_NRM",(uint32_t)normal},{"GlassReflection_Tex_SRGB",first+1},
            {"MatParamIndex_0",(uint32_t)preset},{"ReflectionColor",level},{"GlassColor",values},{"GlassRoughness",(uint32_t)rough},{"GlassFlatness",(uint32_t)flat},{"PCBoxCenter",values+1},{"PCBoxSize",values+2}};
        for (int k=0;k<10;++k) { g16(&links,name_index(&nm,use[k].name)); g16(&links,use[k].v); }
        w16(mats,16*(uint64_t)i+4,(uint32_t)(pairs.n/4)); *at(mats,16*(uint64_t)i+6,1)=3; *at(mats,16*(uint64_t)i+7,1)=7; w16(mats,16*(uint64_t)i+8,link); w16(mats,16*(uint64_t)i+10,link+3);
        g16(&pairs,name_index(&nm,uv ? "pes_3dfw_glass_nrmuv" : "pes_3dfw_glass")); g16(&pairs,name_index(&nm,uv ? "pes3DFW_GlassColor_NrmUV_LNM" : "pes3DFW_GlassColor_LNM")); any=1;
    }
    return any ? fm_put(m,&f,mats,&shown,&links,&pairs,&nm,&more) : m;
}
/* ---- what lies around a stadium, by day ---- */
#define DAY_WHITE 205 /* of 255 */
#define DAY_LAMPS (1.0/24) /* the later game shows a day at -14, this one at -9.4 */
static uint32_t grey16(int v) { return (uint32_t)((v*31+127)/255)<<11 | (uint32_t)((v*63+127)/255)<<5 | (uint32_t)((v*31+127)/255); }
static int grey_of(uint32_t c) { return (int)(((c>>11)*255/31+2*((c>>5&63)*255/63)+(c&31)*255/31)/4); }
/* A dark surface as a white one with the same pattern: each height of the picture is brought to the same white, and what
 * stands out from it is twice as strong. DXT1 only. */
static Span day_white(Span d) {
    const uint32_t mips=d.p[16]; Span level[FTEX_MOST_MIPS]; if (r16(d,8)!=2 || !mips || mips>FTEX_MOST_MIPS) return (Span){NULL,0};
    for (uint32_t m=0;m<mips;++m) {
        const uint32_t w=r16(d,10)>>m, h=r16(d,12)>>m, wide=w>4 ? (w+3)/4 : 1, high=h>4 ? (h+3)/4 : 1, reach=high/32; level[m]=tex_level(d,m);
        if (level[m].n<8*(size_t)wide*high) return (Span){NULL,0};
        double *sum=lt_get((high+(size_t)1)*sizeof(*sum)); sum[0]=0;
        for (uint32_t y=0;y<high;++y) { double row=0; for (uint32_t x=0;x<wide;++x) { const uint8_t *b=level[m].p+8*((size_t)y*wide+x); row+=grey_of(ftex_u16(b))+grey_of(ftex_u16(b+2)); } sum[y+1]=sum[y]+row/(2.0*wide); }
        for (uint32_t y=0;y<high;++y) {
            const uint32_t from=y>reach ? y-reach : 0, to=y+reach+1<high ? y+reach+1 : high; const double mean=(sum[to]-sum[from])/(to-from);
            for (uint32_t x=0;x<wide;++x) {
                uint8_t *b=level[m].p+8*((size_t)y*wide+x); const uint32_t a=ftex_u16(b), z=ftex_u16(b+2); uint32_t c[2];
                for (int k=0;k<2;++k) { const double v=DAY_WHITE+2*(grey_of(k ? z : a)-mean); c[k]=grey16(v<0 ? 0 : v>255 ? 255 : (int)v); }
                if (a<=z || c[0]<=c[1]) { c[1]=0; ftex_put32(b+4,0); if (!c[0]) c[0]=1; } /* one colour: such a block has black in its place for a fourth */
                ftex_put16(b,c[0]); ftex_put16(b+2,c[1]);
            }
        }
    }
    return tex_write(d,2,r16(d,10),r16(d,12),level,mips);
}
/* A model as it looks by day. The Allianz Arena is a dark surface that glows, under a dark glass, and the later game has
 * nothing else for a day; the real one is white then. So nothing glows, the lamps are as weak as they look there by day,
 * and a shell, a surface that glows with a picture of its own beside panes of glass, is white, the panes with it. */
static Span fm_day(Demo *d,Collect *c,Span m) {
    const Fm f=fm_read(m); static const int need[]={3,4,6,7,8,12};
    for (int i=0;i<6;++i) if (!f.b[need[i]].has) return m;
    if (!f.s[0].has || !f.s[3].has || f.s[3].off+f.s[3].size!=f.z1) return m;
    Names nm=names_of(&f); Grow shown={0}, links={0}, pairs={0}, more={0}; const uint32_t values=f.s[0].size/16, count=f.b[4].count; long shell=-1; int any=0;
    const Span mats=span_copy(cut(m,f.b[4].at,16*(uint64_t)count)); uint8_t *pane=lt_get(count+(size_t)1); memset(pane,0,count+(size_t)1); int panes=0;
    gput(&shown,at(m,f.b[6].at,4*(uint64_t)f.b[6].count),4*(size_t)f.b[6].count); gput(&links,at(m,f.b[7].at,4*(uint64_t)f.b[7].count),4*(size_t)f.b[7].count); gput(&pairs,at(m,f.b[8].at,4*(uint64_t)f.b[8].count),4*(size_t)f.b[8].count);
    for (uint32_t i=0;i<count;++i) { const Span v=fm_name(&f,r16(m,f.b[8].at+4*(uint64_t)r16(m,f.b[4].at+16*(uint64_t)i+4)+2)); pane[i]=same(v,glass_later[0]) || same(v,glass_later[1]); panes+=pane[i]; }
    for (uint32_t i=0;i<count;++i) {
        const uint64_t e=f.b[4].at+16*(uint64_t)i+4; const uint32_t first=r16(m,e+4), n=r8(m,e+2), from=r16(m,e+6), levels=r8(m,e+3); long base=-1, glow=-1;
        if (same(fm_name(&f,r16(m,f.b[8].at+4*(uint64_t)r16(m,e)+2)),"fox3DDF_GGX_Emissive")) for (uint32_t k=0;k<n;++k) {
            const uint64_t o=f.b[7].at+4*(uint64_t)(first+k); const Span s=fm_name(&f,r16(m,o));
            if (same(s,"Base_Tex_SRGB")) base=(long)k;
            if (same(s,"EmissiveMap_Tex_LIN")) glow=(long)k;
        }
        if (shell<0 && panes && base>=0 && glow>=0) {
            const uint64_t a=f.b[6].at+4*(uint64_t)r16(m,f.b[7].at+4*(uint64_t)(first+(uint32_t)base)+2), b=f.b[6].at+4*(uint64_t)r16(m,f.b[7].at+4*(uint64_t)(first+(uint32_t)glow)+2);
            const Span name=fm_name(&f,r16(m,a)), at_=fm_name(&f,r16(m,a+2)); const char *file=lt_text("%.*s",(int)name.n,(char *)name.p), *folder=lt_text("%.*s",(int)at_.n,(char *)at_.p), *dot=strrchr(file,'.');
            const Span picture=r32(m,a)!=r32(m,b) && dot ? demo_picture(d,folder,file) : (Span){NULL,0}, white=picture.p ? day_white(picture) : picture;
            if (white.p) {
                const char *stem=lt_text("%.*s_day",(int)(dot-file),file); add_picture(d,c,folder,stem,white);
                w16((Span){links.p,links.n},4*(uint64_t)(first+(uint32_t)base)+2,(uint32_t)(shown.n/4)); g16(&shown,name_index(&nm,lt_text("%s%s",stem,dot))); g16(&shown,r16(m,a+2)); shell=(long)i; any=1;
            }
        }
        for (uint32_t k=0;k<levels;++k) {
            const uint64_t o=4*(uint64_t)(from+k); const uint32_t v=r16(m,f.b[7].at+o+2); if (v>=values || !same(fm_name(&f,r16(m,f.b[7].at+o)),"SelfColorIntensity")) continue;
            float x[4]; memcpy(x,at(m,(uint64_t)f.s1+f.s[0].off+16*(uint64_t)v,16),16); x[0]*=(float)DAY_LAMPS;
            w16((Span){links.p,links.n},o+2,values+(uint32_t)(more.n/16)); gput(&more,x,16); any=1;
        }
    }
    if (!any) return m;
    const Span out=fm_put(m,&f,mats,&shown,&links,&pairs,&nm,&more); if (shell<0) return out;
    const Fm g=fm_read(out);
    for (uint32_t i=0;i<g.b[3].count;++i) { const uint64_t o=g.b[3].at+0x30*(uint64_t)i; const uint32_t mat=r16(out,o+4); if (mat<count && pane[mat]) { w16(out,o+4,(uint32_t)shell); w32(out,o,(r32(out,o)&~(SEE_THROUGH|0xffu))|0x20); } }
    return out;
}
/* A package of the later game's things for this one. `day`: as it looks by day. `around`: it lies around the stadium; `glass`: what its glass
 * reflects, or NULL. */
static Pk *demo_package(Demo *d,const char *to,LaterFile *x,int around,Glass *glass,Collect *day) {
    PkList l={0}; Pk *k=pk_add(&l,to,load(x)); size_t n=0;
    for (size_t j=0;j<k->n;++j) if (!enlighten_file(k->f[j].name)) k->f[n++]=k->f[j];
    k->n=n; pk_rename(k,d->p->from,d->p->tag);
    for (size_t j=0;j<k->n;++j) {
        PkFile *q=&k->f[j];
        if (is_fox(q->d)) q->d=scene_older(q->d);
        else if (ends(q->name,".ask")) q->d=ask_older(q->d);
        else if (is_model(q) && day) q->d=fm_lod8(fm_no_bones(fm_metal(fm_shaders(fm_groups(fm_far_pitch(fm_day(d,day,q->d)))))));
        else if (is_model(q)) { if (glass) q->d=fm_glass(d,glass,q->d); q->d=fm_metal(fm_shaders(fm_groups(fm_far_pitch(fm_glow(q->d))))); if (around) q->d=fm_lod8(fm_no_bones(q->d)); }
    }
    return k;
}
/* The cubes a scene's probes are for: no larger than this game's, and no name in the set without a probe, which the
 * loader follows (guest 0x1b4a360). */
static int probes_fit(Light *l) {
    int changed=0;
    for (size_t i=0;i<l->s.n;++i) {
        Ent *e=&l->s.e[i]; Prop *p;
        if (e->cls==code("ReflectionProbe") && (p=prop(e,code("captureResolution"))) && 32u<<(r32(p->d,32)&15)>PROBE_MOST) { w32(p->d,32,3); changed=1; }
        if (e->cls!=code("ReflectionProbeSet") || !(p=prop(e,code("reflectionProbes"))) || r8(p->d,8)!=FOX_LINK) continue;
        const uint32_t n=r16(p->d,10); uint32_t keep=0; uint8_t *rows=lt_get(32*(size_t)n+1);
        for (uint32_t k=0;k<n;++k) { const Ent *to=light_ent(l,r64(p->d,56+32*(uint64_t)k)); if (to && to->cls==code("ReflectionProbe")) memcpy(rows+32*(size_t)keep++,at(p->d,32+32*(uint64_t)k,32),32); }
        if (keep!=n) { set_rows(p,rows,keep,32); changed=1; }
    }
    return changed;
}
/* A later tunnel's light as this game's have it. None of them has a sky, and the class TimeSpan is not known here. With a
 * sky switched on, its time span and a list of lamps without any, Allianz Arena's was black but for what glows. */
static void light_older(Pk *k,int tunnel) {
    light_names();
    for (size_t j=0;j<k->n;++j) {
        if (ends(k->f[j].name,".rpd")) k->f[j].d=probes_older(k->f[j].d);
        if (!is_fox(k->f[j].d)) continue;
        Light l=light_read(k->f[j].d); Map gone={0}; int sky=0;
        for (size_t i=0;i<l.s.n;++i) { const Prop *on=l.s.e[i].cls==code("TppSky") ? prop(&l.s.e[i],code("enable")) : NULL; sky|=tunnel && on && r8(on->d,32); }
        for (size_t i=0;i<l.s.n;++i) {
            const Ent *e=&l.s.e[i]; int lamps=0;
            if (e->cls==lc.array) { uint32_t n; const uint64_t *h=handles(e,"spotLights",&n); for (uint32_t q=0;q<n;++q) lamps+=light_ent(&l,h[q])!=NULL; }
            if (e->cls==lc.span || (e->cls==lc.array && !lamps) || (sky && (e->cls==code("TppSky") || e->cls==lc.sun || e->cls==lc.clock))) map_at(&gone,e->addr,1);
        }
        const int fit=probes_fit(&l);
        if (gone.n) leave_out(&l,&gone);
        if (gone.n || fit) k->f[j].d=light_write(&l);
    }
}
/* The pictures a light names in another folder of the later game, such as the colour table of Allianz Arena's tunnel, which
 * is in its national team's: without it the whole tunnel was two shades of grey. */
static void light_pictures(Demo *d,Collect *c,Pk *k) {
    static const char demo[]="/Assets/pes16/demo/";
    for (size_t j=0;j<k->n;++j) if (is_fox(k->f[j].d)) {
        Fox s=fox_read(k->f[j].d); size_t o=s.table; uint64_t h; Span t;
        while (fox_string(k->f[j].d,&o,&h,&t)) {
            const char *name=lt_text("%.*s",(int)t.n,(char *)t.p), *slash=strrchr(name,'/'); if (!starts(name,demo) || !ends(name,".ftex")) continue;
            const char *path=lt_text("common/demo/%.*s/#windx11/%s",(int)(slash-name)-(int)strlen(demo),name+strlen(demo),slash+1), *to=lt_text("@" DEMO_ARCHIVE "/%s",path), *was=swap_tag(path,d->p->tag,d->p->from);
            char *key=lt_text("%s",to); lowercase(key); int have=cpk_get(&d->here,path)!=NULL;
            for (size_t i=0;i<c->count && !have;++i) have=!strcmp(c->items[i].key,key);
            for (size_t a=0;a<d->laters && !have;++a) {
                const CpkFile *f=cpk_get(&d->later[a],was); if (!f) continue;
                LaterFile x=cpk_file(&d->later[a],f); if (tex_format(&x)>=12) continue;
                if (add_bytes(c,to,load(&x),d->p)) lt_fail("not enough memory");
                have=1;
            }
        }
    }
}
/* The later games' glass (pes3DFW_Glass3) reflects the captures of its scene. This game's nearest reflects one picture for
 * the whole scene, which a GrReflectionSetting names, and without one is glaring white. So a later scene that names none
 * gets a picture of its own capture: the roof's, or else the first in use. `package`: its .fpk, which has the captures. */
#define GLASS_LIKE THINGS "st002_bg/sourceimages/tga/#windx11/st002_h_nf.ftex"
#define GLASS_LIGHT THINGS "st002_bg/#win/light_config_nf.fpkd"
typedef struct { Span rpd; uint64_t row; double strength; int mark; } Capture;
static Capture best_capture(Light *l,Span rpd) {
    Capture best={rpd,0,0,0};
    for (size_t i=0;i<l->s.n;++i) {
        const Ent *e=&l->s.e[i]; const Prop *on=prop(e,code("enable")); if (e->cls!=code("ReflectionProbe") || !on || !r8(on->d,32)) continue;
        const uint64_t h=handle(e,lc.name); const Span *t=light_text(l,h); const int mark=1+(t && contains(lt_text("%.*s",(int)t->n,(char *)t->p),"roof"));
        for (uint32_t n=0;mark>best.mark && n<r32(rpd,12);++n) if (r64(rpd,32+32*(uint64_t)n)==h) { best.mark=mark; best.row=32+32*(uint64_t)n; best.strength=number(e,"intensity",1); }
    }
    return best;
}
static Span captures_of(LaterFile *package) {
    PkList list={0}; Span rpd={NULL,0}; const Pk *files=pk_add(&list,"captures.fpk",load(package));
    for (size_t i=0;i<files->n;++i) if (ends(files->f[i].name,".rpd")) rpd=probes_older(files->f[i].d);
    return rpd.p && r32(rpd,0)==1 ? rpd : (Span){NULL,0};
}
static void glass_picture(Demo *d,Collect *c,Pk *k,const char *to,LaterFile *package) {
    const Span like=demo_here(d,GLASS_LIKE), light=demo_here(d,GLASS_LIGHT); if (!like.p || !light.p) return;
    PkList list={0}; const Span rpd=captures_of(package); const Pk *scenes=pk_add(&list,"light.fpkd",light);
    if (!rpd.p) return;
    light_names();
    for (size_t j=0;j<k->n;++j) if (is_fox(k->f[j].d)) {
        Light l=light_read(k->f[j].d); const uint64_t setting=code("GrReflectionSetting"); if (first_of(&l,setting) || !first_of(&l,lc.set)) continue;
        const Capture best=best_capture(&l,rpd); if (!best.mark) continue;
        for (size_t s=0;s<scenes->n;++s) if (is_fox(scenes->f[s].d)) {
            Light own=light_read(scenes->f[s].d); const Ent *e=first_of(&own,setting); if (!e) continue;
            Grow todo={0}; p64(grow(&todo,8),e->addr); carry(&l,&own,todo);
            Prop *path=prop(first_of(&l,setting),code("reflectionTexturePath")); if (!path) lt_fail("this game's reflection setting is not understood");
            const char *slash=strstr(to,"/#"), *root="@" DEMO_ARCHIVE "/common/demo/"; if (!slash || !starts(to,root)) return;
            const char *folder=lt_text("%.*s/sourceimages/tga",(int)(slash-to)-(int)strlen(root),to+strlen(root)), *stem=strrchr(to,'/')+1;
            const char *name=lt_text("%.*s_glass_cbm.ftex",(int)(strrchr(stem,'.')-stem),stem), *full=lt_text("/Assets/pes16/demo/%s/%s",folder,name);
            w64(path->d,32,code(full)); light_name(&l,code(full),(Span){(uint8_t *)lt_text("%s",full),strlen(full)},0);
            if (add_bytes(c,lt_text("%s%s/#windx11/%s",root,folder,name),probe_picture(rpd,best.row,best.strength/2,0,like,code(full)),d->p)) lt_fail("not enough memory");
            k->f[j].d=light_write(&l);
            break;
        }
    }
}
/* What the glass around a stadium reflects: the capture of its first light at night, or else its first one, at the
 * exposure of that light, since this glass is not exposed. One for every time of day, as with this game's own. */
#define CAPTURE_UNIT 4096 /* the later glass multiplies what it reads with this */
static double most_exposed(Light *l) { const Ent *e=first_of(l,code("PesExposureSettings")); return e ? number(e,"maxExposure",0) : 0; }
static void glass_cube(Demo *d,Glass *g) {
    const Span like=demo_here(d,GLASS_LIKE); if (!like.p) return;
    light_names();
    for (int night=1;night>=0;--night) for (size_t a=0;a<d->laters;++a) for (size_t i=0;i<d->later[a].n;++i) {
        const CpkFile *f=&d->later[a].f[i]; const char *file=base_name(f->key); if (!starts(f->key,g->root) || !starts(file,night ? "light_config_n" : "light_config") || !ends(file,".fpk")) continue;
        const CpkFile *s=cpk_get(&d->later[a],lt_text("%sd",f->key)); if (!s) continue;
        LaterFile x=cpk_file(&d->later[a],f), y=cpk_file(&d->later[a],s);
        const Span rpd=captures_of(&x); if (!rpd.p) continue;
        PkList list={0}; const Pk *scenes=pk_add(&list,"light.fpkd",load(&y));
        for (size_t j=0;j<scenes->n;++j) if (is_fox(scenes->f[j].d)) {
            Light l=light_read(scene_older(scenes->f[j].d)); const Capture best=best_capture(&l,rpd); if (!best.mark || !first_of(&l,code("PesExposureSettings"))) continue;
            const char *folder=lt_text("/Assets/pes16/demo/fixdemoobj/%s_bg/sourceimages/tga",d->p->tag); g->cube=lt_text("%s_bg_glass_cbm",d->p->tag);
            add_picture(d,g->c,folder,g->cube,probe_picture(rpd,best.row,CAPTURE_UNIT*pow(2,most_exposed(&l))*best.strength,1,like,0));
            return;
        }
    }
}
/* The packages and pictures of a folder of things, under the stadium's id. `around`: what lies around the stadium. */
static int collected(const Collect *c,const char *to) {
    char *key=lt_text("%s",to); lowercase(key);
    for (size_t i=0;i<c->count;++i) if (!strcmp(c->items[i].key,key)) return 1;
    return 0;
}
static void put_picture(Collect *c,const Pack *p,const char *to,LaterFile *x) {
    uint8_t head[0x40+16*FTEX_MOST_MIPS]; const size_t n=x->size<(int64_t)sizeof(head) ? (size_t)x->size : sizeof(head); size_t len=0; int bad;
    if (tex_format(x)>=12) return;
    if (host_read(x->host,head,n,x->off)) lt_fail("cannot read %s",x->path);
    uint8_t *made=ftex_is_short(head,n) ? ftex_mend(load(x).p,(size_t)x->size,&len) : NULL;
    if (made) { bad=add_bytes(c,to,(Span){made,len},p); free(made); }
    else if (!(bad=add_override(c,to,x->host,x->size,p->rank,p->id))) c->items[c->count-1].at=x->off;
    if (bad) lt_fail("not enough memory");
}
/* The folders a package names below `at`, with the names they get here, of the same length. */
#define THINGS_AT "/fixdemoobj/"
#define TUNNELS_AT "/fixdemoobj/passage/"
typedef struct { char was[32], own[32]; } Dir;
typedef struct { Dir d[16]; size_t n; } Dirs;
static int own_bg(const char *was,const char *tag,char *own) { if (strlen(was)!=8 || !stadium_tag_at(was) || strcmp(was+5,"_bg")) return 0; memcpy(own,tag,5); return 1; }
static int own_passage(const char *was,const char *tag,char *own) { /* "passage_st014" as the stadium's own, "passage_02" "passage037", "tunnel" "tun037" */
    const size_t n=strlen(was); if (n<5 || !strcmp(was,"common")) return 0;
    memcpy(own+n-3,tag+2,3); return 1;
}
static void dir_add(Dirs *l,const char *was,size_t n,int (*name)(const char *,const char *,char *),const char *tag) {
    Dir x={0}; if (!n || n>=sizeof(x.was)) return;
    memcpy(x.was,was,n); memcpy(x.own,was,n);
    for (size_t i=0;i<l->n;++i) if (!strcmp(l->d[i].was,x.was)) return;
    if (l->n<sizeof(l->d)/sizeof(*l->d) && name(x.was,tag,x.own)) l->d[l->n++]=x;
}
static void own_folders(Dirs *l,Pk *k,const char *at,int (*name)(const char *,const char *,char *),const char *tag) {
    const size_t head=strlen(at);
    for (size_t j=0;j<k->n;++j) for (int text=0;text<2;++text) {
        const Span s=text ? (Span){(uint8_t *)k->f[j].name,strlen(k->f[j].name)} : k->f[j].d;
        for (size_t o=0;o+head<s.n;++o) {
            const uint8_t *hit=memchr(s.p+o,'/',s.n-head-o); if (!hit) break;
            o=(size_t)(hit-s.p); if (memcmp(hit,at,head)) continue;
            size_t n=0; while (o+head+n<s.n && (isalnum(hit[head+n]) || hit[head+n]=='_')) ++n;
            if (o+head+n<s.n && hit[head+n]=='/') dir_add(l,(const char *)hit+head,n,name,tag);
        }
    }
    for (size_t i=0;i<l->n;++i) pk_rename(k,lt_text("%s%s/",at,l->d[i].was),lt_text("%s%s/",at,l->d[i].own));
}
/* The pictures of those folders: the pack's, else this game's where it has a folder of that name. */
static void folder_pictures(Demo *d,Collect *c,const Dirs *l,const char *home) {
    for (int game=0;game<2;++game) for (size_t i=0;i<l->n;++i) {
        const Cpk *from=game ? &d->here : &d->later[0]; const char *dir=lt_text("%s%s/",home,l->d[i].was);
        for (size_t j=0;j<from->n;++j) {
            const CpkFile *f=&from->f[j]; if (!starts(f->key,dir) || !ends(f->key,".ftex")) continue;
            const char *to=lt_text("@" DEMO_ARCHIVE "/%s%s/%s",home,l->d[i].own,f->path+strlen(dir)); LaterFile x=cpk_file(from,f);
            if (!collected(c,to)) put_picture(c,d->p,to,&x);
        }
    }
}
static int demo_folder(Demo *d,Collect *c,const char *folder,int around) {
    const Pack *p=d->p; const char *root=lt_text(THINGS "%s/",folder); size_t packages=0; Dirs dirs={0}; Glass own={c,root,NULL,0}, *glass=around ? &own : NULL;
    for (size_t a=0;a<d->laters && !packages;++a) for (size_t i=0;i<d->later[a].n;++i) {
        const CpkFile *f=&d->later[a].f[i]; const int package=ends(f->key,".fpk") || ends(f->key,".fpkd");
        if (!starts(f->key,root) || (around && starts(base_name(f->key),"light_config"))) continue; /* try_lights */
        const char *to=lt_text("@" DEMO_ARCHIVE "/%s",swap_tag(f->path,p->from,p->tag)); LaterFile x=cpk_file(&d->later[a],f);
        if (package) {
            Pk *k=demo_package(d,to,&x,around,glass,NULL); if (!around) light_older(k,1);
            if (!around && ends(f->key,"/light_config.fpkd")) {
                const CpkFile *q=cpk_get(&d->later[a],lt_text("%.*s",(int)strlen(f->key)-1,f->key)); LaterFile y={0};
                light_pictures(d,c,k);
                if (q) { y=cpk_file(&d->later[a],q); glass_picture(d,c,k,to,&y); }
            }
            if (d->shared==SHARED_AROUND) own_folders(&dirs,k,THINGS_AT,own_bg,p->tag);
            const Span made=pk_write(k);
            if (around && made.n>((size_t)24<<20)) lt_fail("%s is too large",folder); /* this game's largest has 21.6 MB */
            if (add_bytes(c,to,made,p)) lt_fail("not enough memory");
            ++packages;
        } else if (ends(f->key,".ftex")) {
            put_picture(c,p,to,&x);
        }
    }
    if (packages && d->shared==SHARED_AROUND) folder_pictures(d,c,&dirs,THINGS);
    return packages>0;
}
/* The table of material presets, 256 rows of 8 numbers. Later games use twelve that are empty here, and a material with
 * an empty one, such as the Allianz Arena's roof, is red: see-through ones (65 to 70, the last number is how far) and
 * smooth paint (200 to 204, 250). No row this game has changes. */
#define PRESET_ARCHIVE "dt00_ps4.cpk"
#define PRESETS "fox/asset/#win/material_params.fmtt"
static const struct { uint8_t row, v[8]; } later_presets_[]={ /* in 255ths */
    {65,{3,0,0,0,255,255,255,51}},{66,{3,0,0,0,255,255,255,76}},{67,{3,0,0,0,255,255,255,102}},
    {68,{3,0,0,0,255,255,255,127}},{69,{3,0,0,0,255,255,255,153}},{70,{3,0,0,0,255,255,255,178}},
    {200,{9,76,0,0,229,255,204,239}},{201,{11,76,0,0,229,255,204,204}},{202,{7,76,0,0,255,255,255,204}},
    {203,{11,76,0,0,204,255,153,204}},{204,{11,76,0,0,229,255,204,229}},{250,{10,153,0,0,255,255,255,0}}};
static Span presets_filled(Span here) {
    static const uint8_t none[32]={0,0,0x80,0x3f}; uint32_t filled=0;
    if (here.n!=8192) lt_fail("the table of material presets has another size");
    const Span out=span_copy(here);
    for (size_t i=0;i<sizeof(later_presets_)/sizeof(*later_presets_);++i) {
        const size_t at_=32*(size_t)later_presets_[i].row; if (memcmp(here.p+at_,none,32)) continue;
        for (size_t k=0;k<8;++k) wf(out,at_+4*k,later_presets_[i].v[k]/255.0);
        ++filled;
    }
    return filled ? out : (Span){NULL,0};
}
static void presets_add(Collect *c,const Pack *p,const char *game) {
    Cpk here={0};
    for (size_t i=0;i<c->count;++i) if (ends(c->items[i].key,PRESETS)) return; /* a mod has its own */
    if (!cpk_open(&here,lt_text("%s/" PRESET_ARCHIVE,game),0)) return;
    const CpkFile *a=cpk_get(&here,PRESETS); if (!a) return;
    LaterFile x=cpk_file(&here,a); const Span made=presets_filled(load(&x));
    if (made.p && add_bytes(c,lt_text("@" PRESET_ARCHIVE "/%s",a->path),made,p)) lt_fail("not enough memory");
}
/* Leaves what `c` had before: `c->count` was `n`. */
static void drop_items(Collect *c,size_t n) { while (c->count>n) { Override *o=&c->items[--c->count]; free(o->key); free(o->name); free(o->host); free(o->mem); } }
/* One try at something that can be left out: 1 when it worked. */
static int demo_try(Demo *d,Collect *c,int (*what)(Demo *,Collect *,const void *),const void *with,const char *label) {
    jmp_buf *outer=lt.out, inner; const size_t n=c->count; volatile int ok=0;
    lt.out=&inner;
    if (!setjmp(inner)) ok=what(d,c,with); else { drop_items(c,n); printf("Sidest: %s: %s left out: %s\n",d->p->name,label,lt.why); }
    lt.out=outer;
    return ok;
}
static int try_around(Demo *d,Collect *c,const void *with) { (void)with; return demo_folder(d,c,lt_text("%s_bg",d->p->from),1); }
/* The brightest lamps of a package's scenes, no more than a stadium of this game has. */
static void fewer_lamps(Pk *k) {
    light_names(); Light *l=lt_get((k->n+1)*sizeof(*l)); Grow all={0}; Map *gone=lt_get((k->n+1)*sizeof(*gone)); memset(gone,0,(k->n+1)*sizeof(*gone));
    for (size_t j=0;j<k->n;++j) if (is_fox(k->f[j].d)) {
        l[j]=light_read(k->f[j].d);
        for (size_t i=0;i<l[j].s.n;++i) { Ent *e=&l[j].s.e[i]; if (e->cls!=lc.spot && e->cls!=lc.point) continue; const Lamp a={e,e->addr,0,number(e,"lumen",0),0,i+(j<<20)}; gput(&all,&a,sizeof(a)); }
    }
    const size_t n=all.n/sizeof(Lamp); Lamp *a=(Lamp *)(void *)all.p;
    if (n<=MOST_LAMPS) return;
    qsort(a,n,sizeof(*a),cmp_lamp);
    for (size_t i=MOST_LAMPS;i<n;++i) map_at(&gone[a[i].order>>20],a[i].addr,1);
    for (size_t j=0;j<k->n;++j) if (gone[j].n) { leave_out(&l[j],&gone[j]); k->f[j].d=light_write(&l[j]); }
}
/* a value both have, as `from` has it; names, files and links stay */
static void same_values(const Ent *from,Ent *to) {
    for (uint32_t i=0;i<from->n;++i) {
        const Prop *p=&from->p[i]; Prop *q=prop(to,p->name); const uint32_t kind=r8(p->d,8);
        if (!q || q->d.n!=p->d.n || r8(q->d,8)!=kind || kind==11 || kind==12 || kind==FOX_FILE || kind==FOX_POINTER || kind==FOX_HANDLE || kind==FOX_LINK) continue;
        memcpy(q->d.p+32,at(p->d,32,p->d.n-32),p->d.n-32);
    }
}
/* The sky of an aerial opening is this game's own of the same time and weather (`light`, its light file), with its clock:
 * the later one has other switches (localFlags) and is black here. A later light that sets its own time (TimeOfDaySettings
 * of `later`) keeps that: day, place, clock, clouds and the strength of its sun, so the Allianz Arena has its sunset. For
 * any other the sun is made to fit the later exposure. One with a clock of its own is in this game's form: it keeps all that too. */
static const char *const sky_place[]={"northAngle","latitude","longitude","gmtTimeDifference","year","month","day","sunLux","moonLux","skyColorSunScale"};
static const char *const sky_clouds[]={"textureRepeats","cloudCover","diffusion","density","dirLightGain","inCloudScatterGain","cloudWindInfluence"};
static void keep_values(const Ent *from,Ent *to,const char *const *names,size_t n) {
    for (size_t i=0;i<n && from && to;++i) { const Prop *p=prop(from,code(names[i])); Prop *q=prop(to,code(names[i])); if (p && q && p->d.n==q->d.n && r8(p->d,8)==r8(q->d,8)) memcpy(q->d.p+32,at(p->d,32,p->d.n-32),p->d.n-32); }
}
static void sky_here(Demo *d,Pk *k,const char *light,LaterFile *later) {
    const char *stem=strrchr(light,'/'), *dot=strrchr(light,'.'); if (!stem || !dot || !starts(light,"cpk_dat/")) return;
    const char *base=lt_text("%.*s/#win/%.*s",(int)(stem-light-8),light+8,(int)(dot-stem-1),stem+1);
    const Span made[2]={demo_here(d,lt_text("%s.fpk",base)),demo_here(d,lt_text("%s.fpkd",base))}; if (!made[0].p || !made[1].p) return;
    PkList list={0}; const Pk *files=pk_add(&list,"sky.fpk",made[0]); Light here={0}; int found=0;
    for (size_t j=0;j<k->n;++j) for (size_t i=0;i<files->n;++i) if ((ends(k->f[j].name,".atsh") && ends(files->f[i].name,".atsh")) || (ends(k->f[j].name,".pcsp") && ends(files->f[i].name,".pcsp"))) k->f[j].d=files->f[i].d;
    const Pk *scenes=pk_add(&list,"sky.fpkd",made[1]);
    for (size_t i=0;i<scenes->n && !found;++i) if (is_fox(scenes->f[i].d)) { here=light_read(scenes->f[i].d); found=first_of(&here,lc.sun)!=NULL; }
    Light was={0}; const Ent *day=NULL; int own_day=0; const Pk *before=later && ends(later->path,".fpkd") ? pk_add(&list,"later.fpkd",load(later)) : NULL;
    for (size_t i=0;before && i<before->n && !day;++i) if (is_fox(before->f[i].d)) { was=light_read(before->f[i].d); day=first_of(&was,code("TimeOfDaySettings")); own_day=first_of(&was,lc.clock) && first_of(&was,lc.sun); if (day && !whole(day,"overrideDateTime")) day=NULL; if (own_day) break; }
    for (size_t j=0;j<k->n && found;++j) if (is_fox(k->f[j].d)) {
        Light l=light_read(k->f[j].d); Ent *sun=first_of(&l,lc.sun), *sky=first_of(&l,code("TppSky")); const Ent *own=first_of(&here,code("TppSky")), *clock=first_of(&here,lc.clock);
        if (!sun) continue;
        same_values(first_of(&here,lc.sun),sun); if (sky && own) same_values(own,sky);
        const double fit=pow(2,most_exposed(&here)-most_exposed(&l)); static const char *const lux[2]={"sunLux","moonLux"};
        if (day || own_day) { keep_values(first_of(&was,lc.sun),sun,sky_place,sizeof(sky_place)/sizeof(*sky_place)); keep_values(first_of(&was,code("TppSky")),sky,sky_clouds,sizeof(sky_clouds)/sizeof(*sky_clouds)); }
        for (int i=0;i<2 && !day && !own_day;++i) { Prop *p=prop(sun,code(lux[i])); if (p) wf(p->d,32,rf(p->d,32)*fit); }
        if (clock && !first_of(&l,lc.clock)) { Grow todo={0}; p64(grow(&todo,8),clock->addr); carry(&l,&here,todo); }
        Ent *now=day ? first_of(&l,lc.clock) : NULL; static const char *const hand[3][2]={{"hour","dateTimeHour"},{"minute","dateTimeMinute"},{"second",NULL}};
        for (int i=0;now && i<3;++i) { Prop *p=prop(now,code(hand[i][0])); if (p) w32(p->d,32,hand[i][1] ? (uint32_t)whole(day,hand[i][1]) : 0); }
        k->f[j].d=light_write(&l);
    }
}
/* The light of the later game's aerial openings, which belongs to what lies around the stadium: its lamps with the
 * exposure they were made for. Without it Camp Nou's lamps would light it, from Camp Nou's places. This game's scene of
 * the same kind names it. Not for a stadium whose aerial light this game has itself. */
static int try_lights(Demo *d,Collect *c,const void *with) {
    const Pack *p=d->p; int made=0; const char *dir=SCENES "ent/cut_data/"; /* `with`: the archive to start at */
    for (size_t a=with ? *(const size_t *)with : 0;a<d->laters && !made;++a) for (size_t i=0;i<d->later[a].n;++i) {
        const CpkFile *f=&d->later[a].f[i]; const char *file=base_name(f->key);
        if (!starts(f->key,dir) || !ends(file,".fdc") || !strstr(file,"_env") || !strstr(file,"aerial") || !strstr(file,p->from)) continue;
        const Span like=demo_here(d,lt_text("%s%s",dir,swap_tag(file,p->from,"st002")));
        if (!like.p || demo_here(d,f->key).p) continue;
        size_t n, tracks, own; LaterFile x=cpk_file(&d->later[a],f); Part *part=parts_read(load(&x),&n), *mine=parts_read(like,&own); Track *t=tracks_read(part[0].d,&tracks); char light[129]="";
        for (size_t j=0;j<tracks;++j) if (t[j].kind==TRACK_PICTURE) snprintf(light,sizeof(light),"%.128s",(char *)track_older(t[j].kind,t[j].d).p+4);
        char *dot=strrchr(light,'.'); const char *slash=strrchr(light,'/'), *root=lt_text("cpk_dat/" THINGS "%s_bg/",p->from);
        if (!dot || !slash || !starts(light,root)) continue;
        const char *stem=lt_text("%.*s",(int)(dot-slash-1),slash+1); int packages=0; char sky[129]="";
        t=tracks_read(mine[0].d,&tracks);
        for (size_t j=0;j<tracks;++j) if (t[j].kind==TRACK_PICTURE) snprintf(sky,sizeof(sky),"%.128s",(char *)at(t[j].d,4,128));
        for (int k=0;k<2;++k) {
            LaterFile y; if (!demo_file(d,lt_text(THINGS "%s_bg/#win/%s.%s",p->from,stem,k ? "fpkd" : "fpk"),&y)) continue;
            const char *to=lt_text("@" DEMO_ARCHIVE "/%s",swap_tag(y.path,p->from,p->tag));
            char *key=lt_text("%s",to); lowercase(key); int have=0; ++packages;
            for (size_t j=0;j<c->count && !have;++j) have=!strcmp(c->items[j].key,key); /* two scenes, one light */
            if (have) continue;
            Pk *pk=demo_package(d,to,&y,0,NULL,NULL); light_older(pk,0); sky_here(d,pk,sky,&y); fewer_lamps(pk);
            if (k) light_pictures(d,c,pk);
            LaterFile z; if (k && demo_file(d,lt_text(THINGS "%s_bg/#win/%s.fpk",p->from,stem),&z)) glass_picture(d,c,pk,to,&z);
            if (add_bytes(c,to,pk_write(pk),p)) lt_fail("not enough memory");
        }
        if (packages<2) lt_fail("%s has no light",file);
        const char *name=swap_tag(light,p->from,p->tag);
        for (size_t j=0;j<tracks;++j) if (t[j].kind==TRACK_PICTURE) { t[j].d=span_copy(t[j].d); memset(at(t[j].d,4,128),0,128); memcpy(t[j].d.p+4,name,strlen(name)); }
        const char *to=lt_text("%s%s",dir,swap_tag(file,p->from,p->tag));
        mine[0]=(Part){lt_text("cpk_dat/%s",to),tracks_write(t,tracks)};
        if (add_bytes(c,lt_text("@" DEMO_ARCHIVE "/%s",to),parts_write(mine,own),p)) lt_fail("not enough memory");
        ++made;
    }
    return made>0;
}
/* The packages the scene shows once more, as they look by day. */
static void day_packages(Demo *d,Collect *c) {
    const Pack *p=d->p; const char *root=lt_text(THINGS "%s_bg/",p->from); LaterFile scene; if (!demo_file(d,lt_text(SCENES "ent/cut_data/ent_obj_stadiumbg_%s_df.fdc",p->from),&scene)) return;
    const Span fdc=load(&scene); size_t parts, n; Part *part=parts_read(fdc,&parts); Track *t=tracks_read(part[0].d,&n);
    for (size_t i=0;i<n;++i) if (t[i].kind==TRACK_THING) {
        const char *shows=lt_text("%.127s",(char *)track_older(t[i].kind,t[i].d).p+36), *file=base_name(shows), *dot=strrchr(file,'.'); if (!strstr(shows,lt_text("/%s_bg/",p->from)) || !dot) continue;
        for (int k=0;k<2;++k) {
            LaterFile x; if (!demo_file(d,lt_text("%s#win/%.*s.fpk%s",root,(int)(dot-file),file,k ? "d" : ""),&x)) return;
            char *to=lt_text("@" DEMO_ARCHIVE "/%s",swap_tag(x.path,p->from,p->tag)), *own=lt_text("%s",to); by_day(d,to); if (!strcmp(to,own)) return;
            Pk *pk=demo_package(d,own,&x,1,NULL,c);
            for (int q=0;q<DAY_NAMES;++q) pk_rename(pk,lt_text(day_was[q],p->tag),lt_text(day_is[q],p->tag));
            if (add_bytes(c,to,pk_write(pk),p)) lt_fail("not enough memory");
        }
        d->day=1;
    }
}
/* An opening by day without a light of its own gets this game's, st002's, which the later games have unchanged. */
static int try_day(Demo *d,Collect *c,const void *with) {
    (void)with; const Pack *p=d->p; const char *cut=SCENES "ent/cut_data"; LaterFile f;
    if (!demo_file(d,lt_text("%s/ent_001_aerial_%s_cam_df.fdc",cut,p->from),&f) || !demo_file(d,lt_text("%s/ent_obj_stadiumbg_%s_df.fdc",cut,p->from),&f) ||
        demo_file(d,lt_text("%s/ent_001_aerial_%s_env_df.fdc",cut,p->from),&f) || demo_here(d,lt_text("%s/ent_obj_stadiumbg_%s_df.fdc",cut,p->from)).p) return 0;
    const Span light=demo_here(d,lt_text("%s/ent_001_aerial_st002_env_df.fdc",cut)); if (!light.p) return 0;
    size_t n; Part *part=parts_read(light,&n); const char *to=lt_text("%s/ent_001_aerial_%s_env_df.fdc",cut,p->tag);
    part[0].name=lt_text("cpk_dat/%s",to);
    if (add_bytes(c,lt_text("@" DEMO_ARCHIVE "/%s",to),parts_write(part,n),p)) lt_fail("not enough memory");
    day_packages(d,c);
    return 1;
}
static const char *const walk_out[]={"_cmn_cam.fdc","_cmn_pl.fdc","_mob.fdc"}; /* of a tunnel */
static int put_scene_as(Demo *d,Collect *c,const char *moment,const char *file,const char *own,Span settings) {
    const Span fdc=demo_find(d,lt_text(SCENES "%s/cut_data/%s",moment,file)); if (!fdc.p) lt_fail("%s not found",file);
    const Span made=demo_scene(d,fdc,moment,own,settings,c);
    if (add_bytes(c,lt_text("@" DEMO_ARCHIVE "/" SCENES "%s/cut_data/%s",moment,own),made,d->p)) lt_fail("not enough memory");
    return 1;
}
static int put_scene_file(Demo *d,Collect *c,const char *moment,const char *file,Span settings) { return put_scene_as(d,c,moment,file,swap_tag(file,d->p->from,d->p->tag),settings); }
/* What a tunnel needs besides its packages; returns what its cameras show. */
static Span tunnel_frame(Demo *d,Collect *c,const char *own) {
    const Pack *p=d->p;
    const char *xml=lt_text("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<config>\n\t<model path=\"./%s.fpk\"/>\n</config>\n",own);
    if (add_bytes(c,lt_text("@" DEMO_ARCHIVE "/" THINGS "passage/%s/%s.xml",own,own),(Span){(uint8_t *)xml,strlen(xml)},p)) lt_fail("not enough memory");
    /* what the cameras show: as this game's own tunnel st007 has it, with the light of this one */
    size_t n, tracks; Part *part=parts_read(demo_here(d,SCENES "ent/cut_data/ent_007_st007_cmn_cam.fdc"),&n); Track *t=tracks_read(part[0].d,&tracks); Span settings={NULL,0};
    for (size_t i=0;i<tracks && !settings.p;++i) if (t[i].kind==TRACK_PICTURE && t[i].d.n==164) settings=span_copy(t[i].d);
    if (!settings.p || !replace(settings,"passage_st007",own)) lt_fail("this game's own tunnel is not understood");
    return settings;
}
/* The tunnel with the scenes in it, all or none: a camera without its tunnel shows nothing. */
static int try_tunnel(Demo *d,Collect *c,const void *with) {
    (void)with; const Pack *p=d->p; const char *own=lt_text("passage_%s",p->tag);
    if (!cpk_get(&d->here,SCENES "ent/cut_data/ent_007_st007_cmn_cam.fdc") || !demo_find(d,lt_text(SCENES "ent/cut_data/ent_obj_passage_%s.fdc",p->from)).p || !demo_folder(d,c,lt_text("passage/passage_%s",p->from),0)) return 0;
    const Span settings=tunnel_frame(d,c,own);
    d->tunnel=1;
    for (int i=0;i<3;++i) put_scene_file(d,c,"ent",lt_text("ent_007_%s%s",p->from,walk_out[i]),i ? (Span){NULL,0} : settings);
    return put_scene_file(d,c,"ent",lt_text("ent_obj_passage_%s.fdc",p->from),(Span){NULL,0});
}
/* A tunnel that takes the place of one of the three every stadium without its own shares. */
typedef struct { const char *file, *own; } SceneName;
static int try_named(Demo *d,Collect *c,const void *with) { const SceneName *f=with; return put_scene_as(d,c,"ent",f->file,f->own,(Span){NULL,0}); }
static int try_shared_tunnel(Demo *d,Collect *c,const void *with) {
    (void)with; static const char *const which[]={"02","01","03"}; const Pack *p=d->p; const char *name=NULL, *own=lt_text("passage_%s",p->tag); LaterFile x; Dirs dirs={0}; int n=0;
    for (;n<3 && !name;++n) if (demo_file(d,lt_text(THINGS "passage/passage_%s/#win/passage_%s.fpk",which[n],which[n]),&x) && x.size>4096) name=lt_text("passage_%s",which[n]);
    if (!name || !cpk_get(&d->here,SCENES "ent/cut_data/ent_007_st007_cmn_cam.fdc")) return 0;
    for (int i=0;i<4;++i) {
        const char *file=i<2 ? name : "light_config", *end=i&1 ? ".fpkd" : ".fpk"; if (!demo_file(d,lt_text(THINGS "passage/%s/#win/%s%s",name,file,end),&x)) lt_fail("%s%s not found",file,end);
        const char *to=lt_text("@" DEMO_ARCHIVE "/" THINGS "passage/%s/#Win/%s%s",own,i<2 ? own : file,end); Pk *k=demo_package(d,to,&x,0,NULL,NULL);
        light_older(k,1); if (i==3) { LaterFile q; if (demo_file(d,lt_text(THINGS "passage/%s/#win/%s.fpk",name,file),&q)) glass_picture(d,c,k,to,&q); }
        own_folders(&dirs,k,TUNNELS_AT,own_passage,p->tag);
        if (add_bytes(c,to,pk_write(k),p)) lt_fail("not enough memory");
    }
    dir_add(&dirs,name,strlen(name),own_passage,p->tag); folder_pictures(d,c,&dirs,THINGS "passage/");
    const Span settings=tunnel_frame(d,c,own); size_t parts, tracks; int put=0;
    /* what puts it in place: this game's own such scene of st007 */
    Part *part=parts_read(demo_here(d,SCENES "ent/cut_data/ent_007_st007_obj.fdc"),&parts); Track *t=tracks_read(part[0].d,&tracks);
    for (size_t i=0;i<tracks;++i) if (t[i].kind==TRACK_THING) { t[i].d=span_copy(t[i].d); put+=replace(t[i].d,"passage_st007",own)>0; }
    if (!put) lt_fail("this game's own tunnel is not understood");
    part[0]=(Part){lt_text("cpk_dat/" SCENES "ent/cut_data/ent_obj_passage_%s.fdc",p->tag),tracks_write(t,tracks)};
    if (add_bytes(c,lt_text("@" DEMO_ARCHIVE "/%s",part[0].name+8),parts_write(part,parts),p)) lt_fail("not enough memory");
    d->shared=SHARED_TUNNEL;
    for (int i=0;i<3;++i) { /* the walk: with its cameras and players, and who else is there when this game has them */
        SceneName f={NULL,lt_text("ent_007_%s%s",p->tag,walk_out[i])};
        for (int k=0;k<3 && !f.file;++k) { const char *at=lt_text("ent_007_passage%s%s",which[(n-1+k)%3],walk_out[i]); if (demo_file(d,lt_text(SCENES "ent/cut_data/%s",at),&x)) f.file=at; }
        if (f.file && i==2) demo_try(d,c,try_named,&f,f.file);
        else if (f.file) put_scene_as(d,c,"ent",f.file,f.own,i ? (Span){NULL,0} : settings);
        else if (i<2) { /* it leaves them to its game: this one's for the same tunnel */
            const Span fdc=demo_here(d,lt_text(SCENES "ent/cut_data/ent_007_%s%s",name[8]=='0' ? lt_text("passage%s",which[n-1]) : name,walk_out[i])); if (!fdc.p) lt_fail("%s not found",walk_out[i]);
            Part *q=parts_read(fdc,&parts); Track *w=tracks_read(q[0].d,&tracks), *out=lt_get((tracks+1)*sizeof(*out)); size_t m=0; int lit=i;
            for (size_t j=0;j<tracks;++j) {
                if (w[j].kind==TRACK_PICTURE || (w[j].kind==TRACK_THING && strstr((char *)w[j].d.p+36,TUNNELS_AT))) continue;
                if (w[j].kind==TRACK_CAMERA && !lit) { out[m++]=(Track){TRACK_PICTURE,settings}; lit=1; }
                out[m++]=w[j];
            }
            q[0]=(Part){lt_text("cpk_dat/" SCENES "ent/cut_data/%s",f.own),tracks_write(out,m)};
            if (add_bytes(c,lt_text("@" DEMO_ARCHIVE "/%s",q[0].name+8),parts_write(q,parts),p)) lt_fail("not enough memory");
        }
    }
    static const char *const names[]={"judge","referee"}; int done=0;
    for (int i=0;i<2 && !done;++i) { const SceneName f={lt_text("ent_007_passage%s_cmn_%s.fdc",which[n-1],names[i]),lt_text("ent_007_%s_cmn_judge.fdc",p->tag)}; if (demo_file(d,lt_text(SCENES "ent/cut_data/%s",f.file),&x)) done=demo_try(d,c,try_named,&f,f.file); }
    return 1;
}
/* Whether the table of openings a pack brings plays `file` for a stadium with openings of its own: packs also hold scenes
 * nothing plays. The later games' rows have ten files and ten conditions (value << 8 | kind; kind 1: the stadium). */
static int table_plays(Span s,const char *file) {
    if (s.n<56) return 0;
    const uint32_t strings=r32(s,4), nb=r32(s,16), at_s=r32(s,32), at_b=r32(s,44), at_p=r32(s,52), n=r16(s,at_b+2); if (nb<2+2*(uint64_t)n) return 0;
    const uint32_t total=(nb-2-2*n)/10; if (strings<n+10*(uint64_t)total) return 0;
    for (uint32_t k=0;k<total;++k) {
        int own=0;
        for (uint32_t i=0;i<10;++i) { const uint32_t x=r16(s,at_b+2*(uint64_t)(nb-10*(total-k)+i)); own|=(x&255)==1 && x>>8!=0 && x>>8!=2; }
        for (uint32_t i=0;own && i<10;++i) {
            const uint32_t q=n+10*k+i, from=q ? r32(s,at_s+4*(uint64_t)(q-1)) : 0, to=r32(s,at_s+4*(uint64_t)q);
            if (to>=from && to-from==strlen(file) && !memcmp(at(s,at_p+(uint64_t)from,to-from),file,to-from)) return 1;
        }
    }
    return 0;
}
/* What lies around it, in scenes that take the place of st002's aerial opening; a pack without a table of openings shows it
 * in every one, in the scene of the people on the pitch. `with`: receives how many scenes. */
static int try_shared_around(Demo *d,Collect *c,const void *with) {
    static const char *const sky[]={"df","dr","nf","nr"}, cut[]=SCENES "ent/cut_data"; const Pack *p=d->p; static Pack q; size_t *scenes=*(size_t *const *)with; int seen=0;
    const Span table=demo_find(d,SCENES "ent/table_ent.bin"); const char *crowd="ent_001_view_st000_mob.fdc", *view="ent_001_view_st000_cam1.fdc", *home=NULL; const int every=!table.p;
    for (int i=0;i<4 && !home;++i) {
        const char *file=every ? crowd : lt_text("ent_obj_stadiumbg_st002_%s.fdc",sky[i]); const Span fdc=(every || table_plays(table,file)) ? demo_find(d,lt_text("%s/%s",cut,file)) : (Span){NULL,0}; if (!fdc.p) continue;
        size_t parts, n; Part *part=parts_read(fdc,&parts); Track *t=tracks_read(part[0].d,&n);
        for (size_t k=0;k<n && !home;++k) if (t[k].kind==TRACK_THING) {
            const char *shows=lt_text("%.127s",(char *)track_older(t[k].kind,t[k].d).p+36), *in=bg_folder(shows); LaterFile x; if (!in) continue;
            const char *name=base_name(shows), *dot=strrchr(name,'.'); if (dot && demo_file(d,lt_text(THINGS "%.8s/#win/%.*s.fpk",in+12,(int)(dot-name),name),&x) && x.size>4096) home=lt_text("%.5s",in+12);
        }
    }
    if (!home || (every && !demo_find(d,lt_text("%s/%s",cut,view)).p)) return 0;
    q=*p; snprintf(q.from,sizeof(q.from),"%s",home); d->p=&q; d->shared=SHARED_AROUND;
    if (!demo_folder(d,c,lt_text("%s_bg",home),1)) return 0;
    d->around=1;
    for (int i=0;i<4;++i) for (int cam=0;cam<2;++cam) {
        const char *form=cam ? "ent_001_aerial_%s_cam_%s.fdc" : "ent_obj_stadiumbg_%s_%s.fdc"; LaterFile x;
        const SceneName f={every ? cam ? view : crowd : lt_text(form,"st002",sky[i]),lt_text(form,p->tag,sky[i])};
        if ((every || cam || table_plays(table,f.file)) && demo_file(d,lt_text("%s/%s",cut,f.file),&x)) { const int ok=demo_try(d,c,try_named,&f,f.file); *scenes+=(size_t)ok; seen|=ok<<cam; }
    }
    if (seen!=3) lt_fail("its scenes cannot be used");
    return 1;
}
/* The referees in it: "_cmn_judge" as here in some packs, "_cmn_referee" in Football Life. */
static int try_referees(Demo *d,Collect *c,const void *with) {
    (void)with; Span fdc={NULL,0}; static const char *const names[]={"judge","referee"};
    for (int i=0;i<2 && !fdc.p;++i) fdc=demo_find(d,lt_text(SCENES "ent/cut_data/ent_007_%s_cmn_%s.fdc",d->p->from,names[i]));
    if (!fdc.p) return 0;
    const char *own=lt_text("ent_007_%s_cmn_judge.fdc",d->p->tag);
    if (add_bytes(c,lt_text("@" DEMO_ARCHIVE "/" SCENES "ent/cut_data/%s",own),demo_scene(d,fdc,"ent",own,(Span){NULL,0},c),d->p)) lt_fail("not enough memory");
    return 1;
}
typedef struct { const char *moment, *file; } DemoFile;
static int try_scene(Demo *d,Collect *c,const void *with) { const DemoFile *f=with; return put_scene_file(d,c,f->moment,f->file,(Span){NULL,0}); }
static const char *const demo_moments[]={"ent","goal","result","timeup","end"}; /* change and mode have no moment here that shows one stadium's own */
/* Everything of a later stadium that belongs in this game's scene archive. Returns whether some of it had a name all stadiums share. */
static int demo_all(Demo *d,Collect *c,const char *game,const char *mod) {
    const Pack *p=d->p;
    if (!cpk_open(&d->here,lt_text("%s/" DEMO_ARCHIVE,game),0)) lt_fail("the game's " DEMO_ARCHIVE " cannot be read");
    const LaterMatch start={.competition=-1,.scenes=1}; folder_match(&d->later[0],mod,p->from,&start); d->laters=1;
    d->around=demo_try(d,c,try_around,NULL,"what lies around it");
    if (d->around) demo_try(d,c,try_lights,NULL,"the light of its aerial opening");
    if (d->around) demo_try(d,c,try_day,NULL,"its opening by day");
    size_t scenes=0, *count=&scenes;
    if (!d->around) { d->around=demo_try(d,c,try_shared_around,&count,"what lies around it"); if (!d->around) scenes=0; d->p=p; d->shared=0; }
    d->tunnel=demo_try(d,c,try_tunnel,NULL,"its tunnel");
    if (d->tunnel) demo_try(d,c,try_referees,NULL,"the referees in its tunnel");
    else { d->tunnel=demo_try(d,c,try_shared_tunnel,NULL,"its tunnel"); d->shared=0; }
    for (size_t m=0;m<sizeof(demo_moments)/sizeof(*demo_moments);++m) for (size_t a=0;a<d->laters;++a) for (size_t i=0;i<d->later[a].n;++i) {
        const CpkFile *f=&d->later[a].f[i]; const char *file=base_name(f->key), *dir_of=lt_text(SCENES "%s/cut_data/",demo_moments[m]); int first=1;
        if (!starts(f->key,dir_of) || !strstr(file,p->from) || !ends(file,".fdc") || strstr(file,"_env") || strstr(file,"passage") || starts(file,"ent_007_")) continue; /* light: try_lights */
        for (size_t b=0;b<a;++b) first&=!cpk_get(&d->later[b],f->key);
        const DemoFile with={demo_moments[m],file};
        if (first) scenes+=(size_t)demo_try(d,c,try_scene,&with,file);
    }
    const size_t before=scenes; static Pack any; any=*p; snprintf(any.from,sizeof(any.from),"st000"); d->p=&any; d->shared=SHARED_SCENE;
    for (size_t i=0;i<d->later[0].n;++i) { /* the walk-out and the line-up of a stadium without scenes of its own */
        const CpkFile *f=&d->later[0].f[i]; const char *file=base_name(f->key); const DemoFile with={"ent",file};
        if (!starts(f->key,SCENES "ent/cut_data/ent_") || strchr(f->key+strlen(SCENES "ent/cut_data/"),'/') || !strstr(file,"_st000_") || !ends(file,".fdc") || strstr(file,"_env") || starts(file,"ent_007_") ||
            collected(c,lt_text("@" DEMO_ARCHIVE "/" SCENES "ent/cut_data/%s",swap_tag(file,"st000",p->tag))) || !cpk_get(&d->here,f->key)) continue;
        scenes+=(size_t)demo_try(d,c,try_scene,&with,file);
    }
    d->p=p; d->shared=0; const int shares=scenes>before;
    if (scenes || d->tunnel) printf("Sidest: %s (%s): %zu scenes of its own%s%s\n",p->name,p->tag,scenes,d->around ? ", what lies around it" : "",d->tunnel ? ", its tunnel" : "");
    return shares;
}
#endif
