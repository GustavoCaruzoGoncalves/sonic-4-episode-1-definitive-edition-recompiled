#ifndef PS3RECOMP_TROPHY_OVERLAY_H
#define PS3RECOMP_TROPHY_OVERLAY_H

#ifdef __cplusplus
extern "C" {
#endif

enum {
    TROPHY_OVERLAY_W = 760,
    TROPHY_OVERLAY_H = 180
};

typedef struct TrophyOverlayNotice {
    int trophy_id;
    int grade;
    int message;            /* not a trophy: the runtime's own notice, its text is in trophy_text.h */
    char name[128];
    char detail[256];
    /* Optional English fallback used ONLY by the software bitmap overlay when
     * name/detail contains non-Latin scripts (e.g., CJK) that have no 8x8 glyph. */
    char name_en[128];
    char detail_en[256];
    const unsigned char* icon_rgba;
    int icon_w;
    int icon_h;
} TrophyOverlayNotice;

void trophy_overlay_configure_from_env(void);
void trophy_overlay_enqueue(const TrophyOverlayNotice* notice);
int trophy_overlay_active(void);
/* RGBA8 tightly packed. Returns 1 when a notification is visible.
 * slide_px is the current horizontal offset for the caller to apply. */
int trophy_overlay_raster(unsigned char* rgba, int w, int h, int* slide_px, float* alpha);

#ifdef __cplusplus
}
#endif

#endif
