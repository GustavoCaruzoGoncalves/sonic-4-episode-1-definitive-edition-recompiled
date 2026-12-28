// See nx_input.cpp.
#pragma once
#include <switch.h>
void nx_input_start(const char* folder, bool play);
void nx_input_update(void);       // every few milliseconds, from one thread
int  nx_input_key(unsigned buttons, unsigned x, unsigned y, unsigned ms);
int  nx_input_touch(unsigned ms, const float (*path)[4], int fingers);
