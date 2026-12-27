// SPDX-License-Identifier: GPL-2.0-or-later
/* Sidest stadium packs: a pack folder copied in as it comes (Asset/model/bg/stNNN plus shared and
 * AddOn files) becomes a generated stNNN.cpk, a Stadium.bin row, a stadium list id, borrowed collision
 * data and a replaced thumbnail. Synthetic archives only, no game data. */
#ifdef _WIN32
#include "../src/win32_compat.c"
#endif
#include "../src/runtime_sidest.c"

#include "sidest_fixture.h"

static uint64_t rd_le64(const unsigned char *p) { uint64_t v=0; for (int i=7;i>=0;--i) v=v<<8|p[i]; return v; }
/* Find an entry in a whole archive image; returns its absolute offset and size. */
static int cpk_find(const unsigned char *img,const char *dir,const char *file,uint64_t *off,uint64_t *size) {
    uint64_t hl=rd_le64(img+8);
    unsigned char *h=malloc(hl); memcpy(h,img+16,hl);
    if (memcmp(h,"@UTF",4)) xor_stream(h,hl);
    Utf u; assert(!utf_parse(&u,h,hl));
    uint64_t toc=0,content=0;
    assert(!utf_number(&u,utf_find(&u,"TocOffset"),0,&toc));
    utf_number(&u,utf_find(&u,"ContentOffset"),0,&content);
    free(h);
    uint64_t base=content && content<toc ? content : toc;
    assert(!memcmp(img+toc,"TOC ",4));
    uint64_t tl=rd_le64(img+toc+8);
    unsigned char *t=malloc(tl); memcpy(t,img+toc+16,tl);
    if (memcmp(t,"@UTF",4)) xor_stream(t,tl);
    Utf tt; assert(!utf_parse(&tt,t,tl));
    int found=0;
    for (uint32_t r=0;r<tt.nrows && !found;++r) {
        const char *d=utf_string(&tt,utf_find(&tt,"DirName"),r), *f=utf_string(&tt,utf_find(&tt,"FileName"),r);
        if (d && f && !strcmp(d,dir) && !strcmp(f,file)) {
            uint64_t o=0;
            utf_number(&tt,utf_find(&tt,"FileOffset"),r,&o); utf_number(&tt,utf_find(&tt,"FileSize"),r,size);
            *off=base+o; found=1;
        }
    }
    free(t);
    return found;
}
/* The game's stNNN.cpk tables are sorted by the whole path ("dir/file") compared upper-cased, so
 * '_' (0x5F) sorts after letters; CRI looks entries up by binary search in that order. */
static int toc_sorted(const unsigned char *img) {
    uint64_t toc=0;
    uint64_t hl=rd_le64(img+8);
    unsigned char *h=malloc(hl); memcpy(h,img+16,hl);
    if (memcmp(h,"@UTF",4)) xor_stream(h,hl);
    Utf u; assert(!utf_parse(&u,h,hl));
    assert(!utf_number(&u,utf_find(&u,"TocOffset"),0,&toc));
    free(h);
    uint64_t tl=rd_le64(img+toc+8);
    unsigned char *t=malloc(tl); memcpy(t,img+toc+16,tl);
    if (memcmp(t,"@UTF",4)) xor_stream(t,tl);
    Utf tt; assert(!utf_parse(&tt,t,tl));
    char prev[600]="", cur[600];
    int ok=1;
    for (uint32_t r=0;r<tt.nrows;++r) {
        snprintf(cur,sizeof cur,"%s/%s",utf_string(&tt,utf_find(&tt,"DirName"),r),utf_string(&tt,utf_find(&tt,"FileName"),r));
        for (char *c=cur;*c;++c) if (*c>='a' && *c<='z') *c=(char)(*c-32);
        if (r && strcmp(prev,cur)>0) ok=0;
        memcpy(prev,cur,sizeof cur);
    }
    free(t);
    return ok;
}
static unsigned char *wesys(const unsigned char *data,size_t n,size_t *out_len) {
    const unsigned char head[3]={5,0x10,0x81};
    return wrap(head,data,n,1,out_len);
}
/* A walk-out table (table_ent.bin) of 2 scenes and one row of the second part. A row: scene, stadium, one
 * other condition, name of its first file. Same layout as the game's. */
