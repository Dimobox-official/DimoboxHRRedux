// HR Redux Mobile — уровень: геометрия карты + расставленные предметы из оригинальных .rhm/.metabin/.mat. Автор: dimobox
#pragma once
#include <GLES3/gl32.h>
#include <map>
#include <string>
#include <vector>
#include <cstring>
#include <cmath>
#include <algorithm>
#include "archive.h"
#include "anim.h"
#include "collision.h"

struct Material {
    std::string name, diffuse, shader;
    int surfaceFallback = 0;
    std::string normal, spec;   // карты нормалей (_n) и бликов (_s) из блока материала .metabin
    GLuint tex = 0;
    GLuint ntex = 0;            // упаковка: RG — нормаль XY, B — сила блика, A — глянец
    float alphaRef = 0.f;   // > 0 — альфа-тест
    bool blend = false;     // полупрозрачный (стекло и т.п.)
    bool skip = false;      // служебный: дождь, тени, коллизии
    bool decal = false;     // наклейка поверх стены — без столкновений
    bool rainSurface = false; // authored outdoor road, paving or plaza
    // без столкновений игрока: PhysicsCollisionGroup 0 (кабели, туман, листва, вода), 3 (walkmesh ИИ),
    // 5 (no_collide), 6 (rain_block); служебные (skip) — тоже
    bool noCol = false;
    // как в opaque.hlsl: color = свет*диффуз + блик + Emissive*fEmissiveMultiplier + fFresnelColor*pow(1-|N.V|, fFresnelPower.x)
    std::string emissive;       // текстура свечения (Emissive = "..._e")
    GLuint etex = 0;
    std::vector<GLuint> emisFrames; // ссылки на кадры .anim в texCache
    float emisCycles = 1.f;
    float emisMul[3] = {1, 1, 1};
    float fres[4] = {0, 0, 0, 0};   // цвет, степень (0 — нет USE_FRESNEL)
    float baseUV[4] = {1, 1, 0, 0}; // BaseUVScaleScroll (USE_BASE_UV_SCROLL)
    float emisUV[4] = {1, 1, 0, 0}; // EmissiveUVScaleScroll (USE_EMISSIVE_UV_SCROLL)
    bool emisUVOn = false;
    bool cableStrip = false;
    float specMul = 1.f;        // fSpecularMultiplier
    bool unlit = false;         // [Options] Lighting = 0 / NO_LIGHTING
    bool moppOff = false;       // треугольники из .mopp игроку не мешают (PhysicsCollisionGroup 0/3/5/6, дождь, навигация)
    // отражение (USE_ENVMAP, compose.hlsl GetEnvmap): pow(cube(reflect), k.z) * k.x, нормаль смешана с геометрической на k.y
    std::string envmap;
    GLuint envTex = 0;
    float envK[3] = {1, 1, 1};
    bool envColored = false;    // USE_ENVMAP_COLORED: яркость отражения * цвет диффуза
    // детали (compose.hlsl): цвет += Detail - 0.5, нормаль += (DetailNormal.xy*2-1)*fDetailNormalScale, UV * DetailNormalUVScaleScroll
    std::string detail, detailN;
    GLuint dtex = 0, dntex = 0;
    float detUV[4] = {1, 1, 0, 0};
    float detNScale = 1.f;
};

struct SubMesh {
    int mat;
    int8_t rigidNode = -1;
    uint32_t vStart, iStart, triCount;
    float bmin[3], bmax[3];
};

struct Model {
    GLuint vao = 0, vbo = 0, ibo = 0;
    std::vector<SubMesh> subs;   // отсортированы: непрозрачные, затем полупрозрачные
    float bmin[3] = {0, 0, 0}, bmax[3] = {0, 0, 0};
    uint32_t verts = 0; size_t tris = 0;
    std::vector<float> colTris;  // треугольники для столкновений в координатах модели
    std::string path;
    std::vector<int> colMat;     // материал каждого треугольника коллизии
    std::vector<uint8_t> raw;    // .rhm целиком до finish(): из него собираются пакеты неподвижной геометрии
};

