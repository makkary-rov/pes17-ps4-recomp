// SPDX-License-Identifier: GPL-2.0-or-later
/* Sidest through the guest file layer: an archive opened with open/pread/fstat/stat/lseek shows the
 * replacement file, an archive without overrides is untouched. No game data is used. */
#ifdef _WIN32
#include "../src/win32_compat.c"
#endif
const char *runtime_thread_get_name(void) { return "test"; }
#include "../src/runtime_file.c"
#include "../src/runtime_sidest.c"
#include "sidest_fixture.h"
static int32_t guest_errno;
int32_t *runtime_errno(void) { return &guest_errno; }
int32_t runtime_guest_errno(int e) { return e; }
void runtime_memory_note_write(uintptr_t address, uint64_t size) { (void)address; (void)size; }
uintptr_t runtime_lookup(const RuntimeExport *table,size_t n,const char *name) {
    for (size_t i=0;i<n;++i) if (!strcmp(table[i].name,name)) return (uintptr_t)table[i].function;
    return 0;
}
int main(void) {
    char root[512];
    assert(make_root(root,sizeof root)==0);
    char game[600],user[600],side[600],cpk[700],plain[700];
    snprintf(game,sizeof(game),"%s/game",root); snprintf(user,sizeof(user),"%s/user",root);
    snprintf(side,sizeof(side),"%s/Sidest",root);
    snprintf(cpk,sizeof(cpk),"%s/test.cpk",game); snprintf(plain,sizeof(plain),"%s/plain.bin",game);
    assert(!mkdir(game,0755) && !mkdir(side,0755));
    fx_build_archive(cpk,0);
    write_file(plain,"not an archive",14);
    put_mod(side,"kits/PackA/data/a.bin","REPLACED-A-LONGER");
    runtime_file_configure(game,user);

    /* before the scan nothing changes */
    GuestStat info;
    assert(!do_stat("/app0/test.cpk",&info) && info.size==0x2000);
    assert(sidest_configure(side)==1);

    assert(!do_stat("/app0/test.cpk",&info) && info.size==0x2800);
    assert(!do_stat("/app0/plain.bin",&info) && info.size==14);
    int fd=(int)do_open("/app0/test.cpk",0,0); assert(fd>=3);
    assert(!do_fstat(fd,&info) && info.size==0x2800);
    assert(do_lseek(fd,0,2)==0x2800 && do_lseek(fd,0,0)==0);
    unsigned char head[4];
    assert(do_read(fd,head,4)==4 && !memcmp(head,"CPK ",4));
    /* the replacement bytes sit after the real end, found through the patched table */
    char text[32]={0};
    assert(do_pread(fd,text,17,0x2000)==17 && !memcmp(text,"REPLACED-A-LONGER",17));
    assert(do_pread(fd,text,8,0x1800)==8 && !memcmp(text,"ZZZZZ",5)); /* the untouched entry */
    assert(do_pread(fd,text,8,0x2800)==0);
    assert(do_lseek(fd,0x2000,0)==0x2000 && do_read(fd,text,17)==17 && !memcmp(text,"REPLACED-A-LONGER",17));
    assert(!do_close(fd));
    /* a file that is not an archive is read through unchanged, and archives stay read-only */
    fd=(int)do_open("/app0/plain.bin",0,0); assert(fd>=3);
    assert(do_pread(fd,text,14,0)==14 && !memcmp(text,"not an archive",14) && !do_close(fd));
    assert(do_open("/app0/test.cpk",2,0)==-EROFS);
    sidest_configure(NULL);

    assert(!unlink(cpk) && !unlink(plain));
    rm_tree(root);
    puts("Sidest through the guest file layer: open, stat, fstat, lseek, read and pread PASS");
    return 0;
}
