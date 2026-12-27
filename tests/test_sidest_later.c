// SPDX-License-Identifier: GPL-2.0-or-later
/* Stadiums of later games translated while they load (src/sidest_later.h): the hashes, the pictures and what happens
 * to the pack. Made-up data only. The whole translation is compared with scripts/fl_stadium.py on real stadiums by
 * hand, see docs/modding/stadiums-native.md. */
#ifdef _WIN32
#include "../src/win32_compat.c"
#endif
#include "../src/runtime_sidest.c"
#include "sidest_fixture.h"

static Span text_of(const char *s) { return (Span){(uint8_t *)s,strlen(s)}; }
static void test_hashes(void) {
    uint8_t d[16]; static const uint8_t none[16]={0xd4,0x1d,0x8c,0xd9,0x8f,0x00,0xb2,0x04,0xe9,0x80,0x09,0x98,0xec,0xf8,0x42,0x7e},
        abc[16]={0x90,0x01,0x50,0x98,0x3c,0xd2,0x4f,0xb0,0xd6,0x96,0x3f,0x7d,0x28,0xe1,0x7f,0x72};
    md5("",0,d); assert(!memcmp(d,none,16)); md5("abc",3,d); assert(!memcmp(d,abc,16));
    /* as scripts/fl_stadium.py has it, which was checked against the game's scenes */
    assert(code("/Assets/pes16/model/bg/st065/staff/st065_st2018_cam00.fox2")==0xa21456d2b303u);
    assert(code("/Assets/pes16/model/bg/st065/staff/st065_st2018_steward_sit.fox2")==0x6f7f3b7e6e37u);
}
/* a package with one file: renaming it keeps the name, the text and the checksum in step */
static void test_package(void) {
    PkList l={0}; Pk k={0}; PkFile f={lt_text("/Assets/st002/a.txt"),span_copy(text_of("see st002"))}; k.f=&f; k.n=1; memcpy(k.head,"foxfpk",6);
    Pk *r=pk_add(&l,"x.fpk",pk_write(&k));
    assert(pk_rename(r,"st002","st120")==2 && !strcmp(r->f[0].name,"/Assets/st120/a.txt") && same(r->f[0].d,"see st120"));
    const Span w=pk_write(r); uint8_t sum[16]; md5("/Assets/st120/a.txt",19,sum);
    assert(!memcmp(w.p+0x30+0x20,sum,16) && w.n%16==0 && ftex_u32(w.p+0x24)==1);
}
static Span texture_head(void) { Span h={lt_get(0x40),0x40}; memcpy(h.p,"FTEX",4); return h; }
static void test_pitch_pictures(void) {
    /* 8 x 4, two DXT5 blocks of one colour each: alpha 255 is a line, green wear, blue the field */
    uint8_t b[32]={0}; b[0]=b[1]=255; ftex_put16(b+8,31); ftex_put16(b+10,31); b[16]=b[17]=0; ftex_put16(b+24,63<<5); ftex_put16(b+26,63<<5);
    Span mip={b,32}; const Span d=tex_write(texture_head(),4,8,4,&mip,1);
    const Span back=tex_level(d,0); assert(back.n==32 && !memcmp(back.p,b,32));
    const Span wide=pitch_picture(d,texture_head(),0); assert(wide.p && r16(wide,8)==2 && r16(wide,10)==8);
    uint8_t px[16][4]; const Span o=tex_level(wide,0); assert(o.n==16);
    block_read(o.p,2,px); assert(px[0][0]==255 && !px[0][1] && px[0][2]==255);
    block_read(o.p+8,2,px); assert(!px[5][0] && px[5][1]>155 && px[5][1]<175 && !px[5][2]);
    const Span mow=pitch_picture(d,texture_head(),1); block_read(tex_level(mow,0).p+8,2,px);
    assert(px[0][1]<90 && r8(mow,16)==1); /* one direction runs the other way: 255 is dark here */
    assert(!pitch_picture(tex_write(texture_head(),9,8,4,&mip,1),texture_head(),0).p);
}
static uint32_t half_of(double v) { int e; const double m=frexp(v,&e); return v<=0 ? 0 : (uint32_t)((e+14)<<10|(int)((2*m-1)*1024+0.5)); }
static void test_colour_tables(void) {
    /* a table that is a tone curve and nothing else changes nothing here; `red` more red changes the red only */
    uint8_t ones[16384]={0}; Span one={ones,16384}; const Span like=({ Span s=tex_write(texture_head(),0,16,16,&one,1); ftex_put16(s.p+14,16); s; });
    for (int red=0;red<2;++red) {
        Span t={lt_get(8*33*33*33),8*33*33*33};
        for (int b=0;b<33;++b) for (int g=0;g<33;++g) for (int r=0;r<33;++r) {
            const double c[3]={sqrt(r/32.0)*0.8,sqrt(g/32.0)*0.8,sqrt(b/32.0)*0.8}; uint8_t *p=t.p+8*(r+33*g+1089*b);
            ftex_put16(p,half_of(red && r!=g ? c[0]*0.5 : c[0])); ftex_put16(p+2,half_of(c[1])); ftex_put16(p+4,half_of(c[2])); ftex_put16(p+6,0x3c00);
        }
        Span d=tex_write(texture_head(),12,33,33,&t,1); ftex_put16(d.p+14,33);
        const Span out=tex_level(colour_table(d,like),0); assert(out.n==16384);
        for (int i=0;i<4096;++i) {
            const int r=i&15, g=i>>4&15, b=i>>8, got[3]={out.p[4*i+2],out.p[4*i+1],out.p[4*i]};
            if (red) { if (r==15 && !g) assert(got[0]>120 && got[0]<136); }
            else assert(abs(got[0]-17*r)<=2 && abs(got[1]-17*g)<=2 && abs(got[2]-17*b)<=2);
        }
    }
    assert(!colour_table(like,like).p);
}
/* ---- scenes (src/sidest_later_scenes.h) ---- */
static Span counting(size_t n) { Span s={lt_get(n+1),n}; for (size_t i=0;i<n;++i) s.p[i]=(uint8_t)(i*7+i/256+1); return s; }
static int refuses(uint32_t kind,size_t n) {
    jmp_buf *was=lt.out, out; volatile int no=0; lt.out=&out;
    if (!setjmp(out)) track_older(kind,counting(n)); else no=1;
    lt.out=was; return no;
}
static void test_tracks(void) {
    static const struct { uint32_t kind; size_t there, here; } size[]={{0,64,48},{0,60,48},{0,56,48},{1,156,164},{2,92,96},{3,188,188},{4,364,368},{5,444,444},{5,440,444},{6,284,284},{7,324,324}};
    for (size_t i=0;i<sizeof(size)/sizeof(*size);++i) assert(track_older(size[i].kind,counting(size[i].there)).n==size[i].here);
    assert(refuses(6,280) && refuses(9,64) && refuses(4,368));
    /* a camera: which numbers move where, checked against the scenes both games have */
    const Span q=counting(284), c=track_older(TRACK_CAMERA,q);
    assert(r32(c,8)==r16(q,10) && !memcmp(c.p+12,q.p+12,152) && c.p[164]==q.p[165] && !c.p[165] && c.p[166]==q.p[168] && !c.p[167]);
    assert(!memcmp(c.p+174,q.p+176,6) && !memcmp(c.p+180,q.p+184,64) && !memcmp(c.p+244,q.p+252,4) && !memcmp(c.p+272,q.p+256,4) && !r32(c,264));
    /* a thing's package goes by its .xml here */
    Span t=counting(444); memset(t.p+32,0,128); memcpy(t.p+32,"cpk_dat/a/b.fpk",15);
    const Span x=track_older(TRACK_THING,t); assert(!strcmp((char *)x.p+36,"cpk_dat/a/b.xml") && x.p[429]==t.p[428] && !x.p[428]);
    /* the switches of a picture are single bits there */
    Span p={lt_get(156),156}; p.p[143]=1; p.p[0]=10; memcpy(p.p+2,"cpk_dat/a.xml",13); const Span o=track_older(TRACK_PICTURE,p); assert(o.p[132+19]==1 && !o.p[132+18] && r32(o,0)==10 && !strcmp((char *)o.p+4,"cpk_dat/a.xml"));
    Span fade={lt_get(64),64}; fade.p[0]=PEOPLE_GROUP; assert(group_track(&(Track){0,fade}) && !group_track(&(Track){3,fade}));
}
static void test_scene_files(void) {
    const Track t[3]={{0,counting(48)},{6,counting(284)},{5,counting(444)}}; const Part p[2]={{"a.fdc",tracks_write(t,3)},{"b.seq",text_of("event")}};
    const Span file=parts_write(p,2); size_t n, m; const Part *got=parts_read(file,&n);
    assert(n==2 && !strcmp(got[1].name,"b.seq") && same(got[1].d,"event") && got[0].d.n%4==0);
    const Track *back=tracks_read(got[0].d,&m); assert(m==3);
    for (int i=0;i<3;++i) assert(back[i].kind==t[i].kind && back[i].d.n==t[i].d.n && !memcmp(back[i].d.p,t[i].d.p,t[i].d.n));
}
/* A body's motion: the arms get a rotation that stands still, the legs lose their position. */
/* a scene without an end gets this game's; one that has it stays */
static void test_scene_end(void) {
    Track own[3]={{TRACK_FADE,counting(48)},{TRACK_PICTURE,counting(164)},{TRACK_CAMERA,counting(284)}}; own[1].d=span_copy(own[1].d); memset(own[1].d.p,0,8);
    const Part file={"cpk_dat/own.fdc",tracks_write(own,3)}; const Span fdc=parts_write(&file,1);
    Track t[5]={{3,counting(188)},{TRACK_CAMERA,counting(284)}}; size_t n=2;
    scene_end(t,&n,fdc); assert(n==4 && t[0].kind==TRACK_FADE && t[0].d.n==48 && t[1].kind==TRACK_PICTURE && t[2].kind==3 && t[3].kind==TRACK_CAMERA);
    scene_end(t,&n,fdc); assert(n==4);
    own[1].d.p[4]='x'; const Part lit={"cpk_dat/own.fdc",tracks_write(own,3)}; n=1; t[0]=(Track){TRACK_CAMERA,counting(284)};
    scene_end(t,&n,parts_write(&lit,1)); assert(n==2 && t[0].kind==TRACK_FADE && t[1].kind==TRACK_CAMERA); /* another place's light stays out */
}
/* one material: its shader variant, with or without a metalness picture, and its preset */
static Span model_of(const char *variant,int metalness,float preset) {
    static const uint16_t kinds[4]={4,7,8,12}; const uint32_t counts[4]={1,2,1,4}, at_block[4]={0,16,32,48};
    const char *names[4]={variant,metalness ? "MetalnessMap_Tex_LIN" : "Base_Tex_SRGB","MatParamIndex_0","family"};
    Span m={lt_get(0x200),0x200}; memset(m.p,0,m.n); memcpy(m.p,"FMDL",4);
    w32(m,0x20,4); w32(m,0x24,2); w32(m,0x28,0x80); w32(m,0x2c,0x80); w32(m,0x30,0x100); w32(m,0x34,0x100);
    for (int i=0;i<4;++i) { w16(m,0x40+8*i,kinds[i]); w16(m,0x42+8*i,counts[i]); w32(m,0x44+8*i,at_block[i]); }
    w32(m,0x60,0); w32(m,0x64,0); w32(m,0x68,16); w32(m,0x6c,3); w32(m,0x70,16); w32(m,0x74,0xf0);
    w16(m,0x84,0); m.p[0x86]=1; m.p[0x87]=1; w16(m,0x88,0); w16(m,0x8a,1);
    w16(m,0x90,1); w16(m,0x94,2); w16(m,0xa0,3); w16(m,0xa2,0);
    uint32_t text=0; for (int i=0;i<4;++i) { const uint32_t n=(uint32_t)strlen(names[i]); w16(m,0xb0+8*i,3); w16(m,0xb2+8*i,n); w32(m,0xb4+8*i,text); memcpy(m.p+0x110+text,names[i],n); text+=n+1; }
    wf(m,0x100,preset);
    return m;
}
static void test_metal(void) {
    assert(rf(fm_metal(model_of("fox3DDF_GGX_LNM",1,2)),0x100)==GGX_PRESET && rf(fm_metal(model_of("fox3DDF_GGX",1,4)),0x100)==GGX_PRESET);
    assert(rf(fm_metal(model_of("fox3DDF_GGX",1,48)),0x100)==GGX_PRESET && rf(fm_metal(model_of("fox3DDF_GGX_NC_LNM",1,256)),0x100)==GGX_PRESET && rf(fm_metal(model_of("fox3DDF_GGX",1,255)),0x100)==255);
    assert(rf(fm_metal(model_of("fox3DDF_GGX",1,47)),0x100)==47 && rf(fm_metal(model_of("fox3DDF_Blin_LNM",1,4)),0x100)==4 && rf(fm_metal(model_of("fox3DDF_GGX",0,2)),0x100)==2);
}
/* a camera without a path flies the one of the shot it names; one that names none, or a shot that is not there, stays */
static Track shot(uint32_t number,uint32_t other,const char *path) {
    Span d={lt_get(284),284}; memset(d.p,(int)number,d.n); w32(d,0,number); w16(d,8,other); memset(d.p+12,0,128); memcpy(d.p+12,path,strlen(path)); return (Track){TRACK_CAMERA,d};
}
static void test_camera_paths(void) {
    Track t[5]={shot(110,10,""),shot(10,0xffff,"cpk_dat/a.canm"),shot(120,99,""),shot(130,0xffff,""),{0,counting(48)}}, was[5]; memcpy(was,t,sizeof(t));
    camera_paths(t,5);
    assert(!memcmp(t[0].d.p+12,t[1].d.p+12,152) && !memcmp(t[0].d.p,was[0].d.p,12) && !memcmp(t[0].d.p+164,was[0].d.p+164,120) && !was[0].d.p[12]);
    for (int i=1;i<5;++i) assert(t[i].d.p==was[i].d.p);
}
/* a model with one material, pictures by slot and values by name, and one mesh; `fx_pane`: with a pane of glass too */
static int fx_pane;
typedef struct { const char *slot, *file; } FxShown;
typedef struct { const char *name; float v; } FxLevel;
static Span fx_model(const char *variant,const char *folder,const FxShown *p,uint32_t np,const FxLevel *v,uint32_t nv) {
    Names nm={0}; Grow mats={0}, shown={0}, links={0}, pairs={0}, values={0}, out={0}, tail={0}, mesh={0};
    name_index(&nm,""); g16(&pairs,name_index(&nm,"family")); g16(&pairs,name_index(&nm,variant));
    for (uint32_t i=0;i<np;++i) { g16(&shown,name_index(&nm,p[i].file)); g16(&shown,name_index(&nm,folder)); g16(&links,name_index(&nm,p[i].slot)); g16(&links,i); }
    for (uint32_t i=0;i<nv;++i) { const float row[4]={v[i].v,0,0,0}; g16(&links,name_index(&nm,v[i].name)); g16(&links,i); gput(&values,row,16); }
    g16(&mats,0); g16(&mats,0); g16(&mats,0); g16(&mats,np|nv<<8); g16(&mats,0); g16(&mats,np); g32(&mats,0);
    if (fx_pane) { g16(&pairs,name_index(&nm,"family")); g16(&pairs,name_index(&nm,glass_later[0])); memset(grow(&mats,16),0,16); ftex_put16(mats.p+20,1); }
    for (int i=0;i<1+fx_pane;++i) { const size_t o=mesh.n; memset(grow(&mesh,0x30),0,0x30); ftex_put32(mesh.p+o,i ? 0x410 : 0x20); ftex_put16(mesh.p+o+4,(uint32_t)i); }
    const Grow *block[6]={&mesh,&mats,&shown,&links,&pairs,&nm.rec}; static const uint32_t kind[6]={3,4,6,7,8,12}, size[6]={0x30,16,4,4,4,8};
    memset(grow(&out,0xa0),0,0xa0); memcpy(out.p,"FMDL",4); Span o={out.p,out.n}; w32(o,0x20,6); w32(o,0x24,3); w32(o,0x28,0xa0);
    for (int i=0;i<6;++i) { o.p=out.p; o.n=out.n; w16(o,0x40+8*i,kind[i]); w16(o,0x42+8*i,(uint32_t)(block[i]->n/size[i])); w32(o,0x44+8*i,(uint32_t)out.n-0xa0); gput(&out,block[i]->p,block[i]->n); gpad(&out); }
    const uint8_t points[32]={17,17}; const Span part[3]={{values.p,values.n},{(uint8_t *)points,32},{nm.text.p,nm.text.n}}; static const uint32_t id[3]={0,2,3};
    o.p=out.p; o.n=out.n; w32(o,0x2c,(uint32_t)out.n-0xa0); w32(o,0x30,(uint32_t)out.n);
    for (int i=0;i<3;++i) { w32(o,0x70+12*i,id[i]); w32(o,0x74+12*i,(uint32_t)tail.n); w32(o,0x78+12*i,(uint32_t)part[i].n); gput(&tail,part[i].p,part[i].n); if (i<2) gpad(&tail); }
    w32(o,0x34,(uint32_t)tail.n); gput(&out,tail.p,tail.n); return (Span){out.p,out.n};
}
static Span shown_as(Span m) { const Fm f=fm_read(m); return fm_name(&f,r16(m,f.b[8].at+4*(uint64_t)r16(m,f.b[4].at+4)+2)); }
static Span picture_in(Span m,const char *slot) { /* the file a slot shows */
    const Fm f=fm_read(m); const uint64_t e=f.b[4].at+4;
    for (uint32_t k=0;k<r8(m,e+2);++k) { const uint64_t o=f.b[7].at+4*(uint64_t)(r16(m,e+4)+k); if (same(fm_name(&f,r16(m,o)),slot)) return fm_name(&f,r16(m,f.b[6].at+4*(uint64_t)r16(m,o+2))); }
    return (Span){NULL,0};
}
static double value_in(Span m,const char *name) {
    const Fm f=fm_read(m); const uint64_t e=f.b[4].at+4;
    for (uint32_t k=0;k<r8(m,e+3);++k) { const uint64_t o=f.b[7].at+4*(uint64_t)(r16(m,e+6)+k); if (same(fm_name(&f,r16(m,o)),name)) return rf(m,(uint64_t)f.s1+f.s[0].off+16*(uint64_t)r16(m,o+2)); }
    return -1;
}
static const uint8_t *points_of(Span m) { const Fm f=fm_read(m); return at(m,(uint64_t)f.s1+f.s[2].off,32); }
static uint32_t mesh_flags(Span m,uint32_t i) { const Fm f=fm_read(m); return r32(m,f.b[3].at+0x30*(uint64_t)i); }
static uint32_t mesh_shows(Span m,uint32_t i) { const Fm f=fm_read(m); return r16(m,f.b[3].at+0x30*(uint64_t)i+4); }
/* a glowing picture is shown as it is, not darkened first */
static void test_glow(void) {
    static const FxShown p[2]={{"Base_Tex_SRGB","wall.tga"},{"EmissiveMap_Tex_LIN","lamps.tga"}}; static const FxLevel v[2]={{"MatParamIndex_0",47},{"EmissiveIntensity",300}};
    const Span m=fm_glow(fx_model("fox3DDF_GGX_Emissive","/Assets/t/",p,2,v,2));
    assert(same(shown_as(m),"fox3DFW_Constant") && same(picture_in(m,"Mask_Tex_LIN"),"lamps.tga") && value_in(m,"SelfColorIntensity")==160 && value_in(m,"SelfColor")==1 && points_of(m)[0]==17);
    assert(fm_glow(m).p==m.p); assert(mesh_flags(m,0)==0x430); /* among the solid ones nothing glows here */
    static const FxLevel dim[2]={{"MatParamIndex_0",47},{"EmissiveIntensity",90}}; assert(value_in(fm_glow(fx_model("fox3DDF_GGX_Emissive","/Assets/t/",p,2,dim,2)),"SelfColorIntensity")==90); /* a weak one stays */
    const Span plain=fx_model("fox3DDF_GGX","/Assets/t/",p,1,v,1); assert(mesh_flags(fm_glow(plain),0)==0x20);
}
/* a scene of entities with properties of one value each */
typedef struct { const char *name; int kind; uint64_t v[2]; } FxProp;
static uint64_t bits(float a) { uint32_t u; memcpy(&u,&a,4); return u; }
static void fx_ent(Grow *g,const char *cls,uint64_t addr,const FxProp *p,uint32_t n) {
    const size_t from=g->n; memset(grow(g,0x40+48*(size_t)n),0,0x40+48*(size_t)n); const Span e={g->p+from,0x40+48*(size_t)n};
    w16(e,0,0x40); memcpy(e.p+6,"ent",3); w64(e,0x0a,addr); w64(e,0x1c,code(cls)); w16(e,0x24,n); w32(e,0x28,0x40); w32(e,0x2c,(uint32_t)e.n); w32(e,0x30,(uint32_t)e.n);
    for (uint32_t i=0;i<n;++i) { const uint64_t o=0x40+48*(uint64_t)i; w64(e,o,code(p[i].name)); e.p[o+8]=(uint8_t)p[i].kind; w16(e,o+10,1); w16(e,o+12,32); w16(e,o+14,48); w64(e,o+32,p[i].v[0]); w64(e,o+40,p[i].v[1]); }
}
static Span fx_scene(const Grow *ents,uint32_t n) {
    Grow g={0}; memset(grow(&g,32),0,32); memcpy(g.p,"\xf2""box",4); ftex_put32(g.p+8,n); ftex_put32(g.p+12,(uint32_t)(32+ents->n)); ftex_put32(g.p+16,32);
    gput(&g,ents->p,ents->n); memset(grow(&g,8),0,8); gput(&g,"\0\0end\0\0\0\0\0\0\0\0\0\0\0",16); return (Span){g.p,g.n};
}
/* a model with one list of points, and whether it still has them */
static Span fx_solid(void) {
    Grow g={0}; memset(grow(&g,0xc0),0,0xc0); const Span o={g.p,g.n}; memcpy(g.p,"FMDL",4); w32(o,0x20,2); w32(o,0x24,1); w32(o,0x28,0x60); w32(o,0x2c,0x40); w32(o,0x30,0xa0); w32(o,0x34,28);
    w16(o,0x40,14); w16(o,0x42,1); w16(o,0x48,3); w16(o,0x4a,1); w32(o,0x4c,0x10); w32(o,0x50,2); w32(o,0x58,28); w32(o,0x60,1); w32(o,0x64,8); w32(o,0x68,4); memset(g.p+0xa0,7,28); return o;
}
static int solid(Span m) { const Fm f=fm_read(m); return r8(m,(uint64_t)f.s1+f.s[2].off+4)==7; }
/* a model later games leave out of scenes is one of play only here: the cover over a tunnel's stairs */
static void test_play_only(void) {
    static const int group[3]={6,5,0}, want[3]={14,2,2};
    for (int i=0;i<3;++i) {
        Grow g={0}; const FxProp p[3]={{"kind",4,{2,0}},{"demoGroup",4,{(uint64_t)group[i],0}},{"customBits",4,{0,0}}}; fx_ent(&g,"StadiumModel",1,p,3);
        Span in=fx_scene(&g,1); w16(in,32+0x1a,3); const Span keep=span_copy(in); const Fox s=fox_read(scene_older(in));
        assert((int)whole(&s.e[0],"kind")==want[i] && !prop(&s.e[0],code("demoGroup")) && !memcmp(in.p,keep.p,in.n));
    }
}
static void folder_open(Cpk *c,const char *dir) { folder_match(c,dir,"",NULL); }
static void pk_put(Pk *k,const char *name,Span d) {
    PkFile *f=lt_get((k->n+2)*sizeof(*f)); memcpy(f,k->f,k->n*sizeof(*f)); f[k->n]=(PkFile){lt_text("%s",name),d}; k->f=f; ++k->n;
}
/* a cover that is closed in a match and open in scenes is always open: the closed one, hidden from the start in the later
 * game, has no surface, the open one is of a kind that always shows. Where nothing is closed so, all stays. */
