// HR Redux Mobile — боевая музыка (см. combatmusic.h). Автор: dimobox
#include "combatmusic.h"
#include <android/log.h>
#include <unistd.h>
#include <sys/resource.h>
#include <algorithm>
#include <cstring>
#include <cstdio>
#include "music.h"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "HRMobile", __VA_ARGS__)

static uint32_t r32(const uint8_t* p) { uint32_t v; memcpy(&v, p, 4); return v; }
static bool preadN(int fd, void* dst, size_t n, uint64_t at, const std::atomic<bool>* cancel) {
    uint8_t* d = (uint8_t*)dst;
    // У некоторых SAF-провайдеров чтение большого трека заметно дольше
    // кадра. Проверять отмену между порциями, не только при смене трека.
    while (n) {
        if (cancel && cancel->load()) return false;
        ssize_t r = pread(fd, d, std::min<size_t>(n, 256 * 1024), (off_t)at);
        if (r <= 0) return false;
        d += r; n -= (size_t)r; at += (uint64_t)r;
    }
    return true;
}

bool decodeFsbSampleFromArchive(const Archives& A, const std::string& path, const std::string& want, Pcm& out, bool prefix,
                                 const std::function<void(size_t)>& progress,
                                 const std::atomic<bool>* cancel) {
    auto cancelled = [cancel]() { return cancel && cancel->load(); };
    if (cancelled()) return false;
    int fd = -1;
    uint64_t off = 0, size = 0;
    std::vector<uint8_t> all;
    if (!A.locate(path, fd, off, size)) {
        if (cancelled() || !A.read(path, all) || cancelled()) return false;
        size = all.size();
        fd = -1;
    }
    auto read = [&](void* dest, size_t count, uint64_t position) {
        if (cancelled() || position > size || count > size - position) return false;
        if (fd >= 0) return preadN(fd, dest, count, off + position, cancel);
        memcpy(dest, all.data() + position, count);
        return true;
    };
    uint8_t head[0x40];
    if (!read(head, sizeof head, 0) || memcmp(head, "FSB5", 4) != 0 || r32(head + 24) != 15) return false;
    const uint32_t ver = r32(head + 4), cnt = r32(head + 8), sh = r32(head + 12), nts = r32(head + 16), ds = r32(head + 20);
    const uint32_t hdr = ver == 1 ? 0x3C : 0x40;
    const uint64_t dataStart = (uint64_t)hdr + sh + nts;
    if (dataStart > size || ds > size - dataStart || cnt > sh / 8 || (nts && cnt > nts / 4)) return false;
    if (dataStart > SIZE_MAX || cancelled()) return false;
    const size_t headersEnd = (size_t)hdr + sh;
    std::vector<uint8_t> h((size_t)dataStart);
    if (!read(h.data(), h.size(), 0)) return false;
    struct S { std::string name; size_t hs, he; uint32_t doff; };
    std::vector<S> v;
    size_t o = hdr;
    for (uint32_t i = 0; i < cnt && o + 8 <= headersEnd; i++) {
        if (cancelled()) return false;
        S s; s.hs = o;
        uint64_t q = r32(&h[o]) | ((uint64_t)r32(&h[o + 4]) << 32); o += 8;
        s.doff = (uint32_t)(((q >> 7) & ((1u << 27) - 1)) * 32);
        bool next = q & 1;
        while (next) {
            if (o + 4 > headersEnd) return false;
            uint32_t c = r32(&h[o]); o += 4;
            next = (c & 1) != 0;
            const size_t len = (c >> 1) & 0xFFFFFF;
            if (len > headersEnd - o) return false;
            o += len;
        }
        s.he = o;
        if (nts) {
            uint32_t pn = r32(&h[headersEnd + 4 * i]);
            if (pn >= nts) return false;
            const char* nm = (const char*)&h[headersEnd + pn];
            s.name.assign(nm, strnlen(nm, nts - pn));
        }
        v.push_back(s);
    }
    const std::string requested = lower(want);
    int idx = -1;
    for (size_t i = 0; i < v.size() && idx < 0; i++) if (lower(v[i].name) == requested) idx = (int)i;
    if (idx < 0 && prefix) {   // "Walka 1-KN" -> первая "mocny", иначе любая с этим началом
        for (size_t i = 0; i < v.size() && idx < 0; i++) if (lower(v[i].name).rfind(requested, 0) == 0 && lower(v[i].name).find("mocny") != std::string::npos) idx = (int)i;
        for (size_t i = 0; i < v.size() && idx < 0; i++) if (lower(v[i].name).rfind(requested, 0) == 0) idx = (int)i;
    }
    if (idx < 0) { LOGI("music: в %s нет %s", path.c_str(), want.c_str()); return false; }
    const S& s = v[idx];
    uint32_t end = idx + 1 < (int)v.size() ? v[idx + 1].doff : ds;
    if (s.doff >= end || end > ds) return false;
    uint32_t len = end - s.doff, shN = (uint32_t)(s.he - s.hs);
    // мини-банк: заголовок FSB5 с одним сэмплом (смещение 0, без таблицы имён) + его данные
    if (cancelled() || (uint64_t)hdr + shN + len > SIZE_MAX) return false;
    std::vector<uint8_t> b((size_t)hdr + shN + len);
    memcpy(b.data(), h.data(), hdr);
    uint32_t one = 1, zero = 0;
    memcpy(&b[8], &one, 4); memcpy(&b[12], &shN, 4); memcpy(&b[16], &zero, 4); memcpy(&b[20], &len, 4);
    memcpy(&b[hdr], &h[s.hs], shN);
    uint64_t q; memcpy(&q, &b[hdr], 8); q &= ~(((uint64_t)((1u << 27) - 1)) << 7); memcpy(&b[hdr], &q, 8);
    if (!read(&b[(size_t)hdr + shN], len, dataStart + s.doff) || cancelled()) return false;
    return decodeFsbVorbis(b, "", out, progress, cancel) && !cancelled();
}

