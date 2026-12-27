/* The menus' live background (Switch, and the PC test launcher/test/mapbg-test.sh): a place of the shown game in 3D, made
 * at runtime from the player's own disc (nothing of the game is shipped), under a slowly drifting camera. Colosseum: the
 * Outskirt Stand (S1_out), XD: the Pokémon HQ Lab (M5_out). On the title screen the camera stands closer and the game's
 * Pokémon are in the scene (Colosseum Espeon and Umbreon, XD Shadow Lugia: titlemodels.c's models); from the title to the
 * menus it moves over, eased.
 *
 * Use: once a frame where the background goes, mapbg_draw(); it starts the disc reader itself (a thread of its own) and
 * returns 0 until the place is up, or when it is off or can't be (the caller then draws its own background). On the
 * title screen call mapbg_title() before it, each frame. mapbg_free() before the renderer goes (joins the reader).
 * Off with COLO_LAUNCHER_BG=off in the game's settings.txt; =still renders the place once and only pans the picture
 * (cheapest); =live (the default) renders it each frame, sharp (1.5x the screen, scaled down). */
#ifndef COLO_MAPBG_H
#define COLO_MAPBG_H
#include <SDL.h>
#include <stddef.h>

/* Draws game xd's place (1 XD) over the whole 1280x720 layout (px: output pixels per layout pixel), with the tint that
 * keeps text readable (dark: the dark skin). iso: the game's disc; dir: its folder (settings.txt). 1 when drawn. */
int mapbg_draw(SDL_Renderer* ren, int xd, const char* iso, const char* dir, double now, int dark, float px);
/* the caller's frame-step clock (launcher.c frame_step): mapbg_draw names its warm-up, cast and render to it */
void mapbg_step_hook(void (*f)(const char*));
/* the save Play continues (its .dat): the title shows its party with the hero (made again when the file changes); none
 * set, or no party in it: the game's own Pokémon. Call it each frame or when it changes. */
void mapbg_party(const char* save);
/* (the PC test: this party of national numbers instead of a save's, n -1 off; -s: species s of the generations file) */
void mapbg_party_test(const int* national, int n);
/* The folder of the later generations' files (ORRE_DIR/generations, sd-extras.js; "" none): a save's Pokémon that isn't on
 * the disc (Generation 4 on, a form of the 3DS games) stands on the title with its 3D model from the fullest file there
 * (read on the cast's thread, the model never cached: ~10 ms to make from the file's 0.4-0.8 MB; the file's index is, in
 * <dir>/cache/packs-index.bin, mapbg.c's head). One whose model can't be had (no
 * file, no models in it, damaged, doesn't load) stands there as Ditto (Pikachu when Ditto can't be made), with a log line
 * saying why. Both games' casts; a change makes a save's cast again. */
void mapbg_generations(const char* folder);
/* (tests: the shown cast's members, what each is (-1 the hero, a national number, 100000 + species for a generations
 * file's model); how many, -1 while one is being made or uploaded) */
int mapbg_cast_members(int* what, int max);
/* The title's hero, as Customize says the story is played (the launcher's ui/titlehero.h): `spec` (n bytes, at most
 * MAPBG_HERO_SPEC, copied) is what it is made of, compared byte for byte; a changed one makes the cast again once no cast
 * is being made (the models of the Pokémon already up are kept). On the cast's thread, with the hero the save is stamped
 * with (tb_hero_stamp; -1 no save): key() says which model that is (0: the game's own, titlemodels.c's actor), make() makes
 * it (a dexmodel payload, malloc'd; NULL with why: the game's own then), given the game's own as the title has it (own,
 * own_size: to repaint the game's own hero, not another of its models). The last one made is kept in
 * <dir>/cache/title-hero.bin under its key. Call it each frame or when it changes; make NULL: the game's own hero. */
enum { MAPBG_HERO_SPEC = 2048 };
typedef struct {
    unsigned long long (*key)(const void* spec, int save_hero, int xd);
    unsigned char* (*make)(const void* spec, int save_hero, int xd, const char* iso, const unsigned char* own, size_t own_size,
                           size_t* size, char* why, size_t ws);
} MapbgHeroMaker;
void mapbg_hero(const MapbgHeroMaker* make, const void* spec, size_t n);
int mapbg_hero_shown(unsigned long long* key);   /* (tests: 1 when the cast up has its hero, and that hero's key) */
/* this frame is the title screen: the title shot, with the Pokémon (call before mapbg_draw) */
void mapbg_title(void);
/* whether game xd's place is drawn now (the title screen leaves out its own Pokémon then) */
int mapbg_up(int xd);
/* whether it is on its way (on, not failed): until it is up the menus keep to their plain shade, no stand-in of their own */
int mapbg_cast(void);   /* the title's cast is loaded (it comes a moment after the place) */
void mapbg_park(void);   /* before another game is shown: this one's place is kept, the other's comes back */
/* The other game's place and title cast made beside the shown one (the Orre Launcher, after the first is up; and before
 * a switch), call it each frame after mapbg_draw: it is drawn off the screen so its programs compile; save: its save
 * (the party), title: its title shot; hero, spec, n: its title hero, as mapbg_hero. 1 when it is ready to be shown (mapbg_park then shows it at once), or when it can't
 * be (off, no disc, failed); a ready one costs nothing more. Its uploads take a few ms a frame (dexmodel_upload): the
 * shown place keeps moving. Its clock starts when it is first drawn on the screen, half a second in. */
int mapbg_prepare(SDL_Renderer* ren, int xd, const char* iso, const char* dir, const char* save, int title, const MapbgHeroMaker* hero,
                 const void* spec, size_t n, double now, float px);
/* the shown place's clock at `now`: seconds since it was up (its camera, its Pokémon), -1 when none is up (tests) */
double mapbg_seconds(double now);
void mapbg_hold(int on);   /* the shown place waits (black) for the other game's, which is made beside it at full speed; 9 s at most */
int mapbg_revealed(void);   /* the fade-in has begun (the Pokémon are ready), or there will be no place */
int mapbg_coming(void);
/* the reader joined, every model and texture freed (before the renderer goes, or the NRO ends) */
void mapbg_free(void);

/* What the background keeps of the disc in <dir>/cache/ (bake.h), made the same way by launcher/export on a PC: the
 * Pokédex's index (species to National number, heights) and one Pokémon's model; both open *dx only when the cache lacks
 * them. mapbg_export makes all of it (and the title's own cast, titlemodels.c) for Pokémon 1 to `last`: how many files
 * are there for the disc now; why: the first that failed. */
#include "bake.h"
struct DexDisc;
int mapbg_pokedex_index(const char* iso, const char* dir, uint64_t disc, struct DexDisc** dx, BakeSet* out, char* why, size_t ws);
int mapbg_export(int xd, const char* iso, const char* dir, int last, char* why, size_t ws);
unsigned char* mapbg_pokemon_model(const char* iso, const char* dir, uint64_t disc, struct DexDisc** dx, int national, size_t* size, char* why, size_t ws);

#endif
