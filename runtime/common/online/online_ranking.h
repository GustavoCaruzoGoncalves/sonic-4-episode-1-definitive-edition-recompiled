/* online_ranking.h -- the game's results and Rankings screen on the project's own server.
 * See docs/ONLINE_INTEGRATION/GAME_CLIENT_INTEGRATION.md. */
#ifndef SONIC4_ONLINE_RANKING_H
#define SONIC4_ONLINE_RANKING_H
#include <stdint.h>
#include "sonic4_online.h"
#ifdef __cplusplus
extern "C" {
#endif

/* What the game holds as an act ends. */
typedef struct {
    uint32_t stage_id;     /* 0-15 acts, 16-20 the parts of the last one, 21-27 special stages */
    uint32_t mode;         /* 0 normal, 1 Time Attack */
    uint32_t score, frames;
    uint32_t base, ring_bonus, time_bonus;
    int      super_sonic, cleared;
    uint32_t abilities, tag;
} online_act_end;

/* The result to send, by the rules the game uses for its own records. 0: none. */
int  online_result_of(const online_act_end* end, s4on_result* out);
/* Stage, kind and form behind one of the game's 116 board numbers. 0: no such board. */
int  online_board(uint32_t board, uint32_t super_flag, s4on_result* out);

/* The game's Rankings screen sends the records of the save, whatever made them. Results that must
 * stay out of the rankings are therefore written down, one per line, in a file beside the save. */
void online_keep_out(const char* file, const s4on_result* r);
int  online_kept_out(const char* file, const s4on_result* r);

/* Installs the service when the launcher named a library and a server. */
void online_ranking_install(void);
void online_ranking_act_end(const online_act_end* end);
/* An act that is not comparable: neither its result nor the record it leaves in the save is sent. */
void online_ranking_act_unranked(const online_act_end* end);
/* The stage on the screen as the rankings count it, or -1 (guest_hooks.cpp). Any thread. */
int  online_stage_now(void);
extern volatile int online_at_title;

/* The accounts panel of the library, for title_hooks.cpp. NULL until everything is loaded, and
 * for good when the launcher described no panel. */
typedef struct {
    uint32_t (*profile)(char*, uint32_t);
    int  (*save_path)(char*, uint32_t);
    int  (*unlocked)(uint32_t, uint32_t*, uint64_t*);
    void (*panel_start)(const char*);
    void (*panel_open)(uint32_t);
    void (*panel_key)(uint32_t);
    void (*panel_text)(const char*);
    int  (*panel_field)(char*, char*, uint32_t);
    uint32_t (*panel_state)(void);
    void (*panel_icon)(uint32_t, const uint8_t*);
    uint32_t (*badge_width)(void);
    int  (*sheet)(uint32_t*);
} online_panel_api;
const online_panel_api* online_panel(void);
/* From the thread of the game, before it hands out achievements (title_hooks.cpp). */
void online_adopt_achievements(void);
/* From the window: a key as text ("\b", "\n" and "\x1b" too). 1 when the panel took it. */
int  online_panel_types(void);
int  online_panel_typed(const char* utf8);

#ifdef __cplusplus
}
#endif
#endif
