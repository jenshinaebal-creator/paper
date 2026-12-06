#ifndef PAPER_MAINLIB_STATE_H
#define PAPER_MAINLIB_STATE_H

#include <stdint.h>

// Set by every dynamic-returning helper right before it returns; the inline
// assembly shim in MainLib.paper moves it into rax after the helper leaves the
// payload in rax, matching the Paper dynamic return ABI (tag in rax, payload in
// rdx). The runtime is single-threaded, so one slot is enough.
int64_t main_rt_last_tag;

#endif