// источник света из lights.layer и шаблонов ламп (base_templates/light: Light, PointLight, SpotLight, TubeLight, AngleTubeLight)
struct LevelLight {
    int type = 0;                 // 0 точечный, 1 прожектор, 2 трубка, 3 трубка-прожектор
    float pos[3], dir[3] = {0, 0, -1}, axis[3] = {1, 0, 0};
    float col[3];                 // цвет * интенсивность
    float attS = 2, attE = 6;     // AttenuationStart / End
    float cosO = -1, cosI = -1;   // FallofAngle / HotSpotAngle (косинусы половины угла)
    float tube = 0;               // половина TubeLen
    int inst = -1;                // экземпляр лампы/машины: взорван — свет гаснет
};

// освещение зоны (areamodifiervolume): фон, «солнце» и цветокоррекция
struct AreaLight {
    float ambient[3] = {0.19f, 0.19f, 0.19f};
    float sun[3] = {1, 1, 1}, sun2[3] = {1, 1, 1}, sunDir[3] = {0, 0, 1};   // sunDir — к солнцу
    float contrast = 1, gamma = 1, saturation = 1;
    float satColor[3] = {1, 1, 1};                    // ImgSaturationColor
    float glowTint[3] = {1, 1, 1}, glowThr = 1.f, glowStr = 1.f, glowSharp = 3.f;   // GlowTint, GlowSourceThreshold, GlowGaussStrength, GlowGaussBlurSharpness
    bool vignette = false; float vigStart = 0.6f, vigEnd = 0.2f;                       // VignetteEnabled/Start/End
    bool noise = false; float noiseStr = 0.05f, noiseLum = 1.f;                        // NoiseEnabled/Strength/LuminanceScale
};

// GLSL-кусок освещения HR (общий для карты, предметов, врагов и оружия): объявляет униформы и hrLight()
extern const char* HR_LIGHT_GLSL;
struct LightUniforms {
    GLint L[5] = {-1, -1, -1, -1, -1}, amb = -1, sun = -1, sun2 = -1, sunDir = -1, img = -1, satC = -1, lit = -1, fl0 = -1, fl1 = -1, fl2 = -1, origin = -1;
    GLint shOn = -1, sunVP = -1;   // тень солнца (uSunSh — всегда юнит 7)
    GLint gains = -1;
    void init(GLuint prog);
};

// A QCable can share its material with another feed going the other way.
// The outer sleeve is static. Only the inner "kabel_em" strip scrolls.
struct CableSurface {
    float on[4] = {-.03f, 1, 1.3f, 2}, off[4] = {1, 1, 0, 0};
    float glow = 8.f, idle = 1.f;
};

struct Instance {
    int model;
    float m[16];            // матрица мира (по столбцам)
    float c[3], r;          // описанная сфера в мире
    bool hidden = false;    // подобранный предмет и т.п.
    bool powered = true;    // cable instances keep their geometry when the circuit is off
    int cable = -1;
    int wagon = -1;
    bool dyn = false;       // может пропасть/двигаться — рисуется отдельно
    bool merged = false;    // вошёл в пакет неподвижной геометрии
    bool mergeDyn = false;  // физ. предмет: в пакете, пока покоится; при первом движении вырезается
    std::vector<std::pair<uint32_t, uint32_t>> ranges;   // его индексы в общем IBO (смещение, число)
};

