/* Test aid: COLO_SHOWCASE=1 shows, at the first move used in a battle, every move's animation and every
 * Pokemon's battle model, one after another, so that the renderer's shader key cache (gx_shader.cpp,
 * SMS_GX_KEY_CACHE) learns what battles draw before a player ever meets it.
 *
 * The move used is the battle's own (fightWazaDoEffectFunc: the move's animation, its "wzx"); before
 * it, the same call plays each other move's animation, and the attacker's model is swapped for each
 * species' model the way Transform does it (fightWazaWzxTypeFuncHensin: a new sequence, put into the
 * battle grid in place of the old, which is freed).
 *
 * COLO_SHOWCASE=first_move,first_species[,count] starts there (the log names each step), COLO_SHOWCASE=auto
 * where the last run stopped (showcase-progress.txt);
 * COLO_SHOWCASE_SKIP=move,move,... leaves out moves whose animation needs more than this battle has. */
#include "colo.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

/* the species to show: the game's own (below 0x19C) and, with a packs file (COLO_POKEMON_PACKS), its Pokemon past them */
extern int colo_pokemon_packs_species(u32 id);
static u32 species_end(void)
{
    u32 n = 0x19C;
    for (u32 i = n; i < 0x10000; i++) if (colo_pokemon_packs_species(i)) n = i + 1;
    return n;
}
static int species_shown(u32 s) { return s < 0x19C || colo_pokemon_packs_species(s); }
/* past the species, a step for each form's model the packs file has (Megas, Alola, ...: model id FORM_ALIAS + its
 * look's index, host/pokemonpacks.c), then one for the Mega Evolution effect's sets (COLO_MEGA_EFFECT, played on
 * the model shown last) */
extern int colo_pack_looks_count(void);
extern u16 colo_pack_looks_form_handle(u32 k, int shiny, int* own_shiny);
extern gptr colo_gen6_ui_file(void);
extern void colo_megafx_start(void* model, void* camera, u32 set);
enum { FORM_ALIAS = 0x4000 };
static u32 form_model(u32 k) { int own; return colo_pack_looks_form_handle(k, 0, &own) ? FORM_ALIAS + k : 0; }
static void wait_frames(int n);
static void show_mega_effects(gptr model, gptr camera)
{
    const gptr fx = colo_gen6_ui_file();
    const u32 sets = fx && model ? rd32(fx + 0x18) : 0;
    colo_log("showcase: Mega Evolution effects: %u\n", sets);
    for (u32 set = 0; set < sets; set++) {
        colo_megafx_start(G(model), camera ? G(camera) : 0, set);
        wait_frames(300);
    }
}
#if !COLO_XD

/* COLO_SHOWCASE=auto: where the last run got to, written after each step and read at the start, so
 * a run stopped half way (or one that stopped the game) goes on from there:
 * COLO_SHOWCASE_STATE=file, by default showcase-progress.txt beside the port's settings */
static const char* state_path(void)
{
    const char* p = getenv("COLO_SHOWCASE_STATE");
    if (p && *p) return p;
#ifdef __SWITCH__
    return COLO_SWITCH_DIR "/showcase-progress.txt";
#else
    return "showcase-progress.txt";
#endif
}
static void state_save(u32 m, u32 s)
{
    FILE* f = fopen(state_path(), "w");
    if (f) { fprintf(f, "%u,%u\n", m, s); fclose(f); }
}

extern void __real_fightWazaDoEffectFunc(u32 move, gptr attacker, gptr target, u32 p4);
extern u32 wazaGetStatus(gptr ctx, u32 move, u32 field, u32 flags);
extern gptr wazaDataBiosGetPtr(u32 move);
extern u32 pokemonGetStatus(gptr pokemon, u32 index, u32 field, u32 d);
extern u32 pokemonSetStatus(gptr pokemon, u32 index, u32 field, u32 d, u32 value);
extern gptr fn_801DE190(u32 pkx, u32 rnd, u32 rare);        /* a model's sequence */
extern void wazaSequenceOwnerFree(gptr sequence);                      /* frees one */
extern void battleGridReplacePokemon(gptr old_seq, gptr new_seq);
extern void battleGridUpdate(void);
extern void _threadSwitch(void);
/* a move's animation on a Pokemon in battle, its role 1 (user) or 2 (target), as the battle plays it:
 * loaded, played (wait 1: till its end), let go */
