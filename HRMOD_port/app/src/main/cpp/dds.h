// HR Redux Mobile — текстуры DDS. Автор: dimobox
#pragma once
#include <cstdint>
#include <vector>

struct Image {
    int w = 0, h = 0;
    bool hasAlpha = false;
    std::vector<uint8_t> rgba;
};

// Декодирует DDS (DXT1/DXT3/DXT5, A8, RGB/RGBA) в RGBA8.
// maxSize: если текстура больше, берётся подходящий мип-уровень из файла (экономия памяти телефона).
bool decodeDDS(const std::vector<uint8_t>& d, Image& out, int maxSize);
// Кубическая карта (caps2 0xFE00): 6 граней подряд (+X -X +Y -Y +Z -Z), у каждой свои мипы.
bool decodeDDSCube(const std::vector<uint8_t>& d, Image faces[6], int maxSize);
