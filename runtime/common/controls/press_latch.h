#ifndef PRESS_LATCH_H
#define PRESS_LATCH_H
/* A button of the screen that goes down and up between two readings of the game would never be seen: the game asks
 * for the state once per step, and a slow device takes long steps. A press is kept until it was read and for at least
 * two steps. One thread writes the state, another reads it. */
#include <pthread.h>
#include <stdint.h>

#define PRESS_LATCH_MS 34u

typedef struct press_latch {
    pthread_mutex_t lock;
    uint32_t now;           /* down at this moment */
    uint32_t kept;          /* went down, not shown long enough yet */
    int      read;          /* `kept` was handed out since the last press */
    uint64_t at;            /* of the last press, in ms */
} press_latch;

#define PRESS_LATCH_INIT { PTHREAD_MUTEX_INITIALIZER, 0, 0, 0, 0 }

static inline void press_latch_set(press_latch* l, uint32_t buttons, uint64_t ms)
{
    pthread_mutex_lock(&l->lock);
    const uint32_t fresh = buttons & ~l->now;
    if (fresh) { l->kept |= fresh; l->read = 0; l->at = ms; }
    l->now = buttons;
    pthread_mutex_unlock(&l->lock);
}

static inline uint32_t press_latch_get(press_latch* l, uint64_t ms)
{
    pthread_mutex_lock(&l->lock);
    if (l->read && ms - l->at >= PRESS_LATCH_MS) l->kept = 0;
    l->read = 1;
    const uint32_t out = l->now | l->kept;
    pthread_mutex_unlock(&l->lock);
    return out;
}

/* Everything up at once: the window lost the focus, or the controls were hidden. */
static inline void press_latch_clear(press_latch* l)
{
    pthread_mutex_lock(&l->lock);
    l->now = l->kept = 0; l->read = 0;
    pthread_mutex_unlock(&l->lock);
}
#endif
