/* Making a game's code on the device: see translate.c. */
#ifndef TRANSLATE_H
#define TRANSLATE_H
#include <stddef.h>
#include "../runtime/game.h"
#include "../runtime/recomp.h"

typedef struct TranslateMap {
    const GameInfo *game;
    const unsigned char *map;      /* where its functions are: tools/make_map.py */
    size_t size;
    RecompModule *modules;         /* filled in by translate_game */
    unsigned *module_count;
} TranslateMap;
extern const TranslateMap translate_maps[];   /* one for each of recomp_games */

/* Translates the game whose disc is open. 1 if it is ready to run; else why has the reason. */
int translate_game(const GameInfo *game, char *why, size_t size);
#endif
