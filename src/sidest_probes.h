/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Reflection captures (.rpd) of the later games. This game takes version 1 only, cubes of R11G11B10 floats, and refuses
 * the whole file otherwise (guest 0x1b491e0). Version 3 has the same rows with BC6H pictures; both keep a face with all
 * its sizes together, six sizes each. Included by sidest_later_scenes.h. */
#ifndef SIDEST_PROBES_H
#define SIDEST_PROBES_H

#define PROBE_MOST 256u /* this game's largest cube */
/* The fields of each BC6H mode in the order they are stored: a letter for the number (a b c d the ends of red, then
 * green, blue: A..L), its first bit and its last; downwards when the first is the higher one. */
typedef struct { uint8_t end, from, to; } BitRun;
enum { RW, GW, BW, RX, GX, BX, RY, GY, BY, RZ, GZ, BZ };
typedef struct { uint8_t id, bits, delta[3], parts, moved; BitRun run[26]; } BlockMode;
static const BlockMode block_modes[14]={
    {0,10,{5,5,5},2,1,{{GY,4,4},{BY,4,4},{BZ,4,4},{RW,0,9},{GW,0,9},{BW,0,9},{RX,0,4},{GZ,4,4},{GY,0,3},{GX,0,4},{BZ,0,0},{GZ,0,3},{BX,0,4},{BZ,1,1},{BY,0,3},{RY,0,4},{BZ,2,2},{RZ,0,4},{BZ,3,3}}},
    {1,7,{6,6,6},2,1,{{GY,5,5},{GZ,4,5},{RW,0,6},{BZ,0,1},{BY,4,4},{GW,0,6},{BY,5,5},{BZ,2,2},{GY,4,4},{BW,0,6},{BZ,3,3},{BZ,5,5},{BZ,4,4},{RX,0,5},{GY,0,3},{GX,0,5},{GZ,0,3},{BX,0,5},{BY,0,3},{RY,0,5},{RZ,0,5}}},
    {2,11,{5,4,4},2,1,{{RW,0,9},{GW,0,9},{BW,0,9},{RX,0,4},{RW,10,10},{GY,0,3},{GX,0,3},{GW,10,10},{BZ,0,0},{GZ,0,3},{BX,0,3},{BW,10,10},{BZ,1,1},{BY,0,3},{RY,0,4},{BZ,2,2},{RZ,0,4},{BZ,3,3}}},
    {6,11,{4,5,4},2,1,{{RW,0,9},{GW,0,9},{BW,0,9},{RX,0,3},{RW,10,10},{GZ,4,4},{GY,0,3},{GX,0,4},{GW,10,10},{GZ,0,3},{BX,0,3},{BW,10,10},{BZ,1,1},{BY,0,3},{RY,0,3},{BZ,0,0},{BZ,2,2},{RZ,0,3},{GY,4,4},{BZ,3,3}}},
    {10,11,{4,4,5},2,1,{{RW,0,9},{GW,0,9},{BW,0,9},{RX,0,3},{RW,10,10},{BY,4,4},{GY,0,3},{GX,0,3},{GW,10,10},{BZ,0,0},{GZ,0,3},{BX,0,4},{BW,10,10},{BY,0,3},{RY,0,3},{BZ,1,2},{RZ,0,3},{BZ,4,4},{BZ,3,3}}},
    {14,9,{5,5,5},2,1,{{RW,0,8},{BY,4,4},{GW,0,8},{GY,4,4},{BW,0,8},{BZ,4,4},{RX,0,4},{GZ,4,4},{GY,0,3},{GX,0,4},{BZ,0,0},{GZ,0,3},{BX,0,4},{BZ,1,1},{BY,0,3},{RY,0,4},{BZ,2,2},{RZ,0,4},{BZ,3,3}}},
    {18,8,{6,5,5},2,1,{{RW,0,7},{GZ,4,4},{BY,4,4},{GW,0,7},{BZ,2,2},{GY,4,4},{BW,0,7},{BZ,3,4},{RX,0,5},{GY,0,3},{GX,0,4},{BZ,0,0},{GZ,0,3},{BX,0,4},{BZ,1,1},{BY,0,3},{RY,0,5},{RZ,0,5}}},
    {22,8,{5,6,5},2,1,{{RW,0,7},{BZ,0,0},{BY,4,4},{GW,0,7},{GY,5,5},{GY,4,4},{BW,0,7},{GZ,5,5},{BZ,4,4},{RX,0,4},{GZ,4,4},{GY,0,3},{GX,0,5},{GZ,0,3},{BX,0,4},{BZ,1,1},{BY,0,3},{RY,0,4},{BZ,2,2},{RZ,0,4},{BZ,3,3}}},
    {26,8,{5,5,6},2,1,{{RW,0,7},{BZ,1,1},{BY,4,4},{GW,0,7},{BY,5,5},{GY,4,4},{BW,0,7},{BZ,5,5},{BZ,4,4},{RX,0,4},{GZ,4,4},{GY,0,3},{GX,0,4},{BZ,0,0},{GZ,0,3},{BX,0,5},{BY,0,3},{RY,0,4},{BZ,2,2},{RZ,0,4},{BZ,3,3}}},
    {30,6,{6,6,6},2,0,{{RW,0,5},{GZ,4,4},{BZ,0,1},{BY,4,4},{GW,0,5},{GY,5,5},{BY,5,5},{BZ,2,2},{GY,4,4},{BW,0,5},{GZ,5,5},{BZ,3,3},{BZ,5,5},{BZ,4,4},{RX,0,5},{GY,0,3},{GX,0,5},{GZ,0,3},{BX,0,5},{BY,0,3},{RY,0,5},{RZ,0,5}}},
    {3,10,{10,10,10},1,0,{{RW,0,9},{GW,0,9},{BW,0,9},{RX,0,9},{GX,0,9},{BX,0,9}}},
    {7,11,{9,9,9},1,1,{{RW,0,9},{GW,0,9},{BW,0,9},{RX,0,8},{RW,10,10},{GX,0,8},{GW,10,10},{BX,0,8},{BW,10,10}}},
    {11,12,{8,8,8},1,1,{{RW,0,9},{GW,0,9},{BW,0,9},{RX,0,7},{RW,11,10},{GX,0,7},{GW,11,10},{BX,0,7},{BW,11,10}}},
    {15,16,{4,4,4},1,1,{{RW,0,9},{GW,0,9},{BW,0,9},{RX,0,3},{RW,15,10},{GX,0,3},{GW,15,10},{BX,0,3},{BW,15,10}}}};
