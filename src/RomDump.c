/* RomDump - report on a controller and dump its ROM or RAM image.
 *
 *   RomDump                         report on every driver that belongs to a
 *                                    card; never touches board space; ends
 *                                    with the dump commands to run
 *   RomDump NAME=x.device           report on this device only
 *   RomDump ADDR=hex LEN=hex TO=RAM:driver.rom   dump that range
 *
 * The dump refuses a range that is not inside RAM or one autoconfig board
 * unless FORCE is given, or that seems to include a chip's registers, and says so
 * when the range is RAM. Each block is read twice and differences counted.
 */
/* AmigaOS enters at the first byte of the first hunk, so this must stay ahead
   of every include: the call stubs are real functions and would land first. */
__asm("  .text\n  jmp _start\n");

#include <exec/execbase.h>
#include <exec/devices.h>
#include <exec/resident.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/rdargs.h>
#include <libraries/configvars.h>

#define VERSTR "1.3"
#define CHUNK  4096UL
#define RAM_MARGIN 0x10000UL
#define ROM_ALIGN  0x10000UL
#define MAXFOUND 16
#define FILLER    256UL        /* this much of one value at the end is not data */

struct ExecBase *SysBase;
struct DosLibrary *DOSBase;
struct Library *ExpansionBase;

#include "gen/stubs.h"

LONG start(void);

static const char vers[] __attribute__((used)) = "$VER: RomDump " VERSTR " (23.12.2026)";
static const char tmpl[] = "NAME/K,ADDR/K,LEN/K,TO/K,FORCE/S";

#define P(fmt, ...) do { ULONG a_[] = { 0, ##__VA_ARGS__ }; VPrintf((STRPTR)fmt, (LONG *)(a_ + 1)); } while (0)

/* GCC can emit calls to this even with no C library linked. */
__attribute__((used)) void *memset(void *d, int c, unsigned long n)
{
    UBYTE *p = d;
    while (n--) *p++ = (UBYTE)c;
    return d;
}

static int parse_hex(const char *s, ULONG *out)
{
    ULONG v = 0;
    int n = 0;
    if (s[0] == '$') s++;
    else if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s += 2;
    for (; *s; s++, n++) {
        char c = *s;
        if (c >= '0' && c <= '9') c -= '0';
        else if (c >= 'a' && c <= 'f') c -= 'a' - 10;
        else if (c >= 'A' && c <= 'F') c -= 'A' - 10;
        else return 0;
        v = (v << 4) | (ULONG)c;
    }
    *out = v;
    return n > 0 && n <= 8;
}

