/* The stage video behind the launcher: an MPEG-1 video stream in memory, one RGBA frame at a time. */
#include <stddef.h>

#define PLM_NO_STDIO
#define PL_MPEG_IMPLEMENTATION
#include "pl_mpeg.h"

typedef struct {
    plm_video_t *video;
    const uint8_t *bytes;
    size_t length, at;
} stage_video;

/* The decoder shifts what it has read out of its buffer, so it gets the stream in pieces:
 * the stream itself is read-only, and is read again from the start. */
static void load(plm_buffer_t *buffer, void *user)
{
    stage_video *self = user;
    size_t left = self->length - self->at;
    size_t size = left < 65536 ? left : 65536;
    if (size == 0) {
        plm_buffer_signal_end(buffer);
        return;
    }
    plm_buffer_write(buffer, (uint8_t *)self->bytes + self->at, size);
    self->at += size;
}

void stage_video_close(stage_video *self)
{
    plm_video_destroy(self->video);
    free(self);
}

/* NULL if the stream has no picture. `bytes` must outlive the decoder. */
stage_video *stage_video_open(const uint8_t *bytes, size_t length, int *width, int *height)
{
    stage_video *self = calloc(1, sizeof *self);
    if (!self)
        return NULL;
    self->bytes = bytes;
    self->length = length;
    plm_buffer_t *buffer = plm_buffer_create_with_capacity(262144);
    plm_buffer_set_load_callback(buffer, load, self);
    self->video = plm_video_create_with_buffer(buffer, 1);
    if (!plm_video_has_header(self->video)) {
        stage_video_close(self);
        return NULL;
    }
    *width = plm_video_get_width(self->video);
    *height = plm_video_get_height(self->video);
    return self;
}

/* Writes the colours of the next frame, starting over after the last. The alpha bytes are left alone. */
int stage_video_next(stage_video *self, uint8_t *rgba, int stride)
{
    plm_frame_t *frame = plm_video_decode(self->video);
    if (!frame) {
        self->at = 0;
        plm_video_rewind(self->video);
        frame = plm_video_decode(self->video);
    }
    if (!frame)
        return 0;
    plm_frame_to_rgba(frame, rgba, stride);
    return 1;
}
