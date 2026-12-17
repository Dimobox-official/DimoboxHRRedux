#pragma once
#include "gloves.hpp"

// Draw in the existing eye's hand pass. Uses its camera (VS b0), depth
// attachment, viewport, triangle list, and no-cull rasterizer.
class Katana {
public:
    Katana();
    ~Katana();
    Katana(const Katana&) = delete;
    Katana& operator=(const Katana&) = delete;
    bool init(ID3D11Device* device, const char* dir);
    void draw(ID3D11DeviceContext*, const VrFrame&, const GloveInfo&, bool srgb);
private:
    struct State;
    std::unique_ptr<State> state_;
};
