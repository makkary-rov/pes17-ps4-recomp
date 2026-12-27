// SPDX-License-Identifier: GPL-2.0-or-later
/* Shared by the Sidest tests: temp directories, mod files and a synthetic .cpk archive (no game data).
 * Include after <windows.h> (through win32_compat.c) on Windows and after the C headers below. */
#ifndef PES_SIDEST_FIXTURE_H
#define PES_SIDEST_FIXTURE_H
#include <assert.h>
#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifdef _WIN32
static int make_root(char *root,size_t size) {
    char dir[MAX_PATH],file[MAX_PATH];
    (void)size;
    if (!GetTempPathA(sizeof dir,dir) || !GetTempFileNameA(dir,"sid",0,file)) return -1;
    DeleteFileA(file);
    if (!CreateDirectoryA(file,NULL)) return -1;
    strcpy(root,file);
    return 0;
}
#else
static int make_root(char *root,size_t size) {
    snprintf(root,size,"/tmp/pes-sidest-XXXXXX");
    return mkdtemp(root) ? 0 : -1;
}
#endif
static void put32(unsigned char *p,uint32_t v) { p[0]=(unsigned char)(v>>24); p[1]=(unsigned char)(v>>16); p[2]=(unsigned char)(v>>8); p[3]=(unsigned char)v; }
static void put64(unsigned char *p,uint64_t v) { put32(p,(uint32_t)(v>>32)); put32(p+4,(uint32_t)v); }

static void write_file(const char *path,const void *data,size_t n) {
    FILE *f=fopen(path,"wb"); assert(f); assert(fwrite(data,1,n,f)==n); assert(!fclose(f));
}
static void make_dirs(const char *path) { /* mkdir -p for a file path */
    char tmp[1024]; snprintf(tmp,sizeof(tmp),"%s",path);
    for (char *p=tmp+1;*p;++p) if (*p=='/') { *p=0; mkdir(tmp,0755); *p='/'; }
}
static void put_mod(const char *root,const char *rel,const char *text) {
    char path[1024]; snprintf(path,sizeof(path),"%s/%s",root,rel);
    make_dirs(path); write_file(path,text,strlen(text));
}
static void rm_tree(const char *path) {
    DIR *d=opendir(path);
    if (!d) { remove(path); return; }
    for (struct dirent *e;(e=readdir(d));) {
        if (!strcmp(e->d_name,".") || !strcmp(e->d_name,"..")) continue;
        char child[1024]; snprintf(child,sizeof(child),"%s/%s",path,e->d_name);
        rm_tree(child);
    }
    closedir(d);
    rmdir(path);
}

static size_t fx_type_size(int t) { return t==6 ? 8 : t==4 ? 4 : t==0xA ? 4 : 0; }
/* A "@UTF" table with the given columns, all stored per row. types are the CRI column type digits.
 * The string pool is: table name, column names, then extra_strings (NUL separated, ends with a NUL);
 * extra_at is the pool offset of the first extra string. */
typedef struct { unsigned char *buf; size_t len, rows_at, rowlen, extra_at; } Table;
static Table table_new(const char *name,const char *const *cols,const int *types,int ncols,int nrows,const char *extra,size_t extra_len) {
    char pool[512]; size_t pl=0, col_at[16], name_at=0;
    pl+=(size_t)sprintf(pool+pl,"%s",name)+1;
    for (int i=0;i<ncols;++i) { col_at[i]=pl; pl+=(size_t)sprintf(pool+pl,"%s",cols[i])+1; }
    Table t={0}; t.extra_at=pl;
    memcpy(pool+pl,extra,extra_len); pl+=extra_len;
    for (int i=0;i<ncols;++i) t.rowlen+=fx_type_size(types[i]);
    size_t cols_end=32+(size_t)ncols*5, rows_size=t.rowlen*(size_t)nrows;
    t.len=cols_end+rows_size+pl; t.buf=calloc(1,t.len);
    assert(t.buf);
    memcpy(t.buf,"@UTF",4); put32(t.buf+4,(uint32_t)(t.len-8));
    put32(t.buf+8,(uint32_t)(cols_end-8)); put32(t.buf+12,(uint32_t)(cols_end+rows_size-8));
    put32(t.buf+16,(uint32_t)(t.len-8)); put32(t.buf+20,(uint32_t)name_at);
    t.buf[24]=(unsigned char)(ncols>>8); t.buf[25]=(unsigned char)ncols;
    t.buf[26]=(unsigned char)(t.rowlen>>8); t.buf[27]=(unsigned char)t.rowlen; put32(t.buf+28,(uint32_t)nrows);
    for (int i=0;i<ncols;++i) { t.buf[32+i*5]=(unsigned char)(0x50|types[i]); put32(t.buf+33+i*5,(uint32_t)col_at[i]); }
    memcpy(t.buf+cols_end+rows_size,pool,pl);
    t.rows_at=cols_end;
    return t;
}
static void put_le64(unsigned char *p,uint64_t v) { for (int i=0;i<8;++i) p[i]=(unsigned char)(v>>(8*i)); }

