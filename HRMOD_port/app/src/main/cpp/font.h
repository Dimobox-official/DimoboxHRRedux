// HR Redux Mobile — шрифты игры: data/fonts_unicode/<имя>_<размер>.fnt (AngelCode BMFont, двоичный v3)
// + страницы <имя>_<размер>_N.dds. В меню — "anderson_rus" (Teko, с кириллицей), как в config_ru.cfg. Автор: dimobox
#pragma once
#include <GLES3/gl32.h>
#include <map>
#include <string>
#include <vector>
#include "archive.h"
#include <android/asset_manager.h>

class Font {
public:
    bool load(const Archives& A, const std::string& name, int size);   // например ("anderson_rus", 59)
    // шрифт из assets APK: <base>.fnt + страницы .a8 ("A8", w u16, h u16, альфа) — см. HRMOD_tools/fontgen
    bool loadAsset(AAssetManager* am, const std::string& base);
    float track = 1.f;     // множитель межбуквенного шага (ui_font_rescale_kerning из config_<язык>.cfg)
    float capH() const { return (float)base / lineH; }
    // текст UTF-8 в плоскости с матрицей mvp: (x, y) — левый край базовой линии... точнее верх строки, высота строки h,
    // y растёт вверх (как у панелей HUD); align: 0 — влево, 1 — по центру, 2 — вправо
    void draw(const float* mvp, const std::string& utf8, float x, float y, float h, float r, float g, float b, float a, int align = 0);
    float width(const std::string& utf8, float h) const;
    void destroy();
    bool ok() const { return !pages.empty(); }
private:
    bool parse(const std::vector<uint8_t>& d, std::vector<std::string>& pageNames);
    void upload(int w, int h, const uint8_t* rgba);
    void finishInit();
    struct Glyph { int x, y, w, h, xo, yo, adv, page; };
    std::map<uint32_t, Glyph> glyphs;
    std::vector<GLuint> pages;
    int lineH = 1, base = 1, texW = 256, texH = 256;
    GLuint prog = 0, vao = 0, vbo = 0;
    GLint uMVP = -1, uColor = -1, uTex = -1;
};

std::vector<uint32_t> utf8Decode(const std::string& s);
