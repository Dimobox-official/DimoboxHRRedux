// HR Redux Mobile — декодер DDS. Автор: dimobox
#include "dds.h"
#include <algorithm>
#include <cstring>

static inline uint32_t rd32(const uint8_t* p) { uint32_t v; memcpy(&v, p, 4); return v; }
static inline uint16_t rd16(const uint8_t* p) { uint16_t v; memcpy(&v, p, 2); return v; }

static void color565(uint16_t c, uint8_t* o) {
    o[0] = (uint8_t)(((c >> 11) & 31) * 255 / 31);
    o[1] = (uint8_t)(((c >> 5) & 63) * 255 / 63);
    o[2] = (uint8_t)((c & 31) * 255 / 31);
    o[3] = 255;
}

// блок цвета BC1 (8 байт) -> 16 пикселей RGBA
static void decodeColorBlock(const uint8_t* b, uint8_t px[16][4], bool bc1, bool& alpha) {
    uint16_t c0 = rd16(b), c1 = rd16(b + 2);
    uint8_t pal[4][4];
    color565(c0, pal[0]); color565(c1, pal[1]);
    if (c0 > c1 || !bc1) {
        for (int k = 0; k < 4; k++) {
            pal[2][k] = (uint8_t)((2 * pal[0][k] + pal[1][k]) / 3);
            pal[3][k] = (uint8_t)((pal[0][k] + 2 * pal[1][k]) / 3);
        }
    } else {
        for (int k = 0; k < 4; k++) pal[2][k] = (uint8_t)((pal[0][k] + pal[1][k]) / 2);
        pal[3][0] = pal[3][1] = pal[3][2] = 0; pal[3][3] = 0;
    }
    uint32_t bits = rd32(b + 4);
    for (int i = 0; i < 16; i++) {
        int s = (bits >> (2 * i)) & 3;
        memcpy(px[i], pal[s], 4);
        if (bc1 && pal[s][3] == 0) alpha = true;
    }
}

bool decodeDDSCube(const std::vector<uint8_t>& d, Image faces[6], int maxSize) {
    if (d.size() < 128 || memcmp(d.data(), "DDS ", 4) != 0) return false;
    const uint8_t* h = d.data();
    if ((rd32(h + 112) & 0xFE00) != 0xFE00) return false;
    int H = (int)rd32(h + 12), W = (int)rd32(h + 16);
    uint32_t mips = std::max<uint32_t>(1, rd32(h + 28)), pfFlags = rd32(h + 80), bits = rd32(h + 88);
    int bs = 0, bpp = 0;
    if (pfFlags & 4) { bs = !memcmp(h + 84, "DXT1", 4) ? 8 : 16; }
    else bpp = (int)bits / 8;
    if (W <= 0 || H <= 0 || (!bs && !bpp)) return false;
    size_t face = 0;
    for (uint32_t m = 0, w = W, hh = H; m < mips; m++, w = std::max(1u, w / 2), hh = std::max(1u, hh / 2))
        face += bs ? (size_t)std::max(1u, (w + 3) / 4) * std::max(1u, (hh + 3) / 4) * bs : (size_t)w * hh * bpp;
    if (128 + face * 6 > d.size()) return false;
    std::vector<uint8_t> one(128 + face);
    for (int f = 0; f < 6; f++) {
        memcpy(one.data(), h, 128);
        memcpy(one.data() + 128, h + 128 + face * f, face);
        if (!decodeDDS(one, faces[f], maxSize)) return false;
    }
    return true;
}

