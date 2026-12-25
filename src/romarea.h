/* Where a board's ROM seems to be, worked out without reading the board. Used by
   RomDump and RomDumpUI; include it after same_str() and open_vector(). */

#define MIN_ROM 0x2000UL        /* smallest first guess, and the step for its start */

static int on_board(struct ConfigDev *cd, ULONG a)
{
    return a - (ULONG)cd->cd_BoardAddr < cd->cd_BoardSize;
}

/* Is this the name of a driver that a board's boot code put in RAM? Expansion
   keeps the address of its copy of that code in the last four bytes of the
   ExpansionRom, and the driver's Resident is in there. The copy may have been
   reused, so names are only read where there is memory. */
static int from_boot_code(struct ConfigDev *cd, const char *name)
{
    ULONG p = *(ULONG *)&cd->cd_Rom.er_Reserved0c, i, size;
    struct DiagArea *da = (struct DiagArea *)p;
    if (!(cd->cd_Rom.er_Type & ERTF_DIAGVALID) || !p || (p & 1) || !TypeOfMem((APTR)p))
        return 0;
    size = da->da_Size;
    if (size < sizeof(*da) || !TypeOfMem((APTR)(p + size - 1)))
        return 0;
    for (i = 0; i + sizeof(struct Resident) <= size; i += 2) {
        struct Resident *r = (struct Resident *)(p + i);
        if (r->rt_MatchWord == RTC_MATCHWORD && r->rt_MatchTag == r && r->rt_Name &&
            TypeOfMem((APTR)r->rt_Name) && same_str(r->rt_Name, name))
            return 1;
    }
    return 0;
}

/* Where a board's ROM seems to be, worked out without reading the board. */
struct RomArea {
    ULONG start, end;
    ULONG regs;                 /* where the chips' registers seem to start, or 0 */
};

static void widen(struct ConfigDev *cd, ULONG a, ULONG *lo, ULONG *hi)
{
    if (!on_board(cd, a)) return;
    if (a < *lo) *lo = a;
    if (a > *hi) *hi = a;
}

/* The boot code, the vectors and the names of the board's drivers are in the ROM.
   A driver also keeps a pointer to its chip in its data: the first pointer after
   all of those that is a multiple of 4 KB, or one more for a chip on the odd
   bytes. Without one, take the smallest usual ROM size that covers what is known. */
static void rom_area(struct ConfigDev *cd, struct RomArea *ra)
{
    ULONG base = (ULONG)cd->cd_BoardAddr, lo = 0xFFFFFFFFUL, hi = 0, span, i;
    struct Node *n;
    int pass;

    ra->regs = 0;
    if (cd->cd_Rom.er_Type & ERTF_DIAGVALID)
        widen(cd, base + cd->cd_Rom.er_InitDiagVec, &lo, &hi);
    Forbid();
    for (pass = 0; pass < 2; pass++) {
        for (n = SysBase->DeviceList.lh_Head; n->ln_Succ; n = n->ln_Succ) {
            struct Library *l = (struct Library *)n;
            ULONG vec = open_vector(n);
            if (!vec || !n->ln_Name || (!on_board(cd, vec) && !from_boot_code(cd, n->ln_Name)))
                continue;
            if (!pass) {
                for (i = 6; i <= l->lib_NegSize; i += 6) {
                    UWORD *jmp = (UWORD *)((UBYTE *)n - i);
                    if (*jmp != 0x4EF9) break;
                    widen(cd, *(ULONG *)(jmp + 1), &lo, &hi);
                }
                widen(cd, (ULONG)n->ln_Name, &lo, &hi);
                widen(cd, (ULONG)l->lib_IdString, &lo, &hi);
                continue;
            }
            for (i = sizeof(struct Library); i + 4 <= l->lib_PosSize; i += 2) {
                ULONG v = *(ULONG *)((UBYTE *)n + i);
                if (on_board(cd, v) && !(v & 0xFFE) && v > hi && (!ra->regs || v < ra->regs))
                    ra->regs = v & ~1UL;
            }
        }
    }
    Permit();

    if (!hi) lo = hi = base;
    /* Registers can also come before the ROM, so don't start at the board. */
    ra->start = base + ((lo - base) & ~(MIN_ROM - 1));
    for (span = MIN_ROM; span && ra->start + span <= hi; span <<= 1) ;
    ra->end = ra->regs ? ra->regs : ra->start + span;
    if (ra->end - base > cd->cd_BoardSize) ra->end = base + cd->cd_BoardSize;
}
