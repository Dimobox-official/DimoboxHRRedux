// HR Redux Mobile — звук. Автор: dimobox
// FSB4: "FSB4", i32 число сэмплов, размер заголовков, размер данных, версия, режим; заголовки сэмплов с 48:
//   u16 размер, char имя[30], u32 длина (сэмплы), сжатый размер, начало/конец петли, режим, i32 частота,
//   u16 громкость, s16 панорама, u16 приоритет, u16 каналы, ...
// Данные: 48 + размер заголовков, каждый сэмпл выровнен по 32 байта.
#include "audio.h"
#include "mp2.h"
#include "music.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <android/log.h>
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "HRMobile", __VA_ARGS__)

static uint32_t rd32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t rd16(const uint8_t* p) { return p[0] | p[1] << 8; }

void SoundLib::open(const Archives& A, const std::vector<std::string>& names) {
    for (auto& n : names) {
        if (banks.count(n)) continue;
        Bank b;
        if (!A.read("data/sound/" + n + ".fsb", b.data) || b.data.size() < 48) {
            LOGI("sound: нет банка %s", n.c_str());
            continue;
        }
        if (memcmp(b.data.data(), "FSB5", 4) == 0) {
            // FSB5: версия, число, размер заголовков, таблицы имён, данных, кодек (7 — IMA, 11 — MPEG, 2 — PCM16)
            const uint8_t* d = b.data.data();
            uint32_t ver = rd32(d + 4), cnt = rd32(d + 8), sh = rd32(d + 12), nts = rd32(d + 16), ds = rd32(d + 20), codec = rd32(d + 24);
            uint32_t hdr = ver == 1 ? 0x3C : 0x40, mode = codec == 7 ? 0x400000 : codec == 11 ? 0x200 : codec == 2 ? 0x10 : codec == 15 ? 0x80000000u : 0;   // 15 — Vorbis (голоса character_human_2)
            if (!mode) { LOGI("sound: %s — кодек FSB5 %u не поддержан", n.c_str(), codec); continue; }
            static const int FR[11] = {4000, 8000, 11000, 11025, 16000, 22050, 24000, 32000, 44100, 48000, 96000};
            size_t o = hdr;
            std::vector<Sample> v;
            for (uint32_t i = 0; i < cnt && o + 8 <= b.data.size(); i++) {
                uint64_t h = rd32(d + o) | ((uint64_t)rd32(d + o + 4) << 32);
                Sample s; s.hs = (uint32_t)o; o += 8;
                bool next = h & 1;
                s.rate = FR[std::min<int>(10, (h >> 1) & 15)];
                static const int CH[4] = {1, 2, 6, 8};
                s.ch = CH[(h >> 5) & 3];
                s.off = (uint32_t)(((h >> 7) & ((1u << 27) - 1)) * 32);
                s.len = (uint32_t)(h >> 34);
                s.mode = mode;
                while (next && o + 4 <= b.data.size()) {
                    uint32_t c = rd32(d + o); o += 4;
                    next = c & 1; uint32_t csz = (c >> 1) & 0xFFFFFF, ct = c >> 25;
                    if (ct == 1) s.ch = d[o];
                    else if (ct == 2) s.rate = (int)rd32(d + o);
                    o += csz;
                }
                s.he = (uint32_t)o;
                if (nts) { uint32_t pn = rd32(d + hdr + sh + 4 * i); const char* nm = (const char*)d + hdr + sh + pn; s.name.assign(nm, strnlen(nm, 64)); }
                v.push_back(std::move(s));
            }
            uint32_t base = hdr + sh + nts;
            for (size_t i = 0; i < v.size(); i++) {
                uint32_t end = i + 1 < v.size() ? v[i + 1].off : ds;
                v[i].size = end - v[i].off; v[i].off += base;
                if (v[i].off + v[i].size <= b.data.size()) b.samples.push_back(std::move(v[i]));
            }
            LOGI("sound: %s (FSB5) — %zu сэмплов", n.c_str(), b.samples.size());
            banks[n] = std::move(b);
            continue;
        }
        if (memcmp(b.data.data(), "FSB4", 4) != 0) { LOGI("sound: %s — неизвестный формат", n.c_str()); continue; }
        const uint8_t* d = b.data.data();
        int cnt = (int)rd32(d + 4); uint32_t sh = rd32(d + 8);
        size_t o = 48; uint32_t doff = 0, base = 48 + sh;
        for (int i = 0; i < cnt && o + 64 <= b.data.size(); i++) {
            Sample s;
            uint16_t size = rd16(d + o);
            const char* nm = (const char*)d + o + 2;
            s.name.assign(nm, strnlen(nm, 30));
            s.len = rd32(d + o + 32);
            s.size = rd32(d + o + 36);
            s.mode = rd32(d + o + 48);
            s.rate = (int)rd32(d + o + 52);
            s.ch = std::max(1, (int)rd16(d + o + 62));
            doff = (doff + 31) & ~31u;
            s.off = base + doff;
            doff += s.size;
            if (s.off + s.size <= b.data.size()) b.samples.push_back(std::move(s));
            o += size ? size : 80;
        }
        LOGI("sound: %s — %zu сэмплов", n.c_str(), b.samples.size());
        banks[n] = std::move(b);
    }
}

