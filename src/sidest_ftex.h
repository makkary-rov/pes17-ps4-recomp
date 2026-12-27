/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Textures (.ftex) whose size table is wrong, as they occur in stadiums made for later games.
 *
 * When a side is not a power of 2, the common tools count width * height * bits / 8 for each smaller picture
 * (mip), although a BC picture is made of whole blocks of 4x4. The pictures themselves follow one another without a
 * gap, so each one starts a little later than the table says, and the end of the last ones is missing. The game
 * would show the smaller pictures shifted.
 *
 * ftex_mend makes a copy with a right table. The packed pieces stay as they are, except those with the end of one
 * picture and the start of the next, which are split; pictures of which more than a sliver is missing are left out. */
#ifndef SIDEST_FTEX_H
#define SIDEST_FTEX_H

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#define FTEX_MOST_MIPS 16

typedef struct { uint32_t from, packed, size, raw, at; } FtexPiece; /* at: where its content starts in the run */

static uint32_t ftex_u16(const unsigned char *p) { return p[0]|(uint32_t)p[1]<<8; }
static uint32_t ftex_u32(const unsigned char *p) { return ftex_u16(p)|ftex_u16(p+2)<<16; }
static void ftex_put16(unsigned char *p,uint32_t v) { p[0]=(unsigned char)v; p[1]=(unsigned char)(v>>8); }
static void ftex_put32(unsigned char *p,uint32_t v) { ftex_put16(p,v); ftex_put16(p+2,v>>16); }
/* Bytes of a mip in whole blocks; 0 for a format without blocks. */
static uint64_t ftex_mip_size(const unsigned char *head,int mip) {
    const uint32_t f=ftex_u16(head+8);
    const uint64_t block=f==2 ? 8 : f==3 || f==4 || f==9 || f==11 ? 16 : 0;
    uint32_t w=ftex_u16(head+10)>>mip, h=ftex_u16(head+12)>>mip;
    if (!w) w=1;
    if (!h) h=1;
    return (uint64_t)((w+3)/4)*((h+3)/4)*block;
}
/* Does the table of this texture need mending? head: the first n bytes of the file, all of it or at least
 * 0x40 + 16 * FTEX_MOST_MIPS. Only for flat textures with everything in one file. */