typedef struct { int scene, stadium, other; const char *file; } EntRow;
static size_t ent_table(unsigned char *out,const EntRow *rows,int n) {
    unsigned char ends[2048],last[512],a[512],b[1024],pool[2048]; size_t ne=0,nl=0,na=0,nb=0,np=0;
    #define P32(buf,at,v) (put_le32((buf)+4*(at),(uint32_t)(v)),++(at))
    #define P16(v) (b[2*nb]=(unsigned char)(v),b[2*nb+1]=(unsigned char)((v)>>8),++nb)
    #define ENT_NAME(t) do { size_t k_=strlen(t); memcpy(pool+np,t,k_); np+=k_; P32(ends,ne,np); } while (0)
    int count[2]={0}, end=0;
    for (int i=0;i<n;++i) count[rows[i].scene]++;
    ENT_NAME("ENT_A"); ENT_NAME("ENT_B");
    P16(2); P16(77); for (int i=0;i<2;++i) { end+=count[i]; P16(count[i]); P16(end); }
    for (int i=0;i<n;++i) {
        ENT_NAME(rows[i].file); for (int k=1;k<8;++k) ENT_NAME("");
        P16(0x1200|rows[i].other); P16(0x100|rows[i].stadium); for (int k=0;k<3;++k) P16(0);
        P32(a,na,0); P32(a,na,3); P32(last,nl,0);
    }
    ENT_NAME("ORDER"); P16(501); P32(a,na,502); P32(last,nl,503);
    uint32_t at=0x38;
    uint32_t h[14]={(uint32_t)nl,(uint32_t)ne,0,(uint32_t)na,(uint32_t)nb,3,(uint32_t)np};
    h[8]=at; at+=4*(uint32_t)ne; h[7]=at; at+=4*(uint32_t)nl; h[10]=at; at+=4*(uint32_t)na; h[11]=at; at+=2*(uint32_t)nb; h[12]=at; at+=3; h[13]=at;
    for (int i=0;i<14;++i) put_le32(out+4*i,h[i]);
    memcpy(out+h[8],ends,4*ne); memcpy(out+h[7],last,4*nl); memcpy(out+h[10],a,4*na); memcpy(out+h[11],b,2*nb); memcpy(out+h[12],"abc",3); memcpy(out+h[13],pool,np);
    return at+np;
}
static void put_bytes(const char *side,const char *rel,const void *data,size_t n) {
    char path[1200]; snprintf(path,sizeof(path),"%s/%s",side,rel);
    make_dirs(path);
    FILE *f=fopen(path,"wb"); assert(f && fwrite(data,1,n,f)==n && !fclose(f));
}
#define ENT_DIR "common/demo/fixdemo/ent"
static void check_table(const char *cpk,const EntRow *rows,int n) {
    unsigned char want[8192]; size_t wn=ent_table(want,rows,n);
    int fd=open(cpk,O_RDONLY|O_BINARY); assert(fd>=0);
    SidestView *v=sidest_view_open(cpk,fd); assert(v);
    int64_t total=sidest_view_size(v);
    unsigned char *img=malloc((size_t)total); assert(img);
    assert(sidest_view_pread(v,fd,img,(uint64_t)total,0)==total);
    uint64_t off,size;
    assert(cpk_find(img,ENT_DIR,"table_ent.bin",&off,&size));
    assert(size==wn && !memcmp(img+off,want,wn));
    free(img); sidest_view_free(v); close(fd);
}
/* Each converted pack carries a whole walk-out table: the game's with rows for its own stadium. Two
 * such packs must both keep theirs. */
static void test_walk_out_tables(const char *side,const char *game) {
    char cpk[700]; snprintf(cpk,sizeof(cpk),"%s/demo.cpk",game);
    unsigned char t[8192]; size_t n;
    const EntRow stock[]={{0,0,0,"a_day"},{0,2,0,"a_day_2"},{0,0,1,"a_night"},{1,0,0,"b"}};
    const EntRow four[]={{0,0,0,"a_day"},{0,2,0,"a_day_2"},{0,4,0,"a_day_4"},{0,0,1,"a_night"},{0,4,1,"a_night_4"},{1,0,0,"b"}};
    const EntRow nine[]={{0,0,0,"a_day"},{0,2,0,"a_day_2"},{0,9,0,"a_day_9"},{0,0,1,"a_night"},{1,0,0,"b"},{1,9,0,"b_9"}};
    const EntRow both[]={{0,0,0,"a_day"},{0,2,0,"a_day_2"},{0,4,0,"a_day_4"},{0,9,0,"a_day_9"},{0,0,1,"a_night"},{0,4,1,"a_night_4"},{1,0,0,"b"},{1,9,0,"b_9"}};
    unsigned char stock_bytes[8192]; n=ent_table(stock_bytes,stock,4);
    FxEntry entries[]={{ENT_DIR,"table_ent.bin",stock_bytes,n}};
    fx_build_entries(cpk,entries,1);
    rm_tree(side); assert(!mkdir(side,0755));
    put_mod(side,"stadiums/Anfield/Asset/model/bg/st004/#Win/st004.fpk","MODEL-FOUR");
    n=ent_table(t,four,6); put_bytes(side,"stadiums/Anfield/@demo.cpk/" ENT_DIR "/table_ent.bin",t,n);
    assert(sidest_configure(side)>=0); check_table(cpk,four,6);
    put_mod(side,"stadiums/Wembley/Asset/model/bg/st009/#Win/st009.fpk","MODEL-NINE");
    n=ent_table(t,nine,6); put_bytes(side,"stadiums/Wembley/@demo.cpk/" ENT_DIR "/table_ent.bin",t,n);
    assert(sidest_configure(side)>=0); check_table(cpk,both,8);
    /* the rows also go into the table of a mod of another kind */
    const EntRow mod[]={{0,0,0,"mod_day"},{1,0,0,"b"}};
    const EntRow mod_both[]={{0,0,0,"mod_day"},{0,4,0,"a_day_4"},{0,9,0,"a_day_9"},{0,4,1,"a_night_4"},{1,0,0,"b"},{1,9,0,"b_9"}};
    n=ent_table(t,mod,2); put_bytes(side,"other/Cutscenes/" ENT_DIR "/table_ent.bin",t,n);
    assert(sidest_configure(side)>=0); check_table(cpk,mod_both,6);
    rm_tree(side); assert(!mkdir(side,0755));
    /* a damaged table is left out, the other pack's still works */
    put_mod(side,"stadiums/Anfield/Asset/model/bg/st004/#Win/st004.fpk","MODEL-FOUR");
    n=ent_table(t,four,6); put_bytes(side,"stadiums/Anfield/@demo.cpk/" ENT_DIR "/table_ent.bin",t,n);
    put_mod(side,"stadiums/Wembley/Asset/model/bg/st009/#Win/st009.fpk","MODEL-NINE");
    put_bytes(side,"stadiums/Wembley/@demo.cpk/" ENT_DIR "/table_ent.bin",t,n-9);
    assert(sidest_configure(side)>=0); check_table(cpk,four,6);
}

