#include "beta_levels.h"
#include <stdlib.h>

static int on = -1;

int sonic4_beta_act(unsigned stage)
{
    if (on < 0) {
        const char* v = getenv("SONIC4_BETA_LEVELS");
        on = v && v[0] == '1' && !v[1];
    }
    return on && (stage == SONIC4_BETA_CASINO || stage == SONIC4_BETA_LABYRINTH);
}

void sonic4_beta_unavailable(void) { on = 0; }