static uint32_t block_bits(const uint8_t *b,uint32_t *at,uint32_t n) { uint32_t v=0; for (uint32_t i=0;i<n;++i,++*at) v|=(uint32_t)(b[*at>>3]>>(*at&7)&1)<<i; return v; }
static uint32_t block_wide(uint32_t v,uint32_t bits) { return bits>=15 || !v ? v : v==(1u<<bits)-1 ? 0xffff : ((v<<16)+0x8000)>>bits; }
/* One 4 x 4 block as 16 pixels of three half floats. */
static void block_halves(const uint8_t *b,uint16_t out[16][3]) {
    static const uint16_t split[32]={0xCCCC,0x8888,0xEEEE,0xECC8,0xC880,0xFEEC,0xFEC8,0xEC80,0xC800,0xFFEC,0xFE80,0xE800,0xFFE8,0xFF00,0xFFF0,0xF000,
        0xF710,0x008E,0x7100,0x08CE,0x008C,0x7310,0x3100,0x8CCE,0x088C,0x3110,0x6666,0x366C,0x17E8,0x0FF0,0x718E,0x399C};
    static const uint8_t fixed[32]={15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,2,8,2,2,8,8,15,2,8,2,2,8,8,2,2};
    static const uint8_t few[8]={0,9,18,27,37,46,55,64}, many[16]={0,4,9,13,17,21,26,30,34,38,43,47,51,55,60,64};
    uint32_t at_=0, id=block_bits(b,&at_,2), v[12]={0}; const BlockMode *m=NULL;
    if (id>1) id|=block_bits(b,&at_,3)<<2;
    for (int i=0;i<14;++i) if (block_modes[i].id==id) m=&block_modes[i];
    if (!m) { memset(out,0,16*sizeof(*out)); return; }
    for (const BitRun *r=m->run;r<m->run+26 && (r->end || r->from || r->to || r==m->run);++r) {
        if (r->from<=r->to) v[r->end]|=block_bits(b,&at_,r->to-r->from+1u)<<r->from;
        else for (int k=r->from;k>=r->to;--k) v[r->end]|=block_bits(b,&at_,1)<<k;
    }
    const uint32_t part=m->parts==2 ? block_bits(b,&at_,5) : 0, all=(1u<<m->bits)-1;
    for (uint32_t k=3;k<6u*m->parts;++k) if (m->moved) {
        const uint32_t n=m->delta[k%3]; if (v[k]>>(n-1)&1) v[k]|=~((1u<<n)-1);
        v[k]=(v[k]+v[k%3])&all;
    }
    for (uint32_t k=0;k<12;++k) v[k]=block_wide(v[k],m->bits);
    for (uint32_t i=0;i<16;++i) {
        const uint32_t side=m->parts==2 ? split[part]>>i&1 : 0, n=m->parts==2 ? 3 : 4, q=block_bits(b,&at_,n-(!i || (m->parts==2 && i==fixed[part])));
        const uint32_t w=n==3 ? few[q] : many[q];
        for (uint32_t c=0;c<3;++c) out[i][c]=(uint16_t)(((v[6*side+c]*(64-w)+v[6*side+3+c]*w+32)>>6)*31>>6);
    }
}
static double half_value(uint32_t h) { const uint32_t e=h>>10&31, m=h&1023; return e ? ldexp(1+m/1024.0,(int)e-15) : ldexp(m,-24); }
/* a positive number with 5 bits of exponent and `n` of mantissa */
static uint32_t small_float(double v,int n) {
    if (!(v>0)) return 0;
    int e; const double f=frexp(v,&e); const uint32_t one=1u<<n; e+=14;
    if (e>30) return 31*one-1;
    const uint32_t r=e>0 ? (uint32_t)((e-1)*(int)one)+(uint32_t)(f*2*one+0.5) : (uint32_t)(ldexp(v,14+n)+0.5); /* rounds up into the exponent */
    return r<31*one ? r : 31*one-1;
}
static uint32_t probe_colour(const float c[3]) { return small_float(c[0],6) | small_float(c[1],6)<<11 | small_float(c[2],5)<<22; }
/* A version 3 file as version 1; any other as it is. Cubes larger than this game's largest lose their first size and
 * get a new last one. */
