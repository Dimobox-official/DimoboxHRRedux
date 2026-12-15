#pragma once
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <limits>
#include <memory>
#include <string>
#include <unistd.h>
#if defined(__APPLE__) && defined(HR_AUDIO_WORKER)
#include <sys/resource.h>
#include <pthread/qos.h>
// macOS process priorities are not Linux per-thread nice values.
#define setpriority(which, tid, value) pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, 0)
#endif
