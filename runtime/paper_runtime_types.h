#ifndef PAPER_RUNTIME_TYPES_H
#define PAPER_RUNTIME_TYPES_H

#include <stdint.h>
#include <stddef.h>

// Shared low-level layouts for the Paper-hosted runtime. The C bodies embedded
// in runtime/*.paper use these through <C_IMPORT>"paper_runtime_types.h"<C_IMPORT>;
// they must match the C++ runtime exactly.
#define PAPER_MAX_ALLOCATION (64LL * 1024 * 1024)
#define PAPER_MAX_VECTOR_ELEMENTS (1LL << 26)

typedef struct PaperRtVector {
    int64_t length;
    int64_t capacity;
    int64_t elemSize;
    unsigned char *data;
} PaperRtVector;

typedef struct PaperRtBytes {
    int64_t length;
    int64_t capacity;
    unsigned char *data;
} PaperRtBytes;

// Defined by MainLib.paper, called from StdFileIO.paper and Vector.paper too.
int64_t main_rt_write(int64_t tag, int64_t payload, int64_t toStderr);
int64_t main_rt_write_stream(int64_t stream, int64_t tag, int64_t payload);
void main_rt_fail(char *message);
int64_t main_rt_bytes_alloc(int64_t length);

#endif