static Span probes_older(Span d) {
    if (d.n<32 || r32(d,0)!=3) return d;
    const uint32_t n=r32(d,12); Grow out={0}; if (n>=0x1000) lt_fail("a reflection file has too many captures");
    gput(&out,at(d,0,32+32*(uint64_t)n),32+32*(size_t)n); ftex_put32(out.p,1);
    for (uint32_t i=0;i<n;++i) {
        const uint64_t row=32+32*(uint64_t)i; const uint32_t size=r32(d,row+8), last=r32(d,row+12); uint32_t want=size; uint64_t face=0;
        if (!size || (size&(size-1)) || size>4096 || last>12 || !(size>>last)) lt_fail("a reflection capture has a wrong size");
        while (want>PROBE_MOST) want>>=1;
        if (!(want>>last)) want=size;
        for (uint32_t k=0;k<=last;++k) { const uint64_t s=size>>k>4 ? size>>k : 4; face+=s*s; }
        ftex_put32(out.p+row+8,want); ftex_put32(out.p+row+20,(uint32_t)out.n);
        for (uint32_t f=0;f<6;++f) {
            uint64_t o=r32(d,row+20)+f*face; float *was=NULL; uint32_t made=0;
            for (uint32_t s=size;made<=last;s>>=1) {
                float *px=lt_get((size_t)s*s*3*sizeof(float)); const uint32_t k=size/s; const int stored=k<=1u<<last;
                if (stored) {
                    const uint32_t blocks=s>4 ? s/4 : 1; const uint8_t *b=at(d,o,16*(uint64_t)blocks*blocks); o+=16*(uint64_t)blocks*blocks;
                    for (uint32_t q=0;q<blocks*blocks && s<=want;++q) {
                        uint16_t h[16][3]; block_halves(b+16*(size_t)q,h);
                        for (uint32_t j=0;j<16;++j) { const uint32_t x=q%blocks*4+j%4, y=q/blocks*4+j/4; if (x<s && y<s) for (int c=0;c<3;++c) px[(y*s+x)*3+(uint32_t)c]=(float)half_value(h[j][c]); }
                    }
                } else for (uint32_t y=0;y<s;++y) for (uint32_t x=0;x<s;++x) for (uint32_t c=0;c<3;++c)
                    px[(y*s+x)*3+c]=(was[(2*y*2*s+2*x)*3+c]+was[(2*y*2*s+2*x+1)*3+c]+was[((2*y+1)*2*s+2*x)*3+c]+was[((2*y+1)*2*s+2*x+1)*3+c])/4;
                if (s<=want) { for (uint32_t j=0;j<s*s;++j) g32(&out,probe_colour(px+3*(size_t)j)); ++made; }
                was=px;
            }
        }
        while (out.n&15) g32(&out,0);
    }
    ftex_put32(out.p+8,(uint32_t)out.n);
    return (Span){out.p,out.n};
}
/* ---- a capture as the picture of the glass ---- */
static double probe_part(uint32_t v,int n) { const uint32_t e=v>>n&31, m=v&((1u<<n)-1); return e ? ldexp(1+(double)m/(1<<n),(int)e-15) : ldexp(m,-14-n); }
static double screen_value(double v) { return v<=0 ? 0 : v>=1 ? 1 : v<=0.0031308 ? 12.92*v : 1.055*pow(v,1/2.4)-0.055; }
/* 16 pixels of three bytes as one DXT1 block of four colours */
static void dxt1_block(const uint8_t px[16][3],uint8_t *out) {
    static const int bits[3]={5,6,5}; int low[3]={255,255,255}, high[3]={0,0,0}, colour[4][3]; uint32_t end[2]={0,0}, pick=0;
    for (int i=0;i<16;++i) for (int c=0;c<3;++c) { if (px[i][c]<low[c]) low[c]=px[i][c]; if (px[i][c]>high[c]) high[c]=px[i][c]; }
    for (int c=0;c<3;++c) for (int k=0;k<2;++k) {
        const int most=(1<<bits[c])-1, q=((k ? low[c] : high[c])*most+127)/255; end[k]=end[k]<<bits[c]|(uint32_t)q; colour[k][c]=q*255/most;
    }
    for (int c=0;c<3;++c) { colour[2][c]=(2*colour[0][c]+colour[1][c])/3; colour[3][c]=(colour[0][c]+2*colour[1][c])/3; }
    for (int i=0;i<16 && end[0]!=end[1];++i) {
        int best=1<<30; uint32_t at_=0;
        for (uint32_t k=0;k<4;++k) { int off=0; for (int c=0;c<3;++c) off+=(px[i][c]-colour[k][c])*(px[i][c]-colour[k][c]); if (off<best) { best=off; at_=k; } }
        pick|=at_<<(2*i);
    }
    ftex_put16(out,end[0]); ftex_put16(out+2,end[1]); ftex_put32(out+4,pick);
}
/* The version 1 capture of `row` as a cube of DXT1 with the head of `like`, a cube of this game. That game's own picture has
 * the same sides in the same order as its captures, at a quarter of their light and half their probe's strength. `plain`:
 * the light itself, for a material that takes the picture as it is. */
