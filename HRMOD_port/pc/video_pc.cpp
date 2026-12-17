// HR Redux PC — ролики AVI/H.264: разбор AVI как на Android, декодер — Media Foundation (H.264 MFT),
// кадр NV12 грузится в две текстуры и переводится в RGB шейдером. Автор: dimobox
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mftransform.h>
#include <mferror.h>
#include <wmcodecdsp.h>
#include "video.h"
#include <android/log.h>
#include <unistd.h>
#include <algorithm>
#include <cstring>
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "wmcodecdspuuid.lib")
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "HRMobile", __VA_ARGS__)

GLuint compileProgram(const char* vs, const char* fs);

static bool rd(int fd, void* p, size_t n, uint64_t off) {
    uint8_t* b = (uint8_t*)p;
    while (n) { ssize_t r = pread64(fd, b, n, (off64_t)off); if (r <= 0) return false; b += r; n -= (size_t)r; off += (uint64_t)r; }
    return true;
}
static uint32_t u32(const uint8_t* p) { uint32_t v; memcpy(&v, p, 4); return v; }

bool VideoPlayer::parse() {
    uint8_t h[12];
    if (!rd(fd, h, 12, base) || memcmp(h, "RIFF", 4) || memcmp(h + 8, "AVI ", 4)) return false;
    struct L { uint64_t at, end; };
    std::vector<L> st{{base + 12, base + std::min<uint64_t>(size, 8 + (uint64_t)u32(h + 4))}};
    while (!st.empty()) {
        L& l = st.back();
        if (l.at + 8 > l.end) { st.pop_back(); continue; }
        uint8_t c[12];
        if (!rd(fd, c, 8, l.at)) return false;
        uint32_t sz = u32(c + 4);
        uint64_t data = l.at + 8, next = data + sz + (sz & 1);
        l.at = next;
        if (!memcmp(c, "LIST", 4) || !memcmp(c, "RIFF", 4)) {
            if (rd(fd, c + 8, 4, data)) st.push_back({data + 4, std::min(data + sz, st.back().end)});
            continue;
        }
        if (!memcmp(c, "avih", 4) && sz >= 40) {
            uint8_t a[40]; rd(fd, a, 40, data);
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
    if (!parse()) { LOGI("video: %s — не AVI", name.c_str()); return false; }
    loop = lp; quit = false; done = false; clockOn = false; frames = 0; serial = shown = 0; hasPend = false;
    LOGI("video: %s %dx%d, %d кадров, %.1f к/с", name.c_str(), vw, vh, nFrames, 1.0 / frameDt);
    th = std::thread(&VideoPlayer::run, this);
    return true;
}

void VideoPlayer::startClock() { if (!clockOn) { t0 = std::chrono::steady_clock::now(); clockOn = true; } }
double VideoPlayer::clock() const {
    return clockOn ? std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() : 0.0;
}

template <class T> static void rel(T*& p) { if (p) { p->Release(); p = nullptr; } }

static bool setNV12(IMFTransform* t, int& w, int& h, int& stride) {
    for (DWORD i = 0;; i++) {
        IMFMediaType* ot = nullptr;
        if (FAILED(t->GetOutputAvailableType(0, i, &ot))) return false;
        GUID sub{}; ot->GetGUID(MF_MT_SUBTYPE, &sub);
        if (sub == MFVideoFormat_NV12 && SUCCEEDED(t->SetOutputType(0, ot, 0))) {
            UINT32 a = 0, b = 0; MFGetAttributeSize(ot, MF_MT_FRAME_SIZE, &a, &b);
            UINT32 s = 0; if (FAILED(ot->GetUINT32(MF_MT_DEFAULT_STRIDE, &s)) || (int)s <= 0) s = a;
            w = (int)a; h = (int)b; stride = (int)s;
            ot->Release();
            return true;
        }
        ot->Release();
    }
}

void VideoPlayer::run() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    static bool mfOk = SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE));
    IMFTransform* t = nullptr;
    if (!mfOk || FAILED(CoCreateInstance(CLSID_CMSH264DecoderMFT, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&t)))) {
        LOGI("video: нет декодера H.264 Media Foundation"); done = true; return;
    }
    IMFMediaType* in = nullptr; MFCreateMediaType(&in);
    in->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video); in->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
    MFSetAttributeSize(in, MF_MT_FRAME_SIZE, vw, vh);
    MFSetAttributeRatio(in, MF_MT_FRAME_RATE, (UINT32)std::lround(1.0 / frameDt), 1);
    in->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    HRESULT hr = t->SetInputType(0, in, 0);
    in->Release();
    int ow = 0, oh = 0, ost = 0;
    if (FAILED(hr) || !setNV12(t, ow, oh, ost)) { LOGI("video: декодер не принял формат (%08lx)", (unsigned long)hr); t->Release(); done = true; return; }
    t->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0);
    t->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0);
    int inN = 0, out = 0, dropped = 0, errs = 0;
    bool eos = false;
    IMFSample* outS = nullptr; IMFMediaBuffer* outB = nullptr; DWORD outCap = 0;
    std::vector<uint8_t> chunk;
    while (!quit) {
        MFT_OUTPUT_STREAM_INFO si{}; t->GetOutputStreamInfo(0, &si);
        bool provides = (si.dwFlags & (MFT_OUTPUT_STREAM_PROVIDES_SAMPLES | MFT_OUTPUT_STREAM_CAN_PROVIDE_SAMPLES)) != 0;
        if (!provides && (!outS || outCap < si.cbSize)) {
            rel(outB); rel(outS);
            MFCreateSample(&outS); MFCreateMemoryBuffer(si.cbSize, &outB); outS->AddBuffer(outB); outCap = si.cbSize;
        }
        MFT_OUTPUT_DATA_BUFFER ob{}; ob.pSample = provides ? nullptr : outS;
        DWORD status = 0;
        hr = t->ProcessOutput(0, 1, &ob, &status);
        if (ob.pEvents) ob.pEvents->Release();
        if (hr == MF_E_TRANSFORM_STREAM_CHANGE) { if (!setNV12(t, ow, oh, ost)) break; continue; }
        if (hr == MF_E_TRANSFORM_NEED_MORE_INPUT) {
            if (eos) break;
            if (inN >= nFrames && loop) inN = 0;   // по кругу: первый кадр — IDR с SPS
            if (inN >= nFrames) {
                t->ProcessMessage(MFT_MESSAGE_NOTIFY_END_OF_STREAM, 0); t->ProcessMessage(MFT_MESSAGE_COMMAND_DRAIN, 0);
                eos = true; continue;
            }
            chunk.resize(chunks[inN].second);
            rd(fd, chunk.data(), chunk.size(), chunks[inN].first);
            IMFSample* s = nullptr; IMFMediaBuffer* b = nullptr;
            MFCreateSample(&s); MFCreateMemoryBuffer((DWORD)chunk.size(), &b);
            BYTE* p = nullptr; b->Lock(&p, nullptr, nullptr); memcpy(p, chunk.data(), chunk.size()); b->Unlock();
            b->SetCurrentLength((DWORD)chunk.size()); s->AddBuffer(b);
            s->SetSampleTime((LONGLONG)(inN * frameDt * 1e7)); s->SetSampleDuration((LONGLONG)(frameDt * 1e7));
            HRESULT hi = t->ProcessInput(0, s, 0);
            if (FAILED(hi) && errs++ < 5) LOGI("video: ProcessInput %d: %08lx", inN, (unsigned long)hi);
            b->Release(); s->Release();
            inN++;
            continue;
        }
        if (FAILED(hr)) {
            if (errs++ < 5) LOGI("video: ProcessOutput %08lx (вход %d, выход %d, флаги %lx, cb %lu)", (unsigned long)hr, inN, out, (unsigned long)si.dwFlags, (unsigned long)si.cbSize);
            if (errs > 60) break;
            continue;
        }
        // кадры в порядке показа: n-й вышедший — момент n * frameDt
        if (!clockOn) startClock();
        double at = out * frameDt;
        while (!quit && clock() < at) usleep(3000);
        IMFSample* got = ob.pSample;
        out++;
        if (quit) { if (provides && got) got->Release(); break; }
        if (clock() - at > 0.12) {
            dropped++;
            if (provides && got) got->Release();
            if (outB) outB->SetCurrentLength(0);
            continue;
        }
        IMFMediaBuffer* cb = nullptr;
        if (got && SUCCEEDED(got->ConvertToContiguousBuffer(&cb))) {
            BYTE* p = nullptr; DWORD len = 0;
            if (SUCCEEDED(cb->Lock(&p, nullptr, &len))) {
                size_t need = (size_t)ost * oh * 3 / 2;
                if (len >= need) {
                    std::lock_guard<std::mutex> l(mu);
                    pend.assign(p, p + need); pw = ow; ph = oh; pstride = ost; hasPend = true; serial++;
                }
                cb->Unlock();
            }
            cb->Release();
        }
        if (provides && got) got->Release();
        if (outB) outB->SetCurrentLength(0);
    }
    rel(outB); rel(outS);
    t->Release();
    LOGI("video: конец, выведено %d кадров, пропущено %d", out, dropped);
    done = true;
}

