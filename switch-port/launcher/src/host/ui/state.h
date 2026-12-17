/* state.h: what launcher.c and the page headers (storypage.h, teampage.h, pokepage.h, managepage.h) share, declared
 * once and first, so launcher.c's own code can reach them before the headers are included. NOT enough to make the headers'
 * order free: pokepage.h uses teampage.h's editor state, teampage.h the Online lists of launcher.c, storypage.h the Pokedex (all
 * of that would have to be declared here too). Included by launcher.c after the
 * library headers, before anything else of its own: it holds only types, the page table's struct, the globals of the
 * page that is open, and the prototypes a page header's functions are called through from another file.
 *
 * To add a page: a P_ id below, its draw function (and the rest it needs) declared here, one line in PAGES
 * (launcher.c, "the pages"), and its name in the top bar's TOPBAR_ORDER. Nothing else in launcher.c asks which page it is. */
#ifndef LAUNCHER_STATE_H
#define LAUNCHER_STATE_H

enum { P_PLAY, P_SAVES, P_POKEDEX, P_JUKEBOX, P_ONLINE, P_SETTINGS, P_CUSTOMIZE, P_NEWS, P_STORY, P_POKEMON, NPAGES };

/* a thing the frame drew that can be touched or focused (item() in launcher.c), by kind (I_*) and the arg it was drawn with */
typedef struct { SDL_FRect r; int kind, arg, touch_only; } Item;

/* A page: everything launcher.c asks of one, in one row of PAGES (launcher.c), indexed by its P_ id. A field left out
 * (NULL) means the page has nothing for it. */
typedef struct {
    const char* (*name)(void);                      /* its label in the top bar */
    void (*draw)(void);                             /* the whole page, once a frame */
    void (*activate)(int kind, int arg, int dir);   /* A or a touch on an item of a kind activate() in launcher.c doesn't know */
    void (*answer)(void);                           /* A on the question this page asked (asking_kind says which) */
    void (*focus_moved)(const Item* it);            /* the focus is on this item (resolve_focus): the page's own scrolling and selection */
    const char* (*hints)(void);                     /* the hint line at the bottom right; NULL: the common one */
    void (*enter)(void);                            /* go() arrives on the page (also when it was already open) */
    void (*leave)(void);                            /* go() leaves it for another page */
} Page;

/* the page table (launcher.c, "the pages") */
static const Page PAGES[NPAGES];

/* the page that is open, where the focus is on each page, and the question being asked over it (draw_question, answer) */
static int page, focus[NPAGES], subtab, release_sel;
static const char* asking;
static int asking_kind;
static int tp_modal;     /* a dialog of the Battles tab's is open */
static int tp_virtual;   /* (the Pokémon page's edit runs in the same editor) */
static int pk_sel;       /* the Pokémon page's focused slot (pokepage.h) */

/* ---- the pages' functions, as the other files call them (each defined in the header named) */
/* storypage.h */
static void draw_story(void);
static int story_for_play(void);
static void story_close(void);
static void se_leave(void);
static void se_answer(void);
static void se_focus_moved(int kind, int arg);
static void se_activate(int kind, int arg, int dir);
/* managepage.h */
static void draw_manage(float x, float top, float w);
static void man_enter(void);
static void man_activate(int kind, int arg);
static void man_answer(void);
/* pokepage.h */
static void draw_pokemon(void);
static void pk_activate(int kind, int arg, int dir);
static void pk_enter(void);
static void pk_leave(void);
static void pk_box_step(int d);
static int pk_trade_back(void);
static int tp_here(void);
/* teampage.h */
static int tp_party_env(char* t, size_t size, size_t* n);
static void tp_host_env(char* t, size_t size, size_t* n);
static void tp_save(void);
static void tp_answer(void);
static int tp_activate(int kind, int arg, int dir);
static int tp_refuse(const TbRules* r, const char* what, int cross);
static int tp_packs_file(const TbRules* r, char* out, size_t n);
static long tp_mech_env(const TbRules* r);
static void tp_room_rules(TbRules* r);

#endif
