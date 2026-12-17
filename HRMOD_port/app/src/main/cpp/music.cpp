// HR Redux Mobile — музыка FSB5 Vorbis через AMediaCodec. Автор: dimobox
#include "music.h"
#include "fsb_vorbis_setup.h"
#include <media/NdkMediaCodec.h>
#include <media/NdkMediaFormat.h>
#include <android/log.h>
#include <algorithm>
#include <cstring>
#include <cstdio>
#include <cmath>
#include <cstdlib>
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "HRMobile", __VA_ARGS__)

static uint32_t rd32(const uint8_t* p) { uint32_t v; memcpy(&v, p, 4); return v; }

bool decodeFsbVorbis(const std::vector<uint8_t>& b, const std::string& want, Pcm& out,
                     const std::function<void(size_t)>& progress, const std::atomic<bool>* cancel) {
    if (cancel && cancel->load()) return false;
    if (b.size() < 0x40 || memcmp(b.data(), "FSB5", 4) != 0) return false;
    const uint8_t* d = b.data();
    uint32_t ver = rd32(d + 4), cnt = rd32(d + 8), sh = rd32(d + 12), nts = rd32(d + 16), ds = rd32(d + 20), codec = rd32(d + 24);
    uint32_t hdr = ver == 1 ? 0x3C : 0x40;
    if (codec != 15) { LOGI("music: кодек %u, не Vorbis", codec); return false; }
    static const int FR[11] = {4000, 8000, 11000, 11025, 16000, 22050, 24000, 32000, 44100, 48000, 96000};
    struct S { std::string name; int rate, ch; uint32_t off, len, crc; };
    std::vector<S> v;
    size_t o = hdr;
    for (uint32_t i = 0; i < cnt && o + 8 <= b.size(); i++) {
        uint64_t h = rd32(d + o) | ((uint64_t)rd32(d + o + 4) << 32); o += 8;
        S s; s.rate = FR[std::min<int>(10, (h >> 1) & 15)];
        static const int CH[4] = {1, 2, 6, 8};
        s.ch = CH[(h >> 5) & 3];
        s.off = (uint32_t)(((h >> 7) & ((1u << 27) - 1)) * 32); s.len = (uint32_t)(h >> 34); s.crc = 0;   // биты 34..63 — число кадров
        bool next = h & 1;
        while (next && o + 4 <= b.size()) {
            uint32_t c = rd32(d + o); o += 4;
            next = c & 1; uint32_t csz = (c >> 1) & 0xFFFFFF, ct = c >> 25;
            if (ct == 1) s.ch = d[o];
            else if (ct == 2) s.rate = (int)rd32(d + o);
            else if (ct == 11 && csz >= 4) s.crc = rd32(d + o);   // VORBISDATA: CRC32 setup-заголовка + таблица поиска
            o += csz;
        }
        if (nts) { uint32_t pn = rd32(d + hdr + sh + 4 * i); const char* nm = (const char*)d + hdr + sh + pn; s.name.assign(nm, strnlen(nm, 64)); }
        v.push_back(s);
    }
    uint32_t base = hdr + sh + nts;
    int idx = -1;
    for (size_t i = 0; i < v.size(); i++) if (v[i].name == want) idx = (int)i;
    if (idx < 0) { LOGI("music: нет сэмпла %s", want.c_str()); return false; }
    S& s = v[idx];
    uint32_t end = idx + 1 < (int)v.size() ? v[idx + 1].off : ds;
    const FsbVorbisSetup* setup = nullptr;
    for (auto& v : FSB_VORBIS_SETUPS) if (v.crc == s.crc) setup = &v;
    if (!setup) { LOGI("music: %s — неизвестный setup-заголовок %08x", want.c_str(), s.crc); return false; }
    if ((size_t)base + end > b.size()) return false;

    // identification header: блоки 256 / 2048, как в FMOD
    uint8_t id[30] = {1, 'v', 'o', 'r', 'b', 'i', 's'};
    id[11] = (uint8_t)s.ch;
    memcpy(id + 12, &s.rate, 4);
    id[28] = (uint8_t)((11 << 4) | 8); id[29] = 1;

    AMediaFormat* f = AMediaFormat_new();
    AMediaFormat_setString(f, AMEDIAFORMAT_KEY_MIME, "audio/vorbis");
    AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_CHANNEL_COUNT, s.ch);
    AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_SAMPLE_RATE, s.rate);
    AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_MAX_INPUT_SIZE, 65536);
    AMediaFormat_setBuffer(f, "csd-0", id, sizeof id);
    AMediaFormat_setBuffer(f, "csd-1", setup->data, setup->size);
    AMediaCodec* c = AMediaCodec_createDecoderByType("audio/vorbis");
    if (!c) { AMediaFormat_delete(f); LOGI("music: нет декодера vorbis"); return false; }
    if (AMediaCodec_configure(c, f, nullptr, nullptr, 0) != AMEDIA_OK || AMediaCodec_start(c) != AMEDIA_OK) {
        AMediaFormat_delete(f); AMediaCodec_delete(c); LOGI("music: декодер не запустился"); return false;
    }
    AMediaFormat_delete(f);
    // многоканальные (боевые walka — 8 каналов = 4 стереослоя warstwa 1..4) сводятся в стерео
    int fold = s.ch > 2 ? s.ch / 2 : 1;
    int och = s.ch > 2 ? 2 : s.ch;
    out.ch = och; out.rate = s.rate; out.s.clear();
    size_t done = 0;
    if (s.len) out.s.assign((size_t)s.len * och, 0); else out.s.reserve(1 << 20);
    const uint8_t* p = d + base + s.off;
    const uint8_t* pe = d + base + end;
    bool inEos = false, outEos = false;
    int64_t pts = 0;
    int idle = 0, stall = 0;   // stall — нет ни входа, ни выхода (кодек завис на плохом setup)
    LOGI("music: %s — декодирую (setup %08x, %d Гц, %d кан.)", want.c_str(), s.crc, s.rate, s.ch);
    while (!outEos && idle < 2000 && stall < 2500) {
        if (cancel && cancel->load()) break;
        stall++;
        if (!inEos) {
            ssize_t bi = AMediaCodec_dequeueInputBuffer(c, 2000);
            if (bi >= 0) {
                stall = 0;
                size_t cap; uint8_t* buf = AMediaCodec_getInputBuffer(c, bi, &cap);
                uint16_t len = 0;
                if (p + 2 <= pe) memcpy(&len, p, 2);
                if (!len || p + 2 + len > pe || len + 4 > cap) {
                    AMediaCodec_queueInputBuffer(c, bi, 0, 0, pts, AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM);
                    inEos = true;
                } else {
                    memcpy(buf, p + 2, len);
                    int32_t pageFrames = -1;   // C2SoftVorbisDec читает число кадров страницы из последних 4 байт
                    memcpy(buf + len, &pageFrames, 4);
                    AMediaCodec_queueInputBuffer(c, bi, 0, len + 4, pts, 0);
                    pts += 1000;
                    p += 2 + len;
                }
            }
        }
        AMediaCodecBufferInfo info;
        ssize_t ob = AMediaCodec_dequeueOutputBuffer(c, &info, 2000);
        if (ob >= 0) {
            idle = 0; stall = 0;
            size_t cap; uint8_t* buf = AMediaCodec_getOutputBuffer(c, ob, &cap);
            if (buf && info.size > 0) {
                if (fold > 1) {
                    const int16_t* in = (const int16_t*)(buf + info.offset);
                    size_t fr = info.size / 2 / s.ch;
                    if (s.len) fr = std::min(fr, (out.s.size() - done) / 2); else out.s.resize(done + fr * 2);
                    for (size_t i = 0; i < fr; i++)
                        for (int c = 0; c < 2; c++) {
                            int acc = 0;
                            for (int l = 0; l < fold; l++) acc += in[i * s.ch + l * 2 + c];
                            acc = acc * 6 / 10;   // слои независимы (СКЗ 1–4 тыс. каждый): сумма x0.6 ~ громкость музыки меню
                            out.s[done + i * 2 + c] = (int16_t)std::max(-32767, std::min(32767, acc));
                        }
                    done += fr * 2;
                } else {
                    size_t n = info.size / 2;
                    if (s.len) n = std::min(n, out.s.size() - done);
                    else out.s.resize(done + n);
                    if (n) memcpy(&out.s[done], buf + info.offset, n * 2);
                    done += n;
                }
                if (progress && s.len) progress(done / och);
            }
            AMediaCodec_releaseOutputBuffer(c, ob, false);
            if (info.flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM) outEos = true;
        } else if (ob == AMEDIACODEC_INFO_TRY_AGAIN_LATER) {
            if (inEos) idle++;
        } else if (ob != AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED && ob != AMEDIACODEC_INFO_OUTPUT_BUFFERS_CHANGED) {
            LOGI("music: %s — ошибка декодера %zd", want.c_str(), ob); break;   // кодек в ошибке: не зацикливаться
        }
    }
    if (stall >= 2500) LOGI("music: %s — декодер завис, бросаю", want.c_str());
    AMediaCodec_stop(c);
    AMediaCodec_delete(c);
    if (cancel && cancel->load()) return false;
    // У потока кино буфер уже передан микшеру. Размер и адрес во время чтения не меняем.
    if (!cancel || !s.len) out.s.resize(done);
    if (!done) return false;
    int pk = 0; double rms = 0;
    for (size_t i = 0; i < out.s.size(); i += 97) { int x = abs((int)out.s[i]); pk = std::max(pk, x); rms += (double)x * x; }
    rms = sqrt(rms / std::max<size_t>(1, out.s.size() / 97));
    LOGI("music: %s — %zu кадров, %d Гц, %d кан., пик %d, СКЗ %.0f", want.c_str(), out.frames(), out.rate, out.ch, pk, rms);
    if (out.ch == 2) {   // каналы по отдельности: СКЗ левого/правого и их корреляция (слои в разных каналах -> ~0)
        double l2 = 0, r2 = 0, lr = 0; size_t n = 0;
        for (size_t i = 0; i + 1 < out.s.size(); i += 2 * 101) { double l = out.s[i], r = out.s[i + 1]; l2 += l * l; r2 += r * r; lr += l * r; n++; }
        LOGI("music: %s — СКЗ L %.0f R %.0f, корреляция %.2f", want.c_str(), sqrt(l2 / std::max<size_t>(1, n)), sqrt(r2 / std::max<size_t>(1, n)), lr / std::max(1.0, sqrt(l2 * r2)));
    }
    return !out.s.empty();
}