extern void fightOutPokemonLoadWazaEffect(gptr pokemon, u32 move, u32 role, u32 flag);
extern void fightOutPokemonWazaEffect(gptr pokemon, u32 move, u32 role, u32 wait, s32 menu);
extern void fightOutPokemonFreeWazaEffect(gptr pokemon, u32 move, u32 role);
extern void GSresReleaseById(u32 group);                      /* fn_8017B1CC: drops a loaded archive */

static int skipped(u32 move)
{
    for (const char* p = getenv("COLO_SHOWCASE_SKIP"); p && *p;) {
        char* end; u32 v = (u32)strtoul(p, &end, 0);
        if (end == p) break;
        if (v == move) return 1;
        p = *end == ',' ? end + 1 : end;
    }
    return 0;
}

static void wait_frames(int n) { while (n-- > 0) _threadSwitch(); }

/* The disc system's archive slots (fsys: lbl_8047B1B4, lbl_80453FEC.maxSlots, 0x140 bytes each,
 * status at 0x48, the archive's handle at 0xF8). Each model and each move animation the showcase shows
 * loads its archive into one, and nothing in a battle lets those go before it ends: after some 30 the
 * next load waits for a free slot for ever. So after each step, what the showcase loaded is let go
 * again: every archive loaded now that was not there when it began, but the current model's. */
enum { SLOT_SIZE = 0x140, ST_LOADED = 1000, MAX_HANDLES = 128 };
static u32 base_h[MAX_HANDLES], keep_h[MAX_HANDLES];
static int base_n, keep_n;

static int slots_loaded(u32* out, int max)
{
    const gptr arr = rd32(0x8047B1B4);
    const u32 n = rd32(0x80453FEC);
    int k = 0;
    for (u32 i = 0; arr && i < n && i < 256; i++) {
        const gptr sl = arr + i * SLOT_SIZE;
        if (rd32(sl + 0x48) != 0 && k < max) out[k++] = rd32(sl + 0xF8);
    }
    return k;
}
static int has(const u32* a, int n, u32 v) { for (int i = 0; i < n; i++) if (a[i] == v) return 1; return 0; }

static void release_shown(void)
{
    const gptr arr = rd32(0x8047B1B4);
    const u32 n = rd32(0x80453FEC);
    int freed = 0, used = 0;
    for (u32 i = 0; arr && i < n && i < 256; i++) {
        const gptr sl = arr + i * SLOT_SIZE;
        if (rd32(sl + 0x48) == 0) continue;
        const u32 h = rd32(sl + 0xF8);
        if (rd32(sl + 0x48) == ST_LOADED && !has(base_h, base_n, h) && !has(keep_h, keep_n, h)) {
            for (int t = 0; t < 16 && rd32(sl + 0x48) == ST_LOADED && rd32(sl + 0xF8) == h; t++) GSresReleaseById(h);
            if (rd32(sl + 0x48) == 0) { freed++; continue; }
        }
        used++;
    }
    colo_log("showcase: %d archives let go, %d of %u slots in use\n", freed, used, n);
}

/* fightWazaDoEffectFunc itself only plays the extra effects of a few moves (the "wzx type"
 * functions, none for most): the animation every move has is played as the battle script does */
