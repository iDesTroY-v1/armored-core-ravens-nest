/* The game picker shown when the program is started without arguments. */
#ifndef TRILOGY_MENU_H
#define TRILOGY_MENU_H
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
    const char *title;
    const char *art;      /* PNG shown on the card, or "" */
    const char *note;     /* why it can't be picked, or NULL if it can */
    int discs;            /* a two-disc game: bit 0 = disc 1 is there, bit 1 = disc 2; else 0 */
} MenuEntry;
/* Returns the index picked, or -1 to quit. For a two-disc game *disc is 0 or 1. */
int trilogy_menu(const MenuEntry *entries, int count, const char *ini_path, int *disc);
#ifdef __cplusplus
}
#endif
#endif
