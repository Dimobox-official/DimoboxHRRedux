// HR Redux Mobile — модели со скелетом (.rhs + .rhsm + .hkt): враги, оружие. Автор: dimobox
#pragma once
#include <GLES3/gl32.h>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>
#include "anim.h"
#include "archive.h"

// текстура по имени (кэш, распаковка DDS); 0 — не найдена
GLuint gameTexture(const Archives& A, const std::string& name);
void gameTexturesReset();   // после потери GL-контекста
// упаковка карт нормалей (_n) и бликов (_s): RG — нормаль XY, B — сила блика, A — глянец; 0 — нет карт
GLuint specPack(const Archives& A, const std::string& normal, const std::string& spec, int maxSize);

class SkinnedModel {
public:
    // base — путь без расширения: data/characters/birds_bigger/birds_bigger
    // parts — какие варианты показывать ("gorillas_melee"); подсетки без префикса видны всегда
    bool load(const Archives& A, const std::string& base, const std::set<std::string>& parts = {});
    const Clip* clip(const Archives& A, const std::string& name);   // из <папка>/animations/<name>.hkt
    void destroy();

    Skeleton sk;
    float bmin[3], bmax[3];
    std::string error, dir;
    bool darkMetal = false;   // оружие: чёрные (незатекстурированные, не видные в плоской игре) участки — под металл
    int bone(const std::string& name) const;

    // fx: 0 — обычная, 1 — светящийся шар режима NRG (fx_1..fx_5.mat: свечение с прокруткой, ореол по краю), 2 — стеклянная сфера (fx_refraction.mat)
    struct Sub { uint32_t iStart, triCount; GLuint tex; bool visible; std::string name; GLuint ntex = 0; int fx = 0;
                 float c[3] = {0, 0, 0}; int bone = 0; bool debris = false; uint8_t part = 0; };   // центр в позе привязки, главная кость, обломок
    std::vector<Sub> subs;
    // The local player needs independently selectable legs and head. Keep one
    // index buffer for both eyes, the first-person rig and the chase camera.
    enum View : uint8_t { Standard = 1, FullAvatar = 2, Legs = 4 };
    bool localAvatar = false;
    struct Group { GLuint tex; uint32_t first, count; GLuint ntex; uint8_t part = 0, views = Standard; };
    // материал (как opaque.hlsl): Emissive из .rhsm, fEmissiveMultiplier / fSpecularMultiplier / EnvMap из <папка>/materials/<Material>.mat
    struct Mat { GLuint etex = 0, env = 0; float em[3] = {1, 1, 1}; float spec = 1.f; float envK[3] = {1, 1, 1}; bool envCol = false; bool fromMat = false; };
    std::map<GLuint, Mat> mats;   // ключ — текстура цвета группы
    std::vector<Group> groups;
    struct FxGroup { GLuint tex; uint32_t first, count; int fx; };
    std::vector<FxGroup> fxGroups;   // светящиеся части — отдельным проходом со сложением
    std::vector<Group> bodyGroups;   // без обломков (труп, от которого они оторвались)
    struct Piece { GLuint tex, ntex; uint32_t first, count; int sub; };
    std::vector<Piece> pieces;       // обломки — по одному на подсетку
    void markDebris(const std::set<std::string>& names);
    GLuint vao = 0, vbo = 0, ibo = 0;
    // разорванный рэгдолл: копия вершин, где каждая вершина привязана только к костям своего куска
    // (bonePiece[кость] = номер куска) — меш рвётся по шву, а не тянется. Кэш по раскладке кусков
    GLuint splitVao(const std::vector<int>& bonePiece);
    std::vector<uint8_t> vraw; size_t vcount = 0;
    std::map<std::string, std::pair<GLuint, GLuint>> splits;   // ключ -> (vao, vbo)
    // скрыть подсетки по именам (HideParts режимов оружия); пустое множество — показать всё
    void setHidden(const std::set<std::string>& meshes);
    // оставить видимыми только эти подсетки (версии деталей из <модель>.sqdesc: Parts/<часть>/Versions/<версия>/Meshes)
    void setVisibleOnly(const std::set<std::string>& names);
private:
    std::vector<uint16_t> allInd;
    void rebuild();
    std::map<std::string, std::unique_ptr<Clip>> clips;
};

class SkinRenderer {
public:
    bool init();
    void begin(const float* viewProj, const float* cam, const float* fog, float fogD, float fogMax);
    // palette — 16 float на кость; model — матрица мира
    void draw(const SkinnedModel& m, const float* model, const std::vector<float>& palette, float flash = 0, bool bodyOnly = false, GLuint vaoOverride = 0, uint8_t detached = 0, SkinnedModel::View view = SkinnedModel::Standard);
    // обломки: одна палитра (поза в момент гибели), у каждого своя матрица (16 float) — idx в m.pieces
    void drawPieces(const SkinnedModel& m, const std::vector<float>& palette, const float* models, const int* idx, int n);
    void end();
    void destroy();
    // освещение уровня: источники вокруг объекта; origin — где в мире начало координат шейдера (оружие — у глаза)
    const class Level* lightLevel = nullptr;
    float origin[3] = {0, 0, 0};
    bool unlit = false;            // HUD-устройство: без света уровня
    float envMul = 1;              // множитель отражений
    float emScale = 1;             // множитель свечения (_e): нагрев ствола огнестрела
    float ambBoost = 0;            // добавка к фону (оружие в руках: в оригинале подсвечено кубом окружения)
private:
    GLuint prog = 0, ubo = 0;
    struct LightUniforms* lu = nullptr;
    GLint uVP = -1, uModel = -1, uCam = -1, uFog = -1, uFogD = -1, uFogM = -1, uTex = -1, uFlash = -1, uNrm = -1, uHasN = -1, uFx = -1, uTime = -1, uMetal = -1, uEmT = -1, uEm = -1, uSpecMul = -1, uEnv = -1, uEnvK = -1;
    void bindMat(const SkinnedModel& m, GLuint tex);
public:
    bool normalMaps = true;
};