class Level {
public:
    // Selected before begin(); applied to diffuse textures at their first upload.
    bool texUpscale = false;
    int aniso = 1;
    // геометрия карты; false — ошибка (см. error)
    bool begin(const Archives& A, const std::string& rhmPath);
    // предмет: путь к модели без расширения (как Mesh в шаблонах игры) + матрица мира
    bool addProp(const Archives& A, const std::string& meshPath, const float* m, bool collide);
    // то же, но возвращает номер экземпляра (-1 — нет модели); для предметов, которые можно подобрать
    int addPropInstance(const Archives& A, const std::string& meshPath, const float* m, bool collide, bool hidden = false);
    void bindWagon(const Archives& A, int id, const std::string& base);
    void playWagon(int id, const std::string& action);
    bool hasWagons() const { return !wagons.empty(); }
#ifdef HR_PC
    float wagonLiftZ() const {
        if (wagons.empty()) return 0;
        const auto& w=wagons.front();
        return w.bonesWorld[16*w.bones[0]+14];
    }
#endif
    void stepWagons(float dt);
    std::string matInfo(int m) const { return m >= 0 && m < (int)mats.size() ? mats[m].name + " / " + mats[m].diffuse + " / " + mats[m].shader : std::string("-"); }
    float matTime = 0.f;   // время для прокрутки UV материалов (BaseUVScaleScroll)
    const std::vector<float>& instColTris(int i) const { static const std::vector<float> none; return i >= 0 && i < (int)inst.size() ? models[inst[i].model].colTris : none; }
    // у модели только служебные материалы (walkmesh, триггеры, коллизия навигации) и нет своей коллизии:
    // коробка по габаритам у такой — невидимый куб (junkyard_crane_02_walkmesh), её не ставим
    bool instNoSolid(int i) const {
        if (i < 0 || i >= (int)inst.size()) return false;
        const Model& md = models[inst[i].model];
        if (!md.colTris.empty()) return false;
        for (const SubMesh& s : md.subs) if (s.mat >= 0 && s.mat < (int)mats.size() && !mats[s.mat].skip && !mats[s.mat].noCol) return false;
        return true;
    }
    const char* instPath(int i) const { return i >= 0 && i < (int)inst.size() ? models[inst[i].model].path.c_str() : "level"; }
    bool instHidden(int id) const { return id >= 0 && id < (int)inst.size() && inst[id].hidden; }
    void setHidden(int inst, bool h) { if (inst >= 0 && inst < (int)this->inst.size()) { if (this->inst[inst].hidden != h) shadowDirty = true; if (h) unmerge(inst); this->inst[inst].hidden = h; col.setGroupOn(inst, !h); } }
    void setMergeable(int i) { if (i >= 0 && i < (int)inst.size()) inst[i].mergeDyn = true; }
    void unmerge(int i);
    void moveInstance(int inst, const float* m);
    // коробка модели экземпляра в её собственных координатах
    bool instModelBox(int i, float* mn, float* mx) const {
        if (i < 0 || i >= (int)inst.size()) return false;
        const Model& md = models[inst[i].model];
        for (int k = 0; k < 3; k++) { mn[k] = md.bmin[k]; mx[k] = md.bmax[k]; }
        return true;
    }
    // отладка: ближайший экземпляр на луче (коробка модели), его модель и матрица
    const float* instM(int i) const { return inst[i].m; }
    bool instDyn(int i) const { return inst[i].dyn; }
    int debugPick(const float* o, const float* d, float maxT, std::string& name) const {
        int best = -1; float bt = maxT;
        for (size_t i = 0; i < inst.size(); i++) {
            const Instance& in = inst[i]; if (in.hidden) continue;
            const Model& md = models[in.model]; const float* m = in.m;
            float lo[3], ld[3];
            for (int c = 0; c < 3; c++) {
                float s2 = m[c*4]*m[c*4] + m[c*4+1]*m[c*4+1] + m[c*4+2]*m[c*4+2]; if (s2 < 1e-8f) s2 = 1;
                lo[c] = ((o[0]-m[12])*m[c*4] + (o[1]-m[13])*m[c*4+1] + (o[2]-m[14])*m[c*4+2]) / s2;
                ld[c] = (d[0]*m[c*4] + d[1]*m[c*4+1] + d[2]*m[c*4+2]) / s2;
            }
            float t0 = 0, t1 = bt; bool ok = true;
            for (int k = 0; k < 3 && ok; k++) {
                if (fabsf(ld[k]) < 1e-7f) { if (lo[k] < md.bmin[k] || lo[k] > md.bmax[k]) ok = false; continue; }
                float a = (md.bmin[k]-lo[k])/ld[k], b = (md.bmax[k]-lo[k])/ld[k]; if (a > b) std::swap(a, b);
                t0 = std::max(t0, a); t1 = std::min(t1, b); if (t0 > t1) ok = false;
            }
            if (ok && t0 < bt && t0 > 0.3f) { bt = t0; best = (int)i; }
        }
        if (best >= 0) for (auto& kv : modelIdx) if (kv.second == inst[best].model) name = kv.first;
        return best;
    }
    void finish();          // строит сетку столкновений (= finishBatches + finishCollision)
    void finishBatches();   // пачки отрисовки (этап загрузки)
    void finishCollision(); // сетка столкновений (этап загрузки)
    void uploadBatches();   // GL: пакеты в буферы (после finishBatches; главный поток)
    // текстуры подгружаются по кусочку за кадр; возвращает прогресс 0..1
    float loadStep(const Archives& A, int budgetMs);
    bool ready() const { return texDone >= (int)texQueue.size(); }
    void setFog(const float* color, float density, float maxVal) { fogColor[0] = color[0]; fogColor[1] = color[1]; fogColor[2] = color[2]; fogDensity = density; fogMax = maxVal; }
    void draw(const float* viewProj, const float* camPos, const float planes[6][4], int& drawn, int& tris);
    // ореолы ламп (шаблон Flare / Lamp_Flare): Texture, Size, Color * ColorIntensity, аддитивно
    // inst — экземпляр лампы: скрыт/разбит — ореола нет. Параметры — base_templates/base/flare.nut:
    // MinDistanceBegin/End, MaxDistanceBegin/End, MaxAngleBegin/End (от оси Z ореола), MaxScreenCenterOffBegin/End,
    // CameraOffset, Angle, OcclusionSizeInPixels/OcclusionFadeSpeed (видимость центра — лучом по коллизии), AdditiveBlending
    struct Flare { float pos[3], localPos[3], size, col[3], minD, maxD; GLuint tex; int inst = -1; bool off = false;
                   float dir[3] = {0, 0, 1}, sizeY = 1, minE = 3, maxB = 150, angB = 90, angE = 90, scrB = 2, scrE = 2, camOff = 0, rot = 0, occSpeed = 0.2f;
                   int occl = 0; bool add = true; float vis = 1; bool visTarget = true; };
    int addFlare(const Archives& A, const std::string& tex, const float* pos, float size, const float* col, float minD, float maxD, int inst = -1);   // индекс в flares или -1
    void drawFlares(const float* viewProj, const float* camPos, const float* right, const float* up);
    Flare& flareAt(int i) { return flares[i]; }
    // аудит: что за треугольник коллизии (экземпляр -> модель, метка -> материал)
    std::string hitInfo(int owner, int tag) const {
        std::string r;
        if (owner >= 0 && owner < (int)inst.size()) {
            const Instance& in = inst[owner]; const Model& md = models[in.model];
            r = "модель " + (owner == 0 ? std::string("уровня") : md.path) + (in.hidden ? " [скрыта]" : "") + (in.dyn ? " [dyn]" : "");
        } else r = "без владельца";
        if (tag >= 0 && tag < (int)mats.size()) r += " | материал " + mats[tag].name + (mats[tag].skip ? " [служебный]" : "") + (mats[tag].blend ? " [стекло]" : "");
        return r;
    }
    void addLight(const LevelLight& l) { lights.push_back(l); lightsDirty = true; }
    void setArea(const AreaLight& a) { area = a; areaSet = true; }
    const AreaLight& areaParams() const { return area; }
    bool hasArea() const { return areaSet; }
    bool postGrade = false;   // цветокоррекция зоны в постобработке (pptonemapping), а не в шейдерах сцены
    const AreaLight& areaLight() const { return area; }
    size_t lightCount() const { return lights.size(); }
    const LevelLight& lightAt(size_t i) const { return lights[i]; }
    // взорванная машина / разбитая лампа: её свет и ореолы гаснут (экземпляр при этом может остаться — корпус)
    void setPowered(int id, bool powered) {
        if (id >= 0 && id < (int)inst.size()) inst[id].powered = powered;
    }
    bool isPowered(int id) const { return id >= 0 && id < (int)inst.size() && inst[id].powered; }
    void setCable(int id, const CableSurface& surface) {
        if (id < 0 || id >= (int)inst.size()) return;
        inst[id].cable = (int)cables.size();
        cables.push_back(surface);
    }
    bool hasCableStrip(int id) const;
    void lightsOff(int instId) {
        if (instId < 0) return;
        for (auto& L : lights) if (L.inst == instId) { L.col[0] = L.col[1] = L.col[2] = 0; }
        for (auto& f : flares) if (f.inst == instId) f.off = true;
    }
    // вспышка выстрела — временный точечный источник (позиция, цвет, радиус)
    // динамический свет: слот 0 — вспышка выстрела, 1..3 — снаряды и взрывы
    void setDyn(int i, const float* p, const float* c, float r) { if (i < 0 || i > 3) return; for (int k = 0; k < 3; k++) { dynP[i][k] = p[k]; dynC[i][k] = c[k]; } dynP[i][3] = r; dynC[i][3] = 0; clearSpot(i); }
    void setSpot(int i, const float* p, const float* c, float r, const float* d, float outerCos) {
        if (i < 0 || i > 3) return;
        for (int k = 0; k < 3; k++) { dynP[i][k] = p[k]; dynC[i][k] = c[k]; dynD[i][k] = d[k]; }
        dynP[i][3] = r; dynC[i][3] = 0; dynD[i][3] = outerCos;
    }
    void clearSpot(int i) { if (i >= 0 && i < 4) for (float& v : dynD[i]) v = 0; }
    float envMul = 1.f;   // множитель отражений (меню: в оригинале металл суше)
    void setFlash(const float* p, const float* c, float r) { setDyn(0, p, c, r); }
    // для других шейдеров: зона, вспышка, источники вокруг точки (origin — сдвиг координат шейдера к миру)
    void applyArea(const LightUniforms& u, const float* origin, float ambientBoost = 0.f) const;
    void applyLightsAt(const LightUniforms& u, const float* c, float r) const;
    void destroy();