static void test_covers(void) {
    static Later l; static LaterStadium who; static const uint32_t kind[6]={17,15,14,0,14,14}, flags[6]={7,7,6,6,7,6}; static const char *const file[6]={"/Assets/x.fmdl","/Assets/x_demo.fmdl","/Assets/x_game.fmdl","/Assets/x_rain.fmdl","/Assets/x_far.fmdl","/Assets/x.fmdl"};
    const char *const at_[3]={"Asset/model/bg/st033/#Win/st033.fpk","Asset/model/bg/st033/ad/#Win/ad_st033_normal.fpk","Asset/model/bg/st033/staff/#Win/staff_st033.fpk"}; Pk empty={0}; memcpy(empty.head,"foxfpkd",7); const Span none=pk_write(&empty);
    for (int with=0;with<2;++with) {
        memset(&l,0,sizeof(l)); who.tag="st033"; l.s=&who; Grow g={0}; uint32_t n=0;
        for (int i=0;i<6;++i) if (with || kind[i]!=14 || flags[i]&1) { const FxProp m[3]={{"kind",4,{kind[i],0}},{"flags",4,{flags[i],0}},{"modelFile",12,{code(file[i]),0}}}; fx_ent(&g,"StadiumModel",(uint64_t)(2+i),m,3); ++n; }
        for (int k=0;k<3;++k) { Pk *a=pk_add(&l.pk,at_[k],none); for (int i=0;i<5;++i) pk_put(a,file[i],fx_solid()); a=pk_add(&l.pk,lt_text("%sd",at_[k]),none); pk_put(a,"/Assets/a.fox2",fx_scene(&g,n)); }
        covers_open(&l);
        for (int k=0;k<3;++k) {
            const Pk *a=&l.pk.k[2*k]; for (int i=0;i<5;++i) assert(solid(a->f[i].d)==!(with && k<2 && (i==2 || i==3))); /* what shows elsewhere keeps its surface */
            const Fox s=fox_read(l.pk.k[2*k+1].f[0].d); assert(whole(&s.e[1],"kind")==(with && k<2 ? (k ? 17u : 0u) : 15u) && whole(&s.e[0],"kind")==17 && s.n==n);
        }
    }
}
/* the copies of a model, a list of matrices there, are a Locator each here: size, turn and place come out the same */
static void turn_point(const float q[4],const float v[3],float out[3]) { /* v turned by q */
    const float t[3]={2*(q[1]*v[2]-q[2]*v[1]),2*(q[2]*v[0]-q[0]*v[2]),2*(q[0]*v[1]-q[1]*v[0])};
    out[0]=v[0]+q[3]*t[0]+q[1]*t[2]-q[2]*t[1]; out[1]=v[1]+q[3]*t[1]+q[2]*t[0]-q[0]*t[2]; out[2]=v[2]+q[3]*t[2]+q[0]*t[1]-q[1]*t[0];
}
static void test_copies(void) {
    static const float m[4][16]={{-0.305f,0,0.443f,0, 0,0.538f,0,0, -0.443f,0,-0.305f,0, 296,1,329,1},{0,2,0,0, 0,0,3,0, 4,0,0,0, 1,2,3,1},{-1,0,0,0, 0,1,0,0, 0,0,1,0, 5,6,7,1},{0}};
    Grow g={0}; const FxProp set[2]={{"name",11,{5,0}},{"dataList",FOX_POINTER,{code("trees"),0x200}}}, tree[6]={{"name",11,{code("trees"),0}},{"dataSet",FOX_HANDLE,{0x100,0}},{"locators",FOX_POINTER,{0,0}},{"demoGroup",4,{0,0}},{"customBits",4,{0,0}},{"transforms",18,{0,0}}};
    fx_ent(&g,"DataSet",0x100,set,2); fx_ent(&g,"StadiumModelArray",0x200,tree,6);
    Fox f=fox_read(fx_scene(&g,2)); Ent *e=&f.e[1]; w16(e->head,0x1a,1); w16(prop(e,code("locators"))->d,10,0); set_rows(prop(e,code("transforms")),m,4,64);
    Grow h={0}; for (int i=0;i<2;++i) ent_write(&h,&f.e[i]);
    const Span in=fx_scene(&h,2), out=scene_older(in); Fox s=fox_read(out); assert(s.n==2+2*3); /* the last matrix has no size */
    const Prop *l=prop(&s.e[1],code("locators")), *rows=prop(&s.e[0],code("dataList")); assert(!prop(&s.e[1],code("transforms")) && r16(l->d,10)==3 && r16(rows->d,10)==4 && r64(rows->d,40)==0x200);
    for (uint32_t i=0;i<3;++i) {
        const Ent *a=&s.e[2+2*i], *b=&s.e[3+2*i]; float size[4], turn[4];
        assert(a->cls==code("Locator") && r64(l->d,32+8*(uint64_t)i)==a->addr && r64(rows->d,56+16*(uint64_t)i)==a->addr && r64(rows->d,48+16*(uint64_t)i)==r64(prop(a,code("name"))->d,32));
        assert(b->cls==code("TransformEntity") && r64(prop(a,code("transform"))->d,32)==b->addr && r64(prop(b,code("owner"))->d,32)==a->addr && r64(prop(a,code("dataSet"))->d,32)==0x100);
        assert(a->addr>0x200 && b->addr!=a->addr && a->n==9 && b->n==4 && whole(a,"flags")==7);
        memcpy(size,prop(b,code("transform_scale"))->d.p+32,16); memcpy(turn,prop(b,code("transform_rotation_quat"))->d.p+32,16);
        for (int k=0;k<3;++k) {
            float v[3]={0,0,0}, r[3]; v[k]=size[k]; turn_point(turn,v,r); for (int c=0;c<3;++c) assert(fabsf(r[c]-m[i][4*k+c])<1e-4f);
            assert(rf(prop(b,code("transform_translation"))->d,32+4*(uint64_t)k)==m[i][12+k]);
        }
    }
    size_t at_=s.table; uint64_t c; Span t; int named=0; while (fox_string(out,&at_,&c,&t)) named+=same(t,"Locator") || same(t,"Locator_copy_00002") || same(t,"transform_scale"); assert(named==3);
    assert(scene_older(out).p==out.p);
    /* more than a scene of this game can name: the rest is left out, the scene stays whole */
    float *many=lt_get(1000*64); for (int i=0;i<1000;++i) memcpy(many+16*i,m[0],64);
    Grow big={0}; w16(f.e[0].head,0,0x40); ent_write(&big,&f.e[0]); for (int i=0;i<5;++i) { Ent x=f.e[1]; x.head=span_copy(x.head); w64(x.head,0x0a,0x200+0x10*(uint64_t)i); x.p=lt_get(x.n*sizeof(Prop)); memcpy(x.p,f.e[1].p,x.n*sizeof(Prop)); set_rows(prop(&x,code("transforms")),many,1000,64); ent_write(&big,&x); }
    const Fox full=fox_read(scene_older(fx_scene(&big,6))); assert(r16(prop(&full.e[0],code("dataList"))->d,10)==4093 && full.n==6+2*4092);
}
/* the exposure of a later scene goes to this game's two entries for it; without them the stadium's own stays on, and a
 * tunnel is dark */
