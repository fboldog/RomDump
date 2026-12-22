/* Works out an EPROM, EEPROM or flash size from the text printed on it. */

struct ChipSize { ULONG code; UWORD kb; UWORD wide; };

/* The digits after the family and technology letters. wide marks the parts
   with a 16-bit data bus, which fill both byte lanes with one chip. */
static const struct ChipSize chip_sizes[] = {
    { 16, 2, 0 }, { 32, 4, 0 }, { 64, 8, 0 }, { 128, 16, 0 }, { 256, 32, 0 },
    { 257, 32, 0 }, { 512, 64, 0 },
    { 10, 128, 0 }, { 1, 128, 0 }, { 100, 128, 0 }, { 101, 128, 0 },
    { 301, 128, 0 }, { 1000, 128, 0 }, { 1001, 128, 0 },
    { 210, 128, 1 }, { 1024, 128, 1 },
    { 20, 256, 0 }, { 2, 256, 0 }, { 2000, 256, 0 }, { 2001, 256, 0 },
    { 200, 256, 1 }, { 202, 256, 1 }, { 220, 256, 1 }, { 2048, 256, 1 },
    { 40, 512, 0 }, { 4, 512, 0 }, { 4000, 512, 0 }, { 4001, 512, 0 },
    { 240, 512, 1 }, { 400, 512, 1 }, { 402, 512, 1 }, { 4002, 512, 1 },
    { 4096, 512, 1 },
    { 80, 1024, 0 }, { 801, 1024, 0 }, { 8001, 1024, 0 },
    { 800, 1024, 1 }, { 160, 2048, 1 }
};

static int is_digit(char c) { return c >= '0' && c <= '9'; }
static int is_alpha(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }

/* Size of one chip in KB, or 0 if the text names no known part. Accepts the
   whole marking, e.g. "ST 89115M M27C256B-12XF1". A part with technology
   letters (27C256) wins over bare digits (27256), which can be a date code. */
static UWORD parse_chip(const char *s, UWORD *wide)
{
    int pass, i;
    *wide = 0;
    for (pass = 0; pass < 2; pass++) {
        const char *p;
        for (p = s; *p; p++) {
            const char *q = p + 2;
            ULONG code = 0;
            int letters = 0, digits = 0;
            if (p > s && is_digit(p[-1])) continue;
            if (!((p[0] == '2' && (p[1] == '3' || p[1] == '7' || p[1] == '8' || p[1] == '9')) ||
                  ((p[0] == '3' || p[0] == '4') && p[1] == '9')))
                continue;
            while (is_alpha(*q) && letters < 3) { q++; letters++; }
            if ((letters != 0) == (pass != 0)) continue;
            while (is_digit(*q) && digits < 5) {
                code = (code << 3) + (code << 1) + (ULONG)(*q++ - '0');
                digits++;
            }
            if (digits < 2 || is_digit(*q)) continue;
            for (i = 0; i < (int)(sizeof(chip_sizes) / sizeof(chip_sizes[0])); i++)
                if (chip_sizes[i].code == code) {
                    *wide = chip_sizes[i].wide;
                    return chip_sizes[i].kb;
                }
        }
    }
    return 0;
}
