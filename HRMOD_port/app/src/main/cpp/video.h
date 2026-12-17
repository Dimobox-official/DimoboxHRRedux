// HR Redux Mobile — ролики data/cs/*.avi (AVI, один поток H.264 Annex-B, 1280x720, 25 к/с, без звука;
// звук ролика — сэмпл с тем же именем в data/sound/gui_movie.fsb). Файл читается потоком прямо из архива
// (ролики лежат несжатыми), декодирует аппаратный AMediaCodec в AImageReader; поток декодера копирует
// кадр YUV в буфер, основной поток грузит его в текстуры и переводит в RGB шейдером. Автор: dimobox
#pragma once
#include <GLES3/gl32.h>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "archive.h"

class VideoPlayer {
public:
    // name — путь в архиве ("data/cs/ru/before_level2.avi"); loop — по кругу (ролики loading_N)
    bool open(const Archives& A, const std::string& name, bool loop);
    void startClock();                  // время ролика идёт от этого момента (сам — с первого кадра)
    double clock() const;               // секунд с начала ролика
    bool update();                      // основной поток: новый кадр в текстуры; true — есть кадр
    void draw(int W, int H, float alpha);   // во весь экран с сохранением пропорций
    bool finished() const { return done; }
    bool started() const { return clockOn; }
    bool hasFrame() const { return frames > 0; }
    double duration() const {
#ifndef HR_PC
        if (!clockOn) return 0.0; // AVI metadata is read by the Android decoder thread.
#endif
        return nFrames * frameDt;
    }
    void requestStop() { quit = true; }  // останавливаем оба декодера одновременно, до join
    void close();
    ~VideoPlayer() { close(); }
private:
    void run();
    bool parse();
    int fd = -1; uint64_t base = 0, size = 0;
    std::vector<std::pair<uint64_t, uint32_t>> chunks;   // смещение и размер кадров '00dc'
    int vw = 1280, vh = 720; double frameDt = 0.04; int nFrames = 0;
    bool loop = false;
    std::thread th;
    std::atomic<bool> quit{false}, done{false}, clockOn{false};
    std::chrono::steady_clock::time_point t0;
    // кадр для основного потока: AImage в видеопамяти (декодер -> pending -> основной поток -> cur)
    std::mutex mu;
#ifdef HR_PC
    // PC: кадр NV12 из Media Foundation (поток декодера -> pending -> основной поток в текстуры Y и UV)
    std::vector<uint8_t> pend; int pw = 0, ph = 0, pstride = 0; bool hasPend = false;
    int fw = 0, fh = 0;
    GLuint texUV = 0;
#else
    struct AImageReader* reader = nullptr;
    struct AImage* pending = nullptr; struct AImage* cur = nullptr; void* curEgl = nullptr;
#endif
    uint64_t serial = 0, shown = 0;
    int frames = 0;
    GLuint tex = 0, prog = 0, vao = 0;
};