    Collision col;
    float spawn[3] = {0, 0, 0};
    float bmin[3], bmax[3];
    std::string error, path;
    size_t vertCount = 0, triTotal = 0;
    size_t propCount() const { return inst.size() > 0 ? inst.size() - 1 : 0; }
    size_t modelCount() const { return models.size(); }
    float fogD() const { return fogDensity * fogGain; }
    float fogM() const { return fogMax; }
    float fogColor[3] = {0.10f, 0.12f, 0.15f};

private:
    int loadModel(const Archives& A, const std::string& rhmPath);
    int material(const Archives& A, const std::string& dir, const std::string& name,
                 const std::string& hint = "", const std::string& emissiveHint = "");
    void addInstance(int model, const float* m, bool collide);
    std::vector<LevelLight> lights;
    AreaLight area; bool areaSet = false, lightsDirty = false;
    // до 4 источников на кусок карты / экземпляр предмета: индексы в lights (-1 — нет)
    struct L4 { int16_t i[4] = {-1, -1, -1, -1}; bool operator!=(const L4& b) const { return memcmp(i, b.i, sizeof i) != 0; } };
    std::vector<L4> subLights, instLights;
    // неподвижная геометрия (карта + предметы), склеенная по ячейкам 16 м и материалам: сотни вызовов вместо тысяч
    struct Batch { int mat; uint32_t iStart, count; float bmin[3], bmax[3]; int small; L4 lights; };   // small: 1 — мелочь, 2 — физ. предметы
    std::vector<Batch> batches;
    GLuint bvao = 0, bvbo = 0, bibo = 0;
    void buildBatches();         // = buildBatchesCPU + uploadBatches
    void buildBatchesCPU();      // склейка пакетов (без GL — можно в фоне)
    std::vector<uint8_t> pendV; std::vector<uint32_t> pendI;   // склеенное, ждёт uploadBatches
    void buildLightLists();
    L4 pick(const float* mn, const float* mx) const;
    void uploadLights(const LightUniforms& u, const L4& l) const;
    LightUniforms lu;
    float dynP[4][4] = {}, dynC[4][4] = {}, dynD[4][4] = {};
    GLuint prog = 0;
    GLint uVP = -1, uModel = -1, uCam = -1, uAlpha = -1, uTex = -1, uBlendA = -1, uFog = -1, uFogD = -1, uFogM = -1;
    float fogDensity = 0.004f, fogMax = 0.9f;
    std::vector<Material> mats;
    std::map<std::string, int> matIdx;
    std::vector<Model> models;
    std::map<std::string, int> modelIdx;
    std::vector<Instance> inst;
    std::vector<CableSurface> cables;
    struct Wagon {
        Skeleton skeleton;
        Clip clips[3];
        int id = -1, clip = 0, bones[4] = {};
        float time = 0, matrices[4][16] = {};
        std::vector<Xform> pose;
        std::vector<float> bonesWorld, palette;
    };
    std::vector<Wagon> wagons;
    std::vector<int> texQueue;
    int texDone = 0;
    int texReported = -1, diffuseCount = 0, upscaleCount = 0;
    size_t upscaleBytes = 0;
    float diffuseAniso = 1.f;
    std::map<std::string, GLuint> texCache;
    std::map<std::string, std::string> nHints, sHints;   // материал -> Normal / Specular из .metabin
    GLint uNrm = -1, uHasN = -1, uEm = -1, uEmT = -1, uFres = -1, uBaseUV = -1, uEmUV = -1, uMatK = -1, uTime = -1, uEnv = -1, uEnvK = -1, uDet = -1, uDetN = -1, uDetK = -1, uDetUV = -1;
    void bindMat(const Material& mt);
    GLint uWet = -1, uWetEnv = -1, uLowWet = -1;
    bool lowWetActive = false;
    GLuint wetEnv = 0;            // куб из texCache, отдельного владения нет
    int wetEnvChecked = -1;       // число загруженных материалов на момент выбора

