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

/* Installs the service when the launcher named a library and a server. */
void online_ranking_install(void);
void online_ranking_act_end(const online_act_end* end);

#ifdef __cplusplus
}
#endif
#endif
