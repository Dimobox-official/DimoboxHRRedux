// PC: inflate одним вызовом через stb_image (zlib-формат)
#pragma once
#include <cstdint>
#define Z_OK 0
#define Z_STREAM_END 1
#define Z_FINISH 4
#define Z_DATA_ERROR (-3)
struct z_stream { const uint8_t* next_in = nullptr; unsigned avail_in = 0; uint8_t* next_out = nullptr; unsigned avail_out = 0; unsigned long total_out = 0; };
inline int inflateInit(z_stream*) { return Z_OK; }
int inflate(z_stream* z, int flush);
inline int inflateEnd(z_stream*) { return Z_OK; }
