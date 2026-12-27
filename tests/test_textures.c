/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Textures of later games (title/cusa04957_textures.h, P-006). Synthetic data only; the machine code is run. */
#undef NDEBUG
#include <assert.h>
#include <stddef.h>
#include "title/cusa04957_textures.h"
#ifdef _WIN32
#include <windows.h>
static uint8_t *executable(size_t n) { return VirtualAlloc(NULL, n, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE); }
#else
#include <sys/mman.h>
static uint8_t *executable(size_t n) { return mmap(NULL, n, 7, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); }
#endif

#define IMAGE 0x2976000u

static void fill(uint8_t *p, size_t n) { for (size_t i = 0; i < n; i++) p[i] = (uint8_t)(i * 7 + i / 251); }

/* Three chunks as Football Life writes them: 64 KB packed (size 0), marked as stored, stored without the mark. */
static uint8_t whole[0x10000 + 5000 + 40], file[0x20000];
static void make_file(void) {
    fill(whole, sizeof(whole));
    uLongf n = 0x18000;
    uint32_t at = 24;
    assert(compress2(file + at, &n, whole, 0x10000, 9) == Z_OK && n < 0x10000);
    uint16_t sizes[2] = {(uint16_t)n, 0};
    memcpy(file, sizes, 4); memcpy(file + 4, &at, 4);
    at += (uint32_t)n;
    memcpy(file + at, whole + 0x10000, 5000);
    uint32_t marked = at | 0x80000000u;
    sizes[0] = sizes[1] = 5000;
    memcpy(file + 8, sizes, 4); memcpy(file + 12, &marked, 4);
    at += 5000;
    memcpy(file + at, whole + 0x10000 + 5000, 40);
    sizes[0] = sizes[1] = 40;
    memcpy(file + 16, sizes, 4); memcpy(file + 20, &at, 4);
}

static void test_mip(void) {
    static uint8_t out[sizeof(whole) + 1];
    out[sizeof(whole)] = 0xAA;
    pes_texture_mip(out, file, sizeof(whole));
    assert(!memcmp(out, whole, sizeof(whole)) && out[sizeof(whole)] == 0xAA);
    /* a damaged chunk gives zeros after what could be read, and stays inside its place */
    memset(out, 0xAA, sizeof(out));
    const uint8_t broken[16] = {4, 0, 32, 0, 8, 0, 0, 0, 1, 2, 3, 4};
    pes_texture_mip(out, broken, 32);
    for (int i = 0; i < 32; i++) assert(!out[i]);
    assert(out[32] == 0xAA);
}

static void test_job(void) {
    static uint8_t out[sizeof(whole)], rows[64];
    uint16_t packed;
    uint32_t at;
    memcpy(&packed, file, 2); memcpy(&at, file + 4, 4);
    int32_t left = 4;
    uint32_t next = 0;
    pes_texture_item items[4] = {
        {.to = out, .from = file + at, .size = 0x10000, .stored = packed, .left = &left},
        {.to = out + 0x10000, .from = file + at + packed, .size = 5000, .left = &left},
        {.to = out + 0x10000 + 5000, .from = file + at + packed + 5000, .size = 40, .stored = 40, .left = &left},
        {.to = rows, .from = whole, .size = 25, .to_row = 16, .from_row = 10, .left = &left}, /* rows further apart */
    };
    pes_texture_list list = {.next = &next, .count = 4, .items = items}, *p = &list;
    uint8_t job[0x90] = {0};
    memcpy(job + 0x88, &p, sizeof(p));
    pes_texture_job(job);
    assert(!left && !memcmp(out, whole, sizeof(whole)));
    assert(!memcmp(rows, whole, 10) && !memcmp(rows + 16, whole + 10, 10) && !memcmp(rows + 32, whole + 20, 5) && !rows[10] && !rows[37]);
    pes_texture_job(job); /* an empty list: nothing more is done */
    assert(!left);
}

/* Follows a table entry as the game does, with a `ret` where the game would go on. */
static uint32_t follow(const uint8_t *image, uint32_t table, int entry) {
    int32_t distance;
    memcpy(&distance, image + table + 4 * entry, 4);
    return table + (uint32_t)distance;
}
static uint32_t branch_target(const uint8_t *image, uint32_t at) {
    int32_t distance;
    memcpy(&distance, image + at + 1, 4);
    return at + 5 + (uint32_t)distance;
}

