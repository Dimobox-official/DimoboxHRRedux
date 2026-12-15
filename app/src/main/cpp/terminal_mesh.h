#pragma once
#include "archive.h"
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

// Экран терминала из архива пользователя. Лицевая сторона к +Y, вверх +Z,
// вправо -X. UV всего экрана нормализованы, (0,0) в левом верхнем углу.
struct TerminalMesh {
    std::vector<float> triangles; // x, y, z, u, v для каждой вершины GL_TRIANGLES

    bool load(const Archives& A) {
        triangles.clear();
        const std::string base = "data/meshes/animatix/upgrade_screen8_4chunks_d";
        std::vector<uint8_t> data, meta;
        if (!A.read(base + ".metabin", meta) || meta.size() < 40 ||
            std::memcmp(meta.data(), "MTBI", 4) != 0) return false;
        auto u32 = [&](size_t p) {
            uint32_t v;
            std::memcpy(&v, meta.data() + p, sizeof(v));
            return v;
        };
        const uint32_t ni = u32(28), nv = u32(32), chunks = u32(36);
        if (!ni || ni > 196608 || ni % 3 || !nv || nv > 65536 || !chunks || chunks > 64) return false;
        const size_t indexStart = 16 + 32u * nv;
        if (!A.read(base + ".rhm", data) || data.size() != indexStart + 2u * ni ||
            std::memcmp(data.data(), "RHM ", 4) != 0) return false;

        auto half = [](const uint8_t* p) {
            // IEEE 754 binary16. Проверяем нечисловые значения до декодирования.
            const int bits = p[0] | (int(p[1]) << 8);
            const int exp = (bits >> 10) & 31;
            const int mantissa = (bits & 1023) + (exp ? 1024 : 0);
            const float v = std::ldexp(float(mantissa), exp ? exp - 25 : -24);
            return (bits & 32768) ? -v : v;
        };
        std::vector<float> out;
        out.reserve(5u * ni);
        float uMin = 65536.f, uMax = -65536.f;
        size_t offset = 40;
        for (uint32_t part = 0; part < chunks; ++part) {
            if (meta.size() - offset < 4) return false;
            const uint32_t length = u32(offset);
            offset += 4;
            if (meta.size() - offset < 44ull + length) return false;
            offset += length;
            const uint32_t firstVertex = u32(offset + 24);
            const uint32_t firstIndex = u32(offset + 28);
            const uint32_t count = u32(offset + 32);
            offset += 44;
            if (firstVertex >= nv || firstIndex != out.size()/5 || firstIndex + 3ull * count > ni)
                return false;
            // Индексы каждой части отсчитываются от её первой вершины.
            for (uint32_t j = 0; j < 3 * count; ++j) {
                const auto* idx = data.data() + indexStart + 2 * (firstIndex + j);
                const uint32_t id = firstVertex + idx[0] + (uint32_t(idx[1]) << 8);
                if (id >= nv) return false;
                const auto* v = data.data() + 16 + 32 * id;
                float xyz[3];
                std::memcpy(xyz, v, sizeof(xyz));
                for (float x : xyz) if (!std::isfinite(x)) return false;
                if ((v[25] & 0x7c) == 0x7c || (v[27] & 0x7c) == 0x7c) return false;
                const float u = half(v + 24), t = half(v + 26);
                if (u < uMin) uMin = u;
                if (u > uMax) uMax = u;
                out.insert(out.end(), {xyz[0], xyz[1], xyz[2], u, t});
            }
        }
        // У исходного экрана U занимает 0..1.5, V уже в пределах 0..1.
        if (out.size() != 5u * ni || uMax <= uMin) return false;
        for (size_t j = 3; j < out.size(); j += 5) out[j] = (out[j] - uMin) / (uMax - uMin);
        triangles.swap(out);
        return true;
    }
};
