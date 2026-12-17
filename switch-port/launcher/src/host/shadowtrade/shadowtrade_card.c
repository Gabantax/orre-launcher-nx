/* Shadowtrade, part 3 (shadowtrade_card.h): save-pokemon.js's cardCopies and editCard around teambuild.c's TbCard. */
#include "shadowtrade_card.h"
#include "teambuild.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { int xd; } FormArg;
static void to_row_cb(uint8_t* p, void* a) { tb_mon_form(p, ((FormArg*)a)->xd, 0); }
static void to_stored_cb(uint8_t* p, void* a) { tb_mon_form(p, ((FormArg*)a)->xd, 1); }

/* a copy of the card's copy as the PC's context: its plain bytes, its extra boxes in one piece, forms as rows, its entries loaded */
static int ctx_of_copy(TbCard* c, int copy, ShCtx* x)
{
    const int xd = tb_card_is_xd(c);
    size_t pn;
    uint8_t* plain = tb_card_plain(c, copy, &pn);
    memset(x, 0, sizeof *x);
    x->xd = xd;
    x->plain = malloc(pn + 1);
    if (!x->plain) return 0;
    memcpy(x->plain, plain, pn);
    x->plain_n = pn;
    x->hero = x->pc_box = x->dark = x->day_care = x->chamber = SH_NONE;
    if (xd) {
        x->hero = tb_xd_section_at(plain, 0x3c); x->pc_box = tb_xd_section_at(plain, 0x40); x->dark = tb_xd_section_at(plain, 0x54);
        x->day_care = tb_xd_section_at(plain, 0x48); x->chamber = tb_xd_section_at(plain, 0x70);
    }
    size_t total = 0;
    for (int b = 0; b < tb_card_nbanks(c); b++) { size_t bn; if (!tb_card_bank(c, copy, b, &bn)) break; total += bn; }
    if (total) {   /* (a bank that has no file ends it: the boxes after it can't be reached either) */
        x->extra = malloc(total);
        if (!x->extra) { free(x->plain); return 0; }
        size_t at = 0;
        for (int b = 0; b < tb_card_nbanks(c); b++) { size_t bn; uint8_t* p = tb_card_bank(c, copy, b, &bn); if (!p) break; memcpy(x->extra + at, p, bn); at += bn; }
        x->extra_n = total;
    }
    FormArg f = { xd };
    sh_each(x, to_row_cb, &f);
    return 1;
}

static void ctx_free(ShCtx* x) { free(x->plain); free(x->extra); sh_ctx_free(x); memset(x, 0, sizeof *x); }

static ShCtx* card_read(void* user)
{
    ShCard* k = user;
    if (k->have_snap) { ctx_free(&k->snap); k->have_snap = 0; }
    char why[200];
    TbCard* c = tb_card_open(k->path, k->xd, why, sizeof why);
    if (!c) return NULL;
    const int ok = ctx_of_copy(c, 0, &k->snap);
    if (ok) {
        sh_side_load(&k->snap, tb_card_dir(c));
        k->have_snap = 1;
    }
    tb_card_close(c);
    return ok ? &k->snap : NULL;
}

static int card_edit(void* user, int (*fn)(ShCtx*, void*, int), void* arg, const char* reason)
{
    ShCard* k = user;
    if (k->have_snap) { ctx_free(&k->snap); k->have_snap = 0; }
    char why[200];
    if (k->backup && k->backup(k->user, reason) < 0) return -1;
    TbCard* c = tb_card_open(k->path, k->xd, why, sizeof why);
    if (!c) return -1;
    const int xd = k->xd;
    FormArg f = { xd };
    struct { uint64_t hash; uint8_t* data; size_t n; } added[3];
    ShSideAdd adds[3];
    int nadded = 0, nkeep = 0, newest_changed = 0, result = 0;
    uint64_t keep[3];
    for (int i = 0; i < tb_card_ncopy(c); i++) {
        ShCtx x;
        if (!ctx_of_copy(c, i, &x)) continue;
        sh_side_load(&x, tb_card_dir(c));
        const uint64_t stamp = sh_stamp_read(&x);
        if (stamp) keep[nkeep++] = stamp;
        const size_t used_before = sh_side_used(&x);
        uint8_t* before = malloc(used_before + 1);
        if (before && used_before) memcpy(before, x.side, used_before);
        const int changed = fn(&x, arg, i);
        if (changed) {
            const size_t used_after = sh_side_used(&x);
            if (!before || used_after != used_before || (used_after && memcmp(before, x.side, used_after))) {
                const uint64_t hash = used_after ? sh_side_hash(x.side, used_after) : 0;
                sh_stamp_write(&x, hash);
                if (hash && nadded < 3) {
                    added[nadded].hash = hash; added[nadded].n = used_after;
                    added[nadded].data = malloc(used_after);
                    if (added[nadded].data) { memcpy(added[nadded].data, x.side, used_after); nadded++; }
                }
            }
            sh_each(&x, to_stored_cb, &f);   /* forms as the card keeps them */
            size_t pn, at = 0;
            memcpy(tb_card_plain(c, i, &pn), x.plain, x.plain_n);
            for (int b = 0; b < tb_card_nbanks(c); b++) {
                size_t bn;
                uint8_t* p = tb_card_bank(c, i, b, &bn);
                if (!p || at + bn > x.extra_n) break;
                memcpy(p, x.extra + at, bn);
                at += bn;
            }
            tb_card_mark(c, i);
            if (i == 0) newest_changed = 1;
        }
        free(before);
        ctx_free(&x);
    }
    if (newest_changed) {
        for (int i = 0; i < nadded; i++) adds[i] = (ShSideAdd){ added[i].hash, added[i].data, added[i].n };
        int ok = 1;
        if (nadded) ok = sh_side_write(tb_card_dir(c), xd, adds, nadded, keep, nkeep);   /* (before the card, as the PC: a failed write leaves every copy's entries readable) */
        if (ok) ok = tb_card_commit(c, why, sizeof why);
        result = ok ? 1 : -1;
    }
    for (int i = 0; i < nadded; i++) free(added[i].data);
    tb_card_close(c);
    return result;
}

ShAccess* sh_card_open(ShCard* card, const char* dat_path, int xd, int (*backup)(void*, const char*), void* user)
{
    memset(card, 0, sizeof *card);
    snprintf(card->path, sizeof card->path, "%s", dat_path);
    card->xd = xd; card->backup = backup; card->user = user;
    card->access = (ShAccess){ card, xd, card_read, card_edit };
    return &card->access;
}

void sh_card_close(ShCard* card)
{
    if (card->have_snap) ctx_free(&card->snap);
    card->have_snap = 0;
}
