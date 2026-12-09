// SPDX-License-Identifier: GPL-2.0-or-later
/* Sidest loader: scan rules (switched-off mods, load order, edit-data skipped), and a synthetic
 * .cpk archive presented with replacement files. No game data is used. */
#ifdef _WIN32
#include "../src/win32_compat.c"
#endif
#include "../src/runtime_sidest.c"

#include "sidest_fixture.h"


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
    put_mod(side,"stadiums/PackB/data/A.BIN","B wins");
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
    Utf pt; assert(!utf_parse(&pt,whole+0x810,(size_t)v->toc_len));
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
    put_mod(side,"load-order.txt","# lowest first\nstadiums\\PackB\nkits/PackA\n");
    assert(sidest_configure(side)==2);
    v=sidest_view_open(cpk,fd); assert(v);
    assert(sidest_view_size(v)==0x2000+0x800 && sidest_view_pread(v,fd,piece,0x2800,0)==0x2800);
    Utf pt2; assert(!utf_parse(&pt2,piece+0x810,(size_t)v->toc_len));
    assert(!utf_number(&pt2,utf_find(&pt2,"FileSize"),0,&size) && size==17);
    assert(!memcmp(piece+0x2000,"REPLACED-A-LONGER",17));
    sidest_view_free(v);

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
    fx_xor(ebuf+0x810,(size_t)v->toc_len);
    Utf et; assert(!utf_parse(&et,ebuf+0x810,(size_t)v->toc_len));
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
    rm_tree(root);
    puts("Sidest: scan rules, load order and archive overlay (patched table, replacement data) PASS");
    return 0;
}
