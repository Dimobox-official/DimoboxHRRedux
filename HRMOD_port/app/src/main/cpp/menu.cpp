// HR Redux Mobile — главное меню (см. menu.h). Автор: dimobox
#include "menu.h"
#include "music.h"
#include <cstdio>
#include <cstdlib>
#include "hud.h"
#include "hkt.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <android/log.h>
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "HRMobile", __VA_ARGS__)
#ifdef HR_PC
#include <android_native_app_glue.h>
#else
#include <android/keycodes.h>
#endif

namespace {
using Keys = std::array<int,12>;
constexpr Keys layouts[] = {
    {AKEYCODE_W,AKEYCODE_S,AKEYCODE_A,AKEYCODE_D,AKEYCODE_SPACE,AKEYCODE_SHIFT_LEFT,AKEYCODE_CTRL_LEFT,AKEYCODE_E,AKEYCODE_G,AKEYCODE_U,AKEYCODE_B,AKEYCODE_T},
    {AKEYCODE_E,AKEYCODE_D,AKEYCODE_S,AKEYCODE_F,AKEYCODE_SPACE,AKEYCODE_SHIFT_LEFT,AKEYCODE_CTRL_LEFT,AKEYCODE_R,AKEYCODE_G,AKEYCODE_U,AKEYCODE_B,AKEYCODE_T},
    {AKEYCODE_I,AKEYCODE_K,AKEYCODE_J,AKEYCODE_L,AKEYCODE_SPACE,AKEYCODE_SHIFT_LEFT,AKEYCODE_CTRL_LEFT,AKEYCODE_O,AKEYCODE_H,AKEYCODE_U,AKEYCODE_B,AKEYCODE_T}
};
int normalizedKey(int key) {
    if (key == AKEYCODE_SHIFT_RIGHT) return AKEYCODE_SHIFT_LEFT;
    if (key == AKEYCODE_CTRL_RIGHT) return AKEYCODE_CTRL_LEFT;
    return key;
}
bool assignable(int key) {
    if (key == AKEYCODE_SHIFT_LEFT || key == AKEYCODE_CTRL_LEFT || key == AKEYCODE_SPACE) return true;
    return key >= AKEYCODE_A && key <= AKEYCODE_Z && key != AKEYCODE_Q && key != AKEYCODE_X && key != AKEYCODE_Z && key != AKEYCODE_V;
}
}
ControlSettings::ControlSettings() : keys(layouts[0]) {}
std::string ControlSettings::keyName(int action) const {
    int code = keys.at(action);
    if (code == AKEYCODE_SHIFT_LEFT) return "Shift";
    if (code == AKEYCODE_CTRL_LEFT) return "Ctrl";
    if (code == AKEYCODE_SPACE) return "Space";
    return std::string(1, char('A' + code - AKEYCODE_A));
}
int ControlSettings::gameKey(int physical) const {
    const int key = normalizedKey(physical);
    if (!assignable(key)) return key;
    for (size_t i = 0; i < keys.size(); ++i) if (keys[i] == key) return layouts[0][i];
    // Preserve old shortcuts only while their original binding is in use.
    if (key == AKEYCODE_F && keys[7] == AKEYCODE_E) return AKEYCODE_E;
    if (key == AKEYCODE_C && keys[6] == AKEYCODE_CTRL_LEFT) return AKEYCODE_CTRL_LEFT;
    return 0;
}
bool Menu::captureKey(int code, bool first) {
    if (binding < 0) return false;
    if (!first) return true;
    code = normalizedKey(code);
    if (code != AKEYCODE_ESCAPE && code != AKEYCODE_BACK) {
        if (!assignable(code)) { invalidKey = true; refresh(); return true; }
        auto& keys = controls.keys;
        const auto other = std::find(keys.begin(),keys.end(),code);
        if (other != keys.end()) std::swap(*other,keys[binding]);
        else keys[binding] = code;
        LOGI("controls: action=%d key=%d",binding,code);
        saveCfg();
    }
    invalidKey = false; binding = -1;
    refresh(); hotT = 1e6f;
    return true;
}


static float frand() { return (float)rand() / (float)RAND_MAX; }
static void mmul(const float* a, const float* b, float* r) {
    for (int c = 0; c < 4; c++)
        for (int rr = 0; rr < 4; rr++) {
            float s = 0;
            for (int k = 0; k < 4; k++) s += a[k * 4 + rr] * b[c * 4 + k];
            r[c * 4 + rr] = s;
        }
}
static float clipLen(const Clip* c) { return c && c->frames > 1 ? (c->frames - 1) * c->frameDur : 0.5f; }
static std::string lowerS(std::string s) { for (auto& c : s) c = (char)tolower((unsigned char)c); return s; }

// ---- строки локализации: строки вида KEY = "текст" или KEY = @"текст" в UTF-16 ----
static std::string utf16to8(const uint8_t* d, size_t n) {
    std::string o;
    for (size_t i = 0; i + 1 < n; i += 2) {
        uint32_t c = d[i] | d[i + 1] << 8;
        if (c >= 0xD800 && c < 0xDC00 && i + 3 < n) { uint32_t c2 = d[i + 2] | d[i + 3] << 8; c = 0x10000 + ((c - 0xD800) << 10) + (c2 - 0xDC00); i += 2; }
        if (c < 0x80) o += (char)c;
        else if (c < 0x800) { o += (char)(0xC0 | c >> 6); o += (char)(0x80 | (c & 63)); }
        else if (c < 0x10000) { o += (char)(0xE0 | c >> 12); o += (char)(0x80 | ((c >> 6) & 63)); o += (char)(0x80 | (c & 63)); }
        else { o += (char)(0xF0 | c >> 18); o += (char)(0x80 | ((c >> 12) & 63)); o += (char)(0x80 | ((c >> 6) & 63)); o += (char)(0x80 | (c & 63)); }
    }
    return o;
}

std::string Menu::str(const std::string& key, const char* def) const {
    for (auto& kv : strings[flags.lang]) if (kv.first == key) return kv.second;
    return def;
}

void Menu::loadLevelText(const std::string& levelName) {
    if (!arch || levelName.empty()) return;
    static const char* LANG[2] = {"ru", "en"};
    std::vector<uint8_t> d;
    for (int li = 0; li < 2; ++li) {
        std::string path = std::string("data/localisation_unicode/") + LANG[li] + "/original/" + levelName + ".uni";
        if (!arch->read(path, d) || d.size() < 2) continue;
        size_t st = (d[0] == 0xFF && d[1] == 0xFE) ? 2 : 0;
        std::string t = utf16to8(d.data() + st, d.size() - st);
        size_t p = 0;
        while (p < t.size()) {
            size_t e = t.find('\n', p); if (e == std::string::npos) e = t.size();
            std::string line = t.substr(p, e - p); p = e + 1;
            size_t eq = line.find('='), q1 = line.find('"');
            if (eq == std::string::npos || q1 == std::string::npos || q1 < eq) continue;
            size_t q2 = line.rfind('"'); if (q2 <= q1) continue;
            std::string key = line.substr(0, eq);
            while (!key.empty() && (key.back() == ' ' || key.back() == '\t')) key.pop_back();
            size_t ks = key.find_first_not_of(" \t\xEF\xBB\xBF"); if (ks == std::string::npos) continue; key = key.substr(ks);
            std::string value = line.substr(q1 + 1, q2 - q1 - 1);
            auto& dst = strings[li]; auto it = std::find_if(dst.begin(), dst.end(), [&](const auto& kv) { return kv.first == key; });
            if (it == dst.end()) dst.push_back({key, value}); else it->second = value;
        }
    }
    LOGI("menu: загружена локализация уровня %s", levelName.c_str());
}

static constexpr int textureFilters[] = {1, 2, 4, 8, 16};
static constexpr int frameLimits[] = {0, 30, 60, 90, 120, 144};

namespace {
// A single table determines file order, labels, ranges and slider bindings.
// Keep the order of look1 stable for existing menu.cfg files.
struct LookSlider {
    float LookSettings::*field;
    const char* ru;
    const char* en;
    float lo, hi, step;
};
constexpr LookSlider lookSliders[] = {
    {&LookSettings::ambientGain, "Фоновый свет", "Ambient light", 0, 2, .05f},
    {&LookSettings::sunGain, "Солнечный свет", "Sunlight", 0, 2, .05f},
    {&LookSettings::lightGain, "Источники света", "Local lights", 0, 2, .05f},
    {&LookSettings::emissiveGain, "Самосвечение", "Emission", 0, 2, .05f},
    {&LookSettings::specularGain, "Блики", "Specular", 0, 2, .05f},
    {&LookSettings::fogGain, "Туман", "Fog", 0, 2, .05f},
    {&LookSettings::temperature, "Температура", "Temperature", -1, 1, .02f},
    {&LookSettings::tint, "Оттенок", "Tint", -1, 1, .02f},
    {&LookSettings::vibrance, "Сочность", "Vibrance", -1, 1, .02f},
    {&LookSettings::gamma, "Гамма", "Gamma", .5f, 1.5f, .01f},
    {&LookSettings::shadows, "Тени", "Shadows", -1, 1, .02f},
    {&LookSettings::highlights, "Светлые тона", "Highlights", -1, 1, .02f},
    {&LookSettings::aberration, "Хром. аберрация", "Chromatic fringe", 0, 1, .01f},
    {&LookSettings::distortion, "Искажение линзы", "Lens distortion", 0, 1, .01f},
    {&LookSettings::softGlow, "Мягкое свечение", "Soft glow", 0, 1, .01f},
    {&LookSettings::grainAmount, "Сила зерна", "Grain amount", 0, 1, .01f},
    {&LookSettings::vignetteRadius, "Радиус виньетки", "Vignette radius", 0, 1, .01f},
    {&LookSettings::vignetteSoftness, "Мягкость краёв", "Edge softness", 0, 1, .01f}
};
constexpr int lookCount = sizeof(lookSliders) / sizeof(lookSliders[0]);
static_assert(lookCount == 3 * 6, "Six sliders per look page");
constexpr int lookPage = 19, lookLink = 26, lookSwitch = 29, lookFirst = 1000;
const LookSlider* lookSlider(int id) {
    return id >= lookFirst && id < lookFirst + lookCount ? &lookSliders[id-lookFirst] : nullptr;
}

void saveLook(FILE* file, const LookSettings& look) {
    fprintf(file, "look1 %d", int(look.enabled));
    for (const auto& s : lookSliders) fprintf(file, " %.2f", look.*s.field);
    fprintf(file, "\n");
}

void loadLook(FILE* file, LookSettings& look) {
    char line[512];
    while (fgets(line, sizeof(line), file)) {
        if (strncmp(line, "look1 ", 6) != 0) continue;
        if ((line[6] != '0' && line[6] != '1') || line[7] != ' ') continue;
        LookSettings values;
        values.enabled = line[6] == '1';
        char* cur = line + 8;
        for (const auto& s : lookSliders) {
            char* end = nullptr;
            float value = std::strtof(cur, &end);
            if (cur == end) return; // discard an incomplete line
            if (std::isfinite(value)) values.*s.field = std::max(s.lo, std::min(s.hi, value));
            cur = end;
        }
        look = values;
        return;
    }
}
}

// Use the same values for file validation and the menu. Invalid entries fall back to defaults.
template<size_t N>
static int graphicsChoice(const int (&options)[N], int value, bool advance) {
    for (size_t i = 0; i < N; ++i)
        if (options[i] == value) return options[advance ? (i + 1) % N : i];
    return options[0];
}

void Menu::saveCfg() {
    if (cfgPath.empty()) return;
    if (FILE* f = fopen(cfgPath.c_str(), "wb")) { fprintf(f, "%d %.2f %.0f %.0f %d %d %.2f %d %d %d %d %d %.0f %.1f %.0f %d\n", flags.lang, flags.sens, flags.fov, flags.gunFov, flags.vibro ? 1 : 0, flags.nmaps ? 1 : 0,
                                                                flags.rscale, flags.bloom ? 1 : 0, flags.dist, flags.dlights ? 1 : 0, flags.fx, flags.flares ? 1 : 0,
                                                                flags.cbIpd, flags.cbLens, flags.cbFov, flags.cardboard ? 1 : 0);
        fprintf(f, "%d %d %d %d %d %d %.2f %.2f %.2f\n", flags.shadowMode, flags.targetFps,
                flags.detail, flags.reflection, flags.grain, flags.vignette, flags.sharpness, flags.exposure, flags.saturation);
        fprintf(f, "%.2f %.2f %.2f %.2f %.2f\n", flags.wetness, flags.ripple, flags.reflectGain, flags.drops, flags.glow);
        fprintf(f, "%.2f %.2f\n", flags.ao, flags.ssr);
        fprintf(f, "%d %.2f %.2f %.2f %.2f %.2f %.2f\n", flags.fxaa, flags.contrast, flags.vignetteAmount,
                flags.cameraBob, flags.cameraRoll, flags.cameraShake, flags.cameraSpeedFov);
        fprintf(f, "%d %d %d %d\n", flags.texUpscale, flags.vsync, flags.aniso, flags.fpsLimit);
        fprintf(f, "%d\n", flags.lowCostWet);
        fprintf(f, "controls2 %.3f %.3f %d %d",controls.vertical,controls.deadZone,controls.sprint,(int)controls.invert);
        for (int code : controls.keys) fprintf(f, " %d",code);
        fprintf(f, "\n");
        saveLook(f, flags.look);
        fclose(f); }
}

