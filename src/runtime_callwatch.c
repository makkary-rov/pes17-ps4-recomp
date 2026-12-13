/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "runtime_callwatch.h"

int pes_callwatch_parse(const char *spec, pes_callwatch *out, int max) {
    if (!spec || !*spec) return -1;
    int count = 0;
    const char *p = spec;
    for (;;) {
        if (count == max) return -1;
        char *end;
        unsigned long long address = strtoull(p, &end, 16);
        if (end == p) return -1;
        pes_callwatch *w = &out[count++];
        w->address = address;
        w->args[0] = 0;
        p = end;
        if (*p == ':') {
            size_t n = 0;
            for (++p; *p && *p != ','; ++p) {
                if (n == PES_CALLWATCH_ARGS || (*p != 's' && *p != 'x' && *p != '-')) return -1;
                w->args[n++] = *p;
            }
            w->args[n] = 0;
        }
        if (!*p) return count;
        if (*p != ',' || !p[1]) return -1;
        ++p;
    }
}

static void append(char *buf, size_t n, size_t *len, const char *fmt, ...) {
    if (*len + 1 >= n) return;
    va_list ap;
    va_start(ap, fmt);
    int wrote = vsnprintf(buf + *len, n - *len, fmt, ap);
    va_end(ap);
    if (wrote < 0) return;
    *len += (size_t)wrote < n - *len ? (size_t)wrote : n - *len - 1;
}

size_t pes_callwatch_format(char *buf, size_t n, const pes_callwatch *w, const uint64_t args[PES_CALLWATCH_ARGS],
                            uint64_t caller, pes_callwatch_reader read_string) {
    static const char *const names[PES_CALLWATCH_ARGS] = {"rdi", "rsi", "rdx", "rcx", "r8", "r9"};
    size_t len = 0;
    if (!n) return 0;
    buf[0] = 0;
    append(buf, n, &len, "Guest call 0x%llx from 0x%llx:", (unsigned long long)w->address, (unsigned long long)caller);
    for (int i = 0; i < PES_CALLWATCH_ARGS && w->args[i]; ++i) {
        if (w->args[i] == 'x') append(buf, n, &len, " %s=0x%llx", names[i], (unsigned long long)args[i]);
        else if (w->args[i] == 's') {
            char text[160];
            if (args[i] && read_string && read_string(args[i], text, sizeof(text))) append(buf, n, &len, " %s=\"%s\"", names[i], text);
            else append(buf, n, &len, " %s=(unreadable 0x%llx)", names[i], (unsigned long long)args[i]);
        }
    }
    return len;
}
