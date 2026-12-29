/* Nintendo Switch host pieces (libnx homebrew, run through Atmosphère's homebrew loader): what
 * Linux gives os.c, gsthread.c, main.c and crash.c directly.
 *
 * Memory. Game code is arm64 code with 32-bit game pointers, as on Apple silicon: game address x
 * lives at colo_base + x, in a 4 GiB window (colo.h). Horizon places its heap, alias and stack
 * regions at random in the 39-bit address space, so no fixed window is sure to be free: the window
 * is chosen here, at start, among the free 4 GiB-aligned ranges of the ASLR region, and game code
 * finds it through the symbol colo_wbase (tools/befix.py --switch), PC-relative, so the image moves
 * with the window. MEM1 is one shared memory object mapped at all its views (cached 0x80000000,
 * uncached 0xC0000000, physical 0) and at the mirrors around the window that wrapping arithmetic
 * reaches (main.c). Everything else the game reaches (stacks, colo_low_alloc's pool, the hardware
 * register pages) is fresh shared memory mapped where it belongs.
 *
 * Game code. tools/link_switch.py links the game objects with ld.lld into an ELF image at a nominal
 * window (COLO_LINK_BASE) and builds it into the NRO, with the list of its absolute words (very few:
 * code reaches everything PC-relative). colo_horizon_init copies the image into heap memory, moves
 * those words to the chosen window, fills the import slots (the host and C library functions game
 * code calls through a jump in the image) and maps it at its place as process code memory
 * (svcMapProcessCodeMemory, as the system's own loader maps a module), each segment with its
 * protection. The host reaches the game's functions through jumps whose targets are filled here
 * (link_switch.py's game_exports.s).
 *
 * Threads. A game thread is a pthread (libnx) that switches to a stack in the window at once
 * (colo_run_on_stack): game code keeps pointers to its locals in 32 bits. */
#ifdef __SWITCH__
#include "colo.h"
#include <switch.h>
#include "frametap.h"
#include "bottleneck.h"
#include <strings.h>
#include <malloc.h>
#include <errno.h>
#include <pthread.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>
static const char* log_path(const char* ext);   /* (below: this start's log and profile) */

u64 colo_base;
u64 colo_game_lo, colo_game_hi;

/* the window: from 2 GiB below the base (MEM1's mirrors, main.c) to 4 GiB + 32 MiB above it */
#define SPAN_BELOW 0x80000000ull
#define SPAN_ABOVE 0x102000000ull

/* ---------------------------------------------------------------- choosing the window */
typedef struct { u64 lo, hi; } Range;

static Range region(u32 addr_id, u32 size_id)
{
    u64 a = 0, s = 0;
    svcGetInfo(&a, addr_id, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&s, size_id, CUR_PROCESS_HANDLE, 0);
    return (Range){a, a + s};
}
static int overlaps(u64 lo, u64 hi, Range r) { return r.hi > r.lo && lo < r.hi && r.lo < hi; }

/* nothing mapped in [lo, hi) */
static int range_free(u64 lo, u64 hi)
{
    for (u64 a = lo; a < hi;) {
        MemoryInfo mi; u32 pi;
        if (R_FAILED(svcQueryMemory(&mi, &pi, a))) return 0;
        if (mi.type != MemType_Unmapped) return 0;
        u64 end = mi.addr + mi.size;
        if (end <= a) return 0;
        a = end;
    }
    return 1;
}

static VirtmemReservation* window_rv;   /* (colo_horizon_release) */
static void choose_window(void)
{
    Range aslr = region(InfoType_AslrRegionAddress, InfoType_AslrRegionSize);
    Range heap = region(InfoType_HeapRegionAddress, InfoType_HeapRegionSize);
    Range alias = region(InfoType_AliasRegionAddress, InfoType_AliasRegionSize);
    Range stack = region(InfoType_StackRegionAddress, InfoType_StackRegionSize);
    const u64 G4 = 0x100000000ull;
    /* from the top down: the system's own regions start low more often */
    u64 b = (aslr.hi - SPAN_ABOVE) & ~(G4 - 1);
    for (; b >= aslr.lo + SPAN_BELOW && b > G4; b -= G4) {
        u64 lo = b - SPAN_BELOW, hi = b + SPAN_ABOVE;
        if (overlaps(lo, hi, heap) || overlaps(lo, hi, alias) || overlaps(lo, hi, stack)) continue;
        if (!range_free(lo, hi)) continue;
        colo_base = b;
        virtmemLock();
        window_rv = virtmemAddReservation((void*)(uintptr_t)lo, hi - lo);   /* libnx's own mappings go elsewhere */
        virtmemUnlock();
        return;
    }
    colo_fatal("no free 4 GiB window for the game (ASLR %llx-%llx, heap %llx-%llx, alias %llx-%llx, stack %llx-%llx)",
               (unsigned long long)aslr.lo, (unsigned long long)aslr.hi, (unsigned long long)heap.lo, (unsigned long long)heap.hi,
               (unsigned long long)alias.lo, (unsigned long long)alias.hi, (unsigned long long)stack.lo, (unsigned long long)stack.hi);
}

/* ---------------------------------------------------------------- memory in the window
 * Two ways to put memory at an address of ours, and to show one piece of it at several:
 * - shared memory (svcCreateSharedMemory, mapped as often as wanted);
 * - where that is missing (emulators: Citron answers NotImplemented), heap memory handed to the
 *   process as code memory at the address (svcMapProcessCodeMemory, made read/write), and its other
 *   views through svcMapProcessMemory, as the system's own module loader maps a module twice.
 * The first that works for MEM1 is used for everything. */
/* What was mapped, so colo_horizon_release can give it back: a homebrew NRO runs in the Homebrew loader's process, and
 * the next NRO it loads (the other game, or the menu) needs the heap pages and addresses this one took. */
enum { MAP_CODE, MAP_VIEW, MAP_SHARED };
static struct { u8 kind; u64 dst, src, size; Handle h; } maps[256];
static int nmaps;
static void note_map(int kind, u64 dst, u64 src, u64 size, Handle h)
{
    if (nmaps < (int)(sizeof maps / sizeof maps[0])) { maps[nmaps].kind = kind; maps[nmaps].dst = dst; maps[nmaps].src = src; maps[nmaps].size = size; maps[nmaps].h = h; nmaps++; }
    else colo_log("horizon: more mappings than noted: %llx not given back at exit\n", (unsigned long long)dst);
}

static Handle mem1;
static int use_codemem = -1;   /* -1 not decided, 0 shared memory, 1 code memory */
static u64 mem1_at;            /* (code memory) MEM1's first view, which the others map */

static Handle own_process(void)
{
    Handle h = envGetOwnProcessHandle();
    return h == INVALID_HANDLE ? CUR_PROCESS_HANDLE : h;
}

static int map_shared(Handle h, u64 addr, u64 size)
{
    Result rc = svcMapSharedMemory(h, (void*)(uintptr_t)addr, size, Perm_Rw);
    if (R_FAILED(rc)) { colo_log("horizon: cannot map %#llx bytes at %llx (rc %#x)\n", (unsigned long long)size, (unsigned long long)addr, rc); return 0; }
    note_map(MAP_SHARED, addr, 0, size, h);
    return 1;
}

/* Heap memory for code memory: it must be plain heap. Memory the GPU driver has had (the launcher's drawing, before
 * the game: Mesa leaves pages it gave the GPU marked device-shared) cannot become code memory
 * (svcMapProcessCodeMemory: InvalidCurrentMemory); such a block is held aside while another is taken, then freed
 * again for ordinary use. */
static int heap_plain(void* p, u64 size)
{
    for (u64 a = (u64)(uintptr_t)p, end = a + size; a < end;) {
        MemoryInfo mi; u32 pi;
        if (R_FAILED(svcQueryMemory(&mi, &pi, a)) || mi.attr) return 0;
        a = mi.addr + mi.size;
    }
    return 1;
}

static void* plain_alloc(u64 size)
{
    void* aside[64]; int n = 0;
    void* buf = NULL;
    while (n < 64 && (buf = aligned_alloc(0x1000, size)) && !heap_plain(buf, size)) { aside[n++] = buf; buf = NULL; }
    if (n) colo_log("horizon: %d block%s of %#llx bytes the GPU had, passed over\n", n, n == 1 ? "" : "s", (unsigned long long)size);
    while (n) free(aside[--n]);
    return buf;
}

static int map_codemem(u64 addr, u64 size)
{
    void* buf = plain_alloc(size);
    if (!buf) { colo_log("horizon: no heap for %#llx bytes\n", (unsigned long long)size); return 0; }
    memset(buf, 0, size);
    armDCacheFlush(buf, size);
    Handle proc = own_process();
    Result rc = svcMapProcessCodeMemory(proc, addr, (u64)(uintptr_t)buf, size);
    if (R_SUCCEEDED(rc)) rc = svcSetProcessMemoryPermission(proc, addr, size, Perm_Rw);
    if (R_FAILED(rc)) { colo_log("horizon: cannot place %#llx bytes at %llx (rc %#x)\n", (unsigned long long)size, (unsigned long long)addr, rc); return 0; }
    note_map(MAP_CODE, addr, (u64)(uintptr_t)buf, size, 0);
    return 1;
}

int colo_horizon_map_rw(void* addr, size_t size)
{
    size = (size + 0xFFF) & ~(size_t)0xFFF;
    if (use_codemem) return map_codemem((u64)(uintptr_t)addr, size);
    Handle h;
    Result rc = svcCreateSharedMemory(&h, size, Perm_Rw, Perm_R);
    if (R_FAILED(rc)) { colo_log("horizon: no shared memory of %#zx bytes (rc %#x)\n", size, rc); return 0; }
    return map_shared(h, (u64)(uintptr_t)addr, size);   /* (the handle stays: the memory lives as long as the game) */
}

/* another view of MEM1 */
static int map_mem1_view(u64 addr)
{
    if (!use_codemem) return map_shared(mem1, addr, 0x02000000);
    Result rc = svcMapProcessMemory((void*)(uintptr_t)addr, own_process(), mem1_at, 0x02000000);
    if (R_FAILED(rc)) { colo_log("horizon: no view of MEM1 at %llx (rc %#x)\n", (unsigned long long)addr, rc); return 0; }
    note_map(MAP_VIEW, addr, mem1_at, 0x02000000, 0);
    return 1;
}

static void map_mem1(void)
{
    mem1_at = colo_base + MEM1_BASE;
    Result rc = svcCreateSharedMemory(&mem1, 0x02000000, Perm_Rw, Perm_R);
    use_codemem = R_FAILED(rc);
    if (use_codemem) {
        colo_log("horizon: no shared memory (rc %#x): code memory instead\n", rc);
        if (!map_codemem(mem1_at, 0x02000000)) colo_fatal("cannot map MEM1 at 0x80000000 (code memory)");
    } else if (!map_shared(mem1, mem1_at, 0x02000000)) colo_fatal("cannot map MEM1 at 0x80000000");
    if (!map_mem1_view(colo_base + 0xC0000000ull)) colo_log("warning: no uncached view of MEM1\n");
    if (!map_mem1_view(colo_base)) colo_log("warning: no physical view of MEM1\n");
    /* wrapping arithmetic past the window (main.c says why) */
    static const s64 mirrors[] = { -0x80000000ll, -0x40000000ll, 0x100000000ll };
    for (size_t i = 0; i < sizeof mirrors / sizeof mirrors[0]; i++)
        if (!map_mem1_view(colo_base + mirrors[i])) colo_log("warning: no mirror of MEM1 at %+lld\n", (long long)mirrors[i]);
    /* the hardware register pages and the locked cache the game may touch */
    colo_horizon_map_rw(G(0xCC000000), 0x10000);
    colo_horizon_map_rw(G(0xE0000000), 0x10000);
}

/* ---------------------------------------------------------------- the game image */
typedef struct { u8 ident[16]; u16 type, machine; u32 version; u64 entry, phoff, shoff; u32 flags; u16 ehsize, phentsize, phnum, shentsize, shnum, shstrndx; } Elf64Ehdr;
typedef struct { u32 type, flags; u64 offset, vaddr, paddr, filesz, memsz, align; } Elf64Phdr;

/* generated by tools/link_switch.py (build/link/game_switch.s) */
extern const u8 colo_game_elf[], colo_game_elf_end[];
extern const u64 colo_game_link_base;          /* the window the image was linked for */
extern const u64 colo_game_relocs[];           /* the image's absolute words (their link-time addresses) */
extern const u32 colo_game_nrelocs;
extern const u64 colo_game_imp_tab;            /* the image's import slots */
extern void* const colo_imp_addrs[];           /* the host's addresses for them, in the same order */
extern const u32 colo_imp_n;
extern u64 colo_exp_slots[];                   /* the targets of the host's jumps into the image */
extern const u64 colo_exp_addrs[];
extern const u32 colo_exp_n;
extern const u64 colo_game_init_lo, colo_game_init_hi;     /* its constructors */
extern const u64 colo_game_fixups_lo, colo_game_fixups_hi; /* colo_fixups (main.c) */
void* colo_game_fixups_start; void* colo_game_fixups_stop;
extern const u64 colo_game_ctors_lo, colo_game_ctors_hi;   /* colo_ctors: C++ static constructors (XD), run by main.c */
void* colo_game_ctors_start; void* colo_game_ctors_stop;

static void load_game(void)
{
    size_t size = (size_t)(colo_game_elf_end - colo_game_elf);
    const Elf64Ehdr* eh = (const Elf64Ehdr*)colo_game_elf;
    if (size < sizeof *eh || memcmp(eh->ident, "\x7f" "ELF", 4) || eh->machine != 183) colo_fatal("the game image is missing or not arm64");
    u64 lo = ~0ull, hi = 0;
    for (int i = 0; i < eh->phnum; i++) {
        const Elf64Phdr* ph = (const Elf64Phdr*)(colo_game_elf + eh->phoff + (u64)i * eh->phentsize);
        if (ph->type != 1 || !ph->memsz) continue;   /* PT_LOAD */
        if (ph->vaddr < lo) lo = ph->vaddr;
        if (ph->vaddr + ph->memsz > hi) hi = ph->vaddr + ph->memsz;
    }
    lo &= ~0xFFFull; hi = (hi + 0xFFF) & ~0xFFFull;
    const u64 delta = colo_base - colo_game_link_base;
    if (lo >= hi || lo < colo_game_link_base || hi > colo_game_link_base + 0x80000000ull) colo_fatal("the game image's range %llx-%llx is unusable", (unsigned long long)lo, (unsigned long long)hi);

    /* built in heap memory, then handed to the process as code */
    u8* buf = plain_alloc(hi - lo);
    if (!buf) colo_fatal("no memory for the game image (%llu MiB)", (unsigned long long)((hi - lo) >> 20));
    memset(buf, 0, hi - lo);
    for (int i = 0; i < eh->phnum; i++) {
        const Elf64Phdr* ph = (const Elf64Phdr*)(colo_game_elf + eh->phoff + (u64)i * eh->phentsize);
        if (ph->type != 1 || !ph->memsz) continue;
        if (ph->offset + ph->filesz > size) colo_fatal("the game image is truncated");
        memcpy(buf + (ph->vaddr - lo), colo_game_elf + ph->offset, ph->filesz);
    }
    /* its absolute words: those that point into the window move with it */
    const u64 wlo = colo_game_link_base - SPAN_BELOW, whi = colo_game_link_base + SPAN_ABOVE;
    u32 moved = 0;
    for (u32 i = 0; i < colo_game_nrelocs; i++) {
        u64 a = colo_game_relocs[i];
        if (a < lo || a + 8 > hi) continue;
        u64 v; memcpy(&v, buf + (a - lo), 8);
        if (v >= wlo && v < whi) { v += delta; memcpy(buf + (a - lo), &v, 8); moved++; }
    }
    for (u32 i = 0; i < colo_imp_n; i++) {
        u64 v = (u64)(uintptr_t)colo_imp_addrs[i];
        memcpy(buf + (colo_game_imp_tab - lo) + 8 * i, &v, 8);
    }
    armDCacheFlush(buf, hi - lo);

    Handle proc = own_process();
    const u64 at = lo + delta;
    Result rc = svcMapProcessCodeMemory(proc, at, (u64)(uintptr_t)buf, hi - lo);
    if (R_FAILED(rc)) colo_fatal("cannot map the game's code at %llx (svcMapProcessCodeMemory rc %#x)", (unsigned long long)at, rc);
    note_map(MAP_CODE, at, (u64)(uintptr_t)buf, hi - lo, 0);
    for (int i = 0; i < eh->phnum; i++) {
        const Elf64Phdr* ph = (const Elf64Phdr*)(colo_game_elf + eh->phoff + (u64)i * eh->phentsize);
        if (ph->type != 1 || !ph->memsz) continue;
        u64 from = (ph->vaddr & ~0xFFFull) + delta, to = ((ph->vaddr + ph->memsz + 0xFFF) & ~0xFFFull) + delta;
        u32 perm = (ph->flags & 1) ? Perm_Rx : (ph->flags & 2) ? Perm_Rw : Perm_R;   /* PF_X, PF_W */
        rc = svcSetProcessMemoryPermission(proc, from, to - from, perm);
        if (R_FAILED(rc)) colo_fatal("cannot protect the game's code at %llx (rc %#x)", (unsigned long long)from, rc);
        if (ph->flags & 1) armICacheInvalidate((void*)(uintptr_t)from, to - from);
    }
    colo_game_lo = at; colo_game_hi = hi + delta;
    for (u32 i = 0; i < colo_exp_n; i++) colo_exp_slots[i] = colo_exp_addrs[i] + delta;
    colo_game_fixups_start = (void*)(uintptr_t)(colo_game_fixups_lo ? colo_game_fixups_lo + delta : 0);
    colo_game_fixups_stop = (void*)(uintptr_t)(colo_game_fixups_hi ? colo_game_fixups_hi + delta : 0);
    colo_game_ctors_start = (void*)(uintptr_t)(colo_game_ctors_lo ? colo_game_ctors_lo + delta : 0);
    colo_game_ctors_stop = (void*)(uintptr_t)(colo_game_ctors_hi ? colo_game_ctors_hi + delta : 0);
    colo_log("horizon: %s, window at %llx, game image %llx-%llx (%llu KiB), %u of %u words moved, %u imports, %u exports\n",
             COLO_XD ? "xd" : "colosseum", (unsigned long long)colo_base, (unsigned long long)colo_game_lo, (unsigned long long)colo_game_hi,
             (unsigned long long)((hi - lo) >> 10), moved, colo_game_nrelocs, colo_imp_n, colo_exp_n);
    for (u64 p = colo_game_init_lo + delta; colo_game_init_lo && p < colo_game_init_hi + delta; p += 8) (*(void (**)(void))(uintptr_t)p)();
}

