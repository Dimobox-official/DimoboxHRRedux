// HR Redux Mobile — главное меню как в Redux: 3D-машина data/items/menu_machine (скрипты misc/main_menu.nut,
// misc/main_menu_lights.nut, main/managers/menumanager.nut). Камера сидит на кости "camera" машины; окно меню
// выезжает на одной из пластин (Show_0_N / Show_1_N), на нём — пункты меню шрифтом anderson_rus и строки из
// localisation_unicode/ru/original/ui.uni. Звуки: gui_sfx / gui_sfx_comp (FSB5), menu_machine (FSB4). Автор: dimobox
#pragma once
#include "campaign_progress.h"
#include <functional>
#include <array>
#include <atomic>
#include <memory>
#include <thread>
#include <string>
#include <vector>
#include "archive.h"
#include <android/asset_manager.h>
#include "audio.h"
#include "font.h"
#include "level.h"
#include "skinned.h"

class Hud;

struct MenuAction {
    enum Type { None, StartLevel, Exit, Resume, OpenUrl } type = None;
    int level = 0;
    bool fromCheckpoint = false;
    const char* url = nullptr;   // OpenUrl: ссылка автора
};

struct LookSettings {
    bool enabled = true;
    float ambientGain = 1.f, sunGain = 1.f, lightGain = 1.f;
    float emissiveGain = 1.f, specularGain = 1.f, fogGain = 1.f;
    float temperature = 0.f, tint = 0.f, vibrance = 0.f, gamma = 1.f;
    float shadows = 0.f, highlights = 0.f;
    float aberration = 0.f, distortion = 0.f, softGlow = 0.f, grainAmount = 0.f;
    float vignetteRadius = .5f, vignetteSoftness = .5f;
};

struct DebugFlags { bool god = false, infAmmo = false, noEnemies = false; float sens = 1.f; int lang = 0; /* 0 — русский, 1 — English */
                    bool unlockAll = false; // временно, без записи в menu.cfg
                    float fov = 70.f, gunFov = 58.f; /* угол обзора камеры и оружия, градусы */
                    bool vibro = true; /* вибрация при уроне и взрывах */ bool nmaps = true; /* карты нормалей и блики */
                    // графика: доля разрешения 3D, свечение, дальность (0 близко, 1 средне, 2 далеко), динамический свет,
                    // частицы и следы (0 мало, 1 много), ореолы ламп
                    float rscale =
#ifdef HR_PC
                        1.0f;   // PC: полное разрешение
#else
                        0.7f;
#endif
                     bool bloom = true; int dist = 1; bool dlights = true; int fx = 1; bool flares = true; bool cardboard = false;
                     int shadowMode = 2, targetFps = 0;
                     bool detail = true, reflection = true, grain = true, vignette = true;
                     float sharpness = 0, exposure = 1, saturation = 1;
                     float wetness = 0, ripple = .5f, reflectGain = 1, drops = 0, glow = 1;
                     float ao = 0, ssr = 0;
                     bool fxaa = false;
                     bool texUpscale = false, vsync = true, lowCostWet = false;
                     int aniso = 1, fpsLimit = 0;
                     float contrast = 1.f, vignetteAmount = 0.f;
                     LookSettings look;
                     float cameraBob = 1.f, cameraRoll = 1.f, cameraShake = 1.f, cameraSpeedFov = 1.f;
                     void resetGraphics() {
                         // Keep input, gameplay, camera and headset settings intact.
                         const DebugFlags defaults{};
                         nmaps = defaults.nmaps; rscale = defaults.rscale; bloom = defaults.bloom;
                         dist = defaults.dist; dlights = defaults.dlights; fx = defaults.fx; flares = defaults.flares;
                         shadowMode = defaults.shadowMode; targetFps = defaults.targetFps;
                         detail = defaults.detail; reflection = defaults.reflection;
                         grain = defaults.grain; vignette = defaults.vignette;
                         sharpness = defaults.sharpness; exposure = defaults.exposure; saturation = defaults.saturation;
                         wetness = defaults.wetness; ripple = defaults.ripple; reflectGain = defaults.reflectGain;
                         drops = defaults.drops; glow = defaults.glow; ao = defaults.ao; ssr = defaults.ssr;
                         fxaa = defaults.fxaa; contrast = defaults.contrast; vignetteAmount = defaults.vignetteAmount;
                         texUpscale = defaults.texUpscale; vsync = defaults.vsync;
                         aniso = defaults.aniso; fpsLimit = defaults.fpsLimit;
                         look = defaults.look;
                         lowCostWet = false;
                     }
                     void atomPreset() {
                         preset(0); lowCostWet = true; reflection = true;
                         wetness = .65f; ripple = 0.f;
                     }
                     void rainPreset() {
                         preset(2); wetness=.78f; ripple=.7f; reflectGain=1.15f; drops=.42f;
                         sharpness=.2f; ao=.55f; ssr=.5f; exposure=1.15f;
                         fxaa = true; contrast = 1.03f; vignetteAmount = .12f;
                         look.temperature = -.08f; look.vibrance = .12f; look.highlights = -.08f;
                         look.emissiveGain = 1.05f; look.softGlow = .08f;
                     }
                     void preset(int i) {
                         look = LookSettings{};
                         lowCostWet = false;
                         fxaa = false; contrast = 1.f; vignetteAmount = 0.f;
                         texUpscale = i == 2; aniso = i == 2 ? 8 : 1;
                         rscale = i == 0 ? 0.6f : i == 1 ? 0.8f : 1.f;
                         ao = i == 2 ? .35f : 0; ssr = 0;
                         dist = i; shadowMode = i == 0 ? 0 : i == 1 ? 1 : 3;
                         targetFps = i == 0 ? 30 : i == 1 ? 60 : 0;
                         fx = i > 0; bloom = nmaps = dlights = flares = detail = reflection = i > 0;
                         vignette = i > 0; grain = false; sharpness = i == 1 ? .3f : 0.f;
                         exposure = saturation = 1;
                         wetness = drops = 0; reflectGain = glow = 1; ripple = .5f;
                     }
                     float cbIpd = 69.f, cbLens = 0.3f, cbFov = 90.f; };   // Cardboard: расстояние между линзами (мм), сила коррекции линз, обзор   // cardboard — VR-режим телефона (очки Cardboard)

