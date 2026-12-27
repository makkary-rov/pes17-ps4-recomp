// SPDX-License-Identifier: GPL-2.0-or-later
/* Sidest loader: scan rules (switched-off mods, load order, edit-data skipped), and a synthetic
 * .cpk archive presented with replacement files. No game data is used. */
#ifdef _WIN32
#include "../src/win32_compat.c"
#endif
#include "../src/runtime_sidest.c"

#include "sidest_fixture.h"


/* A stand-in for the music converter: keeps what it was given and serves two files of its own. */
static char music_dir[600];
static int fake_cue_sheet(const uint8_t *acb,size_t acb_len,FILE *awb,int64_t off,int64_t len,char *acb_path,char *awb_path,size_t cap) {
    char bank[16]={0};
    if (acb_len!=9 || memcmp(acb,"CUE-SHEET",9) || len!=9 || fseek(awb,(long)off,SEEK_SET) ||
        fread(bank,1,9,awb)!=9 || strcmp(bank,"WAVE-BANK")) return -1;
    snprintf(acb_path,cap,"%s/new.acb",music_dir); snprintf(awb_path,cap,"%s/new.awb",music_dir);
    write_file(acb_path,"NEW-CUE-SHEET",13); write_file(awb_path,"NEW-WAVE-BANK!",14);
    return 0;
}
/* Sidest/music: the cue sheet and the wave bank are both replaced, each made from the other's original entry. */
static void test_music_pair(const char *root,const char *cpk) {
    const FxEntry e[]={{"common/sound/menu/acb","bgm_p2p.acb","CUE-SHEET",9},{"common/sound/menu/awb","bgm_p2p.awb","WAVE-BANK",9}};
    fx_build_entries(cpk,e,2);
    snprintf(music_dir,sizeof(music_dir),"%s",root);
    assert(sidest_configure(NULL)==0);
    sidest_cue_sheet=fake_cue_sheet;
    int fd=open(cpk,O_RDONLY|O_BINARY); assert(fd>=0);
    SidestView *v=sidest_view_open(cpk,fd); assert(v);
    const int64_t total=sidest_view_size(v);
    unsigned char *img=malloc((size_t)total); assert(img && sidest_view_pread(v,fd,img,(uint64_t)total,0)==total);
    Utf t; assert(!utf_parse(&t,img+0x810,(size_t)v->mem[0].len));
    static const char *const want[]={"NEW-CUE-SHEET","NEW-WAVE-BANK!"};
    for (uint32_t r=0;r<2;++r) {
        uint64_t size,off;
        assert(!utf_number(&t,utf_find(&t,"FileSize"),r,&size) && !utf_number(&t,utf_find(&t,"FileOffset"),r,&off));
        assert(size==strlen(want[r]) && !memcmp(img+0x800+off,want[r],size));
    }
    free(img); sidest_view_free(v); close(fd);
    sidest_cue_sheet=NULL;
}

