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

#define S4ON_ABI 2u
#define S4ON_ROWS 101    /* the player and 100 friends */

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
int  s4on_start(const char* dir, const char* server, const char* game_version, const char* gamedata);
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

/* ---- friends ---- */
int  s4on_friends_ranking(uint32_t board);     /* the player and their friends, best first */
/* The list as last seen, also without a connection. */
uint32_t s4on_friend_count(void);
int  s4on_friend_name(uint32_t index, char* out, uint32_t size);
/* What friends may see: the stage on the screen, or -1. Cheap; call it as often as you like. */
void s4on_stage(int stage);

/* ---- accounts ---- */
/* Where the active profile keeps its trophies, relative to the game data folder; empty for the
 * first profile. Returns a number that grows when that, the save or s4on_unlocked changes. */
uint32_t s4on_profile(char* out, uint32_t size);
/* The folder that holds its save folder, below the game data too: a player can have several
 * games in progress. */
int  s4on_save_path(char* out, uint32_t size);
/* Achievements the account has from other devices: 0 after the last one. */
int  s4on_unlocked(uint32_t index, uint32_t* id, uint64_t* unix_time);

/* The panel is a picture painted by a thread of the library; the game shows it, passes the
 * buttons on and plays the sounds. */
#define S4ON_SHEET_W 1320
#define S4ON_SHEET_H 1048
#define S4ON_SHEET_SCALE 1.5f                  /* pixels per unit of the game's 960x720 canvas */
#define S4ON_SOLID_Y 6                         /* the middle of some white rows, to tint */
#define S4ON_BADGE_Y 16                        /* s4on_badge_width() x S4ON_BADGE_H */
#define S4ON_BADGE_H 126
#define S4ON_PANEL_Y 146
#define S4ON_PANEL_H 900
enum { S4ON_AT_TITLE = 0, S4ON_FOR_RANKINGS = 1, S4ON_AFTER_CHANGE = 2 };
enum { S4ON_KEY_UP = 0, S4ON_KEY_DOWN, S4ON_KEY_LEFT, S4ON_KEY_RIGHT, S4ON_KEY_CONFIRM, S4ON_KEY_BACK,
       S4ON_KEY_DELETE, S4ON_KEY_SHIFT, S4ON_KEY_DONE, S4ON_KEYS };
enum { S4ON_PANEL_THERE = 1, S4ON_PANEL_OPEN = 2, S4ON_PANEL_TYPING = 4, S4ON_PANEL_SIGNED_IN = 8, S4ON_PANEL_ONLINE = 16 /* there is a server */ };
void s4on_panel_start(const char* description_file);
void s4on_panel_open(uint32_t reason);
void s4on_panel_key(uint32_t key);
/* From a keyboard, while S4ON_PANEL_TYPING: letters, "\b", "\n" or "\x1b"; "\x18" empties the field. */
void s4on_panel_text(const char* utf8);
/* What is being written, for a keyboard that shows the text itself. 0: nothing, 1: a text, 2: a
 * password (its content is not told). */
int  s4on_panel_field(char* name, char* value, uint32_t size);
uint32_t s4on_panel_state(void);
/* 96x96 RGBA of a button as it is on the player's controller: 0 the one that opens the panel,
 * 1 confirm, 2 back, 3 delete, 4 capitals, 5 done. */
void s4on_panel_icon(uint32_t which, const uint8_t* rgba);
uint32_t s4on_badge_width(void);
/* Copies the rows that changed, as bytes alpha, red, green, blue. 0: nothing did. */
int  s4on_sheet(uint32_t* picture);

#ifdef __cplusplus
}
#endif
#endif