bool Menu::init(const Archives& A, Mixer* mixer, Hud* h, const std::vector<std::string>& lv) {
    arch = &A; mix = mixer; hud = h; levels = lv;
    // строки
    std::vector<uint8_t> d;
    // настройки
    if (!cfgPath.empty()) if (FILE* f = fopen(cfgPath.c_str(), "rb")) { int l = 0, vb = 1, nm = 1, bl = 1, ds = 1, dl = 1, fx = 1, fl = 1; float se = 1, fv = 70, gf = 58, rs = 0.7f, ci = 63, cl = 0.5f, cf = 90; int cbo = 0;
      int n = fscanf(f, "%d %f %f %f %d %d %f %d %d %d %d %d %f %f %f %d", &l, &se, &fv, &gf, &vb, &nm, &rs, &bl, &ds, &dl, &fx, &fl, &ci, &cl, &cf, &cbo);
      if (n >= 16) {
        flags.cardboard = cbo != 0;
        int sm, fps, detail, refl, grain, vig; float sharp, exposure, sat;
        if (fscanf(f,"%d %d %d %d %d %d %f %f %f",&sm,&fps,&detail,&refl,&grain,&vig,&sharp,&exposure,&sat)==9) {
            flags.shadowMode = std::max(0,std::min(3,sm));
            flags.targetFps = fps==30 || fps==60 ? fps : 0;
            flags.detail = detail!=0; flags.reflection = refl!=0; flags.grain = grain!=0; flags.vignette = vig!=0;
            flags.sharpness = std::max(0.f,std::min(1.f,sharp));
            flags.exposure = std::max(.5f,std::min(1.5f,exposure));
            flags.saturation = std::max(0.f,std::min(2.f,sat));
            float w,r,g,d,b;
            if (fscanf(f,"%f %f %f %f %f",&w,&r,&g,&d,&b)==5) {
                flags.wetness = std::max(0.f,std::min(1.f,w)); flags.ripple = std::max(0.f,std::min(1.f,r));
                flags.reflectGain = std::max(0.f,std::min(2.f,g)); flags.drops = std::max(0.f,std::min(1.f,d));
                flags.glow = std::max(0.f,std::min(2.f,b));
                float ao,ssr;
                if (fscanf(f,"%f %f",&ao,&ssr)==2) {
                    flags.ao = std::max(0.f,std::min(1.f,ao));
                    flags.ssr = std::max(0.f,std::min(1.f,ssr));
                    int aa;
                    float contrast, edge, bob, roll, shake, speed;
                    if (fscanf(f,"%d %f %f %f %f %f %f",&aa,&contrast,&edge,&bob,&roll,&shake,&speed)==7) {
                        flags.fxaa = aa!=0;
                        flags.contrast = std::max(.6f,std::min(1.4f,contrast));
                        flags.vignetteAmount = std::isfinite(edge) ? std::max(0.f,std::min(1.f,edge)) : 0.f;
                        auto motion = [](float x) { return std::max(0.f,std::min(1.5f,x)); };
                        flags.cameraBob = motion(bob); flags.cameraRoll = motion(roll);
                        flags.cameraShake = motion(shake); flags.cameraSpeedFov = motion(speed);
                        int upscale, sync, filter, cap;
                        if (fscanf(f,"%d %d %d %d",&upscale,&sync,&filter,&cap)==4) {
                            flags.texUpscale = upscale == 1;
                            flags.vsync = sync != 0;
                            flags.aniso = graphicsChoice(textureFilters,filter,false);
                            flags.fpsLimit = graphicsChoice(frameLimits,cap,false);
                            int simple = 0;
                            if (fscanf(f,"%d",&simple)==1) flags.lowCostWet = simple==1;
                        }
                    }
                }
            }
        }
      }
      if (n >= 15) { if (fabsf(ci - 63) < 0.5f && fabsf(cl - 0.5f) < 0.01f) { ci = 69; cl = 0.3f; }   // старые значения по умолчанию (beta29–30): картинка не сводилась
        flags.cbIpd = std::max(55.f, std::min(80.f, ci)); flags.cbLens = std::max(0.f, std::min(1.f, cl)); flags.cbFov = std::max(60.f, std::min(110.f, cf)); }
      if (n >= 12) { flags.rscale = std::max(0.5f, std::min(1.f, rs)); flags.bloom = bl != 0; flags.dist = std::max(0, std::min(2, ds)); flags.dlights = dl != 0; flags.fx = fx ? 1 : 0; flags.flares = fl != 0; }
      if (n >= 6) flags.nmaps = nm != 0;
      if (n >= 5) flags.vibro = vb != 0;
      if (n >= 2) { flags.lang = l ? 1 : 0; flags.sens = std::max(.1f,std::min(4.f,se)); }
      if (n >= 4) { flags.fov = std::max(55.f, std::min(110.f, fv)); flags.gunFov = std::max(40.f, std::min(90.f, gf)); }
      // beta36 and older profiles end before this optional record.
      ControlSettings read;
      int inv = 0;
      int keyVersion=0;
      bool valid = fscanf(f," controls%d %f %f %d %d",&keyVersion,&read.vertical,&read.deadZone,&read.sprint,&inv)==5 && (keyVersion==1||keyVersion==2) &&
          read.vertical>=.25f && read.vertical<=2.f && read.deadZone>=.05f && read.deadZone<=.4f &&
          read.sprint>=0 && read.sprint<=2 && (inv==0 || inv==1);
      for (auto it=read.keys.begin(); valid && it!=read.keys.end(); ++it) {
          if(keyVersion==1&&it-read.keys.begin()>=10){
              if(std::find(read.keys.begin(),it,*it)!=it)
                  for(int code=AKEYCODE_A;code<=AKEYCODE_Z;code++)if(assignable(code)&&std::find(read.keys.begin(),it,code)==it){*it=code;break;}
          }else valid = fscanf(f,"%d",&*it)==1 && assignable(*it) && std::find(read.keys.begin(),it,*it)==it;
      }
      if (valid) { read.invert = inv != 0; controls = read; }
      loadLook(f, flags.look);
      fclose(f); }
#ifdef HR_PC
    if (const char* p = getenv("HR_PRESET")) {
        if (!strcmp(p,"eco")) flags.preset(0);
        if (!strcmp(p,"atom")) flags.atomPreset();
        if (!strcmp(p,"balanced")) flags.preset(1);
        if (!strcmp(p,"high")) flags.preset(2);
        if (!strcmp(p,"rain")) flags.rainPreset();
    }
#endif
    static const char* LANG[2] = {"ru", "en"};
    for (int li = 0; li < 2; li++)
    for (const std::string& f : {std::string("data/localisation_unicode/") + LANG[li] + "/original/ui.uni", std::string("data/localisation_unicode/") + LANG[li] + "/redux_ui.uni",
                                 std::string("data/localisation_unicode/") + LANG[li] + "/redux.uni",
                                 std::string("data/localisation_unicode/") + LANG[li] + "/original/checkpoints.uni",
                                 std::string("data/localisation_unicode/") + LANG[li] + "/original/dlc1_checkpoints.uni",
                                 std::string("data/localisation_unicode/") + LANG[li] + "/ps4.uni"}) {
        if (!A.read(f, d) || d.size() < 2) continue;
        size_t st = (d[0] == 0xFF && d[1] == 0xFE) ? 2 : 0;
        std::string t = utf16to8(d.data() + st, d.size() - st);
        size_t p = 0;
        while (p < t.size()) {
            size_t e = t.find('\n', p); if (e == std::string::npos) e = t.size();
            std::string line = t.substr(p, e - p); p = e + 1;
            size_t eq = line.find('='), q1 = line.find('"');
            if (eq == std::string::npos || q1 == std::string::npos || q1 < eq) continue;
            size_t q2 = line.rfind('"');
            if (q2 <= q1) continue;
            std::string key = line.substr(0, eq);
            while (!key.empty() && (key.back() == ' ' || key.back() == '\t')) key.pop_back();
            size_t ks = key.find_first_not_of(" \t\xEF\xBB\xBF"); if (ks == std::string::npos) continue; key = key.substr(ks);
            strings[li].push_back({key, line.substr(q1 + 1, q2 - q1 - 1)});
        }
    }
    LOGI("menu: строк локализации ru %zu, en %zu", strings[0].size(), strings[1].size());
    // шрифт меню оригинала — Teko (anderson); у него нет кириллицы, поэтому берём собранный из него hr_menu
    // (HRMOD_tools/fontgen). Высота заглавных у Teko ~0.46 строки, у anderson_rus ~0.63 — отсюда fontK.
    if (font.loadAsset(assets, "fonts/hr_menu")) { fontK = 1.6f; font.track = 1.05f; }
    else { font.load(A, "anderson_rus", 59); fontK = 1.f; font.track = 0.92f; }
    // звуки: gui/gui/sfx/select -> bip-menu, selected-load -> main_menu_click, fade -> screen-fade_*,
    // menu_machine/machine/ambient -> ambient-winda2, движение пластин -> maszyna*, кнопка -> przycisk
    lib.open(A, {"gui_sfx", "gui_sfx_comp", "menu_machine"});
    if (A.read("data/scripts/gameplay/const/stringtosound.nut", d)) {
        const std::string table(d.begin(), d.end());
        size_t start = 0;
        while (start < table.size()) {
            const size_t end = table.find('\n', start);
            const std::string line = table.substr(start, end - start);
            start = end == std::string::npos ? table.size() : end + 1;
            const size_t keyStart = line.find_first_not_of(" \t");
            const size_t eq = line.find('=');
            const size_t quote = line.find('"');
            if (eq == std::string::npos || quote == std::string::npos || keyStart >= eq || quote <= eq) continue;
            const size_t keyEnd = line.find_last_not_of(" \t", eq - 1);
            const size_t quoteEnd = line.find('"', quote + 1);
            if (quoteEnd == std::string::npos || keyEnd < keyStart) continue;
            voiceNames.emplace(lower(line.substr(keyStart, keyEnd - keyStart + 1)), lower(line.substr(quote + 1, quoteEnd - quote - 1)));
        }
    }
    auto G = [&](const char* b, const char* p) { Sfx s; s.v = lib.group(b, p); return s; };
    sHover = G("gui_sfx", "bip-menu");
    sClick = G("gui_sfx_comp", "main_menu_click");
    sFadeIn = G("gui_sfx_comp", "screen-fade_in");
    sFadeOut = G("gui_sfx_comp", "screen-fade_out");
    sAmbient = G("menu_machine", "ambient-winda2");
    sMachine = G("menu_machine", "maszyna");
    sButton = G("menu_machine", "przycisk");
    sAccept = G("gui_sfx_comp", "Option-Accept");
    {   // музыка: банк читаем здесь, декодируем в отдельном потоке (~160 с стерео)
        std::shared_ptr<std::vector<uint8_t>> bank(new std::vector<uint8_t>());
        if (A.read("data/sound/music_stream_menu.fsb", *bank)) {
            music.reset(new Pcm());
            cancelMusic = false;
            musicState = 0;
            musicThread = std::thread([this, bank]() {
                bool ok = decodeFsbVorbis(*bank, "menu-music-combined", *music, nullptr, &cancelMusic);
                if (cancelMusic) return;
                // «combined»: каналы заметно разные (корреляция ~0.44 — слои музыки), в наушниках часть слышна одним ухом —
                // сводим каждый канал с долей соседнего, чтобы музыка была в обоих ушах
                if (ok && music->ch == 2) for (size_t i = 0; i + 1 < music->s.size(); i += 2) {
                    if (!(i & 16383) && cancelMusic) return;
                    int l = music->s[i], r = music->s[i + 1];
                    music->s[i] = (int16_t)((l * 65 + r * 35) / 100); music->s[i + 1] = (int16_t)((r * 65 + l * 35) / 100);
                }
                musicState = ok ? 1 : 2; });
        } else { musicState = 2; LOGI("music: нет music_stream_menu.fsb"); }
    }
    // сцена: фон menu_bg + вентилятор, машина в начале координат
    bg.reset(new Level());
    if (bg->begin(A, "data/items/menu_machine/menu_bg.rhm")) {
        float q[4] = {0.999048f, 0, 0, 0.0436194f};   // fanblades_menu_bg_000
        float w = q[0], x = q[1], y = q[2], z = q[3];
        float m[16] = {1 - 2 * (y * y + z * z), 2 * (x * y + w * z), 2 * (x * z - w * y), 0,
                       2 * (x * y - w * z), 1 - 2 * (x * x + z * z), 2 * (y * z + w * x), 0,
                       2 * (x * z + w * y), 2 * (y * z - w * x), 1 - 2 * (x * x + y * y), 0,
                       3.12202f, 15.6162f, 1.18047f, 1};
        bg->addProp(A, "data/items/menu_machine/menu_bg_fan", m, false);
        bg->finish();
        float fog[3] = {0.14f, 0.16f, 0.16f};   // main_menu_area.nut
        // туман и отражения подобраны по скриншоту оригинала (пользователь: «зеленовато и сыро»); HR_MENUFOG / HR_MENUENV — подбор
        float fogD = getenv("HR_MENUFOG") ? (float)atof(getenv("HR_MENUFOG")) : 0.02f;
        bg->setFog(fog, getenv("HR_MENUDBG") && *getenv("HR_MENUDBG") == '2' ? 0.f : fogD, 0.4f);
        menuEnv = getenv("HR_MENUENV") ? (float)atof(getenv("HR_MENUENV")) : 0.5f;
        bg->envMul = menuEnv;
        {   // свет сцены: main_menu_area.nut (фон, солнце в зените) и main_menu_lights.nut (прожекторы, красные огоньки)
            AreaLight ar;
            ar.ambient[0] = 0.38f; ar.ambient[1] = 0.38f; ar.ambient[2] = 0.25f;   // AmbientColor main_menu_area.nut; яркость даёт свечение машины (menu_machine_e)
            {   // main_menu_area: солнце в зените (SunIntensity 1), main_menu_lights гасит его; слабое верхнее — светлый верх, тёмный низ
                float sunK = getenv("HR_MENUSUN") ? (float)atof(getenv("HR_MENUSUN")) : 0.3f;
                for (int k = 0; k < 3; k++) ar.sun[k] = ar.sun2[k] = sunK;
            }
            ar.sunDir[0] = 0; ar.sunDir[1] = 0; ar.sunDir[2] = 1;
            ar.glowThr = 0.6f; ar.glowStr = 1.f; ar.glowSharp = 1.f;
            ar.vignette = true; ar.vigStart = 0.6f; ar.vigEnd = 0.2f;
            ar.noise = true; ar.noiseStr = 0.05f;
            // в оригинале сцена меню в HDR: тени глубже, цвета сочнее; у нас LDR — то же даёт кривая pptonemapping
            { const char* t = getenv("HR_MENUTONE"); float k[6] = {1.3f, 0.6f, 1.05f, 0.32f, 0.33f, 0.28f}; if (t) sscanf(t, "%f,%f,%f,%f,%f,%f", &k[0], &k[1], &k[2], &k[3], &k[4], &k[5]);
              ar.contrast = k[0]; ar.gamma = k[1]; ar.saturation = k[2]; ar.ambient[0] = k[3]; ar.ambient[1] = k[4]; ar.ambient[2] = k[5]; }   // подбор по фото оригинала (HR_MENUTONE)
            bg->setArea(ar);
            // type: 0 точечный, 1 прожектор; q — Quaternion (w, x, y, z), луч — минус Z
            struct ML { int type; float pos[3], col[3], in, attS, attE, q[4], fall, hot; };
            const ML ml[] = {
                {1, {1.391f, 9.72751f, 1.633f}, {0.407843f, 0.901961f, 0.839216f}, 1.936f, 4, 9, {0.707107f, 0, 0, 0.707107f}, 73.632f, 43.474f},
                {0, {-0.764475f, -0.12f, 0.752f}, {0.815686f, 0.180392f, 0.219608f}, 0.6f, 0.1f, 0.8f, {1, 0, 0, 0}, 0, 0},
                {0, {0.248f, 0.052f, 0.473123f}, {0.815686f, 0.180392f, 0.219608f}, 0.538f, 0.1f, 0.3f, {1, 0, 0, 0}, 0, 0},
                {0, {1.43418f, 0.401782f, 1.50393f}, {0.815686f, 0.180392f, 0.219608f}, 0.538f, 0.1f, 0.3f, {1, 0, 0, 0}, 0, 0},
                {1, {2.824f, -0.985f, 3.619f}, {0.556863f, 0.333333f, 0.0666667f}, 1.2f, 3, 4, {0.745772f, 0.611582f, -0.262056f, -0.0334316f}, 46.21f, 33.58f},
                {1, {-2.42513f, 2.76832f, -0.576448f}, {1, 1, 1}, 0.5f, 2, 6, {0.24278f, 0.049907f, 0.195072f, 0.948954f}, 45, 30},
                {1, {-2.54811f, -0.985f, 1.32807f}, {0.0901961f, 0.431373f, 0.223529f}, 0.6f, 3, 4, {0.664586f, 0.401726f, 0.427989f, 0.462349f}, 46.21f, 33.58f},
                {1, {-0.547f, -1.151f, 3.619f}, {0.858824f, 0.752941f, 0.627451f}, 0.4f, 4, 8, {0.618321f, 0.378075f, -0.533058f, 0.436564f}, 46.21f, 33.58f},
                {1, {1.9019f, -1.151f, 3.619f}, {0.858824f, 0.752941f, 0.627451f}, 0.4f, 4, 8, {0.639707f, 0.359813f, -0.507195f, 0.451734f}, 46.21f, 33.58f},
            };
            const char* mdbg = getenv("HR_MENUDBG");   // отладка: 1 — без бирюзового прожектора, 2 — без тумана
            for (const ML& m : ml) {
                if (mdbg && *mdbg == '1' && &m == &ml[0]) continue;
                LevelLight L; L.type = m.type;
                static const float lightMul = getenv("HR_MENULIGHT") ? (float)atof(getenv("HR_MENULIGHT")) : 1.6f;   // подбор: сила прожекторов
                for (int k = 0; k < 3; k++) { L.pos[k] = m.pos[k]; L.col[k] = m.col[k] * m.in * lightMul; }
                L.attS = m.attS; L.attE = m.attE;
                float w = m.q[0], x = m.q[1], y = m.q[2], z = m.q[3];
                float zc[3] = {2 * (x * z + w * y), 2 * (y * z - w * x), 1 - 2 * (x * x + y * y)};   // третий столбец матрицы поворота
                float xc[3] = {1 - 2 * (y * y + z * z), 2 * (x * y + w * z), 2 * (x * z - w * y)};
                for (int k = 0; k < 3; k++) { L.dir[k] = -zc[k]; L.axis[k] = xc[k]; }
                if (m.type == 1) { L.cosO = cosf(m.fall * 0.5f * 3.14159f / 180); L.cosI = cosf(std::min(m.hot, m.fall * 0.95f) * 0.5f * 3.14159f / 180); }
                bg->addLight(L);
            }
        }
    } else LOGI("menu: фон не загружен: %s", bg->error.c_str());
    rend.init();
    if (bg && bg->vertCount) rend.lightLevel = bg.get();
    rend.envMul = menuEnv;   // машина — светом сцены меню
    machineOk = machine.load(A, "data/items/menu_machine/menu_machine");
    steamTex = gameTexture(A, "steam");
    if (machineOk) {
        std::string names;
        for (size_t i = 0; i < machine.sk.names.size(); i++) {
            std::string n = lowerS(machine.sk.names[i]);
            if (n == "camera" || (boneCam < 0 && n.find("camera") != std::string::npos)) boneCam = (int)i;
            names += machine.sk.names[i] + " ";
        }
        LOGI("menu machine: %zu bones, camera %d; %s; bbox %.2f %.2f %.2f .. %.2f %.2f %.2f", machine.sk.names.size(), boneCam, names.c_str(),
             machine.bmin[0], machine.bmin[1], machine.bmin[2], machine.bmax[0], machine.bmax[1], machine.bmax[2]);
        std::vector<uint8_t> hk;
        HkTag tag;
        if (A.read("data/items/menu_machine/menu_machine.hkt", hk) && tag.parse(hk)) {
            for (const HkNode* a : tag.find("hkaBoneAttachment")) {
                Att at;
                if (const HkNode* nm = a->get("name")) at.name = nm->s;
                at.bone = (int)a->num("boneIndex", -1);
                const HkNode* m = a->get("boneFromAttachment");
                float I[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
                memcpy(at.m, I, 64);
                if (m && m->fl.size() >= 16) memcpy(at.m, m->fl.data(), 64);
                else if (m && m->list.size() >= 4) for (int r = 0; r < 4; r++) for (int k = 0; k < 4 && k < (int)m->list[r].fl.size(); k++) at.m[r * 4 + k] = m->list[r].fl[k];
                LOGI("menu attachment %s: bone %d, t %.2f %.2f %.2f, x %.2f %.2f %.2f, z %.2f %.2f %.2f", at.name.c_str(), at.bone,
                     at.m[12], at.m[13], at.m[14], at.m[0], at.m[1], at.m[2], at.m[8], at.m[9], at.m[10]);
                atts.push_back(at);
            }
        } else LOGI("menu: hkt машины: %s", tag.error.c_str());
    } else LOGI("menu: машина не загружена: %s", machine.error.c_str());
    buildPages();
    enter();
    return true;
}

// ползунки: id -> (мин, макс, шаг)
static bool optRange(int id, float& lo, float& hi, float& st) {
    if (const auto* s = lookSlider(id)) { lo = s->lo; hi = s->hi; st = s->step; return true; }
    switch (id) {
    case 20: lo = 0.1f; hi = 4.0f; st = 0.1f; return true;
    case 58: lo = .25f; hi = 2.f; st = .05f; return true;
    case 59: lo = .05f; hi = .4f; st = .01f; return true;
    case 22: lo = 55; hi = 110; st = 5; return true;
    case 23: lo = 40; hi = 90; st = 5; return true;
    case 30: lo = 0.5f; hi = 1.0f; st = 0.1f; return true;
    case 32: lo = 0; hi = 2; st = 1; return true;
    case 60: case 63: case 64: case 66: case 68: case 69: lo = 0; hi = 1; st = .1f; return true;
    case 61: lo = .5f; hi = 1.5f; st = .05f; return true;
    case 62: case 65: case 67: lo = 0; hi = 2; st = .1f; return true;
    case 70: lo = .6f; hi = 1.4f; st = .01f; return true;
    case 71: lo = 0; hi = 1; st = .02f; return true;
    case 72: case 73: case 74: case 75: lo = 0; hi = 1.5f; st = .1f; return true;
    case 37: lo = 55; hi = 80; st = 1; return true;      // Cardboard: расстояние между линзами, мм
    case 38: lo = 0; hi = 1; st = 0.1f; return true;     // Cardboard: коррекция линз
    case 39: lo = 60; hi = 110; st = 5; return true;     // Cardboard: обзор
    }
    return false;
}
static float* optPtr(DebugFlags& f, int id) {
    if (const auto* s = lookSlider(id)) return &(f.look.*s->field);
    if (id == 70) return &f.contrast;
    if (id == 71) return &f.vignetteAmount;
    if (id == 72) return &f.cameraBob;
    if (id == 73) return &f.cameraRoll;
    if (id == 74) return &f.cameraShake;
    if (id == 75) return &f.cameraSpeedFov;
    if (id == 60) return &f.sharpness;
    if (id == 61) return &f.exposure;
    if (id == 62) return &f.saturation;
    if (id == 63) return &f.wetness;
    if (id == 64) return &f.ripple;
    if (id == 65) return &f.reflectGain;
    if (id == 66) return &f.drops;
    if (id == 67) return &f.glow;
    if (id == 68) return &f.ao;
    if (id == 69) return &f.ssr;
    return id == 20 ? &f.sens : id == 22 ? &f.fov : id == 23 ? &f.gunFov : id == 30 ? &f.rscale : id == 37 ? &f.cbIpd : id == 38 ? &f.cbLens : id == 39 ? &f.cbFov : nullptr;
}
float Menu::optGet(int id) const {
    float lo, hi, st; if (!optRange(id, lo, hi, st)) return 0;
    float v = id == 58 ? controls.vertical : id == 59 ? controls.deadZone :
        id == 32 ? (float)flags.dist : *optPtr(const_cast<DebugFlags&>(flags), id);
    return std::max(0.f, std::min(1.f, (v - lo) / (hi - lo)));
}
void Menu::optSet(int id, float v01) {
    float lo, hi, st; if (!optRange(id, lo, hi, st)) return;
    float v = lo + std::max(0.f, std::min(1.f, v01)) * (hi - lo);
    v = std::max(lo, std::min(hi, lo + roundf((v - lo) / st) * st));
    if (id == 58) controls.vertical = v;
    else if (id == 59) controls.deadZone = v;
    else if (id == 32) flags.dist = (int)(v + 0.5f); else *optPtr(flags, id) = v;
    int keep = page; buildPages(); page = keep;
    if (slider.pointer < 0) saveCfg();
}

bool Menu::previewLook() const {
    return phase != Startup && (page == 4 || (page >= 7 && page <= 10) ||
        page == 12 || (page >= lookPage && page < lookPage + 3));
}

int Menu::savedLevel() const {
    if(campaign.chapter>=0 && campaign.chapter<hr::chapterCount)
        for(int i=0;i<(int)levels.size();++i)
            if(hr::chapterId(levels[i])==hr::chapterIds[campaign.chapter]) return i;
    return -1;
}

void Menu::buildPages() {
    const bool canResume = resumeLive || savedLevel()>=0;
    pages.clear();
    bool en = flags.lang == 1;
    // 0 — главное (как в оригинале: недоступные пункты полупрозрачные)
    Page m;
    m.items = {{str("UI_menu_resume_game", en ? "Resume game" : "Продолжить игру"), 1, false}, {str("UI_menu_new_game", en ? "New game" : "Новая игра"), 2},
               {T("Читы", "Cheats"), 56, true, true}, {str("UI_menu_options", en ? "Options" : "Настройка"), 4, true, true},
               {str("UI_menu_extras", en ? "Extras" : "Дополнительно"), 5}, {T("Каналы dimobox", "dimobox channels"), 8},
               {str("UI_menu_exit", en ? "Exit game" : "Выход из игры"), 6}};
    m.sub = str("UI_menu_local_profile", en ? "Local profile" : "Локальный профиль") + ": dimobox";
    m.items[0].enabled = canResume;
    pages.push_back(m);
    const std::string on = T("вкл", "on"), off = T("выкл", "off"), back = T("Назад", "Back");
    // 1 — кампания, затем карты выживания.
    Page t; t.title = T("Выбор уровня", "Level select"); t.large = true;
    for (size_t i = 0; i < levels.size(); i++) {
        std::string id=hr::chapterId(levels[i]);
        std::string caption=str("levelname_"+id, str("RP_"+id,id.c_str()).c_str());
        if(id=="gm_construct") caption=T("Песочница  /  gm_construct","Sandbox  /  gm_construct");
        if(id=="gm_flatgrass") caption=T("Песочница  /  gm_flatgrass","Sandbox  /  gm_flatgrass");
        if(id=="dm_sandbox") caption=T("Песочница  /  Полигон","Sandbox  /  Proving ground");
        const size_t n=caption.find_first_not_of("IVX");
        if(n!=std::string::npos && n>0 && (caption[n]=='.' || caption[n]==' ')) {
            size_t first=caption.find_first_not_of(" .-",n);
            if(first!=std::string::npos) caption.erase(0,first);
        }
        t.items.push_back({caption, 100 + (int)i});
    }
    t.items.push_back({back, 0});
    pages.push_back(t);
    // 2 — настройка
    // оригинал: широкое окно, слева название, справа ползунок / галочка
    auto SL = [&](const std::string& l, int id, const char* fmt, float shown) { Item it{l, id}; it.kind = 1; it.val = optGet(id);
                                                                               char v[32]; snprintf(v, sizeof v, fmt, shown); it.vtext = v; return it; };
    auto CB = [&](const std::string& l, int id, bool v) { Item it{l, id}; it.kind = 2; it.val = v ? 1.f : 0.f; return it; };
    auto CH = [&](const std::string& l, int id, const std::string& v) { Item it{l, id}; it.kind = 3; it.vtext = v; return it; };
    Page o; o.title = str("UI_menu_options", en ? "Options" : "Настройка"); o.large = true;
    o.items = {{T("Управление","Controls"),82}, SL(en ? "Camera FOV" : "Обзор камеры", 22, "%.0f", flags.fov),
               SL(en ? "Weapon FOV" : "Обзор оружия", 23, "%.0f", flags.gunFov), CB(T("Вибрация", "Vibration"), 24, flags.vibro),
               CH(T("Язык", "Language"), 21, T("Русский", "English")), {T("Графика", "Graphics"), 7},
               {T("Движение камеры", "Camera motion"), 17}, {"VR (Cardboard)", 9}, {back, 0}};
    pages.push_back(o);
    // 3 — дополнительно: об игре и порте
    Page x; x.title = str("UI_menu_extras", en ? "Extras" : "Дополнительно");
    x.items = {{"Dimobox HR Redux", -1, false}, {T("Порт: dimobox", "Port: dimobox"), -1, false}, {"Hard Reset Redux", -1, false}, {"© Flying Wild Hog", -1, false}, {back, 0}};
    pages.push_back(x);
    // 4 — графика
    Page g; g.title = T("Графика", "Graphics"); g.large = true;
    const char* DIST[3][2] = {{"близко", "near"}, {"средне", "medium"}, {"далеко", "far"}};
    Item dist = SL(T("Дальность", "Distance"), 32, "%.0f", 0); dist.vtext = DIST[flags.dist][en ? 1 : 0];
    g.items = {SL(en ? "3D resolution" : "Разрешение", 30, "%.0f%%", flags.rscale * 100),
               CB(T("Свечение", "Bloom"), 31, flags.bloom),
               CB(T("Рельеф, блики", "Normal maps"), 25, flags.nmaps),
               dist,
               CB(T("Свет вспышек", "Dyn. lights"), 33, flags.dlights),
               CB(T("Эффекты: много", "Effects: high"), 34, flags.fx != 0),
               CB(T("Ореолы ламп", "Flares"), 35, flags.flares),
               {T("Ещё настройки", "Advanced"), 13},
               {back, 4}};
    pages.push_back(g);
    // 5 — каналы автора порта
    Page c; c.title = T("Каналы dimobox", "dimobox channels");
    c.items = {{"Telegram: @dimobox_official", 50}, {"YouTube: @dimabox_tests", 51}, {back, 0}};
    pages.push_back(c);
    // 6 — Cardboard: включение (L3+R3 на геймпаде), расстояние между линзами очков, коррекция искажения линз, обзор
    Page v; v.title = "VR (Cardboard)"; v.large = true;
    v.items = {CB(T("Режим Cardboard", "Cardboard mode"), 36, flags.cardboard),
               SL(T("Между линзами", "Lens spacing"), 37, "%.0f mm", flags.cbIpd),
               SL(T("Коррекция линз", "Lens correction"), 38, "%.0f%%", flags.cbLens * 100),
               SL(T("Обзор", "Field of view"), 39, "%.0f", flags.cbFov),
               {back, 4}};
    pages.push_back(v);
    Page adv; adv.large = true; adv.title = T("Качество", "Quality");
    const char* shadows[4][2] = {{"выкл","off"},{"1024","1024"},{"2048","2048"},{"Динамика","Dynamic"}};
    adv.items = {
        {T("Профили", "Presets"),14},
        CH(T("Тени солнца","Sun shadows"),40,shadows[flags.shadowMode][en]),
        CH(T("Автомасштаб","Auto scale"),41,flags.targetFps ? std::to_string(flags.targetFps)+" FPS" : off),
        {T("Текстуры и экран","Textures and display"),19},
        CB(T("Отражения","Reflections"),43,flags.reflection),
        {T("Цвет и резкость","Color and sharpness"),15}, {T("Дождь и лужи","Rain and puddles"),16},
        {T("Свет и эффекты","Lighting and effects"),18}, {back,7}};
    pages.push_back(adv);
    Page presets; presets.large = true; presets.title = T("Профили","Presets");
    presets.items = {{T("Экономия","Economy"),46},{T("Atom с отражениями","Atom reflections"),55},{T("Баланс","Balanced"),47},{T("Высокое","High"),48},
        {T("Ночной дождь","Night rain"),49},{T("Сбросить графику","Reset graphics"),53},{back,13}};
    pages.push_back(presets);
    Page color; color.large = true; color.title = T("Изображение","Image");
    color.items = {SL(T("Резкость","Sharpen"),60,"%.0f%%",flags.sharpness*100),
        SL(T("Яркость","Exposure"),61,"%.0f%%",flags.exposure*100),
        SL(T("Контраст","Contrast"),70,"%.0f%%",flags.contrast*100),
        SL(T("Насыщенность","Saturation"),62,"%.0f%%",flags.saturation*100),
        SL(T("Сила свечения","Bloom strength"),67,"%.0f%%",flags.glow*100),
        SL(T("Тени SSAO","Ambient occlusion"),68,"%.0f%%",flags.ao*100),
        {back,13}};
    pages.push_back(color);
    Page rain; rain.large = true; rain.title = T("Дождь","Rain");
    rain.items = {SL(T("Лужи","Puddles"),63,"%.0f%%",flags.wetness*100),
        SL(T("Рябь","Ripples"),64,"%.0f%%",flags.ripple*100),
        SL(T("Отражения","Reflection gain"),65,"%.0f%%",flags.reflectGain*100),
        SL(T("Отражения SSR","Screen reflections"),69,"%.0f%%",flags.ssr*100),
        CB(T("Упрощённые лужи","Simple puddles"),81,flags.lowCostWet),
        SL(T("Капли на линзе","Lens drops"),66,"%.0f%%",flags.drops*100),{back,13}};
    pages.push_back(rain);
    Page motion; motion.large = true; motion.title = T("Движение камеры","Camera motion");
    motion.items = {
        SL(T("При ходьбе","Head bob"),72,"%.0f%%",flags.cameraBob*100),
        SL(T("Наклон","Roll"),73,"%.0f%%",flags.cameraRoll*100),
        SL(T("Тряска","Shake"),74,"%.0f%%",flags.cameraShake*100),
        SL(T("Обзор на бегу","Speed FOV"),75,"%.0f%%",flags.cameraSpeedFov*100),
        {T("Сбросить движение","Reset motion"),54},{back,4}};
    pages.push_back(motion);
    const std::string lookTitles[] = {T("Освещение","Lighting"), T("Цветокоррекция","Color grading"), T("Оптика","Optics")};
    const Item lookToggle = CB(T("Доп. обработка","Extra processing"), lookSwitch, flags.look.enabled);
    Page screen; screen.large = true; screen.title = T("Свет и эффекты","Lighting and effects");
    screen.items = {
        lookToggle,
        {lookTitles[0],lookLink}, {lookTitles[1],lookLink+1}, {lookTitles[2],lookLink+2},
        CB(T("Сглаживание FXAA","FXAA"),76,flags.fxaa),
        CB(T("Зерно карты","Map grain"),44,flags.grain),
        CB(T("Виньетка карты","Map vignette"),45,flags.vignette),
        {back,13}};
    pages.push_back(screen);
    Page display; display.large = true; display.title = T("Текстуры и экран","Textures and display");
    display.items = {
#ifdef HR_PC
        CB(T("Синхронизация VSync","Vertical sync"),78,flags.vsync),
#endif
        CH(T("Лимит FPS","Frame limit"),80,flags.fpsLimit ? std::to_string(flags.fpsLimit)+" FPS" : off),
        CB(T("Детали","Detail maps"),42,flags.detail),
        CH(T("Анизотропия","Anisotropy"),79,flags.aniso > 1 ? std::to_string(flags.aniso)+"x" : off),
        CB(T("Апскейл текстур","Upscale textures"),77,flags.texUpscale),
        {T("Текстуры при загрузке карты","Textures apply on map load"),-1,false},
        {back,13}};
    pages.push_back(display);
    Page cheats; cheats.large = true; cheats.title = T("Читы", "Cheats");
    cheats.items = {
        CB(T("Открыть всё", "Unlock all"),57,flags.unlockAll),
        CB(T("Бессмертие", "God mode"),10,flags.god),
        CB(T("Бесконечная энергия", "Infinite ammo"),11,flags.infAmmo),
        CB(T("Без врагов при загрузке", "No enemies on load"),12,flags.noEnemies),
        {controls.keyName(9)+T("  /  Терминал улучшений", "  /  Upgrade terminal"),-1,false},
        {T("Первое улучшение открывает слот 3", "First upgrade opens slot 3"),-1,false},
        {T("Чит не меняет покупки и XP", "Unlocking keeps purchases and XP"),-1,false},
        {back,0}};
    pages.push_back(cheats);
    // Pages 15–18. IDs 90–99 refer to the same ten actions as ControlSettings.
    int layout = 3;
    for (int i=0;i<3;i++) if (controls.keys==layouts[i]) layout = i;
    const char* names[] = {"WASD","ESDF","IJKL",en?"Custom":"Своя"};
    const char* runs[] = {en?"Hold":"Держать",en?"Toggle":"Нажать",en?"Auto":"Авто"};
    Page input; input.title = T("Управление","Controls"); input.large = true;
    input.items = {
        CH(T("Раскладка","Layout"),88,names[layout]),
        {T("Клавиши движения","Movement keys"),83},
        {T("Клавиши действий","Action keys"),84},
        SL(T("Чувствительность","Sensitivity"),20,"%.1f",flags.sens),
        SL(T("По вертикали","Vertical scale"),58,"%.0f%%",controls.vertical*100),
        CB(T("Инверсия Y","Invert Y"),86,controls.invert),
        CH(T("Бег","Sprint"),87,runs[controls.sprint]),
        SL(T("Мёртвая зона","Stick dead zone"),59,"%.0f%%",controls.deadZone*100),
        {T("Памятка","Quick guide"),85},
        {T("Сбросить управление","Reset controls"),89},{back,4}};
    pages.push_back(input);
    const char* actions[12][2] = {{"Вперёд","Forward"},{"Назад","Backward"},{"Влево","Left"},{"Вправо","Right"},
        {"Прыжок","Jump"},{"Бег","Sprint"},{"Рывок","Dash"},{"Использовать","Interact"},{"Фонарь","Flashlight"},{"Терминал","Terminal"},
        {"Спавн-меню","Spawn menu"},{"Сменить вид","Switch view"}};
    for (int group=0; group<2; ++group) {
        Page keys; keys.large=true; keys.title=group?T("Действия","Actions"):T("Движение","Movement");
        for (int i=group*5; i<(group?12:5); ++i) {
            Item entry = CH(actions[i][en],i>=10?240+i:90+i,binding==i?"...":controls.keyName(i));
            entry.kind = 4;
            keys.items.push_back(entry);
        }
        keys.items.push_back({binding<0 ? T("Выберите действие и нажмите клавишу","Select an action and press a key") :
            invalidKey ? T("Клавиша занята системой. Esc отменяет","Reserved key. Esc cancels") :
            T("Нажмите клавишу или Esc для отмены","Press a key or Esc to cancel"),-1,false});
        keys.items.push_back({T("Совпавшие клавиши меняются местами","Duplicate keys swap actions"),-1,false});
        keys.items.push_back({back,82});
        pages.push_back(keys);
    }
    Page guide; guide.large=true; guide.title=T("Памятка","Quick guide");
    auto hint = [&](std::string title, std::string value) {
        Item h=CH(title,-1,value); h.enabled=false; h.kind=4; guide.items.push_back(h);
    };
    hint(T("Движение","Move"),controls.keyName(0)+" "+controls.keyName(2)+" "+controls.keyName(1)+" "+controls.keyName(3));
    hint(T("Прыжок","Jump"),controls.keyName(4));
    hint(T("Бег","Sprint"),controls.sprint==2?T("Авто","Auto"):controls.keyName(5));
    hint(T("Рывок","Dash"),controls.keyName(6)+T(" / ПКМ"," / RMB"));
    hint(T("Использовать","Interact"),controls.keyName(7));
    hint(T("Фонарь","Flashlight"),controls.keyName(8));
    hint(T("Терминал","Terminal"),controls.keyName(9));
    hint(T("Пауза","Pause"),"Esc");
#ifdef HR_PC
    hint(T("Во весь экран","Full screen"),"F11");
#endif
    guide.items.push_back({back,82}); pages.push_back(guide);
    // Pages 19-21. Keep the master switch visible while previewing each group.
    for (int group = 0; group < 3; ++group) {
        Page p;
        p.large = true;
        p.title = lookTitles[group];
        p.items.push_back(lookToggle);
        for (int i = group*6; i < (group+1)*6; ++i) {
            const auto& s = lookSliders[i];
            if (s.field == &LookSettings::vignetteRadius)
                p.items.push_back(SL(T("Сила виньетки","Vignette amount"),71,"%.0f%%",flags.vignetteAmount*100));
            const float value = flags.look.*s.field;
            const bool gamma = s.field == &LookSettings::gamma;
            const char* fmt = gamma ? "%.2f" : s.lo < 0 && value > 0 ? "+%.0f%%" : "%.0f%%";
            p.items.push_back(SL(T(s.ru,s.en), lookFirst+i, fmt, gamma ? value : value*100));
        }
        p.items.push_back({back,18});
        pages.push_back(p);
    }
}

void Menu::storyCue(bool opening) {
    const char* cue = opening ? "message-fade_in_stereo" : "message-fade_out_stereo";
    const Pcm* sample = lib.get("gui_sfx_comp", cue);
    if (!mix) return;
    if (sample) mix->play(sample, 0.68f);
    else sfx(opening ? sFadeIn : sFadeOut, 0.6f);
}

const Pcm* Menu::storyVoice(const std::string& reference) {
    if (!arch || reference.empty()) return nullptr;
    std::string key = lower(reference);
    if (key.rfind("loc:", 0) == 0) key.erase(0, 4);
    const auto slash = key.find_last_of('/');
    if (slash != std::string::npos) key.erase(0, slash + 1);
    const auto mapped = voiceNames.find(key);
    if (mapped != voiceNames.end()) key = mapped->second;
    // В событиях FMOD используется короткое имя, запись находится в потоковом банке.
    if (key == "pda1") key = "dlc_pda_001_spike";
    if (key == "pda2") key = "dlc_pda_002_spike_haven";
    if (key == "pda3") key = "dlc_pda_003_haven";
    const char* bank = nullptr;
    if (key.rfind("lvl_", 0) == 0) bank = "vo";
    else if (key.rfind("dlc_pda_", 0) == 0) bank = "dlc1_placeablevo_stream";
    else if (key.rfind("dlc_", 0) == 0) bank = "dlc1_vo";
    if (!bank) return nullptr;
    for (int lang=flags.lang ? 1 : 0; lang<2; ++lang) {
        const std::string path = std::string(lang ? "en/" : "ru/") + bank;
        if (!arch->has("data/sound/" + path + ".fsb")) continue;
        lib.open(*arch,{path});
        const Pcm* clip = lib.get(path,key);
        if (!clip || clip->rate <= 0 || !clip->frames()) continue;
        LOGI("voice: %s -> %s/%s %.2fs%s",reference.c_str(),path.c_str(),key.c_str(),
             double(clip->frames())/clip->rate, lang && !flags.lang ? " (fallback)" : "");
        return clip;
    }
    LOGI("voice: missing %s -> %s",reference.c_str(),key.c_str());
    return nullptr;
}

void Menu::sfx(const Sfx& s, float vol) { if (mix && s.ok()) mix->play(s.pick(), vol); }

void Menu::play(const std::string& name, bool loop) {
    clip = machineOk ? machine.clip(*arch, name) : nullptr;
    clipT = 0; clipLoop = loop;
    if (!clip) LOGI("menu: нет анимации %s", name.c_str());
}

void Menu::enter(bool canResume) {
    finishSlider(); pageAge=0;
    resumeLive=canResume;
    if (!pages.empty() && !pages[0].items.empty()) pages[0].items[0].enabled = canResume||savedLevel()>=0;
    phase = Startup; page = 0; nextPage = -1; winAlpha = 0; hot = -1; pending = MenuAction();
    play("menu_machine_startup", false);
    if (mix && !ambVoice && sAmbient.ok()) ambVoice = mix->play(sAmbient.pick(), 0.45f, 0, true);
    inMenu = true; musicVoice = 0;
    sfx(sMachine, 0.6f);
}

void Menu::showPage(int p) {
    pageAge=0;
    page = p;
    size = pages[p].large ? 1 : 0;
    int prev = plate;
    do plate = rand() % 3; while (plate == prev && rand() % 4);   // как в menumanager: другая пластина, чем в прошлый раз
    static const char* SMALL[3] = {"C_small_plate", "D_small_plate", "F_small"};
    static const char* LARGE[3] = {"C_large_platte", "E_large_platte", "A_large_platte"};
    static const char* ATT_S[3] = {"display_c_small", "display_d_small", "display_f_small"};
    static const char* ATT_L[3] = {"display_c_large", "display_e_large", "display_a_large"};
    std::string base = size ? LARGE[plate] : SMALL[plate];
    play(base + "_show", false);
    boneWin = -1; attWin = -1;
    std::string att = size ? ATT_L[plate] : ATT_S[plate];
    for (size_t i = 0; i < atts.size(); i++) if (lowerS(atts[i].name).find(att) != std::string::npos) { attWin = (int)i; boneWin = atts[i].bone; break; }
    phase = Showing; winAlpha = 0; hot = -1;
    sfx(sMachine, 0.6f);
    sfx(sFadeIn, 0.5f);
    LOGI("menu: page %d on %s (attachment %d, bone %d), camera axis %d", p, base.c_str(), attWin, boneWin, camAxis);
}

void Menu::activate(int id) {
    if (id < 0) return;
    if (binding >= 0) { captureKey(AKEYCODE_ESCAPE,true); return; }
    if (id==250 || id==251) { binding=id-240; invalidKey=false; refresh(); return; }
    if (id>=90 && id<100) { binding=id-90; invalidKey=false; refresh(); return; }
    if (id == lookSwitch) {
        flags.look.enabled = !flags.look.enabled;
        sfx(sAccept.ok()?sAccept:sClick,.8f);
        refresh(); saveCfg(); return;
    }
    if (id==20 || id==58 || id==59 || (page != 1 && lookSlider(id))) {
        float lo,hi,step; optRange(id,lo,hi,step);
        float current=optGet(id);
        optSet(id,current>.999f?0.f:current+step/(hi-lo));
        return;
    }
    if (id>=86 && id<=89) {
        if (id==86) controls.invert=!controls.invert;
        if (id==87) controls.sprint=(controls.sprint+1)%3;
        if (id==88) {
            int next=0;
            for (int i=0;i<3;i++) if (controls.keys==layouts[i]) next=(i+1)%3;
            controls.keys=layouts[next];
        }
        if (id==89) { controls=ControlSettings{}; flags.sens=1.f; }
        sfx(sAccept.ok()?sAccept:sClick,.8f);
        refresh(); saveCfg(); return;
    }
    bool toggle = (id >= 10 && id <= 12) || (id >= 20 && id <= 25) || (id >= 30 && id <= 45) || id == 57 || (id >= 60 && id <= 81);
    if (toggle) sfx(sAccept.ok() ? sAccept : sClick, 0.8f); else { sfx(sClick, 0.8f); sfx(sButton, 0.5f); }
    int to = -1;
    if (id == 0) to = 0;
    else if (id == 7) to = 4;
    else if (id == 2) to = 1;
    else if (id == 4) to = 2;
    else if (id == 5) to = 3;
    else if (id == 6) pending.type = MenuAction::Exit;
    else if (id == 1) {
        if(resumeLive)pending.type=MenuAction::Resume;
        else if(savedLevel()>=0){
            pending.type=MenuAction::StartLevel;
            pending.level=savedLevel();pending.fromCheckpoint=true;
        }else return;
    }
    else if (id == 8) to = 5;
    else if (id == 9) to = 6;
    else if (id == 56) to = 14;
    else if (id >= 82 && id <= 85) to = id - 67;
    else if (id >= 13 && id <= 19) to = id - 6;
    else if (id >= lookLink && id < lookLink+3) to = lookPage + id - lookLink;
    else if ((id >= 46 && id <= 49) || id == 53 || id == 55) {
        if (id == 53) flags.resetGraphics();
        else if (id == 55) flags.atomPreset();
        else if (id == 49) flags.rainPreset();
        else flags.preset(id-46);
        buildPages(); saveCfg(); to = 4;
    }
    else if (id == 54) {
        flags.cameraBob = flags.cameraRoll = flags.cameraShake = flags.cameraSpeedFov = 1.f;
        refresh(); saveCfg(); return;
    }
    else if (id >= 50 && id <= 51) {   // ссылки открываются сразу, меню остаётся
        static const char* U[2] = {"https://t.me/dimobox_official", "https://youtube.com/@dimabox_tests?si=pMzCXmGqoJBdf9gi"};
        urlReq = U[id - 50];
        return;
    }
    else if (id >= 100) { pending.type = MenuAction::StartLevel; pending.level = id - 100; }
    else if (id == 57 || id == 10 || id == 11 || id == 12 || id == 20 || id == 21 || id == 22 || id == 23 || id == 24 || id == 25 || (id >= 30 && id <= 45) || (id >= 60 && id <= 81)) {
        if (id == 57) flags.unlockAll = !flags.unlockAll;
        if (id == 81) flags.lowCostWet = !flags.lowCostWet;
        if (id == 76) flags.fxaa = !flags.fxaa;
        if (id == 77) flags.texUpscale = !flags.texUpscale;
        if (id == 78) flags.vsync = !flags.vsync;
        if (id == 79) flags.aniso = graphicsChoice(textureFilters,flags.aniso,true);
        if (id == 80) flags.fpsLimit = graphicsChoice(frameLimits,flags.fpsLimit,true);
        if (id == 40) flags.shadowMode = (flags.shadowMode + 1) % 4;
        if (id == 41) flags.targetFps = (flags.targetFps + 30) % 90;
        if (id == 42) flags.detail = !flags.detail;
        if (id == 43) flags.reflection = !flags.reflection;
        if (id == 44) flags.grain = !flags.grain;
        if (id == 45) flags.vignette = !flags.vignette;
        if (id == 24) flags.vibro = !flags.vibro;
        if (id == 25) flags.nmaps = !flags.nmaps;
        if (id == 30) { flags.rscale += 0.1f; if (flags.rscale > 1.05f) flags.rscale = 0.5f; flags.rscale = roundf(flags.rscale * 10) / 10; }
        if (id == 31) flags.bloom = !flags.bloom;
        if (id == 32) flags.dist = (flags.dist + 1) % 3;
        if (id == 33) flags.dlights = !flags.dlights;
        if (id == 34) flags.fx ^= 1;
        if (id == 35) flags.flares = !flags.flares;
        if (id == 36) flags.cardboard = !flags.cardboard;
        if ((id >= 37 && id <= 39) || (id >= 60 && id <= 75)) {
            float lo, hi, st;
            if (optRange(id, lo, hi, st)) {
                float& v = *optPtr(flags, id);
                v = lo + (roundf((v-lo)/st)+1.f)*st;
                if (v > hi + st*.5f) v = lo;
            }
        }
        if (id == 22) { flags.fov += 5; if (flags.fov > 110.5f) flags.fov = 55; }
        if (id == 23) { flags.gunFov += 5; if (flags.gunFov > 90.5f) flags.gunFov = 40; }
        if (id == 21) flags.lang ^= 1;
        if (id == 10) flags.god = !flags.god;
        if (id == 11) flags.infAmmo = !flags.infAmmo;
        if (id == 12) flags.noEnemies = !flags.noEnemies;
        int keep = page; buildPages(); page = keep;
        if (id >= 20 && id != 57) saveCfg();
        return;
    }
    if (to < 0 && pending.type == MenuAction::None) return;
    if (screenPanel && to>0 && pending.type==MenuAction::None) { switchOverlay(to); return; }
    nextPage = to;
    static const char* SMALL[3] = {"C_small_plate", "D_small_plate", "F_small"};
    static const char* LARGE[3] = {"C_large_platte", "E_large_platte", "A_large_platte"};
    play(std::string(size ? LARGE[plate] : SMALL[plate]) + "_hide", false);
    phase = Hiding;
    sfx(sFadeOut, 0.5f); sfx(sMachine, 0.5f);
}

MenuAction Menu::update(float dt) {
    time += dt; pageAge+=dt; hotT = std::max(0.f, hotT - dt);
    if (inMenu && mix && !musicVoice && musicState == 1 && music && !music->s.empty()) musicVoice = mix->play(music.get(), 0.6f, 0, true);
    if (bg && !bg->ready()) progress = bg->loadStep(*arch, 25); else progress = 1;
    clipT += dt * (screenPanel && phase==Startup ? 3.f : screenPanel && phase!=Shown ? 2.f : 1.f);
    float len = clipLen(clip);
    bool done = !clip || (!clipLoop && clipT >= len);
    if (phase == Startup && done) {
        int first = 0;
#ifdef HR_PC
        if (const char* mp = getenv("HR_MENUPAGE")) first = std::max(0, std::min((int)pages.size() - 1, atoi(mp)));   // автотест: сразу нужная страница
#endif
        showPage(first);
    }
    else if (phase == Showing) {
        winAlpha = std::min(1.f, std::max(0.f, (clipT - len * 0.5f) / std::max(0.1f, len * 0.5f)));
        if (done) {
            static const char* SMALL[3] = {"C_small_plate", "D_small_plate", "F_small"};
            static const char* LARGE[3] = {"C_large_platte", "E_large_platte", "A_large_platte"};
            play(std::string(size ? LARGE[plate] : SMALL[plate]) + "_show_idle", true);
            phase = Shown; winAlpha = 1;
        }
    } else if (phase == Hiding) {
        winAlpha = std::max(0.f, 1.f - clipT / 0.3f);   // BlendOutTime 0.3
        if (done) {
            if (pending.type != MenuAction::None) {
                MenuAction a = pending; pending = MenuAction();
                if (mix && ambVoice) { mix->stopVoice(ambVoice, 0.3f); ambVoice = 0; }
                if (mix && musicVoice) { mix->stopVoice(musicVoice, 0.5f); musicVoice = 0; }
                inMenu = false;
                phase = Shown; winAlpha = 0;
                return a;
            }
            showPage(nextPage < 0 ? 0 : nextPage);
        }
    }
    return MenuAction();
}

void Menu::finishSlider(int pointer) {
    if(pointer<0 || pointer==previewPointer) previewPointer=-1;
    if (slider.pointer < 0 || (pointer >= 0 && pointer != slider.pointer)) return;
    const bool dirty = slider.dirty;
    slider = {};
    if (dirty) saveCfg();
}

void Menu::dragSlider(int pointer, float screenX) {
    if (slider.pointer < 0 || slider.pointer != pointer) return;
    if (phase != Shown || page != slider.page) { finishSlider(); return; }
    float lo, hi, step;
    if (!optRange(slider.option, lo, hi, step)) { finishSlider(); return; }
    float value = std::max(0.f, std::min(1.f, (screenX - slider.start) / slider.width));
    // Не перестраиваем страницы на каждом пикселе при движении между делениями.
    int tick = (int)roundf(value * (hi - lo) / step);
    if (tick == slider.tick) return;
    slider.tick = tick;
    hotT = .25f;
    float previous = optGet(slider.option);
    optSet(slider.option, value);
    slider.dirty |= previous != optGet(slider.option);
}

void Menu::tap(float x, float y, int pointer, float screenX) {
    finishSlider();
    if (phase != Shown) return;
    for (auto& h : hits) {
        if (x < h.x0 || x > h.x1 || y < h.y0 || y > h.y1) continue;
        if (screenPanel && h.idx<0) {
            if (h.idx==-2 && binding<0) { previewPointer=pointer; return; }
            selectOverlay(h.idx);
            return;
        }
        const Item& it = pages[page].items[h.idx];
        if (!it.enabled) return;
        hot = h.idx; hotT = 0.25f;
        sfx(sHover, 14.f);
        if (it.kind == 1 && h.x1 > h.x0 && binding < 0) {
            if (screenPanel) {
                if (h.trackWidth>0 && x>=h.trackX-.06f*h.trackWidth && x<=h.trackX+1.06f*h.trackWidth) {
                    slider.pointer=pointer; slider.page=page; slider.option=it.id;
                    slider.start=screenX+h.trackX-x; slider.width=h.trackWidth;
                    dragSlider(pointer,screenX);
                } else if (x>h.trackX+h.trackWidth) activate(it.id);
                return;
            }
            const float scale = (h.x1 - h.x0) / .9f;
            const float wx = .05f + (x - h.x0) / scale;
            if (wx > .46f && wx < .8f) {
                // Зафиксировать исходный глаз и границы дорожки даже при изменении IPD или FOV.
                slider.pointer = pointer;
                slider.page = page;
                slider.option = it.id;
                slider.start = screenX + (.5f - wx) * scale;
                slider.width = .26f * scale;
                dragSlider(pointer, screenX);
                return;
            }
        }
        activate(it.id);
        return;
    }
}

void Menu::hover(float x, float y) {
    if (phase != Shown || slider.pointer >= 0 || previewPointer>=0) return;
    for (auto& h : hits) {
        if (x < h.x0 || x > h.x1 || y < h.y0 || y > h.y1) continue;
        if (h.idx>=0 && !pages[page].items[h.idx].enabled) return;
        if (hot != h.idx || hotT <= 0) sfx(sHover, 14.f);
        hot = h.idx; hotT = 1e6f;
        return;
    }
    if (hotT > 1e5f) hotT = 0;
}

void Menu::key(int k) {
    finishSlider();
    if (phase != Shown || pages.empty()) return;
    rayHot = false;
    if(screenPanel) { overlayKey(k); return; }
    const auto& its = pages[page].items;
    int n = (int)its.size();
    if (k == 1 || k == 2) {
        int i = (hot >= 0 && hotT > 0) ? hot : (k == 1 ? n : -1);
        for (int s = 0; s < n; s++) { i = (i + (k == 1 ? n - 1 : 1)) % n; if (its[i].enabled) break; }
        hot = i; hotT = 1e6f; sfx(sHover, 14.f);
    } else if (k == 5 || k == 6) {   // влево/вправо: ползунок на шаг, галочка/выбор — переключить
        if (hot < 0 || hot >= n || hotT <= 0) return;
        const Item& it = its[hot];
        if (it.kind == 1) { float lo, hi, st; if (optRange(it.id, lo, hi, st)) { sfx(sHover, 14.f); optSet(it.id, it.val + (k == 6 ? 1 : -1) * st / (hi - lo)); } }
        else if (it.kind == 2 || it.kind == 3) { sfx(sHover, 14.f); activate(it.id); }
    } else if (k == 3) {
        if (hot >= 0 && hot < n && hotT > 0 && its[hot].enabled) { hotT = 0.25f; activate(its[hot].id); }
    } else if (k == 4) {
        if (page != 0) activate(n ? its.back().id : 0);   // тот же родитель, что у кнопки «Назад»
        else if (n && its[0].enabled) activate(its[0].id);   // «Продолжить игру»
    }
}

int Menu::pick(const float* o, const float* d, bool click, float* hitP) {
    if (click) finishSlider();
    if (phase != Shown || !plateOk) return -1;
    const float* A = plateM; const float* B = plateM + 4; const float* C = plateM + 12;
    float n[3] = {A[1] * B[2] - A[2] * B[1], A[2] * B[0] - A[0] * B[2], A[0] * B[1] - A[1] * B[0]};
    float dn = n[0] * d[0] + n[1] * d[1] + n[2] * d[2];
    if (fabsf(dn) < 1e-6f) return -1;
    float t = (n[0] * (C[0] - o[0]) + n[1] * (C[1] - o[1]) + n[2] * (C[2] - o[2])) / dn;
    if (t <= 0) return -1;
    float p[3] = {o[0] + d[0] * t - C[0], o[1] + d[1] * t - C[1], o[2] + d[2] * t - C[2]};
    float aa = A[0] * A[0] + A[1] * A[1] + A[2] * A[2], bb = B[0] * B[0] + B[1] * B[1] + B[2] * B[2];
    float x = (p[0] * A[0] + p[1] * A[1] + p[2] * A[2]) / aa, y = (p[0] * B[0] + p[1] * B[1] + p[2] * B[2]) / bb;
    if (hitP) for (int k = 0; k < 3; k++) hitP[k] = o[k] + d[k] * t;
    if (x < -0.1f || x > 1.1f || y < -0.1f || y > 1.1f) { if (rayHot && hotT > 1e5f) hotT = 0; rayHot = false; return -2; }   // мимо окна
    for (auto& h : lhits) {
        if (x < h.x0 || x > h.x1 || y < h.y0 || y > h.y1) continue;
        const Item& it = pages[page].items[h.idx];
        if (!it.enabled) return -1;
        if (hot != h.idx || hotT <= 0) sfx(sHover, 14.f);
        hot = h.idx; hotT = 1e6f; rayHot = true;
        if (click) { hotT = 0.25f; if (it.kind == 1 && x > 0.46f && x < 0.8f) optSet(it.id, (x - 0.5f) / 0.26f); else activate(it.id); }
        return h.idx;
    }
    if (rayHot && hotT > 1e5f) hotT = 0;
    rayHot = false;
    return -1;
}

#include "menu_overlay.inc"

void Menu::draw(int W, int H, const float* vrVP, const float* vrEye) {
    // Keep the animated main plate and its projected hit boxes on desktop and
    // touch screens. Dense lists and video controls still need the wider panel.
    screenPanel=!vrVP && !head && !panelFailed && (page!=0||!machineOk||!hud||(attWin<0&&phase!=Startup));
    glViewport(0, 0, vpW > 0 ? vpW : W, H);
    glClearColor(0.14f, 0.16f, 0.16f, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    // поза машины и камера с кости "camera"
    if (machineOk) {
        if (clip) clip->sample(clipT, clipLoop, machine.sk, pose); else pose = machine.sk.ref;
        skinPalette(machine.sk, pose, world, pal);
        if (boneCam >= 0) {
            const float* c = &world[16 * boneCam];
            camPos[0] = c[12]; camPos[1] = c[13]; camPos[2] = c[14];
            { static int once = 0; if (!once++) LOGI("menu cam %.2f %.2f %.2f", camPos[0], camPos[1], camPos[2]); }
            // камера движка повернута Quaternion(0, -90, 0) относительно кости; берём ту ось кости (±X, ±Y, ±Z),
            // что смотрит на машину
            float mc[3] = {(machine.bmin[0] + machine.bmax[0]) * 0.5f, (machine.bmin[1] + machine.bmax[1]) * 0.5f, (machine.bmin[2] + machine.bmax[2]) * 0.5f};
            float to[3] = {mc[0] - camPos[0], mc[1] - camPos[1], mc[2] - camPos[2]};
            float best = -2;
            for (int ax = 0; ax < 3; ax++)
                for (int sg = -1; sg <= 1; sg += 2) {
                    float f[3] = {c[ax * 4] * sg, c[ax * 4 + 1] * sg, c[ax * 4 + 2] * sg};
                    float l = sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]), tl = sqrtf(to[0] * to[0] + to[1] * to[1] + to[2] * to[2]);
                    if (l < 1e-4f || tl < 1e-4f) continue;
                    float d = (f[0] * to[0] + f[1] * to[1] + f[2] * to[2]) / (l * tl);
                    if (d > best) { best = d; for (int k = 0; k < 3; k++) camFwd[k] = f[k] / l; camAxis = ax * 2 + (sg > 0); }
                }
        }
    }
    float aspect = (float)W / H;
    static const float fovY = getenv("HR_MENUFOVY") ? (float)atof(getenv("HR_MENUFOVY")) : 60.f;   // подбор по скриншоту оригинала
    float t = 1.f / tanf((head && headFov > 1.f ? headFov : fovY) * 3.14159f / 360.f), n = 0.05f, fz = 200.f;
    float P[16] = {t / aspect, 0, 0, 0, 0, t, 0, 0, 0, 0, (fz + n) / (n - fz), -1, 0, 0, 2 * fz * n / (n - fz), 0};
    float up0[3] = {0, 0, 1};
    float hf[3] = {camFwd[0], camFwd[1], camFwd[2]};
    if (head) {   // Cardboard: взгляд камеры меню поворачивается вместе с головой (рыскание вокруг Z, тангаж к верху)
        float cy = cosf(headYaw), sy = sinf(headYaw);
        float x = hf[0] * cy - hf[1] * sy, y = hf[0] * sy + hf[1] * cy; hf[0] = x; hf[1] = y;
        float hl = sqrtf(hf[0] * hf[0] + hf[1] * hf[1]);
        float p0 = atan2f(hf[2], std::max(hl, 1e-4f)), p = std::max(-1.4f, std::min(1.4f, p0 + headPitch));
        if (hl > 1e-4f) { hf[0] = hf[0] / hl * cosf(p); hf[1] = hf[1] / hl * cosf(p); } hf[2] = sinf(p);
    }
    const float* fw = hf;
    float s[3] = {fw[1] * up0[2] - fw[2] * up0[1], fw[2] * up0[0] - fw[0] * up0[2], fw[0] * up0[1] - fw[1] * up0[0]};
    float sl = sqrtf(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]); if (sl < 1e-4f) { s[0] = 1; s[1] = 0; s[2] = 0; sl = 1; }
    for (float& v : s) v /= sl;
    float u[3] = {s[1] * fw[2] - s[2] * fw[1], s[2] * fw[0] - s[0] * fw[2], s[0] * fw[1] - s[1] * fw[0]};
    const float* e = camPos;
    float V[16] = {s[0], u[0], -fw[0], 0, s[1], u[1], -fw[1], 0, s[2], u[2], -fw[2], 0,
                   -(s[0] * e[0] + s[1] * e[1] + s[2] * e[2]), -(u[0] * e[0] + u[1] * e[1] + u[2] * e[2]), fw[0] * e[0] + fw[1] * e[1] + fw[2] * e[2], 1};
    float VP[16]; mmul(P, V, VP);
    float eyeP[3] = {camPos[0], camPos[1], camPos[2]};
    if (vrVP) { memcpy(VP, vrVP, 64); if (vrEye) memcpy(eyeP, vrEye, 12); }
    if (bg && bg->vertCount) {
        float pl[6][4];
        for (int i = 0; i < 3; i++)
            for (int sg = 0; sg < 2; sg++) {
                float* p = pl[i * 2 + sg];
                for (int k = 0; k < 4; k++) p[k] = VP[k * 4 + 3] + (sg ? -1.f : 1.f) * VP[k * 4 + i];
                float l = sqrtf(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
                for (int k = 0; k < 4; k++) p[k] /= l;
            }
        int dr, tr;
        bg->draw(VP, eyeP, pl, dr, tr);
    }
    if (machineOk) {
        float fog[3] = {0.14f, 0.16f, 0.16f};
        rend.begin(VP, eyeP, fog, 0.02f, 0.4f);
        float I[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        rend.draw(machine, I, pal, 0);
        rend.end();
        // эффекты: по часам меню (draw в VR зовётся на каждый глаз — шаг считаем один раз за кадр)
        if (fxLast < 0) fxLast = time;
        if (time > fxLast) { updateFx(time - fxLast); fxLast = time; }
        drawFx(VP, eyeP);
    }
    if (afterScene && !vrVP) { afterScene(); glViewport(0, 0, vpW > 0 ? vpW : W, H); }
    // окно меню на пластине: плоскость 1x1 (Scale 0.29) или 3x2 (Scale 0.148), лицом к камере
    hits.clear(); lhits.clear(); plateOk = false;
    if (screenPanel && winAlpha>.01f && page>=0 && page<(int)pages.size() && drawOverlay(W,H)) return;
    if (winAlpha > 0.01f && hud && page >= 0 && page < (int)pages.size()) {
        const Page& pg = pages[page];
        float ww = size ? 0.444f : 0.29f, wh = size ? 0.296f : 0.29f;
        float c[3];
        if (attWin >= 0 && boneWin >= 0 && boneWin < (int)machine.sk.names.size()) {
            float W2[16]; mmul(&world[16 * boneWin], atts[attWin].m, W2);
            c[0] = W2[12]; c[1] = W2[13]; c[2] = W2[14];
        } else for (int k = 0; k < 3; k++) c[k] = camPos[k] + camFwd[k] * 1.2f;
        // чуть к камере, чтобы не уйти в пластину
        for (int k = 0; k < 3; k++) c[k] -= fw[k] * 0.01f;
        // разметка (x, y) 0..1 -> c + (x - 0.5) * ww * s + (y - 0.5) * wh * u
        float M[16] = {s[0] * ww, s[1] * ww, s[2] * ww, 0, u[0] * wh, u[1] * wh, u[2] * wh, 0, 0, 0, 0, 0,
                       c[0] - 0.5f * (ww * s[0] + wh * u[0]), c[1] - 0.5f * (ww * s[1] + wh * u[1]), c[2] - 0.5f * (ww * s[2] + wh * u[2]), 1};
        float MVP[16]; mmul(VP, M, MVP);
        memcpy(plateM, M, 64); plateOk = true;
        glDisable(GL_DEPTH_TEST); glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        const float A = winAlpha;
        // шум при появлении (menu_window_*_big_noise) и сам фон окна
        if (A < 0.999f) {
            char nz[40]; snprintf(nz, sizeof nz, "menu_window_2x3_big_nojz_%d", 1 + (int)(time * 20) % 4);
            hud->panelSprite(MVP, nz, 0.5f, 0.5f, 0.97f, 1, 1, 1, (1 - A) * 0.8f, 0.97f);
        }
        hud->panelSprite(MVP, size ? "menu_window_2x3" : "menu_window_1x1", 0.5f, 0.5f, 1.f, 1, 1, 1, A, 1.f);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE);
        hud->panelSprite(MVP, size ? "menu_window_2x3_blenda" : "menu_window_1x1_blenda", 0.5f, 0.5f, 1.f, 1, 1, 1, A * (0.25f + 0.1f * sinf(time * 3)), 1.f);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        // текст: плоскость окна вытянута (ww x wh), поэтому шрифт рисуем в своей матрице с одинаковым масштабом осей
        float Mt[16] = {s[0] * ww, s[1] * ww, s[2] * ww, 0, u[0] * ww, u[1] * ww, u[2] * ww, 0, 0, 0, 0, 0,
                        M[12], M[13], M[14], 1};
        float TMVP[16]; mmul(VP, Mt, TMVP);
        float yScale = wh / ww;   // единица по y в текстовой матрице
        float top = 0.86f, bottom = 0.1f;
        if (!pg.title.empty()) {
            font.draw(TMVP, pg.title, 0.5f, 0.93f * yScale + 0.075f * (fontK - 1) * 0.35f, 0.075f * fontK, 0.75f, 0.95f, 1.0f, A, 1);
            top = 0.76f;
        }
        if (!pg.sub.empty()) {   // оригинал: строка профиля над кнопками, мелко и приглушённо
            font.draw(TMVP, pg.sub, 0.5f, 0.92f * yScale, 0.04f * fontK, 0.55f, 0.8f, 0.9f, A * 0.85f, 1);
            top = std::min(top, 0.84f);
        }
        int n = (int)pg.items.size();
        bool anyHalf = false; for (auto& it : pg.items) anyHalf |= it.half || it.kind;
        int cols = (size && n > 6 && !anyHalf) ? 2 : 1;
        // строка каждого пункта (пара half — одна строка)
        std::vector<int> rowOf(n); std::vector<int> halfIdx(n, -1);
        { int r = -1; for (int i = 0; i < n; i++) {
            if (pg.items[i].half && i > 0 && pg.items[i - 1].half && halfIdx[i - 1] == 0) { rowOf[i] = r; halfIdx[i] = 1; }
            else { rowOf[i] = ++r; halfIdx[i] = pg.items[i].half ? 0 : -1; }
          } }
        int rows = cols > 1 ? (n + cols - 1) / cols : (n ? rowOf[n - 1] + 1 : 0);
        float step = std::min(0.13f, (top - bottom) / std::max(1, rows));
        float th = std::min(size ? 0.06f : 0.085f, step * yScale * 0.8f);
        for (int i = 0; i < n; i++) {
            const Item& it = pg.items[i];
            int col = cols > 1 ? i / rows : (halfIdx[i] > 0 ? 1 : 0), row = cols > 1 ? i % rows : rowOf[i];
            bool split = cols > 1 || halfIdx[i] >= 0;
            bool pair = cols == 1 && halfIdx[i] >= 0;   // пара в узком окне: в ширину одной обычной кнопки
            float cx = pair ? (col == 0 ? 0.3f : 0.7f) : split ? (col == 0 ? 0.27f : 0.73f) : 0.5f;
            float cy = top - (row + 0.5f) * step;   // в долях высоты окна
            if (cols == 1 && n > 2 && i == n - 1) cy = bottom + step * 0.5f;   // оригинал: «Назад»/«Выход» прижат к низу окна
            bool h = i == hot && hotT > 0;
            float al = A * (it.enabled ? 1.f : 0.3f);
            float r = h ? 1.f : 0.75f, g = h ? 1.f : 0.95f, b = 1.f;   // оригинал: светлый бирюзовый текст
            if (it.id == -1) { r = 0.55f; g = 0.85f; b = 1.f; al = A * 0.9f; }
            // кнопка — голубой полупрозрачный прямоугольник с рамкой, между кнопками зазор
            if (it.id != -1) {
                float bw = pair ? 0.385f : split ? 0.44f : 0.8f, bh = step * 0.8f, bt = 0.006f;
                float fa = A * (it.enabled ? (h ? 0.22f : 0.03f) : 0.0f), la = A * (it.enabled ? (h ? 0.95f : 0.6f) : 0.3f);
                const char* SOL = "crosshair_4x4_pixel_solid";
                hud->panelSprite(MVP, SOL, cx, cy, bh, 0.2f, 0.65f, 0.9f, fa, bw);
                glBlendFunc(GL_SRC_ALPHA, GL_ONE);
                hud->panelSprite(MVP, SOL, cx, cy + bh / 2, bt * (wh > 0 ? ww / wh : 1), 0.4f, 0.85f, 1.f, la, bw);
                hud->panelSprite(MVP, SOL, cx, cy - bh / 2, bt * (wh > 0 ? ww / wh : 1), 0.4f, 0.85f, 1.f, la, bw);
                hud->panelSprite(MVP, SOL, cx - bw / 2, cy, bh, 0.4f, 0.85f, 1.f, la, bt);
                hud->panelSprite(MVP, SOL, cx + bw / 2, cy, bh, 0.4f, 0.85f, 1.f, la, bt);
                glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            }
            float tth = pair ? th * 0.72f : th;
            auto txtY = [&](float hh) { return (cy + hh / yScale * 0.5f) * yScale + hh * (fontK - 1) * 0.5f; };
            if (it.kind == 0) font.draw(TMVP, it.text, cx, txtY(tth), tth * fontK, r, g, b, al, 1);
            else {   // строка настройки: название слева, справа ползунок / галочка / выбор
                float sh = tth * 0.8f, bh = step * 0.8f;
                sh *= std::min(1.f,.355f/std::max(.001f,font.width(it.text,sh*fontK)));
                font.draw(TMVP, it.text, 0.13f, txtY(sh), sh * fontK, r, g, b, al, 0);
                const char* SOL = "crosshair_4x4_pixel_solid";
                float lr = 0.4f, lg = 0.85f, lb = 1.f, la = A * (h ? 1.f : 0.75f), asp = wh > 0 ? ww / wh : 1;
                if (it.kind == 1) {
                    float x0 = 0.5f, x1 = 0.76f, xv = x0 + (x1 - x0) * it.val;
                    hud->panelSprite(MVP, SOL, (x0 + x1) * 0.5f, cy, bh * 0.22f, 0.1f, 0.3f, 0.4f, A * 0.8f, x1 - x0);    // жёлоб
                    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
                    hud->panelSprite(MVP, SOL, (x0 + xv) * 0.5f, cy, bh * 0.22f, lr, lg, lb, la * 0.8f, std::max(0.002f, xv - x0));   // заполнено
                    hud->panelSprite(MVP, SOL, xv, cy, bh * 0.6f, 0.8f, 1.f, 1.f, la, 0.012f);                               // бегунок
                    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
                    font.draw(TMVP, it.vtext, 0.83f, txtY(sh), sh * fontK, r, g, b, al, 1);
                } else if (it.kind == 2) {
                    float bx = 0.82f, s0 = bh * 0.55f, sw = s0 / asp, bt = 0.004f;
                    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
                    hud->panelSprite(MVP, SOL, bx, cy + s0 / 2, bt * asp, lr, lg, lb, la, sw);
                    hud->panelSprite(MVP, SOL, bx, cy - s0 / 2, bt * asp, lr, lg, lb, la, sw);
                    hud->panelSprite(MVP, SOL, bx - sw / 2, cy, s0, lr, lg, lb, la, bt);
                    hud->panelSprite(MVP, SOL, bx + sw / 2, cy, s0, lr, lg, lb, la, bt);
                    if (it.val > 0.5f) hud->panelSprite(MVP, SOL, bx, cy, s0 * 0.55f, 0.6f, 1.f, 1.f, la, sw * 0.55f);   // отмечено
                    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
                } else {
                    std::string value=it.kind==4?it.vtext:"<  " + it.vtext + "  >";
                    float vh=sh*std::min(1.f,.35f/std::max(.001f,font.width(value,sh*fontK)));
                    bool waiting = binding>=0 && it.id==90+binding;
                    font.draw(TMVP, value, 0.7f, txtY(vh), vh * fontK, waiting?1.f:r, waiting?.68f:g, waiting?.25f:b, al, 1);
                }
            }
            // прямоугольник касания на экране
            float colW = pair ? 0.4f : split ? 0.46f : 0.9f;
            float corners[4][2] = {{cx - colW / 2, cy - step / 2}, {cx + colW / 2, cy - step / 2}, {cx - colW / 2, cy + step / 2}, {cx + colW / 2, cy + step / 2}};
            lhits.push_back(Hit{cx - colW / 2, cy - step / 2, cx + colW / 2, cy + step / 2, i});
            Hit ht{1e9f, 1e9f, -1e9f, -1e9f, i};
            bool okc = true;
            for (auto& cc : corners) {
                float x = MVP[0] * cc[0] + MVP[4] * cc[1] + MVP[12], y = MVP[1] * cc[0] + MVP[5] * cc[1] + MVP[13], w = MVP[3] * cc[0] + MVP[7] * cc[1] + MVP[15];
                if (w <= 1e-4f) { okc = false; break; }
                float sx = (x / w * 0.5f + 0.5f) * W, sy = (1 - (y / w * 0.5f + 0.5f)) * H;
                ht.x0 = std::min(ht.x0, sx); ht.x1 = std::max(ht.x1, sx); ht.y0 = std::min(ht.y0, sy); ht.y1 = std::max(ht.y1, sy);
            }
            if (okc) hits.push_back(ht);
        }
        glEnable(GL_DEPTH_TEST);
    }
}

