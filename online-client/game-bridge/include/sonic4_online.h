/* sonic4_online.h -- the online client as the game sees it.
 *
 * Implemented in Rust (online-client/game-bridge) and loaded at run time: without the library,
 * a server or a session, the game is the offline one. No call waits for the network or a disk;
 * the work happens on threads of the library.
 */
#ifndef SONIC4_ONLINE_H
#define SONIC4_ONLINE_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define S4ON_ABI 1u
#define S4ON_ROWS 32

typedef struct {
    uint32_t stage;        /* 0-16 acts, 17-23 special stages */
    uint32_t metric;       /* 0 time in frames, 1 score */
    uint32_t value;
    uint32_t time_frames;  /* length of the act, 0 if unknown */
    uint32_t super_sonic;
    uint32_t abilities;    /* added moves used: 1 Drop Dash, 2 Peel Out */
    uint32_t tag;          /* what the game stores beside the record */
    uint32_t has_parts;    /* the score of an act: base + ring_bonus + time_bonus */
    uint32_t base, ring_bonus, time_bonus;
} s4on_result;

typedef struct {
    uint32_t position, rank, value, super_sonic, tag, mine;
    uint64_t achieved_ms;  /* Unix */
    char     name[24];
} s4on_row;

enum { S4ON_OK = 0, S4ON_NOT_BEST = 1, S4ON_OFFLINE = 2, S4ON_SIGNED_OUT = 3, S4ON_REFUSED = 4 };

typedef struct {
    uint32_t status;
    uint32_t rank;         /* after an upload */
    uint32_t players;      /* on the board */
    uint32_t count;        /* rows filled */
    s4on_row rows[S4ON_ROWS];
} s4on_answer;

/* S4ON_ABI of the library. */
uint32_t s4on_abi(void);
/* Opens the session kept in dir. 1 when somebody is signed in. */
int  s4on_start(const char* dir, const char* server, const char* game_version);
/* The player's name, NUL-terminated. 0 when signed out. */
int  s4on_name(char* out, uint32_t size);
/* An act ended: kept on this device and sent when possible. */
void s4on_act_result(const s4on_result* result);
/* The game's own ranking requests. They return a number for s4on_poll, or 0. */
int  s4on_upload(const s4on_result* result);
int  s4on_ranking(uint32_t board, uint32_t start, uint32_t count);
int  s4on_own_entry(uint32_t board);
/* 1 when finished: out is filled and the number forgotten. 0 while running. */
int  s4on_poll(int request, s4on_answer* out);
void s4on_drop(int request);

#ifdef __cplusplus
}
#endif
#endif
