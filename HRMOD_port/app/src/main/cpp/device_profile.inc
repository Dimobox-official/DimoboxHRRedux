// Include after App at global scope. Requires a current GL context and initialized Menu.
#include <cerrno>
#include <cstdlib>
#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
#include <intrin.h>
#elif defined(__x86_64__) || defined(__i386__)
#include <cpuid.h>
#endif

static void detectDeviceProfile(App& a) {
    // Android recreates the surface. Keep changes the player made in the menu.
    static bool done = false;
    if (done || !a.menuOk || !glGetString(GL_RENDERER)) return;
    done = true;
#if defined(__aarch64__) || defined(_M_ARM64)
    const char* arch = "arm64";
#elif defined(__arm__) || defined(_M_ARM)
    const char* arch = "arm";
#elif defined(__x86_64__) || defined(_M_X64)
    const char* arch = "x86_64";
#elif defined(__i386__) || defined(_M_IX86)
    const char* arch = "x86";
#else
    const char* arch = "unknown";
#endif
    std::string cpu;
#if defined(__x86_64__) || defined(__i386__) || defined(_M_X64) || defined(_M_IX86)
    auto cpuidLeaf = [](unsigned leaf, unsigned out[4]) {
#if defined(_MSC_VER)
        int regs[4]; __cpuid(regs, (int)leaf);
        memcpy(out, regs, 16);
#else
        __cpuid(leaf, out[0], out[1], out[2], out[3]);
#endif
    };
    unsigned regs[4];
    cpuidLeaf(0x80000000u, regs);
    if (regs[0] >= 0x80000004u) {
        char brand[49] = {};
        for (int i = 0; i < 3; ++i) {
            cpuidLeaf(0x80000002u+i, regs);
            memcpy(brand+16*i, regs, 16);
        }
        cpu = brand;
    }
#endif
#ifdef HR_PC
    if (cpu.empty()) {
        const char* env = getenv("PROCESSOR_IDENTIFIER");
        if (env) cpu = env;
    }
#else
    if (cpu.empty()) {
        char soc[PROP_VALUE_MAX] = {};
        if (!__system_property_get("ro.soc.model", soc)) __system_property_get("ro.board.platform", soc);
        cpu = soc;
    }
#endif
    auto glText = [](GLenum key) {
        const auto* raw = glGetString(key);
        return raw ? reinterpret_cast<const char*>(raw) : "?";
    };
    GLint tex = 0, units = 0, msaa = 0, outputs = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &tex);
    glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS, &units);
    glGetIntegerv(GL_MAX_SAMPLES, &msaa);
    glGetIntegerv(GL_MAX_DRAW_BUFFERS, &outputs);
    LOGI("device: CPU=%s arch=%s threads=%u", cpu.empty() ? "?" : cpu.c_str(), arch, std::thread::hardware_concurrency());
    LOGI("device: GPU=%s vendor=%s GL=%s GLSL=%s", glText(GL_RENDERER), glText(GL_VENDOR),
         glText(GL_VERSION), glText(GL_SHADING_LANGUAGE_VERSION));
    LOGI("device: max_texture=%d fragment_texture_units=%d max_samples=%d draw_buffers=%d",
         tex, units, msaa, outputs);

    // Conservative hints, not a benchmark. Match the active renderer, not the vendor alone.
    const auto gpu = lower(glText(GL_RENDERER));
    auto has = [&](const char* token) { return gpu.find(token) != std::string::npos; };
    auto model = [&](const char* token) {
        size_t pos = gpu.find(token);
        if (pos == std::string::npos) return false;
        pos += strlen(token);
        return pos == gpu.size() || !std::isdigit((unsigned char)gpu[pos]);
    };
    const bool weak = lower(cpu).find("atom") != std::string::npos || has("llvmpipe") ||
        has("swiftshader") || has("softpipe") || has("mali-g31") || has("mali-t720") ||
        has("adreno (tm) 3") || has("adreno (tm) 4") || has("adreno (tm) 505") ||
        has("adreno (tm) 506") || (has("intel") && (model("hd graphics 400") ||
        model("hd graphics 405") || model("hd graphics 500") || model("hd graphics 505") ||
        model("uhd graphics 600") || model("uhd graphics 605") || has("gma ")));
    const bool high = has("geforce rtx 30") || has("geforce rtx 40") || has("geforce rtx 50") ||
        has("radeon rx 67") || has("radeon rx 68") || has("radeon rx 69") ||
        has("radeon rx 77") || has("radeon rx 78") || has("radeon rx 79") || has("radeon rx 90");
    const bool balanced = has("geforce gtx 10") || has("geforce gtx 16") || has("geforce rtx 20") ||
        has("radeon rx 66") || has("radeon rx 76") || has("iris xe") ||
        has("adreno (tm) 7") || has("mali-g710") || has("mali-g715");
    int recommendation = weak ? 0 : high ? 2 : balanced ? 1 : -1;
    const char* preset = getenv("HR_PRESET");
    const bool autoMode = preset && !strcmp(preset, "auto");
    bool firstRun = false;
    if (!a.menu.cfgPath.empty()) {
        FILE* file = fopen(a.menu.cfgPath.c_str(), "rb");
        if (file) fclose(file);
        else firstRun = errno == ENOENT;
    }
    const bool apply = recommendation >= 0 &&
        (autoMode || (firstRun && weak && (!preset || !*preset)));
    if (apply) {
        a.menu.flags.preset(recommendation);
        if (weak && lower(cpu).find("atom") != std::string::npos) a.menu.flags.atomPreset();
        a.menu.refresh();
    }
    const char* profiles[] = {"eco", "balanced", "high"};
    LOGI("device: recommended=%s heuristic=renderer_cpu request=%s first_run=%d applied=%s scale=%.2f shadows=%d target_fps=%d",
        recommendation < 0 ? "unknown" : profiles[recommendation],
        preset && *preset ? preset : "default", (int)firstRun,
        apply ? profiles[recommendation] : "unchanged", a.menu.flags.rscale,
        a.menu.flags.shadowMode, a.menu.flags.targetFps);
}