bool Menu::attWorld(const char* name, float* out) const {
    for (const Att& at : atts) {
        if (at.name != name || at.bone < 0 || 16 * (size_t)(at.bone + 1) > world.size()) continue;
        float W2[16]; mmul(&world[16 * at.bone], at.m, W2);
        out[0] = W2[12]; out[1] = W2[13]; out[2] = W2[14];
        return true;
    }
    return false;
}

static float frand01() { return (float)(rand() % 10000) / 10000.f; }

// fx_sparks_menu_machine: цикл 1 с, всплески 0..0.1 и 0.5..0.6 (spawnCurve), до 100 искр, жизнь 4 с, гравитация -5,
// разлёт по местным осям ±0.25; цвет белый -> к концу оранжево-красный; мерцающий оранжевый свет (AttenuationEnd 4)
// fx_menu_machine_dust: пылинки в коробке 1 x 0.5 x 1 вокруг машины, медленно плавают, жизнь 2..5 с
void Menu::updateFx(float dt) {
    if (!machineOk || dt <= 0) return;
    dt = std::min(dt, 0.1f);
    fxT += dt;
    // всплески редкие и случайные (пользователь: в оригинале искры «иногда появляются», а не идут ровно):
    // раз в 1.5..5 с — короткий выброс 0..0.1 и 0.5..0.6 с по spawnCurve
    static float nextBurst = 1.f, burstT = -1.f;
    if (burstT < 0 && fxT >= nextBurst) burstT = 0;
    float cyc = burstT >= 0 ? burstT : 1.f;
    if (burstT >= 0) { burstT += dt; if (burstT > 1.f) { burstT = -1.f; nextBurst = fxT + 1.5f + frand01() * 3.5f; } }
    bool burst = (cyc < 0.1f) || (cyc >= 0.5f && cyc < 0.6f);
    const char* src[2] = {"sparks_top", "sparks_back"};
    int nSpark = 0; for (const MPart& q : mparts) nSpark += q.kind == 0;
    for (int e = 0; e < 2; e++) {
        float o[3]; if (!attWorld(src[e], o)) continue;
        if (burst && nSpark < 200) {
            int n = 1 + (int)(dt * 300.f) + (frand01() < 0.5f);
            for (int i = 0; i < n; i++) {
                MPart q; q.kind = 0;
                q.p[0] = o[0]; q.p[1] = o[1]; q.p[2] = o[2] + (frand01() - 0.5f) * 0.25f;
                q.v[0] = (frand01() - 0.5f) * 0.5f; q.v[1] = (frand01() - 0.5f) * 0.5f; q.v[2] = frand01() * 0.25f;
                q.life = q.max = 1.5f + frand01() * 2.5f;
                q.size = 0.03f * (0.5f + frand01());
                mparts.push_back(q); nSpark++;
            }
        }
        if (bg && e == 0) {   // свет искр: 0.5..1 по той же кривой
            float k = burst ? 1.f : (cyc >= 0.6f && cyc < 0.8f ? 1.f - (cyc - 0.6f) / 0.2f * 0.5f : 0.5f);
            float c[3] = {0.96f * k * 1.2f, 0.49f * k * 1.2f, 0.21f * k * 1.2f};
            bg->setDyn(1, o, c, 4.f);
        }
    }
    float root[3];
    if (attWorld("root_attachment", root)) {
        int nDust = 0; for (const MPart& q : mparts) nDust += q.kind == 1;
        while (nDust < 70) {
            MPart q; q.kind = 1;
            q.p[0] = root[0] + (frand01() - 0.5f) * 3.f; q.p[1] = root[1] + (frand01() - 0.5f) * 2.f; q.p[2] = root[2] + frand01() * 2.2f;
            for (float& v : q.v) v = (frand01() - 0.5f) * 0.05f;
            q.life = q.max = 2.f + frand01() * 3.f;
            q.size = 0.004f * (0.8f + frand01() * 0.4f) * 2.f;
            mparts.push_back(q); nDust++;
        }
    }
    // пар (fx_steam_menu_bottom на steam_floor, fx_steam_menu_fan на steam_fan_back): p_smoke_pi, жизнь 5..8 с,
    // размер 0.5 -> 1 (x1 и x1.5), альфа 0.15/0.1 с быстрым нарастанием, тёплый серый 0xFF645E48, медленно вверх с затуханием
    const char* stS[2] = {"steam_floor", "steam_fan_back"};
    for (int e = 0; e < 2; e++) {
        float o[3]; if (!steamTex || !attWorld(stS[e], o)) continue;
        steamAcc[e] += dt * (e == 0 ? 3.f : 2.f);
        while (steamAcc[e] >= 1.f) {
            steamAcc[e] -= 1.f;
            MPart q; q.kind = 2;
            float bx = e == 0 ? 0.5f : 0.7f, bz = e == 0 ? 2.f : 0.7f;
            q.p[0] = o[0] + (frand01() - 0.5f) * bx; q.p[1] = o[1] + (frand01() - 0.5f) * bz * 0.5f; q.p[2] = o[2];
            q.v[0] = (frand01() - 0.5f) * 0.15f; q.v[1] = (frand01() - 0.5f) * 0.15f; q.v[2] = (e == 0 ? 0.75f : 1.0f) * (0.6f + frand01() * 0.4f);
            q.life = q.max = 5.f + frand01() * 3.f;
            q.size = (e == 0 ? 1.f : 1.5f) * (0.75f + frand01() * 0.5f);
            q.rot = frand01() * 6.283f; q.rs = (frand01() - 0.5f) * (e == 0 ? 1.f : 2.f);
            mparts.push_back(q);
        }
    }
    // электричество (fx_menu_machine_electricity на electricity_02): разряды p_bird_lightning по 0.5..0.75 с,
    // мерцающий голубой свет (0.61, 0.78, 1), FlickerSpeed 60
    eleT += dt;
    { static int dbg = 0; float a[3], b[3], c[3];
      if (dbg++ == 120 && attWorld("steam_floor", a) && attWorld("electricity_02", b) && attWorld("electricity_01", c))
          LOGI("menu fx: steam_floor %.2f %.2f %.2f, ele02 %.2f %.2f %.2f, ele01 %.2f %.2f %.2f, cam %.2f %.2f %.2f fwd %.2f %.2f %.2f, steam parts %d",
               a[0], a[1], a[2], b[0], b[1], b[2], c[0], c[1], c[2], camPos[0], camPos[1], camPos[2], camFwd[0], camFwd[1], camFwd[2],
               (int)std::count_if(mparts.begin(), mparts.end(), [](const MPart& q) { return q.kind == 2; })); }
    static const bool eleDbg = getenv("HR_MENUELE") != nullptr;   // отладка: разряд всегда
    if (eleDbg && eleOn <= 0) eleOn = 0.6f;
    if (eleOn > 0) { eleOn -= dt; if (fmodf(eleT, 0.05f) < dt) eleSeed = (unsigned)rand(); }
    else if (eleT >= eleNext) { eleOn = 0.5f + frand01() * 0.25f; eleNext = eleT + eleOn + 1.f + frand01() * 3.f; }
    if (bg) {
        float o[3];
        if (attWorld("electricity_02", o)) {
            float fl = eleOn > 0 ? 0.5f + 0.5f * sinf(eleT * 60.f * 6.283f) * frand01() + 0.5f : 0.f;
            float c[3] = {0.61f * fl * 1.5f, 0.78f * fl * 1.5f, 1.f * fl * 1.5f};
            bg->setDyn(2, o, c, 2.5f);
        }
    }
    for (MPart& q : mparts) {
        q.life -= dt;
        if (q.kind == 2) { float dmp = expf(-0.5f * dt); for (float& v : q.v) v *= dmp; q.rot += q.rs * dt; }
        if (q.kind == 0) q.v[2] -= 5.f * dt;
        for (int k = 0; k < 3; k++) q.p[k] += q.v[k] * dt;
    }
    mparts.erase(std::remove_if(mparts.begin(), mparts.end(), [](const MPart& q) { return q.life <= 0; }), mparts.end());
}