/* The rows of a later game's stadium as it is: a stadium this game has too gets copies of that one's rows; another one
 * copies of the default rows it has a scene for, and st002's aerial opening when it has surroundings. Names of its
 * own take the place of the row's; the game's rows all stay. */
static void check_later(const char *moment,const char *from,const char *const *have,int n,const EntRow *stock,int rows,const EntRow *want,int wants) {
    static unsigned char t[8192], w[8192]; Pack p={.id=120,.home=(char *)"x"}; Pack *list[1]={&p}; Override o[8]; char key[8][160];
    snprintf(p.tag,sizeof(p.tag),"st120"); snprintf(p.from,sizeof(p.from),"%s",from); memset(o,0,sizeof(o));
    for (int i=0;i<n;++i) { snprintf(key[i],sizeof(key[i]),"@dt12_ps4.cpk/common/demo/fixdemo/%s/cut_data/%s",moment,have[i]); o[i].key=key[i]; }
    Override *os=overrides; Pack **ps=packs; const size_t on=override_total, pn=pack_total;
    overrides=o; override_total=(size_t)n; packs=list; pack_total=1;
    size_t len=0; unsigned char *out=later_rows(t,ent_table(t,stock,rows),moment,&len);
    overrides=os; override_total=on; packs=ps; pack_total=pn;
    if (!wants) { assert(!out); return; }
    const size_t wn=ent_table(w,want,wants); assert(out && len==wn && !memcmp(out,w,wn)); free(out);
}
/* The menu has room for 40 stadiums and writes a 41st over the first. */
static void test_menu_room(void) {
    static unsigned char rows[39*STADIUM_ROW]; for (int i=0;i<39;++i) rows[i*STADIUM_ROW+4]=(unsigned char)(i+1);
    Pack a={.id=50}, b={.id=51}; Pack *two[2]={&a,&b}; snprintf(a.name,sizeof(a.name),"First"); snprintf(b.name,sizeof(b.name),"Second");
    Pack **ps=packs; const size_t pn=pack_total; packs=two; pack_total=2;
    size_t len, out_len, n; int zipped; unsigned char *raw=wrap((const unsigned char *)"\0\1\1",rows,sizeof(rows),1,&len), *out=patch_stadium_table(raw,len,&out_len);
    packs=ps; pack_total=pn;
    unsigned char *got=out ? unwrap(out,out_len,&n,&zipped) : NULL; assert(got && n==40*STADIUM_ROW && got[39*STADIUM_ROW+4]==50);
    free(got); free(out); free(raw);
}
static void test_later_rows(void) {
    char moment[16];
    assert(scene_moment("common/demo/fixdemo/goal/table_goal.bin",moment) && !strcmp(moment,"goal"));
    assert(!scene_moment("common/demo/fixdemo/goal/table_ent.bin",moment) && !scene_moment("common/demo/fixdemo/goal/cut_data/a.fdc",moment));
    const EntRow stock[]={{0,0,0,"ent_009_st000_cam.fdc"},{0,2,0,"ent_009_st002_cam.fdc"},{0,0,1,"ent_obj_stadiumbg_st000_df.fdc"},{0,2,1,"ent_obj_stadiumbg_st002_df.fdc"},{1,2,0,"ent_007_passage03_obj_ucl.fdc"}};
    const char *const own[]={"ent_009_st120_cam.fdc","ent_obj_passage_st120.fdc"};
    const EntRow both[]={stock[0],stock[1],{0,120,0,"ent_009_st120_cam.fdc"},stock[2],stock[3],{0,120,1,"ent_obj_stadiumbg_st002_df.fdc"},stock[4],{1,120,0,"ent_obj_passage_st120.fdc"}};
    check_later("ent","st002",own,2,stock,5,both,8);
    const char *const other[]={"ent_009_st120_cam.fdc","ent_obj_stadiumbg_st120_df.fdc"}; /* st055, which this game lacks */
    const EntRow lone[]={stock[0],{0,120,0,"ent_009_st120_cam.fdc"},stock[1],stock[2],stock[3],{0,120,1,"ent_obj_stadiumbg_st120_df.fdc"},stock[4]};
    check_later("ent","st055",other,2,stock,5,lone,7);
    check_later("ent","st055",NULL,0,stock,5,NULL,0); /* nothing of its own: the defaults play without rows */
    /* a stadium this game has without an aerial opening, which the later game has: condition 0 only */
    const EntRow plain[]={{0,2,0,"ent_obj_stadiumbg_st002_nf.fdc"},{0,11,0,"ent_001_view_st011_cam.fdc"},{0,2,1,"ent_obj_stadiumbg_st002_df.fdc"},{0,11,1,"ent_001_view_st011_cam.fdc"}};
    const char *const night[]={"ent_obj_stadiumbg_st120_nf.fdc"};
    const EntRow flown[]={plain[0],{0,120,0,"ent_obj_stadiumbg_st120_nf.fdc"},plain[1],plain[2],plain[3],{0,120,1,"ent_001_view_st011_cam.fdc"}};
    check_later("ent","st011",night,1,plain,4,flown,6);
    /* its surroundings, but only st002 has the camera: that one would fly elsewhere */
    const EntRow alone[]={{0,2,0,"ent_016_wait_st002_cam_nf.fdc"},{0,11,0,"ent_001_view_st011_cam.fdc"}}; const char *const wait[]={"ent_obj_stadiumbg_st120_nf.fdc"};
    const EntRow kept[]={alone[0],alone[1],{0,120,0,"ent_001_view_st011_cam.fdc"}};
    check_later("ent","st011",wait,1,alone,2,kept,3);
    const EntRow goal[]={{0,0,0,"goal_ins_st029_home_A.fdc"},{0,0,1,"goal_ins_st029_tv.fdc"},{1,0,0,"goal_ins_st_Offset_A.fdc"}}; const char *const cams[]={"goal_st120_home_g4.fdc"};
    const EntRow goals[]={goal[0],{0,120,0,"goal_st120_home_g4.fdc"},goal[1],goal[2]};
    check_later("goal","st055",cams,1,goal,3,goals,4);
}

