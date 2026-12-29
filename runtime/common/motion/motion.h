/* Motion controls: one sample format for every platform, turned into the four sensor words
 * the PS3 pad delivers. No platform and no game code in here; docs/MOTION_CONTROLS.
 *
 * Frame of a sample, seen by the player holding the controller:
 *   +X to the right, +Y out of the face with the buttons, +Z towards the player.
 * accel is specific force in g: a controller lying flat reads (0, +1, 0).
 * gyro is in degrees per second, right-handed around the same axes. */
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

enum { MOTION_ACCEL = 1, MOTION_GYRO = 2 };

/* The device is held at any angle (a phone, a console in the hands): where gravity lies between
 * Y and Z is taken as its flat position. The tilt to the sides is never touched. */
enum { MOTION_ANY_PITCH = 4 };

/* The screen is held too, and cannot be turned as far as a pad: the same lean counts for more to the sides. */
enum { MOTION_SCREEN = 8 };

enum { MOTION_NO_SOURCE = 0 };

typedef struct motion_sample {
    uint64_t time_ns;       /* motion_now(), when the sample arrived */
    uint32_t source;        /* as given to motion_source() */
    uint32_t flags;         /* MOTION_ACCEL is required, MOTION_GYRO only where there is one */
    float accel[3], gyro[3];
} motion_sample;

typedef enum motion_state {
    MOTION_OFF,             /* the option of the game is off */
    MOTION_SEARCHING,       /* on, no adapter has said yet what there is */
    MOTION_UNAVAILABLE,     /* on, nothing here has sensors */
    MOTION_WAITING,         /* on, there is a sensor, it is not delivering */
    MOTION_WORKING
} motion_state;

/* SENSOR_X, SENSOR_Y, SENSOR_Z, SENSOR_G of a pad that lies still and flat. */
#define MOTION_REST_X 512
#define MOTION_REST_Y 399
#define MOTION_REST_Z 512
#define MOTION_REST_G 512

uint64_t motion_now(void);              /* monotonic, ns */

/* The game's side. */
void motion_set_wanted(int on);         /* the option, each time the pad is read */
void motion_packet(uint64_t now, uint16_t out[4]);
motion_state motion_status(uint64_t now);
int motion_notice_due(uint64_t now);    /* 1 once, a while after it is turned on or lost with nothing to use */

/* The adapter's side; one thread at a time. */
int motion_wanted(void);                /* 0: leave the sensors switched off */
void motion_source(uint32_t id);        /* what is in use now, MOTION_NO_SOURCE for nothing */
int motion_publish(const motion_sample* s);   /* 0: refused */

/* A phone or tablet: its own axes (m/s2, rad/s) and how far the picture is turned (0..3, the
 * ROTATION_* of Android) into the frame above. */
void motion_from_screen(int rotation, const float in[3], float out[3]);

#ifdef __cplusplus
}
#endif
