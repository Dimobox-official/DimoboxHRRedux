#pragma once
#include <d3d11.h>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace reshade::api { struct effect_runtime; }

struct ModOptions {
    bool hl2=false, sandbox=false, english=false;
    int map=0; // 1 gm_construct, 2 gm_flatgrass. Consumed by launcher.
    bool assetsHL2=true, assetsMaps=true;
    std::vector<std::pair<std::wstring,bool>> scripts;
};

// Draw on the Redux back buffer before copying it to the VR eyes.
// The caller owns persistence and provides only this launch mode's settings.
class ModMenu {
public:
    ModMenu();
    ~ModMenu();
    bool init(ID3D11Device* device);
    bool open() const;
    // Feed normalized controller pointer each frame, or (-1,-1,false) when
    // invalid. If true, do not forward this trigger to the underlying game.
    bool point(float u,float v,bool held);
    void navigate(bool up,bool down,bool select,bool back,bool shortcut);
    bool draw(reshade::api::effect_runtime* runtime,ID3D11Texture2D* target,
              bool mainMenu,bool vr,ModOptions& options);
private:
    struct State;
    std::unique_ptr<State> state_;
};