void colo_horizon_init(void)
{
    mkdir(COLO_SWITCH_DIR, 0755);
    /* Texture copies are not written back into the game's memory on the Switch (sms_gx writes them back for games
     * that read them; Colosseum was played for hours on the console without): each cost an encoding draw and a
     * read that the driver does on the CPU with the GPU drained. settings.txt can turn it back on (=1). */
    setenv("SMS_GX_COPY_WRITEBACK", "0", 0);
    /* TEV programs are cheaper on Maxwell (port patches 167, 169: the same bits; Colosseum's arena floor
     * ~25 % less GPU time on HW). Both games; settings.txt can turn each off (=0). patch 170 (SMS_GX_TEX_AFFINE): fseq with
     * z=1 passes on both seeds, Citron battle A/B 271 frames bit-identical. */
    setenv("SMS_GX_TEV_CONVERT", "1", 0);
    setenv("SMS_GX_IND_FLOAT", "1", 0);
    setenv("SMS_GX_TEX_AFFINE", "1", 0);
    choose_window();
    map_mem1();
    load_game();
    /* the renderer's view of MEM1 (its default is the address with no window) */
    extern void GXPC_SetMemoryWindow(void* base, u32 size);
    GXPC_SetMemoryWindow(G(MEM1_BASE), MEM1_SIZE);
}

/* Before an exit from the launcher (the other game, or back to the menu), with no game thread running: everything
 * colo_horizon_init mapped back to how it was, newest first (MEM1's views before MEM1). Left mapped, the loader's next
 * NRO crashed at once: its heap pages were still the game's code memory. */
void colo_horizon_release(void)
{
    Handle proc = own_process();
    int bad = 0;
    fprintf(stderr, "horizon: giving back %d mappings\n", nmaps); fflush(stderr);
    for (int i = nmaps - 1; i >= 0; i--) {
        Result rc = 0;
        if (maps[i].kind == MAP_VIEW) rc = svcUnmapProcessMemory((void*)(uintptr_t)maps[i].dst, proc, maps[i].src, maps[i].size);
        else if (maps[i].kind == MAP_CODE) {
            svcSetProcessMemoryPermission(proc, maps[i].dst, maps[i].size, Perm_Rw);
            rc = svcUnmapProcessCodeMemory(proc, maps[i].dst, maps[i].src, maps[i].size);
        } else {
            rc = svcUnmapSharedMemory(maps[i].h, (void*)(uintptr_t)maps[i].dst, maps[i].size);
            int more = 0;   /* (MEM1's views share one handle: closed after the last of them) */
            for (int j = 0; j < i; j++) more |= maps[j].kind == MAP_SHARED && maps[j].h == maps[i].h;
            if (!more) svcCloseHandle(maps[i].h);
        }
        if (R_FAILED(rc)) { bad++; colo_log("horizon: cannot give back %llx (%#llx bytes, kind %d): rc %#x\n", (unsigned long long)maps[i].dst, (unsigned long long)maps[i].size, maps[i].kind, rc); }
    }
    mem1 = 0;
    if (window_rv) { virtmemLock(); virtmemRemoveReservation(window_rv); virtmemUnlock(); window_rv = NULL; }
    colo_log("horizon: %d mappings given back%s\n", nmaps - bad, bad ? " (some failed)" : "");
    /* what the next NRO needs plain: the loader reads it into the start of the heap, where this NRO was, and maps it as
     * code (hbloader error 2347-0018 when a page is not plain heap). This NRO's heap starts after it (envGetHeapOverride
     * is not public: the heap region's start and this NRO's own image end tell it). Pages not plain heap there, logged. */
    {
        MemoryInfo mi; u32 pi;
        u64 a0 = 0, sz = 0;
        svcGetInfo(&a0, InfoType_HeapRegionAddress, CUR_PROCESS_HANDLE, 0);
        svcGetInfo(&sz, InfoType_HeapRegionSize, CUR_PROCESS_HANDLE, 0);
        int odd = 0;
        for (u64 a = a0, end = a0 + 0x4000000ull; a < end && odd < 24;) {
            if (R_FAILED(svcQueryMemory(&mi, &pi, a))) break;
            if (mi.attr || (mi.type & 0xFF) != MemType_Heap) {
                fprintf(stderr, "horizon: at exit, heap +%#llx size %#llx: type %#x attr %#x perm %#x\n", (unsigned long long)(mi.addr - a0),
                        (unsigned long long)mi.size, mi.type, mi.attr, mi.perm);
                odd++;
            }
            if (mi.addr + mi.size <= a) break;
            a = mi.addr + mi.size;
        }
        fprintf(stderr, "horizon: at exit, heap region %llx (+%#llx): %d ranges not plain heap in its first 64 MiB\n", (unsigned long long)a0, (unsigned long long)sz, odd);
        fflush(stderr);
    }
    nmaps = 0;
}

/* ---------------------------------------------------------------- running on a stack in the window */
/* fn's argument in x0, sp 16-byte aligned. x19 (callee-saved) keeps the thread's own sp. */
__attribute__((noinline)) static void* call_on(void* top, void* (*fn)(void*), void* arg)
{
    register void* x0 __asm__("x0") = arg;
    __asm__ volatile(
        "mov x19, sp\n\t"
        "mov sp, %[top]\n\t"
        "blr %[fn]\n\t"
        "mov sp, x19"
        : "+r"(x0)
        : [top] "r"(top), [fn] "r"(fn)
        : "x1", "x2", "x3", "x4", "x5", "x6", "x7", "x8", "x9", "x10", "x11", "x12", "x13", "x14", "x15", "x16", "x17", "x18", "x19", "x30",
          "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7", "v16", "v17", "v18", "v19", "v20", "v21", "v22", "v23", "v24", "v25",
          "v26", "v27", "v28", "v29", "v30", "v31", "memory", "cc");
    return x0;
}

typedef struct StackRun { jmp_buf jb; struct StackRun* outer; } StackRun;
static __thread StackRun* t_run;

void* colo_run_on_stack(gptr stack, u32 size, void* (*fn)(void*), void* arg)
{
    StackRun run;
    run.outer = t_run;
    void* volatile ret = NULL;
    if (setjmp(run.jb) == 0) {
        t_run = &run;
        ret = call_on((void*)(((uintptr_t)G(stack) + size) & ~(uintptr_t)15), fn, arg);
    }
    t_run = run.outer;
    return ret;
}

void colo_thread_exit(void)
{
    if (t_run) longjmp(t_run->jb, 1);
    pthread_exit(NULL);
}

/* ---------------------------------------------------------------- coroutines */
/* colo_ctx_swap(from, to): save the callee-saved registers (x19-x30, d8-d15) on the stack, store
 * sp in from, load to's. */
__asm__(
    ".text\n"
    ".p2align 2\n"
    ".globl colo_ctx_swap\n"
    ".type colo_ctx_swap, %function\n"
    "colo_ctx_swap:\n"
    "  sub sp, sp, #160\n"
    "  stp x19, x20, [sp, #0]\n  stp x21, x22, [sp, #16]\n  stp x23, x24, [sp, #32]\n"
    "  stp x25, x26, [sp, #48]\n  stp x27, x28, [sp, #64]\n  stp x29, x30, [sp, #80]\n"
    "  stp d8, d9, [sp, #96]\n  stp d10, d11, [sp, #112]\n  stp d12, d13, [sp, #128]\n  stp d14, d15, [sp, #144]\n"
    "  mov x9, sp\n  str x9, [x0]\n"
    "  ldr x9, [x1]\n  mov sp, x9\n"
    "  ldp x19, x20, [sp, #0]\n  ldp x21, x22, [sp, #16]\n  ldp x23, x24, [sp, #32]\n"
    "  ldp x25, x26, [sp, #48]\n  ldp x27, x28, [sp, #64]\n  ldp x29, x30, [sp, #80]\n"
    "  ldp d8, d9, [sp, #96]\n  ldp d10, d11, [sp, #112]\n  ldp d12, d13, [sp, #128]\n  ldp d14, d15, [sp, #144]\n"
    "  add sp, sp, #160\n"
    "  ret\n"
    /* a new context's first switch returns here, with the function in x19, its argument in x20 */
    ".globl colo_ctx_start\n"
    "colo_ctx_start:\n"
    "  mov x0, x20\n"
    "  blr x19\n"
    "  brk #1\n");
extern char colo_ctx_start[];

void colo_ctx_make(ColoCtx* c, gptr stack, u32 size, void (*fn)(void*), void* arg)
{
    uintptr_t top = ((uintptr_t)G(stack) + size) & ~(uintptr_t)15;
    u64* sp = (u64*)(top - 160);
    memset(sp, 0, 160);
    sp[0] = (u64)(uintptr_t)fn;                 /* x19 */
    sp[1] = (u64)(uintptr_t)arg;                /* x20 */
    sp[11] = (u64)(uintptr_t)colo_ctx_start;    /* x30: the first switch's return */
    c->sp = sp;
}

/* ---------------------------------------------------------------- what newlib lacks */
#include <unistd.h>
#include <fcntl.h>
static pthread_mutex_t pread_lock = PTHREAD_MUTEX_INITIALIZER;
ssize_t pread(int fd, void* buf, size_t n, off_t off)
{
    pthread_mutex_lock(&pread_lock);
    ssize_t r = lseek(fd, off, SEEK_SET) < 0 ? -1 : read(fd, buf, n);
    pthread_mutex_unlock(&pread_lock);
    return r;
}
uid_t getuid(void) { return 0; }
/* what Mesa's shader cache asks (deps/mesa: switch/mesa-shader-cache.patch): one user, no password
 * database; its directory comes from XDG_CACHE_HOME (main.c) */
#include <pwd.h>
uid_t geteuid(void) { return 0; }
long sysconf(int name) { (void)name; errno = EINVAL; return -1; }
int getpwuid_r(uid_t uid, struct passwd* pwd, char* buf, size_t len, struct passwd** result)
{
    (void)uid; (void)pwd; (void)buf; (void)len;
    *result = NULL;
    return ENOENT;
}

/* ---------------------------------------------------------------- the C library's variadic functions
 * Game code calls them with Apple's convention (every variadic argument in an 8-byte stack slot,
 * tools/befix.py --switch); an AAPCS64 va_list whose register areas are used up reads exactly those
 * (tools/link.py renames the calls to these). */
#define APPLE_VA(ap, last) va_list ap; va_start(ap, last); ap.__gr_offs = 0; ap.__vr_offs = 0
int colo_a_printf(const char* fmt, ...) { APPLE_VA(ap, fmt); int r = vfprintf(stderr, fmt, ap); va_end(ap); return r; }
int colo_a_sprintf(char* b, const char* fmt, ...) { APPLE_VA(ap, fmt); int r = vsprintf(b, fmt, ap); va_end(ap); return r; }
int colo_a_snprintf(char* b, size_t n, const char* fmt, ...) { APPLE_VA(ap, fmt); int r = vsnprintf(b, n, fmt, ap); va_end(ap); return r; }
int colo_a_fprintf(FILE* f, const char* fmt, ...) { APPLE_VA(ap, fmt); int r = vfprintf(f, fmt, ap); va_end(ap); return r; }
int colo_a_sscanf(const char* s, const char* fmt, ...) { APPLE_VA(ap, fmt); int r = vsscanf(s, fmt, ap); va_end(ap); return r; }

/* ---------------------------------------------------------------- time and cores */
/* XD's file decompression in time slices (its decomp patch 95-switch-fsys-decompress-slices): the background task
 * stops at a block once COLO_FSYS_SLICE_MS (3; 0: no limit) went by in this call, and goes on in the next frame. The
 * port's disc reads finish at once, so a whole file was decompressed in one frame (60-100 ms frames in XD's field). */
/* Colosseum's own way further down (colo_lzss_slice_*). */
/* XD's MusyX without the DSP's cycle budget (its decomp patch 96-switch-dsp-no-cycle-budget): the port mixes on the
 * CPU. COLO_DSP_BUDGET=1 keeps the console's budget */
int colo_dsp_budget(void)
{
    static int on = -1;
    if (on < 0) { const char* e = getenv("COLO_DSP_BUDGET"); on = e && e[0] == '1'; }
    return on;
}
extern u32 VIGetRetraceCount(void);
/* The time a frame gives to files: COLO_FSYS_SLICE_MS (3; 0: no limit), and while a menu is on the screen (its picture
 * stands still, menuanim.c) COLO_FSYS_MENU_MS (8). While no window of it moves either, between two menus, three times
 * that (24): leaving a menu XD reads its whole place again, 53 files and 72 ms of decompressing, and nothing moves on
 * the screen until they are there (user, 2026-12-26: opening was fast, closing was not). */
extern int colo_menu_anim_shown(void);
extern int colo_menu_anim_still(void);
static s64 fsys_budget(void)
{
    static s64 field = -1, menu;
    if (field < 0) {
        const char* e = getenv("COLO_FSYS_SLICE_MS");
        field = (s64)((e ? atof(e) : 3.0) * 1e6);
        e = getenv("COLO_FSYS_MENU_MS");
        menu = (s64)((e ? atof(e) : 8.0) * 1e6);
        if (field <= 0 || menu < field) menu = field;
    }
    return !colo_menu_anim_shown() ? field : colo_menu_anim_still() ? 3 * menu : menu;
}
static u64 fsys_t0;
static s64 fsys_spent, fsys_last;   /* this retrace's decompression so far: the calls before, and the one running */
static u32 fsys_retrace;
void colo_fsys_slice_start(void)
{
    const u32 r = VIGetRetraceCount();
    if (r != fsys_retrace) { fsys_retrace = r; fsys_spent = 0; } else fsys_spent += fsys_last;
    fsys_last = 0;
    fsys_t0 = armGetSystemTick();
}
volatile unsigned colo_fsys_cuts;   /* slices cut off: host/bottleneck.c's "bn: load" lines show them */
int colo_fsys_slice_over(void)
{
    const s64 ns = fsys_budget();
    fsys_last = (s64)armTicksToNs(armGetSystemTick() - fsys_t0);
    const int over = ns > 0 && fsys_last > ns;
    if (over) colo_fsys_cuts++;
    return over;
}

/* The games' file tasks in several turns a frame (decomp patches 9986-switch-fsys-turns and XD's
 * 9993-switch-fsys-turns). Both games move a file one step on at each turn of a task that runs once a frame (asked
 * for, read, decompressed, handed over, the next one asked for), so a file took a frame or two however small it was:
 * Colosseum's bag 28 frames for 15 files (18 ms of decompressing), XD's menus 23-74 frames for 30-73 ms (console,
 * 2026-12-26). The task asks here after each turn whether to take another one now: the reads asked for are waited for
 * (half a millisecond; a card that takes longer ends the frame's turns) and their results delivered. Returns 0: no
 * more turns this frame (COLO_FSYS_TURNS of them taken, 64; 1: one a frame, as the games do; or this frame's time for
 * files spent, fsys_budget), 2: a read came in, 1: take another turn if the last one changed anything. */