static void test_exposure(void) {
    for (int demo=0;demo<2;++demo) {
        const FxProp list[1]={{"dataList",FOX_POINTER,{code("ToD"),2}}}; Grow g={0}; const float v[2][6]={{0,-6,-7,0.18f,32,-7},{0,-8,-7.2f,0.18f,32,-7.2f}};
        static const char *const names[2][6]={{"gameExposureCompensation","gameMinExposure","gameMaxExposure","gameKeyValue","gameMaxLuminanceValue","gameInitialExposureValue"},
            {"demoExposureCompensation","demoMinExposure","demoMaxExposure","demoKeyValue","demoMaxLuminanceValue","demoInitialExposureValue"}};
        FxProp day[14]={{"overrideDemoExposure",10,{(uint64_t)demo,0}},{"dataSet",FOX_HANDLE,{1,0}}}; for (int k=0;k<12;++k) day[2+k]=(FxProp){names[k/6][k%6],8,{bits(v[k/6][k%6]),0}};
        fx_ent(&g,"DataSet",1,list,1); fx_ent(&g,"TimeOfDaySettings",2,day,14); fx_ent(&g,"AtmosphericFogParams",3,NULL,0);
        const Fox s=fox_read(scene_older(fx_scene(&g,3))); assert(s.n==3);
        const Prop *l=prop(&s.e[0],code("dataList")); assert(r16(l->d,10)==2);
        for (uint32_t k=0;k<2;++k) {
            const Ent *e=&s.e[1+k]; const float *want=v[k && demo]; const int swap=want[1]>want[2];
            assert(e->cls==code("PesExposureSettings") && r64(l->d,40+16*k)==e->addr && r32(prop(e,code("groupId"))->d,32)==k && r64(prop(e,code("dataSet"))->d,32)==1);
            assert(rf(prop(e,code("minExposure"))->d,32)==want[1+swap] && rf(prop(e,code("maxExposure"))->d,32)==want[2-swap] && rf(prop(e,code("keyValue"))->d,32)==want[3] && rf(prop(e,code("initialExposureValue"))->d,32)==want[5]);
        }
        size_t at_=s.table; uint64_t h; Span t; int named=0; while (fox_string(s.fox,&at_,&h,&t)) named+=same(t,"PesExposureSettings_Demo") || same(t,"maxExposure"); assert(named==2);
        const Span again=scene_older(s.fox); assert(again.p==s.fox.p); /* it has its own now */
    }
}
/* a later tunnel loses what no tunnel here has: its sky, the time span this game does not know, a list of no lamps */
static void test_tunnel_light(void) {
    for (int on=0;on<2;++on) {
        const FxProp list[1]={{"dataList",FOX_POINTER,{0,0}}}, sky[1]={{"enable",10,{(uint64_t)on,0}}}, lamps[1]={{"spotLights",FOX_POINTER,{0,0}}}, size[1]={{"captureResolution",4,{4,0}}}; Grow g={0};
        fx_ent(&g,"DataSet",1,list,1); fx_ent(&g,"TppSky",2,sky,1); fx_ent(&g,"TppAtmosphere",3,NULL,0); fx_ent(&g,"TimeSpan",4,NULL,0); fx_ent(&g,"GlobalLightArray",5,lamps,1); fx_ent(&g,"SpotLight",6,NULL,0); fx_ent(&g,"ReflectionProbe",7,size,1);
        for (int tunnel=0;tunnel<2;++tunnel) {
            PkFile f={lt_text("light.fox2"),fx_scene(&g,7)}; Pk k={0}; k.f=&f; k.n=1; light_older(&k,tunnel); Light l=light_read(f.d);
            assert(!first_of(&l,code("TimeSpan")) && !first_of(&l,code("GlobalLightArray")) && first_of(&l,code("SpotLight")) && whole(first_of(&l,code("ReflectionProbe")),"captureResolution")==3);
            assert(!first_of(&l,code("TppSky"))==(on && tunnel) && !first_of(&l,code("TppAtmosphere"))==(on && tunnel));
        }
    }
}
/* a version 3 reflection file becomes version 1: half floats of a block, the sizes, and a cube too large for this game */
static void test_probes(void) {
    uint8_t block[16]={0}; uint16_t h[16][3]; uint32_t bit=0;
    const uint32_t field[7][2]={{3,5},{480,10},{0,10},{1023,10},{480,10},{0,10},{1023,10}}; /* mode 3: both ends the same */
    for (int i=0;i<7;++i) for (uint32_t k=0;k<field[i][1];++k,++bit) block[bit>>3]|=(uint8_t)((field[i][0]>>k&1)<<(bit&7));
    block_halves(block,h); for (int i=0;i<16;++i) assert(h[i][0]==(30752*31>>6) && !h[i][1] && h[i][2]==0x7bff);
    assert(half_value(0x3c00)==1 && small_float(1,6)==15<<6 && small_float(0,6)==0 && small_float(1e9,6)==(31<<6)-1 && small_float(1.999,5)==16<<5 && small_float(ldexp(1,-20),6)==1);
    for (uint32_t size=64;size<=512;size*=8) {
        Grow g={0}; const uint32_t last=5, want=size>256 ? 256 : size; g32(&g,3); g32(&g,32); g32(&g,0); g32(&g,1); memset(grow(&g,16),0,16); p64(grow(&g,8),77); g32(&g,size); g32(&g,last); g32(&g,0xc1400000); g32(&g,64); memset(grow(&g,8),0,8);
        for (int f=0;f<6;++f) for (uint32_t k=0;k<=last;++k) { const uint32_t s=size>>k>4 ? size>>k : 4; for (uint32_t q=0;q<s*s/16;++q) gput(&g,block,16); }
        const Span in={g.p,g.n}, out=probes_older(in); uint64_t words=0; for (uint32_t k=0;k<=last;++k) words+=(uint64_t)(want>>k)*(want>>k);
        assert(r32(out,0)==1 && r32(out,8)==out.n && r32(out,40)==want && r32(out,44)==last && r64(out,32)==77 && out.n==((64+24*words+15)&~(uint64_t)15));
        const float c[3]={(float)half_value(h[0][0]),0,(float)half_value(0x7bff)}; for (uint64_t i=0;i<6*words;i+=97) assert(r32(out,64+4*i)==probe_colour(c));
        assert(r32(out,60+24*words)==probe_colour(c) && probes_older(out).p==out.p);
    }
}
/* the aerial's sky is this game's, with its clock, and as bright as the later exposure needs */
static void test_sky(void) {
    char root[512], path[700]; assert(!make_root(root,sizeof root)); static Demo d; memset(&d,0,sizeof(d)); Pk k={0}; Grow g={0}, q={0};
    const FxProp list[1]={{"dataList",FOX_POINTER,{0,0}}}, sun[3]={{"sunLux",8,{bits(8),0}},{"localFlags",5,{0x80000c27,0}},{"atshFilePtr",FOX_FILE,{11,0}}}, was[3]={{"sunLux",8,{bits(3),0}},{"localFlags",5,{0xc3f,0}},{"atshFilePtr",FOX_FILE,{12,0}}};
    const FxProp e8[1]={{"maxExposure",8,{bits(-8),0}}}, e7[1]={{"maxExposure",8,{bits(-7),0}}}, hour[2]={{"hour",5,{19,0}},{"name",11,{5,0}}};
    fx_ent(&g,"DataSet",1,list,1); fx_ent(&g,"TppAtmosphere",2,sun,3); fx_ent(&g,"PesExposureSettings",3,e8,1); fx_ent(&g,"TimeController",4,hour,2);
    fx_ent(&q,"DataSet",1,list,1); fx_ent(&q,"TppAtmosphere",2,was,3); fx_ent(&q,"PesExposureSettings",3,e7,1);
    PkFile f[2]={{lt_text("/Assets/a.fox2"),fx_scene(&g,4)},{lt_text("/Assets/a.atsh"),text_of("this game's")}}; k.f=f; k.n=2; memcpy(k.head,"foxfpkd",7); const Span pk=pk_write(&k);
    const FxEntry e[2]={{"common/demo/fixdemoobj/st002_bg/#Win","light_config_nf.fpk",pk.p,pk.n},{"common/demo/fixdemoobj/st002_bg/#Win","light_config_nf.fpkd",pk.p,pk.n}};
    snprintf(path,sizeof(path),"%s/here.cpk",root); fx_build_entries(path,e,2); assert(cpk_open(&d.here,lt_text("%s",path),0));
    PkFile t[2]={{lt_text("/Assets/b.fox2"),fx_scene(&q,3)},{lt_text("/Assets/b.atsh"),text_of("later")}}; k.f=t; light_names(); sky_here(&d,&k,"cpk_dat/common/demo/fixdemoobj/st002_bg/light_config_nf.xml",NULL);
    Light l=light_read(t[0].d); const Ent *s=first_of(&l,code("TppAtmosphere")), *c=first_of(&l,code("TimeController"));
    assert(number(s,"sunLux",0)==4 && whole(s,"localFlags")==0x80000c27 && whole(s,"atshFilePtr")==12 && same(t[1].d,"this game's") && number(first_of(&l,code("PesExposureSettings")),"maxExposure",0)==-7);
    assert(c && whole(c,"hour")==19);
    /* a later light with a time of its own keeps it, and the strength of its sun */
    for (int on=0;on<2;++on) {
        Grow o={0}; const FxProp day[3]={{"overrideDateTime",10,{(uint64_t)on,0}},{"dateTimeHour",5,{16,0}},{"dateTimeMinute",5,{25,0}}};
        fx_ent(&o,"DataSet",1,list,1); fx_ent(&o,"TppAtmosphere",2,was,3); fx_ent(&o,"PesExposureSettings",3,e7,1); const Span fox=fx_scene(&o,3); fx_ent(&o,"TimeOfDaySettings",4,day,3);
        PkFile b={lt_text("/Assets/b.fox2"),fx_scene(&o,4)}; Pk bk={0}; bk.f=&b; bk.n=1; memcpy(bk.head,"foxfpkd",7); LaterFile file={"a/b.fpkd",pk_write(&bk),NULL,0,0};
        t[0].d=fox; sky_here(&d,&k,"cpk_dat/common/demo/fixdemoobj/st002_bg/light_config_nf.xml",&file);
        l=light_read(t[0].d); s=first_of(&l,code("TppAtmosphere")); c=first_of(&l,code("TimeController"));
        assert(whole(c,"hour")==(on ? 16u : 19u) && number(s,"sunLux",0)==(on ? 3 : 4) && whole(s,"localFlags")==0x80000c27);
    }
    /* one with a clock of its own is in this game's form and keeps both */
    Grow o={0}; const FxProp noon[2]={{"hour",5,{12,0}},{"name",11,{5,0}}}; fx_ent(&o,"DataSet",1,list,1); fx_ent(&o,"TppAtmosphere",2,was,3); fx_ent(&o,"PesExposureSettings",3,e7,1); fx_ent(&o,"TimeController",4,noon,2);
    PkFile b={lt_text("/Assets/b.fox2"),fx_scene(&o,4)}; Pk bk={0}; bk.f=&b; bk.n=1; memcpy(bk.head,"foxfpkd",7); LaterFile file={"a/b.fpkd",pk_write(&bk),NULL,0,0};
    t[0].d=b.d; sky_here(&d,&k,"cpk_dat/common/demo/fixdemoobj/st002_bg/light_config_nf.xml",&file); l=light_read(t[0].d); s=first_of(&l,code("TppAtmosphere"));
    assert(whole(first_of(&l,code("TimeController")),"hour")==12 && number(s,"sunLux",0)==3 && whole(s,"localFlags")==0x80000c27);
    rm_tree(root);
}
/* the glass around a stadium shows a picture of its light's roof capture as this game's own there, at the later strength,
 * and nothing is made for one without such glass */