/* Runs the code at `at` with r13, r14, r15 = v and [rsp+0x20], [rsp+0x68] = v; gives back what the registers
 * the game uses for the format hold afterwards. */
typedef struct { uint64_t rbx, rcx, rdx, r8, r10, r12, r13, r14, r15, s20, s68; } After;
static void run(const uint8_t *code, After *a) {
    __asm__ volatile(
        "push %%rbp\n push %%rbx\n push %%r12\n push %%r13\n push %%r14\n push %%r15\n"
        "push %%rax\n sub $0x100,%%rsp\n"
        "mov 0(%%rax),%%rbx\n mov 8(%%rax),%%rcx\n mov 16(%%rax),%%rdx\n mov 24(%%rax),%%r8\n mov 32(%%rax),%%r10\n"
        "mov 40(%%rax),%%r12\n mov 48(%%rax),%%r13\n mov 56(%%rax),%%r14\n mov 64(%%rax),%%r15\n"
        "call *%%rdi\n"
        /* the piece stored relative to the stack pointer inside the call, 8 bytes lower */
        "mov 0x100(%%rsp),%%rax\n"
        "mov %%rbx,0(%%rax)\n mov %%rcx,8(%%rax)\n mov %%rdx,16(%%rax)\n mov %%r8,24(%%rax)\n mov %%r10,32(%%rax)\n"
        "mov %%r12,40(%%rax)\n mov %%r13,48(%%rax)\n mov %%r14,56(%%rax)\n mov %%r15,64(%%rax)\n"
        "mov 0x18(%%rsp),%%rcx\n mov %%rcx,72(%%rax)\n mov 0x60(%%rsp),%%rcx\n mov %%rcx,80(%%rax)\n"
        "add $0x108,%%rsp\n pop %%r15\n pop %%r14\n pop %%r13\n pop %%r12\n pop %%rbx\n pop %%rbp\n"
        : "+a"(a), "+D"(code) : : "rcx", "rdx", "rsi", "r8", "r9", "r10", "r11", "cc", "memory");
}

typedef int(ABI *check_fn)(void *);
typedef void(ABI *job_fn)(void *);