static void play_move(u32 move, gptr user, gptr target)
{
    fightOutPokemonLoadWazaEffect(user, move, 1, 0);
    if (target && target != user) fightOutPokemonLoadWazaEffect(target, move, 2, 0);
    fightOutPokemonWazaEffect(user, move, 1, 1, -1);
    if (target && target != user) fightOutPokemonWazaEffect(target, move, 2, 1, -1);
    fightOutPokemonFreeWazaEffect(user, move, 1);
    if (target && target != user) fightOutPokemonFreeWazaEffect(target, move, 2);
}

static void show_species(gptr attacker, u32 pkx, u32 rare)
{
    if (!pkx) return;
    const gptr old_seq = pokemonGetStatus(attacker, 0, 0xEE, 0);
    u32 before[MAX_HANDLES];
    const int nb = slots_loaded(before, MAX_HANDLES);
    const gptr seq = fn_801DE190(pkx & 0xFFFF, 0, rare);
    if (!seq || !old_seq) return;
    /* the new model's archive(s): kept while it is shown */
    u32 now[MAX_HANDLES];
    const int nn = slots_loaded(now, MAX_HANDLES);
    keep_n = 0;
    for (int i = 0; i < nn; i++) if (!has(before, nb, now[i]) && !has(base_h, base_n, now[i])) keep_h[keep_n++] = now[i];
    battleGridReplacePokemon(old_seq, seq);
    battleGridUpdate();
    pokemonSetStatus(attacker, 0, 0xEE, 0, seq);
    wazaSequenceOwnerFree(old_seq);
    /* a new model is shown by a sequence of its own (as the Pokemon a trainer sends out): here the one
     * Transform ends with (fightWazaWzxTypeFuncHensin: its role 3 played on the new model); each time: without it
     * the model isn't shown (a run with it once: new programs at 2 of 800 species, with it at 33 of 85) */
    fightOutPokemonLoadWazaEffect(attacker, 144, 3, 1);
    fightOutPokemonWazaEffect(attacker, 144, 3, 0, -1);   /* (started, not waited out: the model shows at once) */
    wait_frames(20);
    fightOutPokemonFreeWazaEffect(attacker, 144, 3);
}

/* COLO_SHOWCASE_SYS=1: instead, the battle's own effects (role 4, the generic table's entries: lbl_80478CE0 of them):
 * a Poke Ball's throw, open, out and in for each kind of ball, a catch and a snag, a Shadow Pokemon's aura and Hyper
 * Mode, a shiny's sparkle, ... each played once on the user, as fightOutPokemonDarkPokemonEffect plays its own; the
 * progress file's first number is the effect then */
extern u32 fn_801DDD28(gptr owner, u32 id, u32 role, u32 variant);          /* loads it */
extern void wazaSequenceSysStartWaza(gptr seq, s32 id, s32 role);
extern s32 wazaSequenceSysIsPlayingWaza(gptr seq, s32 id, s32 role);
extern void wazaSequenceSysStopWaza(gptr seq, s32 id, s32 role);            /* stops and frees it */
extern void fightOutPokemonSetVisibility(gptr pokemon, u32 visible);
static void show_effects(gptr user, u32 from, u32 count)
{
    const u32 effects = rd32(0x80478CE0);
    colo_log("showcase: the battle's effects from %u of %u\n", from, effects);
    for (u32 id = from ? from : 1, step = 0; id < effects && step < count; id++, step++) {
        fightOutPokemonSetVisibility(user, 1);   /* (an effect before may have left it hidden: back in its ball) */
        const gptr seq = pokemonGetStatus(user, 0, 0xEE, 0);
        colo_log("showcase: effect %u\n", id);
        if (seq && fn_801DDD28(seq, id, 4, 0)) {
            wazaSequenceSysStartWaza(seq, (s32)id, 4);
            for (int n = 0; n < 1200 && wazaSequenceSysIsPlayingWaza(seq, (s32)id, 4); n++) _threadSwitch();
            wazaSequenceSysStopWaza(seq, (s32)id, 4);
        }
        release_shown();
        state_save(id + 1, 0);
    }
}

