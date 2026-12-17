// ReShade is built with MSVC. Its virtual methods returning C++ structures
// require the Microsoft x64 ABI even for a single uint64_t member. Keep
// the ABI crossing in this freestanding, MS-targeted unit. Only scalar
// values cross into the MinGW part of the add-on.
#include <reshade_api.hpp>
extern "C" uint64_t reduxBackBuffer(reshade::api::effect_runtime *rt) {
    return rt->get_current_back_buffer().handle;
}
extern "C" uint64_t reduxDepth(reshade::api::effect_runtime *rt) {
    const auto variable=rt->find_texture_variable("HRVR_Stereo.fx","HRVR_DepthTex");
    reshade::api::resource_view view{};
    if(variable.handle) rt->get_texture_binding(variable,&view,nullptr);
    return view.handle;
}