/* A scene with one StadiumModel entity of the given version. */
static void put_scene(const char *side,const char *pack,int version) {
    unsigned char d[64]={0}; char path[1024];
    memcpy(d+8+6,"ent",3); d[8+0x1a]=(unsigned char)version;
    memcpy(d+8+0x1c,"\xab\x42\xce\x37\x2d\x21",6);
    snprintf(path,sizeof path,"%s/%s/Asset/model/bg/st060/#Win/st060.fpkd",side,pack);
    make_dirs(path); write_file(path,d,sizeof d);
}
/* Packs for a later game are used themselves; a converted copy of an earlier version is not. */
static void test_later_pack(void) {
    char root[512],path[1100]; assert(make_root(root,sizeof root)==0);
    put_scene(root,"stadiums/Ground",3); put_scene(root,"_converted/Ground",2);
    sidest_configure(root);
    assert(pack_total==1 && packs[0]->id==37 && packs[0]->home && !strcmp(packs[0]->from,"st060") && strstr(packs[0]->home,"/stadiums/Ground"));
    /* a pack already for this game keeps its id */
    put_scene(root,"stadiums/Ground",2);
    sidest_configure(root);
    assert(pack_total==1 && packs[0]->id==60 && !packs[0]->home && strstr(packs[0]->files[0].host,"/stadiums/Ground/"));
    /* a folder inside the folder; with two of them it is not clear which is meant */
    put_scene(root,"stadiums/Deep/Deep v2",3); put_mod(root,"stadiums/Deep/readme.txt","x");
    snprintf(path,sizeof path,"%s/stadiums/Ground",root); rm_tree(path);
    sidest_configure(root);
    assert(pack_total==1 && !strcmp(packs[0]->name,"Deep") && strstr(packs[0]->home,"/Deep v2"));
    put_scene(root,"stadiums/Deep/Deep v3",3);
    sidest_configure(root); assert(pack_total==0);
    sidest_configure(""); rm_tree(root);
}
/* Sidest/_maps/stadiums.txt (written by the launcher): the team's row of Team.bin gets the pack's stadium id as its
 * home stadium (u16 at 16), in the game's table and in a mod's replacement of it alike. */