int colo_dvd_async_wait(unsigned us);
void colo_poll(void);
volatile unsigned colo_fsys_turns;   /* extra turns taken */
int colo_fsys_turn_again(int done)
{
    static int max = -1;
    static u64 t0;
    if (max < 0) { const char* e = getenv("COLO_FSYS_TURNS"); max = e ? atoi(e) : 64; }
    s64 ns = fsys_budget();
    if (ns <= 0) ns = 8000000;   /* (no limit on a file's decompression still ends the frame's turns) */
    if (done >= 2) colo_fsys_turns++;   /* (the turn before this call was an extra one) */
    if (done >= max) return 0;
    const u64 now = armGetSystemTick();
    if (done <= 1) t0 = now;
    s64 spent = (s64)armTicksToNs(now - t0);
    if (VIGetRetraceCount() == fsys_retrace) spent += fsys_spent + fsys_last;
    if (spent > ns) return 0;
    const int reads = colo_dvd_async_wait(500);
    if (reads == 1) return 0;
    colo_poll();
    return reads ? 2 : 1;
}

/* Colosseum's decode job (decomp patch 45-switch-lzss-job-slices): COLO_FSYS_SLICE_MS (3; 0: no limit) of decoding
 * a retrace, over all the job's turns in it: the game runs the job several times a frame. colo_lzss_slice_wait: this
 * retrace's slice is used up, the job leaves its turn at once; 50 ms after the cut it goes on whatever the retrace
 * count says (a caller that waits for the job without a retrace in between must not wait forever). */
static u64 lzss_t0, lzss_cut;
static s64 lzss_spent, lzss_last;
static u32 lzss_retrace;
static s64 lzss_ns(void) { return fsys_budget(); }
void colo_lzss_slice_start(void)
{
    const u32 r = VIGetRetraceCount();
    if (r != lzss_retrace) { lzss_retrace = r; lzss_spent = 0; } else lzss_spent += lzss_last;
    lzss_last = 0;
    lzss_t0 = armGetSystemTick();
}
int colo_lzss_slice_over(void)
{
    const s64 ns = lzss_ns();
    if (ns <= 0) return 0;
    const u64 now = armGetSystemTick();
    lzss_last = (s64)armTicksToNs(now - lzss_t0);
    if (lzss_spent + lzss_last <= ns) return 0;
    colo_fsys_cuts++;
    lzss_cut = now;
    return 1;
}
/* Colosseum's decode jobs in its file task's own turn instead of a task of their own (decomp patch
 * 9986-switch-fsys-turns); COLO_FSYS_JOB_INLINE=0: the game's way */
int colo_job_inline(void)
{
    static int on = -1;
    if (on < 0) { const char* e = getenv("COLO_FSYS_JOB_INLINE"); on = !(e && e[0] == '0'); }
    return on;
}
int colo_lzss_slice_wait(void)
{
    const s64 ns = lzss_ns();
    if (ns <= 0 || VIGetRetraceCount() != lzss_retrace || lzss_spent + lzss_last <= ns) return 0;
    if ((s64)armTicksToNs(armGetSystemTick() - lzss_cut) < 50000000ll) return 1;
    lzss_spent = 0; lzss_last = 0;
    return 0;
}

/* XD's modelShadowRender (decomp-patches-xd 98): wait for last frame's shadow and its model before drawing the shadow
 * again? Without the waits the game rewrites a model's commands before the GX thread has played them: thousands of
 * "unknown FIFO opcode" a run, the picture broken in Gateon Port and at loads (2026-12-08: 2727-9186 a run without,
 * 0 with). With copies of the lists (SMS_GX_DL_SNAP, the default) only the model's token: the shadow's alone still
 * flickered on HW, the model's alone gave 0 errors and 60 fps (2026-12-13). COLO_SHADOW_WAIT (tests): 0 none, 1 both,
 * 2 the shadow's token only, 3 the model's only. */
int colo_xd_shadow_wait(void)
{
    static int on = -1;
    if (on < 0) {
        const char* e = getenv("COLO_SHADOW_WAIT");
        const char* snap = getenv("SMS_GX_DL_SNAP");
        on = e && e[0] >= '0' && e[0] <= '3' ? e[0] - '0' : (snap && snap[0] == '0' ? 1 : 3);
    }
    return on;
}

void colo_sleep_until(const struct timespec* t)
{
    for (;;) {
        struct timespec now; clock_gettime(CLOCK_MONOTONIC, &now);
        s64 ns = (s64)(t->tv_sec - now.tv_sec) * 1000000000ll + (t->tv_nsec - now.tv_nsec);
        if (ns <= 0) return;
        svcSleepThread(ns);
    }
}

void colo_horizon_set_core(int core)
{
    if (core < 0 || core > 2) return;
    Result rc = svcSetThreadCoreMask(CUR_THREAD_HANDLE, core, 1u << core);
    if (R_FAILED(rc)) colo_log("horizon: thread to core %d failed (rc %#x)\n", core, rc);
}

/* ---------------------------------------------------------------- the threads, and where they end (Close Game)
 * Close Game back to the Orre Launcher (below, colo_switch_close_game) needs every thread gone: the Homebrew loader
 * loads the next NRO into this same process. No thread can be ended from outside, so each ends itself: with `closing`
 * set, every wait (condition variable, sleep, waiting on a handle: all linked with --wrap, tools/link_switch.py) ends
 * the thread that is in it, and the main thread does the taking apart instead. */
#define TH_MAX 256
static struct { Handle h; void* mirror; void* stack; u32* volatile cv; } th[TH_MAX];
static Mutex th_lock;
static int th_lost;                 /* a thread not noted: no way back to the launcher then */
static __thread int th_slot;        /* 1 + this thread's place in th */
static volatile int closing, main_in;
static u32* volatile main_cv;       /* the condition variable the main thread waits on */
static void close_finish(void);
void __real_svcSleepThread(s64 ns);
Result __real_svcWaitSynchronization(s32* index, const Handle* handles, s32 count, u64 timeout);
Result __real_condvarWaitTimeout(CondVar* c, Mutex* m, u64 timeout);
Result __real_threadClose(Thread* t);

static void close_point(Mutex* held)
{
    if (!closing) return;
    const int is_main = threadGetCurHandle() == envGetMainThreadHandle();
    if (is_main && main_in) return;   /* (the one taking apart) */
    if (held) mutexUnlock(held);
    if (is_main) close_finish();
    svcExitThread();
}
static u32* volatile* cv_slot(void)
{
    const Handle me = threadGetCurHandle();
    if (me == envGetMainThreadHandle()) return &main_cv;
    if (!th_slot) {
        mutexLock(&th_lock);
        for (int i = 0; i < TH_MAX; i++) if (th[i].h == me) { th_slot = i + 1; break; }
        mutexUnlock(&th_lock);
    }
    return th_slot ? &th[th_slot - 1].cv : NULL;
}
Result __wrap_condvarWaitTimeout(CondVar* c, Mutex* m, u64 timeout)
{
    close_point(m);
    u32* volatile* slot = cv_slot();
    if (slot) *slot = (u32*)c;
    const Result rc = __real_condvarWaitTimeout(c, m, timeout);
    if (slot) *slot = NULL;
    close_point(m);
    return rc;
}
void __wrap_svcSleepThread(s64 ns) { close_point(NULL); __real_svcSleepThread(ns); close_point(NULL); }
Result __wrap_svcWaitSynchronization(s32* index, const Handle* handles, s32 count, u64 timeout)
{
    close_point(NULL);
    const Result rc = __real_svcWaitSynchronization(index, handles, count, timeout);
    close_point(NULL);
    return rc;
}
Result __wrap_threadClose(Thread* t)
{
    const Handle h = t->handle;
    const Result rc = __real_threadClose(t);
    if (R_SUCCEEDED(rc)) {
        mutexLock(&th_lock);
        for (int i = 0; i < TH_MAX; i++) if (th[i].h == h) { th[i].h = 0; th[i].cv = NULL; break; }
        mutexUnlock(&th_lock);
    }
    return rc;
}

/* The GPU driver's objects, noted as libnx's users (Mesa) make them: given back at Close Game without Mesa's own
 * teardown, which crashes (patch 113). */
static u32 nv_fds[64];
static int nv_nfds, nv_lost;
static NvMap* nv_maps;
static int nv_nmaps, nv_cap;
static Mutex nv_lock;
Result __real_nvOpen(u32* fd, const char* path);
Result __real_nvClose(u32 fd);
Result __real_nvMapCreate(NvMap* m, void* cpu_addr, u32 size, u32 align, NvKind kind, bool cacheable);
void __real_nvMapClose(NvMap* m);
Result __wrap_nvOpen(u32* fd, const char* path)
{
    const Result rc = __real_nvOpen(fd, path);
    if (R_SUCCEEDED(rc)) {
        mutexLock(&nv_lock);
        if (nv_nfds < 64) nv_fds[nv_nfds++] = *fd; else nv_lost = 1;
        mutexUnlock(&nv_lock);
    }
    return rc;
}
Result __wrap_nvClose(u32 fd)
{
    mutexLock(&nv_lock);
    for (int i = 0; i < nv_nfds; i++)
        if (nv_fds[i] == fd) { memmove(nv_fds + i, nv_fds + i + 1, (size_t)(--nv_nfds - i) * sizeof nv_fds[0]); break; }
    mutexUnlock(&nv_lock);
    return __real_nvClose(fd);
}
Result __wrap_nvMapCreate(NvMap* m, void* cpu_addr, u32 size, u32 align, NvKind kind, bool cacheable)
{
    const Result rc = __real_nvMapCreate(m, cpu_addr, size, align, kind, cacheable);
    if (R_SUCCEEDED(rc)) {
        mutexLock(&nv_lock);
        if (nv_nmaps == nv_cap) {
            NvMap* p = realloc(nv_maps, (size_t)(nv_cap + 1024) * sizeof *p);
            if (p) { nv_maps = p; nv_cap += 1024; } else nv_lost = 1;
        }
        if (nv_nmaps < nv_cap) nv_maps[nv_nmaps++] = *m;
        mutexUnlock(&nv_lock);
    }
    return rc;
}
void __wrap_nvMapClose(NvMap* m)
{
    if (m->has_init) {
        mutexLock(&nv_lock);
        for (int i = nv_nmaps - 1; i >= 0; i--)
            if (nv_maps[i].handle == m->handle) { nv_maps[i] = nv_maps[--nv_nmaps]; break; }
        mutexUnlock(&nv_lock);
    }
    __real_nvMapClose(m);
}

/* Every thread libnx makes (pthreads: SDL's audio, Mesa's shader compilers ...) would start on the
 * process's core 0, the game's: they may run on cores 1 and 2 instead, where the kernel balances
 * them (tools/link_switch.py links with --wrap=threadCreate). The game's threads move to core 0
 * themselves (os.c), the renderer's to core 1 (port_thread_started). */
Result __real_threadCreate(Thread* t, ThreadFunc entry, void* arg, void* stack_mem, size_t stack_sz, int prio, int cpuid);
Result __wrap_threadCreate(Thread* t, ThreadFunc entry, void* arg, void* stack_mem, size_t stack_sz, int prio, int cpuid)
{
    Result rc = __real_threadCreate(t, entry, arg, stack_mem, stack_sz, prio, cpuid == -2 ? 1 : cpuid);
    if (R_SUCCEEDED(rc) && cpuid == -2) svcSetThreadCoreMask(t->handle, 1, 0x6);
    if (R_SUCCEEDED(rc)) {
        mutexLock(&th_lock);
        int i = 0;
        while (i < TH_MAX && th[i].h) i++;
        if (i < TH_MAX) { th[i].h = t->handle; th[i].mirror = t->stack_mirror; th[i].stack = t->stack_mem; th[i].cv = NULL; }
        else th_lost = 1;
        mutexUnlock(&th_lock);
    }
    return rc;
}
/* libnx's default gives a process 3 bsd sessions, and a waiting poll() holds one for its whole wait. The online session's threads (the game's port,
 * the game's connection, the room's WebSocket: net/tcpjs.h, net/wsjs.h) hold all three, and the game's thread then stands in its own socket calls
 * (HW 2026-12-19: stuck after the shader screen, hosting and joining, ~4 retraces a second). tools/link_switch.py links with --wrap=socketInitialize. */
Result __real_socketInitialize(const SocketInitConfig* config);
Result __wrap_socketInitialize(const SocketInitConfig* config)
{
    SocketInitConfig c = *(config ? config : socketGetDefaultInitConfig());
    if (c.num_bsd_sessions < 8) c.num_bsd_sessions = 8;
    return __real_socketInitialize(&c);
}

/* ---------------------------------------------------------------- sampling profiler
 * COLO_PROFILE=1: a thread on core 2 stops the game's thread and the renderer's GL thread in turn, about
 * 500 times a second each, and notes where they are (pc and lr). An address in the game's image (load_game)
 * is kept as its address in build/link/game.elf, any other as its distance from colo_profile_anchor in
 * build/colosseum.elf, so a profile reader (a development tool, not in this repository) finds the functions. The samples are appended to
 * COLO_SWITCH_DIR/logs/<game>-<start>.profile.bin (beside the log) every few seconds: records of { u64 pc, u64 lr, u32 tag, u32 0 }, tag = thread
 * (0 game, 1 GL, 2 GX) | 0x10 pc in the game image | 0x20 lr in it | tenths of a second since the start << 8. */
void colo_profile_anchor(void) {}
static Handle prof_thread[3] = { INVALID_HANDLE, INVALID_HANDLE, INVALID_HANDLE };
static Thread prof_t;
static int prof_on = -1;
typedef struct { u64 pc, lr; u32 tag, pad; } ProfSample;
/* DEBUG (2026-11-22, removable with this block and its two calls in prof_main): where the GL thread's
 * svcWaitSynchronization samples come from. The thread is paused while sampled: its frame-pointer chain is walked a
 * few levels (the svc wrapper is a leaf, so its caller's frame is the first), each level's return addresses counted,
 * and every 10 s the commonest per level are logged as offsets from colo_profile_anchor (host ELF: anchor + offset). */
static struct { u64 a; u32 n; } glw_tab[4][48];
static u32 glw_samples;
static void prof_gl_wait(const ThreadContext* ctx)
{
    const u64 pc = ctx->pc.x, w = (u64)(uintptr_t)&__real_svcWaitSynchronization;
    if (pc < w || pc >= w + 16) return;
    glw_samples++;
    u64 fp = ctx->fp;
    const u64 sp = ctx->sp;
    for (int d = 0; d < 4; d++) {
        if (!fp || (fp & 7) || fp < sp || fp > sp + 0x200000) return;
        const u64 ret = ((const u64*)(uintptr_t)fp)[1];
        int i = 0;
        while (i < 48 && glw_tab[d][i].n && glw_tab[d][i].a != ret) i++;
        if (i < 48) { glw_tab[d][i].a = ret; glw_tab[d][i].n++; }
        fp = ((const u64*)(uintptr_t)fp)[0];
    }
}
static void prof_gl_wait_report(uintptr_t anchor)
{
    if (!glw_samples) return;
    for (int d = 0; d < 4; d++) {
        char line[400]; size_t at = 0;
        for (int k = 0; k < 5; k++) {   /* the five commonest */
            int best = -1;
            for (int i = 0; i < 48; i++)
                if (glw_tab[d][i].n && !(glw_tab[d][i].n & 0x80000000u) && (best < 0 || glw_tab[d][i].n > glw_tab[d][best].n)) best = i;
            if (best < 0) break;
            if (at < sizeof line) at += (size_t)snprintf(line + at, sizeof line - at, " %llx:%u", (unsigned long long)(glw_tab[d][best].a - anchor), glw_tab[d][best].n);
            glw_tab[d][best].n = 0x80000000u | glw_tab[d][best].n;   /* (marked: left out of the next pick) */
        }
        for (int i = 0; i < 48; i++) glw_tab[d][i].n = 0;
        colo_log("profile: GL waits (%u samples), caller level %d:%s\n", glw_samples, d + 1, line);
    }
    glw_samples = 0;
}

