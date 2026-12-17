// HR Redux Mobile — музыка: сэмплы FSB5 Vorbis (кодек 15) из data/sound/music_*.fsb. Автор: dimobox
// FMOD хранит только аудиопакеты Vorbis (u16 размер + пакет); заголовок identification собирается
// по каналам и частоте, setup — из таблицы по CRC32 (fsb_vorbis_setup.h). Декодирует системный
// декодер Android (AMediaCodec, audio/vorbis).
#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
#include "audio.h"

// bank — содержимое .fsb целиком; name — имя сэмпла ("menu-music-combined")
// progress — по ходу декодирования (сколько кадров готово); буфер out.s выделяется сразу на всю длину,
// поэтому звук можно играть, пока он ещё декодируется
bool decodeFsbVorbis(const std::vector<uint8_t>& bank, const std::string& name, Pcm& out,
                     const std::function<void(size_t)>& progress = nullptr,
                     const std::atomic<bool>* cancel = nullptr);
