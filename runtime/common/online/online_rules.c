/* online_rules.c -- which result an act gives and what a board number means.
 *
 * Both follow the game (NPEB00153): 000B3EB8 writes the records, 0012720C numbers the boards.
 */
#include "online_ranking.h"
#include <stdio.h>
#include <string.h>

#define ACTS 17u
#define NO_TIME 36000u
#define MAX_SCORE 999999990u

int online_result_of(const online_act_end* end, s4on_result* out)
{
    memset(out, 0, sizeof *out);
    const uint32_t id = end->stage_id;
    const int special = id >= 21u;
    if (id > 27u || end->mode > 1u) return 0;
    if (special && !end->cleared) return 0;   /* the game keeps nothing of a lost one */
    out->stage = special ? ACTS + id - 21u : id < 16u ? id : 16u;
    out->super_sonic = !special && end->super_sonic;
    out->abilities = end->abilities;
    out->tag = end->tag;
    const int timed = end->frames > 0u && end->frames < NO_TIME;
    if (end->mode == 1u) {
        out->metric = 0u;
        out->value = end->frames;
        return timed;
    }
    out->metric = 1u;
    out->value = (end->score > MAX_SCORE ? MAX_SCORE : end->score) / 10u * 10u;
    out->time_frames = timed ? end->frames : 0u;
    if (!special) {
        out->has_parts = 1u;
        out->base = end->base;
        out->ring_bonus = end->ring_bonus;
        out->time_bonus = end->time_bonus;
    }
    return 1;
}

int online_board(uint32_t board, uint32_t super_flag, s4on_result* out)
{
    memset(out, 0, sizeof *out);
    if (board < 6u * ACTS) {
        const uint32_t form = board % 3u;
        out->stage = board / 6u;
        out->metric = board % 6u >= 3u;
        out->super_sonic = form == 2u || (form == 0u && super_flag);
        return 1;
    }
    if (board < 116u) {
        out->stage = ACTS + (board - 6u * ACTS) / 2u;
        out->metric = board % 2u;
        return 1;
    }
    return 0;
}

int online_kept_out(const char* file, const s4on_result* r)
{
    FILE* f = fopen(file, "r");
    unsigned stage, metric, value;
    int found = 0;
    if (!f) return 0;
    while (!found && fscanf(f, "%u %u %u", &stage, &metric, &value) == 3)
        found = stage == r->stage && metric == r->metric && value == r->value;
    fclose(f);
    return found;
}

void online_keep_out(const char* file, const s4on_result* r)
{
    if (online_kept_out(file, r)) return;
    FILE* f = fopen(file, "a");
    if (!f) { fprintf(stderr, "[online] cannot write %s\n", file); return; }
    fprintf(f, "%u %u %u\n", (unsigned)r->stage, (unsigned)r->metric, (unsigned)r->value);
    fclose(f);
}