namespace {
constexpr const char* baseCombat = "data/sound/music_stream_combat.fsb";
constexpr const char* dlcCombat = "data/sound/dlc1_music_stream_combat.fsb";
constexpr const char* baseLayers = "data/sound/musicsys.fsb";
constexpr const char* dlcLayers = "data/sound/dlc1_musicsys.fsb";

struct TrackChoice {
    const char* bank;
    std::string sample;
    const char* endingBank;
    std::string ending;
};

TrackChoice combatTrack(const std::string& value) {
    const std::string name = lower(value);
    if (name == "combat_dlc1_junkyard" || name == "combat_dlc_outside") return {dlcCombat, "combat_dlc_outside", dlcLayers, "Walka DLC 1 Koniec"};
    if (name == "combat2_dlc1" || name == "dlc1_walka2") return {dlcCombat, "dlc1_walka2", dlcLayers, "Walka DLC 2 Koniec"};
    if (name == "dlc1_bossa" || name == "dlc1_bossb") return {dlcCombat, name, nullptr, ""};
    if (name.size() == 7 && name.rfind("combat", 0) == 0 && name.back() >= '1' && name.back() <= '7') {
        return {baseCombat, "walka" + name.substr(6), baseLayers, "Walka " + name.substr(6) + "-KN"};
    }
    return {baseCombat, name, nullptr, ""};
}

TrackChoice ambientTrack(const std::string& value) {
    const std::string name = lower(value);
    if (name == "dlc1_junkyard") return {dlcLayers, "Ambient 11 Smietnisko", nullptr, ""};
    if (name == "dlc1_factory") return {dlcLayers, "Ambient 12 Fabryka", nullptr, ""};
    if (name == "dlc1_factory_inside") return {dlcLayers, "Ambient 13 Liscie", nullptr, ""};
    if (name == "dlc1_crusher") return {dlcLayers, "Ambient 14", nullptr, ""};
    if (name.size() == 9 && name.rfind("level", 0) == 0 && name.substr(6) == "amb" &&
        name[5] >= '1' && name[5] <= '7') return {baseLayers, "Ambient " + name.substr(5, 1), nullptr, ""};
    return {baseLayers, value, nullptr, ""};
}
}