static void prof_main(void* arg)
{
    (void)arg;
    enum { N = 4096 };
    static ProfSample buf[N];
    int n = 0;
    const u64 t0 = armGetSystemTick(), freq = armGetSystemTickFreq();
    u64 last_write = t0, last_glw = t0;
    const uintptr_t anchor = (uintptr_t)&colo_profile_anchor;
    unsigned taken = 0, failed = 0;
    for (;;) {
        svcSleepThread(2000000);   /* 2 ms */
        for (int w = 0; w < 3; w++) {
            const Handle h = prof_thread[w];
            if (h == INVALID_HANDLE) continue;
            if (R_FAILED(svcSetThreadActivity(h, ThreadActivity_Paused))) { failed++; continue; }
            ThreadContext ctx;
            const Result rc = svcGetThreadContext3(&ctx, h);
            if (R_SUCCEEDED(rc) && w == 1) prof_gl_wait(&ctx);   /* DEBUG: who the GL thread waits for */
            svcSetThreadActivity(h, ThreadActivity_Runnable);
            if (R_FAILED(rc)) { failed++; continue; }
            const u64 now = armGetSystemTick();
            /* (libnx: lr is a plain u64 in ThreadContext, pc a CpuRegister) */
            const u64 pc = ctx.pc.x, lr = ctx.lr, delta = colo_base - colo_game_link_base;
            const int pg = pc >= colo_game_lo && pc < colo_game_hi, lg = lr >= colo_game_lo && lr < colo_game_hi;
            buf[n].pc = pg ? pc - delta : pc - anchor;
            buf[n].lr = lg ? lr - delta : lr - anchor;
            buf[n].tag = (u32)w | (pg ? 0x10 : 0) | (lg ? 0x20 : 0) | (u32)(((now - t0) * 10 / freq) << 8);
            buf[n].pad = 0;
            n++; taken++;
        }
        const u64 now = armGetSystemTick();
        if (now - last_glw > freq * 10) { last_glw = now; prof_gl_wait_report(anchor); }
        if (n > N - 8 || (n && now - last_write > freq * 4)) {
            FILE* f = fopen(log_path(".profile.bin"), "ab");
            if (f) { fwrite(buf, sizeof buf[0], n, f); fclose(f); }
            n = 0; last_write = now;
            if (taken < 2000 || failed) colo_log("profile: %u samples, %u failed\n", taken, failed);
        }
    }
}
static void prof_register(int which)
{
    if (prof_on < 0) {
        const char* e = getenv("COLO_PROFILE");
        prof_on = e && atoi(e);
        if (prof_on && !(envIsSyscallHinted(0x32) && envIsSyscallHinted(0x33))) {
            colo_log("profile: this loader does not allow svcSetThreadActivity/svcGetThreadContext3, no profile\n");
            prof_on = 0;
        }
        if (prof_on) {
            remove(log_path(".profile.bin"));
            if (R_SUCCEEDED(threadCreate(&prof_t, prof_main, NULL, NULL, 0x4000, 0x20, 2)) && R_SUCCEEDED(threadStart(&prof_t)))
                colo_log("profile: sampling to %s (anchor %p)\n", log_path(".profile.bin"), (void*)&colo_profile_anchor);
            else { colo_log("profile: no thread\n"); prof_on = 0; }
        }
    }
    if (prof_on && prof_thread[which] == INVALID_HANDLE) prof_thread[which] = threadGetCurHandle();
}
void colo_profile_game_thread(void) { prof_register(0); }

void port_thread_started(const char* name)
{
    colo_bn_thread(name);   /* (host/bottleneck.c) */
    if (!strcmp(name, "gl")) {
        /* COLO_GL_CORE=2 (a test): the GL thread beside the sound instead of on core 1, so that core 1 can be the GX
         * thread's alone and each of the three busy threads has a core of its own (2026-11-24) */
        const char* c = getenv("COLO_GL_CORE");
        const int core = c && atoi(c) == 2 ? 2 : 1;
        colo_horizon_set_core(core);
        if (core != 1) colo_log("horizon: GL thread on core %d\n", core);
        prof_register(1);
    }
    /* sms_gx's GX thread (SMS_GX_THREAD=1): core 0, beside the game's thread, below it (0x2D), so it runs while the
     * game waits for it (a draw sync token, a copy, room in the queue) or for the retrace (the console gives the
     * process cores 0-2 only: mask 0x7 under hbloader, 0xf in Citron). On core 1 it shared the GL thread's core, whose
     * priority is higher: XD's field on the console (2026-11-22, handheld, stock clocks) had the game spinning for a
     * token half the time while the GX thread waited for a turn on core 1 (38-45 fps); Colosseum's building site had
     * core 1 at ~95 %, the game's ~36 %. On core 2 the DSP's mix (audio.c) came late and MusyX replayed half its blocks
     * (crackling, COLO_AUDIO_WAV); in Citron XD's field 60 -> 29 fps. COLO_GX_CORE=1 or 2 for those. */
    if (!strcmp(name, "gx")) {
        const char* c = getenv("COLO_GX_CORE");
        const int core = c && (atoi(c) == 1 || atoi(c) == 2) ? atoi(c) : 0;
        colo_horizon_set_core(core);
        colo_log("horizon: GX thread on core %d\n", core);
        svcSetThreadPriority(CUR_THREAD_HANDLE, 0x2D);
        prof_register(2);
    }
}

/* the GX thread's draw done and draw sync token: the game's callbacks run on its own thread, as the
 * console's GPU interrupts (sms_gx gx_gxthread.cpp) */
void port_gx_defer(void (*fn)(void*), void* arg) { colo_defer(fn, arg); }

/* ---------------------------------------------------------------- loading at the boost clock */
static volatile int io_depth;
static volatile u64 io_last;
static int boost_on = -1;   /* -1 not known yet, 0 off, 1 on; only applications may boost */

void colo_horizon_io_begin(void)
{
    __atomic_add_fetch(&io_depth, 1, __ATOMIC_SEQ_CST);
    io_last = armGetSystemTick();
    /* (not by default any more: the boost mode takes the GPU down to 76.8 MHz, and the game reads
     * while it draws, a movie all along: COLO_BOOST_IO=1 for the old way) */
    if (boost_on < 0) boost_on = getenv("COLO_BOOST_IO") ? 0 : 2;
    if (boost_on == 0 && appletGetAppletType() == AppletType_Application) {
        if (R_SUCCEEDED(appletSetCpuBoostMode(ApmCpuBoostMode_FastLoad))) boost_on = 1;
    }
}
static int console_docked(void);   /* (below) */
/* The clocks follow the console: the dock's clocks (GPU 768 MHz, memory 1600 MHz) only in the dock on a power supply that carries
 * them, as the system itself decides; handheld always the handheld ones, also with docked drawing chosen (the user,
 * 2026-12-07; until then docked drawing in the hand had the dock's clocks, as asked 2026-11-25). */
static int console_powered(void);
/* (the user, 2026-12-23: the dock's clocks also while Switch Frame Tap has a viewer, in the hand: the game then draws the
 * dock's picture, 1080p at 2x, frametap.h. tap_now: colo_horizon_poll. With a viewer the dock's clocks come on the
 * battery too (the user, the same day: 460.8 MHz without a power supply was "no change", 1080p needs the 768); in the
 * dock itself the power rule stays.) */
static volatile int tap_now;
static int dock_wanted(void) { return console_docked() || tap_now; }
static int clock_docked(void) { return console_docked(); }
static int dock_clocks(void) { return tap_now || (console_docked() && console_powered()); }
/* ---------------------------------------------------------------- the clocks while the shader screen is up
 * The shader screen (sms_gx's preparation, nothing else drawn) wants other clocks for loading programs from the
 * driver's cache (a few ms each) than for compiling them (hundreds of ms). Which one it is doing shows in how long
 * programs take (port_prep_program, patch 26): over 40 ms on average is compiling, back under 8 ms loading.
 *   COLO_CLOCK_LOAD, COLO_CLOCK_COMPILE (both boost by default), each one of
 *     off       the clocks as they are
 *     boost     the system's boost mode: CPU 1785 MHz, GPU 76.8 MHz (applications only)
 *     cpu       CPU 1785 MHz, GPU as it is
 *     gpu       GPU at the mode's highest stock clock (768 MHz docked, 460.8 MHz handheld), CPU as it is
 *     cpu+gpu   both
 *   COLO_CLOCK_BENCH=1: each in turn, 24 programs at a time, until each has had 72; its ms a program in the log,
 *   and the fastest for the rest.
 * cpu and gpu set the clocks through the clock service (clkrst, as sys-clk does); without it only boost works. All
 * stock clocks: nothing above what the console runs at itself. Back as they were when the screen is done.
 * Measured on the console (handheld, ms a program): compiling off 346, boost 163, cpu 211, gpu 236, cpu+gpu 200;
 * loading from the cache off 14.6, boost 10.2, cpu 9.7, gpu 12.2, cpu+gpu 9.6. The boost mode also takes the memory
 * to 1600 MHz (handheld 1331), which the compiler gains most from. */
enum { CK_OFF, CK_BOOST, CK_CPU, CK_GPU, CK_CPUGPU, CK_N };
static const char* const ck_name[CK_N] = {"off", "boost", "cpu", "gpu", "cpu+gpu"};
static int ck_parse(const char* e, int def)
{
    if (e) for (int i = 0; i < CK_N; i++) if (!strcmp(e, ck_name[i])) return i;
    return def;
}

static int clk_ok = -1;
static ClkrstSession clk_cpu, clk_gpu;
static ClkrstSession clk_mem;   /* (the memory clock: the dock's 1600 MHz while playing docked) */
static int clk_mem_ok, mem_raised;
static u32 mem_orig;
static int clk_open(void)
{
    if (clk_ok >= 0) return clk_ok;
    clk_ok = 0;
    if (hosversionBefore(8, 0, 0)) { colo_log("horizon: no clock service before system 8.0: only the boost mode\n"); return 0; }
    Result rc = clkrstInitialize();
    if (R_SUCCEEDED(rc)) rc = clkrstOpenSession(&clk_cpu, PcvModuleId_CpuBus, 3);
    if (R_SUCCEEDED(rc)) rc = clkrstOpenSession(&clk_gpu, PcvModuleId_GPU, 3);
    if (R_SUCCEEDED(rc) && R_SUCCEEDED(clkrstOpenSession(&clk_mem, PcvModuleId_EMC, 3))) clk_mem_ok = 1;
    if (R_FAILED(rc)) { colo_log("horizon: no clock service (clkrst rc %#x): only the boost mode\n", rc); return 0; }
    return clk_ok = 1;
}

/* The clocks as they were before the screen, read once before anything changes them, and every change after that
 * sets both clocks outright: read again later, they could still be the boost mode's (its end is not at once). */
static u32 cpu_orig, gpu_orig;
static int ck_now = CK_OFF;
/* After the screen: the console's stock clocks, not the ones read before it. What was read could be another program's
 * (the boost mode a game just left is not over at once; a clock sys-clk set stays after it is turned off), and set
 * outright it stayed: XD played at CPU 1785 / GPU 614.4 MHz docked with sys-clk off, each game passing it on to the
 * next. CPU 1020 MHz (every mode's), GPU the mode's highest stock clock (as COLO_CLOCK_PLAY's). */
static int console_docked(void);
static int console_powered(void);
static u32 stock_cpu(void) { return 1020000000; }
static u32 stock_gpu(void) { return dock_clocks() ? 768000000 : 307200000; }
static void ck_set(int m)
{
    if (m == ck_now) return;
    if (ck_now == CK_BOOST) appletSetCpuBoostMode(ApmCpuBoostMode_Normal);
    ck_now = CK_OFF;
    if (m == CK_BOOST) {
        if (appletGetAppletType() == AppletType_Application && R_SUCCEEDED(appletSetCpuBoostMode(ApmCpuBoostMode_FastLoad))) ck_now = m;
    } else if (clk_ok == 1) {   /* (an emulator answers 0 for a clock it does not keep: that one is left alone) */
        const u32 cpu = m == CK_CPU || m == CK_CPUGPU ? 1785000000 : stock_cpu();
        const u32 gpu = m == CK_GPU || m == CK_CPUGPU ? (clock_docked() ? 768000000 : 460800000) : stock_gpu();
        if (cpu) clkrstSetClockRate(&clk_cpu, cpu);
        if (gpu) clkrstSetClockRate(&clk_gpu, gpu);
        ck_now = m;
    }
    if (ck_now == CK_BOOST) colo_log("horizon: clocks boost (the system's: CPU 1785 MHz, GPU 76.8 MHz, memory 1600 MHz)\n");
    else if (clk_ok == 1) colo_log("horizon: clocks %s: CPU %u MHz, GPU %.1f MHz set\n", ck_name[ck_now],
                                   (m == CK_CPU || m == CK_CPUGPU ? 1785000000 : stock_cpu()) / 1000000,
                                   (m == CK_GPU || m == CK_CPUGPU ? (clock_docked() ? 768000000 : 460800000) : stock_gpu()) / 1e6);
    else colo_log("horizon: clocks %s\n", ck_name[ck_now]);
}

/* COLO_CLOCK_PLAY=gpu (the default; off: the console's own clock): while playing, the GPU at a higher stock clock (384 MHz handheld: the user, 2026-12-29, 460.8 until then; 768 MHz docked;
 * the console's own handheld clock is 307.2 MHz, which Phenac's frame does not fit in: 29.7 ms a frame against 24.1 at
 * 768 MHz, measured). Only ever raised, never lowered (a clock another program set higher stays), looked at again
 * every 2 s by the background thread below (the system sets its own back on docking, sleep and the boost mode's
 * end; not from the retrace thread: the clock service's answer held the retrace, which the sound is timed by, and
 * a mix came late every 2 s), and given back at exit. */
static int ck_play = -1, play_raised, play_sets;
static u32 play_orig;
static int console_powered(void)
{
    static int psm = 0;
    if (!psm) psm = R_SUCCEEDED(psmInitialize()) ? 1 : -1;
    PsmChargerType t = PsmChargerType_Unconnected;
    return psm == 1 && R_SUCCEEDED(psmGetChargerType(&t)) && t == PsmChargerType_EnoughPower;
}
static void ck_play_exit(void)
{
    if (play_raised && play_orig && clk_ok == 1) clkrstSetClockRate(&clk_gpu, play_orig);
    if (mem_raised && mem_orig && clk_mem_ok) clkrstSetClockRate(&clk_mem, mem_orig);
}
static int shbg_on;   /* (port_boost_bg, below) */
static void ck_play_apply(void)
{
    /* the dock's picture (the dock, or Switch Frame Tap's viewer) gets the dock's clocks whatever COLO_CLOCK_PLAY says;
     * when it ends, what was raised for it goes back to what it was (COLO_CLOCK_PLAY=gpu keeps its own) */
    const int dock = dock_wanted();
    if (ck_play != CK_GPU && !dock) {
        if ((play_raised || mem_raised) && clk_ok == 1) {
            if (play_raised && play_orig) clkrstSetClockRate(&clk_gpu, play_orig);
            if (mem_raised && mem_orig && clk_mem_ok) clkrstSetClockRate(&clk_mem, mem_orig);
            colo_log("horizon: the dock's picture ended: GPU clock back to %.1f MHz\n", play_orig / 1e6);
            play_raised = mem_raised = 0;
            play_sets = 0;
        }
        return;
    }
    if (clk_ok != 1 || play_sets >= 100) return;
    if (__atomic_load_n(&shbg_on, __ATOMIC_RELAXED)) return;   /* (the background shader load keeps the GPU at its stock clock) */
    /* (the docked clock only in the dock and on a power supply that carries it, as the system itself decides:
     * 460.8 MHz was too little for 1080p, Phenac 37 fps against 41 at 768; started from the album the console
     * keeps the handheld 307.2 MHz in the dock too) */
    const u32 want = dock_clocks() ? 768000000 : dock ? 460800000 : 384000000;
    if (want == 768000000 && clk_mem_ok) {   /* (the dock's memory clock with its GPU clock: only ever raised) */
        u32 mem = 0;
        if (R_SUCCEEDED(clkrstGetClockRate(&clk_mem, &mem)) && mem && mem < 1600000000) {
            if (!mem_raised) { mem_raised = 1; mem_orig = mem; }
            clkrstSetClockRate(&clk_mem, 1600000000);
            if (play_sets < 8) colo_log("horizon: memory clock for playing docked: 1600 MHz (it was %u)\n", mem / 1000000);
        }
    }
    static Mutex ck_play_lock;
    mutexLock(&ck_play_lock);
    u32 now = 0, got = 0;
    if (R_FAILED(clkrstGetClockRate(&clk_gpu, &now)) || !now || now >= want) { mutexUnlock(&ck_play_lock); return; }
    if (!play_raised) { static int at_exit; play_raised = 1; play_orig = now; if (!at_exit) { at_exit = 1; atexit(ck_play_exit); } }
    clkrstSetClockRate(&clk_gpu, want);
    clkrstGetClockRate(&clk_gpu, &got);
    if (play_sets++ < 8) colo_log("horizon: GPU clock for playing%s: %.1f MHz (it was %.1f)%s\n", dock ? (console_docked() ? " docked" : " with Switch Frame Tap") : "",
                                  got / 1e6, now / 1e6, dock && want != 768000000 ? " (no power supply for the dock's 768 MHz)" : "");
    if (play_sets == 100) colo_log("horizon: the GPU clock keeps being set back, left alone from here\n");
    mutexUnlock(&ck_play_lock);
}

