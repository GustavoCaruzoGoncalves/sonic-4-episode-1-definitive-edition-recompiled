#ifndef PS3RECOMP_TROPHY_PACK_H
#define PS3RECOMP_TROPHY_PACK_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define TROPHY_PACK_MAX 128
#define TROPHY_PACK_NAME 128
#define TROPHY_PACK_DETAIL 256

typedef struct TrophyPackEntry {
    int id;
    int grade; /* SCE_NP_TROPHY_GRADE_* */
    int hidden;
    int pid;
    char name[TROPHY_PACK_NAME];
    char detail[TROPHY_PACK_DETAIL];
    char name_en[TROPHY_PACK_NAME];
    char detail_en[TROPHY_PACK_DETAIL];
    unsigned char* icon_rgba;
    int icon_w;
    int icon_h;
} TrophyPackEntry;

typedef struct TrophyPack {
    int loaded;
    char comm_id[16];
    char set_version[16];
    char title[128];
    char description[256];
    int count;
    int platinum;
    int gold;
    int silver;
    int bronze;
    TrophyPackEntry trophies[TROPHY_PACK_MAX];
} TrophyPack;

/* Load TROPHY.TRP. lang is a launcher/PS3 code such as en, ja, fr, de, es, it.
 * Unknown languages fall back to the English TROP.SFM / TROP_01.SFM. */
int trophy_pack_load_trp(const char* trp_path, const char* lang, TrophyPack* out);
int trophy_pack_find_trp(char* out, size_t out_size);
void trophy_pack_free(TrophyPack* pack);
const TrophyPackEntry* trophy_pack_find(const TrophyPack* pack, int id);

#ifdef __cplusplus
}
#endif

#endif
