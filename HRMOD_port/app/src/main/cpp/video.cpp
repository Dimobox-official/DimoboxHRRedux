// HR Redux Mobile — ролики AVI/H.264 через AMediaCodec + AImageReader. Автор: dimobox
#include "video.h"
#include <media/NdkMediaCodec.h>
#include <media/NdkMediaFormat.h>
#include <media/NdkImageReader.h>
#include <android/hardware_buffer.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2ext.h>
#include <android/log.h>
#include <unistd.h>
#include <algorithm>
#include <cstring>
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "HRMobile", __VA_ARGS__)

GLuint compileProgram(const char* vs, const char* fs);

static bool rd(int fd, void* p, size_t n, uint64_t off) {
    uint8_t* b = (uint8_t*)p;
    while (n) { ssize_t r = pread64(fd, b, n, (off64_t)off); if (r <= 0) return false; b += r; n -= r; off += r; }
    return true;
}
static uint32_t u32(const uint8_t* p) { uint32_t v; memcpy(&v, p, 4); return v; }

bool VideoPlayer::parse() {
    uint8_t h[12];
    if (!rd(fd, h, 12, base) || memcmp(h, "RIFF", 4) || memcmp(h + 8, "AVI ", 4)) return false;
    // обход списков: hdrl/avih — параметры, movi — кадры
    struct L { uint64_t at, end; };
    std::vector<L> st{{base + 12, base + std::min<uint64_t>(size, 8 + (uint64_t)u32(h + 4))}};
    while (!st.empty()) {
        if (quit) return false;
        L& l = st.back();
        if (l.at + 8 > l.end) { st.pop_back(); continue; }
        uint8_t c[12];
        if (!rd(fd, c, 8, l.at)) return false;
        uint32_t sz = u32(c + 4);
        uint64_t data = l.at + 8, next = data + sz + (sz & 1);
        if (data + sz > l.end) return false;
        l.at = next;
        if (!memcmp(c, "LIST", 4) || !memcmp(c, "RIFF", 4)) {
            if (sz < 4 || st.size() >= 32) return false;
            st.push_back({data + 4, data + sz});
            continue;
        }
        if (!memcmp(c, "avih", 4) && sz >= 40) {
            uint8_t a[40]; if (!rd(fd, a, 40, data)) return false;
            if (u32(a)) frameDt = u32(a) / 1e6;
            vw = (int)u32(a + 32); vh = (int)u32(a + 36);
        } else if (c[2] == 'd' && (c[3] == 'c' || c[3] == 'b') && sz) chunks.push_back({data, sz});
    }
    nFrames = (int)chunks.size();
    return nFrames > 0 && vw > 0 && vh > 0;
}

bool VideoPlayer::open(const Archives& A, const std::string& name, bool lp) {
    close();
    if (!A.locate(name, fd, base, size)) { LOGI("video: нет %s", name.c_str()); return false; }
    chunks.clear();
    nFrames = 0; frameDt = 0.04; vw = 1280; vh = 720;
    loop = lp; quit = false; done = false; clockOn = false; frames = 0; serial = shown = 0;
    LOGI("video: открытие %s", name.c_str());
    th = std::thread(&VideoPlayer::run, this);
    return true;
}

void VideoPlayer::startClock() { if (!clockOn) { t0 = std::chrono::steady_clock::now(); clockOn = true; } }
double VideoPlayer::clock() const {
    return clockOn ? std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() : 0.0;
}

