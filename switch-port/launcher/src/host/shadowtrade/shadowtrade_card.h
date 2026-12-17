/* Shadowtrade, part 3: a game's card (teambuild.c's TbCard) as shadowtrade_client.h's ShAccess, the PC's cardAccess:
 * save-pokemon.js editCard's side of it. Each call opens the card afresh, so what it shows is what is on the SD card now.
 * read: the newest copy as the PC's cardCopies gives it (forms as rows, boxes 4 to 32 in one piece, the entries beside the
 * save loaded). edit: the save is backed up (the `backup` callback), the change is run on a copy of each of the card's copies
 * (newest first, forms as rows) and what changed goes back as the card keeps it; the entries a copy added go to the file
 * beside the save (.shadows) and are named by the copy's stamp, then the card is written (tb_card_commit). The card is written
 * only when the newest copy changed. launcher/test/shadowtrade-card-test.sh checks the written files against the PC's. */
#pragma once
#include "shadowtrade_client.h"

typedef struct {
    char path[460];                      /* the card file: pokemon_colosseum.dat or PokemonXD.dat */
    int xd;
    int (*backup)(void* user, const char* reason);   /* <0: the backup failed, nothing is changed */
    void* user;
    ShCtx snap;                          /* read()'s answer, freed at the next read or edit */
    int have_snap;
    ShAccess access;
} ShCard;

/* sets card up and returns its access; free it with sh_card_close */
ShAccess* sh_card_open(ShCard* card, const char* dat_path, int xd, int (*backup)(void* user, const char* reason), void* user);
void sh_card_close(ShCard* card);
