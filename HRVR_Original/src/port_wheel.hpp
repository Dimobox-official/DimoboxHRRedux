#pragma once
#include <d3d11.h>
#include <memory>
#include "vr.h"
struct GloveInfo;

// Draw last on the existing deferred context after binding the XR target.
class PortWheel {
public:
    PortWheel();
    ~PortWheel();
    bool init(ID3D11Device* device,const char* archives);
    void draw(ID3D11DeviceContext* ctx,const VrFrame& f,int eye,const GloveInfo& info);
private:
    struct State;
    std::unique_ptr<State> state_;
};
