// HR Redux PC — музыка FSB5 Vorbis: разбор FSB как на Android, декодер — stb_vorbis. Автор: dimobox
#include "music.h"
#include "fsb_vorbis_setup.h"
#include <android/log.h>
#include <algorithm>
#include <cstring>
#include <cstdio>
#include <cmath>
#include <cstdlib>
#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#include "third_party/stb/stb_vorbis.c"
#undef L
#undef R
#undef C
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

    // FSB хранит голые пакеты Vorbis (u16 размер + пакет): оборачиваем их в поток Ogg (id, comment, setup, пакеты)
    // и декодируем stb_vorbis
    std::vector<uint8_t> ogg; uint32_t seq = 0;
    auto crcTab = [] { static uint32_t t[256]; for (uint32_t i = 0; i < 256; i++) { uint32_t r = i << 24; for (int k = 0; k < 8; k++) r = r & 0x80000000u ? (r << 1) ^ 0x04c11db7u : r << 1; t[i] = r; } return t; };
    static const uint32_t* CT = crcTab();
    auto page = [&](const uint8_t* data, const std::vector<uint8_t>& lace, size_t bytes, uint8_t flags, uint64_t gran) {
        size_t at = ogg.size();
        uint8_t h[27] = {'O', 'g', 'g', 'S', 0, flags};
        memcpy(h + 6, &gran, 8); uint32_t serial = 0x48525043; memcpy(h + 14, &serial, 4); memcpy(h + 18, &seq, 4); seq++;
        h[26] = (uint8_t)lace.size();
        ogg.insert(ogg.end(), h, h + 27); ogg.insert(ogg.end(), lace.begin(), lace.end()); ogg.insert(ogg.end(), data, data + bytes);
        uint32_t c = 0; for (size_t i = at; i < ogg.size(); i++) c = (c << 8) ^ CT[((c >> 24) ^ ogg[i]) & 255];
        memcpy(&ogg[at + 22], &c, 4);
    };
    // пакет на отдельной странице (длинные — по 255 сегментов, продолжение — флаг 1)
    auto packet = [&](const uint8_t* d, size_t n, uint8_t flags, uint64_t gran) {
        std::vector<uint8_t> lace(n / 255, 255); lace.push_back((uint8_t)(n % 255));
        size_t li = 0, off = 0; bool cont = false;
        while (li < lace.size()) {
            size_t cnt = std::min<size_t>(255, lace.size() - li), bytes = 0;
            for (size_t k = 0; k < cnt; k++) bytes += lace[li + k];
            bool fin = li + cnt == lace.size();
            page(d + off, std::vector<uint8_t>(lace.begin() + li, lace.begin() + li + cnt), bytes,
                 (uint8_t)((cont ? 1 : 0) | (cont ? (flags & 4) : flags)), fin ? gran : ~0ull);
            li += cnt; off += bytes; cont = true;
        }
    };
    uint8_t cm[16] = {3, 'v', 'o', 'r', 'b', 'i', 's', 0, 0, 0, 0, 0, 0, 0, 0, 1};
    packet(id, sizeof id, 2, 0);
    packet(cm, sizeof cm, 0, 0);
    packet(setup->data, setup->size, 0, 0);
    const uint8_t* p = d + base + s.off;
    const uint8_t* pe = d + base + end;
    while (p + 2 <= pe) {
        if (cancel && cancel->load()) return false;
        uint16_t len; memcpy(&len, p, 2);
        if (!len || p + 2 + len > pe) break;
        bool last = p + 2 + len + 2 > pe;
        packet(p + 2, len, last ? 4 : 0, ~0ull);
        p += 2 + len;
    }
    int err = 0;
    stb_vorbis* vb = stb_vorbis_open_memory(ogg.data(), (int)ogg.size(), &err, nullptr);
    if (!vb) { LOGI("music: %s — stb_vorbis ошибка %d", want.c_str(), err); return false; }
    int fold = s.ch > 2 ? s.ch / 2 : 1;
    int och = s.ch > 2 ? 2 : s.ch;
    out.ch = och; out.rate = s.rate; out.s.clear();
    size_t done = 0;
    if (s.len) out.s.assign((size_t)s.len * och, 0); else out.s.reserve(1 << 20);
    LOGI("music: %s — декодирую (setup %08x, %d Гц, %d кан.)", want.c_str(), s.crc, s.rate, s.ch);
    std::vector<short> buf(4096 * std::max(1, s.ch));
    for (;;) {
        if (cancel && cancel->load()) break;
        int fr = stb_vorbis_get_samples_short_interleaved(vb, s.ch, buf.data(), (int)buf.size());
        if (fr <= 0) break;
        if (fold > 1) {
            size_t n = (size_t)fr;
            if (s.len) n = std::min(n, (out.s.size() - done) / 2); else out.s.resize(done + n * 2);
            for (size_t i = 0; i < n; i++)
                for (int c = 0; c < 2; c++) {
                    int acc = 0;
                    for (int l = 0; l < fold; l++) acc += buf[i * s.ch + l * 2 + c];
                    acc = acc * 6 / 10;
                    out.s[done + i * 2 + c] = (int16_t)std::max(-32767, std::min(32767, acc));
                }
            done += n * 2;
        } else {
            size_t n = (size_t)fr * s.ch;
            if (s.len) n = std::min(n, out.s.size() - done); else out.s.resize(done + n);
            if (n) memcpy(&out.s[done], buf.data(), n * 2);
            done += n;
        }
        if (progress && s.len) progress(done / och);
        if (s.len && done >= out.s.size()) break;
    }
    stb_vorbis_close(vb);
    if (cancel && cancel->load()) return false;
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
