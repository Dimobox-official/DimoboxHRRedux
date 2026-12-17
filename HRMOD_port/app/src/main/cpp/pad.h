#pragma once
// геймпад: общее состояние (Xbox-раскладка). ПК — XInput и HID (DualShock 4 / DualSense) в platform_win.cpp,
// Android — события джойстика в onInput. Всё в потоке игры.
#include <cstdint>
enum : uint32_t {
    PAD_A = 1, PAD_B = 2, PAD_X = 4, PAD_Y = 8,          // PS: крест, круг, квадрат, треугольник
    PAD_LB = 16, PAD_RB = 32, PAD_BACK = 64, PAD_START = 128,
    PAD_LS = 256, PAD_RS = 512,
    PAD_UP = 1024, PAD_DOWN = 2048, PAD_LEFT = 4096, PAD_RIGHT = 8192,
};
struct HrPad {
    float lx = 0, ly = 0, rx = 0, ry = 0;   // -1..1, ось Y вниз (как экран)
    float lt = 0, rt = 0;                   // 0..1
    uint32_t btn = 0;
    uint32_t pressed = 0;                   // нажатия с прошлого кадра (короткое нажатие не теряется); игра сбрасывает
    bool active = false;                    // геймпад подключён
};
HrPad& hrPad();
void hrPadRumble(float strength, int ms);   // вибромоторы геймпада (если есть)