static void test_home_teams(const char *side,const char *game) {
    enum { ROW=1400 };
    static unsigned char rows[3*ROW];
    const unsigned team[3]={101,108,109}, home[3]={1,2,9};
    for (int i=0;i<3;++i) { put_le32(rows+i*ROW+8,team[i]); rows[i*ROW+16]=(unsigned char)home[i]; rows[i*ROW+18]=0x84; }
    size_t tl=0; unsigned char *table=wesys(rows,sizeof rows,&tl); assert(table);
    char cpk[700]; snprintf(cpk,sizeof(cpk),"%s/teams.cpk",game);
    const FxEntry entries[1]={{"common/etc/pesdb","Team.bin",table,tl}};
    fx_build_entries(cpk,entries,1);
    for (int with_mod=0;with_mod<2;++with_mod) {
        rm_tree(side); assert(!mkdir(side,0755));
        put_mod(side,"stadiums/Anfield/Asset/model/bg/st004/#Win/st004.fpk","MODEL-FOUR");
        put_mod(side,"_maps/stadiums.txt","# written by the launcher\nteam 101 = anfield\nteam 109 = Anfield\nteam 108 = Nobody\nteam x = Anfield\n");
        if (with_mod) {
            rows[ROW+20]=0x55; /* the mod's own change stays */
            size_t ml=0; unsigned char *mod=wesys(rows,sizeof rows,&ml); assert(mod);
            put_bytes(side,"teams/Names/common/etc/pesdb/Team.bin",mod,ml);
            free(mod);
        }
        assert(sidest_configure(side)>=0);
        int fd=open(cpk,O_RDONLY|O_BINARY); assert(fd>=0);
        SidestView *v=sidest_view_open(cpk,fd); assert(v);
        int64_t total=sidest_view_size(v);
        unsigned char *img=malloc((size_t)total); assert(img && sidest_view_pread(v,fd,img,(uint64_t)total,0)==total);
        uint64_t off,size; size_t n; int zipped;
        assert(cpk_find(img,"common/etc/pesdb","Team.bin",&off,&size));
        unsigned char *out=unwrap(img+off,(size_t)size,&n,&zipped); assert(out && n==sizeof rows);
        assert(out[16]==4 && out[17]==0 && out[18]==0x84);          /* 101 -> the pack's stadium */
        assert(out[ROW+16]==2);                                     /* its pack is not there: unchanged */
        assert(out[2*ROW+16]==4);
        assert(out[ROW+20]==(with_mod ? 0x55 : 0));
        free(out); free(img); sidest_view_free(v); close(fd);
    }
    sidest_configure(NULL);
    free(table);
    assert(!unlink(cpk));
}

/* A DXT1 texture of w x h whose table counts w*h/2 bytes per mip while the pictures run on in whole blocks; byte i of
 * the run is i*7>>3. Packed in pieces of `cut` bytes, every third one stored as it is, without the mark. */
