// HR Redux Mobile — звук: банки FMOD FSB4 из data/sound/*.fsb и микшер на AAudio. Автор: dimobox
// Кодеки сэмплов в FSB4: PCM16 (0x10), Xbox IMA ADPCM (0x400000, блок 36 байт на канал = 64 сэмпла),
// MPEG (0x200, Layer II — свой декодер mp2.cpp). Данные сэмплов выровнены по 32 байта от начала блока данных.
#pragma once
#include <aaudio/AAudio.h>
#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include "archive.h"

struct Pcm {
    std::vector<int16_t> s;   // чередующиеся каналы
    int ch = 1, rate = 44100;
    size_t frames() const { return ch ? s.size() / ch : 0; }
};

class SoundLib {
public:
    // загружает заголовки банков (сами звуки декодируются при первом обращении)
    void open(const Archives& A, const std::vector<std::string>& banks);
    // все варианты звука: сэмплы банка, чьё имя начинается с prefix (например "hero-hit_pain")
    std::vector<const Pcm*> group(const std::string& bank, const std::string& prefix);
    const Pcm* get(const std::string& bank, const std::string& name);
private:
    struct Sample { std::string name; uint32_t off, size, mode, len; int rate, ch; std::unique_ptr<Pcm> pcm; bool tried = false; uint32_t hs = 0, he = 0; };   // hs..he — заголовок сэмпла FSB5 (для Vorbis)
    struct Bank { std::vector<uint8_t> data; std::vector<Sample> samples; };
    std::map<std::string, Bank> banks;
    const Pcm* decode(Bank& b, Sample& s);
};

// набор вариантов одного звука, при проигрывании выбирается случайный
struct Sfx {
    std::vector<const Pcm*> v;
    bool ok() const { return !v.empty(); }
    const Pcm* pick() const;
};

class Mixer {
public:
    bool start();
    void stop();
    void pause(bool p);
    // проиграть один раз; vol 0..1, pan -1..1; возвращает id голоса
    int play(const Pcm* p, float vol, float pan = 0, bool loop = false, float pitch = 1);
    // Единственная дорожка брифинга или ролика. Обычные эффекты не могут её вытеснить.
    int playNarration(const Pcm* p, float vol, bool loop = false, double frame = 0);
    void stopVoice(int id, float fadeSec = 0.05f);
    void stopAll();   // сразу, перед освобождением звуков
    // пауза игры: звучащие сейчас голоса замирают (меню играет своё); false — продолжить; dropHeld — выбросить замершие
    void holdAll(bool on);
    void holdVoice(int id, bool on);
    bool playing(int id);
    void dropHeld();
    void setVolume(int id, float vol);
    void seek(int id, double frame);   // перейти к кадру звука (звук ролика догоняет видео)
    // звук в мире: громкость и панорама от положения слушателя
    int play3d(const Pcm* p, const float* pos, float vol, float range = 40, float pitch = 1);
    void listener(const float* pos, const float* fwd);
    int rate() const { return outRate; }
private:
    struct Voice { const Pcm* p = nullptr; double pos = 0, step = 1; float vol = 0, pan = 0, fade = 0; bool loop = false, active = false, held = false; int id = 0; };
    static aaudio_data_callback_result_t cb(AAudioStream*, void* user, void* data, int32_t frames);
    static void errCb(AAudioStream*, void* user, aaudio_result_t err);
    void mix(float* out, int frames);
    AAudioStream* stream = nullptr;
    std::mutex mu;
    static constexpr int effectSlots = 32;
    Voice voices[effectSlots+1];
    float backgroundGain = 1.f;
    int nextId = 1, outRate = 48000;
    float lpos[3] = {0, 0, 0}, lright[3] = {1, 0, 0};
    std::atomic<bool> restart{false};
};
