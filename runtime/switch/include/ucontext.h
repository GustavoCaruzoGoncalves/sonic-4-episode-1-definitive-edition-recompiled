#pragma once
#include <signal.h>
#include <stdint.h>
typedef struct { uint64_t fault_address, regs[31], sp, pc, pstate; unsigned char __reserved[16]; } mcontext_t;
typedef struct ucontext { struct ucontext* uc_link; mcontext_t uc_mcontext; } ucontext_t;
