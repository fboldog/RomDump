/* RomDumpUI - pick a controller, name its ROM chip, save the ROM.
 *
 * Intuition and GadTools only, Kickstart 2.0 or newer. asl.library is opened
 * for the drawer requester alone, and the program works without it.
 *
 * The list has every autoconfig board that isn't memory, drivers that run from
 * a ROM at a fixed address, and the SCSI and IDE drivers inside Kickstart.
 * Board space is not read until Dump is pressed, and never from the registers of
 * a chip that a driver points to.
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
#include <libraries/configvars.h>
#include <libraries/gadtools.h>
#include <libraries/asl.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <graphics/text.h>

#define VERSTR "1.1"
#define CHUNK    4096UL
#define MAXENTRY 24
#define MAXKB    8192UL

struct ExecBase *SysBase;
struct DosLibrary *DOSBase;
struct Library *ExpansionBase, *IntuitionBase, *GadToolsBase, *AslBase;

#include "gen/uistubs.h"
#include "chip.h"

LONG start(void);

static const char vers[] __attribute__((used)) = "$VER: RomDumpUI " VERSTR " (23.12.2026)";

/* GCC can emit calls to these even with no C library linked. */
__attribute__((used)) void *memset(void *d, int c, unsigned long n)
{
    UBYTE *p = d;
    while (n--) *p++ = (UBYTE)c;
    return d;
}

__attribute__((used)) void *memcpy(void *d, const void *s, unsigned long n)
{
    UBYTE *p = d;
    const UBYTE *q = s;
    while (n--) *p++ = *q++;
    return d;
}

/* RawDoFmt output routine: D0 is the character, A3 the buffer pointer. */
void putch(void);
__asm("  .text\n  .even\n_putch:\n  move.b d0,(a3)+\n  rts\n");

#define FMT(buf, fmt, ...) do { ULONG a_[] = { 0, ##__VA_ARGS__ }; \
    RawDoFmt((STRPTR)(fmt), a_ + 1, putch, (buf)); } while (0)
#define TAGS(...) ((ULONG[]){ __VA_ARGS__, TAG_DONE })

struct Entry {
    struct Node node;           /* ln_Name is what the list shows */
    ULONG base, size;
    ULONG diag;                 /* offset of the boot code or driver, 0 if none */
    ULONG regs;                 /* where its chips' registers seem to start, or 0 */
    UWORD kick;
    char  name[22];             /* leaves room for "-8192.rom" in 30 characters */
    char  info[64];
};

enum { G_LIST, G_INFO, G_CHIP, G_DUAL, G_SIZE, G_PRESET, G_LANE, G_START,
       G_DIR, G_ASL, G_FILE, G_STATUS, G_DUMP, G_QUIT, G_COUNT };
enum { LANE_ALL, LANE_EVEN, LANE_ODD };

static const char *const preset_labels[] = { "32", "64", "128", "256", "512", "Other", NULL };
static const UWORD preset_kb[] = { 32, 64, 128, 256, 512 };
#define PRESET_OTHER 5
static const char *const lane_labels[] = {
    "All bytes", "Even bytes only", "Odd bytes only", NULL };

static struct Entry entries[MAXENTRY];
static int nentries;
static struct List list;

static struct Window *win;
static struct Gadget *gad[G_COUNT];

static struct Entry *cur;
static ULONG kb;                /* total ROM size, 0 while unknown */
static UWORD chip_kb, chip_wide;/* what the chip text means, 0 if nothing */
static int dual, lane, own_start;
static ULONG start_addr;
static char last_chip[64], last_start[12];
static char info_text[64], file_text[40], status_text[96];

/* ---- strings ---- */