bool decodeDDS(const std::vector<uint8_t>& d, Image& out, int maxSize) {
    if (d.size() < 128 || memcmp(d.data(), "DDS ", 4) != 0) return false;
    const uint8_t* h = d.data();
    uint32_t hs = rd32(h + 4);
    int H = (int)rd32(h + 12), W = (int)rd32(h + 16);
    uint32_t mips = std::max<uint32_t>(1, rd32(h + 28));
    uint32_t pfFlags = rd32(h + 80), bits = rd32(h + 88);
    char fcc[5] = {0}; memcpy(fcc, h + 84, 4);
    size_t payload = d.size() - 128;
    enum { BC1, BC2, BC3, A8, RGB24, RGBA32, NONE } fmt = NONE;
    if (hs != 124) {                       // сломанный заголовок: угадываем по размеру
        fmt = payload < (size_t)W * H ? BC1 : BC3; mips = 1;
    } else if (pfFlags & 4) {
        if (!memcmp(fcc, "DXT1", 4)) fmt = BC1;
        else if (!memcmp(fcc, "DXT3", 4)) fmt = BC2;
        else if (!memcmp(fcc, "DXT5", 4)) fmt = BC3;
    } else if (bits == 8) fmt = A8;
    else if (bits == 24) fmt = RGB24;
    else if (bits == 32) fmt = RGBA32;
    if (fmt == NONE || W <= 0 || H <= 0) return false;

    auto levelSize = [&](int w, int h2) -> size_t {
        switch (fmt) {
            case BC1: return (size_t)std::max(1, (w + 3) / 4) * std::max(1, (h2 + 3) / 4) * 8;
            case BC2: case BC3: return (size_t)std::max(1, (w + 3) / 4) * std::max(1, (h2 + 3) / 4) * 16;
            case A8: return (size_t)w * h2;
            case RGB24: return (size_t)w * h2 * 3;
            default: return (size_t)w * h2 * 4;
        }
    };
    // пропускаем крупные мип-уровни
    size_t off = 128;
    int w = W, hh = H;
    for (uint32_t m = 0; m + 1 < mips && (w > maxSize || hh > maxSize); m++) {
        off += levelSize(w, hh);
        w = std::max(1, w / 2); hh = std::max(1, hh / 2);
    }
    if (off + levelSize(w, hh) > d.size()) { off = 128; w = W; hh = H; }
    if (off + levelSize(w, hh) > d.size()) return false;
    const uint8_t* p = d.data() + off;
    out.w = w; out.h = hh; out.hasAlpha = false;
    out.rgba.assign((size_t)w * hh * 4, 255);
    uint8_t* o = out.rgba.data();

    if (fmt == BC1 || fmt == BC2 || fmt == BC3) {
        int bw = (w + 3) / 4, bh = (hh + 3) / 4, bs = fmt == BC1 ? 8 : 16;
        for (int by = 0; by < bh; by++)
            for (int bx = 0; bx < bw; bx++) {
                const uint8_t* b = p + (size_t)(by * bw + bx) * bs;
                uint8_t px[16][4];
                decodeColorBlock(fmt == BC1 ? b : b + 8, px, fmt == BC1, out.hasAlpha);
                if (fmt == BC2) {
                    for (int i = 0; i < 16; i++) {
                        int a = (b[i / 2] >> ((i & 1) * 4)) & 15;
                        px[i][3] = (uint8_t)(a * 17);
                    }
                    out.hasAlpha = true;
                } else if (fmt == BC3) {
                    uint8_t a0 = b[0], a1 = b[1], ap[8];
                    ap[0] = a0; ap[1] = a1;
                    if (a0 > a1) for (int k = 1; k < 7; k++) ap[k + 1] = (uint8_t)(((7 - k) * a0 + k * a1) / 7);
                    else { for (int k = 1; k < 5; k++) ap[k + 1] = (uint8_t)(((5 - k) * a0 + k * a1) / 5); ap[6] = 0; ap[7] = 255; }
                    uint64_t ab = 0;
                    for (int k = 0; k < 6; k++) ab |= (uint64_t)b[2 + k] << (8 * k);
                    for (int i = 0; i < 16; i++) px[i][3] = ap[(ab >> (3 * i)) & 7];
                    out.hasAlpha = true;
                }
                for (int i = 0; i < 16; i++) {
                    int x = bx * 4 + (i & 3), y = by * 4 + (i >> 2);
                    if (x < w && y < hh) memcpy(o + ((size_t)y * w + x) * 4, px[i], 4);
                }
            }
    } else if (fmt == A8) {
        for (size_t i = 0; i < (size_t)w * hh; i++) { o[i * 4] = o[i * 4 + 1] = o[i * 4 + 2] = 255; o[i * 4 + 3] = p[i]; }
        out.hasAlpha = true;
    } else if (fmt == RGB24) {
        for (size_t i = 0; i < (size_t)w * hh; i++) { o[i * 4] = p[i * 3 + 2]; o[i * 4 + 1] = p[i * 3 + 1]; o[i * 4 + 2] = p[i * 3]; }
    } else {
        for (size_t i = 0; i < (size_t)w * hh; i++) { o[i * 4] = p[i * 4 + 2]; o[i * 4 + 1] = p[i * 4 + 1]; o[i * 4 + 2] = p[i * 4]; o[i * 4 + 3] = p[i * 4 + 3]; }
        out.hasAlpha = true;
    }
    return true;
}
