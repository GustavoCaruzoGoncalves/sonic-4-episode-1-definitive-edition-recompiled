/* texture_ahead.h -- textures the game has loaded but not drawn yet.
 *
 * The renderer used to make a texture at its first draw. The game loads all of an act before it
 * starts, 3 to 19 seconds earlier, so everything new on the screen cost its frame the picture's
 * creation and, on Android, its decoding: up to 60 pictures and 190 ms at once. Now the game says
 * when a texture is loaded (guest_hooks.cpp) and the renderer makes a few in each frame.
 *
 * An act loads 300 to 1300 textures and draws about 150 of them. All of them, decoded, would take
 * 400 MB more on a telephone. So only those known to be drawn are made ahead: texture_ahead_list.inc
 * names the ones of the game, and a file beside the pipeline cache those this device has drawn
 * besides (other languages, mods). A name is a hash of the picture's size, format and some bytes.
 *
 * A texture that is missed here is made at its first draw, as before; one whose bytes change later
 * is found by the renderer's own check. */
#ifndef SONIC4_TEXTURE_AHEAD_H
#define SONIC4_TEXTURE_AHEAD_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { TEXTURE_AHEAD_WORDS = 5 };
/* The registers the game will set for it, in the order of the RSX: offset, format, swizzle, size,
 * pitch and depth. regs is where the game keeps them. */
typedef struct { uint32_t regs, word[TEXTURE_AHEAD_WORDS]; } texture_ahead;

/* The list of loaded textures: any thread adds, the renderer's thread takes. */
void texture_ahead_add(const texture_ahead* t);
int  texture_ahead_take(texture_ahead* out);
/* PS3RECOMP_TEXTURE_AHEAD=0 turns it off, =log (2) also tells about each one. */
int  texture_ahead_on(void);

/* The rest is for the renderer's thread only. Never 0. */
uint64_t texture_ahead_name(const uint8_t* bytes, uint32_t size, uint32_t format, uint32_t w, uint32_t h, uint32_t levels);
int  texture_ahead_known(uint64_t name);
void texture_ahead_drawn(uint64_t name);     /* the game drew it: known from now on */
void texture_ahead_save(void);               /* writes what is new; nothing when nothing is */

#ifdef __cplusplus
}
#endif
#endif
