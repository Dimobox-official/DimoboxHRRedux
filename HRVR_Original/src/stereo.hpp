#pragma once

#include <d3d11.h>
#include <memory>
#include "tracking.hpp"

struct EyeView {
    float left, right, up, down;  // OpenXR angles, radians
    float shift;                 // signed IPD / 64 mm, positive on the left
    float vfov;                  // source vertical field of view, degrees
    float roll;                  // radians, positive counterclockwise in Y-up
    bool menu;
    float cursorX = -1, cursorY = -1; // source UV, negative hides the pointer
    float hands[2][4]{}; // view-space tangent XY, angular radius, pressure
    tracking::MenuEye panel{};
};

// Use from the D3D11 presentation thread. Capture once before drawing both eyes.
class Stereo {
public:
    Stereo();
    ~Stereo();
    Stereo(const Stereo&) = delete;
    Stereo& operator=(const Stereo&) = delete;
    bool init(ID3D11Device*);
    bool capture(ID3D11Texture2D* color, ID3D11ShaderResourceView* depth);
    bool draw(ID3D11Texture2D* dest, DXGI_FORMAT format, const EyeView& eye);
    bool hasDepth() const;
    void shutdown();

private:
    struct State;
    std::unique_ptr<State> state_;
};