#define ODD_BYTE(i) ((unsigned char)((i)*7>>3))
static size_t odd_texture(unsigned char *out,uint32_t w,uint32_t h,int mips,uint32_t cut,int fmt) {
    memset(out,0,0x40+16*(size_t)mips); memcpy(out,"FTEX",4);
    ftex_put16(out+8,(uint32_t)fmt); ftex_put16(out+10,w); ftex_put16(out+12,h); ftex_put16(out+14,1); out[16]=(unsigned char)mips; out[0x1c]=1;
    uint32_t at=0x40+16*(uint32_t)mips, run=0, piece=0;
    for (int m=0;m<mips;++m) {
        const uint32_t W=w>>m ? w>>m : 1, H=h>>m ? h>>m : 1, size=W*H*(fmt==2 ? 8 : 16)/16, rows=(size+cut-1)/cut;
        unsigned char *row=out+0x40+16*m; uint32_t pos=8*rows;
        for (uint32_t i=0;i<rows;++i,++piece) {
            const uint32_t n=i+1<rows ? cut : size-cut*i;
            unsigned char *plain=malloc(n); assert(plain);
            for (uint32_t k=0;k<n;++k) plain[k]=ODD_BYTE(run+k);
            uLongf got=compressBound(n);
            if (piece%3==2) { memcpy(out+at+pos,plain,n); got=n; }
            else assert(compress(out+at+pos,&got,plain,n)==Z_OK && got!=n);
            ftex_put16(out+at+8*i,(uint32_t)got); ftex_put16(out+at+8*i+2,n); ftex_put32(out+at+8*i+4,pos);
            pos+=(uint32_t)got; run+=n; free(plain);
        }
        ftex_put32(row,at); ftex_put32(row+4,size); ftex_put32(row+8,pos); row[12]=(unsigned char)m; ftex_put16(row+14,rows);
        at+=pos;
    }
    return at;
}
/* Every kept mip has whole blocks, and the bytes that belong there. Returns how many mips there are. */
static int check_mended(const unsigned char *d,size_t n) {
    uint32_t run=0;
    for (int m=0;m<d[16];++m) {
        const unsigned char *row=d+0x40+16*m; const uint32_t table=ftex_u32(row), rows=ftex_u16(row+14); uint32_t size=0;
        assert(ftex_u32(row+4)==ftex_mip_size(d,m) && row[12]==m && table+ftex_u32(row+8)<=n);
        for (uint32_t i=0;i<rows;++i) {
            const unsigned char *c=d+table+8*i; const uint32_t off=ftex_u32(c+4)&0x7fffffff;
            uint32_t part=ftex_u16(c+2); if (!part) part=0x10000;
            unsigned char *plain=malloc(part); uLongf got=part;
            assert(plain && table+off+ftex_u16(c)<=n);
            if (ftex_u32(c+4)>>31 || uncompress(plain,&got,d+table+off,ftex_u16(c))!=Z_OK) memcpy(plain,d+table+off,part);
            for (uint32_t k=0;k<part;++k) assert(plain[k]==ODD_BYTE(run+k) || !plain[k]);
            assert(plain[0]==ODD_BYTE(run) || (m==d[16]-1 && i && i==rows-1)); /* only the end may be filled with 0 */
            free(plain); run+=part; size+=part;
        }
        assert(size==ftex_u32(row+4));
    }
    return d[16];
}
static void test_odd_textures(void) {
    unsigned char *d=malloc(4<<20); assert(d);
    size_t len=0, n=odd_texture(d,530,530,10,16384,2);
    assert(ftex_is_short(d,n));
    unsigned char *made=ftex_mend(d,n,&len); assert(made && check_mended(made,len)==3); /* of the fourth too much is missing */
    assert(!ftex_is_short(made,len)); free(made);
    assert(!ftex_mend(d,n/2,&len));                        /* a file cut in half */
    n=odd_texture(d,96,256,9,1000,4); made=ftex_mend(d,n,&len); assert(made && check_mended(made,len)==5); free(made); /* one byte of the fifth is missing */
    n=odd_texture(d,1022,512,1,16384,2); made=ftex_mend(d,n,&len); assert(made && check_mended(made,len)==1); free(made); /* the end of the only one is missing */
    n=odd_texture(d,256,128,8,16384,4); assert(!ftex_is_short(d,n));  /* powers of 2: as it is */
    n=odd_texture(d,1920,1080,1,16384,4); assert(!ftex_is_short(d,n)); /* whole blocks already */
    free(d);
}
int main(void) {
    test_odd_textures();
    (void)fx_build_archive;
    test_later_pack();
    char root[512];
    assert(make_root(root,sizeof root)==0);
    char side[600],game[600],cpk[700];
    snprintf(side,sizeof(side),"%s/Sidest",root); snprintf(game,sizeof(game),"%s/game",root);
    snprintf(cpk,sizeof(cpk),"%s/stad.cpk",game);
    assert(!mkdir(side,0755) && !mkdir(game,0755));

    /* Stadium.bin with ids 1 and 6, the list, one stadium archive, collision data, a thumbnail. */
    unsigned char rows[2*STADIUM_ROW]={0};
    rows[4]=1; memcpy(rows+0x81,"First",5);
    rows[STADIUM_ROW+4]=6; memcpy(rows+STADIUM_ROW+0x81,"Sixth",5);
    size_t tl=0; unsigned char *table=wesys(rows,sizeof rows,&tl); assert(table);
    unsigned char list[12]; put_le32(list,2); put_le32(list+4,1); put_le32(list+8,6);
    /* menu order: mode 0 has ids 1 and 6 (positions 1, 2), mode 1 has id 6 (position 1), then 4 unused slots */
    uint32_t ord[14]={1u<<16|1,1, 6u<<16|2,2, 6u<<16|3,0x81, 4,0, 5,0, 6,0, 7,0};
    uint32_t conf[6]={1u<<16|1,0x102, 2u<<16|6,0x202, 3u<<16,0};
    unsigned char ordb[56],confb[24];
    for (int i=0;i<14;++i) put_le32(ordb+4*i,ord[i]);
    for (int i=0;i<6;++i) put_le32(confb+4*i,conf[i]);
    size_t ol=0,cl=0; unsigned char *orders=wesys(ordb,56,&ol), *confs=wesys(confb,24,&cl); assert(orders && confs);
    FxEntry entries[]={   /* in the game's order: whole path, upper-cased */
        {"Asset/model/bg/common","common.cpk","COMMON",6},
        {"Asset/model/bg","st001.cpk","ST001",5},
        {"common/etc","data_st_list.bin",list,sizeof list},
        {"common/etc/pesdb","Stadium.bin",table,tl},
        {"common/etc/pesdb","StadiumOrder.bin",orders,ol},
        {"common/etc/pesdb","StadiumOrderInConfederation.bin",confs,cl},
        {"common/render/model/bg/hit/stadium/st001","hit_stand.geom","HITDATA1",8},
        {"common/render/thumbnail/stadium","st004.dds","OLDTHUMB",8},
    };
    fx_build_entries(cpk,entries,8);
    free(table); free(orders); free(confs);

    /* The pack, as a Sider stadium folder looks. */
    put_mod(side,"stadiums/Anfield/Asset/model/bg/st004/#Win/st004.fpk","MODEL-FOUR");
    put_mod(side,"stadiums/Anfield/Asset/model/bg/st004/sourceimages/#windx11/a.ftex","TEXTURE");
    /* '_' against a letter: the order where a byte-wise sort and the game's differ */
    put_mod(side,"stadiums/Anfield/Asset/model/bg/st004/sourceimages/#windx11/st004_a.ftex","UNDERSCORE");
    put_mod(side,"stadiums/Anfield/Asset/model/bg/st004/sourceimages/#windx11/st004df_LUT.ftex","LETTERS");
    unsigned char *odd=malloc(1<<20); assert(odd);
    put_bytes(side,"stadiums/Anfield/Asset/model/bg/st004/sourceimages/#windx11/odd.ftex",odd,odd_texture(odd,530,530,10,16384,2));
    free(odd);
    put_mod(side,"stadiums/Anfield/Asset/model/bg/common/pitch/shared.ftex","shared: not used");
    put_mod(side,"stadiums/Anfield/Asset/model/bg/common/ad/#Win/ad_st004_normal.fpk","ADBOARD");
    put_mod(side,"stadiums/Anfield/Asset/model/bg/st009/sourceimages/crowd_st004.ftex","CROWD");
    put_mod(side,"stadiums/Anfield/Asset/model/bg/st000/sourceimages/x.ftex","another stadium's textures: not used");
    put_mod(side,"stadiums/Anfield/AddOn/addon_config.ini","1 = Cutscene");
    put_mod(side,"stadiums/Anfield/common/demo/fixdemo/ent_st000_cam.fdc","generic cutscene: not used");
    put_mod(side,"stadiums/Anfield/common/render/thumbnail/stadium/st004.dds","NEWTHUMB");
    put_mod(side,"stadiums/Anfield/common/bg/model/bg/tv/st004/tv_condition.xml","TVCOND");
    put_mod(side,"stadiums/Anfield/common/bg/model/bg/draw_parameter/st004/draw_parameter_df.xml","DRAWDF");
    put_mod(side,"stadiums/Anfield/common/bg/model/bg/draw_parameter/bill_default/draw_parameter_df.xml","shared: not used");
    /* files added to one archive: in the game's order among themselves too, or it finds only some */
    put_mod(side,"stadiums/Anfield/@stad.cpk/common/demo/ent_st004_obj.fdc","OBJ");
    put_mod(side,"stadiums/Anfield/@stad.cpk/common/demo/ent_st004p2_cam.fdc","CAM");
    assert(sidest_configure(side)==3);  /* the thumbnail and the two above are ordinary overrides */
    assert(pack_total==1 && packs[0]->id==4 && packs[0]->count==10 && packs[0]->mended==1 && packs[0]->ignored==5);

    int fd=open(cpk,O_RDONLY|O_BINARY); assert(fd>=0);
    SidestView *v=sidest_view_open(cpk,fd); assert(v);
    int64_t total=sidest_view_size(v);
    assert(sidest_archive_size(cpk,0x3800)==total);
    unsigned char *img=malloc((size_t)total); assert(img);
    assert(sidest_view_pread(v,fd,img,(uint64_t)total,0)==total);
    uint64_t off,size;

    /* Stadium.bin: id 4 between 1 and 6, named after the folder. */
    assert(cpk_find(img,"common/etc/pesdb","Stadium.bin",&off,&size));
    size_t n; int zipped;
    unsigned char *st=unwrap(img+off,(size_t)size,&n,&zipped);
    assert(st && zipped && n==3*STADIUM_ROW);
    assert(st[4]==1 && st[STADIUM_ROW+4]==4 && st[2*STADIUM_ROW+4]==6);
    assert(!strcmp((char *)st+STADIUM_ROW+0x81,"Anfield") && !strcmp((char *)st+STADIUM_ROW+8,"Anfield") && !strcmp((char *)st+STADIUM_ROW+250,"ANFIELD"));
    free(st);

    /* The list: 1, 4, 6. */
    assert(cpk_find(img,"common/etc","data_st_list.bin",&off,&size) && size==16);
    assert(le32(img+off)==3 && le32(img+off+4)==1 && le32(img+off+8)==4 && le32(img+off+12)==6);

    /* Menu slots: the first unused slot of each order table. */
    assert(cpk_find(img,"common/etc/pesdb","StadiumOrder.bin",&off,&size));
    st=unwrap(img+off,(size_t)size,&n,&zipped); assert(st && n==56);
    /* one entry per mode, after that mode's last position */
    assert(le32(st+24)==(4u<<16|4) && le32(st+28)==3);
    assert(le32(st+32)==(4u<<16|5) && le32(st+36)==(0x80|2));
    assert(le32(st+40)==(4u<<16|6) && le32(st+44)==0x101);
    assert(le32(st+48)==(4u<<16|7) && le32(st+52)==0x181);
    assert(le32(st)==(1u<<16|1) && le32(st+20)==0x81);
    free(st);
    assert(cpk_find(img,"common/etc/pesdb","StadiumOrderInConfederation.bin",&off,&size));
    st=unwrap(img+off,(size_t)size,&n,&zipped); assert(st && n==24);
    assert(le32(st+16)==(3u<<16|4) && le32(st+20)==0x302);
    free(st);

    /* Thumbnail replaced; borrowed collision data added next to the other stadium's. */
    assert(cpk_find(img,"common/render/thumbnail/stadium","st004.dds",&off,&size) && size==8 && !memcmp(img+off,"NEWTHUMB",8));
    assert(cpk_find(img,"common/render/model/bg/hit/stadium/st004","hit_stand.geom",&off,&size) && size==8 && !memcmp(img+off,"HITDATA1",8));

    /* The generated stadium archive, a complete CPK in its own right. */
    assert(cpk_find(img,"Asset/model/bg","st004.cpk",&off,&size) && (int64_t)size==packs[0]->total);
    assert(toc_sorted(img));   /* the added stadium archive goes after Asset/model/bg/common/... */
    const unsigned char *nested=img+off;
    uint64_t noff,nsize;
    assert(cpk_find(nested,"Asset/model/bg/st004/#Win","st004.fpk",&noff,&nsize) && nsize==10 && !memcmp(nested+noff,"MODEL-FOUR",10));
    assert(cpk_find(nested,"Asset/model/bg/st004/sourceimages/#windx11","a.ftex",&noff,&nsize) && nsize==7 && !memcmp(nested+noff,"TEXTURE",7));
    assert(noff%0x800==0);
    assert(toc_sorted(nested));
    assert(cpk_find(nested,"Asset/model/bg/st004/sourceimages/#windx11","st004df_LUT.ftex",&noff,&nsize) && nsize==7 && !memcmp(nested+noff,"LETTERS",7));
    assert(cpk_find(nested,"Asset/model/bg/st004/sourceimages/#windx11","odd.ftex",&noff,&nsize) && check_mended(nested+noff,nsize)==3);
    unsigned char mid[100]; assert(sidest_view_pread(v,fd,mid,100,(int64_t)(off+noff)+70001)==100 && !memcmp(mid,nested+noff+70001,100));
    /* The stadium's files elsewhere under Asset/model/bg keep their path; ad boards also go where this game looks. */
    assert(cpk_find(nested,"Asset/model/bg/common/ad/#Win","ad_st004_normal.fpk",&noff,&nsize) && nsize==7 && !memcmp(nested+noff,"ADBOARD",7));
    assert(cpk_find(nested,"Asset/model/bg/st004/ad/#Win","ad_st004_normal.fpk",&noff,&nsize) && nsize==7 && !memcmp(nested+noff,"ADBOARD",7));
    assert(cpk_find(nested,"Asset/model/bg/st009/sourceimages","crowd_st004.ftex",&noff,&nsize) && nsize==5 && !memcmp(nested+noff,"CROWD",5));
    /* The stadium's TV and brightness settings (this game keeps them in Asset/model/bg/common.cpk). */
    assert(cpk_find(nested,"common/bg/model/bg/tv/st004","tv_condition.xml",&noff,&nsize) && nsize==6 && !memcmp(nested+noff,"TVCOND",6));
    assert(cpk_find(nested,"common/bg/model/bg/draw_parameter/st004","draw_parameter_df.xml",&noff,&nsize) && nsize==6 && !memcmp(nested+noff,"DRAWDF",6));
    assert(!cpk_find(img,"common/bg/model/bg/tv/st004","tv_condition.xml",&off,&size));
    assert(!cpk_find(nested,"common/bg/model/bg/draw_parameter/bill_default","draw_parameter_df.xml",&noff,&nsize));
    /* Shared and AddOn files are not in any table. */
    assert(!cpk_find(img,"Asset/model/bg/common/pitch","shared.ftex",&off,&size));
    assert(!cpk_find(nested,"Asset/model/bg/common/pitch","shared.ftex",&noff,&nsize));
    /* The original entries are still there. */
    assert(cpk_find(img,"Asset/model/bg","st001.cpk",&off,&size) && size==5 && !memcmp(img+off,"ST001",5));

    /* Chunked reads across the generated archive give the same bytes. */
    unsigned char *piece=malloc((size_t)total); assert(piece);
    for (int64_t o=0;o<total;) { int64_t want=total-o<777 ? total-o : 777; assert(sidest_view_pread(v,fd,piece+o,(uint64_t)want,o)==want); o+=want; }
    assert(!memcmp(piece,img,(size_t)total));
    free(piece); free(img);
    sidest_view_free(v); close(fd);

    /* A pack whose model folder is empty is not used. */
    rm_tree(side); assert(!mkdir(side,0755));
    char empty[800]; snprintf(empty,sizeof(empty),"%s/stadiums/Empty/Asset/model/bg/st009/#Win",side); make_dirs(empty); mkdir(empty,0755);
    put_mod(side,"stadiums/Empty/common/render/thumbnail/stadium/st009.dds","not used either");
    assert(sidest_configure(side)==0 && pack_total==0);

    /* A stadium folder in another game's layout (no Asset/model/bg/stNNN/#Win) changes nothing,
     * not even the shared files it carries. */
    rm_tree(side); assert(!mkdir(side,0755));
    put_mod(side,"stadiums/Old Layout/common/bg/model/bg/stadium/st250/st_df.mtl","old format");
    put_mod(side,"stadiums/Old Layout/common/demo/fixdemo/ent/cut_data/ent_audi_middleidle.fdc","shared cutscene");
    assert(sidest_configure(side)==0 && pack_total==0);
    /* the same files outside "stadiums" are still ordinary overrides */
    put_mod(side,"other/Cutscenes/common/demo/fixdemo/ent/cut_data/ent_audi_middleidle.fdc","shared cutscene");
    assert(sidest_configure(side)==1);

    test_home_teams(side,game);
    test_later_rows(); test_menu_room(); test_walk_out_tables(side,game);

    sidest_configure(NULL);
    rm_tree(root);
    printf("Sidest stadium packs: generated archive, Stadium.bin row, list id, collision data, thumbnail, walk-out rows PASS\n");
    return 0;
}