static int ck_load = -1, ck_compile, ck_bench, prep_on, compiling;
static int ck_bg = CK_OFF;   /* port_boost_bg */
static void bg_cpu(int on);
static double recent[16];
static u32 nrecent;
static struct { double ms; u32 n; } bench[CK_N];
static u32 bench_block, bench_done;
static int bench_mode;   /* the one being measured (counted as it, even where it could not be set) */
static const int bench_order[] = {CK_OFF, CK_BOOST, CK_CPU, CK_GPU, CK_CPUGPU};

static void port_boost_locked(int on)
{
    if (ck_load < 0) {
        ck_load = ck_parse(getenv("COLO_CLOCK_LOAD"), CK_BOOST);
        ck_compile = ck_parse(getenv("COLO_CLOCK_COMPILE"), CK_BOOST);
        ck_bench = getenv("COLO_CLOCK_BENCH") != NULL;
        ck_play = ck_parse(getenv("COLO_CLOCK_PLAY"), CK_GPU);   /* (for every player: the user, 2026-12-29; a stock clock, and one a player's own tool set higher stays) */
    }
    if (on) {
        static int orig_read;
        if (!orig_read && ck_now == CK_OFF && clk_open()) {   /* the clocks to go back to, once, before any change */
            orig_read = 1;
            if (R_FAILED(clkrstGetClockRate(&clk_cpu, &cpu_orig))) cpu_orig = 0;
            if (R_FAILED(clkrstGetClockRate(&clk_gpu, &gpu_orig))) gpu_orig = 0;
            colo_log("horizon: clocks before the shader screen: CPU %u MHz, GPU %.1f MHz\n", cpu_orig / 1000000, gpu_orig / 1e6);
        }
        prep_on = 1; compiling = 0; nrecent = 0;
        memset(bench, 0, sizeof bench); bench_block = bench_done = 0;
        bench_mode = bench_order[0];
        ck_set(ck_bench ? bench_mode : ck_load);
        return;
    }
    if (!prep_on) return;
    prep_on = 0;
    if (ck_bench && bench_block) {
        char b[256]; int n = 0;
        for (int i = 0; i < CK_N; i++) if (bench[i].n) n += snprintf(b + n, sizeof b - n, "  %s %.1f ms (%u)", ck_name[i], bench[i].ms / bench[i].n, bench[i].n);
        colo_log("horizon: clock bench, ms a program:%s\n", b);
    }
    ck_set(CK_OFF);
    if (clk_open()) ck_play_apply();
    if (shbg_on) bg_cpu(1);   /* (a background load still running keeps its CPU clock) */
}

/* While sms_gx loads the known shaders behind the running game (deko3d, port patch
 * 194-sms-gx-switch-dk-shaders-background), not behind a screen: the CPU at 1785 MHz, the GPU at its stock clock.
 * Not the boost mode: that takes the GPU to 76.8 MHz, under frames the game draws meanwhile. COLO_CLOCK_BG: off|cpu
 * (default cpu; cpu needs the clock service, without it the clocks stay). Loading from the cache, ms a program:
 * cpu 9.7 against boost 10.2 (Mesa, the numbers above). Game thread. */
/* (the user, 2026-12-22: until the shaders are loaded the CPU up, the GPU at its stock clock, 307.2 MHz handheld: the
 * load goes faster and the start screens need no more GPU; ck_play_apply leaves the GPU alone meanwhile and raises it to
 * the playing clock at the end) */
static void bg_cpu(int on)
{
    if (ck_bg != CK_CPU || clk_ok != 1) return;
    if (on) {
        clkrstSetClockRate(&clk_cpu, 1785000000);
        clkrstSetClockRate(&clk_gpu, stock_gpu());
        colo_log("horizon: CPU 1785 MHz, GPU %.1f MHz while the shaders load in the background\n", stock_gpu() / 1e6);
    } else {
        clkrstSetClockRate(&clk_cpu, stock_cpu());
        colo_log("horizon: CPU %u MHz set\n", stock_cpu() / 1000000);
        ck_play_apply();
    }
}

static void port_boost_bg_locked(int on)
{
    if (ck_load < 0) port_boost_locked(0);   /* (reads the settings; changes nothing while no screen is up) */
    if (on) {
        if (shbg_on) return;
        const char* e = getenv("COLO_CLOCK_BG");
        ck_bg = e && !strcmp(e, "off") ? CK_OFF : CK_CPU;
        if (ck_bg == CK_CPU && !clk_open()) ck_bg = CK_OFF;
        __atomic_store_n(&shbg_on, 1, __ATOMIC_RELAXED);
        if (!prep_on) bg_cpu(1);
        return;
    }
    if (!shbg_on) return;
    __atomic_store_n(&shbg_on, 0, __ATOMIC_RELAXED);
    if (prep_on) return;   /* (a screen is up: its end sets the clocks) */
    bg_cpu(0);
    colo_log("horizon: clocks back after the background shader load\n");
}

static void port_prep_program_locked(double ms)
{
    if (!prep_on) return;
    if (ck_bench && !bench_done) {
        bench[bench_mode].ms += ms; bench[bench_mode].n++;
        if (bench[bench_mode].n % 24 == 0) {
            bench_block++;
            int all = 1;
            for (int i = 0; i < CK_N; i++) if (bench[bench_order[i]].n < 72) all = 0;
            if (all) {   /* each has had its share: the fastest for the rest */
                int best = CK_OFF;
                for (int i = 0; i < CK_N; i++) if (bench[i].n && bench[i].ms / bench[i].n < bench[best].ms / bench[best].n) best = i;
                bench_done = 1;
                colo_log("horizon: clock bench done, %s for the rest\n", ck_name[best]);
                ck_set(best);
            } else { bench_mode = bench_order[bench_block % CK_N]; ck_set(bench_mode); }
        }
        return;
    }
    if (ck_bench) return;
    recent[nrecent++ % 16] = ms;
    u32 n = nrecent < 16 ? nrecent : 16;
    if (n < 8) return;
    double sum = 0;
    for (u32 i = 0; i < n; i++) sum += recent[i];
    const double avg = sum / n;
    if (!compiling && avg > 40) { compiling = 1; colo_log("horizon: shaders are being compiled (%.0f ms each)\n", avg); ck_set(ck_compile); }
    else if (compiling && n == 16 && avg < 8) { compiling = 0; colo_log("horizon: shaders come from the cache again (%.1f ms each)\n", avg); ck_set(ck_load); }
}

/* The clock state above (ck_now, prep_on, shbg_on) is set from the shader screen, the background shader load and
 * preload.cpp's loading screen, which need not share a thread: one lock for all three. */
static RMutex ck_lock;
void port_boost(int on) { rmutexLock(&ck_lock); port_boost_locked(on); rmutexUnlock(&ck_lock); }
void port_boost_bg(int on) { rmutexLock(&ck_lock); port_boost_bg_locked(on); rmutexUnlock(&ck_lock); }
void port_prep_program(double ms) { rmutexLock(&ck_lock); port_prep_program_locked(ms); rmutexUnlock(&ck_lock); }

/* host/os.c's stuck check, each look (patch 138-host-switch-stuck-check-paused): no count behind a loading screen (shaders:
 * os.c's wait_quiet, all of gx_shader.cpp's shaderSetup; prep_on: port_boost(1), preload.cpp's packs and cries too), out of
 * focus, or across a sleep (stuckpause.h) */
#include "stuckpause.h"
int colo_switch_stuck_paused(double now, int shaders)
{
    static StuckPause p;
    return stuck_paused(&p, now, shaders || __atomic_load_n(&prep_on, __ATOMIC_RELAXED), appletGetFocusState() == AppletFocusState_InFocus);
}

void colo_horizon_io_end(void)
{
    __atomic_sub_fetch(&io_depth, 1, __ATOMIC_SEQ_CST);
    io_last = armGetSystemTick();
}

/* Docked or handheld: what the console is (console_docked: the clocks go by it), and what the game is drawn for
 * (colo_horizon_docked: the window; both draw at 1.5x, patch 72): the console's. There is no Console mode any more
 * (the user, 2026-12-09): a COLO_MODE left in an old launcher.txt or settings.txt does nothing. */
static int console_docked(void) { return appletGetOperationMode() == AppletOperationMode_Console; }
static volatile int mode_now = -1;
int colo_horizon_docked(void)
{
    return colo_output_1080();   /* (docked, or Switch Frame Tap running: frametap.h; the clocks go by console_docked) */
}
/* sms_gx's present (gx_platform.cpp, patch 29): the mode to draw for now, -1 before the first poll */
int port_display_docked(void) { return mode_now; }

