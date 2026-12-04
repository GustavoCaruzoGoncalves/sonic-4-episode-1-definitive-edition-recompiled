/* ps3_user_keys.h -- platform keys read from the user's own keys file.
 *
 * No key material is compiled into the runtime. Code that needs one of the
 * platform constants (EDAT/SDAT, NPDRM klicensees) asks for it by section name,
 * and the value comes from the scetool-style INI named by $PS3RECOMP_KEYS_FILE:
 *
 *   [EDAT_KEY_0]
 *   key=<32 hex chars>
 *
 * A missing variable, file or section returns 0 and the caller refuses the
 * operation, the same as an unknown key. */
#ifndef PS3_USER_KEYS_H
#define PS3_USER_KEYS_H

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static inline int ps3_user_key_nibble(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static inline int ps3_user_key(const char* section, uint8_t* out, size_t len)
{
    const char* path = getenv("PS3RECOMP_KEYS_FILE");
    if (!path || !*path || !section) return 0;
    FILE* f = fopen(path, "r");
    if (!f) return 0;
    const size_t slen = strlen(section);
    char line[512];
    int in_section = 0, ok = 0;
    while (!ok && fgets(line, sizeof line, f)) {
        char* p = line;
        while (isspace((unsigned char)*p)) p++;
        if (*p == '[') {
            char* e = strchr(p, ']');
            in_section = e && (size_t)(e - p - 1) == slen && strncmp(p + 1, section, slen) == 0;
            continue;
        }
        if (!in_section || (strncmp(p, "key=", 4) != 0 && strncmp(p, "KEY=", 4) != 0)) continue;
        p += 4;
        size_t i = 0;
        for (; i < len; i++) {
            int hi = ps3_user_key_nibble((unsigned char)p[2 * i]);
            int lo = hi < 0 ? -1 : ps3_user_key_nibble((unsigned char)p[2 * i + 1]);
            if (lo < 0) break;
            out[i] = (uint8_t)((hi << 4) | lo);
        }
        ok = (i == len);
        if (!ok) break;
    }
    fclose(f);
    return ok;
}

#endif
