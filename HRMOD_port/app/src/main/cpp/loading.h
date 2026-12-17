// HR Redux Mobile — экран загрузки уровня, как в оригинале (animatix/hud/loading.aix + loading_progress.aix):
// во весь экран идёт ролик-интро уровня data/cs/<язык>/before_<уровень>.avi со звуком из gui_movie.fsb
// (при перезапуске после смерти — случайный loading_0..4 по кругу), снизу — полоса прогресса из двоичных
// цифр (progress_bar.tga) под чёрной шторкой (progress_bar_cover) со свечением на краю и бегущими
// бликами (progress_bar_buldge). Когда уровень загружен — мигает "Нажмите любую клавишу, чтобы продолжить".
// Автор: dimobox
#pragma once
#include <GLES3/gl32.h>
#include <atomic>
#include <memory>
#include <string>
#include <thread>
#include "archive.h"
#include "audio.h"
#include "font.h"
#include "video.h"

class LoadScreen {
public:
    // level — имя папки уровня ("level2"); intro — ролик before_<level>, иначе случайный loading_N
    void begin(const Archives& A, Mixer* mix, const std::string& level, int lang, bool intro);
    // ролик без полосы загрузки (интро игры из data/cs/intro.lst): путь в архиве и имя звука в gui_movie.fsb
    void beginMovie(const Archives& A, Mixer* mix, const std::string& path, const std::string& snd);
    // Уровень: сначала тяжёлая синхронная подготовка, затем кино параллельно загрузке текстур.
    bool preparingIntro() const { return deferred; }
    bool levelIntro() const { return !introPath.empty(); }
    void startIntro(const Archives& A);
    bool wasTapped() const { return tapped; }
    // кадр: loaded — уровень готов; возвращает true, когда пора начинать игру
    bool update(float dt, bool loaded);
    void draw(int W, int H, float progress, bool loaded, Font* font, float fontK, const std::string& contText);
    std::string disc;   // дисклеймер фан-проекта мелким текстом вверху справа
    void tap() { tapped = true; }
    void end();                        // звук ролика гаснет, видео останавливается
    bool active() const { return on; }
    bool hasFrame() const { return video.hasFrame(); }
    float time() const { return t; }
    void destroy();                    // GL-ресурсы
    ~LoadScreen() { end(); }
private:
    void stopMedia();
    void startMedia(const Archives& A,const std::string& name,const std::string& snd,bool loop);
    bool deferred = false, mediaOpen = false, english = false;
    std::string introPath, introSound;
    bool loadTga(const Archives& A, const std::string& name, GLuint& tex, int& w, int& h);
    void quad(float x, float y, float w, float h, GLuint tex, float r, float g, float b, float a, float u0 = 0, float u1 = 1);
    VideoPlayer video;
    Mixer* mix = nullptr;
    std::thread audioTh;
    std::unique_ptr<Pcm> pcm;   // владелец до join декодера и синхронного stopVoice
    std::atomic<int> voice{0};
    std::atomic<bool> quit{false};
    bool on = false, tapped = false, needTap = true, texOk = false, movie = false;
    std::string movieName, movieSnd;
    float t = 0, loadedT = -1;
    int sW = 0, sH = 0;
    GLuint prog = 0, vao = 0, tBar = 0, tCover = 0, tGlow = 0, tBulge = 0;
    int barW = 1, barH = 1, bulW = 1, bulH = 1;
};
