/* online_text.c -- the keyboard of the system, where there is none on the desk. */
#include "online_ranking.h"
#ifdef __ANDROID__
#include <SDL.h>
#endif
#ifdef __SWITCH__
void nx_online_keyboard(void);   /* runtime/switch/online */
#endif

void online_text_input(int wanted);
/* Every frame of the title, from the game's thread: only a change does something. */
void online_text_input(int wanted)
{
    static int now;
    if (now == wanted) return;
    now = wanted;
#ifdef __ANDROID__
    if (wanted) SDL_StartTextInput();
    else SDL_StopTextInput();
#elif defined(__SWITCH__)
    if (wanted) nx_online_keyboard();
#endif
}
