/* Remote control for development, over the local network. One TCP connection carries one
 * command: "<token> <verb> <arguments>\n", answered with "OK <size> <note>\n" and the
 * data, or "ERR <reason>\n". A UDP packet "sonic4-dev?" is answered with the name.
 * Only files below the root are reachable, and there is no command that deletes. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define NX_DEVLINK_PORT 28290
typedef struct {
    const char* name;                                  /* "agent" or "game" */
    const char* root;                                  /* no slash at the end */
    size_t (*info)(char* out, size_t size);
    size_t (*screenshot)(void* out, size_t size);      /* JPEG; 0 on failure */
    size_t (*log)(uint64_t* cursor, char* out, size_t size);   /* may be NULL */
    int    (*run)(const char* path, const char* args); /* path is below the root; 0 = accepted */
    int    (*stop)(void);
    int    (*key)(unsigned buttons, unsigned lx, unsigned ly, unsigned ms);  /* may be NULL */
    int    (*touch)(unsigned ms, const float (*path)[4], int fingers);          /* from x y to x y, 1280x720; may be NULL */
    int    (*pad)(const char* what, char* out, size_t size);                    /* nx_virtual_pads.c; may be NULL */
} nx_devlink_app;
int  nx_devlink_open(const nx_devlink_app* app);       /* 1 = listening; needs <root>/dev.token */
int  nx_devlink_poll(int timeout_ms);                  /* serves at most one command; -1 = reopen */
void nx_devlink_close(void);
/* nx_devinfo.c */
size_t nx_dev_info(char* out, size_t size);
size_t nx_dev_screenshot(void* out, size_t size);
int    nx_dev_sockets(void);
/* nx_virtual_pads.c */
int    nx_virtual_pad(const char* what, char* out, size_t size);
void   nx_virtual_pads_close(void);
#ifdef __cplusplus
}
#endif
