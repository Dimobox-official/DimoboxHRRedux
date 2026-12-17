// HR Redux Mobile — экран загрузки уровня: интро-ролик + полоса из цифр. Автор: dimobox
#include "loading.h"
#include "combatmusic.h"
#include <android/log.h>
#include <unistd.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "HRMobile", __VA_ARGS__)

GLuint compileProgram(const char* vs, const char* fs);

// TGA: несжатый (2) и RLE (10), 24/32 бит; на выходе RGBA сверху вниз
bool decodeTga(const std::vector<uint8_t>& d, std::vector<uint8_t>& out, int& w, int& h) {
    if (d.size() < 18) return false;
    int type = d[2], bpp = d[16] / 8; w = d[12] | d[13] << 8; h = d[14] | d[15] << 8;
    bool top = d[17] & 0x20;
    if (d[1] || (type != 2 && type != 10) || (d[16] != 24 && d[16] != 32) ||
        w <= 0 || h <= 0 || w > 4096 || h > 4096 || (d[17] & 0xC0)) return false;
    size_t p = 18 + d[0], n = (size_t)w * h;
    if (type == 2 && p + n * bpp > d.size()) return false;
    std::vector<uint8_t> px(n * 4);
    auto put = [&](size_t i, const uint8_t* s) { px[i * 4] = s[2]; px[i * 4 + 1] = s[1]; px[i * 4 + 2] = s[0]; px[i * 4 + 3] = bpp == 4 ? s[3] : 255; };
    if (type == 2) {
        for (size_t i = 0; i < n; i++) put(i, &d[p + i * bpp]);
    } else {
        size_t i = 0;
        while (i < n && p < d.size()) {
            int c = d[p++], k = (c & 127) + 1;
            if (i + k > n || p + ((c & 128) ? 1 : k) * bpp > d.size()) return false;
            if (c & 128) { if (p + bpp > d.size()) break; for (int j = 0; j < k && i < n; j++) put(i++, &d[p]); p += bpp; }
            else for (int j = 0; j < k && i < n && p + bpp <= d.size(); j++, p += bpp) put(i++, &d[p]);
        }
        if (i != n) return false;
    }
    if (d[17] & 0x10) {
        for (size_t y = 0; y < (size_t)h; ++y) for (int x = 0; x < w / 2; ++x)
            for (int k = 0; k < 4; ++k)
                std::swap(px[(y*w+x)*4+k], px[(y*w+w-1-x)*4+k]);
    }
    out.resize(n * 4);
    for (int y = 0; y < h; y++) memcpy(&out[(size_t)y * w * 4], &px[(size_t)(top ? y : h - 1 - y) * w * 4], (size_t)w * 4);
    return true;
}

bool LoadScreen::loadTga(const Archives& A, const std::string& name, GLuint& tex, int& w, int& h) {
    std::vector<uint8_t> d, rgba;
    if (!A.read(name, d) || !decodeTga(d, rgba, w, h)) { LOGI("loading: нет %s", name.c_str()); return false; }
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return true;
}

static const char* QVS = R"(#version 300 es
uniform vec4 uR; uniform vec2 uS; uniform vec2 uU; out vec2 vT;
void main(){ vec2 q = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1));
  vT = vec2(mix(uU.x, uU.y, q.x), 1.0 - q.y);
  vec2 p = uR.xy + q * uR.zw; gl_Position = vec4(p / uS * 2.0 - 1.0, 0.0, 1.0); })";
static const char* QFS = R"(#version 300 es
precision mediump float;
in vec2 vT; uniform sampler2D uT; uniform vec4 uC; out vec4 o;
void main(){ o = texture(uT, vT) * uC; })";

