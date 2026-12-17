#pragma once
// VR: шлем и контроллеры (OpenXR на ПК — pc/vr_win.cpp; эмуляция шлема для автотестов — там же).
// Все позы — в пространстве комнаты OpenXR: метры, Y вверх, -Z вперёд, пол на Y = 0. Перевод в мир игры — vrplay.
#include <cstdint>

struct VrPose { float p[3] = {0, 0, 0}; float q[4] = {0, 0, 0, 1}; bool ok = false; };   // q: x, y, z, w
struct VrHand {
    VrPose grip, aim;          // grip — центр кулака на рукояти, aim — луч «указки» вперёд
    float trigger = 0, squeeze = 0, sx = 0, sy = 0;   // курок, хват (grip), стик (sy > 0 — вперёд)
    bool click = false;        // нажатие стика (L3/R3)
    bool b1 = false, b2 = false;   // правая: A, B; левая: X, Y
    bool menu = false;         // кнопка Menu (левая)
    bool thumbTouch = false, idxTouch = false;   // ёмкостные датчики: большой палец на кнопках/стике, указательный на курке
    float vel[3] = {0, 0, 0};  // скорость руки (комната)
};
struct VrFrame {
    VrPose head, eye[2];
    float fov[2][4] = {{-0.8f, 0.8f, 0.8f, -0.8f}, {-0.8f, 0.8f, 0.8f, -0.8f}};   // углы: влево, вправо, вверх, вниз (рад)
    VrHand hand[2];            // 0 — левая, 1 — правая
    int w = 0, h = 0;          // размер изображения глаза
    bool render = true;        // рантайм просит рисовать кадр
};

bool vrActive();                 // VR включён (-vr или -vremu) и сессия работает
bool vrBegin(VrFrame& f);        // ждать кадр шлема, позы; false — VR нет
unsigned vrEyeFbo(int eye);      // кадровый буфер глаза (цвет + глубина), размер f.w x f.h
void vrEnd();                    // отдать кадр шлему
void vrHaptic(int hand, float amp, float sec);   // вибрация контроллера: 0..1, секунды
void vrRecenter();               // сбросить «вперёд» по текущему взгляду