static int ftex_is_short(const unsigned char *head,size_t n) {
    if (n<0x50 || memcmp(head,"FTEX",4)) return 0;
    const uint32_t w=ftex_u16(head+10), h=ftex_u16(head+12);
    const int mips=head[16];
    if (!w || !h || !((w&(w-1)) || (h&(h-1))) || !mips || mips>FTEX_MOST_MIPS || (head[0x1c]&4) || ftex_u16(head+14)>1 || n<0x40+16*(size_t)mips) return 0;
    int is_short=0;
    for (int m=0;m<mips;++m) {
        const unsigned char *row=head+0x40+16*m;
        const uint64_t want=ftex_mip_size(head,m);
        if (!want || row[13] || ftex_u32(row+4)>want) return 0;
        is_short|=ftex_u32(row+4)<want;
    }
    return is_short;
}
static uint32_t ftex_align(uint32_t v) { return (v+15)&~15u; }
/* The mended copy (malloc), or NULL when d cannot be read. */
static unsigned char *ftex_mend(const unsigned char *d,size_t n,size_t *out_len) {
    if (n>0x7fffffff || !ftex_is_short(d,n)) return NULL;
    const int mips=d[16];
    size_t total=0, count=0;
    for (int m=0;m<mips;++m) total+=ftex_u16(d+0x40+16*m+14);
    FtexPiece *pieces=malloc((total+1)*sizeof(*pieces));
    unsigned char *out=NULL, *piece=malloc(0x10000);
    uint64_t run=0;
    if (!pieces || !piece) goto done;
    for (int m=0;m<mips;++m) {
        const unsigned char *row=d+0x40+16*m;
        const uint32_t table=ftex_u32(row), rows=ftex_u16(row+14);
        const uint64_t end=run+ftex_u32(row+4);
        if ((uint64_t)table+8*(uint64_t)rows>n) goto done;
        for (uint32_t i=0;i<rows;++i) {
            const unsigned char *c=d+table+8*i;
            FtexPiece p={table+(ftex_u32(c+4)&0x7fffffff),ftex_u16(c),ftex_u16(c+2),ftex_u32(c+4)>>31,(uint32_t)run};
            if (!p.size) p.size=0x10000;
            /* stored without the mark for it: as long as its content and no zlib data */
            if (p.raw) p.packed=p.size;
            if ((uint64_t)table+(ftex_u32(c+4)&0x7fffffff)+p.packed>n || run+p.size>end) goto done;
            run+=p.size;
            pieces[count++]=p;
        }
        if (run!=end) goto done;
    }
    /* the pictures that are there but for a sixteenth at most, which is left 0 */
    int keep=0;
    uint64_t need=0, missing=0;
    while (keep<mips && !missing) {
        const uint64_t size=ftex_mip_size(d,keep);
        if (need+size>run) {
            missing=need+size-run;
            if (missing>size/16 || missing>0xffff) { missing=0; break; }
        }
        need+=size; ++keep;
    }
    if (!keep) goto done;
    /* at most: every piece once, two parts of a split one per picture, the tables */
    size_t room=0x40+16*(size_t)keep+16+missing+(size_t)keep*(2*0x10000+64);
    for (size_t i=0;i<count;++i) room+=pieces[i].packed+8+16+8;
    if (!(out=calloc(1,room))) goto done;
    memcpy(out,d,0x40);
    out[16]=(unsigned char)keep;
    uint32_t at=ftex_align(0x40+16*(uint32_t)keep);
    uint64_t start=0;
    size_t first=0;
    for (int m=0;m<keep;++m) {
        const uint32_t pad=m==keep-1 ? (uint32_t)missing : 0;
        const uint64_t end=start+ftex_mip_size(d,m)-pad;
        while (first<count && pieces[first].at+(uint64_t)pieces[first].size<=start) ++first;
        size_t last=first;
        while (last<count && pieces[last].at<end) ++last;
        const uint32_t rows=(uint32_t)(last-first)+(pad ? 1 : 0);
        unsigned char *row=out+0x40+16*m;
        uint32_t pos=ftex_align(8*rows);
        if (rows>0xffff) { free(out); out=NULL; goto done; }
        for (size_t i=first;i<last;++i) {
            const FtexPiece *p=&pieces[i];
            const uint64_t a=p->at>start ? p->at : start, b=p->at+(uint64_t)p->size<end ? p->at+(uint64_t)p->size : end;
            const uint32_t size=(uint32_t)(b-a);
            unsigned char *c=out+at+8*(i-first);
            uint32_t packed=p->packed, raw=p->raw;
            const unsigned char *from=d+p->from;
            if (size!=p->size) {
                if (!raw) {
                    uLongf got=p->size;
                    if (uncompress(piece,&got,from,p->packed)==Z_OK && got==p->size) from=piece;
                    else if (p->packed!=p->size) { free(out); out=NULL; goto done; }
                }
                from+=a-p->at; packed=size; raw=1;
            }
            memcpy(out+at+pos,from,packed);
            ftex_put16(c,packed); ftex_put16(c+2,size); ftex_put32(c+4,pos|raw<<31);
            pos+=packed;
        }
        if (pad) {
            unsigned char *c=out+at+8*(rows-1);
            ftex_put16(c,pad); ftex_put16(c+2,pad); ftex_put32(c+4,pos|1u<<31);
            pos+=pad;
        }
        ftex_put32(row,at); ftex_put32(row+4,(uint32_t)(end-start)+pad); ftex_put32(row+8,pos);
        row[12]=(unsigned char)m; row[13]=0; ftex_put16(row+14,rows);
        at=ftex_align(at+pos);
        start=end;
    }
    *out_len=at;
done:
    free(pieces); free(piece);
    return out;
}
#endif