static int same_str(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

static void copy_str(char *d, const char *s, int size)
{
    while (--size > 0 && *s) *d++ = *s++;
    *d = 0;
}

static int str_len(const char *s)
{
    int n = 0;
    while (s[n]) n++;
    return n;
}

static int find_bytes(const UBYTE *buf, ULONG len, const char *s)
{
    ULONG i, n = str_len(s);
    if (!n || len < n) return 0;
    for (i = 0; i <= len - n; i++) {
        ULONG k = 0;
        while (k < n && buf[i + k] == (UBYTE)s[k]) k++;
        if (k == n) return 1;
    }
    return 0;
}

static int parse_hex(const char *s, ULONG *out)
{
    ULONG v = 0;
    int n = 0;
    while (*s == ' ') s++;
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

/* ---- finding the devices ---- */

static int in_kick(ULONG a)
{
    return (a >= 0xF80000UL && a < 0x1000000UL) || (a >= 0xE00000UL && a < 0xE80000UL);
}

/* trusted is for names in exec's own list, which can be in a card's ROM. Others
   come from memory that may have been reused, so check where they point. */
static int good_name(const char *s, int trusted)
{
    int i;
    if (!s) return 0;
    for (i = 0; i < 40; i++) {
        if (!trusted && !in_kick((ULONG)(s + i)) && !TypeOfMem((APTR)(s + i))) return 0;
        if (!s[i]) return i > 2;
        if (s[i] < ' ' || s[i] > '~') return 0;
    }
    return 0;
}

static ULONG open_vector(struct Node *n)
{
    UWORD *jmp = (UWORD *)((UBYTE *)n - 6);
    return *jmp == 0x4EF9 ? *(ULONG *)(jmp + 1) : 0;
}

#include "romarea.h"

/* Expansion keeps the address of the board's boot code copy in the last four
   bytes of the ExpansionRom. A driver that runs from RAM is found through the
   Resident in there, without reading the board. */
static const char *diag_name(struct ConfigDev *cd)
{
    ULONG p = *(ULONG *)&cd->cd_Rom.er_Reserved0c, i, size;
    struct DiagArea *da = (struct DiagArea *)p;
    if (!(cd->cd_Rom.er_Type & ERTF_DIAGVALID) || !p || (p & 1) || !TypeOfMem((APTR)p))
        return NULL;
    size = da->da_Size;
    if (size < sizeof(*da) || !TypeOfMem((APTR)(p + size - 1)))
        return NULL;
    for (i = 0; i + sizeof(struct Resident) <= size; i += 2) {
        struct Resident *r = (struct Resident *)(p + i);
        if (r->rt_MatchWord == RTC_MATCHWORD && r->rt_MatchTag == r && good_name(r->rt_Name, 0))
            return r->rt_Name;
    }
    if (da->da_Name && da->da_Name < size && good_name((char *)(p + da->da_Name), 0))
        return (char *)(p + da->da_Name);
    return NULL;
}

static struct Entry *add_entry(const char *name)
{
    struct Entry *e;
    char *c;
    if (nentries == MAXENTRY) return NULL;
    e = &entries[nentries++];
    copy_str(e->name, name, sizeof(e->name));
    for (c = e->name; *c; c++)          /* it becomes a file name */
        if (*c == '/' || *c == ':') *c = '_';
    e->node.ln_Name = e->name;
    e->node.ln_Succ = (struct Node *)&list.lh_Tail;
    e->node.ln_Pred = list.lh_TailPred;
    list.lh_TailPred->ln_Succ = &e->node;
    list.lh_TailPred = &e->node;
    return e;
}

static int in_entry(ULONG a)
{
    int i;
    for (i = 0; i < nentries; i++)
        if (!entries[i].kick && a - entries[i].base < entries[i].size) return 1;
    return 0;
}

static int is_disk_name(const char *s)
{
    return find_bytes((const UBYTE *)s, str_len(s), "scsi") ||
           find_bytes((const UBYTE *)s, str_len(s), "ide");
}

static void find_devices(void)
{
    struct ConfigDev *cd = NULL;
    struct Node *n;

    list.lh_Head = (struct Node *)&list.lh_Tail;
    list.lh_Tail = NULL;
    list.lh_TailPred = (struct Node *)&list.lh_Head;

    while ((cd = (struct ConfigDev *)FindConfigDev(cd, -1, -1))) {
        ULONG base = (ULONG)cd->cd_BoardAddr, size = cd->cd_BoardSize;
        ULONG mfr = cd->cd_Rom.er_Manufacturer, prod = cd->cd_Rom.er_Product;
        char name[41];
        struct Entry *e;
        struct RomArea ra;
        const char *s;
        if ((cd->cd_Rom.er_Type & ERTF_MEMLIST) || (cd->cd_Flags & CDF_SHUTUP) || !size)
            continue;
        name[0] = 0;
        Forbid();
        for (n = SysBase->DeviceList.lh_Head; n->ln_Succ; n = n->ln_Succ)
            if (open_vector(n) - base < size && good_name(n->ln_Name, 1)) {
                copy_str(name, n->ln_Name, sizeof(name));
                break;
            }
        if (!name[0] && (s = diag_name(cd)))
            copy_str(name, s, sizeof(name));
        Permit();
        if (!name[0])
            FMT(name, "board-%ld-%ld", mfr, prod);
        e = add_entry(name);
        if (!e) break;
        e->base = base;
        e->size = size;
        rom_area(cd, &ra);
        e->regs = ra.regs;
        if (cd->cd_Rom.er_Type & ERTF_DIAGVALID) {
            e->diag = cd->cd_Rom.er_InitDiagVec;
            FMT(e->info, "%ld/%ld $%08lx %ldK, boot code +$%04lx",
                mfr, prod, base, size >> 10, e->diag);
        } else {
            FMT(e->info, "%ld/%ld $%08lx %ldK, no boot ROM",
                mfr, prod, base, size >> 10);
        }
    }

    Forbid();
    for (n = SysBase->DeviceList.lh_Head; n->ln_Succ; n = n->ln_Succ) {
        ULONG vec = open_vector(n);
        struct Entry *e;
        if (!vec || TypeOfMem((APTR)vec) || in_entry(vec) || !good_name(n->ln_Name, 1))
            continue;
        if (!in_kick(vec)) {
            /* A card without autoconfig, with its ROM at a fixed address. The
               space at $F00000 is set aside for such ROMs; elsewhere take only
               the 64 KB that the driver runs in. */
            int cart = vec >= 0xF00000UL && vec < 0xF80000UL;
            e = add_entry(n->ln_Name);
            if (!e) break;
            e->base = cart ? 0xF00000UL : vec & ~0xFFFFUL;
            e->size = cart ? 0x80000UL : 0x10000UL;
            e->diag = vec - e->base;
            FMT(e->info, "no autoconfig, driver at $%08lx", vec);
            continue;
        }
        if (!is_disk_name(n->ln_Name))
            continue;
        e = add_entry(n->ln_Name);
        if (!e) break;
        e->kick = 1;
        e->base = vec >= 0xF80000UL ? 0xF80000UL : 0xE00000UL;
        e->size = 0x80000UL;
        FMT(e->info, "in Kickstart, $%08lx %ldK", e->base, e->size >> 10);
    }
    Permit();
}

/* ---- the form ---- */

static void set_gad(int id, ULONG *tags)
{
    GT_SetGadgetAttrsA(gad[id], win, NULL, tags);
}

static void set_text(int id, const char *s)
{
    set_gad(id, TAGS(GTTX_Text, (ULONG)s));
}

#define STATUS(fmt, ...) do { FMT(status_text, fmt, ##__VA_ARGS__); \
    set_text(G_STATUS, status_text); } while (0)

static char *str_of(int id)
{
    return (char *)((struct StringInfo *)gad[id]->SpecialInfo)->Buffer;
}

/* Would this range read the chips' registers? That can freeze the Amiga. */
static int hits_regs(ULONG span)
{
    return cur->regs && start_addr + span > cur->regs;
}

/* A ROM decodes on a multiple of its size, and holds the boot code. */
static void default_start(ULONG span)
{
    if (own_start) return;
    start_addr = cur->base;
    if (!(span & (span - 1)))
        start_addr += cur->diag & ~(span - 1);
}

/* Fits the ROM into the board, before any registers, and shows the result. */
static void recalc(void)
{
    ULONG want = kb, room = 0, span;
    int regs = 0;
    int shift = lane == LANE_ALL ? 10 : 11, i;     /* KB to address space */

    if (cur && kb) {
        while (kb > 1 && (kb << shift) > cur->size) kb >>= 1;
        span = kb << shift;
        default_start(span);
        while (kb > 1 && start_addr - cur->base < cur->size && start_addr < cur->regs && hits_regs(span)) {
            regs = 1;
            kb >>= 1;
            span = kb << shift;
            default_start(span);
        }
        if (start_addr - cur->base < cur->size)
            room = cur->base + cur->size - start_addr;
        if (room && span > room) kb = room >> shift;
    } else if (cur && !own_start) {
        start_addr = cur->base;
    }

    for (i = 0; i < PRESET_OTHER && preset_kb[i] != kb; i++) ;
    set_gad(G_SIZE, TAGS(GTIN_Number, kb));
    set_gad(G_PRESET, TAGS(GTCY_Active, i));
    set_gad(G_LANE, TAGS(GTCY_Active, lane));
    if (cur) FMT(last_start, "%08lx", start_addr);
    else last_start[0] = 0;
    set_gad(G_START, TAGS(GTST_String, (ULONG)last_start));

    if (cur && kb) FMT(file_text, "%s-%ld.rom", (ULONG)cur->name, kb);
    else file_text[0] = 0;
    set_text(G_FILE, file_text);

    if (!cur) STATUS("Select a device.");
    else if (!want) STATUS("Enter the chip type, or set the ROM size.");
    else if (own_start && !room) STATUS("The start address is outside this device.");
    else if (kb && hits_regs(kb << shift))
        STATUS("Chip registers start at $%08lx. Reading them can freeze.", cur->regs);
    else if (regs)
        STATUS("Chip registers follow the ROM, reading %ld KB, not %ld KB.", kb, want);
    else if (kb < want)
        STATUS("%ld KB doesn't fit in the board's space, reading %ld KB.", want, kb);
    else STATUS("Ready: %ld KB.", kb);
}

static void lane_from_chip(void)
{
    lane = (dual || chip_wide || (cur && cur->kick)) ? LANE_ALL : LANE_EVEN;
}

static void size_from_chip(void)
{
    if (chip_kb && !(cur && cur->kick))
        kb = dual ? (ULONG)chip_kb << 1 : chip_kb;
}

/* Takes over typed text. A string gadget left with the mouse sends no message,
   so this runs before every event. */
static void pull(void)
{
    ULONG n;
    if (!same_str(str_of(G_CHIP), last_chip)) {
        copy_str(last_chip, str_of(G_CHIP), sizeof(last_chip));
        chip_kb = parse_chip(last_chip, &chip_wide);
        if (!(cur && cur->kick)) {
            if (!chip_kb) kb = 0;
            size_from_chip();
            lane_from_chip();
        }
        recalc();
        if (!chip_kb && last_chip[0] && !(cur && cur->kick))
            STATUS("Unknown chip type. Set the ROM size by hand.");
        return;
    }
    n = ((struct StringInfo *)gad[G_SIZE]->SpecialInfo)->LongInt;
    if (n != kb) {
        kb = (LONG)n < 0 ? 0 : n > MAXKB ? MAXKB : n;
        recalc();
    }
    if (!same_str(str_of(G_START), last_start)) {
        int bad = str_of(G_START)[0] && !parse_hex(str_of(G_START), &n);
        own_start = cur && str_of(G_START)[0] && !bad;
        if (own_start) start_addr = n;      /* otherwise back to our own value */
        recalc();
        if (bad) STATUS("The start address must be hex, 8 digits at most.");
    }
}

static void select_entry(int i)
{
    struct Node *n = list.lh_Head;
    while (i-- && n->ln_Succ) n = n->ln_Succ;
    if (!n->ln_Succ) return;
    cur = (struct Entry *)n;
    own_start = 0;
    if (cur->kick) kb = cur->size >> 10;
    else size_from_chip();
    lane_from_chip();
    copy_str(info_text, cur->info, sizeof(info_text));
    set_text(G_INFO, info_text);
    recalc();
}

static void pick_drawer(void)
{
    struct FileRequester *fr;
    if (!AslBase) AslBase = (struct Library *)OpenLibrary("asl.library", 37);
    if (!AslBase) {
        STATUS("No asl.library. Type the folder instead.");
        return;
    }
    fr = (struct FileRequester *)AllocAslRequest(ASL_FileRequest, TAGS(
        ASLFR_Window, (ULONG)win, ASLFR_SleepWindow, TRUE,
        ASLFR_TitleText, (ULONG)"Select the output folder",
        ASLFR_InitialDrawer, (ULONG)str_of(G_DIR),
        ASLFR_Flags2, FRF_DRAWERSONLY));
    if (!fr) return;
    if (AslRequest(fr, NULL))
        set_gad(G_DIR, TAGS(GTST_String, (ULONG)fr->fr_Drawer));
    FreeAslRequest(fr);
}

/* ---- the dump ---- */

static int ask_replace(const char *path)
{
    struct EasyStruct es = { sizeof(es), 0, (STRPTR)"RomDumpUI",
        (STRPTR)"%s\nalready exists. Replace it?", (STRPTR)"Replace|Cancel" };
    ULONG args[1];
    args[0] = (ULONG)path;
    return EasyRequestArgs(win, &es, NULL, args) != 0;
}

/* Returns the number of bytes that differed between two reads. Byte reads, so
   the access width is the same on 8- and 16-bit ROMs. */
static ULONG read_rom(UBYTE *out, ULONG len)
{
    static UBYTE again[CHUNK];
    ULONG step = lane == LANE_ALL ? 1 : 2, done = 0, diffs = 0, i;
    volatile UBYTE *base = (volatile UBYTE *)(start_addr + (lane == LANE_ODD ? 1 : 0));
    while (done < len) {
        ULONG n = len - done;
        volatile UBYTE *s;
        if (n > CHUNK) n = CHUNK;
        CacheClearU();
        for (i = 0, s = base; i < n; i++, s += step) out[done + i] = *s;
        CacheClearU();
        for (i = 0, s = base; i < n; i++, s += step) again[i] = *s;
        for (i = 0; i < n; i++)
            if (again[i] != out[done + i]) diffs++;
        base = s;
        done += n;
    }
    return diffs;
}

static int is_blank(const UBYTE *p, ULONG n)
{
    UBYTE c = *p;
    while (n--) if (*p++ != c) return 0;
    return 1;
}

static int same_bytes(const UBYTE *a, const UBYTE *b, ULONG n)
{
    while (n--) if (*a++ != *b++) return 0;
    return 1;
}

static void do_dump(void)
{
    static char path[300];
    ULONG len, span, diffs, half;
    UBYTE *buf;
    BPTR f;
    const char *note;

    if (!cur) { STATUS("Select a device first."); return; }
    if (!kb) { STATUS("Set the ROM size first."); return; }
    len = kb << 10;
    span = lane == LANE_ALL ? len : len << 1;
    /* An unmapped read can hang the machine, so stay inside the device. */
    if (start_addr - cur->base >= cur->size || span > cur->base + cur->size - start_addr) {
        STATUS("That range is outside the device. Not reading it.");
        return;
    }
    if (hits_regs(span)) {
        STATUS("Not reading the chip registers at $%08lx.", cur->regs);
        return;
    }
    if (lane != LANE_ALL && (start_addr & 1)) {
        STATUS("Use an even start address with even or odd bytes.");
        return;
    }
    copy_str(path, str_of(G_DIR), sizeof(path));
    if (!AddPart(path, file_text, sizeof(path))) {
        STATUS("The folder name is too long.");
        return;
    }
    f = Lock(path, ACCESS_READ);
    if (f) {
        UnLock(f);
        if (!ask_replace(path)) { STATUS("Cancelled."); return; }
    }
    buf = (UBYTE *)AllocMem(len, MEMF_PUBLIC);
    if (!buf) { STATUS("Not enough memory for %ld KB.", kb); return; }

    STATUS("Reading %ld KB...", kb);
    diffs = read_rom(buf, len);

    f = Open(path, MODE_NEWFILE);
    if (!f) {
        STATUS("Can't create the file (DOS error %ld).", IoErr());
    } else {
        LONG err = 0;
        if (Write(f, buf, len) != len) err = IoErr();
        if (!Close(f) && !err) err = IoErr();
        half = len >> 1;
        if (err) {
            DeleteFile(path);
            STATUS("Write failed (DOS error %ld). File removed.", err);
        } else {
            if (diffs) note = "Reads differ: not plain ROM!";
            else if (is_blank(buf, len)) note = "All bytes are the same: no ROM here!";
            else if (same_bytes(buf, buf + half, half)) note = "Both halves match: ROM may be smaller.";
            else if (is_blank(buf + half, half)) note = "Upper half is empty.";
            else if (!cur->kick && find_bytes(buf, len, cur->name)) note = "Device name found in it.";
            else note = "Both reads matched.";
            STATUS("Saved %ld KB. %s", kb, (ULONG)note);
        }
    }
    FreeMem(buf, len);
}

/* ---- window ---- */

static struct TextAttr topaz = { (STRPTR)"topaz.font", 8, 0, 0 };

static struct Gadget *make(int kind, int id, struct Gadget *prev, struct NewGadget *ng,
                           int x, int y, int w, int h, const char *label, ULONG flags, ULONG *tags)
{
    ng->ng_LeftEdge = x;
    ng->ng_TopEdge = y;
    ng->ng_Width = w;
    ng->ng_Height = h;
    ng->ng_GadgetText = (STRPTR)label;
    ng->ng_GadgetID = id;
    ng->ng_Flags = flags;
    return gad[id] = (struct Gadget *)CreateGadgetA(kind, prev, ng, tags);
}

static struct Gadget *build(struct Screen *scr, APTR vi, struct TextAttr *ta, int fw, int fh,
                            struct Gadget **glist, int *iw, int *ih)
{
    struct NewGadget ng;
    struct Gadget *g;
    int bl = scr->WBorLeft, bt = scr->WBorTop + scr->Font->ta_YSize + 1;
    int rh = fh + 6, step = rh + 2;
    int lw = fw * 23 + 20, x0 = bl + 6, y0 = bt + 4;
    int rx = x0 + lw + 8, lab = fw * 11 + 8, fx = rx + lab, field = fw * 30;
    int y = y0, full = fx + field - x0;

    memset(&ng, 0, sizeof(ng));
    ng.ng_TextAttr = ta;
    ng.ng_VisualInfo = vi;
    *glist = NULL;
    g = (struct Gadget *)CreateContext(glist);

    g = make(LISTVIEW_KIND, G_LIST, g, &ng, x0, y0, lw, step * 8 - 2, NULL, 0,
             TAGS(GTLV_Labels, (ULONG)&list, GTLV_ShowSelected, 0));
    g = make(TEXT_KIND, G_INFO, g, &ng, rx, y, lab + field, rh, NULL, 0,
             TAGS(GTTX_Text, (ULONG)"No device selected"));
    y += step;
    g = make(STRING_KIND, G_CHIP, g, &ng, fx, y, field, rh, "Chip type", PLACETEXT_LEFT,
             TAGS(GTST_MaxChars, sizeof(last_chip) - 1));
    y += step;
    g = make(CHECKBOX_KIND, G_DUAL, g, &ng, fx, y + (rh - CHECKBOX_HEIGHT) / 2,
             CHECKBOX_WIDTH, CHECKBOX_HEIGHT, "Dual ROM", PLACETEXT_LEFT, TAGS(GTCB_Checked, FALSE));
    y += step;
    g = make(INTEGER_KIND, G_SIZE, g, &ng, fx, y, fw * 8, rh, "Size (KB)", PLACETEXT_LEFT,
             TAGS(GTIN_Number, 0, GTIN_MaxChars, 5));
    g = make(CYCLE_KIND, G_PRESET, g, &ng, fx + fw * 9, y, fw * 13, rh, NULL, 0,
             TAGS(GTCY_Labels, (ULONG)preset_labels, GTCY_Active, PRESET_OTHER));
    y += step;
    g = make(CYCLE_KIND, G_LANE, g, &ng, fx, y, fw * 22, rh, "Read", PLACETEXT_LEFT,
             TAGS(GTCY_Labels, (ULONG)lane_labels, GTCY_Active, LANE_EVEN));
    y += step;
    g = make(STRING_KIND, G_START, g, &ng, fx, y, fw * 12, rh, "Start ($)", PLACETEXT_LEFT,
             TAGS(GTST_MaxChars, sizeof(last_start) - 1));
    y += step;
    g = make(STRING_KIND, G_DIR, g, &ng, fx, y, field - fw * 5, rh, "Folder", PLACETEXT_LEFT,
             TAGS(GTST_MaxChars, 200, GTST_String, (ULONG)"RAM:"));
    g = make(BUTTON_KIND, G_ASL, g, &ng, fx + field - fw * 4 - 4, y, fw * 4 + 4, rh, "...",
             PLACETEXT_IN, NULL);
    y += step;
    g = make(TEXT_KIND, G_FILE, g, &ng, fx, y, field, rh, "File", PLACETEXT_LEFT,
             TAGS(GTTX_Text, (ULONG)"", GTTX_Border, TRUE));
    y += step;
    g = make(TEXT_KIND, G_STATUS, g, &ng, x0, y, full, rh, NULL, 0,
             TAGS(GTTX_Text, (ULONG)"Select a device.", GTTX_Border, TRUE));
    y += step;
    g = make(BUTTON_KIND, G_DUMP, g, &ng, x0, y, fw * 12, rh, "Dump", PLACETEXT_IN, NULL);
    g = make(BUTTON_KIND, G_QUIT, g, &ng, x0 + full - fw * 12, y, fw * 12, rh, "Quit",
             PLACETEXT_IN, NULL);
    *iw = x0 + full + 6 - bl;
    *ih = y + rh + 4 - bt;
    return g;
}

static void event_loop(void)
{
    struct IntuiMessage *m;
    for (;;) {
        WaitPort(win->UserPort);
        while ((m = (struct IntuiMessage *)GT_GetIMsg(win->UserPort))) {
            ULONG class = m->Class;
            UWORD code = m->Code;
            struct Gadget *g = (struct Gadget *)m->IAddress;
            GT_ReplyIMsg(m);
            if (class == IDCMP_CLOSEWINDOW) return;
            if (class == IDCMP_REFRESHWINDOW) {
                GT_BeginRefresh(win);
                GT_EndRefresh(win, TRUE);
                continue;
            }
            if (class != IDCMP_GADGETUP) continue;
            pull();
            switch (g->GadgetID) {
            case G_LIST:
                select_entry(code);
                break;
            case G_DUAL:
                dual = (g->Flags & GFLG_SELECTED) != 0;
                size_from_chip();
                lane_from_chip();
                recalc();
                break;
            case G_PRESET:
                if (code < PRESET_OTHER) {
                    kb = preset_kb[code];
                    recalc();
                } else {
                    ActivateGadget(gad[G_SIZE], win, NULL);
                }
                break;
            case G_LANE:
                lane = code;
                recalc();
                break;
            case G_ASL:
                pick_drawer();
                break;
            case G_DUMP:
                do_dump();
                break;
            case G_QUIT:
                return;
            }
        }
    }
}

static LONG run(void)
{
    struct Screen *scr = (struct Screen *)LockPubScreen(NULL);
    struct Gadget *glist = NULL, *last;
    struct TextAttr *ta;
    APTR vi;
    LONG rc = RETURN_FAIL;
    int iw, ih;

    if (!scr) return rc;
    find_devices();
    lane = LANE_EVEN;
    vi = (APTR)GetVisualInfoA(scr, NULL);
    if (vi) {
        ta = scr->Font;
        last = build(scr, vi, ta, scr->RastPort.TxWidth, ta->ta_YSize, &glist, &iw, &ih);
        if (iw + scr->WBorLeft + scr->WBorRight > scr->Width ||
            ih + scr->WBorTop + ta->ta_YSize + 1 + scr->WBorBottom > scr->Height) {
            FreeGadgets(glist);         /* too big in this font */
            last = build(scr, vi, &topaz, 8, 8, &glist, &iw, &ih);
        }
        if (last)
            win = (struct Window *)OpenWindowTagList(NULL, TAGS(
                WA_Title, (ULONG)"RomDumpUI " VERSTR,
                WA_PubScreen, (ULONG)scr, WA_Left, 20, WA_Top, scr->BarHeight + 1,
                WA_InnerWidth, iw, WA_InnerHeight, ih, WA_AutoAdjust, TRUE,
                WA_Gadgets, (ULONG)glist,
                WA_DragBar, TRUE, WA_DepthGadget, TRUE, WA_CloseGadget, TRUE,
                WA_Activate, TRUE, WA_SmartRefresh, TRUE,
                WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_REFRESHWINDOW | LISTVIEWIDCMP |
                          CYCLEIDCMP | CHECKBOXIDCMP | STRINGIDCMP | BUTTONIDCMP));
        if (win) {
            GT_RefreshWindow(win, NULL);
            if (!nentries) STATUS("No expansion boards or SCSI/IDE drivers found.");
            event_loop();
            CloseWindow(win);
            rc = RETURN_OK;
        }
        FreeGadgets(glist);
        FreeVisualInfo(vi);
    }
    UnlockPubScreen(NULL, scr);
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
    DOSBase = (struct DosLibrary *)OpenLibrary("dos.library", 37);
    ExpansionBase = (struct Library *)OpenLibrary("expansion.library", 0);
    IntuitionBase = (struct Library *)OpenLibrary("intuition.library", 37);
    GadToolsBase = (struct Library *)OpenLibrary("gadtools.library", 37);
    if (DOSBase && ExpansionBase && IntuitionBase && GadToolsBase)
        rc = run();
    if (AslBase) CloseLibrary(AslBase);
    if (GadToolsBase) CloseLibrary(GadToolsBase);
    if (IntuitionBase) CloseLibrary(IntuitionBase);
    if (ExpansionBase) CloseLibrary(ExpansionBase);
    if (DOSBase) CloseLibrary(DOSBase);
    if (wb) {
        Forbid();
        ReplyMsg(wb);
    }
    return rc;
}