static void test_glass_around(void) {
    char root[512], path[700]; assert(!make_root(root,sizeof root)); static Demo d; memset(&d,0,sizeof(d)); static Pack p; memset(&p,0,sizeof(p)); snprintf(p.tag,sizeof(p.tag),"st033"); snprintf(p.from,sizeof(p.from),"st011"); d.p=&p; Collect c={0};
    uint8_t cube[0x40]={0}; memcpy(cube,"FTEX",4); cube[0x20]=7; const FxEntry e[1]={{"common/demo/fixdemoobj/st002_bg/sourceimages/tga/#windx11","st002_h_nf.ftex",cube,sizeof(cube)}};
    snprintf(path,sizeof(path),"%s/here.cpk",root); fx_build_entries(path,e,1); assert(cpk_open(&d.here,lt_text("%s",path),0));
    uint8_t roof[16]={200,100,1,2,3,4,5,6,9,9,8,8,7,7,7,7}, grey[8]={0x10,0x84,0x10,0x84}; Span one={roof,16}, half={grey,8}; const Span base=tex_write(texture_head(),4,4,4,&one,1), mask=tex_write(texture_head(),2,4,4,&half,1);
    Grow r={0}; const float shade[3]={0.0009765625f,0.00048828125f,0}; const uint32_t each=24*(64+16+4); g32(&r,1); g32(&r,32); g32(&r,64+each); g32(&r,1); memset(grow(&r,16),0,16);
    p64(grow(&r,8),code("RP_Roof")); g32(&r,8); g32(&r,2); g32(&r,0); g32(&r,64); memset(grow(&r,8),0,8); for (uint32_t q=0;q<each/4;++q) g32(&r,probe_colour(shade));
    PkFile rf_={lt_text("/Assets/b.rpd"),{r.p,r.n}}; Pk rk={0}; rk.f=&rf_; rk.n=1; memcpy(rk.head,"foxfpk",6); const Span caps=pk_write(&rk);
    Grow q={0}; const FxProp list[1]={{"dataList",FOX_POINTER,{0,0}}}, probe[3]={{"name",11,{code("RP_Roof"),0}},{"enable",10,{1,0}},{"intensity",8,{bits(2),0}}}, dark[1]={{"maxExposure",8,{bits(-4),0}}};
    fx_ent(&q,"DataSet",1,list,1); fx_ent(&q,"ReflectionProbe",3,probe,3); fx_ent(&q,"PesExposureSettings",4,dark,1); PkFile lf={lt_text("/Assets/c.fox2"),fx_scene(&q,3)};
    light_names(); Light named=light_read(lf.d); light_name(&named,code("RP_Roof"),text_of("RP_Roof"),0); lf.d=light_write(&named); Pk lk={0}; lk.f=&lf; lk.n=1; memcpy(lk.head,"foxfpkd",7); const Span light=pk_write(&lk);
    const FxEntry there[4]={{"common/demo/fixdemoobj/st011_bg/#Win","light_config_nf_main01.fpkd",light.p,light.n},
        {"common/demo/fixdemoobj/st011_bg/sourceimages/tga/#windx11","roof.ftex",base.p,base.n},{"common/demo/fixdemoobj/st011_bg/sourceimages/tga/#windx11","mask.ftex",mask.p,mask.n},
        {"common/demo/fixdemoobj/st011_bg/#Win","light_config_nf_main01.fpk",caps.p,caps.n}};
    snprintf(path,sizeof(path),"%s/later.cpk",root); fx_build_entries(path,there,4); assert(cpk_open(&d.later[0],lt_text("%s",path),0)); d.laters=1;
    static const FxShown pic[3]={{"Base_Tex_LIN","roof.tga"},{"NormalMap_Tex_NRM","flat.tga"},{"GlassReflectionMask_Tex_LIN","mask.tga"}};
    static const FxLevel v[4]={{"MatParamIndex_0",3},{"ReflectionIntensity",0.5f},{"GlassRoughness",0.25f},{"GlassFlatness",0.75f}};
    const char folder[]="/Assets/pes16/demo/fixdemoobj/st033_bg/sourceimages/tga/"; Glass g={&c,"common/demo/fixdemoobj/st011_bg/",NULL,0};
    const Span wall=fx_model("fox3DDF_GGX",folder,pic,3,v,4); assert(fm_glass(&d,&g,wall).p==wall.p && !c.count && !g.tried);
    static const char *const as[2]={"pes3DFW_GlassColor_LNM","pes3DFW_GlassColor_NrmUV_LNM"};
    for (int i=0;i<2;++i) {
        const Span m=fm_glass(&d,&g,fx_model(glass_later[i],folder,pic,3,v,4));
        assert(same(shown_as(m),as[i]) && same(picture_in(m,"Base_Tex_LIN"),"roof_white.tga") && same(picture_in(m,"NormalMap_Tex_NRM"),"flat.tga") && same(picture_in(m,"GlassReflection_Tex_SRGB"),"st033_bg_glass_cbm.dds"));
        assert(fabs(value_in(m,"ReflectionColor")-0.5*132/255)<0.01 && value_in(m,"GlassColor")==1 && value_in(m,"GlassRoughness")==0.25 && value_in(m,"GlassFlatness")==0.75 && value_in(m,"PCBoxSize")==10000 && points_of(m)[0]==17);
        assert(c.count==2); /* each picture once */
    }
    for (size_t i=0;i<2;++i) {
        const Span made={c.items[i].mem,(size_t)c.items[i].size}, l0=tex_level(made,0); assert(r64(made,0x30)==~r64(made,0x38));
        if (strstr(c.items[i].key,"roof_white")) assert(!memcmp(l0.p,roof,8) && ftex_u32(l0.p+8)==0xffffffff && !ftex_u32(l0.p+12) && r64(made,0x30)==code("/Assets/pes16/demo/fixdemoobj/st033_bg/sourceimages/tga/roof_white.ftex"));
        else assert(strstr(c.items[i].key,"/#windx11/st033_bg_glass_cbm.ftex") && r16(l0,0)==(16u<<11|16u<<5)); /* 4096 x 1/16 x 2 of 1/1024 is 0.5, of 1/2048 0.25 */
    }
    drop_items(&c,0); rm_tree(root);
}
/* a scene's glass gets a picture of its roof capture and the setting that names it; one that has a setting keeps it */
static void test_glass(void) {
    char root[512], path[700]; assert(!make_root(root,sizeof root)); static Demo d; memset(&d,0,sizeof(d)); static Pack p; memset(&p,0,sizeof(p)); snprintf(p.tag,sizeof(p.tag),"st033"); snprintf(p.from,sizeof(p.from),"st011"); d.p=&p; Collect c={0};
    uint8_t head[0x40]={0}; memcpy(head,"FTEX",4); head[0x20]=7; Grow g={0}; const FxProp list[1]={{"dataList",FOX_POINTER,{0,0}}}, set[2]={{"name",11,{5,0}},{"reflectionTexturePath",12,{9,0}}};
    fx_ent(&g,"DataSet",1,list,1); fx_ent(&g,"GrReflectionSetting",2,set,2); PkFile f[1]={{lt_text("/Assets/a.fox2"),fx_scene(&g,2)}}; Pk k={0}; k.f=f; k.n=1; memcpy(k.head,"foxfpkd",7); const Span pk=pk_write(&k);
    const FxEntry e[2]={{"common/demo/fixdemoobj/st002_bg/#Win","light_config_nf.fpkd",pk.p,pk.n},{"common/demo/fixdemoobj/st002_bg/sourceimages/tga/#windx11","st002_h_nf.ftex",head,sizeof(head)}};
    snprintf(path,sizeof(path),"%s/here.cpk",root); fx_build_entries(path,e,2); assert(cpk_open(&d.here,lt_text("%s",path),0));
    Grow r={0}; const float shade[3][3]={{1,1,1},{0.5f,0.25f,0},{1,1,1}}; const char *const names[3]={"RP_Side","RP_Roof0000","RP_Roof"}; const uint32_t each=24*(64+16+4); /* 8, 4, 2 pixels */
    g32(&r,1); g32(&r,32); g32(&r,128+3*each); g32(&r,3); memset(grow(&r,16),0,16);
    for (uint32_t i=0;i<3;++i) { p64(grow(&r,8),code(names[i])); g32(&r,8); g32(&r,2); g32(&r,0); g32(&r,128+i*each); memset(grow(&r,8),0,8); }
    for (int i=0;i<3;++i) for (uint32_t q=0;q<each/4;++q) g32(&r,probe_colour(shade[i]));
    PkFile rf[1]={{lt_text("/Assets/b.rpd"),{r.p,r.n}}}; Pk rk={0}; rk.f=rf; rk.n=1; memcpy(rk.head,"foxfpk",6); LaterFile caps={"b.fpk",pk_write(&rk),NULL,0,0};
    for (int has=0;has<2;++has) {
        Grow q={0}; fx_ent(&q,"DataSet",1,list,1);
        for (uint32_t i=0;i<3;++i) { const FxProp probe[3]={{"name",11,{code(names[i]),0}},{"enable",10,{i<2,0}},{"intensity",8,{bits(2),0}}}; fx_ent(&q,"ReflectionProbe",3+i,probe,3); }
        if (has) fx_ent(&q,"GrReflectionSetting",9,set,2);
        PkFile t[1]={{lt_text("/Assets/c.fox2"),fx_scene(&q,4+(uint32_t)has)}}; k.f=t; light_names();
        Light named=light_read(t[0].d); for (int i=0;i<3;++i) light_name(&named,code(names[i]),text_of(names[i]),0); t[0].d=light_write(&named);
        glass_picture(&d,&c,&k,"@dt12_ps4.cpk/common/demo/fixdemoobj/st033_bg/#Win/light_config_nf_main01.fpkd",&caps);
        Light l=light_read(t[0].d); const Prop *at_=prop(first_of(&l,code("GrReflectionSetting")),code("reflectionTexturePath")); assert(at_ && c.count==1);
        const char full[]="/Assets/pes16/demo/fixdemoobj/st033_bg/sourceimages/tga/light_config_nf_main01_glass_cbm.ftex";
        assert(has ? r64(at_->d,32)==9 : r64(at_->d,32)==code(full) && same(*light_text(&l,code(full)),full));
    }
    assert(!strcmp(c.items[0].key,"@dt12_ps4.cpk/common/demo/fixdemoobj/st033_bg/sourceimages/tga/#windx11/light_config_nf_main01_glass_cbm.ftex"));
    const Span made={c.items[0].mem,(size_t)c.items[0].size}; assert(r16(made,8)==2 && r16(made,10)==8 && made.p[16]==2 && made.p[0x20]==7);
    for (uint32_t i=0;i<12;++i) { const Span m=tex_level(made,i); assert(made.p[0x40+16*i+12]==i%2 && m.n==(i%2 ? 8 : 32) && r16(m,0)==(23u<<11|34u<<5) && !r32(m,4)); } /* 0.5 and 0.25 on screen */
    uint8_t px[16][3], block[8]; for (int i=0;i<16;++i) for (int q=0;q<3;++q) px[i][q]=i<8 ? 255 : 0;
    dxt1_block(px,block); assert(ftex_u16(block)==0xffff && !ftex_u16(block+2) && ftex_u32(block+4)==0x55550000);
    drop_items(&c,0); rm_tree(root);
}
/* a light's picture in a sister folder of the later game comes along under the name the light has for it */
static void test_light_pictures(void) {
    char root[512], path[700]; assert(!make_root(root,sizeof root)); static Demo d; memset(&d,0,sizeof(d)); static Pack p; memset(&p,0,sizeof(p)); snprintf(p.tag,sizeof(p.tag),"st033"); snprintf(p.from,sizeof(p.from),"st011"); d.p=&p; Collect c={0};
    uint8_t table[0x50]={0}; memcpy(table,"FTEX",4); const FxEntry e[1]={{"common/demo/fixdemoobj/passage/passage_st011n/sourceimages/tga/#windx11","ps011n_d_filterlut.ftex",table,sizeof(table)}}, none[1]={{"common/x","y.bin","Z",1}};
    snprintf(path,sizeof(path),"%s/later.cpk",root); fx_build_entries(path,e,1); assert(cpk_open(&d.later[0],lt_text("%s",path),0)); d.laters=1;
    snprintf(path,sizeof(path),"%s/here.cpk",root); fx_build_entries(path,none,1); assert(cpk_open(&d.here,lt_text("%s",path),0));
    Grow g={0}; const FxProp list[1]={{"dataList",FOX_POINTER,{0,0}}}; fx_ent(&g,"DataSet",1,list,1); Light l=light_read(fx_scene(&g,1));
    static const char *const text[2]={"/Assets/pes16/demo/fixdemoobj/passage/passage_st033n/sourceimages/tga/ps011n_D_FILTERLUT.ftex","/Assets/pes16/demo/fixdemoobj/passage/nowhere/a.ftex"};
    for (int i=0;i<2;++i) light_name(&l,code(text[i]),text_of(text[i]),0);
    PkFile f[1]={{lt_text("/Assets/a.fox2"),light_write(&l)}}; Pk k={0}; k.f=f; k.n=1;
    light_pictures(&d,&c,&k); light_pictures(&d,&c,&k);
    assert(c.count==1 && !strcmp(c.items[0].key,"@dt12_ps4.cpk/common/demo/fixdemoobj/passage/passage_st033n/sourceimages/tga/#windx11/ps011n_d_filterlut.ftex") && c.items[0].size==sizeof(table));
    drop_items(&c,0); rm_tree(root);
}
/* what lies around a stadium with more lamps than any of this game's keeps the brightest */
static void test_fewer_lamps(void) {
    PkFile f[2]; Pk k={0}; k.f=f; k.n=2;
    for (int j=0;j<2;++j) {
        Grow g={0}; const FxProp list[1]={{"dataList",FOX_POINTER,{0,0}}}; fx_ent(&g,"DataSet",1,list,1);
        for (uint32_t i=0;i<200;++i) { const FxProp p[1]={{"lumen",8,{bits((float)(2*i+(uint32_t)j)),0}}}; fx_ent(&g,j ? "PointLight" : "SpotLight",16+i,p,1); }
        f[j]=(PkFile){lt_text("%d.fox2",j),fx_scene(&g,201)};
    }
    fewer_lamps(&k); size_t left=0; double least=1e9;
    for (int j=0;j<2;++j) { const Fox s=fox_read(f[j].d); for (size_t i=0;i<s.n;++i) if (s.e[i].cls!=code("DataSet")) { ++left; const double v=number(&s.e[i],"lumen",0); if (v<least) least=v; } }
    assert(left==MOST_LAMPS && least==400-MOST_LAMPS);
}
/* The aerial opening's light: this game's scene for it with the stadium's own lamps; not for one this game lights itself. */
static void test_aerial_light(void) {
    char root[512], path[700]; assert(!make_root(root,sizeof root)); static Demo d; static Collect c; static Pack p; static Pack other;
    memset(&d,0,sizeof(d)); snprintf(p.name,sizeof(p.name),"x"); snprintf(p.from,sizeof(p.from),"st011"); snprintf(p.tag,sizeof(p.tag),"st033"); other=p; snprintf(other.from,sizeof(other.from),"st002"); d.p=&p;
    Span mine[2]={{lt_get(164),164},{lt_get(156),156}}; memset(mine[0].p,0,164); memset(mine[1].p,0,156); mine[0].p[133]=7;
    memcpy(mine[0].p+4,"cpk_dat/common/demo/fixdemoobj/st002_bg/light_config_nf.xml",59); memcpy(mine[1].p+2,"cpk_dat/common/demo/fixdemoobj/st011_bg/light_config_nf_main01.xml",66);
    const Track here={TRACK_PICTURE,mine[0]}, there={TRACK_PICTURE,mine[1]}; const Part a={"cpk_dat/a.fdc",tracks_write(&here,1)}, b={"cpk_dat/b.fdc",tracks_write(&there,1)};
    const Span fa=parts_write(&a,1), fb=parts_write(&b,1); Pk k={0}; Grow g={0}; const FxProp lumen[1]={{"lumen",8,{bits(5),0}}}; fx_ent(&g,"SpotLight",9,lumen,1);
    PkFile f={lt_text("/Assets/st011_bg/light.fox2"),fx_scene(&g,1)}; k.f=&f; k.n=1; memcpy(k.head,"foxfpkd",7); const Span pk=pk_write(&k);
    #define CUTS "common/demo/fixdemo/ent/cut_data"
    #define LAMPS "common/demo/fixdemoobj/st011_bg/#Win"
    const FxEntry e[1]={{CUTS,"ent_001_aerial_st002_env_nf.fdc",fa.p,fa.n}}, q[4]={{CUTS,"ent_001_aerial_st002_env_nf.fdc",fb.p,fb.n},{CUTS,"ent_001_aerial_st011_env_nf.fdc",fb.p,fb.n},{LAMPS,"light_config_nf_main01.fpk",pk.p,pk.n},{LAMPS,"light_config_nf_main01.fpkd",pk.p,pk.n}};
    snprintf(path,sizeof(path),"%s/here.cpk",root); fx_build_entries(path,e,1); assert(cpk_open(&d.here,lt_text("%s",path),0));
    snprintf(path,sizeof(path),"%s/later.cpk",root); fx_build_entries(path,q,4); assert(cpk_open(&d.later[0],lt_text("%s",path),0)); d.laters=1;
    assert(try_lights(&d,&c,NULL) && c.count==3);
    const Override *o=&c.items[2]; assert(ends(o->key,"/ent_001_aerial_st033_env_nf.fdc")); size_t n; Part *part=parts_read((Span){o->mem,(size_t)o->size},&n); const Track *t=tracks_read(part[0].d,&n);
    assert(n==1 && t->d.p[133]==7 && !strcmp((char *)t->d.p+4,"cpk_dat/common/demo/fixdemoobj/st033_bg/light_config_nf_main01.xml") && !strcmp(part[0].name,"cpk_dat/" CUTS "/ent_001_aerial_st033_env_nf.fdc"));
    assert(ends(c.items[1].key,"/st033_bg/#win/light_config_nf_main01.fpkd"));
    drop_items(&c,0); d.p=&other; assert(!try_lights(&d,&c,NULL) && !c.count);
    free(c.items); memset(&c,0,sizeof(c)); rm_tree(root);
}
/* a dark shell that glows under glass is white by day, the glass with it, and nothing glows; other lamps are weak then */
static void test_day_shell(void) {
    uint8_t dark[32]; for (int i=0;i<4;++i) { ftex_put16(dark+8*i,grey16(i<2 ? 40 : 90)); ftex_put16(dark+8*i+2,grey16(i<2 ? 24 : 74)); ftex_put32(dark+8*i+4,0x12345678); }
    Span one={dark,32}; const Span base=tex_write(texture_head(),2,8,8,&one,1), white=day_white(base), l=tex_level(white,0);
    for (int i=0;i<4;++i) { const int a=grey_of(ftex_u16(l.p+8*i)), z=grey_of(ftex_u16(l.p+8*i+2)); assert(ftex_u16(l.p+8*i)>ftex_u16(l.p+8*i+2) && abs((a+z)/2-DAY_WHITE)<8 && a-z>20 && ftex_u32(l.p+8*i+4)==0x12345678); } /* dark rows and bright ones alike, pattern kept */
    ftex_put16(dark+2,grey16(40)); const Span flat=tex_level(day_white(tex_write(texture_head(),2,8,8,&one,1)),0); assert(ftex_u16(flat.p)>ftex_u16(flat.p+2) && !ftex_u32(flat.p+4)); /* no black dots */
    assert(!day_white(tex_write(texture_head(),4,4,4,&one,1)).p);
    char root[512], path[700]; assert(!make_root(root,sizeof root)); static Demo d; memset(&d,0,sizeof(d)); static Pack p; memset(&p,0,sizeof(p)); snprintf(p.tag,sizeof(p.tag),"st033"); snprintf(p.from,sizeof(p.from),"st011"); d.p=&p; Collect c={0};
    const FxEntry there[1]={{"common/demo/fixdemoobj/st011_bg/sourceimages/tga/#windx11","wall.ftex",base.p,base.n}}; snprintf(path,sizeof(path),"%s/later.cpk",root); fx_build_entries(path,there,1); assert(cpk_open(&d.later[0],lt_text("%s",path),0)); d.laters=1;
    static const FxShown pic[2]={{"Base_Tex_SRGB","wall.tga"},{"EmissiveMap_Tex_LIN","red.tga"}}, sign[2]={{"Base_Tex_SRGB","wall.tga"},{"EmissiveMap_Tex_LIN","wall.tga"}}; static const FxLevel v[1]={{"EmissiveIntensity",5000}}, lamp[1]={{"SelfColorIntensity",240}};
    const char folder[]="/Assets/pes16/demo/fixdemoobj/st033_bg/sourceimages/tga/";
    Span m=fx_model("fox3DDF_GGX_Emissive",folder,pic,2,v,1); assert(fm_day(&d,&c,m).p==m.p && !c.count); /* no glass: no shell */
    fx_pane=1; m=fx_model("fox3DDF_GGX_Emissive",folder,sign,2,v,1); assert(fm_day(&d,&c,m).p==m.p && !c.count); /* a sign that shows itself */
    m=fm_shaders(fm_day(&d,&c,fx_model("fox3DDF_GGX_Emissive",folder,pic,2,v,1))); fx_pane=0;
    assert(c.count==1 && strstr(c.items[0].key,"/#windx11/wall_day.ftex") && same(shown_as(m),"fox3DDF_GGX_LNM") && same(picture_in(m,"Base_Tex_SRGB"),"wall_day.tga"));
    assert(mesh_shows(m,0)==0 && mesh_shows(m,1)==0 && mesh_flags(m,0)==0x20 && mesh_flags(m,1)==0x20);
    m=fm_day(&d,&c,fx_model("fox3DFW_Constant",folder,pic,1,lamp,1)); assert(fabs(value_in(m,"SelfColorIntensity")-10)<1e-4 && c.count==1);
    drop_items(&c,0); free(c.items); rm_tree(root);
}
/* a low sun lets the picture open up as far as the later game does; a high one leaves this game's limit */
static Span day_light(int month,int hour,double most,int common) {
    Grow g={0}; const FxProp sun[6]={{"latitude",8,{bits(48.1f),0}},{"longitude",8,{bits(11.4f),0}},{"gmtTimeDifference",4,{1,0}},{"month",4,{(uint64_t)month,0}},{"day",4,{20,0}},{"year",4,{2018,0}}};
    const FxProp clock[2]={{"hour",4,{(uint64_t)hour,0}},{"minute",4,{0,0}}}, see[2]={{"maxExposure",8,{bits(-11),0}},{"minExposure",8,{bits(-12.5f),0}}}, span[1]={{"settings",FOX_POINTER,{5,0}}};
    const FxProp own[4]={{"overrideGameExposure",10,{(uint64_t)!common,0}},{"gameMaxExposure",8,{bits(common ? 0 : (float)most),0}},{"dateTimeHour",4,{(uint64_t)hour,0}},{"dateTimeMinute",4,{0,0}}}, all[2]={{"overrideGameExposure",10,{1,0}},{"gameMaxExposure",8,{bits((float)most),0}}};
    fx_ent(&g,"TppAtmosphere",1,sun,6); fx_ent(&g,"TimeController",2,clock,2); fx_ent(&g,"PesExposureSettings",3,see,2); fx_ent(&g,"TimeSpan",4,span,1); fx_ent(&g,"TimeOfDaySettings",5,own,4); fx_ent(&g,"TimeOfDaySettings",6,all,2); return fx_scene(&g,6);
}
static double opens(int month,int hour,double most,int common) { const Span x=day_light(month,hour,most,common); Light l=light_read(light_scene(x,x,"df","st033")); return most_exposed(&l); }
static double darkest(int month,int hour) { const Span x=day_light(month,hour,-7,1); Light l=light_read(light_scene(x,x,"df","st033")); return number(first_of(&l,code("PesExposureSettings")),"minExposure",0); }
static void test_low_sun(void) {
    assert(fabs(darkest(12,14)+11.84)<1e-4 && darkest(7,14)==-12.5);
    assert(opens(12,14,-7,1)==-7 && opens(12,14,-8,0)==-8 && opens(12,14,-4,0)==-7 && opens(12,14,-13,0)==-11);
    assert(opens(7,14,-7,1)==-11 && opens(3,12,-7,0)==-11);
}
/* only the scene of a day shows the packages of the day */
static void test_day_scene(void) {
    Demo d; memset(&d,0,sizeof(d)); static Pack p; memset(&p,0,sizeof(p)); snprintf(p.tag,sizeof(p.tag),"st033"); snprintf(p.from,sizeof(p.from),"st011"); d.p=&p; d.around=1;
    Span s={lt_get(156),156}; memset(s.p,0,156); s.p[141]=1; Span thing=counting(444); memset(thing.p,0,thing.n); strcpy((char *)thing.p+32,"cpk_dat/common/demo/fixdemoobj/st011_bg/st011_bg_main01.fpk");
    const Track t[2]={{TRACK_THING,thing},{TRACK_PICTURE,s}}; const Part a={"cpk_dat/a.fdc",tracks_write(t,2)}; const Span fdc=parts_write(&a,1);
    for (int i=0;i<4;++i) {
        d.day=i>>1; size_t n; const Part *part=parts_read(demo_scene(&d,fdc,"ent",i==2 ? "ent_obj_nf.fdc" : "ent_obj_df.fdc",(Span){NULL,0},NULL),&n); const Track *o=tracks_read(part[0].d,&n);
        for (size_t k=0;k<n;++k) { if (o[k].kind==TRACK_THING) assert(ends((char *)o[k].d.p+36,i==3 ? "/st033_bg/st033_dy_main01.xml" : "/st033_bg/st033_bg_main01.xml")); }
    }
}
static Span fan_scene(const char *light) {
    Span s={lt_get(156),156}; memset(s.p,0,156); memcpy(s.p+2,light,strlen(light)); const Track t={TRACK_PICTURE,s}; const Part a={"cpk_dat/a.fdc",tracks_write(&t,1)}; return parts_write(&a,1);
}
/* an opening by day that brings no light gets this game's; one with a light of its own keeps it */
static void test_day_opening(void) {
    char root[512], path[700]; assert(!make_root(root,sizeof root)); static Demo d; static Collect c; static Pack p; memset(&d,0,sizeof(d)); snprintf(p.name,sizeof(p.name),"x"); snprintf(p.from,sizeof(p.from),"st011"); snprintf(p.tag,sizeof(p.tag),"st033"); d.p=&p;
    Span like={lt_get(164),164}; memset(like.p,0,164); memcpy(like.p+4,"cpk_dat/common/demo/fixdemoobj/st002_bg/light_config_df.xml",59); const Track t={TRACK_PICTURE,like}; const Part a={"cpk_dat/a.fdc",tracks_write(&t,1)}; const Span fa=parts_write(&a,1);
    const Span ours=fan_scene("cpk_dat/common/demo/fixdemoobj/st011_bg/light_config_df.xml"); const FxEntry e[1]={{CUTS,"ent_001_aerial_st002_env_df.fdc",fa.p,fa.n}};
    snprintf(path,sizeof(path),"%s/here.cpk",root); fx_build_entries(path,e,1); assert(cpk_open(&d.here,lt_text("%s",path),0)); d.laters=1;
    static const char *const file[3]={"cam","","env"};
    for (int i=0;i<4;++i) { /* nothing, cameras only, what it shows too, a light too */
        folder_open(&d.later[0],lt_text("%s/mod",root)); assert(d.later[0].n==(size_t)i);
        assert(try_day(&d,&c,NULL)==(i==2) && c.count==(i==2));
        if (i==2) { size_t n; const Part *part=parts_read((Span){c.items[0].mem,(size_t)c.items[0].size},&n); assert(ends(c.items[0].key,"/ent_001_aerial_st033_env_df.fdc") && ends(part[0].name,"/ent_001_aerial_st033_env_df.fdc") && !strcmp((char *)tracks_read(part[0].d,&n)->d.p+4,"cpk_dat/common/demo/fixdemoobj/st002_bg/light_config_df.xml")); }
        drop_items(&c,0); if (i==3) break;
        snprintf(path,sizeof(path),*file[i] ? "%s/mod/" CUTS "/ent_001_aerial_st011_%s_df.fdc" : "%s/mod/" CUTS "/ent_obj_stadiumbg_st011_df.fdc%s",root,file[i]); make_dirs(path); write_file(path,ours.p,ours.n);
    }
    free(c.items); memset(&c,0,sizeof(c)); rm_tree(root);
}
static void test_scene_room(void) { /* a package and the things in all its scenes */
    Grow g={0}; const FxProp name[1]={{"name",11,{5,0}}}; for (int i=1;i<4;++i) fx_ent(&g,"Locator",(uint64_t)i,name,1);
    PkFile f[2]={{lt_text("/Assets/a.fox2"),fx_scene(&g,3)},{lt_text("/Assets/b.fox2"),fx_scene(&g,3)}}; Pk k={0}; k.f=f; k.n=2; memcpy(k.head,"foxfpkd",7); const Span d=pk_write(&k);
    uint8_t *own=malloc(d.n); assert(own); memcpy(own,d.p,d.n); /* the check frees what a translation holds */
    Override o={0}; o.key=(char *)"@dt12_ps4.cpk/common/demo/fixdemoobj/st033_bg/#win/a.fpkd"; o.mem=own; o.size=(int64_t)d.n; assert(scene_room(&o)==pes_scene_need(o.size,6));
    o.key=(char *)"common/demo/fixdemoobj/st033_bg/#win/a.fpk"; assert(!scene_room(&o)); free(own);
}
static void test_lamp_scale(void) { /* no brighter than Camp Nou, which stays as it was */
    assert(lamp_scale(0)==9.4 && lamp_scale(852.48)==9.4 && fabs(2557*lamp_scale(2557)-9.4*LIGHT_FULL)<1e-6);
}
static void test_motion(void) {
    Grow g={0}; still(&g,0); assert(g.n==6); g=(Grow){0}; still(&g,600); /* 600 frames: four steps of 150 */
    assert(g.n==(39+4*47+7)/8+((39+4*47+7)/8&1));
    for (int k=0;k<4;++k) { uint32_t v=0; for (int b=0;b<8;++b) v|=(uint32_t)(g.p[(39+47*k+b)/8]>>((39+47*k+b)&7)&1)<<b; assert(v==150); }
    static const uint8_t count[15]={1,1,1,3,1,3,1,1,1,1,1,4,1,4,1}; /* 25 pieces and the two below */
    uint8_t rows[15]; memcpy(rows,count,15); rows[0]=2; rows[1]=2;
    Grow d={0}; memset(grow(&d,MOTION),0,MOTION); g32(&d,15); g32(&d,27); g32(&d,0); g32(&d,10); g32(&d,0);
    uint32_t at_=20+60, piece=20+60+15*8+27*8; for (int i=0;i<15;++i) { g32(&d,at_); at_+=8+8*(uint32_t)rows[i]; }
    for (int i=0,k=0;i<15;++i) {
        g32(&d,(uint32_t)i); const uint8_t c[4]={rows[i],0,0,0}; gput(&d,c,4);
        const uint32_t head=(uint32_t)d.n-MOTION; for (int j=0;j<rows[i];++j,++k) { g32(&d,piece+4*(uint32_t)k-(head+8*(uint32_t)j)); g16(&d,(uint32_t)k); g16(&d,0x0C01); }
    }
    for (uint32_t k=0;k<27;++k) g32(&d,0x1000+k);
    gpad(&d); ftex_put32(d.p+0x70,(uint32_t)d.n-MOTION);
    const Span out=motion_older((Span){d.p,d.n}); assert(out.p!=d.p && r32(out,8)==out.n && r32(out,0x70)==out.n-MOTION);
    uint32_t index=0;
    for (uint64_t i=0;i<15;++i) {
        const uint64_t j=MOTION+r32(out,MOTION+20+4*i); const uint32_t n=r8(out,j+4); assert(r32(out,j)==i && n==rows[i]+(i==3 || i==5)-(i==11 || i==13));
        for (uint32_t k=0;k<n;++k) { assert(r16(out,j+12+8*k)==index++); const uint32_t v=r32(out,j+8+8*k+r32(out,j+8+8*k)); if ((i==3 || i==5) && k==1) assert(r8(out,j+14+8*k)==0x80 && !v); else assert(v>=0x1000 && v<0x1000+27); }
    }
    assert(motion_older(text_of("not a motion")).n==12);
}
/* A scene with one stadium model entry of the given version, enough to tell which game it is for. */
static Span scene_of(int version) {
    Span s={lt_get(0x100),0x100}; static const uint8_t model[8]={0xab,0x42,0xce,0x37,0x2d,0x21};
    memcpy(s.p+0x46,"ent",3); ftex_put16(s.p+0x5a,(uint32_t)version); memcpy(s.p+0x5c,model,8);
    return s;
}
static void put_archive(const char *root,const char *mod,int version) {
    char path[1200]; snprintf(path,sizeof(path),"%s/stadiums/%s/Asset/model/bg/st002.cpk",root,mod); make_dirs(path);
    const Span s=scene_of(version); const FxEntry e[1]={{"Asset/model/bg/st002/#Win","st002.fpkd",s.p,s.n}};
    fx_build_entries(path,e,1);
}
static void test_pack(void) {
    char root[512], path[630]; assert(!make_root(root,sizeof root));
    put_archive(root,"Ground",3); put_archive(root,"Old",2);
    put_mod(root,"stadiums/Ground/common/render/thumbnail/stadium/st002.dds","PICTURE");
    sidest_game_folder("nowhere");
    assert(sidest_configure(root)>=0 && pack_total==1); /* an archive made for this game is a plain replacement, not this */
    Pack *p=packs[0]; assert(p->id==37 && !strcmp(p->tag,"st037") && !strcmp(p->from,"st002") && p->later && p->home);
    const Override *o=find_override("common/render/thumbnail/stadium/st037.dds"); assert(o && o->size==7);
    assert(!find_override("asset/model/bg/st002.cpk")); /* the game's own stadium stays */
    int64_t size; snprintf(path,sizeof(path),"%s/stadiums/Ground/Asset/model/bg/st002.cpk",root); assert(is_file(path,&size));
    assert(sidest_largest_stadium()==align_up(size+LATER_ROOM));
    uint8_t got[64]; memset(got,1,sizeof(got)); synth_read(p,got,sizeof(got),0); /* cannot be translated: refused, no crash */
    assert(p->state==-1 && !got[0] && !memcmp(got,got+1,63));
    /* the id is remembered, and is not given to another one */
    put_archive(root,"Arena",3); assert(sidest_configure(root)>=0 && pack_total==2);
    for (size_t i=0;i<2;++i) assert(packs[i]->id==(strcmp(packs[i]->name,"Ground") ? 33 : 37));
    /* nor is an id another pack has */
    snprintf(path,sizeof(path),"%s/_maps/stadium-ids.txt",root); remove(path);
    snprintf(path,sizeof(path),"%s/stadiums/Arena",root); rm_tree(path);
    put_mod(root,"stadiums/Zed/Asset/model/bg/st037/#Win/st037.fpk","MODEL");
    assert(sidest_configure(root)>=0 && pack_total==2 && packs[0]->id==33 && packs[1]->id==37);
    /* an id the menu cannot show, from an earlier version, is replaced */
    snprintf(path,sizeof(path),"%s/stadiums/Zed",root); rm_tree(path);
    snprintf(path,sizeof(path),"%s/_maps/stadium-ids.txt",root);
    FILE *f=fopen(path,"wb"); assert(f); fputs("stadium 120 = Ground\n",f); fclose(f);
    for (int i=0;i<2;++i) assert(sidest_configure(root)>=0 && pack_total==1 && packs[0]->id==37); /* and the new one is kept */
    /* every id kept for a stadium that is gone: one of them is given again */
    f=fopen(path,"wb"); assert(f); for (int i=1;i<=63;++i) fprintf(f,"stadium %d = Gone %d\n",i,i); fclose(f);
    assert(sidest_configure(root)>=0 && pack_total==1 && packs[0]->id==37);
    /* the scenes a match opened are written down, pictures and other files are not */
    snprintf(path,sizeof(path),"%s/stadium-scenes.log",root); note_scene("@dt12_ps4.cpk/common/demo/fixdemo/ent/cut_data/a.fdc"); note_scene("common/demo/fixdemoobj/p/a.ftex"); note_scene("common/menu/a.bin");
    f=fopen(path,"rb"); assert(f); char line[200]; size_t got_n=fread(line,1,sizeof(line)-1,f); fclose(f); line[got_n]=0; assert(!strcmp(line,"common/demo/fixdemo/ent/cut_data/a.fdc\n"));
    assert(sidest_configure(root)>=0 && !is_file(path,&size)); /* a new start begins a new list */
    sidest_configure(""); rm_tree(root);
}
/* An unpacked mod made for a later game: its folder is all there is, nothing of it is converted or needs that game. */
static void test_folder(void) {
    char root[512], path[1300]; assert(!make_root(root,sizeof root));
    for (int i=0;i<2;++i) { /* one for a later game, one for this */
        const Span s=scene_of(i ? 2 : 3); const char *name=i ? "Same game" : "Unpacked";
        snprintf(path,sizeof(path),"%s/stadiums/%s/Asset/model/bg/st00%d/#Win/st00%d.fpkd",root,name,i+2,i+2); make_dirs(path);
        FILE *f=fopen(path,"wb"); assert(f && fwrite(s.p,1,s.n,f)==s.n); fclose(f);
        snprintf(path,sizeof(path),"stadiums/%s/Asset/model/bg/st00%d/#Win/st00%d.fpk",name,i+2,i+2); put_mod(root,path,"MODEL");
    }
    put_mod(root,"stadiums/Unpacked/common/render/thumbnail/stadium/st002.dds","P"); put_mod(root,"stadiums/Unpacked/AddOn/x/common/render/a.bin","A");
    put_mod(root,"_converted/Unpacked/Asset/model/bg/st002/#Win/st002.fpk","OLD COPY"); /* of an earlier version: not used */
    put_mod(root,"stadiums/Picture only/common/render/thumbnail/stadium/st004.dds","P"); /* no stadium */
    sidest_game_folder("nowhere"); assert(sidest_configure(root)>=0 && pack_total==2);
    const Pack *p=packs[!packs[0]->home]; assert(!strcmp(p->name,"Unpacked") && p->home && !p->later && p->id==37 && !strcmp(p->from,"st002") && p->total>LATER_ROOM);
    assert(strstr(p->home,"/stadiums/Unpacked") && find_override("common/render/thumbnail/stadium/st037.dds") && !find_override("common/render/thumbnail/stadium/st002.dds"));
    p=packs[packs[0]->home!=NULL]; assert(p->id==3 && !p->home);
    /* its files are found as in an archive, whatever their case; not those of AddOn */
    jmp_buf out; lt.out=&out; if (setjmp(out)) assert(0);
    Cpk c; snprintf(path,sizeof(path),"%s/stadiums/Unpacked",root); folder_open(&c,path); assert(c.n==3);
    const CpkFile *f=cpk_get(&c,"asset/MODEL/bg/st002/#win/st002.fpk"); assert(f); LaterFile x=cpk_file(&c,f); const Span got=load(&x); assert(got.n==5 && !memcmp(got.p,"MODEL",5));
    lt_free(); sidest_configure(""); rm_tree(root);
}
/* The AddOn folder: which file is used in which match, as Football Life chooses. */
static const char *picked(const Cpk *c,const char *path) {
    const CpkFile *f=cpk_get(c,path); static char got[8][32]; static int turn; char *text=got[turn++%8];
    if (!f) return "-";
    LaterFile x=cpk_file(c,f); const Span s=load(&x); snprintf(text,32,"%.*s",(int)s.n,(char *)s.p); return text;
}
static Cpk for_match(const char *dir,LaterMatch m) { Cpk c; folder_match(&c,dir,"st009",&m); return c; }
static void test_addons(void) {
    char root[512], path[1300]; assert(!make_root(root,sizeof root)); snprintf(path,sizeof(path),"%s/stadiums/P",root);
    #define ADD(rel) put_mod(root,"stadiums/P/AddOn/" rel
    put_mod(root,"stadiums/P/AddOn/addon_config.ini","# add-ons\r\n10 = Late\r\n1 = Boards UCL \r\n2 = Turf\r\nx = Off\r\n3 = ../../Q\r\n");
    put_mod(root,"stadiums/P/Asset/a.txt","own"); put_mod(root,"stadiums/P/Asset/own.txt","own");
    ADD("Late/Global/Asset/A.txt"),"late"); ADD("Late/Global/Asset/late.txt"),"late"); ADD("Off/Global/Asset/off.txt"),"off");
    ADD("Turf/Global/Asset/a.txt"),"global"); ADD("Turf/009/Any_Weather/Asset/a.txt"),"any"); ADD("Turf/009/Any_Weather/Rainy/Asset/a.txt"),"wet");
    ADD("Late/009/Winter_Night/Asset/a.txt"),"winter night"); ADD("Late/009/Winter_Night/Fine/Asset/a.txt"),"clear winter night"); ADD("Turf/009/Summer_Day/Snowy/Asset/snow.txt"),"snow");
    ADD("Turf/004/Any_Weather/Asset/a.txt"),"another stadium");
    ADD("Boards UCL/Comp/2/Asset/board.txt"),"ucl"); ADD("Boards UCL/Comp/2/Asset/a.txt"),"ucl"); ADD("Boards UCL/Comp/2/Finals/Asset/board.txt"),"final"); ADD("Boards UCL/Comp/5/Asset/board.txt"),"uel"); ADD("Boards UCL/Comp/2/Team/101/Asset/team.txt"),"team");
    ADD("Late/009/Summer_Day/Rainy/common/s_dr.fdc"),"rain"); ADD("Late/009/Summer_Night/common/s_nf.fdc"),"night"); ADD("Late/009/Summer_Night/common/s_df.fdc"),"wrong"); ADD("Late/009/Winter_Day/Fine/common/s_df.fdc"),"day");
    ADD("Late/009/Summer_Night/common/walk.fdc"),"night walk"); ADD("Late/009/Summer_Night/common/only.fdc"),"night only"); put_mod(root,"stadiums/P/common/walk.fdc","own walk");
    #undef ADD
    jmp_buf out; lt.out=&out; if (setjmp(out)) assert(0);
    Cpk c=for_match(path,(LaterMatch){.competition=65535});
    assert(!strcmp(picked(&c,"Asset/a.txt"),"any") && !strcmp(picked(&c,"asset/own.txt"),"own") && !strcmp(picked(&c,"asset/late.txt"),"late"));
    assert(!cpk_get(&c,"asset/off.txt") && !cpk_get(&c,"asset/snow.txt") && !cpk_get(&c,"asset/board.txt") && !cpk_get(&c,"asset/team.txt"));
    c=for_match(path,(LaterMatch){.competition=2,.rain=1}); assert(!strcmp(picked(&c,"asset/a.txt"),"wet") && !strcmp(picked(&c,"asset/board.txt"),"ucl") && !cpk_get(&c,"asset/team.txt"));
    c=for_match(path,(LaterMatch){.competition=2,.final=1,.night=1,.winter=1}); assert(!strcmp(picked(&c,"asset/a.txt"),"clear winter night") && !strcmp(picked(&c,"asset/board.txt"),"final"));
    c=for_match(path,(LaterMatch){.competition=5,.night=1,.winter=1,.rain=1}); assert(!strcmp(picked(&c,"asset/a.txt"),"winter night") && !strcmp(picked(&c,"asset/board.txt"),"uel"));
    c=for_match(path,(LaterMatch){.competition=-1,.scenes=1});
    assert(!strcmp(picked(&c,"common/s_dr.fdc"),"rain") && !strcmp(picked(&c,"common/s_nf.fdc"),"night") && !strcmp(picked(&c,"common/s_df.fdc"),"day"));
    assert(!strcmp(picked(&c,"common/walk.fdc"),"own walk") && !strcmp(picked(&c,"common/only.fdc"),"night only") && !cpk_get(&c,"asset/board.txt"));
    /* the choice has a number: another match, the same files, the same number */
    LaterMatch a={.competition=3}, b={.competition=2}, d={.competition=3,.winter=1}; const uint64_t mark=folder_match(&c,path,"st009",&a);
    assert(mark==folder_match(&c,path,"st009",&d) && mark!=folder_match(&c,path,"st009",&b));
    lt_free(); rm_tree(root);
}
/* Shared files of a pack that every stadium of this game reads by name: into the stadium's archive, under their own path. */
static void test_shared_files(void) {
    #define COMMON "Asset/model/bg/common/"
    char root[512], path[1300]; assert(!make_root(root,sizeof root)); jmp_buf out; lt.out=&out; if (setjmp(out)) assert(0);
    static uint8_t pic[0x60], empty[0x60], png[40], rgb[40]; memcpy(pic,"FTEX",4); pic[8]=2; pic[10]=4; pic[12]=4; pic[16]=1; memcpy(empty,pic,sizeof(pic)); empty[10]=empty[12]=0;
    memcpy(png,"\x89PNG\r\n\x1a\n",8); png[25]=3; memcpy(rgb,png,sizeof(png)); rgb[25]=2;
    static const struct { const char *dir,*file; const uint8_t *d; size_t n; int here, kept; } in[]={
        {"goal/sourceimages/#windx11","goalnet_bsm_alp.ftex",pic,sizeof(pic),1,1},{"goal/sourceimages/#windx11","goalnet_bsm_alp_ed02.ftex",empty,sizeof(empty),1,0},
        {"goal/sourceimages","x_netPat03.png",png,sizeof(png),1,1},{"goal/sourceimages","x_netPat04.png",rgb,sizeof(rgb),1,0},{"goal/sourceimages","x_netPat99.png",png,sizeof(png),0,0},
        {"edit/audi/sourceimages","au_seat_ed01.png",png,sizeof(png),1,1},{"turf3d","turf3dtexlodu4.fmdl",pic,sizeof(pic),1,0},{"staff/sourceimages/#windx11","ca.ftex",pic,sizeof(pic),1,0}};
    FxEntry e[8]; int n=0;
    for (size_t i=0;i<sizeof(in)/sizeof(*in);++i) {
        const char *dir=lt_text(COMMON "%s",in[i].dir); if (in[i].here) e[n++]=(FxEntry){(char *)dir,(char *)in[i].file,(uint8_t *)"old",3};
        const char *to=lt_text("%s/stadiums/P/%s/%s",root,dir,in[i].file); make_dirs(to); FILE *f=fopen(to,"wb"); assert(f && fwrite(in[i].d,1,in[i].n,f)==in[i].n); fclose(f);
    }
    static Later l; memset(&l,0,sizeof(l)); const LaterStadium who={.tag="st037",.from="st009"}; l.s=&who;
    snprintf(path,sizeof(path),"%s/common.cpk",root); fx_build_entries(path,e,n); assert(cpk_open(&l.common,path,0));
    snprintf(path,sizeof(path),"%s/stadiums/P",root); folder_open(&l.mod,path); shared_files(&l);
    assert(l.rest.n==3 && !l.pk.n);
    for (size_t i=0;i<sizeof(in)/sizeof(*in);++i) { LaterFile *f=list_find(&l.rest,lt_text(COMMON "%s/%s",in[i].dir,in[i].file)); assert(!!f==in[i].kept && (!f || (f->d.n==in[i].n && !memcmp(f->d.p,in[i].d,f->d.n)))); }
    lt_free(); rm_tree(root);
    #undef COMMON
}
/* The archive is made again when the match needs other add-ons, not otherwise. */
static SidestMatch the_match;
static int say_match(SidestMatch *m) { *m=the_match; return 1; }
static void test_addon_choice(void) {
    char root[512], path[1300]; assert(!make_root(root,sizeof root)); const Span s=scene_of(3);
    snprintf(path,sizeof(path),"%s/stadiums/P/Asset/model/bg/st009/#Win/st009.fpkd",root); make_dirs(path); FILE *f=fopen(path,"wb"); assert(f && fwrite(s.p,1,s.n,f)==s.n); fclose(f);
    put_mod(root,"stadiums/P/Asset/model/bg/st009/#Win/st009.fpk","MODEL"); put_mod(root,"stadiums/P/AddOn/addon_config.ini","1 = B\n");
    put_mod(root,"stadiums/P/AddOn/B/Comp/2/Asset/model/bg/common/x.ftex","0123456789");
    sidest_game_folder("nowhere"); sidest_match=say_match; assert(sidest_configure(root)>=0 && pack_total==1 && sidest_stadium_addons());
    Pack *p=packs[0]; unsigned char head[16]; the_match=(SidestMatch){1,0,0,0,0}; assert(p->id==37);
    synth_read(p,head,sizeof(head),0); const uint64_t plain=p->chosen; assert(!sidest_stadium_changed(37) && !sidest_stadium_changed(5) && later_kept==p);
    the_match.competition=405; assert(sidest_stadium_changed(37)); /* a stage of competition 2 */
    synth_read(p,head,sizeof(head),16); assert(p->chosen==plain); /* in the middle of a reading nothing changes */
    synth_read(p,head,sizeof(head),0); assert(p->chosen!=plain && !sidest_stadium_changed(37));
    the_match.competition=3; the_match.night=1; synth_read(p,head,sizeof(head),0); assert(p->chosen==plain);
    sidest_match=NULL; sidest_configure(""); rm_tree(root);
}
/* Twelve presets the later games use are filled in, none of this game's is changed. */
static void test_presets(void) {
    static uint8_t rows[8192]; for (size_t i=0;i<8192;i+=32) { rows[i+2]=0x80; rows[i+3]=0x3f; }
    rows[32*66]=7; const Span made=presets_filled((Span){rows,sizeof(rows)}); assert(made.p); int changed=0;
    for (size_t i=0;i<256;++i) changed+=memcmp(made.p+32*i,rows+32*i,32)!=0;
    assert(changed==11 && made.p[32*66]==7 && fabs(rf(made,32*65+28)-0.2)<1e-6 && fabs(rf(made,32*200+4)-76/255.0)<1e-6);
    assert(!presets_filled(made).p);
}
/* what a pack leaves to its own game: pictures, motions and models with their end missing */
static void test_left_out(void) {
    char kind[4]; assert(!strcmp(plain_name("ca_blou2018_bib_bsm.ftex",kind),"ca_blou_bib") && !strcmp(kind,"bsm"));
    assert(!strcmp(plain_name("st_coat_band_2018a_mtl",kind),"st_coat_band") && !strcmp(kind,"mt") && !strcmp(plain_name("pr_tv01_nrm",kind),"pr_tv01"));
    char root[512], path[700]; assert(!make_root(root,sizeof root)); const Span x=text_of("x");
    #define STAFF "Asset/model/bg/common/staff"
    #define WALKS "common/demo/anime"
    const FxEntry e[7]={{STAFF,"ca_blou_band_bsm.ftex",x.p,1},{STAFF,"ca_blou_bib_bsm.ftex",x.p,1},{STAFF,"ca_blou_bib_mtm.ftex",x.p,1},{STAFF,"st_suit_non_bsm.ftex",x.p,1},{WALKS,"aisle_walk_02.gani",(uint8_t *)"2",1},{WALKS,"aisle_walk_15.gani",(uint8_t *)"5",1},{WALKS,"other.gani",(uint8_t *)"o",1}};
    static Demo d; memset(&d,0,sizeof(d)); snprintf(path,sizeof(path),"%s/here.cpk",root); fx_build_entries(path,e,7); assert(cpk_open(&d.here,lt_text("%s",path),0));
    const CpkFile *f=closest_picture(&d.here,STAFF "/","ca_blou2018_bib_bsm"); assert(f && ends(f->key,"/ca_blou_bib_bsm.ftex"));
    f=closest_picture(&d.here,STAFF "/","ca_blou_bib_2018b_mtl"); assert(f && ends(f->key,"/ca_blou_bib_mtm.ftex"));
    f=closest_picture(&d.here,STAFF "/","st_formal2018_non_bsm"); assert(f && ends(f->key,"/st_suit_non_bsm.ftex"));
    assert(!closest_picture(&d.here,STAFF "/","xx_bsm") && !closest_picture(&d.here,STAFF "/","ca_blou") && !closest_picture(&d.here,STAFF "/","ca_blou_nrm"));
    assert(same(demo_motion(&d,WALKS "/aisle_walk_16.gani"),"5") && same(demo_motion(&d,WALKS "/aisle_walk_01.gani"),"2") && !demo_motion(&d,WALKS "/run.gani").p);
    { /* eyes get eyes, a body a body: the closest name of the other kind crashed a match in its tunnel scene */
        const FxEntry t[4]={{WALKS,"dml_ent_aisle_turn_03.gani",(uint8_t *)"B",1},{WALKS,"dml_ent_aisle_idle01_eyes_target.gani",(uint8_t *)"E",1},{WALKS,"dml_ent_aisle_turn_03_ball.gani",(uint8_t *)"O",1},{WALKS,"dml_mobh_ent_01.gani",(uint8_t *)"M",1}};
        static Demo k; memset(&k,0,sizeof(k)); snprintf(path,sizeof(path),"%s/kinds.cpk",root); fx_build_entries(path,t,4); assert(cpk_open(&k.here,lt_text("%s",path),0));
        assert(same(demo_motion(&k,WALKS "/dml_ent_aisle_turn_03_eyes_target.gani"),"E") && same(demo_motion(&k,WALKS "/dml_ent_aisle_turn_04.gani"),"B") && same(demo_motion(&k,WALKS "/dml_mobH_ent_07.gani"),"M"));
        assert(!demo_motion(&k,WALKS "/dml_ent_aisle_turn_04_ball.gani").p);
    }
    Span m={lt_get(0x60),0x60}; memset(m.p,0,m.n); w32(m,0x30,0x50); w32(m,0x34,0x14); assert(fm_whole(m).n==0x64); w32(m,0x34,0x10); assert(fm_whole(m).p==m.p); w32(m,0x34,0x90); assert(fm_whole(m).p==m.p);
    Map none={0}; assert(!map_at(&none,0,0) && map_at(&none,0,1) && !none.n);
    rm_tree(root);
}
static Span named_thing(uint32_t kind,const char *path) { Span s=span_copy(counting(kind==TRACK_THING ? 444 : 164)); const size_t o=kind==TRACK_THING ? 36 : 4; memset(s.p+o,0,128); memcpy(s.p+o,path,strlen(path)); return s; }
static Span later_thing(uint32_t kind,const char *path) { Span s=span_copy(counting(kind==TRACK_THING ? 444 : 156)); const size_t o=kind==TRACK_THING ? 32 : 2; memset(s.p+o,0,128); memcpy(s.p+o,path,strlen(path)); return s; } /* as a later game has it */
static Span one_scene(const Track *t,size_t n) { const Part p={"cpk_dat/a.fdc",tracks_write(t,n)}; return parts_write(&p,1); }
/* a pack that takes the place of the tunnel and the walk-out every stadium shares: they get the stadium's own names, the
 * tunnel's folders names as long as before */