void __wrap_fightWazaDoEffectFunc(u32 move, gptr attacker, gptr target, u32 p4)
{
    static int done;
    const char* e = getenv("COLO_SHOWCASE");
    if (e && !done) {
        done = 1;
        u32 m0 = 1, s0 = 1, count = 0xFFFF;
        char* end;
        char saved[64] = "";
        if (!strncmp(e, "auto", 4)) {   /* (count may follow: auto,count) */
            FILE* f = fopen(state_path(), "r");
            if (f) { if (!fgets(saved, sizeof saved, f)) saved[0] = 0; fclose(f); }
            if (e[4] == ',') count = (u32)strtoul(e + 5, NULL, 0);
            e = saved[0] ? saved : "1,1";
            colo_log("showcase: going on from %s (%s)\n", e, state_path());
        }
        m0 = (u32)strtoul(e, &end, 0);
        if (m0 == 0) m0 = 1;
        if (*end == ',') { s0 = (u32)strtoul(end + 1, &end, 0); if (*end == ',') count = (u32)strtoul(end + 1, &end, 0); }
        if (getenv("COLO_SHOWCASE_SYS")) {
            base_n = slots_loaded(base_h, MAX_HANDLES);
            keep_n = 0;
            show_effects(attacker, m0, count);
            colo_log("showcase: done\n");
            __real_fightWazaDoEffectFunc(move, attacker, target, p4);
            return;
        }
        /* the moves there are: past the last, the table hands back its first entry */
        u32 moves = 1;
        const gptr first = wazaDataBiosGetPtr(0);
        while (moves < 0x400 && wazaDataBiosGetPtr(moves) != first) moves++;
        const u32 species_n = species_end(), forms_end = species_n + (u32)colo_pack_looks_count(), steps_end = forms_end + 1;
        base_n = slots_loaded(base_h, MAX_HANDLES);
        extern unsigned int GXPC_FrameCount(void);
        colo_log("showcase: frame %u, user %08x (model %08x), target %08x (model %08x), at move %u\n", GXPC_FrameCount(), attacker,
                 pokemonGetStatus(attacker, 0, 0xEE, 0), target, target ? pokemonGetStatus(target, 0, 0xEE, 0) : 0, move);
        colo_log("showcase: %u moves, species up to %u, from move %u and species %u\n", moves, species_n, m0, s0);
        u32 m = m0, s = s0, last_pkx = ~0u;
        for (u32 step = 0; step < count && (m < moves || s < steps_end); step++) {
            if (s < steps_end) {
                const u32 pkx = s >= species_n ? (s < forms_end ? form_model(s - species_n) : 0)
                              : species_shown(s) ? pokemonGetStatus(0, s, 0x66, 0) & 0xFFFF : 0;
                if (s == forms_end) {
                    extern gptr wazaSequenceOwnerGetModel(gptr owner);
                    const gptr owner = pokemonGetStatus(attacker, 0, 0xEE, 0);
                    show_mega_effects(owner ? wazaSequenceOwnerGetModel(owner) : 0, 0);
                } else if (pkx && pkx != last_pkx) {
                    colo_log("showcase: species %u (model %u)\n", s, pkx);
                    show_species(attacker, pkx, (s & 1) != 0);   /* every other one shiny: its colours */
                    last_pkx = pkx;
                    if (m >= moves) wait_frames(6);   /* (drawn a few frames: its keys seen) */
                }
                s++;
            }
            if (m < moves) {
                const u32 wzx = wazaGetStatus(0, m, 0x1F, 0);
                if (wzx && !skipped(m)) {
                    extern unsigned int GXPC_FrameCount(void);
                    colo_log("showcase: move %u (wzx %u) at frame %u\n", m, wzx, GXPC_FrameCount());
                    play_move(m, attacker, target);
                    wait_frames(4);
                }
                m++;
            }
            release_shown();
            state_save(m, s);   /* (the step done: a stop now goes on with the next) */
        }
        state_save(m, s);
        colo_log("showcase: done\n");
    }
    __real_fightWazaDoEffectFunc(move, attacker, target, p4);
}

