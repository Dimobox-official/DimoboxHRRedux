// HR Redux Mobile — декодер MPEG Layer II. Автор: dimobox
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>
#include <algorithm>
// декодирует поток кадров (между кадрами может быть мусор/выравнивание), дописывает PCM16 в out
bool decodeMp2(const uint8_t* data, size_t size, std::vector<int16_t>& out, int& channels, int& rate);
