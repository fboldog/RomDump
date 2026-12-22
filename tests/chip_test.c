/* Host test for src/chip.h: chip markings to sizes. Run by tests/run.sh. */
#include <stdio.h>
typedef unsigned int ULONG;
typedef unsigned short UWORD;
#include "../src/chip.h"

static const struct { const char *text; int kb, wide; } t[] = {
    { "ST 89115m m27c256b-i2xfi", 32, 0 }, { "M27C256B-12XF1", 32, 0 },
    { "27256-20", 32, 0 }, { "TMS27C512-10JL", 64, 0 }, { "W27C512", 64, 0 },
    { "D2764", 8, 0 }, { "28C64", 8, 0 }, { "2732A", 4, 0 }, { "27C128", 16, 0 },
    { "27C010", 128, 0 }, { "27C100", 128, 0 }, { "M27C1001", 128, 0 },
    { "SST39SF010A", 128, 0 }, { "AM29F040B", 512, 0 }, { "MX27C4000", 512, 0 },
    { "27C1024", 128, 1 }, { "27C400", 512, 1 },
    { "89115", 0, 0 }, { "2745", 0, 0 }, { "foo", 0, 0 }, { "", 0, 0 },
};

int main(void)
{
    int i, bad = 0, n = sizeof(t) / sizeof(t[0]);
    for (i = 0; i < n; i++) {
        UWORD wide;
        int kb = parse_chip(t[i].text, &wide);
        if (kb != t[i].kb || wide != t[i].wide) {
            printf("FAIL \"%s\": %d KB wide %d, expected %d wide %d\n",
                   t[i].text, kb, wide, t[i].kb, t[i].wide);
            bad++;
        }
    }
    printf("chip_test: %d of %d passed\n", n - bad, n);
    return bad != 0;
}
