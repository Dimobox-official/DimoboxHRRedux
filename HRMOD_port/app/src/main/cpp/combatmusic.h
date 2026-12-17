// Layer selection and crossfade for music streamed from the installed game.
#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#include "archive.h"
#include "audio.h"

class CombatMusic {
public:
    void start(const Archives& A, Mixer* mix, const std::vector<std::string>& names, const std::string& ambient, float afterCombat = 8.f);
    void update(float dt, bool combat);
    void stop();
    ~CombatMusic() { stop(); }
private:
    struct Job {
        Pcm ambient, combat, ending;
        std::atomic<bool> ambientReady{false}, combatReady{false}, endingReady{false}, cancel{false};
    };
    Mixer* mix = nullptr;
    std::unique_ptr<Job> job;
    std::thread worker;
    int voice = 0, ambVoice = 0, endVoice = 0;
    float combatVol = 0, ambientVol = 0, calm = 0, after = 8, fightT = 0;
    bool fightActive = false;
};

// один сэмпл FSB5 из архива (через locate — только нужные байты), декодирует Vorbis
bool decodeFsbSampleFromArchive(const Archives& A, const std::string& path, const std::string& name, Pcm& out, bool prefix = false,
                                 const std::function<void(size_t)>& progress = nullptr,
                                 const std::atomic<bool>* cancel = nullptr);