#else
/* XD: the same showcase on XD's battle (its own names for the same calls): fightWazaDoEffectFunc(move, user,
 * target, ...) is the battle script's move animation; a model is XD's Sequence_LoadPokemon, put in place the way
 * Transform does it (fightWazaWzxTypeFuncHensin). Its state file is beside XD's settings. XD's own moves are the
 * first 375 rows (the later generations' come after, with the animations of moves before them). */
static const char* state_path(void)
{
    const char* p = getenv("COLO_SHOWCASE_STATE");
    return p && *p ? p : COLO_SWITCH_DIR "/showcase-progress.txt";
}
static void state_save(u32 m, u32 s)
{
    FILE* f = fopen(state_path(), "w");
    if (f) { fprintf(f, "%u,%u\n", m, s); fclose(f); }
}
static int skipped(u32 move)
{
    for (const char* p = getenv("COLO_SHOWCASE_SKIP"); p && *p;) {
        char* end; u32 v = (u32)strtoul(p, &end, 0);
        if (end == p) break;
        if (v == move) return 1;
        p = *end == ',' ? end + 1 : end;
    }
    return 0;
}

extern u32 __real_fightWazaDoEffectFunc(u32 move, gptr user, gptr target, u32 c);
extern void fightOutPokemonLoadWazaEffect(gptr pokemon, u32 move, u32 role, u32 flag);
extern void fightOutPokemonWazaEffect(gptr pokemon, s32 move, s32 role, u32 wait, s32 menu);
extern void fightOutPokemonFreeWazaEffect(gptr pokemon, u32 move, s32 role);
extern gptr fightOutPokemon_GetSequencePtr(gptr pokemon);
extern void fightOutPokemon_SetSequencePtr(gptr pokemon, gptr seq);
extern gptr Sequence_LoadPokemon(u32 pkx, u32 form, u32 rare);
extern void Sequence_Free(gptr seq);
extern void battleGridReplacePokemon(gptr old_seq, gptr new_seq);
extern void battleGridUpdate(void);
extern u32 pokemonDB_GetPkxDataId(u32 species);
extern u32 wazaDB_GetWazawzxdataId(u32 move);
extern void GSthreadSwitch(void);
extern gptr Sequence_GetWaza(gptr seq, u32 wzx, u32 role);
extern unsigned char WazaSequence_IsActive(gptr waza);

static void wait_frames(int n) { while (n-- > 0) GSthreadSwitch(); }

/* the user's and the target's parts started together, then waited for both (at most 20 s of frames) */
static int playing(gptr pokemon, u32 wzx, u32 role)
{
    const gptr seq = fightOutPokemon_GetSequencePtr(pokemon);
    const gptr w = seq ? Sequence_GetWaza(seq, wzx, role) : 0;
    return w && WazaSequence_IsActive(w);
}
static void play_move(u32 move, gptr user, gptr target)
{
    const u32 wzx = wazaDB_GetWazawzxdataId(move);
    const int both = target && target != user;
    fightOutPokemonLoadWazaEffect(user, move, 1, 0);
    if (both) fightOutPokemonLoadWazaEffect(target, move, 2, 0);
    fightOutPokemonWazaEffect(user, (s32)move, 1, 0, -1);
    if (both) fightOutPokemonWazaEffect(target, (s32)move, 2, 0, -1);
    for (int n = 0; n < 1200 && (playing(user, wzx, 1) || (both && playing(target, wzx, 2))); n++) GSthreadSwitch();
    fightOutPokemonFreeWazaEffect(user, move, 1);
    if (both) fightOutPokemonFreeWazaEffect(target, move, 2);
}

