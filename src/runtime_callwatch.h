/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Guest call watch: log calls to chosen guest functions with their arguments (diagnostic, off by
 * default).
 *
 * PES_GUEST_CALLS=<guest hex address>[:<args>][,...] (at most PES_CALLWATCH_MAX entries). <args>
 * has one letter per System V argument register (rdi, rsi, rdx, rcx, r8, r9): 's' prints a C
 * string, 'x' a hex value, '-' skips it. Example, the guest's file loads and its error prints:
 *   PES_GUEST_CALLS=0x1cee670:-s,0x1c24cb0:sss
 * On Windows each address gets an execute hardware breakpoint (DR1..DR3) on every thread; the
 * game's code is never written. This file holds the portable parsing and formatting. */
#ifndef PES_RUNTIME_CALLWATCH_H
#define PES_RUNTIME_CALLWATCH_H

#include <stddef.h>
#include <stdint.h>

#define PES_CALLWATCH_MAX 3
#define PES_CALLWATCH_ARGS 6

typedef struct {
    uint64_t address;                      /* guest address (image offset) */
    char args[PES_CALLWATCH_ARGS + 1];     /* "s", "x" or "-" per argument; NUL-terminated */
} pes_callwatch;

/* Returns the number of entries (1..max), or -1 for an empty or malformed spec. */
int pes_callwatch_parse(const char *spec, pes_callwatch *out, int max);

/* Reads at most n - 1 bytes of a C string at a guest pointer into dst (NUL-terminated).
 * Returns 0 if the memory cannot be read. */
typedef int (*pes_callwatch_reader)(uint64_t pointer, char *dst, size_t n);

/* One log line (no newline): "Guest call 0x<address> from 0x<caller>: rdi=... rsi=...".
 * caller is a guest address (0 if unknown). Returns the length written. */
size_t pes_callwatch_format(char *buf, size_t n, const pes_callwatch *w, const uint64_t args[PES_CALLWATCH_ARGS],
                            uint64_t caller, pes_callwatch_reader read_string);

#endif