    int packMax = 0;
public:
    bool normalMaps = true;     // карты нормалей и блики (настройка)
    bool envMaps = true;        // отражения кубов (HR_NOENV=1 — выкл, для сравнения)
    float wetness = 0.f, ripple = 0.5f, reflectGain = 1.f;
    // User multipliers, 0..2. Never bake them into area or material data.
    float ambientGain = 1.f, sunGain = 1.f, lightGain = 1.f;
    float emissiveGain = 1.f, specularGain = 1.f, fogGain = 1.f;
    bool lowCostWet = false;    // одна выборка куба для материала и воды, без ряби
    bool envDbg = false;        // HR_NOENV=2: показывать только отражение
    bool details = true;        // детальные цвет и нормали (HR_NODET=1 — выкл, для сравнения)
    float drawDist = 1.f;       // множитель дальности отсечения мелочи (настройка)
private:
    std::vector<Flare> flares;
    // тень солнца (в оригинале — каскадные тени направленного света): карта глубины вокруг камеры, перерисовка при сдвиге
    GLuint shTex = 0, shFbo = 0, shProg = 0; GLint shVP = -1, shModel = -1, shAlpha = -1;
    float shMat[16] = {0}, shCenter[3] = {1e9f, 1e9f, 1e9f}; bool shOk = false;
public:
    bool sunShadows = true;          // HR_NOSHADOW=1 — выкл
    int shadowMode = 2;
    void updateSunShadow(const float* cam);
private:
    int shadowBuilt = -1, shadowFailed = -1;
    bool shadowDirty = true;
    float shadowTime = -1, shadowSun[3] = {};
    size_t flareOccI = 0; float flareT = -1;   // проверка видимости ореолов по кругу, время прошлого кадра
    GLuint flProg = 0, flVao = 0, flVbo = 0; GLint flVP = -1, flAdd = -1;
    GLuint white = 0;
};

GLuint compileProgram(const char* vs, const char* fs);
