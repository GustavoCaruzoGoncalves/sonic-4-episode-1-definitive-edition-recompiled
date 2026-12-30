/* np_ranking.h -- an optional leaderboard service behind sceNpScore.
 *
 * Null by default: then nothing changes. A title's own feature may install one before the guest
 * starts; the player then counts as signed in to the network while signed_in() says so, and the
 * score requests go to it. Every function returns at once and may be called from any thread.
 */
#ifndef NP_RANKING_H
#define NP_RANKING_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define NP_RANKING_ROWS 101   /* the player and 100 friends */
typedef struct {
    char     online_id[17];
    uint32_t position, rank;
    int64_t  score;
    uint32_t info[2];          /* first words of the title's own game info */
    uint64_t recorded_unix_ms;
} np_ranking_row;
typedef struct {
    int32_t  error;            /* 0, or what the transaction ends with */
    uint32_t rank, total, count;
    np_ranking_row rows[NP_RANKING_ROWS];
} np_ranking_reply;

typedef struct {
    int         (*signed_in)(void);
    const char* (*online_id)(void);
    /* These return a request number, or 0. */
    int  (*record)(uint32_t board, int64_t score, const uint32_t info[2]);
    int  (*range)(uint32_t board, uint32_t start, uint32_t count);
    int  (*own)(uint32_t board);
    int  (*friends)(uint32_t board);                      /* the player and their friends */
    int  (*poll)(int request, np_ranking_reply* reply);   /* 1 when finished */
    void (*drop)(int request);
    uint32_t (*friend_count)(void);
    int  (*friend_id)(uint32_t index, char online_id[17]);
} np_ranking_service;

extern const np_ranking_service* np_ranking;
/* Called once while the modules are registered, after the environment is complete. */
extern void (*np_ranking_startup)(void);
static inline int np_ranking_active(void) { return np_ranking && np_ranking->signed_in(); }

#ifdef __cplusplus
}
#endif
#endif