#define GOES "cpk_dat/common/demo/fixdemoobj/passage/"
static void test_shared_names(void) {
    char root[512], path[700]; assert(!make_root(root,sizeof root)); static Demo d; static Collect c; static Pack p; memset(&d,0,sizeof(d)); memset(&c,0,sizeof(c)); snprintf(p.name,sizeof(p.name),"x"); snprintf(p.from,sizeof(p.from),"st009"); snprintf(p.tag,sizeof(p.tag),"st037"); p.id=37; d.p=&p;
    Track cam[2]={{TRACK_PICTURE,named_thing(TRACK_PICTURE,GOES "passage_st007/light_config.xml")},{TRACK_CAMERA,counting(284)}}, obj[1]={{TRACK_THING,named_thing(TRACK_THING,GOES "passage_st007/passage_st007.xml")}};
    const Span here_cam=one_scene(cam,2), here_obj=one_scene(obj,1);
    const FxEntry e[5]={{CUTS,"ent_007_st007_cmn_cam.fdc",here_cam.p,here_cam.n},{CUTS,"ent_007_st007_obj.fdc",here_obj.p,here_obj.n},{CUTS,"ent_007_passage02_cmn_pl.fdc",here_cam.p,here_cam.n},{CUTS,"ent_009_st000_cmn_cam.fdc",here_cam.p,here_cam.n},{CUTS,"ent_001_view_st000_mob.fdc",here_cam.p,here_cam.n}};
    snprintf(path,sizeof(path),"%s/dt12_ps4.cpk",root); fx_build_entries(path,e,5);
    Grow g={0}; const FxProp lumen[1]={{"lumen",8,{bits(5),0}}}; fx_ent(&g,"SpotLight",9,lumen,1);
    static const char *const file[4]={"passage_02.fpk","passage_02.fpkd","light_config.fpk","light_config.fpkd"};
    for (int i=0;i<4;++i) {
        Pk k={0}; PkFile f[2]={{lt_text("/Assets/pes16/demo/fixdemoobj/passage/tunnel/a.bin"),span_copy(text_of("/Assets/pes16/demo/fixdemoobj/passage/passage_01/b.tga /fixdemoobj/passage/common/c"))},{lt_text("/Assets/pad.bin"),{lt_get(9000),9000}}};
        for (size_t q=0;q<9000;++q) f[1].d.p[q]=(uint8_t)(q*q>>3^q*31); k.f=f; k.n=2; memcpy(k.head,i&1 ? "foxfpkd" : "foxfpk",i&1 ? 7 : 6); const Span made=pk_write(&k);
        snprintf(path,sizeof(path),"%s/mod/common/demo/fixdemoobj/passage/passage_02/#Win/%s",root,file[i]); make_dirs(path); write_file(path,made.p,made.n);
    }
    cam[0].d=later_thing(TRACK_PICTURE,GOES "passage_01/light_config.xml"); const Span walk=one_scene(cam,2);
    const Track shows[2]={{TRACK_THING,later_thing(TRACK_THING,"cpk_dat/common/demo/fixdemoobj/st004_bg/st004_bg_all.xml")},{TRACK_CAMERA,counting(284)}}; const Span crowd=one_scene(shows,2);
    snprintf(path,sizeof(path),"%s/mod/" CUTS "/ent_007_passage02_cmn_cam.fdc",root); make_dirs(path); write_file(path,walk.p,walk.n);
    cam[0].d=counting(64); cam[0].kind=TRACK_FADE; const Span line=one_scene(cam,2);
    snprintf(path,sizeof(path),"%s/mod/" CUTS "/ent_009_st000_cmn_cam.fdc",root); write_file(path,line.p,line.n);
    snprintf(path,sizeof(path),"%s/mod/" CUTS "/ent_001_view_st000_mob.fdc",root); write_file(path,crowd.p,crowd.n);
    snprintf(path,sizeof(path),"%s/mod",root); assert(demo_all(&d,&c,root,path)==1);
    assert(d.tunnel && !d.around);
    static const char *const want[]={"fixdemoobj/passage/passage_st037/#win/passage_st037.fpk","fixdemoobj/passage/passage_st037/#win/light_config.fpkd","fixdemoobj/passage/passage_st037/passage_st037.xml","fixdemo/ent/cut_data/ent_obj_passage_st037.fdc","fixdemo/ent/cut_data/ent_007_st037_cmn_cam.fdc","fixdemo/ent/cut_data/ent_007_st037_cmn_pl.fdc","fixdemo/ent/cut_data/ent_009_st037_cmn_cam.fdc"};
    for (size_t i=0;i<7;++i) assert(collected(&c,lt_text("@dt12_ps4.cpk/common/demo/%s",want[i])));
    assert(!collected(&c,"@dt12_ps4.cpk/" CUTS "/ent_001_view_st037_mob.fdc")); /* another stadium's surroundings */
    for (size_t i=0;i<c.count;++i) {
        const Span f={c.items[i].mem,(size_t)c.items[i].size}; size_t n, m;
        if (ends(c.items[i].key,"/passage_st037.fpk")) { PkList l={0}; const Pk *k=pk_add(&l,"a.fpk",f); assert(strstr(k->f[0].name,"/passage/tun037/a.bin") && same(k->f[0].d,"/Assets/pes16/demo/fixdemoobj/passage/passage037/b.tga /fixdemoobj/passage/common/c")); }
        if (ends(c.items[i].key,"/ent_007_st037_cmn_cam.fdc")) { const Track *t=tracks_read(parts_read(f,&n)[0].d,&m); int lit=0; for (size_t k=0;k<m;++k) if (t[k].kind==TRACK_PICTURE) { ++lit; assert(!strcmp((char *)t[k].d.p+4,GOES "passage_st037/light_config.xml")); } assert(lit==1); }
        if (ends(c.items[i].key,"/ent_obj_passage_st037.fdc")) assert(!strcmp((char *)tracks_read(parts_read(f,&n)[0].d,&m)[0].d.p+36,GOES "passage_st037/passage_st037.xml"));
    }
    drop_items(&c,0); free(c.items); memset(&c,0,sizeof(c)); rm_tree(root);
}
/* a pack's table says which of its scenes play for a stadium: kind 1, value 9 is st009; 0 and 2 are everyone's */
static void test_table_plays(void) {
    static const char *const text[]={"ENT","ours.fdc","theirs.fdc"}; const uint32_t rows=2, strings=1+10*rows, nb=2+2+10*rows; Grow g={0}; uint32_t size=0;
    const uint32_t at_s=56, at_b=at_s+4*strings, at_p=at_b+2*nb;
    const uint32_t head[14]={0,strings,0,0,nb,0,0,0,at_s,0,0,at_b,0,at_p}; for (int i=0;i<14;++i) g32(&g,head[i]);
    for (uint32_t i=0;i<strings;++i) { size+=(uint32_t)(i==0 ? 3 : i==1 ? 8 : i==11 ? 10 : 0); g32(&g,size); }
    g16(&g,0); g16(&g,1); g16(&g,0); g16(&g,2);
    for (uint32_t r=0;r<rows;++r) for (int i=0;i<10;++i) g16(&g,i ? 0 : r ? 2<<8|1 : 9<<8|1);
    for (int i=0;i<3;++i) gput(&g,text[i],strlen(text[i]));
    const Span s={g.p,g.n}; assert(table_plays(s,"ours.fdc") && !table_plays(s,"theirs.fdc") && !table_plays(s,"none.fdc") && !table_plays(text_of("x"),"ours.fdc"));
}
int main(void) {
    (void)fx_build_archive;
    jmp_buf out; lt.out=&out;
    if (setjmp(out)) { printf("FAIL: %s\n",lt.why); return 1; }
    test_hashes(); test_package(); test_pitch_pictures(); test_colour_tables(); test_tracks(); test_scene_files(); test_scene_end(); test_camera_paths(); test_metal(); test_glow(); test_play_only(); test_covers(); test_copies(); test_exposure(); test_tunnel_light(); test_probes(); test_sky(); test_glass(); test_glass_around(); test_light_pictures(); test_fewer_lamps(); test_aerial_light(); test_day_opening(); test_day_shell(); test_low_sun(); test_day_scene(); test_lamp_scale(); test_motion(); test_scene_room(); test_left_out(); test_shared_names(); test_table_plays(); lt_free();
    if (!setjmp(out)) { r32((Span){NULL,0},4); assert(0); } /* reading past the end ends the translation */
    test_presets(); test_pack(); test_folder(); test_addons(); test_shared_files(); test_addon_choice();
    puts("Sidest later stadiums: hashes, packages, pitch pictures, colour tables, scenes, motions, ids PASS");
    return 0;
}
