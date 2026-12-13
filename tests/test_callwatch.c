/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <string.h>
#include "runtime_callwatch.h"

static int failures;
#define CHECK(cond) do { if (!(cond)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

static const char text[] = "model/bg/tv/st004/tv_condition.xml";
static int reader(uint64_t pointer, char *dst, size_t n) {
    if (pointer != 0x1000) return 0;
    snprintf(dst, n, "%s", text);
    return 1;
}

int main(void) {
    pes_callwatch w[PES_CALLWATCH_MAX];
    CHECK(pes_callwatch_parse("0x1cee670:-s,0x1c24cb0:sss", w, PES_CALLWATCH_MAX) == 2);
    CHECK(w[0].address == 0x1cee670 && strcmp(w[0].args, "-s") == 0);
    CHECK(w[1].address == 0x1c24cb0 && strcmp(w[1].args, "sss") == 0);
    CHECK(pes_callwatch_parse("1cee670", w, PES_CALLWATCH_MAX) == 1 && w[0].address == 0x1cee670 && w[0].args[0] == 0);
    /* malformed: empty, no address, bad letter, too many arguments, too many entries */
    CHECK(pes_callwatch_parse("", w, PES_CALLWATCH_MAX) == -1);
    CHECK(pes_callwatch_parse(NULL, w, PES_CALLWATCH_MAX) == -1);
    CHECK(pes_callwatch_parse(":s", w, PES_CALLWATCH_MAX) == -1);
    CHECK(pes_callwatch_parse("0x10:q", w, PES_CALLWATCH_MAX) == -1);
    CHECK(pes_callwatch_parse("0x10:sssssss", w, PES_CALLWATCH_MAX) == -1);
    CHECK(pes_callwatch_parse("0x10,0x20,0x30,0x40", w, PES_CALLWATCH_MAX) == -1);
    CHECK(pes_callwatch_parse("0x10,", w, PES_CALLWATCH_MAX) == -1);
    CHECK(pes_callwatch_parse("0x10zz", w, PES_CALLWATCH_MAX) == -1);

    char line[256];
    uint64_t args[PES_CALLWATCH_ARGS] = {0x55, 0x1000, 0x2000, 7, 0, 0};
    CHECK(pes_callwatch_parse("0x1cee670:-sxs", w, PES_CALLWATCH_MAX) == 1);
    size_t len = pes_callwatch_format(line, sizeof(line), &w[0], args, 0x22d7f8a, reader);
    CHECK(strcmp(line, "Guest call 0x1cee670 from 0x22d7f8a: rsi=\"model/bg/tv/st004/tv_condition.xml\" rdx=0x2000 rcx=(unreadable 0x7)") == 0);
    CHECK(len == strlen(line));
    /* a short buffer is cut, still terminated */
    len = pes_callwatch_format(line, 20, &w[0], args, 0, reader);
    CHECK(len == 19 && strlen(line) == 19);

    if (failures) return 1;
    puts("callwatch tests passed");
    return 0;
}