static const char* VVS = R"(#version 300 es
uniform vec4 uR; uniform vec2 uC; out vec2 vT;
void main(){ vec2 q = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1)); vT = vec2(q.x, 1.0 - q.y) * uC;
  gl_Position = vec4(uR.xy + q * uR.zw, 0.0, 1.0); })";
static const char* VFS = R"(#version 300 es
precision mediump float;
in vec2 vT; uniform sampler2D uY; uniform sampler2D uUV; uniform float uA; out vec4 o;
void main(){
  float y = (texture(uY, vT).r - 0.0627) * 1.164; vec2 c = texture(uUV, vT).rg - 0.5;
  o = vec4(clamp(vec3(y + 1.596 * c.y, y - 0.391 * c.x - 0.813 * c.y, y + 2.018 * c.x), 0.0, 1.0), uA); })";

bool VideoPlayer::update() {
    std::vector<uint8_t> f; int w, h, st;
    {
        std::lock_guard<std::mutex> l(mu);
        if (serial == shown || !hasPend) return false;
        f.swap(pend); w = pw; h = ph; st = pstride; hasPend = false; shown = serial;
    }
    if (!prog) {
        prog = compileProgram(VVS, VFS);
        glGenVertexArrays(1, &vao);
        glGenTextures(1, &tex); glGenTextures(1, &texUV);
        for (GLuint t : {tex, texUV}) {
            glBindTexture(GL_TEXTURE_2D, t);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }
    }
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glBindTexture(GL_TEXTURE_2D, tex);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, st);
    if (w != fw || h != fh) glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, w, h, 0, GL_RED, GL_UNSIGNED_BYTE, f.data());
    else glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RED, GL_UNSIGNED_BYTE, f.data());
    glBindTexture(GL_TEXTURE_2D, texUV);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, st / 2);
    const uint8_t* uv = f.data() + (size_t)st * h;
    if (w != fw || h != fh) glTexImage2D(GL_TEXTURE_2D, 0, GL_RG8, w / 2, h / 2, 0, GL_RG, GL_UNSIGNED_BYTE, uv);
    else glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w / 2, h / 2, GL_RG, GL_UNSIGNED_BYTE, uv);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    // Возвращаем свободный NV12-буфер декодеру. Не отнимаем уже готовый следующий кадр.
    {
        std::lock_guard<std::mutex> l(mu);
        if (!hasPend) f.swap(pend);
    }
    fw = w; fh = h;
    frames++;
    return true;
}

