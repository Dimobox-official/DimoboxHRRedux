// PC: журнал вместо logcat (stdout + hrpc.log). Автор: dimobox
#pragma once
enum { ANDROID_LOG_UNKNOWN = 0, ANDROID_LOG_DEFAULT, ANDROID_LOG_VERBOSE, ANDROID_LOG_DEBUG, ANDROID_LOG_INFO, ANDROID_LOG_WARN, ANDROID_LOG_ERROR, ANDROID_LOG_FATAL };
#ifdef __cplusplus
extern "C"
#endif
int __android_log_print(int prio, const char* tag, const char* fmt, ...);