void CombatMusic::start(const Archives& A, Mixer* m, const std::vector<std::string>& names,
                        const std::string& ambientGroup, float afterCombat) {
    stop();
    mix = m;
    if (!mix) return;
    after = afterCombat > 0 ? afterCombat : 8.f;
    calm = after;
    job = std::make_unique<Job>();
    Job* target = job.get();
    const auto ambient = ambientTrack(ambientGroup);
    std::vector<TrackChoice> choices;
    for (const auto& name : names) if (!name.empty()) choices.push_back(combatTrack(name));
    if (choices.empty()) choices.push_back(combatTrack(std::string(ambient.bank) == dlcLayers ? "combat2_dlc1" : "combat1"));
    if (choices.size() > 1) std::rotate(choices.begin(), choices.begin() + rand() % choices.size(), choices.end());
    worker = std::thread([target, &A, ambient, choices]() {
        setpriority(PRIO_PROCESS, gettid(), 12);
        if (!ambient.sample.empty() &&
            decodeFsbSampleFromArchive(A, ambient.bank, ambient.sample, target->ambient, true, nullptr, &target->cancel)) {
            target->ambientReady = true;
            LOGI("music: ambient %s ready", ambient.sample.c_str());
        }
        for (const auto& choice : choices) {
            if (target->cancel) break;
            if (!decodeFsbSampleFromArchive(A, choice.bank, choice.sample, target->combat, false, nullptr, &target->cancel)) continue;
            LOGI("music: combat %s ready in %s", choice.sample.c_str(), choice.bank);
            target->combatReady = true;
            if (!target->cancel && choice.endingBank &&
                decodeFsbSampleFromArchive(A, choice.endingBank, choice.ending, target->ending, true, nullptr, &target->cancel)) target->endingReady = true;
            break;
        }
    });
}

void CombatMusic::update(float dt, bool combat) {
    if (!mix || !job) return;
    calm = combat ? 0.f : std::min(after + 1.f, calm + dt);
    if (combat) fightT += dt;
    const bool ready = job->combatReady;
    const bool want = ready && calm < after;
    if (want && !fightActive) {
        // Не оставлять затухающий голос без ID: stop() при смене карты
        // может освободить job->ending ещё до очередного аудиокадра.
        if (endVoice) mix->stopVoice(endVoice, 0.f);
        endVoice = 0;
        LOGI("music: combat transition on");
    } else if (!want && fightActive) {
        if (fightT > 4.f && job->endingReady) endVoice = mix->play(&job->ending, 0.6f);
        fightT = 0.f;
        LOGI("music: combat transition off");
    }
    fightActive = want;
    if (job->ambientReady && !ambVoice) ambVoice = mix->play(&job->ambient, 0.002f, 0.f, true);
    if (want && !voice) voice = mix->play(&job->combat, 0.01f, 0.f, true);
    const float weight = std::min(1.f, dt * 2.2f);
    combatVol += ((want ? 0.85f : 0.f) - combatVol) * weight;
    ambientVol += ((want ? 0.f : 0.46f) - ambientVol) * weight;
    if (voice) mix->setVolume(voice, combatVol);
    if (ambVoice) mix->setVolume(ambVoice, ambientVol);
}

void CombatMusic::stop() {
    if (job) job->cancel = true;
    if (mix) {
        mix->stopVoice(voice, 0.f);
        mix->stopVoice(ambVoice, 0.f);
        mix->stopVoice(endVoice, 0.f);
    }
    if (worker.joinable()) worker.join();
    job.reset();
    mix = nullptr;
    voice = ambVoice = endVoice = 0;
    combatVol = ambientVol = fightT = 0.f;
    fightActive = false;
}