void VideoPlayer::run() {
    // Thousands of short reads via a document provider can block the input looper.
    // Publish the dimensions only with the first image under mu in update().
    const auto indexing = std::chrono::steady_clock::now();
    if (!parse() || quit || chunks[0].second > 32u*1024u*1024u) {
        if (!quit) LOGI("video: неверный индекс AVI");
        done = true;
        return;
    }
    LOGI("video: %dx%d, %d кадров, %.1f к/с, индекс %lld мс", vw, vh, nFrames, 1.0 / frameDt,
        (long long)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-indexing).count());
    // SPS/PPS из первого кадра — в csd-0/csd-1
    std::vector<uint8_t> first(chunks[0].second);
    if (!rd(fd, first.data(), first.size(), chunks[0].first) || quit) { done = true; return; }
    std::vector<uint8_t> sps, pps;
    for (size_t i = 0; i + 4 < first.size();) {
        size_t sc = (first[i] == 0 && first[i + 1] == 0 && first[i + 2] == 1) ? 3 : (first[i] == 0 && first[i + 1] == 0 && first[i + 2] == 0 && first[i + 3] == 1) ? 4 : 0;
        if (!sc) { i++; continue; }
        size_t s = i + sc, e = s;
        while (e + 3 < first.size() && !(first[e] == 0 && first[e + 1] == 0 && (first[e + 2] == 1 || (first[e + 2] == 0 && first[e + 3] == 1)))) e++;
        if (e + 3 >= first.size()) e = first.size();
        int t = first[s] & 31;
        static const uint8_t SC[4] = {0, 0, 0, 1};
        if (t == 7 && sps.empty()) { sps.assign(SC, SC + 4); sps.insert(sps.end(), first.begin() + s, first.begin() + e); }
        if (t == 8 && pps.empty()) { pps.assign(SC, SC + 4); pps.insert(pps.end(), first.begin() + s, first.begin() + e); }
        i = e;
    }
    uint32_t maxIn = 0;
    for (auto& c : chunks) maxIn = std::max(maxIn, c.second);
    // кадры остаются в видеопамяти (AHardwareBuffer), основной поток показывает их через EGLImage
    ANativeWindow* win = nullptr;
    if (AImageReader_newWithUsage(vw, vh, AIMAGE_FORMAT_PRIVATE, AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE, 5, &reader) != AMEDIA_OK
        || AImageReader_getWindow(reader, &win) != AMEDIA_OK) {
        LOGI("video: AImageReader не создан"); done = true; return;
    }
    AMediaFormat* f = AMediaFormat_new();
    AMediaFormat_setString(f, AMEDIAFORMAT_KEY_MIME, "video/avc");
    AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_WIDTH, vw);
    AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_HEIGHT, vh);
    AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_MAX_INPUT_SIZE, (int32_t)maxIn + 4096);
    if (!sps.empty()) AMediaFormat_setBuffer(f, "csd-0", sps.data(), sps.size());
    if (!pps.empty()) AMediaFormat_setBuffer(f, "csd-1", pps.data(), pps.size());
    AMediaCodec* c = AMediaCodec_createDecoderByType("video/avc");
    if (!c || AMediaCodec_configure(c, f, win, nullptr, 0) != AMEDIA_OK || AMediaCodec_start(c) != AMEDIA_OK) {
        LOGI("video: декодер H.264 не запустился");
        if (c) AMediaCodec_delete(c);
        AMediaFormat_delete(f); done = true; return;
    }
    AMediaFormat_delete(f);
    int in = 0, out = 0, dropped = 0;
    auto lastOutput = std::chrono::steady_clock::now();
    bool inEos = false;
    while (!quit) {
        if (!inEos) {
            ssize_t bi = AMediaCodec_dequeueInputBuffer(c, 2000);
            if (bi >= 0) {
                if (in >= nFrames && loop) in = 0;   // по кругу: первый кадр снова IDR с SPS
                if (in >= nFrames) {
                    AMediaCodec_queueInputBuffer(c, bi, 0, 0, 0, AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM);
                    inEos = true;
                } else {
                    size_t cap; uint8_t* buf = AMediaCodec_getInputBuffer(c, bi, &cap);
                    uint32_t n = chunks[in].second;
                    if (!buf || n > cap || !rd(fd, buf, n, chunks[in].first)) {
                        LOGI("video: ошибка чтения кадра %d", in);
                        break;
                    }
                    AMediaCodec_queueInputBuffer(c, bi, 0, n, (uint64_t)in * (uint64_t)(frameDt * 1e6), 0);
                    in++;
                }
            }
        }
        AMediaCodecBufferInfo info;
        ssize_t ob = AMediaCodec_dequeueOutputBuffer(c, &info, 2000);
        if (ob < 0) {
            if (ob != AMEDIACODEC_INFO_TRY_AGAIN_LATER && ob != AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED &&
                ob != AMEDIACODEC_INFO_OUTPUT_BUFFERS_CHANGED) {
                LOGI("video: codec output error %zd",ob);
                break;
            }
            if (std::chrono::steady_clock::now() - lastOutput > std::chrono::seconds(5)) {
                LOGI("video: H.264 stalled at %d/%d",in,out);
                break;
            }
            continue;
        }
        lastOutput = std::chrono::steady_clock::now();
        if (info.flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM) { AMediaCodec_releaseOutputBuffer(c, ob, false); break; }
        // кадры в порядке показа: n-й вышедший — момент n * frameDt
        if (!clockOn) startClock();   // время ролика (и звука) идёт с первого готового кадра
        double at = out * frameDt;
        while (!quit && (!clockOn || clock() < at)) usleep(3000);
        if (quit) { AMediaCodec_releaseOutputBuffer(c, ob, false); break; }
        out++;
        if (clock() - at > 0.12) { AMediaCodec_releaseOutputBuffer(c, ob, false); dropped++; continue; }   // отстали — догоняем
        AMediaCodec_releaseOutputBuffer(c, ob, true);
        AImage* img = nullptr;
        for (int k = 0; k < 20 && !quit; k++) {
            if (AImageReader_acquireLatestImage(reader, &img) == AMEDIA_OK && img) break;
            img = nullptr; usleep(2000);
        }
        if (!img) continue;
        std::lock_guard<std::mutex> l(mu);
        if (pending) AImage_delete(pending);   // основной поток не успел — берёт самый свежий
        pending = img; serial++;
    }
    AMediaCodec_stop(c);
    AMediaCodec_delete(c);
    LOGI("video: конец, выведено %d кадров, пропущено %d", out, dropped);
    done = true;
}

static const char* VVS = R"(#version 300 es
uniform vec4 uR; out vec2 vT;
void main(){ vec2 q = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1)); vT = vec2(q.x, 1.0 - q.y);
  gl_Position = vec4(uR.xy + q * uR.zw, 0.0, 1.0); })";
