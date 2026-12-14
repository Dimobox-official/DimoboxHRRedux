// PC: AAudio поверх WASAPI (общий режим, float стерео, поток с событием)
#pragma once
#include <cstdint>
typedef int32_t aaudio_result_t; typedef int32_t aaudio_format_t; typedef int32_t aaudio_data_callback_result_t;
struct AAudioStream; struct AAudioStreamBuilder;
enum { AAUDIO_OK = 0, AAUDIO_ERROR_DISCONNECTED = -899, AAUDIO_FORMAT_PCM_FLOAT = 2, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY = 12,
       AAUDIO_SHARING_MODE_SHARED = 1, AAUDIO_CALLBACK_RESULT_CONTINUE = 0, AAUDIO_CALLBACK_RESULT_STOP = 1 };
typedef aaudio_data_callback_result_t (*AAudioStream_dataCallback)(AAudioStream*, void* user, void* data, int32_t frames);
typedef void (*AAudioStream_errorCallback)(AAudioStream*, void* user, aaudio_result_t err);
aaudio_result_t AAudio_createStreamBuilder(AAudioStreamBuilder** b);
void AAudioStreamBuilder_setFormat(AAudioStreamBuilder*, aaudio_format_t);
void AAudioStreamBuilder_setChannelCount(AAudioStreamBuilder*, int32_t);
void AAudioStreamBuilder_setPerformanceMode(AAudioStreamBuilder*, int32_t);
void AAudioStreamBuilder_setSharingMode(AAudioStreamBuilder*, int32_t);
void AAudioStreamBuilder_setDataCallback(AAudioStreamBuilder*, AAudioStream_dataCallback, void*);
void AAudioStreamBuilder_setErrorCallback(AAudioStreamBuilder*, AAudioStream_errorCallback, void*);
aaudio_result_t AAudioStreamBuilder_openStream(AAudioStreamBuilder*, AAudioStream**);
aaudio_result_t AAudioStreamBuilder_delete(AAudioStreamBuilder*);
int32_t AAudioStream_getSampleRate(AAudioStream*);
int32_t AAudioStream_getBufferSizeInFrames(AAudioStream*);
aaudio_result_t AAudioStream_requestStart(AAudioStream*);
aaudio_result_t AAudioStream_requestPause(AAudioStream*);
aaudio_result_t AAudioStream_requestStop(AAudioStream*);
aaudio_result_t AAudioStream_close(AAudioStream*);