int main(void) {
    char root[512];
    assert(make_root(root,sizeof root)==0);
    char side[600],game[600],cpk[700];
    snprintf(side,sizeof(side),"%s/Sidest",root); snprintf(game,sizeof(game),"%s/game",root);
    snprintf(cpk,sizeof(cpk),"%s/test.cpk",game);
    assert(!mkdir(side,0755) && !mkdir(game,0755));

    fx_build_archive(cpk,0);

    /* --- scan rules --- */
    put_mod(side,"kits/PackA/data/a.bin","REPLACED-A-LONGER");
    put_mod(side,"faces/PackB/data/A.BIN","B wins");
    put_mod(side,"kits/_off/data/b.bin","switched off");
    put_mod(side,"kits/.hidden/data/b.bin","hidden");
    put_mod(side,"edit-data/Edit1/data/b.bin","edit data is not an archive override");
    put_mod(side,"kits/PackA/missing.bin","no such entry");
    put_mod(side,"kits/README.md","category readme");
    assert(sidest_configure(side)==2);

    int fd=open(cpk,O_RDONLY|O_BINARY); assert(fd>=0);
    assert(sidest_view_open("not-an-archive.bin",fd)==NULL);
    SidestView *v=sidest_view_open(cpk,fd);
    assert(v);
    assert(sidest_view_size(v)==0x2000+0x800); /* one replacement, 6 bytes, aligned */
    assert(sidest_archive_size(cpk,0x2000)==0x2800);

    unsigned char *whole=malloc(0x2800), *piece=malloc(0x2800);
    assert(whole && piece);
    assert(sidest_view_pread(v,fd,whole,0x2800,0)==0x2800);
    /* chunked reads with odd sizes give the same bytes as one read */
    for (int64_t off=0,step=999;off<0x2800;off+=step) {
        int64_t want=off+step>0x2800 ? 0x2800-off : step;
        assert(sidest_view_pread(v,fd,piece+off,(uint64_t)want,off)==want);
    }
    assert(!memcmp(whole,piece,0x2800));
    assert(sidest_view_pread(v,fd,piece,16,0x2800)==0 && sidest_view_pread(v,fd,piece,16,0x9000)==0);
    assert(sidest_view_pread(v,fd,piece,16,-1)==-EINVAL);
    /* the part before the table and the untouched entry are the real bytes */
    unsigned char real[0x2000]; assert(read_all(fd,real,0x2000,0)==0);
    assert(!memcmp(whole,real,0x810));
    assert(!memcmp(whole+0x1000,real+0x1000,0x1000));

    /* the patched table: a.bin points at the replacement, b.bin is unchanged */
    Utf pt; assert(!utf_parse(&pt,whole+0x810,(size_t)v->mem[0].len));
    int cs=utf_find(&pt,"FileSize"), ce=utf_find(&pt,"ExtractSize"), co=utf_find(&pt,"FileOffset"), cf=utf_find(&pt,"FileName");
    uint64_t size,ext,off;
    for (uint32_t r=0;r<2;++r) {
        assert(!utf_number(&pt,cs,r,&size) && !utf_number(&pt,ce,r,&ext) && !utf_number(&pt,co,r,&off));
        const char *name=utf_string(&pt,cf,r);
        if (!strcmp(name,"a.bin")) {
            assert(size==6 && ext==6 && off==0x2000-0x800+0); /* data starts at the aligned end; base is the TOC offset 0x800 */
            assert(!memcmp(whole+0x800+off,"B wins",6));
        } else {
            assert(!strcmp(name,"b.bin") && size==5 && ext==5 && off==0x1000);
            assert(!memcmp(whole+0x800+off,"ZZZZZ",5));
        }
    }
    /* the alignment gap after the replacement reads as zero */
    assert(whole[0x2006]==0 && whole[0x27ff]==0);
    sidest_view_free(v);

    /* --- load order: PackA listed last wins --- */
    put_mod(side,"load-order.txt","# lowest first\nfaces\\PackB\nkits/PackA\n");
    assert(sidest_configure(side)==2);
    v=sidest_view_open(cpk,fd); assert(v);
    assert(sidest_view_size(v)==0x2000+0x800 && sidest_view_pread(v,fd,piece,0x2800,0)==0x2800);
    Utf pt2; assert(!utf_parse(&pt2,piece+0x810,(size_t)v->mem[0].len));
    assert(!utf_number(&pt2,utf_find(&pt2,"FileSize"),0,&size) && size==17);
    assert(!memcmp(piece+0x2000,"REPLACED-A-LONGER",17));
    sidest_view_free(v);

    /* the largest stadium archive decides the size of the game's block for stadiums (P-005) */
    assert(!sidest_largest_stadium());
    put_mod(side,"kits/Ball/Asset/model/bg/st009.cpk","A-STADIUM-ARCHIVE");
    put_mod(side,"kits/Ball/Asset/model/bg/common.cpk","NOT-A-STADIUM-THOUGH-LONGER");
    sidest_configure(side);
    assert(sidest_largest_stadium()==17);

    /* --- no override for this archive, or none at all --- */
    rm_tree(side); assert(!mkdir(side,0755));
    put_mod(side,"kits/Other/nothing/here.bin","x");
    assert(sidest_configure(side)==1);
    assert(sidest_view_open(cpk,fd)==NULL && sidest_archive_size(cpk,0x2000)==0x2000);
    assert(sidest_configure(NULL)==0 && sidest_override_count()==0 && sidest_view_open(cpk,fd)==NULL);

    /* --- an archive whose tables are obfuscated, as the game's are --- */
    rm_tree(side); assert(!mkdir(side,0755));
    put_mod(side,"kits/PackA/data/a.bin","REPLACED-A-LONGER");
    assert(sidest_configure(side)==1);
    char enc[700]; snprintf(enc,sizeof(enc),"%s/enc.cpk",game);
    fx_build_archive(enc,1);
    int efd=open(enc,O_RDONLY|O_BINARY); assert(efd>=0);
    v=sidest_view_open(enc,efd); assert(v);
    unsigned char *ebuf=malloc(0x2800); assert(ebuf && sidest_view_pread(v,efd,ebuf,0x2800,0)==0x2800);
    assert(memcmp(ebuf+0x810,"@UTF",4)!=0); /* served obfuscated again */
    fx_xor(ebuf+0x810,(size_t)v->mem[0].len);
    Utf et; assert(!utf_parse(&et,ebuf+0x810,(size_t)v->mem[0].len));
    assert(!utf_number(&et,utf_find(&et,"FileSize"),0,&size) && size==17);
    assert(!memcmp(ebuf+0x2000,"REPLACED-A-LONGER",17));
    free(ebuf); sidest_view_free(v); close(efd);

    /* --- a folder named @<archive> applies to that archive only and beats the unscoped file --- */
    rm_tree(side); assert(!mkdir(side,0755));
    put_mod(side,"teams/Pack/data/a.bin","UNSCOPED");
    put_mod(side,"teams/Pack/@ENC.cpk/data/a.bin","SCOPED-TO-ENC");
    assert(sidest_configure(side)==2);
    fd=open(cpk,O_RDONLY|O_BINARY); efd=open(enc,O_RDONLY|O_BINARY); assert(fd>=0 && efd>=0);
    SidestView *plain_view=sidest_view_open(cpk,fd), *enc_view=sidest_view_open(enc,efd);
    assert(plain_view && enc_view);
    unsigned char got[32];
    assert(sidest_view_pread(plain_view,fd,got,8,0x2000)==8 && !memcmp(got,"UNSCOPED",8));
    assert(sidest_view_pread(enc_view,efd,got,14,0x2000)==14 && !memcmp(got,"SCOPED-TO-ENC",13));
    sidest_view_free(plain_view); sidest_view_free(enc_view); close(efd); close(fd);
    fd=open(cpk,O_RDONLY|O_BINARY);

    /* --- new entries: files in @<archive>/ that the archive does not hold are added to its table --- */
    rm_tree(side); assert(!mkdir(side,0755));
    put_mod(side,"faces/Pack/@test.cpk/data/c.bin","NEWC");
    put_mod(side,"faces/Pack/@test.cpk/Asset/z.bin","ZED-FILE");
    put_mod(side,"faces/Pack/@test.cpk/data/a.bin","A2");
    put_mod(side,"faces/Pack/@enc.cpk/data/c.bin","ENCNEW");
    put_mod(side,"faces/Pack/data/d.bin","unscoped and unknown: not added");
    assert(sidest_configure(side)==5);
    for (int encrypted=0;encrypted<2;++encrypted) {
        const char *path=encrypted ? enc : cpk;
        close(fd); fd=open(path,O_RDONLY|O_BINARY); assert(fd>=0);
        v=sidest_view_open(path,fd); assert(v);
        int64_t total=sidest_view_size(v);
        unsigned char *img=malloc((size_t)total); assert(img);
        assert(sidest_view_pread(v,fd,img,(uint64_t)total,0)==total);
        unsigned char *copy=malloc((size_t)total); memcpy(copy,img,(size_t)total);
        if (encrypted) {
            uint64_t hl=0; for (int i=7;i>=0;--i) hl=hl<<8|copy[8+i];
            fx_xor(copy+16,(size_t)hl);
        }
        uint64_t toc_at=be64(copy+63), content_at=be64(copy+71);
        assert(be32(copy+79)==(encrypted ? 3u : 4u));      /* Files */
        assert(content_at==0x800);                         /* entries stay relative to the old base */
        assert(toc_at>=0x2000 && toc_at%0x800==0 && !memcmp(copy+toc_at,"TOC ",4));
        uint64_t tl=0; for (int i=7;i>=0;--i) tl=tl<<8|copy[toc_at+8+(unsigned)i];
        assert(toc_at+16+tl==(uint64_t)total);
        if (encrypted) fx_xor(copy+toc_at+16,(size_t)tl);
        unsigned char *tb=copy+toc_at+16;
        assert(!memcmp(tb,"@UTF",4) && be32(tb+28)==(encrypted ? 3u : 4u) && be32(tb+4)==tl-8);
        const unsigned char *rows=tb+8+be32(tb+8); const char *pool=(const char *)tb+8+be32(tb+12);
        unsigned rowlen=be16(tb+26);
        const char *want_dir[]={"Asset","data","data","data"}, *want_file[]={"z.bin","a.bin","b.bin","c.bin"};
        if (encrypted) { want_dir[0]="data"; want_file[0]="a.bin"; want_dir[1]="data"; want_file[1]="b.bin"; want_dir[2]="data"; want_file[2]="c.bin"; }
        unsigned nrows=be32(tb+28);
        for (unsigned r=0;r<nrows;++r) {
            const unsigned char *row=rows+r*rowlen;
            assert(!strcmp(pool+be32(row),want_dir[r]) && !strcmp(pool+be32(row+4),want_file[r]));
            uint64_t off=be64(row+16)+0x800, size=be32(row+8);
            assert(off+size<=(uint64_t)total && be32(row+12)==size);
            if (!strcmp(want_file[r],"z.bin")) assert(size==8 && !memcmp(img+off,"ZED-FILE",8));
            if (!strcmp(want_file[r],"c.bin")) assert(size==(encrypted ? 6u : 4u) && !memcmp(img+off,encrypted ? "ENCNEW" : "NEWC",size));
            if (!strcmp(want_file[r],"a.bin")) assert(size==(encrypted ? 10u : 2u) && !memcmp(img+off,encrypted ? "AAAAAAAAAA" : "A2",size));
            if (!strcmp(want_file[r],"b.bin")) assert(size==5 && !memcmp(img+off,"ZZZZZ",5));
        }
        assert(sidest_archive_size(path,0x2000)==total);
        free(img); free(copy); sidest_view_free(v);
    }
    fd=open(cpk,O_RDONLY|O_BINARY);

    /* --- kill switch: the environment beats the ini file, the default is on --- */
    char ini[700]; snprintf(ini,sizeof(ini),"%s/test.ini",root);
    assert(sidest_enabled(NULL,NULL)==1 && sidest_enabled(NULL,ini)==1); /* no file: on */
    put_mod(root,"test.ini","; sidest=0 in a comment is ignored\nupscaler=off\n");
    assert(sidest_enabled(NULL,ini)==1);
    put_mod(root,"test.ini","upscaler=off\n  sidest = 0\n");
    assert(sidest_enabled(NULL,ini)==0);
    assert(sidest_enabled("1",ini)==1 && sidest_enabled("0",ini)==0 && sidest_enabled("",ini)==0);
    put_mod(root,"test.ini","sidest=1\n");
    assert(sidest_enabled(NULL,ini)==1 && sidest_enabled("0",ini)==0);

    close(fd); free(whole); free(piece);
    test_music_pair(root,cpk);
    rm_tree(root);
    puts("Sidest: scan rules, load order and archive overlay (patched table, replacement data) PASS");
    return 0;
}