static int same_str(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

static const char *safe_name(const char *s)
{
    return s ? s : "(no name)";
}

/* A driver in the report. lo and hi are its lowest and highest vector. */
struct Found {
    struct Device *d;
    ULONG lo, hi;
};
static struct Found found[MAXFOUND];
static int nfound;

static int in_kick(ULONG a)
{
    return (a >= 0xF80000UL && a < 0x1000000UL) || (a >= 0xE00000UL && a < 0xE80000UL);
}

static ULONG open_vector(struct Node *n)
{
    UWORD *jmp = (UWORD *)((UBYTE *)n - 6);
    return *jmp == 0x4EF9 ? *(ULONG *)(jmp + 1) : 0;
}

#include "romarea.h"

/* Drivers reported without NAME: code on a board, code that a board's boot ROM
   copied to RAM, or code in no RAM, board or Kickstart, so in a ROM at a fixed
   address. */
static int is_card_driver(struct Node *n)
{
    struct ConfigDev *cd = NULL;
    ULONG vec = open_vector(n);
    if (!vec || !n->ln_Name)
        return 0;
    while ((cd = (struct ConfigDev *)FindConfigDev(cd, -1, -1))) {
        if (cd->cd_Rom.er_Type & ERTF_MEMLIST)
            continue;
        if (on_board(cd, vec) || from_boot_code(cd, n->ln_Name))
            return 1;
    }
    return !TypeOfMem((APTR)vec) && !in_kick(vec);
}

static void find_drivers(const char *name)
{
    struct Node *n;
    Forbid();
    for (n = SysBase->DeviceList.lh_Head; n->ln_Succ && nfound < MAXFOUND; n = n->ln_Succ)
        if (name ? (n->ln_Name && same_str(n->ln_Name, name)) : is_card_driver(n))
            found[nfound++].d = (struct Device *)n;
    Permit();
}

static void list_devices(void)
{
    struct Node *n;
    P("Devices in exec's list (data in RAM, Open code):\n");
    Forbid();
    for (n = SysBase->DeviceList.lh_Head; n->ln_Succ; n = n->ln_Succ) {
        P("  %08lx %08lx %s\n", (ULONG)n, open_vector(n), (ULONG)safe_name(n->ln_Name));
    }
    Permit();
}

static void list_resident(void)
{
    ULONG *p = (ULONG *)SysBase->ResModules;
    P("Resident modules outside $F80000-$FFFFFF:\n");
    while (p && *p) {
        if (*p & 0x80000000UL) {
            p = (ULONG *)(*p & 0x7FFFFFFFUL);
            continue;
        }
        if (*p < 0xF80000UL || *p > 0xFFFFFFUL) {
            struct Resident *r = (struct Resident *)*p;
            P("  %08lx v%ld pri %ld %s\n", (ULONG)r, (ULONG)r->rt_Version,
              (ULONG)(LONG)r->rt_Pri, (ULONG)safe_name(r->rt_Name));
        }
        p++;
    }
}

static const char *const lvo_names[] = {
    "Open", "Close", "Expunge", "Reserved", "BeginIO", "AbortIO"
};

static void report_device(struct Device *d, ULONG *lo, ULONG *hi)
{
    struct Library *l = &d->dd_Library;
    UWORD i, count = l->lib_NegSize / 6;
    *lo = 0xFFFFFFFFUL;
    *hi = 0;
    P("\nDevice %s\n", (ULONG)safe_name(l->lib_Node.ln_Name));
    P("  device base %08lx (its data in RAM, not the ROM)\n", (ULONG)d);
    P("  version %ld.%ld  open count %ld  negsize %ld  possize %ld\n",
      (ULONG)l->lib_Version, (ULONG)l->lib_Revision, (ULONG)l->lib_OpenCnt,
      (ULONG)l->lib_NegSize, (ULONG)l->lib_PosSize);
    if (l->lib_IdString)
        P("  id: %s\n", (ULONG)l->lib_IdString);
    P("  Jump table:\n");
    for (i = 0; i < count; i++) {
        UWORD *jmp = (UWORD *)((UBYTE *)d - (i + 1) * 6);
        ULONG vec;
        if (*jmp != 0x4EF9)
            break;
        vec = *(ULONG *)(jmp + 1);
        if (vec && vec < *lo) *lo = vec;   /* the Reserved slot is often 0 */
        if (vec > *hi) *hi = vec;
        if (i < 6)
            P("   -%3ld %08lx %s\n", (ULONG)((i + 1) * 6), vec, (ULONG)lvo_names[i]);
        else
            P("   -%3ld %08lx private\n", (ULONG)((i + 1) * 6), vec);
    }
    if (*hi)
        P("  Driver code: vectors span %08lx - %08lx, %s\n", *lo, *hi,
          (ULONG)(TypeOfMem((APTR)*lo) ? "in RAM" : in_kick(*lo) ? "in Kickstart" : "in a ROM"));
}

/* Is one of the reported drivers' code on this board? A memory board can only
   hold a RAM copy. */
static int holds_driver(struct ConfigDev *cd)
{
    int i;
    if (cd->cd_Rom.er_Type & ERTF_MEMLIST)
        return 0;
    for (i = 0; i < nfound; i++)
        if (found[i].hi && on_board(cd, found[i].lo) && on_board(cd, found[i].hi))
            return 1;
    return 0;
}

/* Returns the number of boards. If addr is set, *inside gets the board holding
   [addr, addr+len) or stays NULL. */
static int walk_boards(int print, ULONG addr, ULONG len, struct ConfigDev **inside)
{
    struct ConfigDev *cd = NULL;
    int n = 0;
    if (print) P("\nAutoconfig boards:\n");
    while ((cd = (struct ConfigDev *)FindConfigDev(cd, -1, -1))) {
        ULONG base = (ULONG)cd->cd_BoardAddr, size = cd->cd_BoardSize;
        n++;
        if (print) {
            P("  mfr %ld prod %ld at %08lx size %08lx serial %08lx\n",
              (ULONG)cd->cd_Rom.er_Manufacturer, (ULONG)cd->cd_Rom.er_Product,
              base, size, cd->cd_Rom.er_SerialNumber);
            P("     type %02lx flags %02lx diagvec %04lx cd_flags %02lx driver %08lx%s\n",
              (ULONG)cd->cd_Rom.er_Type, (ULONG)cd->cd_Rom.er_Flags,
              (ULONG)cd->cd_Rom.er_InitDiagVec, (ULONG)cd->cd_Flags,
              (ULONG)cd->cd_Driver,
              (ULONG)(holds_driver(cd) ? "  <-- driver code here" : ""));
        }
        if (inside && addr >= base && addr - base < size && len <= size - (addr - base))
            *inside = cd;
    }
    if (print && !n) P("  none\n");
    return n;
}

/* A board is worth dumping if it holds the driver or has a boot ROM. Memory
   boards are left out: they would only dump their own RAM. */
static int board_wanted(struct ConfigDev *cd)
{
    if (cd->cd_Rom.er_Type & ERTF_MEMLIST)
        return 0;
    return holds_driver(cd) || (cd->cd_Rom.er_Type & ERTF_DIAGVALID) != 0;
}

static void print_cmd(ULONG addr, ULONG len, const char *to, const char *force)
{
    P("  RomDump ADDR=%08lx LEN=%08lx TO=RAM:%s%s\n", addr, len, (ULONG)to, (ULONG)force);
}

/* The driver may reach past its vectors, so take some room around them and
   keep inside the memory region that holds them. */
static void ram_range(ULONG lo, ULONG hi, ULONG *start, ULONG *end)
{
    struct MemHeader *mh;
    *start = (lo >= RAM_MARGIN ? lo - RAM_MARGIN : 0) & ~(CHUNK - 1);
    *end = (hi + RAM_MARGIN + CHUNK - 1) & ~(CHUNK - 1);
    Forbid();
    for (mh = (struct MemHeader *)SysBase->MemList.lh_Head; mh->mh_Node.ln_Succ;
         mh = (struct MemHeader *)mh->mh_Node.ln_Succ) {
        if (lo >= (ULONG)mh->mh_Lower && lo < (ULONG)mh->mh_Upper) {
            if (*start < (ULONG)mh->mh_Lower) *start = (ULONG)mh->mh_Lower;
            if (*end > (ULONG)mh->mh_Upper) *end = (ULONG)mh->mh_Upper;
            break;
        }
    }
    Permit();
}

/* The range for a driver that is on no board: around it in RAM, or the 64 KB
   blocks of ROM it runs in. Returns 0 if a board holds it. */
static int driver_range(const struct Found *f, ULONG *start, ULONG *end)
{
    struct ConfigDev *holder = NULL;
    if (!f->hi)
        return 0;
    if (TypeOfMem((APTR)f->lo)) {
        ram_range(f->lo, f->hi, start, end);
        return 1;
    }
    walk_boards(0, f->lo, f->hi - f->lo + 1, &holder);
    *start = f->lo & ~(ROM_ALIGN - 1);
    *end = (f->hi + ROM_ALIGN) & ~(ROM_ALIGN - 1);
    return !holder;
}

/* Stays the last thing printed, so the commands end up at the bottom of the
   report. */
static void suggest(void)
{
    struct ConfigDev *cd = NULL;
    struct RomArea ra;
    ULONG start, end, s2, e2;
    int boards = 0, shown = 0, unclaimed = 0, i, j;
    static char ram[] = "driver0.ram", rom[] = "driver0.rom", board[] = "board0.rom";

    while ((cd = (struct ConfigDev *)FindConfigDev(cd, -1, -1)))
        if (board_wanted(cd)) boards++;
    for (i = 0; i < nfound; i++)
        if (driver_range(&found[i], &start, &end) && !TypeOfMem((APTR)found[i].lo)) unclaimed++;

    if (boards) {
        P("\nA board can't be asked where its ROM ends, and reading its chips' registers\n");
        P("can freeze the Amiga. So the board commands below stop at the first registers\n");
        P("a driver points to, or cover only the known code. The dump then tells whether\n");
        P("there may be more. Let the disks go idle first.\n");
    }
    if (unclaimed) {
        P("\nNo RAM or board claims the addresses in the FORCE commands. An unmapped\n");
        P("read can hang the machine.\n");
    }
    P("\nSuggested dump commands:\n");
    for (i = 0; i < nfound; i++) {
        int in_ram = TypeOfMem((APTR)found[i].lo) != 0;
        if (!driver_range(&found[i], &start, &end))
            continue;
        for (j = 0; j < i; j++)         /* drivers can share a ROM */
            if (driver_range(&found[j], &s2, &e2) && s2 == start && e2 == end) break;
        if (j < i)
            continue;
        if (in_ram) {
            P("  the RAM copy of %s, not its ROM:\n", (ULONG)safe_name(found[i].d->dd_Library.lib_Node.ln_Name));
            print_cmd(start, end - start, ram, "");
            if (ram[6] < '9') ram[6]++;
        } else {
            print_cmd(start, end - start, rom, " FORCE");
            if (rom[6] < '9') rom[6]++;
        }
        shown++;
    }
    cd = NULL;
    while ((cd = (struct ConfigDev *)FindConfigDev(cd, -1, -1))) {
        if (!board_wanted(cd))
            continue;
        rom_area(cd, &ra);
        if (ra.regs)
            P("  up to the registers, probably at %08lx:\n", ra.regs);
        else
            P("  a first try, the registers were not found:\n");
        print_cmd(ra.start, ra.end - ra.start, board, "");
        if (board[5] < '9') board[5]++;
        shown++;
    }
    if (!shown)
        P("  none, no driver found and no board has a boot ROM\n");
}

/* Copying a device's data instead of its ROM is an easy mistake: the device's
   address in the report is in RAM. */
static void warn_ram(ULONG addr)
{
    struct Node *n;
    P("NOTE: this range is RAM. The file will not be a copy of a ROM.\n");
    Forbid();
    for (n = SysBase->DeviceList.lh_Head; n->ln_Succ; n = n->ln_Succ)
        if ((ULONG)n == addr) break;
    Permit();
    if (n->ln_Succ)
        P("%08lx is the data of %s. Its code is at %08lx.\nRun RomDump without ADDR to see what to dump.\n",
          addr, (ULONG)safe_name(n->ln_Name), open_vector(n));
}

/* Does the dump hold the whole ROM? tail is where its last run of one value
   starts, for each byte lane on its own. */
static void report_end(struct ConfigDev *board, ULONG regs, ULONG addr, ULONG len, ULONG tail)
{
    ULONG end = addr + len;
    if (len - tail >= FILLER) {
        P("Only filler from %08lx on, so the ROM's contents probably end there.\n", addr + tail);
        return;
    }
    P("The data goes on to the end of the range.\n");
    if (!board || end - (ULONG)board->cd_BoardAddr >= board->cd_BoardSize)
        return;
    if (regs && end >= regs)
        P("The registers probably start there, so this should be all of the ROM.\n");
    else
        P("There may be more. Try twice the LEN, but save your work first: if that\n"
          "reaches the chips' registers, the Amiga can freeze.\n");
}

static LONG dump(ULONG addr, ULONG len, const char *to, LONG force)
{
    struct ConfigDev *board = NULL;
    struct Process *me;
    APTR oldwin;
    UBYTE *a, *b;
    BPTR f;
    ULONG done = 0, diffs = 0, first_diff = 0;
    ULONG tail[2] = { 0, 0 };
    UBYTE last[2] = { 0, 0 };
    struct RomArea ra;
    LONG rc = RETURN_OK;
    int ram;

    ra.regs = 0;
    if (!len) {
        P("LEN must not be 0\n");
        return RETURN_ERROR;
    }
    if (addr + len < addr) {
        P("Range wraps past the end of memory\n");
        return RETURN_ERROR;
    }
    walk_boards(0, addr, len, &board);
    if (!board && !(TypeOfMem((APTR)addr) && TypeOfMem((APTR)(addr + len - 1))) && !force) {
        P("%08lx+%08lx is not inside RAM or a single board. Not reading it.\n", addr, len);
        P("Add FORCE only if you know it is mapped; an unmapped read can hang the machine.\n");
        return RETURN_ERROR;
    }

    if (board && !(board->cd_Rom.er_Type & ERTF_MEMLIST)) {
        rom_area(board, &ra);
        if (ra.regs && addr + len > ra.regs && !force) {
            P("A driver's data points to %08lx, probably its chip's registers. Reading\n", ra.regs);
            P("them can freeze the Amiga. Not reading it without FORCE.\n");
            if (addr < ra.regs)
                P("LEN=%lx stops before them.\n", ra.regs - addr);
            return RETURN_ERROR;
        }
    }

    ram = TypeOfMem((APTR)addr) || TypeOfMem((APTR)(addr + len - 1));
    if (ram)
        warn_ram(addr);
    else if (board && addr == (ULONG)board->cd_BoardAddr && len == board->cd_BoardSize)
        P("NOTE: this is the whole board. If that includes its chips' registers, the\n"
          "Amiga can freeze.\n");

    a = (UBYTE *)AllocMem(CHUNK * 2, MEMF_PUBLIC);
    if (!a) {
        P("Out of memory\n");
        return RETURN_FAIL;
    }
    b = a + CHUNK;
    /* A mistyped volume would otherwise wait on an "insert volume" requester. */
    me = (struct Process *)FindTask(NULL);
    oldwin = me->pr_WindowPtr;
    me->pr_WindowPtr = (APTR)-1L;
    f = Open((STRPTR)to, MODE_NEWFILE);
    me->pr_WindowPtr = oldwin;
    if (!f) {
        PrintFault(IoErr(), (STRPTR)to);
        FreeMem(a, CHUNK * 2);
        return RETURN_FAIL;
    }

    P("Dumping %08lx, %08lx bytes to %s\n", addr, len, (ULONG)to);
    while (done < len) {
        ULONG n = len - done, i;
        volatile UBYTE *src = (volatile UBYTE *)(addr + done);
        if (n > CHUNK) n = CHUNK;
        if (SetSignal(0, 0) & SIGBREAKF_CTRL_C) {
            P("Stopped by CTRL-C, file is partial\n");
            rc = RETURN_WARN;
            break;
        }
        /* Byte reads, so the access width is the same on 8- and 16-bit ROMs. */
        CacheClearU();
        for (i = 0; i < n; i++) a[i] = src[i];
        CacheClearU();
        for (i = 0; i < n; i++) b[i] = src[i];
        for (i = 0; i < n; i++) {
            if (a[i] != b[i]) {
                if (!diffs) first_diff = addr + done + i;
                diffs++;
            }
            if (a[i] != last[i & 1]) {
                last[i & 1] = a[i];
                tail[i & 1] = done + i;
            }
        }
        if (Write(f, a, n) != n) {
            PrintFault(IoErr(), (STRPTR)"Write");
            rc = RETURN_FAIL;
            break;
        }
        done += n;
    }
    Close(f);
    FreeMem(a, CHUNK * 2);

    P("Wrote %08lx bytes\n", done);
    if (diffs) {
        P("WARNING: %ld bytes changed between reads, first at %08lx.\n", diffs, first_diff);
        P("That range is not plain ROM (registers or live RAM).\n");
        if (rc == RETURN_OK) rc = RETURN_WARN;
    } else if (done) {
        P(ram ? "Both reads matched, but this is RAM, not a ROM.\n" : "Both reads matched.\n");
        if (!ram && done == len)
            report_end(board, ra.regs, addr, len, tail[0] > tail[1] ? tail[0] : tail[1]);
    }
    return rc;
}

static LONG run(void)
{
    LONG args[5] = { 0, 0, 0, 0, 0 };
    struct RDArgs *rd;
    const char *name;
    LONG rc = RETURN_OK;

    rd = (struct RDArgs *)ReadArgs((STRPTR)tmpl, args, NULL);
    if (!rd) {
        PrintFault(IoErr(), (STRPTR)"RomDump");
        return RETURN_ERROR;
    }
    name = (const char *)args[0];

    if (args[1] || args[2] || args[3]) {
        ULONG addr, len;
        if (!args[1] || !args[2] || !args[3] ||
            !parse_hex((char *)args[1], &addr) || !parse_hex((char *)args[2], &len)) {
            P("Dump needs ADDR=hex LEN=hex TO=file\n");
            rc = RETURN_ERROR;
        } else {
            rc = dump(addr, len, (const char *)args[3], args[4]);
        }
    } else {
        int i;

        P("RomDump " VERSTR "  Kickstart %ld.%ld\n\n",
          (ULONG)SysBase->LibNode.lib_Version, (ULONG)SysBase->SoftVer);
        list_devices();
        P("\n");
        list_resident();

        find_drivers(name);
        for (i = 0; i < nfound; i++)
            report_device(found[i].d, &found[i].lo, &found[i].hi);
        if (!nfound && name)
            P("\n%s is not in exec's device list.\n", (ULONG)name);
        else if (!nfound)
            P("\nNo driver from a card found. NAME=x.device reports on any device.\n");
        walk_boards(1, 0, 0, NULL);
        suggest();
    }
    FreeArgs(rd);
    return rc;
}

LONG start(void)
{
    struct Process *me;
    struct Message *wb = NULL;
    LONG rc = RETURN_FAIL;

    SysBase = *(struct ExecBase **)4;
    me = (struct Process *)FindTask(NULL);
    if (!me->pr_CLI) {
        WaitPort(&me->pr_MsgPort);
        wb = (struct Message *)GetMsg(&me->pr_MsgPort);
    }
    DOSBase = (struct DosLibrary *)OpenLibrary((STRPTR)"dos.library", 37);
    if (DOSBase) {
        ExpansionBase = (struct Library *)OpenLibrary((STRPTR)"expansion.library", 0);
        if (ExpansionBase) {
            if (!wb) rc = run();
            CloseLibrary(ExpansionBase);
        }
        CloseLibrary((struct Library *)DOSBase);
    }
    if (wb) {
        Forbid();
        ReplyMsg(wb);
    }
    return rc;
}
