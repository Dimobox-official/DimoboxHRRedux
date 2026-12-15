// PC: то немногое из POSIX, что нужно движку
#pragma once
#include <io.h>
#include <cstdint>
#include <cstddef>
// byte counts follow pointer width. The archive offset is always 64-bit.
typedef std::intptr_t ssize_t;
typedef long long off64_t;
ssize_t pread64(int fd, void* buf, size_t n, off64_t off);
inline ssize_t pread(int fd, void* buf, size_t n, long long off) { return pread64(fd, buf, n, off); }
int usleep(unsigned us);