// ---------- Xbox IMA ADPCM: блок 36 байт на канал, 4 байта заголовка (s16 сэмпл, u8 шаг) + 64 полубайта ----------
static const int IMA_STEP[89] = {7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118,
    130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552,
    1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899,
    15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
static const int IMA_IDX[16] = {-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8};

static void decodeIma(const uint8_t* d, size_t size, int ch, Pcm& out) {
    size_t block = 36 * ch, nb = size / block;
    out.s.resize(nb * 64 * ch);
    for (size_t b = 0; b < nb; b++) {
        const uint8_t* p = d + b * block;
        for (int c = 0; c < ch; c++) {
            int pred = (int16_t)rd16(p + 4 * c), idx = std::min(88, (int)p[4 * c + 2]);
            int16_t* o = &out.s[(b * 64) * ch + c];
            // данные канала: по 4 байта (8 полубайтов) вперемешку с другими каналами
            for (int k = 0; k < 8; k++) {
                const uint8_t* q = p + 4 * ch + (k * ch + c) * 4;
                for (int j = 0; j < 8; j++) {
                    int n = (q[j >> 1] >> ((j & 1) * 4)) & 15;
                    int step = IMA_STEP[idx], diff = step >> 3;
                    if (n & 1) diff += step >> 2;
                    if (n & 2) diff += step >> 1;
                    if (n & 4) diff += step;
                    pred += (n & 8) ? -diff : diff;
                    pred = std::max(-32768, std::min(32767, pred));
                    idx = std::max(0, std::min(88, idx + IMA_IDX[n]));
                    o[(k * 8 + j) * ch] = (int16_t)pred;
                }
            }
        }
    }
}

const Pcm* SoundLib::decode(Bank& b, Sample& s) {
    if (s.tried) return s.pcm.get();
    s.tried = true;
    std::unique_ptr<Pcm> p(new Pcm());
    p->ch = s.ch; p->rate = s.rate;
    const uint8_t* d = b.data.data() + s.off;
    bool ok = true;
    if (s.mode & 0x200) ok = decodeMp2(d, s.size, p->s, p->ch, p->rate);   // MPEG-1 Layer II
    else if (s.mode & 0x400000) decodeIma(d, s.size, s.ch, *p);
    else if (s.mode & 0x10) { p->s.resize(std::min<size_t>(s.size / 2, (size_t)s.len * s.ch)); memcpy(p->s.data(), d, p->s.size() * 2); }
    else if (s.mode & 0x80000000u) {   // Vorbis: мини-банк FSB5 из одного сэмпла -> AMediaCodec (music.cpp)
        const uint8_t* bd = b.data.data();
        uint32_t hdr = rd32(bd + 4) == 1 ? 0x3C : 0x40, shN = s.he - s.hs;
        std::vector<uint8_t> m(hdr + shN + s.size);
        memcpy(m.data(), bd, hdr);
        uint32_t one = 1, zero = 0;
        memcpy(&m[8], &one, 4); memcpy(&m[12], &shN, 4); memcpy(&m[16], &zero, 4); memcpy(&m[20], &s.size, 4);
        memcpy(&m[hdr], bd + s.hs, shN);
        uint64_t q; memcpy(&q, &m[hdr], 8); q &= ~(((uint64_t)((1u << 27) - 1)) << 7); memcpy(&m[hdr], &q, 8);
        memcpy(&m[hdr + shN], d, s.size);
        ok = decodeFsbVorbis(m, "", *p);
    }
    else ok = false;
    if (!ok || p->s.empty()) { LOGI("sound: не декодирован %s (режим %x)", s.name.c_str(), s.mode); return nullptr; }
    if (s.len && p->frames() > s.len) p->s.resize((size_t)s.len * p->ch);
    s.pcm = std::move(p);
    return s.pcm.get();
}

const Pcm* SoundLib::get(const std::string& bank, const std::string& name) {
    auto it = banks.find(bank);
    if (it == banks.end()) return nullptr;
    const std::string key = lower(name);
    for (auto& s : it->second.samples) if (lower(s.name) == key) return decode(it->second, s);
    return nullptr;
}

std::vector<const Pcm*> SoundLib::group(const std::string& bank, const std::string& prefix) {
    std::vector<const Pcm*> r;
    auto it = banks.find(bank);
    if (it == banks.end()) return r;
    for (auto& s : it->second.samples)
        if (s.name.compare(0, prefix.size(), prefix) == 0)
            if (const Pcm* p = decode(it->second, s)) r.push_back(p);
    if (r.empty()) LOGI("sound: нет звуков %s/%s*", bank.c_str(), prefix.c_str());
    return r;
}

const Pcm* Sfx::pick() const { return v.empty() ? nullptr : v[rand() % v.size()]; }

// ---------------- микшер ----------------
bool Mixer::start() {
    if (stream) return true;
    AAudioStreamBuilder* b;
    if (AAudio_createStreamBuilder(&b) != AAUDIO_OK) return false;
    AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_FLOAT);
    AAudioStreamBuilder_setChannelCount(b, 2);
    AAudioStreamBuilder_setPerformanceMode(b, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
    AAudioStreamBuilder_setSharingMode(b, AAUDIO_SHARING_MODE_SHARED);
    AAudioStreamBuilder_setDataCallback(b, cb, this);
    AAudioStreamBuilder_setErrorCallback(b, errCb, this);
    aaudio_result_t r = AAudioStreamBuilder_openStream(b, &stream);
    AAudioStreamBuilder_delete(b);
    if (r != AAUDIO_OK) { LOGI("audio: не открыт поток (%d)", r); stream = nullptr; return false; }
    outRate = AAudioStream_getSampleRate(stream);
    r = AAudioStream_requestStart(stream);
    if (r != AAUDIO_OK) {
        LOGI("audio: stream start failed (%d)",r);
        AAudioStream_close(stream); stream = nullptr; return false;
    }
    LOGI("audio: %d Гц, буфер %d", outRate, AAudioStream_getBufferSizeInFrames(stream));
    return true;
}

void Mixer::stop() {
    if (!stream) return;
    AAudioStream_requestStop(stream);
    AAudioStream_close(stream);
    stream = nullptr;
}

void Mixer::pause(bool p) {
    if (restart.exchange(false)) { stop(); start(); }   // устройство вывода сменилось (наушники и т.п.)
    if (!stream) { if (!p) start(); return; }
    if (p) AAudioStream_requestPause(stream); else AAudioStream_requestStart(stream);
}

void Mixer::errCb(AAudioStream*, void* user, aaudio_result_t err) {
    if (err == AAUDIO_ERROR_DISCONNECTED) ((Mixer*)user)->restart = true;
}

aaudio_data_callback_result_t Mixer::cb(AAudioStream*, void* user, void* data, int32_t frames) {
    ((Mixer*)user)->mix((float*)data, frames);
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
}

void Mixer::mix(float* out, int frames) {
    memset(out, 0, sizeof(float) * 2 * frames);
    std::lock_guard<std::mutex> lk(mu);
    for (auto& v : voices) {
        if (&v == voices + effectSlots) {
            // Сначала суммируется окружение, затем плавно приглушается перед добавлением голоса.
            const float target = v.active && !v.held ? .48f : 1.f;
            const float step = 1.f / (outRate * (target < backgroundGain ? .12f : .45f));
            for (int i=0; i<frames && (backgroundGain < 1.f || target < 1.f); ++i) {
                backgroundGain += std::clamp(target-backgroundGain,-step,step);
                out[i*2] *= backgroundGain; out[i*2+1] *= backgroundGain;
            }
        }
        if (!v.active || v.held) continue;
        const Pcm& p = *v.p;
        size_t n = p.frames();
        float gl = v.vol * std::min(1.f, 1 - v.pan), gr = v.vol * std::min(1.f, 1 + v.pan);
        for (int i = 0; i < frames; i++) {
            if (v.pos >= n) {
                if (v.loop && n) v.pos = fmod(v.pos, (double)n); else { v.active = false; break; }
            }
            size_t k = (size_t)v.pos; float t = (float)(v.pos - k);
            size_t k2 = k + 1 < n ? k + 1 : (v.loop ? 0 : k);
            float l, r;
            if (p.ch == 1) { l = r = (p.s[k] * (1 - t) + p.s[k2] * t) * (1.f / 32768); }
            else {
                l = (p.s[k * p.ch] * (1 - t) + p.s[k2 * p.ch] * t) * (1.f / 32768);
                r = (p.s[k * p.ch + 1] * (1 - t) + p.s[k2 * p.ch + 1] * t) * (1.f / 32768);
            }
            float f = 1;
            if (v.fade > 0) {   // плавное затухание после stopVoice
                f = v.fade; v.fade -= 1.f / (0.05f * outRate);
                if (v.fade <= 0) { v.active = false; break; }
            }
            out[2 * i] += l * gl * f; out[2 * i + 1] += r * gr * f;
            v.pos += v.step;
        }
    }
    for (int i = 0; i < 2 * frames; i++) out[i] = tanhf(out[i]);   // мягкое ограничение вместо щелчков перегруза
}

int Mixer::playNarration(const Pcm* p, float vol, bool loop, double frame) {
    if (!stream || !p || p->ch < 1 || p->rate < 1 || frame < 0 || frame >= p->frames()) return 0;
    std::lock_guard<std::mutex> lk(mu);
    Voice& v = voices[effectSlots];
    v = {};
    v.p = p; v.pos = frame; v.step = (double)p->rate / outRate;
    v.vol = vol; v.loop = loop; v.active = true; v.id = nextId++;
    return v.id;
}

int Mixer::play(const Pcm* p, float vol, float pan, bool loop, float pitch) {
    if (!p || !stream || vol <= 0.001f) return 0;
    std::lock_guard<std::mutex> lk(mu);
    Voice* best = nullptr;
    for (int i=0; i<effectSlots; ++i) if (!voices[i].active) { best = &voices[i]; break; }
    if (!best) {   // все заняты — вытесняем самый тихий неповторяющийся
        for (int i=0; i<effectSlots; ++i) {
            auto& v = voices[i];
            if (!v.loop && !v.held && (!best || v.vol < best->vol)) best = &v;
        }
        if (!best) return 0;
    }
    Voice& v = *best;
    v.p = p; v.pos = 0; v.step = (double)p->rate / outRate * pitch; v.vol = vol; v.pan = std::max(-1.f, std::min(1.f, pan));
    v.loop = loop; v.fade = 0; v.active = true; v.held = false; v.id = nextId++;
    return v.id;
}

void Mixer::stopVoice(int id, float fadeSec) {
    if (!id) return;
    std::lock_guard<std::mutex> lk(mu);
    for (auto& v : voices) if (v.active && v.id == id) {
        if (fadeSec <= 0.f) { v.active = false; v.held = false; }
        else if (v.fade <= 0.f) v.fade = 1.f;
    }
}

void Mixer::stopAll() {
    std::lock_guard<std::mutex> lk(mu);
    for (auto& v : voices) { v.active = false; v.held = false; }
}
bool Mixer::playing(int id) {
    std::lock_guard<std::mutex> lk(mu);
    for (auto& v : voices) if (v.active && v.id == id) return true;
    return false;
}
void Mixer::holdAll(bool on) {
    std::lock_guard<std::mutex> lk(mu);
    for (auto& v : voices) if (v.active) v.held = on;
}
void Mixer::holdVoice(int id, bool on) {
    if (!id) return;
    std::lock_guard<std::mutex> lk(mu);
    for (auto& v : voices) if (v.active && v.id == id) { v.held = on; return; }
}
void Mixer::dropHeld() {
    std::lock_guard<std::mutex> lk(mu);
    for (auto& v : voices) if (v.held) { v.active = false; v.held = false; }
}

void Mixer::setVolume(int id, float vol) {
    std::lock_guard<std::mutex> lk(mu);
    for (auto& v : voices) if (v.active && v.id == id) v.vol = vol;
}

void Mixer::seek(int id, double frame) {
    std::lock_guard<std::mutex> lk(mu);
    for (auto& v : voices) if (v.active && v.id == id) v.pos = frame;
}

void Mixer::listener(const float* pos, const float* fwd) {
    memcpy(lpos, pos, 12);
    float r[3] = {fwd[1], -fwd[0], 0};
    float l = sqrtf(r[0] * r[0] + r[1] * r[1]);
    if (l > 1e-4f) { lright[0] = r[0] / l; lright[1] = r[1] / l; lright[2] = 0; }
}

int Mixer::play3d(const Pcm* p, const float* pos, float vol, float range, float pitch) {
    float d[3] = {pos[0] - lpos[0], pos[1] - lpos[1], pos[2] - lpos[2]};
    float dist = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (dist > range) return 0;
    float att = 1.f / (1.f + dist * 0.15f) * (1 - dist / range);
    float pan = dist > 0.3f ? (d[0] * lright[0] + d[1] * lright[1]) / dist * 0.8f : 0;
    return play(p, vol * att, pan, false, pitch);
}