void LoadScreen::quad(float x, float y, float w, float h, GLuint tex, float r, float g, float b, float a, float u0, float u1) {
    if (!tex || a <= 0.001f || w <= 0 || h <= 0) return;
    glUniform4f(glGetUniformLocation(prog, "uR"), x, y, w, h);
    glUniform2f(glGetUniformLocation(prog, "uU"), u0, u1);
    glUniform4f(glGetUniformLocation(prog, "uC"), r, g, b, a);
    glBindTexture(GL_TEXTURE_2D, tex);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

void LoadScreen::begin(const Archives& A, Mixer* m, const std::string& level, int lang, bool intro) {
    bool mv = movie;   // ролик только для этого запуска (интро); end() гасит флаг — потом снова заставки уровней
    end();
    mix = m; on = true; tapped = false; needTap = true; t = 0;
    movie = false;   // и после смерти: «Нажмите любую клавишу, чтобы продолжить»
    loadedT = -1; quit = false;
    if (!texOk) {
        const std::string P = "data/textures/animatix/hud/";
        int w, h;
        loadTga(A, P + "progress_bar.tga", tBar, barW, barH);
        loadTga(A, P + "progress_bar_cover.tga", tCover, w, h);
        loadTga(A, P + "progress_bar_outer_glow.tga", tGlow, w, h);
        loadTga(A, P + "progress_bar_buldge.tga", tBulge, bulW, bulH);
        prog = compileProgram(QVS, QFS);
        glGenVertexArrays(1, &vao);
        texOk = true;
    }
    // ролик: before_<уровень> на языке игры (или английский), иначе loading_N по кругу
    static const char* LANG[2] = {"ru", "en"};
    std::string name, snd;
    bool loop = false;
    if (mv) { name = movieName; snd = movieSnd; movie = true; }
    else if (intro && !level.empty())
        for (const char* l : {LANG[lang ? 1 : 0], "en"}) {
            std::string p = std::string("data/cs/") + l + "/before_" + level + ".avi";
            if (A.has(p)) { name = p; snd = level == "low3" ? "before_level3" : "before_" + level; break; }
        }
    if (name.empty()) {
        int k = rand() % 5;
        name = "data/cs/loading_" + std::to_string(k) + ".avi"; snd = "loading_" + std::to_string(k); loop = true;
    }
    if (!loop && !mv) {
        introPath = name; introSound = snd; english = lang != 0;
        deferred = true;
        LOGI("loading: preparing map before %s",name.c_str());
        return;
    }
    startMedia(A,name,snd,loop);
}

void LoadScreen::startIntro(const Archives& A) {
    if (!on || !deferred) return;
    deferred = false;
    if (tapped) return;
    startMedia(A,introPath,introSound,false);
}

void LoadScreen::startMedia(const Archives& A,const std::string& name,const std::string& snd,bool loop) {
    mediaOpen = video.open(A,name,loop);
    if (!mediaOpen || !mix) return;
    // звук ролика декодируется в фоне и стартует с текущего места ролика
    const Archives* ap = &A;
    audioTh = std::thread([this, ap, snd, loop]() {
        if (quit || !mix) return;
        pcm.reset(new Pcm());
        Pcm* p = pcm.get();
        // звук играет, пока декодируется: старт, как только готово на полсекунды дальше текущего места ролика
        auto tryStart = [&](size_t ready) {
            if (voice || quit || !video.started() || !p->frames()) return;
            double at = video.clock() * p->rate;
            if (loop) at = fmod(at, (double)p->frames());
            if (at + p->rate * 0.5 > ready && ready < p->frames()) return;
            if (at >= p->frames()) { voice = -1; return; }
            int v = mix->playNarration(p, 0.707f, loop, at);   // старт и позиция под одним lock
            if (!v) return;
            voice = v;
            LOGI("loading: звук %s с %.2f с", snd.c_str(), at / p->rate);
        };
        if (!decodeFsbSampleFromArchive(*ap,"data/sound/gui_movie.fsb",snd,*p,false,tryStart,&quit)) return;
        // A slow document provider may keep the AVI decoder indexing past the audio prebuffer.
        for (int k = 0; k < 400 && !quit && !voice && !video.finished();) {
            if (video.started()) { tryStart(p->frames()); ++k; }
            usleep(10000);
        }
        if (voice < 0) voice = 0;
    });
}

void LoadScreen::beginMovie(const Archives& A, Mixer* m, const std::string& path, const std::string& snd) {
    movieName = path; movieSnd = snd; movie = true;
    begin(A, m, "", 0, false);
}

bool LoadScreen::update(float dt, bool loaded) {
    if (!on) return false;
    t += dt;
    if (mediaOpen) video.update();
    if (!loaded) {
        // Keep the progress bar and the pending tap until the map is safe to enter.
        if (tapped && levelIntro() && mediaOpen) stopMedia();
        return false;
    }
    if (loadedT < 0) loadedT = t;
    if (!needTap) return true;
    return tapped || !mediaOpen || video.finished();
}

void LoadScreen::draw(int W, int H, float progress, bool loaded, Font* font, float fontK, const std::string& contText) {
    glViewport(0, 0, W, H);
    const bool title = levelIntro() && (!mediaOpen || !video.hasFrame());
    if (title) glClearColor(.012f,.035f,.047f,1);
    else glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    if (mediaOpen) video.draw(W, H, 1.f);
    if (!prog || movie) return;
    glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glEnable(GL_BLEND);
    glUseProgram(prog); glBindVertexArray(vao);
    glUniform2f(glGetUniformLocation(prog, "uS"), (float)W, (float)H);
    glUniform1i(glGetUniformLocation(prog, "uT"), 0);
    glActiveTexture(GL_TEXTURE0);
    float fw = (float)W, fh = (float)H, cy = 0.04f * fh, px = std::max(0.f, std::min(1.f, progress)) * fw;
    // bar: полоса цифр высотой 0.02, ширина по пропорциям текстуры (base_size -128), от левого края
    float bh = 0.02f * fh, bw = bh * barW / std::max(1, barH);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    quad(0, cy - bh * 0.5f, bw, bh, tBar, 1, 1, 1, std::min(1.f, t / 0.2f));
    // badges: четыре блика бегут по полосе за 3 с, со сдвигом 0.75 с
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    float gh = bh * 0.9f * 0.83333f, gw = gh * bulW / std::max(1, bulH);
    for (int k = 0; k < 4; k++) {
        float lt = t - 0.75f * k; if (lt < 0) continue;
        float f = fmodf(lt, 3.f) / 3.f;
        float al = f < 0.02f ? f / 0.02f : f > 0.98f ? (1 - f) / 0.02f : 1.f;
        quad(f * bw - gw * 0.5f, cy - gh * 0.5f, gw, gh, tBulge, 1, 1, 1, al);
    }
    // progress: чёрная шторка от края заполнения закрывает остаток полосы
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    float ch = 0.018f * fh, cw = 1.02f * fw;
    quad(px, cy - ch * 0.5f, cw, ch, tCover, 1, 1, 1, 1);
    // glow: свечение на краю шторки, пульсирует 0 -> 0.75 -> 0 за 2 с
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    float lw = cw * 2.f, lh = ch * 2.2f, ga = 0.75f * sinf(3.14159265f * fmodf(t, 2.f) / 2.f);
    quad(px + 0.015f * cw - lw, cy - lh * 0.5f, lw, lh, tGlow, 1, 1, 1, ga);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glBindVertexArray(0);
    if (title && font && font->ok()) {
        const float mat[16] = {2.f/fw,0,0,0, 0,2.f/fh,0,0, 0,0,1,0, -1,-1,0,1};
        const float h = std::min(fh,fw*.85f);
        const std::string label = "HARD RESET  /  REDUX";
        const float logo = .085f*h*fontK;
        const float size = logo * std::min(1.f,.78f*fw/std::max(1.f,font->width(label,logo)));
        font->draw(mat,label,.5f*fw,.54f*fh+size*.5f,size,.85f,.96f,1.f,1.f,1);
        font->draw(mat,english ? "Preparing level" : "Подготовка уровня",.5f*fw,.44f*fh,.034f*h*fontK,.29f,.83f,.92f,1.f,1);
    }
    // дисклеймер: всегда, мелко, вверху справа
    if (font && font->ok() && !disc.empty()) {
        float th = 0.022f * fh * fontK;
        float mvp[16] = {2.f / fw, 0, 0, 0, 0, 2.f / fh, 0, 0, 0, 0, 1, 0, -1, -1, 0, 1};
        font->draw(mvp, disc, 0.99f * fw, 0.975f * fh, th, 0.75f, 0.75f, 0.75f, std::min(1.f, t / 0.5f) * 0.7f, 2);
    }
    // press_any_key_to_skip: справа внизу (0.99, 0.03), высота 0.035, мигает с периодом 1.5 с
    if (loaded && needTap && font && font->ok() && !contText.empty()) {
        float th = 0.035f * fh * fontK, f = fmodf(t - loadedT, 1.5f) / 1.5f;
        float al = 0.5f - 0.5f * cosf(f * 6.2831853f);
        float mvp[16] = {2.f / fw, 0, 0, 0, 0, 2.f / fh, 0, 0, 0, 0, 1, 0, -1, -1, 0, 1};
        float x = 0.99f * fw, y = 0.065f * fh + th;   // над полосой (на узком 16:9 оригинала они не пересекались)
        float o = std::max(1.f, fh * 0.0018f);
        font->draw(mvp, contText, x + o, y - o, th, 0, 0, 0, al * 0.8f, 2);   // text_border
        font->draw(mvp, contText, x, y, th, 1, 1, 1, al, 2);
    }
    glDisable(GL_BLEND); glEnable(GL_DEPTH_TEST);
}

void LoadScreen::stopMedia() {
    quit = true;
    video.requestStop();
    if (audioTh.joinable()) audioTh.join();
    // The decoder may have started playback immediately before observing quit.
    // stopVoice(...,0) waits on the audio callback lock and leaves no fade
    // reading this non-owning pointer. Only then may we release the buffer.
    const int id = voice.exchange(0);
    if (mix && id > 0) mix->stopVoice(id,0.f);
    pcm.reset();
    video.close();
    mediaOpen = false;
}

void LoadScreen::end() {
    stopMedia();
    deferred = false;
    introPath.clear(); introSound.clear();
    on = false; movie = false;
}

void LoadScreen::destroy() {
    end();
    if (mix) mix->stopAll();
    GLuint t4[4] = {tBar, tCover, tGlow, tBulge};
    if (texOk) { glDeleteTextures(4, t4); glDeleteProgram(prog); glDeleteVertexArrays(1, &vao); }
    tBar = tCover = tGlow = tBulge = prog = vao = 0; texOk = false;
}
