#include <SDL.h>
#include <aaudio/AAudio.h>

struct AAudioStreamBuilder {
    AAudioStream_dataCallback callback = nullptr;
    void* user = nullptr;
    int channels = 2;
    int format = AAUDIO_FORMAT_PCM_FLOAT;
};
struct AAudioStream {
    AAudioStreamBuilder config;
    SDL_AudioDeviceID device = 0;
    SDL_AudioSpec actual{};
};

aaudio_result_t AAudio_createStreamBuilder(AAudioStreamBuilder** out) {
    *out = new AAudioStreamBuilder;
    return AAUDIO_OK;
}
void AAudioStreamBuilder_setFormat(AAudioStreamBuilder* b, aaudio_format_t f) { b->format = f; }
void AAudioStreamBuilder_setChannelCount(AAudioStreamBuilder* b, int32_t n) { b->channels = n; }
void AAudioStreamBuilder_setPerformanceMode(AAudioStreamBuilder*, int32_t) {}
void AAudioStreamBuilder_setSharingMode(AAudioStreamBuilder*, int32_t) {}
void AAudioStreamBuilder_setDataCallback(AAudioStreamBuilder* b, AAudioStream_dataCallback cb, void* u) {
    b->callback = cb;
    b->user = u;
}
void AAudioStreamBuilder_setErrorCallback(AAudioStreamBuilder*, AAudioStream_errorCallback, void*) {}
aaudio_result_t AAudioStreamBuilder_delete(AAudioStreamBuilder* b) { delete b; return AAUDIO_OK; }
static void SDLCALL mix(void* userdata, Uint8* bytes, int length) {
    auto* s = static_cast<AAudioStream*>(userdata);
    std::memset(bytes, 0, length);
    s->config.callback(s, s->config.user, bytes, length / (2 * sizeof(float)));
}
aaudio_result_t AAudioStreamBuilder_openStream(AAudioStreamBuilder* b, AAudioStream** out) {
    *out = nullptr;
    if (!b->callback || b->channels != 2 || b->format != AAUDIO_FORMAT_PCM_FLOAT)
        return AAUDIO_ERROR_DISCONNECTED;
    auto s = std::make_unique<AAudioStream>();
    s->config = *b;
    SDL_AudioSpec spec{};
    spec.freq = 48000;
    spec.format = AUDIO_F32SYS;
    spec.channels = 2;
    spec.samples = 512;
    spec.callback = mix;
    spec.userdata = s.get();
    s->device = SDL_OpenAudioDevice(nullptr, 0, &spec, &s->actual,
        SDL_AUDIO_ALLOW_FREQUENCY_CHANGE | SDL_AUDIO_ALLOW_SAMPLES_CHANGE);
    if (!s->device) {
        std::fprintf(stderr, "SDL audio unavailable: %s\n", SDL_GetError());
        return AAUDIO_ERROR_DISCONNECTED;
    }
    *out = s.release();
    return AAUDIO_OK;
}
int32_t AAudioStream_getSampleRate(AAudioStream* s) { return s->actual.freq; }
int32_t AAudioStream_getBufferSizeInFrames(AAudioStream* s) { return s->actual.samples; }
aaudio_result_t AAudioStream_requestStart(AAudioStream* s) { SDL_PauseAudioDevice(s->device, 0); return AAUDIO_OK; }
aaudio_result_t AAudioStream_requestPause(AAudioStream* s) { SDL_PauseAudioDevice(s->device, 1); return AAUDIO_OK; }
aaudio_result_t AAudioStream_requestStop(AAudioStream* s) { return AAudioStream_requestPause(s); }
aaudio_result_t AAudioStream_close(AAudioStream* s) {
    SDL_CloseAudioDevice(s->device);
    delete s;
    return AAUDIO_OK;
}