void Menu::drawFx(const float* VP, const float* eye) {
    if (!hud) return;
    glEnable(GL_DEPTH_TEST); glDepthMask(GL_FALSE); glEnable(GL_BLEND);
    const char* SOL = "crosshair_4x4_pixel_solid";
    // пар — обычным смешиванием, повёрнутые квадраты к камере
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    for (const MPart& q : mparts) {
        if (q.kind != 2) continue;
        float t = 1.f - q.life / q.max;
        float toE[3] = {eye[0] - q.p[0], eye[1] - q.p[1], eye[2] - q.p[2]};
        float el = sqrtf(toE[0] * toE[0] + toE[1] * toE[1] + toE[2] * toE[2]); if (el < 0.05f) continue;
        for (float& v : toE) v /= el;
        float sx[3] = {toE[1], -toE[0], 0}; float sl = sqrtf(sx[0] * sx[0] + sx[1] * sx[1]); if (sl < 1e-4f) continue;
        for (float& v : sx) v /= sl;
        float uy[3] = {toE[1] * sx[2] - toE[2] * sx[1], toE[2] * sx[0] - toE[0] * sx[2], toE[0] * sx[1] - toE[1] * sx[0]};
        float sz = q.size * (0.5f + 0.5f * t), c = cosf(q.rot), s = sinf(q.rot);
        float ax[3], ay[3];
        for (int k = 0; k < 3; k++) { ax[k] = (sx[k] * c + uy[k] * s) * sz; ay[k] = (uy[k] * c - sx[k] * s) * sz; }
        float a = (t < 0.058f ? t / 0.058f * 0.94f : 0.94f * (1.f - (t - 0.058f) / 0.942f)) * (q.size > 1.3f ? 0.1f : 0.15f);
        float M[16] = {ax[0], ax[1], ax[2], 0, ay[0], ay[1], ay[2], 0, 0, 0, 0, 0,
                       q.p[0] - 0.5f * (ax[0] + ay[0]), q.p[1] - 0.5f * (ax[1] + ay[1]), q.p[2] - 0.5f * (ax[2] + ay[2]), 1};
        float MVP[16]; mmul(VP, M, MVP);
        hud->quadTex(MVP, steamTex, 0.39f * 1.6f, 0.37f * 1.6f, 0.28f * 1.6f, a);
    }
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    // разряд: ломаная от electricity_02 к electricity_01, форма меняется каждые 0.05 с
    float e0[3], e1[3];
    if (eleOn > 0 && attWorld("electricity_02", e0)) {
        unsigned sd = eleSeed;
        auto rr = [&]() { sd = sd * 1103515245u + 12345u; return ((sd >> 16) & 0x7fff) / 32767.f - 0.5f; };
        bool to1 = attWorld("electricity_01", e1);
        float dd = to1 ? sqrtf((e1[0] - e0[0]) * (e1[0] - e0[0]) + (e1[1] - e0[1]) * (e1[1] - e0[1]) + (e1[2] - e0[2]) * (e1[2] - e0[2])) : 9.f;
        if (!to1 || dd > 2.f || dd < 0.02f) { for (int k = 0; k < 3; k++) e1[k] = e0[k] + rr() * 0.5f; e1[2] = e0[2] - 0.2f; dd = 0.4f; }
        const int N = 10; float pts[N + 1][3];
        for (int i = 0; i <= N; i++) {
            float f = (float)i / N, j = (i == 0 || i == N) ? 0.f : dd * 0.12f;
            for (int k = 0; k < 3; k++) pts[i][k] = e0[k] + (e1[k] - e0[k]) * f + rr() * j;
        }
        for (int pass = 0; pass < 2; pass++)
            for (int i = 0; i < N; i++) {
                float d[3] = {pts[i + 1][0] - pts[i][0], pts[i + 1][1] - pts[i][1], pts[i + 1][2] - pts[i][2]};
                float mid[3] = {(pts[i][0] + pts[i + 1][0]) * 0.5f, (pts[i][1] + pts[i + 1][1]) * 0.5f, (pts[i][2] + pts[i + 1][2]) * 0.5f};
                float toE[3] = {eye[0] - mid[0], eye[1] - mid[1], eye[2] - mid[2]};
                float sx[3] = {d[1] * toE[2] - d[2] * toE[1], d[2] * toE[0] - d[0] * toE[2], d[0] * toE[1] - d[1] * toE[0]};
                float sl = sqrtf(sx[0] * sx[0] + sx[1] * sx[1] + sx[2] * sx[2]); if (sl < 1e-6f) continue;
                float w = pass ? 0.008f : 0.035f;
                float ax[3], ay[3]; for (int k = 0; k < 3; k++) { ax[k] = sx[k] / sl * w; ay[k] = d[k]; }
                float M[16] = {ax[0], ax[1], ax[2], 0, ay[0], ay[1], ay[2], 0, 0, 0, 0, 0,
                               pts[i][0] - 0.5f * ax[0], pts[i][1] - 0.5f * ax[1], pts[i][2] - 0.5f * ax[2], 1};
                float MVP[16]; mmul(VP, M, MVP);
                hud->panelSprite(MVP, SOL, 0.5f, 0.5f, 1.f, pass ? 0.85f : 0.45f, pass ? 0.95f : 0.65f, 1.f, pass ? 1.f : 0.35f, 1.f);
            }
    }
    for (const MPart& q : mparts) {
        if (q.kind == 2) continue;
        float t = 1.f - q.life / q.max;   // 0..1 жизни
        float toE[3] = {eye[0] - q.p[0], eye[1] - q.p[1], eye[2] - q.p[2]};
        float el = sqrtf(toE[0] * toE[0] + toE[1] * toE[1] + toE[2] * toE[2]); if (el < 1e-3f) continue;
        for (float& v : toE) v /= el;
        float ax[3], ay[3], r, g, b, a;
        if (q.kind == 0) {   // искра: полоска вдоль скорости (motionDeformScale), белая -> оранжевая
            float vl = sqrtf(q.v[0] * q.v[0] + q.v[1] * q.v[1] + q.v[2] * q.v[2]);
            float d[3] = {0, 0, -1}; if (vl > 1e-3f) for (int k = 0; k < 3; k++) d[k] = q.v[k] / vl;
            float len = std::min(0.12f, q.size + vl * 0.01f);
            float sx[3] = {d[1] * toE[2] - d[2] * toE[1], d[2] * toE[0] - d[0] * toE[2], d[0] * toE[1] - d[1] * toE[0]};
            float sl = sqrtf(sx[0] * sx[0] + sx[1] * sx[1] + sx[2] * sx[2]); if (sl < 1e-4f) continue;
            for (int k = 0; k < 3; k++) { ax[k] = sx[k] / sl * q.size * 0.35f; ay[k] = d[k] * len; }
            // colorBase 0xFFFFA065 (оранжевый) * кривая цвета (белый -> 1, 0.44, 0.37)
            r = 1.f; g = 0.63f * (t < 0.5f ? 1.f : 1.f - (t - 0.5f) * 1.1f); b = 0.4f * (t < 0.5f ? 1.f : 1.f - (t - 0.5f) * 1.26f);
            a = t < 0.05f ? t / 0.05f : 1.f;
            a *= std::min(1.f, q.life * 2.f);
        } else {   // пылинка: квадратик к камере, мерцает по кривой альфы
            float up0[3] = {0, 0, 1};
            float sx[3] = {up0[1] * toE[2] - up0[2] * toE[1], up0[2] * toE[0] - up0[0] * toE[2], up0[0] * toE[1] - up0[1] * toE[0]};
            float sl = sqrtf(sx[0] * sx[0] + sx[1] * sx[1] + sx[2] * sx[2]); if (sl < 1e-4f) continue;
            for (float& v : sx) v /= sl;
            float uy[3] = {toE[1] * sx[2] - toE[2] * sx[1], toE[2] * sx[0] - toE[0] * sx[2], toE[0] * sx[1] - toE[1] * sx[0]};
            float ds = steamTex ? q.size * 3.f : q.size;   // мягкое пятнышко (текстура дыма с прозрачными краями), а не квадрат
            for (int k = 0; k < 3; k++) { ax[k] = sx[k] * ds; ay[k] = uy[k] * ds; }
            r = 0.78f; g = 0.72f; b = 0.6f;
            a = 0.5f * (t < 0.06f ? t / 0.06f : t < 0.4f ? 1.f : t < 0.5f ? 1.f - (t - 0.4f) * 10.f : t < 0.6f ? (t - 0.5f) * 10.f : t < 0.84f ? 1.f : (1.f - t) / 0.16f);
        }
        float M[16] = {ax[0], ax[1], ax[2], 0, ay[0], ay[1], ay[2], 0, 0, 0, 0, 0,
                       q.p[0] - 0.5f * (ax[0] + ay[0]), q.p[1] - 0.5f * (ax[1] + ay[1]), q.p[2] - 0.5f * (ax[2] + ay[2]), 1};
        float MVP[16]; mmul(VP, M, MVP);
        if (q.kind == 1 && steamTex) hud->quadTex(MVP, steamTex, r, g, b, std::max(0.f, a) * 0.7f);
        else hud->panelSprite(MVP, SOL, 0.5f, 0.5f, 1.f, r, g, b, std::max(0.f, a), 1.f);
    }
    glDepthMask(GL_TRUE);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

void Menu::destroy() {
    if(panelProgram) glDeleteProgram(panelProgram);
    if(panelVAO) glDeleteVertexArrays(1,&panelVAO);
    if(panelVBO) glDeleteBuffers(1,&panelVBO);
    panelProgram=panelVAO=panelVBO=0;
    panelFailed=false;
    if (mix && ambVoice) mix->stopVoice(ambVoice);
    ambVoice = 0;
    if (mix && musicVoice) mix->stopVoice(musicVoice,0.f);
    musicVoice = 0; inMenu = false;
    cancelMusic = true;
    if (musicThread.joinable()) musicThread.join();
    if (bg) { bg->destroy(); bg.reset(); }
    machine.destroy(); machineOk = false;
    rend.destroy();
    font.destroy();
}
