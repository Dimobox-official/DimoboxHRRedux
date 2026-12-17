// HR Redux Mobile — декодер MPEG-1/2 Layer II (так сжаты все MPEG-звуки игры в банках FSB4). Автор: dimobox
// По ISO 11172-3: распределение битов (таблицы B.2a-d), scfsi, масштабные множители 2^(1 - i/3),
// деквантование (2v - (L-1)) / L, синтез-фильтр на 32 полосы с окном D[512].
// Окно D строится из 257 целых (D * 65536) с чередованием знака каждые 64 значения и симметрией D[512-i].
#include "mp2.h"
#include <cmath>
#include <cstring>

static const int WINBASE[257] = {
    0, -1, -1, -1, -1, -1, -1, -2, -2, -2, -2, -3, -3, -4, -4, -5,
    -5, -6, -7, -7, -8, -9, -10, -11, -13, -14, -16, -17, -19, -21, -24, -26,
    -29, -31, -35, -38, -41, -45, -49, -53, -58, -63, -68, -73, -79, -85, -91, -97,
    -104, -111, -117, -125, -132, -139, -147, -154, -161, -169, -176, -183, -190, -196, -202, -208,
    -213, -218, -222, -225, -227, -228, -228, -227, -224, -221, -215, -208, -200, -189, -177, -163,
    -146, -127, -106, -83, -57, -29, 2, 36, 72, 111, 153, 197, 244, 294, 347, 401,
    459, 519, 581, 645, 711, 779, 848, 919, 991, 1064, 1137, 1210, 1283, 1356, 1428, 1498,
    1567, 1634, 1698, 1759, 1817, 1870, 1919, 1962, 2001, 2032, 2057, 2075, 2085, 2087, 2080, 2063,
    2037, 2000, 1952, 1893, 1822, 1739, 1644, 1535, 1414, 1280, 1131, 970, 794, 605, 402, 185,
    -45, -288, -545, -814, -1095, -1388, -1692, -2006, -2330, -2663, -3004, -3351, -3705, -4063, -4425, -4788,
    -5153, -5517, -5879, -6237, -6589, -6935, -7271, -7597, -7910, -8209, -8491, -8755, -8998, -9219, -9416, -9585,
    -9727, -9838, -9916, -9959, -9966, -9935, -9863, -9750, -9592, -9389, -9139, -8840, -8492, -8092, -7640, -7134,
    -6574, -5959, -5288, -4561, -3776, -2935, -2037, -1082, -70, 998, 2122, 3300, 4533, 5818, 7154, 8540,
    9975, 11455, 12980, 14548, 16155, 17799, 19478, 21189, 22929, 24694, 26482, 28289, 30112, 31947, 33791, 35640,
    37489, 39336, 41176, 43006, 44821, 46617, 48390, 50137, 51853, 53534, 55178, 56778, 58333, 59838, 61289, 62684,
    64019, 65290, 66494, 67629, 68692, 69679, 70590, 71420, 72169, 72835, 73415, 73908, 74313, 74630, 74856, 74992,
    75038,
};

namespace {
struct Bits {
    const uint8_t* d; size_t n, p;
    unsigned r(int k) {
        unsigned v = 0;
        while (k--) { v = (v << 1) | (p < n * 8 ? (d[p >> 3] >> (7 - (p & 7))) & 1 : 0); p++; }
        return v;
    }
};
struct Tab { int nbal; const int* lev; };
const int QA[16] = {0, 3, 7, 15, 31, 63, 127, 255, 511, 1023, 2047, 4095, 8191, 16383, 32767, 65535};
const int QB[16] = {0, 3, 5, 7, 9, 15, 31, 63, 127, 255, 511, 1023, 2047, 4095, 8191, 65535};
const int QC[8] = {0, 3, 5, 7, 9, 15, 31, 65535};
const int QD[4] = {0, 3, 5, 65535};
const int QE[16] = {0, 3, 5, 9, 15, 31, 63, 127, 255, 511, 1023, 2047, 4095, 8191, 16383, 32767};
const int QF[8] = {0, 3, 5, 9, 15, 31, 63, 127};
// kind: 0 — A (27 полос), 1 — B (30), 2 — C (8), 3 — D (12)
int table(int kind, Tab* t) {
    if (kind <= 1) {
        int n = kind == 0 ? 27 : 30;
        for (int i = 0; i < n; i++) t[i] = i < 3 ? Tab{4, QA} : i < 11 ? Tab{4, QB} : i < 23 ? Tab{3, QC} : Tab{2, QD};
        return n;
    }
    int n = kind == 2 ? 8 : 12;
    for (int i = 0; i < n; i++) t[i] = i < 2 ? Tab{4, QE} : Tab{3, QF};
    return n;
}
struct Tables {
    float D[512], N[64][32], scf[64];
    Tables() {
        for (int i = 0; i < 512; i++) {
            int c = i <= 256 ? WINBASE[i] : WINBASE[512 - i];
            D[i] = c * ((i / 64) % 2 ? -1.f : 1.f) / 65536.f;
        }
        for (int i = 0; i < 64; i++)
            for (int k = 0; k < 32; k++) N[i][k] = (float)cos((16 + i) * (2 * k + 1) * M_PI / 64);
        for (int i = 0; i < 64; i++) scf[i] = (float)pow(2.0, 1 - i / 3.0);
    }
};
const Tables& T() { static Tables t; return t; }
const int BR1[15] = {0, 32, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 384};
const int BR2[15] = {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160};
}