/* COLO_SHOWCASE_ANIMS=1: each model plays every animation it has (attacks, hits, faints, ...: parts some show only
 * then), once each at full rate, while the sequence's own end callback is off; then its first again, looped.
 * m_model is ModelSequence's at 0x94 (modelsequenceview.h); the model's end callback and its argument are _GSmodel's
 * at 0x220 and 0x224 (GSmodel/animation.cpp), put back as they were. */
extern u32 GSmodelGetMaxAnimIndex(gptr model);
extern float GSmodelGetAnimFrameCount(gptr model, u32 index);
extern void GSmodelSetAnimIndex(gptr model, u32 index);
extern void GSmodelSetAnimType(gptr model, s32 type);
extern void GSmodelSetAnimRate(gptr model, float rate);
extern void GSmodelSetAnimFrame(gptr model, float frame);
extern void GSmodelStartAnimation(gptr model);
extern void GSmodelSetAnimEndedCallback(gptr model, gptr callback, gptr arg);
static void play_anims(gptr seq)
{
    const gptr model = rd32(seq + 0x94);
    if (!model || rd32(seq + 8) != 1) return;
    const u32 n = GSmodelGetMaxAnimIndex(model);
    const gptr cb = rd32(model + 0x220), cb_arg = rd32(model + 0x224);
    GSmodelSetAnimEndedCallback(model, 0, 0);
    for (u32 a = 0; a < n && a < 32; a++) {
        const float frames = GSmodelGetAnimFrameCount(model, a);
        GSmodelSetAnimIndex(model, a);
        GSmodelSetAnimType(model, 1);
        GSmodelSetAnimRate(model, 1.0f);
        GSmodelSetAnimFrame(model, 0.0f);
        GSmodelStartAnimation(model);
        int wait = frames > 0 && frames < 300 ? (int)frames + 2 : 60;
        wait_frames(wait);
    }
    colo_log("showcase: %u animations\n", n);
    GSmodelSetAnimEndedCallback(model, cb, cb_arg);
    GSmodelSetAnimIndex(model, 0);
    GSmodelSetAnimRate(model, 0.5f);
    GSmodelSetAnimFrame(model, 0.0f);
    GSmodelStartAnimation(model);
}

static void show_model(gptr user, u32 pkx, u32 rare)
{
    const gptr old_seq = fightOutPokemon_GetSequencePtr(user);
    const gptr seq = Sequence_LoadPokemon(pkx, 0, rare);
    if (!seq || !old_seq) return;
    battleGridReplacePokemon(old_seq, seq);
    battleGridUpdate();
    fightOutPokemon_SetSequencePtr(user, seq);
    Sequence_Free(old_seq);
    if (getenv("COLO_SHOWCASE_ANIMS")) play_anims(seq);
    /* the model's own entrance: what Transform plays on its new model (role 3), each time (Colosseum's showed no
     * model without it), started, not waited out */
    fightOutPokemonLoadWazaEffect(user, 144, 3, 1);
    fightOutPokemonWazaEffect(user, 144, 3, 0, -1);
    wait_frames(20);
    fightOutPokemonFreeWazaEffect(user, 144, 3);
}

/* COLO_SHOWCASE_SYS=1: instead, the battle's own effects (role 4, waza_generic_wzx_data's 321): a Poke Ball's
 * throw, open, out and in for each kind of ball, a catch and a snag, a Shadow Pokemon's aura and Hyper Mode, a
 * shiny's sparkle, ... each played once on the user, as fightOutPokemonDarkPokemonEffect plays its own; the
 * progress file's first number is the effect then */
