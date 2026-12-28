/* cellResc.c declares usleep(unsigned); newlib has usleep(useconds_t), a long. */
#pragma once
#include <unistd.h>
#define usleep nx_usleep