/* test.cpk: header table at 0x10, TOC at 0x800, data/a.bin (10 bytes of A) at 0x1000, data/b.bin (5 bytes of B) at 0x1800, 0x2000 bytes. */
static void fx_xor(unsigned char *b,size_t n) { uint32_t m=0x655F; for (size_t i=0;i<n;++i) { b[i]^=(unsigned char)(m&0xFF); m=(m*0x4115)&0xFFFF; } }
static void fx_build_archive(const char *cpk,int encrypted) {
    const char *hcols[]={"TocOffset","ContentOffset","Files"}; int htypes[]={6,6,4};
    Table h=table_new("CpkHeader",hcols,htypes,3,1,"",1);
    put64(h.buf+h.rows_at,0x800); put64(h.buf+h.rows_at+8,0x1000); put32(h.buf+h.rows_at+16,2);
    const char *tcols[]={"DirName","FileName","FileSize","ExtractSize","FileOffset"}; int ttypes[]={0xA,0xA,4,4,6};
    Table t=table_new("CpkTocInfo",tcols,ttypes,5,2,"data\0a.bin\0b.bin\0",17);
    uint32_t data_s=(uint32_t)t.extra_at, a_s=data_s+5, b_s=a_s+6;
    unsigned char *r0=t.buf+t.rows_at, *r1=r0+t.rowlen;
    put32(r0,data_s); put32(r0+4,a_s); put32(r0+8,10); put32(r0+12,10); put64(r0+16,0x800);
    put32(r1,data_s); put32(r1+4,b_s); put32(r1+8,5);  put32(r1+12,5);  put64(r1+16,0x1000);
    unsigned char *archive=calloc(1,0x2000);
    assert(archive);
    memcpy(archive,"CPK ",4); put_le64(archive+8,h.len); memcpy(archive+16,h.buf,h.len);
    memcpy(archive+0x800,"TOC ",4); put_le64(archive+0x808,t.len); memcpy(archive+0x810,t.buf,t.len);
    memcpy(archive+0x1000,"AAAAAAAAAA",10);
    memcpy(archive+0x1800,"ZZZZZ",5);
    if (encrypted) { fx_xor(archive+16,h.len); fx_xor(archive+0x810,t.len); }
    write_file(cpk,archive,0x2000);
    free(h.buf); free(t.buf);
    free(archive);
}
/* An archive with any entries: header at 0x10, TOC at 0x800, entry i at 0x1000 + i*0x800 (each but the last under 0x800 bytes). */
typedef struct { const char *dir, *file; const void *data; size_t size; } FxEntry;
static inline void fx_build_entries(const char *cpk,const FxEntry *e,int n) {
    const char *hcols[]={"TocOffset","ContentOffset","Files"}; int htypes[]={6,6,4};
    Table h=table_new("CpkHeader",hcols,htypes,3,1,"",1);
    put64(h.buf+h.rows_at,0x800); put64(h.buf+h.rows_at+8,0x1000); put32(h.buf+h.rows_at+16,(uint32_t)n);
    char extra[2048]; size_t el=0, at_dir[32], at_file[32];
    for (int i=0;i<n;++i) {
        at_dir[i]=el; el+=(size_t)sprintf(extra+el,"%s",e[i].dir)+1;
        at_file[i]=el; el+=(size_t)sprintf(extra+el,"%s",e[i].file)+1;
    }
    const char *tcols[]={"DirName","FileName","FileSize","ExtractSize","FileOffset"}; int ttypes[]={0xA,0xA,4,4,6};
    Table t=table_new("CpkTocInfo",tcols,ttypes,5,n,extra,el);
    size_t total=0x1000+(size_t)n*0x800+(n && e[n-1].size>=0x800 ? e[n-1].size : 0);
    unsigned char *archive=calloc(1,total);
    assert(archive && t.len<0x800);
    for (int i=0;i<n;++i) {
        unsigned char *r=t.buf+t.rows_at+(size_t)i*t.rowlen;
        assert(i==n-1 || e[i].size<0x800);
        put32(r,(uint32_t)(t.extra_at+at_dir[i])); put32(r+4,(uint32_t)(t.extra_at+at_file[i]));
        put32(r+8,(uint32_t)e[i].size); put32(r+12,(uint32_t)e[i].size); put64(r+16,0x800+(uint64_t)i*0x800);
        memcpy(archive+0x1000+(size_t)i*0x800,e[i].data,e[i].size);
    }
    memcpy(archive,"CPK ",4); put_le64(archive+8,h.len); memcpy(archive+16,h.buf,h.len);
    memcpy(archive+0x800,"TOC ",4); put_le64(archive+0x808,t.len); memcpy(archive+0x810,t.buf,t.len);
    write_file(cpk,archive,total);
    free(h.buf); free(t.buf); free(archive);
}
#endif
