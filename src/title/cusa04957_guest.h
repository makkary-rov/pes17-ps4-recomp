/* SPDX-License-Identifier: GPL-2.0-or-later */
/* What native code for CUSA04957 needs to read the game's memory. */
#ifndef PES_TITLE_CUSA04957_GUEST_H
#define PES_TITLE_CUSA04957_GUEST_H

#include <stdint.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#endif

#ifndef ABI
#define ABI __attribute__((sysv_abi))
#endif

/* What the text call reads: the game's string. One of up to 15 characters is held in it, a longer one is
 * pointed to (room above 15 says which). */
typedef struct {
    uint64_t owner;
    union { char held[16]; const char *at; } text;
    uint64_t size, room;
} pes_string;

/* Reads n bytes from a guest address; 0 when they cannot be read (never faults). */
static inline int pes_peek(const void *at, void *out, size_t n) {
#ifdef _WIN32
    SIZE_T got = 0;
    return ReadProcessMemory(GetCurrentProcess(), at, out, n, &got) && got == n;
#else
    if (!at) return 0;
    memcpy(out, at, n);
    return 1;
#endif
}

#endif
