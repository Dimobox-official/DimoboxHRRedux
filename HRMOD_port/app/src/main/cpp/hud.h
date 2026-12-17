// HR Redux Mobile — интерфейс игры как в оригинале. Автор: dimobox
// Прицел — на экране; показатели — на 3D-устройстве data/items/hud/hud слева внизу:
//   hud_bars.aix (дуги здоровья, щита, бега, энергии, опыта) на кости main_attachment,
//   hud_stats.aix (иконки и числа) на кости arm02_attachment.
// Спрайты — из атласа animatix/output/menu_windows.hat.
#pragma once
#include <GLES3/gl32.h>
#include <map>
#include <string>
#include <vector>
#include "archive.h"

class Menu;

struct HudState {
    float health = 100, healthMax = 100, shield = 0, shieldMax = 75, hurt = 0, hitMark = 0;
    float energy = 1;        // доля боезапаса текущего оружия 0..1
    float sprint = 1;        // запас бега 0..1
    float xp = 0;            // доля опыта до следующего очка улучшений 0..1
    int ammo = 0;
    bool energyWeapon = false;
    bool katana = false;   // в руках катана: без боезапаса и значка режима
    int weaponIcon = 0;      // режим оружия 0..4: hud_weapon_kin_icon_N / hud_weapon_el_icon_N
    float modeShow = 0;      // >0 — показать название режима (hud_weapon_*_name_N)
    float reload = 1;        // готовность выстрела 0..1 (полосы зарядки в прицелах)
    // сканер M.E.U. режима x-ray (animatix/hud/xray.aix): враг под прицелом
    bool scan = false; float scanT = 0;
    std::string scanType = "unidentified";
    int scanHp = 0, scanShield = 0, scanDist = 0, scanDanger = 1;
};


class Hud {
public:
    bool init(const Archives& A);
    // прицел и метка попадания — поверх экрана
    void drawScreen(int W, int H, const HudState& s, float time);
    static std::string storyText(Menu& menu, const std::string& id);
    void drawStory(int W, int H, Menu& menu, const std::string& title, const std::string& body,
                   const std::string& speaker, float age, float remaining, bool subtitle, bool hint, bool left = false);
#ifdef HR_PC
    bool storyPreview = false;
#endif
    void drawUse(int W, int H, Menu& menu, float cx, float cy, float time);
    // панели на устройстве: матрицы переводят координаты разметки (x вправо, y вверх, 0..1) в clip-пространство
    void drawPanels(const float* barsMVP, const float* statsMVP, const HudState& s, float time);
    // светящиеся точки в мире (снаряды, взрывы, лучи): спрайт-шар лицом к камере, сложение цветов
    void destroy();
    bool ok() const { return tex != 0; }
    // спрайт атласа в плоскости с матрицей mvp (y вверх) — для окон меню
    void panelSprite(const float* mvp, const char* name, float cx, float cy, float h, float r, float g, float b, float a, float w = 0);
    // квадрат 0..1 со своей текстурой (дым меню и т.п.)
    void quadTex(const float* mvp, GLuint t, float r, float g, float b, float a);
    bool has(const char* name) const { return spr.count(name) > 0; }
    // атлас сканера: animatix/output/xray.hat (en) или xray_ru.hat (ru) — подписи на языке игры
    void loadXray(const Archives& A, int lang);
private:
    struct Spr { float x, y, w, h; int at = 0; };
    GLuint xtex = 0; float xScale = 1, xW = 1024, xH = 1024; int curAt = 0; int xLang = -1;
    GLuint frameTex = 0;
    float frameW = 512, frameH = 1024, frameScale = 1;
    int frameLang = -1;
    GLuint upgradeTex = 0;
    float upgradeW = 4096, upgradeH = 2048, upgradeScale = 1;
    int upgradeLang = -1;
    bool loadAux(const Archives& A, const std::string& base, int slot);
    struct StoryLayout {
        int w = 0, h = 0, lang = -1;
        std::string titleKey, bodyKey, speaker, title, face;
        std::vector<std::string> lines;
        bool subtitle = false;
        float textWidth = 0, lineH = 0, previousAge = -1, width = 0;
    } story, previewHint;
    void bindAt(int at);
    // спрайт, растянутый на w x h; uv — окно внутри спрайта (доли), поворот — доли оборота
    void spriteRect(const char* name, float cx, float cy, float w, float h, float r, float g, float b, float a, float rot = 0,
                    float u0 = 0, float v0 = 0, float u1 = 1, float v1 = 1);
    float aspect(const char* name) const { auto it = spr.find(name); return it == spr.end() ? 1.f : it->second.w / it->second.h; }
    void drawScan(int W, int H, const HudState& st, float time);
    std::map<std::string, Spr> spr;
    GLuint tex = 0, prog = 0, polyProg = 0, vao = 0, vbo = 0, polyVao = 0, polyVbo = 0;
    GLint uMVP = -1, uRect = -1, uUV = -1, uRot = -1, uYSign = -1, uColor = -1, uPolyMVP = -1;
    float texScale = 1, texW = 4096, texH = 2048;
    void begin(const float* mvp, float ySign);
    // спрайт с центром (cx, cy), высотой h (ширина — по пропорциям спрайта), поворот rot — доли оборота
    void sprite(const char* name, float cx, float cy, float h, float r, float g, float b, float a, float rot = 0);
    void number(int v, int digits, float cx, float cy, float h, float r, float g, float b, float a);
    void bar(int bit, const float* poly, int n, float cx, float cy, float h, float rot, float r, float g, float b, float a, const float* mvp);
};