static const char* VFS = R"(#version 300 es
#extension GL_OES_EGL_image_external_essl3 : require
precision mediump float;
in vec2 vT; uniform samplerExternalOES uT; uniform float uA; out vec4 o;
void main(){ o = vec4(texture(uT, vT).rgb, uA); })";

static PFNEGLGETNATIVECLIENTBUFFERANDROIDPROC pGetClientBuf = nullptr;
static PFNEGLCREATEIMAGEKHRPROC pCreateImage = nullptr;
static PFNEGLDESTROYIMAGEKHRPROC pDestroyImage = nullptr;
static PFNGLEGLIMAGETARGETTEXTURE2DOESPROC pImageTarget = nullptr;

bool VideoPlayer::update() {
    AImage* img = nullptr;
    {
        std::lock_guard<std::mutex> l(mu);
        if (serial == shown || !pending) return false;
        img = pending; pending = nullptr; shown = serial;
    }
    if (!prog) {
        pGetClientBuf = (PFNEGLGETNATIVECLIENTBUFFERANDROIDPROC)eglGetProcAddress("eglGetNativeClientBufferANDROID");
        pCreateImage = (PFNEGLCREATEIMAGEKHRPROC)eglGetProcAddress("eglCreateImageKHR");
        pDestroyImage = (PFNEGLDESTROYIMAGEKHRPROC)eglGetProcAddress("eglDestroyImageKHR");
        pImageTarget = (PFNGLEGLIMAGETARGETTEXTURE2DOESPROC)eglGetProcAddress("glEGLImageTargetTexture2DOES");
        prog = compileProgram(VVS, VFS);
        glGenVertexArrays(1, &vao);
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_EXTERNAL_OES, tex);
        glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        if (!pGetClientBuf || !pCreateImage || !pDestroyImage || !pImageTarget) LOGI("video: нет EGLImage из AHardwareBuffer");
    }
    AHardwareBuffer* hb = nullptr;
    EGLImageKHR ei = EGL_NO_IMAGE_KHR;
    EGLDisplay dpy = eglGetCurrentDisplay();
    if (pGetClientBuf && pCreateImage && pDestroyImage && pImageTarget &&
        AImage_getHardwareBuffer(img, &hb) == AMEDIA_OK && hb) {
        EGLClientBuffer cb = pGetClientBuf(hb);
        EGLint at[] = {EGL_IMAGE_PRESERVED_KHR, EGL_TRUE, EGL_NONE};
        if (cb) ei = pCreateImage(dpy, EGL_NO_CONTEXT, EGL_NATIVE_BUFFER_ANDROID, cb, at);
    }
    if (ei == EGL_NO_IMAGE_KHR) {
        if (frames == 0) LOGI("video: EGLImage не создан (ошибка %x)", eglGetError());
        AImage_delete(img);
        return false;
    }
    glBindTexture(GL_TEXTURE_EXTERNAL_OES, tex);
    pImageTarget(GL_TEXTURE_EXTERNAL_OES, (GLeglImageOES)ei);
    // прежний кадр больше не нужен
    if (curEgl) pDestroyImage(dpy, (EGLImageKHR)curEgl);
    if (cur) AImage_delete(cur);
    cur = img; curEgl = ei;
    frames++;
    return true;
}

void VideoPlayer::draw(int W, int H, float alpha) {
    if (!frames || !prog) return;
    float va = (float)vw / vh, sa = (float)W / H;
    float sx = va < sa ? va / sa : 1.f, sy = va < sa ? 1.f : sa / va;   // вписать, поля чёрные
    glDisable(GL_DEPTH_TEST);
    if (alpha < 1) { glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); } else glDisable(GL_BLEND);
    glUseProgram(prog); glBindVertexArray(vao);
    glUniform4f(glGetUniformLocation(prog, "uR"), -sx, -sy, 2 * sx, 2 * sy);
    glUniform1f(glGetUniformLocation(prog, "uA"), alpha);
    glUniform1i(glGetUniformLocation(prog, "uT"), 0);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_EXTERNAL_OES, tex);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glBindTexture(GL_TEXTURE_EXTERNAL_OES, 0);
    glBindVertexArray(0);
}

void VideoPlayer::close() {
    quit = true;
    if (th.joinable()) th.join();
    if (serial) LOGI("video: presented %d, received %llu, replaced %llu", frames,
                     (unsigned long long)serial,(unsigned long long)(serial-frames));
    serial = shown = 0; frames = 0; clockOn = false; done = true;
    if (curEgl && pDestroyImage) pDestroyImage(eglGetCurrentDisplay(), (EGLImageKHR)curEgl);
    curEgl = nullptr;
    if (cur) AImage_delete(cur);
    if (pending) AImage_delete(pending);
    cur = pending = nullptr;
    if (reader) AImageReader_delete(reader);
    reader = nullptr;
    if (prog) { glDeleteProgram(prog); glDeleteVertexArrays(1, &vao); glDeleteTextures(1, &tex); }
    prog = vao = tex = 0;
    fd = -1;
}