bool decodeMp2(const uint8_t* data, size_t size, std::vector<int16_t>& out, int& channels, int& rate) {
    const Tables& tb = T();
    std::vector<float> V[2] = {std::vector<float>(1024, 0.f), std::vector<float>(1024, 0.f)};
    int vOff[2] = {0, 0};
    channels = 0; rate = 0;
    size_t i = 0;
    Tab tab[32];
    while (i + 4 <= size) {
        const uint8_t* h = data + i;
        // синхрослово, слой II
        if (h[0] != 0xFF || (h[1] & 0xE0) != 0xE0 || ((h[1] >> 1) & 3) != 2) { i++; continue; }
        int ver = (h[1] >> 3) & 3, prot = h[1] & 1, bri = h[2] >> 4, sri = (h[2] >> 2) & 3, pad = (h[2] >> 1) & 1;
        int mode = h[3] >> 6, ext = (h[3] >> 4) & 3;
        if (ver == 1 || bri == 0 || bri == 15 || sri == 3) { i++; continue; }
        static const int SR[3] = {44100, 48000, 32000};
        int sr = SR[sri] >> (ver == 3 ? 0 : ver == 2 ? 1 : 2);
        int br = (ver == 3 ? BR1 : BR2)[bri];
        size_t flen = (size_t)(144000 * br / sr + pad) / (ver == 3 ? 1 : 2);
        if (flen < 8 || i + flen > size + 4) { i++; continue; }
        int nch = mode == 3 ? 1 : 2;
        if (!channels) { channels = nch; rate = sr; }
        int kind;
        if (ver != 3) kind = 1;   // MPEG-2 LSF: упрощённо — таблица B
        else {
            int pc = br / nch;
            if (sr == 48000) kind = pc >= 56 ? 0 : 2;
            else if (pc >= 96) kind = 1;
            else if (pc >= 56) kind = 0;
            else kind = sr == 44100 ? 2 : 3;
        }
        int sbl = table(kind, tab);
        int bound = mode == 1 ? std::min(4 * (ext + 1), sbl) : sbl;
        Bits b{data + i, std::min(flen, size - i), (size_t)(4 + (prot ? 0 : 2)) * 8};
        int alloc[2][32] = {}, scfsi[2][32] = {}, sc[2][32][3] = {};
        for (int sb = 0; sb < sbl; sb++) {
            if (sb < bound) for (int ch = 0; ch < nch; ch++) alloc[ch][sb] = b.r(tab[sb].nbal);
            else { alloc[0][sb] = b.r(tab[sb].nbal); alloc[1][sb] = alloc[0][sb]; }
        }
        for (int sb = 0; sb < sbl; sb++)
            for (int ch = 0; ch < nch; ch++) if (alloc[ch][sb]) scfsi[ch][sb] = b.r(2);
        for (int sb = 0; sb < sbl; sb++)
            for (int ch = 0; ch < nch; ch++) {
                if (!alloc[ch][sb]) continue;
                int* s = sc[ch][sb];
                switch (scfsi[ch][sb]) {
                    case 0: s[0] = b.r(6); s[1] = b.r(6); s[2] = b.r(6); break;
                    case 1: s[0] = s[1] = b.r(6); s[2] = b.r(6); break;
                    case 2: s[0] = s[1] = s[2] = b.r(6); break;
                    default: s[0] = b.r(6); s[1] = s[2] = b.r(6); break;
                }
            }
        size_t base = out.size();
        out.resize(base + 1152 * channels, 0);
        for (int gr = 0; gr < 12; gr++) {
            int part = gr / 4;
            float smp[2][3][32];
            memset(smp, 0, sizeof smp);
            for (int sb = 0; sb < sbl; sb++) {
                int nread = sb < bound ? nch : 1;
                for (int ch = 0; ch < nread; ch++) {
                    int al = alloc[ch][sb];
                    if (!al) continue;
                    int L = tab[sb].lev[al], v[3];
                    if (L == 3 || L == 5 || L == 9) {
                        unsigned code = b.r(L == 3 ? 5 : L == 5 ? 7 : 10);
                        for (int k = 0; k < 3; k++) { v[k] = code % L; code /= L; }
                    } else {
                        int nb = 0; while ((1 << nb) <= L) nb++;
                        for (int k = 0; k < 3; k++) v[k] = b.r(nb);
                    }
                    for (int k = 0; k < 3; k++) {
                        float x = (2.f * v[k] - (L - 1)) / L;
                        smp[ch][k][sb] = x * tb.scf[sc[ch][sb][part]];
                        if (sb >= bound && nch == 2) smp[1][k][sb] = x * tb.scf[sc[1][sb][part]];
                    }
                }
            }
            // синтез: 3 набора по 32 полосы -> 96 сэмплов на канал
            for (int k = 0; k < 3; k++)
                for (int ch = 0; ch < nch; ch++) {
                    float* v = V[ch].data();
                    vOff[ch] = (vOff[ch] - 64) & 1023;
                    float* vv = v + vOff[ch];
                    for (int a = 0; a < 64; a++) {
                        float s = 0;
                        for (int m = 0; m < 32; m++) s += tb.N[a][m] * smp[ch][k][m];
                        vv[a] = s;
                    }
                    for (int j = 0; j < 32; j++) {
                        float s = 0;
                        for (int a = 0; a < 8; a++) {
                            s += v[(vOff[ch] + a * 128 + j) & 1023] * tb.D[a * 64 + j];
                            s += v[(vOff[ch] + a * 128 + 96 + j) & 1023] * tb.D[a * 64 + 32 + j];
                        }
                        int q = (int)lrintf(s * 32768.f);
                        q = q < -32768 ? -32768 : q > 32767 ? 32767 : q;
                        size_t at = base + ((size_t)(gr * 3 + k) * 32 + j) * channels + (ch < channels ? ch : 0);
                        if (ch < channels) out[at] = (int16_t)q;
                    }
                }
        }
        i += flen;
    }
    return channels > 0 && !out.empty();
}