static void test_machine_code(void) {
    uint8_t *image = executable(IMAGE), *before = malloc(IMAGE);
    assert(image && before);
    memcpy(before, image, IMAGE);
    assert(!pes_textures_apply(image, IMAGE) && !memcmp(image, before, IMAGE)); /* another build of the game */
    assert(!pes_textures_apply(image, 1000));
    pes_texture_patches *p = malloc(sizeof(*p));
    assert(p);
    pes_texture_patches_make(p, image);
    assert(p->count == PES_TEXTURE_PATCHES);
    for (unsigned i = 0; i < p->count; i++) {
        for (unsigned k = 0; k < i; k++) /* none on top of another */
            assert(p->patch[i].offset >= p->patch[k].offset + p->patch[k].length || p->patch[k].offset >= p->patch[i].offset + p->patch[i].length);
        memcpy(image + p->patch[i].offset, p->patch[i].replacement, p->patch[i].length);
    }

    /* the header check: 11 becomes 5, everything else stays */
    const check_fn check = (check_fn)(uintptr_t)(image + 0x1c21ad0);
    for (uint16_t format = 0; format < 16; format++) {
        uint8_t head[64] = "FTEX", *at = head;
        uint16_t now;
        memcpy(head + 8, &format, 2);
        assert((check(&at) & 0xFF) == 1 && (check(&at) & 0xFF) == 1);
        memcpy(&now, head + 8, 2);
        assert(now == (format == 11 ? 5 : format));
    }
    uint8_t other[64] = "NOPE", *at = other;
    other[8] = 11;
    assert(!(check(&at) & 0xFF) && other[8] == 11);

    /* the chunk size, read before r14 and r12 */
    static const struct { uint16_t in; uint32_t out; } sizes[] = {{0, 0x10000}, {1, 1}, {0x4000, 0x4000}, {0xFFFF, 0xFFFF}};
    for (size_t i = 0; i < 4; i++) {
        uint16_t row[4] = {0x1234, sizes[i].in, 0x5678, 0x9ABC};
        After a = {.r12 = (uint64_t)(uintptr_t)(row + 2), .r14 = (uint64_t)(uintptr_t)(row + 2), .r13 = ~UINT64_C(0)};
        assert(image[0x1a4671b] == 0xE8 && image[0x1a46c0a] == 0xE8 && image[0x1a46c0f] == 0x90);
        run(image + branch_target(image, 0x1a4671b), &a);
        assert(a.r13 == sizes[i].out);
        a.r13 = ~UINT64_C(0);
        run(image + branch_target(image, 0x1a46c0a), &a);
        assert(a.r13 == sizes[i].out);
    }

    /* the mip loop: r12 = to, r15 = table, r14d = size, then on at 0x1c2225e */
    static uint8_t out[sizeof(whole)];
    image[0x1c2225e] = 0xC3;
    After a = {.r12 = (uint64_t)(uintptr_t)out, .r15 = (uint64_t)(uintptr_t)file, .r14 = sizeof(whole)};
    run(image + 0x1c21f46, &a);
    assert(!memcmp(out, whole, sizeof(whole)));

    /* format 9 becomes the code 0x4005, with the size rounded up to whole blocks */
    for (int i = 0; i < 3; i++) image[pes_texture_formats[i].next] = 0xC3;
    static uint8_t object[0x80];
    a = (After){.r10 = 30, .r8 = 17};
    run(image + follow(image, 0x2972698, 9), &a);
    assert((uint32_t)a.rdx == 0x4005 && (uint32_t)a.r10 == 32 && (uint32_t)a.r8 == 20);
    a = (After){.r12 = 30, .r14 = 17};
    run(image + follow(image, 0x2972734, 9), &a);
    assert((uint32_t)a.rdx == 0x4005 && (uint32_t)a.r12 == 32 && (uint32_t)a.r14 == 20);
    a = (After){.r15 = 30, .r10 = 17, .r14 = (uint64_t)(uintptr_t)object};
    run(image + follow(image, 0x29727c4, 9), &a);
    assert((uint32_t)a.rbx == 0x4005 && object[0x5C] == 5 && object[0x5D] == 0x40 && object[0x68] == 32 && object[0x6A] == 20);

    /* and the codes the right formats of the graphics chip, in the register or place each function uses */
    static const size_t where[8] = {offsetof(After, rcx), offsetof(After, rcx), offsetof(After, s68), offsetof(After, rbx),
                                    offsetof(After, s20), offsetof(After, r14), offsetof(After, r14), offsetof(After, r13)};
    for (int i = 0; i < 8; i++) {
        image[pes_texture_targets[i].next] = 0xC3;
        const struct { uint32_t code, value; } want[3] = {
            {follow(image, pes_texture_targets[i].linear, 5), 0x869027}, {follow(image, pes_texture_targets[i].srgb, 5), 0x869027},
            {follow(image, pes_texture_targets[i].srgb, 3), 0xfac929}};
        for (int k = 0; k < 3; k++) {
            uint32_t got;
            a = (After){0};
            run(image + want[k].code, &a);
            memcpy(&got, (char *)&a + where[i], 4);
            assert(got == want[k].value);
        }
        const uint32_t bc7 = 0xfac029;
        assert(!memcmp(image + pes_texture_targets[i].constant, &bc7, 4));
    }
    assert(follow(image, 0x2975a08, 5) == 0x1ab4b02);

    /* the job, entered where the game enters it */
    uint32_t next = 0;
    int32_t left = 1;
    uint8_t to[8] = {0}, job[0x90] = {0};
    pes_texture_item item = {.to = to, .from = whole, .size = 8, .left = &left};
    pes_texture_list list = {.next = &next, .count = 1, .items = &item}, *l = &list;
    memcpy(job + 0x88, &l, sizeof(l));
    ((job_fn)(uintptr_t)(image + PES_TEXTURE_CODE))(job);
    assert(!left && !memcmp(to, whole, 8));
    free(p); free(before);
}

int main(void) {
    make_file();
    test_mip();
    test_job();
    test_machine_code();
    puts("textures: ok");
    return 0;
}