extern void Sequence_LoadWaza(gptr seq, u32 wzx, u32 role, u32 flag);
extern void WazaSequence_Start(gptr waza, u32 flag);
extern void WazaSequence_Free(gptr waza);
extern void Sequence_SetDefaultFlags(gptr seq);
extern void fightOutPokemonSetVisibility(gptr pokemon, u32 visible);
static void play_effect(gptr user, u32 id)
{
    const gptr seq = fightOutPokemon_GetSequencePtr(user);
    if (!seq) return;
    /* an effect before may have left it hidden (back in its ball, fainted): shown again, as the battle does */
    Sequence_SetDefaultFlags(seq);
    fightOutPokemonSetVisibility(user, 1);
    Sequence_LoadWaza(seq, id, 4, 0);
    const gptr w = Sequence_GetWaza(seq, id, 4);
    if (!w) return;
    WazaSequence_Start(w, 1);
    for (int n = 0; n < 1200 && WazaSequence_IsActive(w); n++) GSthreadSwitch();
    WazaSequence_Free(w);
}
static void show_effects(gptr user, u32 from, u32 count)
{
    const u32 effects = 321;
    colo_log("showcase: the battle's effects from %u of %u\n", from, effects);
    for (u32 id = from ? from : 1, step = 0; id < effects && step < count; id++, step++) {
        colo_log("showcase: effect %u\n", id);
        play_effect(user, id);
        state_save(id + 1, 0);
    }
}

u32 __wrap_fightWazaDoEffectFunc(u32 move, gptr user, gptr target, u32 c)
{
    static int done;
    const char* e = getenv("COLO_SHOWCASE");
    if (e && !done) {
        done = 1;
        u32 m = 1, s = 1, count = 0xFFFF;
        char* end;
        char saved[64] = "";
        if (!strncmp(e, "auto", 4)) {
            FILE* f = fopen(state_path(), "r");
            if (f) { if (!fgets(saved, sizeof saved, f)) saved[0] = 0; fclose(f); }
            if (e[4] == ',') count = (u32)strtoul(e + 5, NULL, 0);
            e = saved[0] ? saved : "1,1";
            colo_log("showcase: going on from %s (%s)\n", e, state_path());
        }
        m = (u32)strtoul(e, &end, 0);
        if (m == 0) m = 1;
        if (*end == ',') { s = (u32)strtoul(end + 1, &end, 0); if (*end == ',') count = (u32)strtoul(end + 1, &end, 0); }
        if (getenv("COLO_SHOWCASE_SYS")) {
            show_effects(user, m, count);
            colo_log("showcase: done\n");
            return __real_fightWazaDoEffectFunc(move, user, target, c);
        }
        const u32 moves = 375, species_n = species_end(), forms_end = species_n + (u32)colo_pack_looks_count(), steps_end = forms_end + 1;
        colo_log("showcase: user %08x, target %08x, at move %u; %u moves, species up to %u, from move %u and species %u\n",
                 user, target, move, moves, species_n, m, s);
        u32 last_pkx = ~0u;
        for (u32 step = 0; step < count && (m < moves || s < steps_end); step++) {
            if (s < steps_end) {
                const u32 pkx = s >= species_n ? (s < forms_end ? form_model(s - species_n) : 0)
                              : species_shown(s) ? pokemonDB_GetPkxDataId(s) : 0;
                if (s == forms_end) {
                    const gptr seq = fightOutPokemon_GetSequencePtr(user);
                    show_mega_effects(seq && rd32(seq + 8) == 1 ? rd32(seq + 0x94) : 0, seq ? rd32(seq + 0x34) : 0);   /* (a ModelSequence's model, camera) */
                } else if (pkx && pkx != last_pkx) {
                    colo_log("showcase: species %u (model %u)\n", s, pkx);
                    show_model(user, pkx, s & 1);   /* every other one shiny: its colours */
                    last_pkx = pkx;
                    if (m >= moves) wait_frames(10);
                }
                s++;
            }
            if (m < moves) {
                const u32 wzx = wazaDB_GetWazawzxdataId(m);
                if (wzx && !skipped(m)) {
                    colo_log("showcase: move %u (wzx %u)\n", m, wzx);
                    play_move(m, user, target);
                }
                m++;
            }
            state_save(m, s);
        }
        colo_log("showcase: done\n");
    }
    return __real_fightWazaDoEffectFunc(move, user, target, c);
}
#endif