static Span probe_picture(Span rpd,uint64_t row,double scale,int plain,Span like,uint64_t name) {
    const uint32_t size=r32(rpd,row+8), last=r32(rpd,row+12); uint32_t mips=0; uint64_t face=0; Span level[6*16];
    while (mips<=last && size>>mips>=4) ++mips;
    for (uint32_t k=0;k<=last;++k) face+=4*(uint64_t)(size>>k)*(size>>k);
    if (!mips || mips>9) lt_fail("a reflection capture has a wrong size");
    for (uint32_t f=0;f<6;++f) {
        uint64_t o=r32(rpd,row+20)+f*face;
        for (uint32_t m=0;m<mips;++m) {
            const uint32_t s=size>>m, wide=s/4; const uint8_t *from=at(rpd,o,4*(uint64_t)s*s); Span out={lt_get(8*(size_t)wide*wide),8*(size_t)wide*wide}; o+=4*(uint64_t)s*s;
            for (uint32_t q=0;q<wide*wide;++q) {
                uint8_t px[16][3];
                for (uint32_t j=0;j<16;++j) {
                    const uint32_t v=ftex_u32(from+4*(size_t)((q/wide*4+j/4)*s+q%wide*4+j%4)); const double part[3]={probe_part(v&2047,6),probe_part(v>>11&2047,6),probe_part(v>>22,5)};
                    for (int c=0;c<3;++c) { const double v=part[c]*scale; px[j][c]=(uint8_t)(255*(plain ? v<1 ? v : 1 : screen_value(v))+0.5); }
                }
                dxt1_block(px,out.p+8*(size_t)q);
            }
            level[f*mips+m]=out;
        }
    }
    const Span out=tex_write(like,2,size,size,level,6*mips);
    out.p[16]=(uint8_t)mips; w64(out,0x30,name); w64(out,0x38,~name);
    for (uint32_t i=0;i<6*mips;++i) out.p[0x40+16*i+12]=(uint8_t)(i%mips);
    return out;
}
#endif