/* from the retrace thread, 60 times a second */
int colo_horizon_poll(void)
{
    static int last_mode = -1;
    int mode = colo_horizon_docked();
    if (mode != last_mode) { colo_log("horizon: %s\n", mode ? "docked" : "handheld"); last_mode = mode; }
    mode_now = mode;
    tap_now = !console_docked() && colo_frame_tap_running();   /* (asks the sysmodule once a second at most; 0 with COLO_FRAME_TAP=0) */
    {   /* the process's memory, every 10 s: what the console's limit leaves (an application
         * gets about 3.2 GB in title takeover, an applet such as the album about 440 MB) */
        static u64 last_mem; static u64 peak;
        u64 now = armGetSystemTick();
        /* (COLO_MEM_LOG=1 only: mallinfo walks the whole heap with malloc's lock held, a quarter
         * of a second with Mesa's allocations, and every thread that allocates waits for it) */
        static int mem_log = -1;
        if (mem_log < 0) mem_log = getenv("COLO_MEM_LOG") != NULL;
        if (mem_log && (!last_mem || armTicksToNs(now - last_mem) > 10000000000ull)) {
            /* libnx takes the whole heap at start: what is handed out of it (the game's window, the
             * renderer's GPU memory, Mesa's) is malloc's */
            struct mallinfo mi = mallinfo();
            u64 heap = 0;
            svcGetInfo(&heap, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
            u64 used = (u64)mi.uordblks;
            if (used > peak) peak = used;
            colo_log("memory: %llu MiB in use of %llu MiB (peak %llu MiB)\n", (unsigned long long)(used >> 20),
                     (unsigned long long)(heap >> 20), (unsigned long long)(peak >> 20));
            last_mem = now;
        }
    }
    if (boost_on < 0) boost_on = getenv("COLO_BOOST_IO") ? 0 : 2;
    /* back to the normal clock half a second after the last read */
    if (boost_on == 1 && !io_depth && armTicksToNs(armGetSystemTick() - io_last) > 500000000ull) {
        appletSetCpuBoostMode(ApmCpuBoostMode_Normal);
        boost_on = 0;
    }
    return 1;
}

/* ---------------------------------------------------------------- the game's retrace from the display's
 * COLO_VSYNC_TICK=1 (a test, off by default): the game's retrace follows the display's field (the vsync event),
 * COLO_VSYNC_TICK_MS (default 2) after it, instead of the 59.94 Hz timer of its own (os.c, patch 46). The timer
 * drifts through the display's 60 Hz every ~17 s, and how many retraces a frame takes depends on where in the field
 * it starts: in Citron (Phenac, 12.6 ms of work) 2 ms after the field gave a constant 30 fps, 10 ms after it 60 in
 * the menus and 30 in Phenac, the timer 60 throughout. Not measured on the console yet.
 * Returns 0 where there is no field to follow (the timer then). */
/* the display's field event, opened once for whoever follows it (below); 0 when there is none */
static ViDisplay fld_disp; static Event fld_ev;
static int fld_open(void)
{
    static int state;   /* 0 not tried, 1 open, -1 none */
    if (!state) {
        state = -1;
        Result rc = viInitialize(ViServiceType_Default);
        if (R_SUCCEEDED(rc)) rc = viOpenDefaultDisplay(&fld_disp);
        if (R_SUCCEEDED(rc)) rc = viGetDisplayVsyncEvent(&fld_disp, &fld_ev);
        if (R_FAILED(rc)) { colo_log("horizon: no display field event (rc %#x)\n", rc); return 0; }
        state = 1;
    }
    return state == 1;
}
int colo_horizon_vsync_tick(void)
{
    static int state;   /* 0 not tried, 1 following, -1 the timer */
    static u64 delay_ns = 2000000;
    if (!state) {
        state = -1;
        const char* e = getenv("COLO_VSYNC_TICK");
        if (!e || e[0] != '1') return 0;
        if ((e = getenv("COLO_VSYNC_TICK_MS")) != NULL) { double ms = atof(e); if (ms >= 0 && ms <= 15) delay_ns = (u64)(ms * 1e6); }
        if (!fld_open()) { colo_log("horizon: the game's retrace from its own timer\n"); return 0; }
        state = 1;
        colo_log("horizon: the game's retrace follows the display's field, %.1f ms after it\n", delay_ns / 1e6);
    }
    if (state != 1) return 0;
    if (R_FAILED(eventWait(&fld_ev, 100000000ull))) return 0;   /* (no field in 100 ms: the screen is off) */
    if (delay_ns) svcSleepThread((s64)delay_ns);
    return 1;
}

/* A sped-up clock (battle speed, fast-forward: host/os.c, patch 179) follows the display: the next field, then
 * COLO_BOOST_TICK_MS (default 2) after it. 0 where there is no field (the screen is off, or no event): the timer then. */
int colo_horizon_field_wait(void)
{
    static long long delay_ns = -1;
    if (delay_ns < 0) {
        delay_ns = 2000000;
        const char* e = getenv("COLO_BOOST_TICK_MS");
        if (e) { double ms = atof(e); if (ms >= 0 && ms <= 15) delay_ns = (long long)(ms * 1e6); }
    }
    if (!fld_open()) return 0;
    /* one field per 1/60 s: an event under 10 ms after the last is the same field (Citron signals it twice, which ran
     * the clock at 120 a second there) */
    static u64 last, first, fields, skipped;
    for (;;) {
        if (R_FAILED(eventWait(&fld_ev, 100000000ull))) { last = 0; return 0; }
        const u64 now = armGetSystemTick();
        if (last && armTicksToNs(now - last) < 10000000ull) { skipped++; continue; }
        last = now;
        break;
    }
    if (!first) first = last;
    if (++fields == 600) colo_log("horizon: display fields every %.3f ms (600 fields; %llu events in between left out)\n",
                                  armTicksToNs(last - first) / 599.0 / 1e6, (unsigned long long)skipped);
    if (delay_ns) svcSleepThread((s64)delay_ns);
    return 1;
}

/* ---------------------------------------------------------------- the log and the playing clock, off the game's threads
 * Every log line was written to the SD card by the thread that logged it (stderr, flushed per line): the game's, the
 * GX thread's or the GL thread's waited for the card, 30-100 ms at times (the console, a long run with the test
 * lines on: 1088 frames over 40 ms, 810 of them with the game waiting for the GL thread, one every 600 frames
 * exactly where the statistics are printed). stderr now goes to a device that only copies the line into a buffer;
 * this thread writes the buffer to the card every 100 ms, and looks at the playing clock every 2 s. A crash report
 * and the exit write what is left. Started from nxlink the log goes to the PC as before. */
#include <sys/iosupport.h>
static Mutex lg_lock, lg_file_lock;
static char lg_buf[256 << 10], lg_out[256 << 10];
static u32 lg_len, lg_dropped;
static FILE* lg_file;
#define LG_MAX (1024 * 1024)
#define LG_HEAD (256 * 1024)
static volatile int bg_on;
static ssize_t lg_write(struct _reent* r, void* fd, const char* p, size_t n)
{
    (void)r; (void)fd;
    mutexLock(&lg_lock);
    if (lg_len + n <= sizeof lg_buf) { memcpy(lg_buf + lg_len, p, n); lg_len += (u32)n; } else lg_dropped++;
    mutexUnlock(&lg_lock);
    return (ssize_t)n;
}
static int lg_open(struct _reent* r, void* fs, const char* path, int flags, int mode) { (void)r; (void)fs; (void)path; (void)flags; (void)mode; return 0; }
static int lg_close(struct _reent* r, void* fd) { (void)r; (void)fd; return 0; }
static const devoptab_t lg_dev = { .name = "clog", .structSize = sizeof(int), .open_r = lg_open, .close_r = lg_close, .write_r = lg_write };
/* what the buffer holds, to the card (wait 0: only if nobody is writing, for a crashed thread that may hold a lock) */
static void lg_drain(int wait)
{
    if (!lg_file) return;
    if (wait) mutexLock(&lg_file_lock); else if (!mutexTryLock(&lg_file_lock)) return;
    if (wait) mutexLock(&lg_lock); else if (!mutexTryLock(&lg_lock)) { mutexUnlock(&lg_file_lock); return; }
    const u32 n = lg_len, d = lg_dropped;
    memcpy(lg_out, lg_buf, n); lg_len = 0; lg_dropped = 0;
    mutexUnlock(&lg_lock);
    if (n) fwrite(lg_out, 1, n, lg_file);
    if (d) fprintf(lg_file, "(log: %u writes left out, its buffer was full)\n", d);
    if (n || d) fflush(lg_file);
    /* at most 1 MiB on the card: the start's first 256 KiB stay, the newest lines follow, over again each time */
    if (ftell(lg_file) > LG_MAX) {
        fseek(lg_file, LG_HEAD, SEEK_SET);
        ftruncate(fileno(lg_file), LG_HEAD);
        fprintf(lg_file, "\n(log: cut at 1 MiB, older lines left out; the newest follow)\n");
        fflush(lg_file);
    }
    mutexUnlock(&lg_file_lock);
}
/* the performance panel's line (sms_gx gx_overlay.cpp): the clocks as they are now */
void colo_horizon_perf(char* out, size_t n)
{
    const char* mode = colo_horizon_docked() ? "docked" : "handheld";
    u32 c = 0, g = 0, m = 0;
    if (clk_ok == 1) {
        clkrstGetClockRate(&clk_cpu, &c); clkrstGetClockRate(&clk_gpu, &g);
        if (clk_mem_ok) clkrstGetClockRate(&clk_mem, &m);
        snprintf(out, n, "CPU %u  GPU %u  RAM %u MHz  %s", c / 1000000, g / 1000000, m / 1000000, mode);
    } else snprintf(out, n, "%s", mode);
}
static void* bg_thread(void* p)
{
    (void)p;
    colo_horizon_set_core(2);
    /* above the threads that share core 2 (the retrace, the sound's), which may spin: it sleeps 100 ms at a time */
    svcSetThreadPriority(CUR_THREAD_HANDLE, 0x1C);
    for (unsigned n = 1; bg_on; n++) {
        svcSleepThread(100000000);
        lg_drain(1);
        if (n % 20 == 0 && !prep_on && (ck_play == CK_GPU || ((dock_wanted() || play_raised || mem_raised) && clk_open()))) ck_play_apply();
        if (n % 300 == 0 && clk_ok == 1) {   /* (every 30 s: the clocks a measurement ran at, whoever set them) */
            u32 c = 0, g = 0, m = 0;
            clkrstGetClockRate(&clk_cpu, &c); clkrstGetClockRate(&clk_gpu, &g);
            if (clk_mem_ok) clkrstGetClockRate(&clk_mem, &m);   /* (99zq: the memory clock too, for A/B runs) */
            colo_log("horizon: clocks now: CPU %u MHz, GPU %.1f MHz, memory %.1f MHz, %s\n", c / 1000000, g / 1e6, m / 1e6, colo_horizon_docked() ? "docked" : "handheld");
        }
    }
    return NULL;
}
static void sockets_exit(void) { fflush(stdout); fflush(stderr); socketExit(); }
/* (joined, not left: an NRO's exit hands the process back to the Homebrew loader, which loads the next NRO where this
 * one was; a thread still asleep here woke into that and crashed it, as switching games from the launcher did) */
static pthread_t bg_t; static int bg_started;
static void bg_exit(void) { bg_on = 0; if (bg_started) { pthread_join(bg_t, NULL); bg_started = 0; } fflush(stderr); lg_drain(1); }

/* libnx calls it last at every exit (exit, _exit, colo_fatal's), from whichever thread. A game that ran ends the whole
 * process: the Homebrew loader would load the next NRO into what the game still holds (its window and code memory,
 * thread stacks, the GPU's and the network's buffers, threads still running its code), which crashed the next NRO or
 * froze the console (HW 2026-12-12/13: a host's battle restart, the menu after a co-op FATAL). The system frees it all;
 * the player starts the Homebrew menu again (launcher.go has the launcher start the game at once: host/swonline.c
 * exit_to). A launcher's exit with no game run (colo_horizon_release gave everything back) goes to the loader as before. */
/* Started by a forwarder: the whole app starts again, which is the launcher, as a PC has its launcher after the game.
 * Not from the Homebrew menu (a title override is an application too, and its restart starts that game, R no longer
 * held): only an app that carries our name. Not when the system asked us to close (HOME, X): the player wants out. */
static bool exit_asked, forwarder;
static u64 app_id;
static void forwarder_check(void)
{
    if (appletGetAppletType() != AppletType_Application || R_FAILED(svcGetInfo(&app_id, InfoType_ProgramId, CUR_PROCESS_HANDLE, 0))) return;
    NsApplicationControlData* d = malloc(sizeof *d);
    u64 got = 0;
    if (d && R_SUCCEEDED(nsInitialize())) {
        if (R_SUCCEEDED(nsGetApplicationControlData(NsApplicationControlSource_Storage, app_id, d, sizeof *d, &got)))
            for (int i = 0; i < 16; i++) if (!strncmp(d->nacp.lang[i].name, "Orre", 4)) forwarder = true;
        nsExit();
    }
    free(d);
}
/* what was mapped at the start (the loader's, this NRO, libnx's own services): after Close Game's taking apart the
 * process must hold nothing else but heap */
static struct { u64 a, b; u32 type; } base_map[512];
static int nbase;
static s32 main_prio = 0x2C, main_core;
static u64 main_mask;
/* types that may come and go: unmapped, heap (checked on its own), thread locals, reserved */
static int any_time(u32 type) { return type == MemType_Unmapped || type == MemType_Heap || type == MemType_ThreadLocal || type == MemType_Reserved; }
static void take_baseline(void)
{
    svcGetThreadPriority(&main_prio, CUR_THREAD_HANDLE);
    svcGetThreadCoreMask(&main_core, &main_mask, CUR_THREAD_HANDLE);
    for (u64 a = 0;;) {
        MemoryInfo mi; u32 pi;
        if (R_FAILED(svcQueryMemory(&mi, &pi, a))) break;
        const u32 type = mi.type & 0xFF;
        if (!any_time(type)) {
            if (nbase == 512) { nbase = 0; break; }   /* (none: then no way back) */
            base_map[nbase].a = mi.addr; base_map[nbase].b = mi.addr + mi.size; base_map[nbase].type = type; nbase++;
        }
        if (mi.addr + mi.size <= a) break;
        a = mi.addr + mi.size;
    }
}
static AppletHookCookie exit_cookie;
static void exit_hook(AppletHookType type, void* arg) { (void)arg; if (type == AppletHookType_OnExitRequest) exit_asked = true; }
__attribute__((constructor)) static void exit_watch(void) { appletHook(&exit_cookie, exit_hook, NULL); forwarder_check(); take_baseline(); }
static void home_exit(void);
void userAppExit(void)
{
    if (!nmaps) return;
    colo_log("horizon: exit: app %016lx, %s\n", app_id, forwarder ? "forwarder" : "not a forwarder (to HOME)");
    if (!exit_asked && forwarder) {
        const Result rc = appletRestartProgram(NULL, 0);
        if (R_SUCCEEDED(rc)) { colo_log("horizon: restarting the app, back to the launcher\n"); bg_exit(); svcSleepThread(5000000000ull); }
        else colo_log("horizon: restart refused (%x): to HOME\n", rc);
    }
    home_exit();
}
/* the process ends: to HOME */
void colo_card_drain(void);   /* host/card.c (port patch 200): the card writes asked for are on the SD */
static void home_exit(void)
{
    colo_card_drain();   /* (_exit skips atexit: a save asked for just before must still land) */
    ck_play_exit();   /* (the clocks back: _exit skips atexit) */
    bg_exit();   /* (the log's last lines: _exit skips atexit) */
    /* a title override (R held on a game): the process is an application, and a bare svcExitProcess there is shown as
     * a crash. libnx's own way to end one (exit mode 1, as its _appletExitProcess does): the first appletExit only
     * arms it, the second tells AM to close us and does not return */
    if (!exit_asked && appletGetAppletType() == AppletType_Application) {
        extern u32 __nx_applet_exit_mode;
        __nx_applet_exit_mode = 1;
        appletUnlockExit();
        for (int i = 0; i < 4; i++) appletExit();   /* (down to the last reference; more than that does nothing) */
        if (R_SUCCEEDED(appletInitialize())) appletExit();
    }
    svcExitProcess();
}
/* ---------------------------------------------------------------- Close Game, back to the Orre Launcher
 * From the Homebrew Menu (title override) the app can't be restarted into the launcher as a forwarder is, so the
 * Homebrew loader has to load the launcher into this process (envSetNextLoad and a return to it). The loader
 * (nx-hbloader loadNro) unmaps this NRO, reads the next one to the start of the heap and maps it as code; it needs:
 * the main thread returning, this NRO's data pages unlocked, the heap plain (no page lent to a service or the GPU,
 * none mapped elsewhere). The next NRO needs besides: no thread of ours still running, none waiting on a condition
 * variable in the heap (it would take the next one's wake-up: same heap, same addresses), our mappings gone, the GPU
 * driver's and the audio's and network's sessions closed. No atexit handler or destructor runs (they crash: patch 113).
 * Everything is checked before the launcher is loaded; anything left: to HOME as before. A watchdog ends the process
 * if a step hangs. Each step is written to <game folder>/close-game.log before it runs.
 * COLO_CLOSE_TO_LAUNCHER=0 in settings.txt turns it off. */
#include <arpa/inet.h>
#include <switch/runtime/nxlink.h>
#include <unistd.h>
void __nx_win_exit(void);   /* libnx's default window (its own exit calls it again, which does nothing then) */
#define CLOSE_LAUNCHER ORRE_DIR "/orre-launcher.nro"
static void close_step(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
static void close_step(const char* fmt, ...)
{
    char line[256];
    va_list a;
    va_start(a, fmt); vsnprintf(line, sizeof line, fmt, a); va_end(a);
    colo_log("close game: %s\n", line);
    FILE* f = fopen(COLO_SWITCH_DIR "/close-game.log", "a");
    if (f) { fprintf(f, "%.3f %s\n", armTicksToNs(armGetSystemTick()) / 1e9, line); fclose(f); }
}
/* (a bare thread, no libnx state, its stack in .bss: nothing to map or unmap) */
static u8 wd_stack[0x4000] __attribute__((aligned(16)));
static volatile int wd_done;
static Handle wd;
static void watchdog(void* arg)
{
    (void)arg;
    for (int i = 0; i < 150 && !wd_done; i++) __real_svcSleepThread(100000000);
    if (!wd_done) svcExitProcess();
    svcExitThread();
}
static int ended(Handle h) { s32 i; return R_SUCCEEDED(__real_svcWaitSynchronization(&i, &h, 1, 0)); }

static int end_threads(void)
{
    int alive = 0;
    for (int round = 0; round < 600; round++) {   /* 3 s: the sleeps are short, the other waits woken here */
        alive = 0;
        mutexLock(&th_lock);
        for (int i = 0; i < TH_MAX; i++) {
            if (!th[i].h || ended(th[i].h)) continue;
            alive++;
            u32* const cv = th[i].cv;
            if (cv) svcSignalProcessWideKey(cv, -1);
            svcCancelSynchronization(th[i].h);
        }
        mutexUnlock(&th_lock);
        if (!alive) return 1;
        __real_svcSleepThread(5000000);
    }
    /* One left waiting for a lock an ended thread held can be left behind, paused: it holds no key the next NRO
     * signals and no request. Anything else is not safe to leave. */
    int left = 0, bad = 0;
    for (int i = 0; i < TH_MAX; i++) {
        if (!th[i].h || ended(th[i].h)) continue;
        ThreadContext ctx;
        if (R_FAILED(svcSetThreadActivity(th[i].h, ThreadActivity_Paused)) || R_FAILED(svcGetThreadContext3(&ctx, th[i].h))) { bad++; continue; }
        const u64 pc = ctx.pc.x, anchor = (u64)(uintptr_t)&colo_profile_anchor;
        const int lock = pc == (u64)(uintptr_t)&svcArbitrateLock + 4 || pc == (u64)(uintptr_t)&svcWaitProcessWideKeyAtomic + 4;
        u32* const cv = th[i].cv;
        if (lock && cv) svcSignalProcessWideKey(cv, -1);   /* (out of the condition variable's queue) */
        close_step("thread %d did not end: pc anchor%+lld lr anchor%+lld%s", i, (long long)(pc - anchor), (long long)(ctx.lr - anchor),
                   lock ? " (waits for a lock: left paused)" : "");
        if (lock) left++; else bad++;
    }
    return !bad && left <= 4;
}

static int free_stacks(void)
{
    int bad = 0, n = 0;
    for (int i = 0; i < TH_MAX; i++) {
        if (!th[i].h) continue;
        MemoryInfo mi; u32 pi;
        Result rc = svcQueryMemory(&mi, &pi, (u64)(uintptr_t)th[i].mirror);
        if (R_SUCCEEDED(rc)) rc = svcUnmapMemory(th[i].mirror, th[i].stack, mi.size);
        if (R_FAILED(rc)) { bad++; close_step("stack of thread %d stays mapped (rc %#x)", i, rc); }
        svcCloseHandle(th[i].h); th[i].h = 0; n++;
    }
    close_step("%d thread stacks unmapped", n - bad);
    return !bad;
}

static void free_gpu(void)
{
    const u32 nvmap = nvMapGetFd();
    close_step("GPU: closing %d devices", nv_nfds);
    for (int i = nv_nfds - 1; i >= 0; i--)   /* channels before the address spaces they use */
        if (nv_fds[i] != nvmap) __real_nvClose(nv_fds[i]);
    close_step("GPU: freeing %d buffers", nv_nmaps);
    for (int i = 0; i < nv_nmaps; i++) { NvMap m = nv_maps[i]; __real_nvMapClose(&m); }
    nv_nmaps = 0;
    close_step("GPU: closing the driver");
    for (int i = 0; i < 16; i++) { nvMapExit(); nvFenceExit(); nvExit(); }
    nv_nfds = 0;
}

static int was_mapped(u64 a, u64 b, u32 type)
{
    while (a < b) {
        int i = 0;
        while (i < nbase && !(base_map[i].type == type && base_map[i].a <= a && a < base_map[i].b)) i++;
        if (i == nbase) return 0;
        a = base_map[i].b;
    }
    return 1;
}
/* what would stop the next NRO; logged when `say` */
static int leftovers(int say)
{
    int n = 0;
    for (u64 a = 0;;) {
        MemoryInfo mi; u32 pi;
        if (R_FAILED(svcQueryMemory(&mi, &pi, a))) return n + 1;
        const u32 type = mi.type & 0xFF;
        const int data = type == MemType_CodeMutable || type == MemType_ModuleCodeMutable;
        /* (libnx locks its own relro's permissions at start: that bit is every NRO's, the loader unmaps it) */
        if (!any_time(type) && ((data && (mi.attr & ~(u32)MemAttr_IsPermissionLocked)) || !was_mapped(mi.addr, mi.addr + mi.size, type))) {
            if (say && n < 16) close_step("left mapped: %llx size %#llx type %#x attr %#x", (unsigned long long)mi.addr, (unsigned long long)mi.size, type, mi.attr);
            n++;
        }
        if (mi.addr + mi.size <= a) break;
        a = mi.addr + mi.size;
    }
    const u64 h0 = (u64)(uintptr_t)envGetHeapOverrideAddr(), h1 = h0 + envGetHeapOverrideSize();
    for (u64 a = h0; a < h1;) {
        MemoryInfo mi; u32 pi;
        if (R_FAILED(svcQueryMemory(&mi, &pi, a)) || mi.addr + mi.size <= a) return n + 1;
        const u64 end = mi.addr + mi.size < h1 ? mi.addr + mi.size : h1;
        if ((mi.type & 0xFF) == MemType_Heap && mi.attr == MemAttr_IsUncached)   /* (a GPU buffer's caching not set back) */
            svcSetMemoryAttribute((void*)(uintptr_t)a, end - a, MemAttr_IsUncached, 0);
        if ((mi.type & 0xFF) != MemType_Heap || mi.attr || mi.perm != Perm_Rw) {
            if (say && n < 16) close_step("heap not plain: +%#llx size %#llx type %#x attr %#x perm %#x", (unsigned long long)(a - h0),
                                          (unsigned long long)(end - a), mi.type & 0xFF, mi.attr, mi.perm);
            n++;
        }
        a = end;
    }
    return n;
}

static void close_give_up(const char* why)
{
    close_step("not clean (%s): to HOME instead", why);
    home_exit();
}

static void* close_main(void* arg)
{
    (void)arg;
    colo_card_drain();   /* (before its thread ends: a save asked for just before must still land) */
    close_step("ending the threads");
    if (!end_threads()) close_give_up("threads left");
    bg_started = 0;   /* (the log thread has ended: nothing to join) */
    lg_drain(1);
    if (!free_stacks()) close_give_up("thread stacks");
    close_step("clocks back");
    ck_play_exit();
    if (clk_ok == 1) { clkrstCloseSession(&clk_cpu); clkrstCloseSession(&clk_gpu); if (clk_mem_ok) clkrstCloseSession(&clk_mem); clkrstExit(); clk_ok = clk_mem_ok = 0; }
    close_step("network closing");
    fflush(stdout); fflush(stderr);
    if (__nxlink_host.s_addr) { close(1); close(2); }   /* (the live log is a socket: a line written after socketExit crashed Close Game) */
    for (int i = 0; i < 4; i++) socketExit();
    close_step("audio closing");
    for (int i = 0; i < 4; i++) audrenExit();
    close_step("window closing");
    __nx_win_exit();
    free_gpu();
    close_step("giving back the game's memory");
    colo_horizon_release();
    close_step("checking the memory");
    int n = 1;
    for (int i = 0; i < 50 && (n = leftovers(0)); i++) __real_svcSleepThread(100000000);   /* (services let go in their own time) */
    if (n) { close_step("%d leftovers", leftovers(1)); close_give_up("memory"); }
    char args[300];
    if (__nxlink_host.s_addr) snprintf(args, sizeof args, "%s %08x_NXLINK_", CLOSE_LAUNCHER, (unsigned)__nxlink_host.s_addr);
    else snprintf(args, sizeof args, "%s", CLOSE_LAUNCHER);
    const Result rc = envSetNextLoad(CLOSE_LAUNCHER, args);
    if (R_FAILED(rc)) close_give_up("envSetNextLoad");
    close_step("clean: services closing, then the Homebrew loader starts the launcher");
    lg_drain(1);
    if (lg_file) { fclose(lg_file); lg_file = NULL; }
    svcSetThreadCoreMask(CUR_THREAD_HANDLE, main_core, (u32)main_mask);
    svcSetThreadPriority(CUR_THREAD_HANDLE, main_prio);
    appletUnlockExit();
    for (int i = 0; i < 8; i++) hidExit();   /* every reference: the launcher opens these anew */
    for (int i = 0; i < 8; i++) appletExit();
    for (int i = 0; i < 8; i++) timeExit();
    close_step("returning to the loader");
    for (int i = 0; i < 8; i++) smExit();
    wd_done = 1;
    s32 idx;
    __real_svcWaitSynchronization(&idx, &wd, 1, UINT64_MAX);
    svcCloseHandle(wd);
    _exit(0);   /* libnx's own exit, no atexit handlers; userAppExit has nothing left to do (no mappings) */
}

static void close_finish(void)
{
    static u8 stack[0x40000] __attribute__((aligned(16)));   /* (main runs the game on a stack in the window, which goes) */
    main_in = 1;
    call_on(stack + sizeof stack, close_main, NULL);
}

/* From the Quit menu's Close Game (patch 99z), on the game's thread. Returns when this is not the way to leave. */
void colo_switch_close_game(void)
{
    const char* e = getenv("COLO_CLOSE_TO_LAUNCHER");
    if (e && !atoi(e)) return;
    if (forwarder || exit_asked || !nmaps || appletGetAppletType() != AppletType_Application || !envHasNextLoad() || !envHasHeapOverride()) return;
    struct stat st;
    if (stat(CLOSE_LAUNCHER, &st)) { colo_log("close game: no %s: to HOME\n", CLOSE_LAUNCHER); return; }
    if (!nbase || th_lost || nv_lost) { colo_log("close game: lists incomplete (%d %d %d): to HOME\n", nbase, th_lost, nv_lost); return; }
    remove(COLO_SWITCH_DIR "/close-game.log");
    close_step("start (%s)", COLO_XD ? "xd" : "colosseum");
    if (R_FAILED(svcCreateThread(&wd, watchdog, NULL, wd_stack + sizeof wd_stack, 0x1C, -2))) return;
    if (R_FAILED(svcStartThread(wd))) { svcCloseHandle(wd); return; }
    const Handle main_h = envGetMainThreadHandle();
    const int on_main = threadGetCurHandle() == main_h;
    close_step("asked on %s thread", on_main ? "the main" : "another");
    closing = 1;
    __sync_synchronize();
    if (on_main) close_finish();
    while (!main_in) {   /* wake the main thread: it takes over at its wait */
        u32* const cv = main_cv;
        if (cv) svcSignalProcessWideKey(cv, -1);
        svcCancelSynchronization(main_h);
        __real_svcSleepThread(5000000);
    }
    svcExitThread();
}

/* Each game its own logs, and the last ten starts kept: COLO_SWITCH_DIR/logs/<game>-YYYYMMDD-HHMMSS.log (game:
 * colosseum or xd), and the profile beside it (COLO_PROFILE=1: the same name, .profile.bin). Older ones go. */
#include <dirent.h>
#define LOG_GAME (COLO_XD ? "xd" : "colosseum")
#define GAME_NAME (COLO_XD ? "Pokemon XD" : "Pokemon Colosseum")   /* crash and hang reports */
enum { LOGS_KEPT = 10 };
static char lg_stamp[96];
static int lg_name_cmp(const void* a, const void* b) { return strcmp(*(char* const*)a, *(char* const*)b); }
static void logs_prune(void)
{
    DIR* d = opendir(COLO_SWITCH_DIR "/logs");
    if (!d) return;
    char* names[256]; int n = 0;
    const size_t gl = strlen(LOG_GAME);
    for (struct dirent* e; (e = readdir(d)) && n < 256;) {
        const size_t l = strlen(e->d_name);
        if (strncmp(e->d_name, LOG_GAME, gl) || e->d_name[gl] != '-' || l < 4 || strcmp(e->d_name + l - 4, ".log")) continue;
        names[n++] = strdup(e->d_name);
    }
    closedir(d);
    qsort(names, (size_t)n, sizeof names[0], lg_name_cmp);
    for (int i = 0; i < n; i++) {
        if (i < n - (LOGS_KEPT - 1)) {   /* (room for this start's) */
            char path[320];
            snprintf(path, sizeof path, COLO_SWITCH_DIR "/logs/%s", names[i]); remove(path);
            snprintf(path, sizeof path, COLO_SWITCH_DIR "/logs/%.*s.profile.bin", (int)(strlen(names[i]) - 4), names[i]); remove(path);
        }
        free(names[i]);
    }
}
/* this start's log, without its extension */
static const char* log_stem(void)
{
    if (!lg_stamp[0]) {
        mkdir(COLO_SWITCH_DIR, 0755);
        mkdir(COLO_SWITCH_DIR "/logs", 0755);
        logs_prune();
        time_t now = time(NULL); struct tm* t = localtime(&now);
        if (t) snprintf(lg_stamp, sizeof lg_stamp, COLO_SWITCH_DIR "/logs/%s-%04d%02d%02d-%02d%02d%02d", LOG_GAME,
                        t->tm_year + 1900, t->tm_mon + 1, t->tm_mday, t->tm_hour, t->tm_min, t->tm_sec);
        else snprintf(lg_stamp, sizeof lg_stamp, COLO_SWITCH_DIR "/logs/%s", LOG_GAME);
    }
    return lg_stamp;
}
static const char* log_path(const char* ext)
{
    static char path[2][128]; static int k;
    k ^= 1;
    snprintf(path[k], sizeof path[k], "%s%s", log_stem(), ext);
    return path[k];
}
/* COLO_LOG_HOST=<a PC's IPv4 address> in settings.txt: the log goes to that PC, live, however the game was started
 * (Homebrew Menu, Orre Launcher, the other game's launcher): main's nxlinkStdio connects to it as to the nxlink that
 * started a game (port 28771; a listener on the PC (a development tool, not in this repository) takes the logs there). Nobody listening: the SD card's log,
 * as without the line. Set before main (after libnx's own start, which mounts the SD and reads nxlink's argument). */
#include <arpa/inet.h>
__attribute__((constructor)) static void log_host_from_settings(void)
{
    if (__nxlink_host.s_addr) return;   /* (started by nxlink: its PC) */
    FILE* f = fopen(COLO_SWITCH_DIR "/settings.txt", "r");
    if (!f) return;
    char line[256], ip[64] = "";
    while (fgets(line, sizeof line, f))
        if (sscanf(line, " COLO_LOG_HOST = %63[0-9.]", ip) == 1) break;
    fclose(f);
    struct in_addr a;
    if (ip[0] && inet_aton(ip, &a)) __nxlink_host = a;
}

/* With the log on a PC: Atmosphère's newest crash report of this program (sdmc:/atmosphere/crash_reports/*.log), once, into the log:
 * a crash on the console reaches the PC without the SD card. Which was sent: COLO_SWITCH_DIR/crash-report-sent.txt. */
static void send_crash_report(void)
{
    DIR* d = opendir("sdmc:/atmosphere/crash_reports");
    if (!d) return;
    /* only this program's: the file name is <time>_<program id>.log, and another program's crash isn't ours to send */
    u64 program = 0;
    char mine[24];
    if (R_FAILED(svcGetInfo(&program, InfoType_ProgramId, CUR_PROCESS_HANDLE, 0))) { closedir(d); return; }
    snprintf(mine, sizeof mine, "_%016lx.log", (unsigned long)program);
    char newest[256] = "";
    for (struct dirent* e; (e = readdir(d));) {
        const size_t l = strlen(e->d_name), m = strlen(mine);
        if (l > m && !strcasecmp(e->d_name + l - m, mine) && strcmp(e->d_name, newest) > 0) snprintf(newest, sizeof newest, "%s", e->d_name);
    }
    closedir(d);
    if (!newest[0]) return;
    char sent[256] = "";
    FILE* f = fopen(COLO_SWITCH_DIR "/crash-report-sent.txt", "r");
    if (f) { if (!fgets(sent, sizeof sent, f)) sent[0] = 0; fclose(f); sent[strcspn(sent, "\n")] = 0; }
    if (!strcmp(sent, newest)) return;
    char path[320]; snprintf(path, sizeof path, "sdmc:/atmosphere/crash_reports/%s", newest);
    if (!(f = fopen(path, "r"))) return;
    fprintf(stderr, "horizon: Atmosphère crash report %s:\n", newest);
    char line[512]; int n = 0;
    while (fgets(line, sizeof line, f) && n++ < 400) fputs(line, stderr);
    fclose(f);
    fprintf(stderr, "horizon: (end of crash report)\n"); fflush(stderr);
    if ((f = fopen(COLO_SWITCH_DIR "/crash-report-sent.txt", "w"))) { fprintf(f, "%s\n", newest); fclose(f); }
}

/* from main, first thing: log_to_sd 0 when the log goes to nxlink */
void colo_horizon_background(int log_to_sd)
{
    /* (a file log-sync in the folder: every line written at once by whoever logs it, as before: a hang's last lines) */
    struct stat st;
    const int to_pc = !log_to_sd;   /* (main kept the sockets for the log) */
    if (log_to_sd && stat(COLO_SWITCH_DIR "/log-sync", &st) == 0) { freopen(log_path(".log"), "w", stderr); log_to_sd = 0; }
    if (log_to_sd) {
        lg_file = fopen(log_path(".log"), "w");
        if (!lg_file || AddDevice(&lg_dev) < 0 || !freopen("clog:/log", "w", stderr)) {
            if (lg_file) { fclose(lg_file); lg_file = NULL; }
            freopen(log_path(".log"), "w", stderr);   /* as before: written by whoever logs */
        }
    }
    /* (the log to a PC: its sockets' service holds heap memory of this NRO's, which the Homebrew loader's next NRO
     * needs: closed at exit, after the last lines went out. atexit runs in reverse, so this before bg_exit) */
    if (to_pc) atexit(sockets_exit);
    if (to_pc) send_crash_report();
    bg_on = 1;
    bg_started = pthread_create(&bg_t, NULL, bg_thread, NULL) == 0;
    atexit(bg_exit);
}

/* ---------------------------------------------------------------- crash reports */
#define RING_N 200
#define RING_W 240
static char ring[RING_N][RING_W];
static unsigned ring_next;
static pthread_mutex_t ring_lock = PTHREAD_MUTEX_INITIALIZER;

void colo_ring_add(const char* s)
{
    pthread_mutex_lock(&ring_lock);
    snprintf(ring[ring_next % RING_N], RING_W, "%s", s);
    ring_next++;
    pthread_mutex_unlock(&ring_lock);
}
void colo_ring_addf(const char* fmt, ...)
{
    char b[RING_W]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    colo_ring_add(b);
}

static u64 crash_mark, crash_mark_end;
void colo_crash_mark(u64 addr, u64 size) { crash_mark = addr; crash_mark_end = addr + size; }

extern const struct { u32 addr; void (*fn)(void); const char* name; } colo_fntab[];
extern const u32 colo_fntab_n;

/* the game function holding a, from the function table */
static void describe(FILE* f, u64 a)
{
    const char* best = NULL; u64 at = 0;
    if (a >= colo_game_lo && a < colo_game_hi)
        for (u32 i = 0; i < colo_fntab_n; i++) {
            u64 fa = (u64)(uintptr_t)colo_fntab[i].fn;
            if (fa <= a && fa > at) { at = fa; best = colo_fntab[i].name; }
        }
    if (best) fprintf(f, "%016llx  %s+%#llx (game)\n", (unsigned long long)a, best, (unsigned long long)(a - at));
    else if (a >= colo_game_lo && a < colo_game_hi) fprintf(f, "%016llx  game image+%#llx\n", (unsigned long long)a, (unsigned long long)(a - colo_game_lo));
    else if (colo_base && (a >> 32) == (colo_base >> 32)) fprintf(f, "%016llx  game address %08x\n", (unsigned long long)a, (u32)a);
    else fprintf(f, "%016llx\n", (unsigned long long)a);
}

/* the online log's and XD's thread reports (host/online.c, host/xd/): whether an address is the game's code, and its name */
int colo_is_code(u64 a) { return a >= colo_game_lo && a < colo_game_hi; }
void colo_describe_code(u64 a, char* o, size_t n)
{
    const char* best = NULL; u64 at = 0;
    for (u32 i = 0; i < colo_fntab_n; i++) {
        u64 fa = (u64)(uintptr_t)colo_fntab[i].fn;
        if (fa <= a && fa > at) { at = fa; best = colo_fntab[i].name; }
    }
    if (best) snprintf(o, n, "%s+%#llx", best, (unsigned long long)(a - at));
    else snprintf(o, n, "game image+%#llx", (unsigned long long)(a - colo_game_lo));
}

static FILE* open_report(char* path, size_t n)
{
    mkdir(COLO_SWITCH_DIR "/crashes", 0755);
    time_t t = time(NULL); struct tm tm; localtime_r(&t, &tm);
    snprintf(path, n, COLO_SWITCH_DIR "/crashes/crash-%04d%02d%02d-%02d%02d%02d.txt",
             tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
    return fopen(path, "w");
}

static void write_ring(FILE* f)
{
    fprintf(f, "\n== recent log ==\n");
    unsigned n = ring_next < RING_N ? ring_next : RING_N;
    for (unsigned i = ring_next - n; i != ring_next; i++) fputs(ring[i % RING_N], f);
}

/* The hang file of the stuck and log checks (host/os.c), as host/crash.c has it elsewhere: crashes/crash-<time>-hang.txt,
 * opened at the first note. */
static FILE* hang_f;
static pthread_mutex_t hang_lock = PTHREAD_MUTEX_INITIALIZER;
void colo_hang_write(const char* s)
{
    pthread_mutex_lock(&hang_lock);
    if (!hang_f) {
        char path[256];
        mkdir(COLO_SWITCH_DIR "/crashes", 0755);
        time_t t = time(NULL); struct tm tm; localtime_r(&t, &tm);
        snprintf(path, sizeof path, COLO_SWITCH_DIR "/crashes/crash-%04d%02d%02d-%02d%02d%02d-hang.txt",
                 tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
        if ((hang_f = fopen(path, "a"))) fprintf(hang_f, "==== %s (Switch): the game stopped answering ====\n", GAME_NAME);
    }
    if (hang_f) { fputs(s, hang_f); fflush(hang_f); }
    pthread_mutex_unlock(&hang_lock);
}
/* What host/os.c's stuck check (2026-12-17) takes from host/crash.c, which the Switch does not link: a note's text, the hang
 * file opened ahead (colo_hang_write opens it at the first note), a raw note and the crash report's state */
size_t colo_rawfmt(char* o, size_t n, const char* fmt, ...)
{
    if (!n) return 0;
    va_list ap; va_start(ap, fmt);
    const int r = vsnprintf(o, n, fmt, ap);
    va_end(ap);
    return r < 0 ? 0 : (size_t)r < n ? (size_t)r : n - 1;
}
void colo_hang_open(void) {}
int colo_hang_raw(const char* s) { colo_hang_write(s); return 1; }
int colo_crash_reporting(unsigned long* thread, unsigned* ms) { (void)thread; (void)ms; return 0; }
void colo_test_hold_log_locks(void) {}
/* the last `lines` lines logged (the ring's lines end in their own newline) */
void colo_hang_recent(unsigned lines)
{
    colo_hang_write("  the last lines logged (oldest first):\n");
    pthread_mutex_lock(&ring_lock);
    unsigned n = ring_next < RING_N ? ring_next : RING_N;
    if (n > lines) n = lines;
    char b[RING_W + 8];
    for (unsigned i = ring_next - n; i != ring_next; i++) {
        snprintf(b, sizeof b, "    %s", ring[i % RING_N]);
        colo_hang_write(b);
    }
    pthread_mutex_unlock(&ring_lock);
}

static void show_error(const char* what, const char* path)
{
    ErrorApplicationConfig c;
    char details[0x800];
    snprintf(details, sizeof details, "%s\n\nReport: %s", what, path ? path : "(none)");
    if (R_SUCCEEDED(errorApplicationCreate(&c, COLO_XD ? "Pokemon XD stopped." : "Pokemon Colosseum stopped.", details))) errorApplicationShow(&c);
}

void colo_crash_message(const char* what)
{
    fprintf(stderr, "%s\n", what);
    fflush(stderr); lg_drain(0);
    char path[256]; FILE* f = open_report(path, sizeof path);
    if (f) {
        fprintf(f, "%s (Switch) stopped: %s\n", GAME_NAME, what);
        if (crash_mark_end) fprintf(f, "marked range %llx-%llx\n", (unsigned long long)crash_mark, (unsigned long long)crash_mark_end);
        write_ring(f);
        fclose(f);
    }
    show_error(what, f ? path : NULL);
    svcExitProcess();   /* not exit(1): its handlers wait for threads, and the caller may be one of them (the GL thread) */
}

void colo_print_addr(void* a) { describe(stderr, (u64)(uintptr_t)a); }
void colo_backtrace(void)
{
    u64* fp = __builtin_frame_address(0);
    for (int i = 0; i < 32 && fp; i++) {
        describe(stderr, fp[1]);
        u64* next = (u64*)(uintptr_t)fp[0];
        if (next <= fp) break;
        fp = next;
    }
}

/* libnx's exception handler: Atmosphère gives homebrew its own exceptions */
alignas(16) u8 __nx_exception_stack[0x8000];
u64 __nx_exception_stack_size = sizeof(__nx_exception_stack);

void __libnx_exception_handler(ThreadExceptionDump* ctx)
{
    static const char* const kinds[] = {"?", "instruction abort", "misaligned instruction", "misaligned data",
                                        "undefined instruction", "breakpoint", "data abort", "bad SVC", "SError"};
    u32 k = ctx->error_desc;
    const char* kind = k < sizeof kinds / sizeof kinds[0] ? kinds[k] : (k == 0x100 ? "instruction abort" : k == 0x101 ? "data abort" : "exception");
    char path[256]; FILE* f = open_report(path, sizeof path);
    char what[256];
    snprintf(what, sizeof what, "%s at %016llx, address %016llx", kind, (unsigned long long)ctx->pc.x, (unsigned long long)ctx->far.x);
    if (f) {
        fprintf(f, "%s (Switch) crashed: %s\n", GAME_NAME, what);
        fprintf(f, "window %016llx, game image %016llx-%016llx\n\n", (unsigned long long)colo_base, (unsigned long long)colo_game_lo, (unsigned long long)colo_game_hi);
        fprintf(f, "pc "); describe(f, ctx->pc.x);
        fprintf(f, "lr "); describe(f, ctx->lr.x);
        fprintf(f, "far "); describe(f, ctx->far.x);
        fprintf(f, "sp %016llx  esr %08x\n\n", (unsigned long long)ctx->sp.x, ctx->esr);
        for (int i = 0; i < 29; i++) fprintf(f, "x%-2d %016llx%s", i, (unsigned long long)ctx->cpu_gprs[i].x, i % 2 ? "\n" : "  ");
        fprintf(f, "\nfp  %016llx\n", (unsigned long long)ctx->fp.x);
        fprintf(f, "\n== frames ==\n");
        u64* fp = (u64*)(uintptr_t)ctx->fp.x;
        for (int i = 0; i < 32 && fp; i++) {
            MemoryInfo mi; u32 pi;
            if (R_FAILED(svcQueryMemory(&mi, &pi, (u64)(uintptr_t)fp)) || !(mi.perm & Perm_R)) break;
            describe(f, fp[1]);
            u64* next = (u64*)(uintptr_t)fp[0];
            if (next <= fp) break;
            fp = next;
        }
        write_ring(f);
        fclose(f);
    }
    fflush(stderr); lg_drain(0);   /* the log's last lines, unless the crashed thread was writing them */
    show_error(what, f ? path : NULL);
    svcExitProcess();
}

/* Controller shortcuts, read from the pads on a thread of their own (started by the GX thread, gx_gxthread.cpp):
 *   L3 + R3 (both stick clicks)       the cheat menu (the PC's F9); with ZL held, the warp menu (F8). The menus are made for a keyboard:
 *                                     while one is open the D-pad is the arrows, A is Enter and B is Escape (SDL key events pushed here)
 *   COLO_HD_TOGGLE (the launcher's HD textures shortcut: R3, or ZL, ZR, Minus with R3)   the HD texture pack off and on while the game runs, to compare; a banner says which */
#include <SDL2/SDL_events.h>
#include <SDL2/SDL_keyboard.h>
extern int colo_hd_toggle_flip(void);
extern void GXPC_ExtOverlaySet(int panel, const char* text);
extern int GXPC_GameInputBlocked(void);
extern int colo_warp_menu_open(void);   /* gx_gxthread.cpp */

static void push_key(SDL_Scancode sc)
{
    SDL_Event e;
    memset(&e, 0, sizeof e);
    e.type = SDL_KEYDOWN;
    e.key.state = SDL_PRESSED;
    e.key.keysym.scancode = sc;
    e.key.keysym.sym = SDL_GetKeyFromScancode(sc);
    SDL_PushEvent(&e);
    e.type = SDL_KEYUP;
    e.key.state = SDL_RELEASED;
    SDL_PushEvent(&e);
}

static void* pad_shortcuts_main(void* arg)
{
    const char* e = getenv("COLO_HD_TOGGLE");   /* r3, zl+r3, zr+r3, minus+r3 (the launcher's HD textures shortcut row; 1: r3) */
    const int hd = e && *e && *e != '0';
    const u64 mod = !hd ? 0 : !strncmp(e, "zl+", 3) ? HidNpadButton_ZL : !strncmp(e, "zr+", 3) ? HidNpadButton_ZR : !strncmp(e, "minus+", 6) ? HidNpadButton_Minus : 0;
    (void)arg;
    PadState pads[2];
    padInitialize(&pads[0], HidNpadIdType_Handheld);
    padInitialize(&pads[1], HidNpadIdType_No1);
    static const struct { u64 button; SDL_Scancode key; } nav[] = {
        {HidNpadButton_Up, SDL_SCANCODE_UP}, {HidNpadButton_Down, SDL_SCANCODE_DOWN}, {HidNpadButton_Left, SDL_SCANCODE_LEFT},
        {HidNpadButton_Right, SDL_SCANCODE_RIGHT}, {HidNpadButton_A, SDL_SCANCODE_RETURN}, {HidNpadButton_B, SDL_SCANCODE_ESCAPE}};
    u64 prev = 0, since[6] = {0}, now_ms = 0;
    int chord = 0;
    for (;; now_ms += 16) {
        u64 held = 0;
        for (int i = 0; i < 2; i++) { padUpdate(&pads[i]); held |= padGetButtons(&pads[i]); }
        const int l3 = !!(held & HidNpadButton_StickL), r3 = !!(held & HidNpadButton_StickR);
        if (l3 && r3 && !chord) {
            chord = 1;
            push_key((held & HidNpadButton_ZL) ? SDL_SCANCODE_F8 : SDL_SCANCODE_F9);
            colo_log("pad: L3+R3%s\n", (held & HidNpadButton_ZL) ? "+ZL: the warp menu" : ": the cheat menu");
        } else if (!l3 && !r3) {
            chord = 0;
        }
        /* R3 alone: on its release (so L3 + R3 isn't one); with ZL, ZR or Minus held: on its press */
        if (hd && !l3 && !chord && !(prev & HidNpadButton_StickL) &&
            (mod ? r3 && !(prev & HidNpadButton_StickR) && (held & mod) : (prev & HidNpadButton_StickR) && !r3)) {
            const int on = colo_hd_toggle_flip();
            colo_log("HD textures %s (R3)\n", on ? "on" : "off");
            GXPC_ExtOverlaySet(2, on ? "HD textures: ON" : "HD textures: OFF");
            svcSleepThread(1500000000ll);
            GXPC_ExtOverlaySet(2, "");
        }
        /* the cheat menu is for a keyboard: the pad drives it here, the D-pad repeating while held (the warp menu reads the pad itself) */
        if (GXPC_GameInputBlocked() && !colo_warp_menu_open() && !chord) {
            for (int k = 0; k < 6; k++) {
                if (!(held & nav[k].button)) { since[k] = 0; continue; }
                if (!since[k]) { since[k] = now_ms + 1; push_key(nav[k].key); }
                else if (k < 4 && now_ms - since[k] > 400 && (now_ms - since[k]) % 112 < 16) push_key(nav[k].key);
            }
        } else {
            for (int k = 0; k < 6; k++) since[k] = held & nav[k].button ? 1 : 0;   /* (a press that opened the menu isn't a first key) */
        }
        prev = held;
        svcSleepThread(16000000ll);
    }
    return NULL;
}

void colo_pad_shortcuts_start(void)
{
    static int once;
    if (once++) return;
    pthread_t t;
    if (pthread_create(&t, NULL, pad_shortcuts_main, NULL) == 0) pthread_detach(t);
}

void colo_crash_install(void) {}

/* The game's own panic (fn_800060F0: message, then file and line), as crash.c has it elsewhere. The
 * game defines it with `...`: its callers put the variadic arguments on the stack (colo.h). */
COLO_GAME_VA void __wrap_fn_800060F0(const char* file, s32 line, const char* fmt, ...)
{
    char b[1024]; b[0] = 0;
    if (fmt) COLO_GAME_VA_FORMAT(b, sizeof b, fmt);
    char m[1400]; snprintf(m, sizeof m, "The game stopped with an error (game panic): %s  [%s:%d]", b, file ? file : "?", (int)line);
    colo_crash_message(m);
}
#endif

/* Split-screen co-op with the console's own controls as player 1 (COLO_COOP_PADS=handheld, the launcher's "Player 2
 * plays on"): SDL reads the handheld and controller 1 as one joystick (devkitPro's SDL: padInitializeDefault), so a
 * Pro Controller beside a Switch Lite was player 1 too and nobody could be player 2. host/pad.cpp (port patch 91)
 * asks here: port 0 is the handheld alone, port 1 controller 1 alone, as SDL's game controller buttons and axes
 * (SDL names them by place: the Switch's A is SDL's B). 0: not now (unset, or no handheld: docked), read SDL. */
#include <SDL2/SDL_gamecontroller.h>
#include <stdbool.h>
#include <string.h>
int colo_switch_split_pad(int port, bool* btn, int* axis)
{
    static int on = -1;
    static PadState pads[2];
    if (on < 0) {
        const char* e = getenv("COLO_COOP_PADS");
        on = e && !strcmp(e, "handheld");
        if (on) { padInitialize(&pads[0], HidNpadIdType_Handheld); padInitialize(&pads[1], HidNpadIdType_No1); colo_log("pad: the handheld is player 1, controller 1 player 2 (COLO_COOP_PADS=handheld)\n"); }
    }
    if (!on || port < 0 || port > 1 || !(hidGetNpadStyleSet(HidNpadIdType_Handheld) & HidNpadStyleTag_NpadHandheld)) return 0;
    PadState* p = &pads[port];
    padUpdate(p);
    const u64 b = padIsConnected(p) ? padGetButtons(p) : 0;
    static const struct { u64 hid; int sdl; } map[] = {
        { HidNpadButton_A, SDL_CONTROLLER_BUTTON_B }, { HidNpadButton_B, SDL_CONTROLLER_BUTTON_A },
        { HidNpadButton_X, SDL_CONTROLLER_BUTTON_Y }, { HidNpadButton_Y, SDL_CONTROLLER_BUTTON_X },
        { HidNpadButton_Minus, SDL_CONTROLLER_BUTTON_BACK }, { HidNpadButton_Plus, SDL_CONTROLLER_BUTTON_START },
        { HidNpadButton_StickL, SDL_CONTROLLER_BUTTON_LEFTSTICK }, { HidNpadButton_StickR, SDL_CONTROLLER_BUTTON_RIGHTSTICK },
        { HidNpadButton_L, SDL_CONTROLLER_BUTTON_LEFTSHOULDER }, { HidNpadButton_R, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER },
        { HidNpadButton_Up, SDL_CONTROLLER_BUTTON_DPAD_UP }, { HidNpadButton_Down, SDL_CONTROLLER_BUTTON_DPAD_DOWN },
        { HidNpadButton_Left, SDL_CONTROLLER_BUTTON_DPAD_LEFT }, { HidNpadButton_Right, SDL_CONTROLLER_BUTTON_DPAD_RIGHT },
    };
    for (size_t i = 0; i < sizeof map / sizeof map[0]; i++) btn[map[i].sdl] = (b & map[i].hid) != 0;
    const HidAnalogStickState l = padIsConnected(p) ? padGetStickPos(p, 0) : (HidAnalogStickState){0, 0};
    const HidAnalogStickState r = padIsConnected(p) ? padGetStickPos(p, 1) : (HidAnalogStickState){0, 0};
    axis[SDL_CONTROLLER_AXIS_LEFTX] = l.x;
    axis[SDL_CONTROLLER_AXIS_LEFTY] = l.y == -32768 ? 32767 : -l.y;   /* (SDL: down is positive) */
    axis[SDL_CONTROLLER_AXIS_RIGHTX] = r.x;
    axis[SDL_CONTROLLER_AXIS_RIGHTY] = r.y == -32768 ? 32767 : -r.y;
    axis[SDL_CONTROLLER_AXIS_TRIGGERLEFT] = (b & HidNpadButton_ZL) ? 32767 : 0;
    axis[SDL_CONTROLLER_AXIS_TRIGGERRIGHT] = (b & HidNpadButton_ZR) ? 32767 : 0;
    return 1;
}

/* ---------------------------------------------------------------- COLO_DOBJ_CULL (XD decomp patch
 * 999-switch-dobj-frustum-cull): HSD draws every DObj of a model each frame, a room's map whole (Gateon Port: ~570 a
 * frame), each with its full material setup on the game's thread. 0: as before; 1: each rigid DObj is tested
 * and counted, nothing left out (a line every 10 s: tested, would be left out, a retrace); 2: a DObj wholly outside the
 * view is left out before its material is set up (the test and the projection it uses: pobj.cpp). Unset is 2. */
static int cull_mode = -1;
static u32 cull_from;
extern u32 VIGetRetraceCount(void);
extern u32 colo_retrace_count(void);   /* (host/vi.c: the retraces, no deterministic poll) */
int colo_dobj_cull_mode(void)
{
    if (cull_mode < 0) {
        const char* e = getenv("COLO_DOBJ_CULL");
        cull_mode = e && *e ? atoi(e) : 2;   /* (on by default: console-checked 2026-12-20) */
        if (cull_mode < 0 || cull_mode > 2) cull_mode = 0;
        if (cull_mode) colo_log("dobj cull: %s (COLO_DOBJ_CULL=%d)\n", cull_mode == 2 ? "DObjs outside the view left out" : "counted only", cull_mode);
        cull_from = VIGetRetraceCount();
    }
    return cull_mode;
}
/* (game, pobj.cpp) the counts since the start, every 1024 tests: DObjs tested, found outside, PObj boxes made, and of the
 * tests timed (one in 64) their ticks; a line every 10 s with each per retrace and the test's cost a frame */
u32 colo_cull_clock(void) { return (u32)armGetSystemTick(); }
void colo_dobj_cull_note(u32 tested, u32 out, u32 made, u32 timed, u32 ticks)
{
    static u32 t0, o0, m0, n0, k0;
    const u32 now = colo_retrace_count();
    if (now - cull_from < 600) return;
    const double r = now - cull_from, per = timed > n0 ? (double)(ticks - k0) / (timed - n0) / 19.2 : 0.0;   /* (us a test) */
    colo_log("dobj cull: %.1f DObjs tested a retrace, %.1f outside the view (%s), %.1f boxes made; the test %.2f us each, "
             "%.2f ms a retrace\n", (tested - t0) / r, (out - o0) / r, cull_mode == 2 ? "left out" : "counted only",
             (made - m0) / r, per, per * (tested - t0) / r / 1000.0);
    t0 = tested; o0 = out; m0 = made; n0 = timed; k0 = ticks;
    cull_from = now;
}