void VideoPlayer::draw(int W, int H, float alpha) {
    if (!frames || !prog) return;
    float va = (float)vw / vh, sa = (float)W / H;
    float sx = va < sa ? va / sa : 1.f, sy = va < sa ? 1.f : sa / va;
    glDisable(GL_DEPTH_TEST);
    if (alpha < 1) { glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); } else glDisable(GL_BLEND);
    glUseProgram(prog); glBindVertexArray(vao);
    glUniform4f(glGetUniformLocation(prog, "uR"), -sx, -sy, 2 * sx, 2 * sy);
    glUniform2f(glGetUniformLocation(prog, "uC"), fw ? (float)vw / fw : 1.f, fh ? (float)vh / fh : 1.f);
    glUniform1f(glGetUniformLocation(prog, "uA"), alpha);
    glUniform1i(glGetUniformLocation(prog, "uY"), 0);
    glUniform1i(glGetUniformLocation(prog, "uUV"), 1);
    glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, texUV);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, tex);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, 0);
    glBindVertexArray(0);
}

void VideoPlayer::close() {
    quit = true;
    if (th.joinable()) th.join();
    if (serial) LOGI("video: presented %d, received %llu, replaced %llu", frames,
                     (unsigned long long)serial,(unsigned long long)(serial-frames));
    serial = shown = 0; frames = 0; clockOn = false; done = true;
    if (prog) { glDeleteProgram(prog); glDeleteVertexArrays(1, &vao); glDeleteTextures(1, &tex); glDeleteTextures(1, &texUV); }
    prog = vao = tex = texUV = 0; fw = fh = 0;
    pend.clear(); hasPend = false;
    fd = -1;
}
