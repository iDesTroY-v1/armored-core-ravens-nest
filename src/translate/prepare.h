/* prepare.cpp: what the app makes from the player's discs before the first game. */
#ifndef PREPARE_H
#define PREPARE_H
#ifdef __cplusplus
extern "C" {
#endif
typedef struct { const char *id, *title, *cue; } PrepareGame;      /* cue: "" if the disc is not there */
/* Checks the discs and makes the picker's pictures that are missing, with a screen that shows
 * how far it is. run: plays a disc without a window up to a frame, saves that picture and
 * leaves the process (main.c); it is called in processes of its own. bad[i] is set, with the
 * reason in why[i], where a disc can't be used. 0 if the player left. */
int prepare_games(const PrepareGame *games, int n, const char *art_dir,
                  void (*run)(const char *cue, const char *bmp, int frame, int skip_intros, char *why, unsigned size),
                  int *bad, char (*why)[400]);
#ifdef __cplusplus
}
#endif
#endif
