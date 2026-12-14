#pragma once
#include <cstdio>
#define ANDROID_LOG_INFO 4
static inline int __android_log_print(int, const char*, const char* f, ...) { return 0; }