struct ControlSettings {
    ControlSettings();
    std::array<int,12> keys;
    float vertical = 1.f, deadZone = .15f;
    int sprint = 0; // 0 hold, 1 toggle, 2 automatic
    bool invert = false;
    float yFactor() const { return invert ? -vertical : vertical; }
    int gameKey(int physical) const;
    std::string keyName(int action) const;
};

class Menu {
public:
    hr::Progress campaign;
    int savedLevel() const;
    ControlSettings controls;
    bool captureKey(int code, bool first);
    bool init(const Archives& A, Mixer* mixer, Hud* hud, const std::vector<std::string>& levels);
    void destroy();
    void enter(bool canResume = false); // вернуться в меню (из игры); canResume — уровень на паузе, «Продолжить игру» доступно
    MenuAction update(float dt);
    void draw(int W, int H, const float* vrVP = nullptr, const float* vrEye = nullptr);   // VR: матрица и точка глаза
    // VR: луч контроллера (мир меню) -> пункт под лучом (подсветка), точка на окне; click — выбрать
    int pick(const float* o, const float* d, bool click, float* hitP);
    const float* viewPos() const { return camPos; }
    const float* viewFwd() const { return camFwd; }
    void tap(float x, float y, int pointer, float screenX); // x с поправкой Cardboard, screenX — исходная координата
    void dragSlider(int pointer, float screenX);
    void finishSlider(int pointer = -1);
    void hover(float x, float y);       // мышь без нажатия: подсветка пункта
    const char* urlReq = nullptr;       // ссылка, которую надо открыть (забирает main)
    void key(int k);                    // клавиатура: 1 вверх, 2 вниз, 3 выбрать, 4 назад, 5 влево, 6 вправо
    float optGet(int id) const;         // ползунки настроек: значение 0..1
    void optSet(int id, float v);       // и установка (с шагом); после — пересборка страниц и сохранение
    float loadProgress() const { return progress; }
    DebugFlags flags;
    AAssetManager* assets = nullptr;   // шрифт меню (Teko + кириллица) лежит в assets/fonts
    std::string cfgPath;               // файл настроек (язык, чувствительность)
    void storyCue(bool opening);
    const Pcm* storyVoice(const std::string& reference);
    Font& uiFont() { return font; }
    // экран загрузки пишет тем же шрифтом
    float uiFontK() const { return fontK; }
    std::string text(const std::string& key, const char* def) const { return str(key, def); }
    void loadLevelText(const std::string& levelName);
    void refresh() { int k = page; buildPages(); page = k; }   // пересобрать подписи (галочки) после смены настроек снаружи
    bool previewLook() const;
    void store() { saveCfg(); }
    Level* bgLevel() { return bg && bg->vertCount ? bg.get() : nullptr; }
    std::function<void()> afterScene;
    int vpW = 0;
    bool head = false; float headYaw = 0, headPitch = 0, headFov = 0;   // Cardboard: поворот головы (гироскоп) и обзор вокруг камеры меню   // Cardboard: ширина области вывода (буфер глаза шире раскладки W) — 0 — как W   // после 3D-сцены, до окна меню (постобработка)
    void openSettings() { activate(4); }
private:
    struct SliderDrag {
        int pointer = -1, option = -1, page = -1, tick = -1;
        float start = 0, width = 1;
        bool dirty = false;
    } slider;
    int binding = -1;
    bool invalidKey = false;
    void saveCfg();
    std::string T(const char* ru, const char* en) const { return flags.lang ? en : ru; }
    struct Item { std::string text; int id; bool enabled = true; bool half = false;
                  uint8_t kind = 0; float val = 0; std::string vtext; };   // kind: 0 кнопка, 1 ползунок (val 0..1), 2 галочка (val 0/1), 3 выбор (vtext)   // half: два подряд — в одну строку (Настройка | Дополнительно)
    struct Page { std::string title; std::vector<Item> items; bool large = false; std::string sub; };   // sub — мелкая строка сверху (профиль)
    const Archives* arch = nullptr;
    Mixer* mix = nullptr;
    Hud* hud = nullptr;
    SoundLib lib;
    std::map<std::string, std::string> voiceNames;
    Sfx sHover, sClick, sFadeIn, sFadeOut, sAmbient, sMachine, sButton, sAccept;
    int ambVoice = 0;
    // музыка меню: music_stream_menu.fsb / menu-music-combined, декодируется в фоне
    std::unique_ptr<Pcm> music; std::thread musicThread; std::atomic<int> musicState{0};   // 0 — грузится, 1 — готова, 2 — нет
    std::atomic<bool> cancelMusic{false};
    int musicVoice = 0; bool inMenu = false;
    std::unique_ptr<Level> bg;
    SkinnedModel machine;
    SkinRenderer rend;
    bool machineOk = false;
    Font font;
    std::vector<std::string> levels;
    std::vector<std::pair<std::string, std::string>> strings[2];   // ключ -> текст (UTF-8): ru, en
    float fontK = 1.f;                                              // поправка размера под высоту букв шрифта
    std::string str(const std::string& key, const char* def) const;
    // анимация машины
    const Clip* clip = nullptr; float clipT = 0; bool clipLoop = false;
    int boneCam = -1, boneWin = -1;
    // точки крепления из menu_machine.hkt (hkaBoneAttachment): окно меню крепится к Attachment_Display_*
    struct Att { std::string name; int bone = -1; float m[16]; };
    std::vector<Att> atts;
    int attWin = -1;
    std::vector<float> world, pal;
    std::vector<Xform> pose;
    float progress = 0, time = 0;
    // меню
    int page = 0, nextPage = -1, plate = 0, size = 0, hot = -1;
    float hotT = 0, winAlpha = 0;
    enum Phase { Startup, Showing, Shown, Hiding } phase = Startup;
    MenuAction pending;
    std::vector<Page> pages;
    void buildPages();
    void play(const std::string& name, bool loop);
    void showPage(int p);
    void activate(int id);
    void sfx(const Sfx& s, float vol);
    // для попадания пальцем: прямоугольники пунктов на экране
    struct Hit { float x0, y0, x1, y1; int idx; float trackX=0, trackWidth=0; };
    bool screenPanel=false, resumeLive=false;
#ifdef HR_PC
public:
    bool testShown() const { return phase==Shown&&winAlpha>.99f&&!hits.empty(); }
    bool testPlate() const { return plateOk&&!screenPanel; }
private:
#endif
    int previewPointer=-1;
    float pageAge=0;
    GLuint panelProgram=0, panelVAO=0, panelVBO=0;
    bool panelFailed=false;
    bool drawOverlay(int width,int height);
    void switchOverlay(int target);
    void selectOverlay(int idx);
    void overlayKey(int k);
    std::vector<Hit> hits;
    std::vector<Hit> lhits;              // те же пункты в разметке окна (0..1) — для луча VR
    float plateM[16]; bool plateOk = false, rayHot = false;   // rayHot — подсветка от луча (клавиатуре не мешает)
    float camPos[3] = {0, -3, 1.2f}, camFwd[3] = {0, 1, 0};
    int camAxis = -1;
    // эффекты сцены (main_menu.nut: fx_sparks_menu_machine[_back] на sparks_top/sparks_back, fx_menu_machine_dust на root_attachment)
    struct MPart { float p[3], v[3], life, max, size; uint8_t kind; float rot = 0, rs = 0; };   // kind: 0 искра, 1 пылинка, 2 пар
    GLuint steamTex = 0;
    float menuEnv = 0.4f;                 // textures: steam (p_smoke_pi)
    float steamAcc[2] = {0, 0}, eleT = 0, eleNext = 0.5f, eleOn = 0; unsigned eleSeed = 1;
    std::vector<MPart> mparts;
    float fxT = 0, fxLast = -1;
    bool attWorld(const char* name, float* out) const;   // точка крепления в мире (поза текущего кадра)
    void updateFx(float dt);
    void drawFx(const float* VP, const float* eye);
};
