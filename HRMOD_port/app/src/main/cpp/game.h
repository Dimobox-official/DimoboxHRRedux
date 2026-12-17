// HR Redux Mobile — игровой процесс: враги, оружие, урон, предметы, звуки. Автор: dimobox
#pragma once
#include <unordered_map>
#include <cmath>
#include <map>
#include "combatmusic.h"
#include <memory>
#include <set>
#include <string>
#include <vector>
#include "archive.h"
#include "audio.h"
#include "collision.h"
#include "skinned.h"
#include "avatar_rig.h"
#include "local_view.h"
#include "avatar_inventory.h"
#include "ragdoll.h"
#include "gorilla_damage.h"

class Level;
class World;

struct SpawnInfo { float pos[3]; float yaw; std::string chain; int ent = -1, count = 1;
    enum Escape { None, Run, Scene, Disabled } escape = None;
    std::string escapePath;
    std::shared_ptr<std::vector<std::string>> plan; };   // plan — строки AIGoal (templates/ai/*.ai) точки появления   // ent — точка появления в World   // chain — цепочка шаблонов Extend через '|'

// предмет, который можно подобрать (шаблоны item/*.nut, Extend = Pickable): AddStats и SoundPickup
// физический предмет уровня (шаблоны junk / Explodable: бочки, ящики, баллоны)
// скинированный объект уровня (Mesh = { EntityType = SKINNED_MESH, Skeleton ... }: хирургический стол и т.п.) —
// без статической .rhm; рисуется рендером персонажей, анимация DefaultState дерева BlendTreeDefinition в цикле
struct SkinPropInfo {
    std::string base, anim; float m[16]; int ent = -1;
    bool terminal = false;
    int staticInstance = -1;
};

struct EmpConfig {
    bool emp = false, killLevi = false;
    float empRadius = 30.f, empHeight = 10.f, empSpeed = 50.f, freezeMin = 5.f, freezeMax = 6.5f;
};

struct PhysInfo : EmpConfig {
    float circuitBreak = .05f;
    int inst = -1;
    float m[16];
    bool explosive = false;
    float hp = 50, mass = 1, cdRatio = 50, cd = 0.5f;   // HP, MassMult, DamageRatioToCountdown (%), DamageCountdown (с)
    int ent = -1;
    bool pinned = false, immortal = false, vehicle = false;   // закреплён (ховеры, прикреплённое), бессмертный, машина
    float alarm = 0;                                         // AlarmTurnOnChance
    // взрыв по Force-объекту шаблона (OnExplode -> Force_beczka, force_generator...): урон/радиус врагам и игроку, сила
    float bE = 0, bRE = 0, bP = 0, bRP = 0, bF = 0;
    // электрический предмет (вентиляторы, электрощиты, трансформаторы): от урона бьёт молниями по роботам, через elecDelay — взрыв
    bool elec = false; float elecR = 15, elecDps = 6, elecDelay = 5; int elecRays = 5;
    int snd = 0;   // звук разрушения: 0 бочка, 1 обломки (бетон), 2 электрика, 3 вентилятор, 4 металл, 5 стекло/пластик
};

struct PickupInfo {
    std::string name;      // имя шаблона: hp_large, energy_1_small, xp_small...
    float m[16];           // матрица мира
    int inst = -1;         // экземпляр в Level
    float hp = 0, ep1 = 0, ep2 = 0, xp = 0;
    std::string sound;     // последняя часть SoundPickup: health_large, energy_small, xp_large...
    int ent = -1;
};

struct EnemyDef {
    const char* name;
    int model;             // индекс в Game::models
    float hp, speed, range, damage, hitTime, radius, height;
    const char *idle, *run, *attack, *death1, *death2, *hit;
    bool suicide;          // бомба: взрывается рядом с игроком
    bool fly = false;      // летун (dlc1 levi): держится в воздухе, кружит вокруг игрока
    int sfx = 0;           // набор звуков: 0 птица, 1 горилла, 2 киборг, 3 зомби
    int shot = 0;          // дальняя атака: 0 нет, 1 болт, 2 дробь, 3 ракета, 4 граната навесом, 5 плазма
    const char* fire = nullptr; const char* aim = nullptr;   // анимации выстрела и прицеливания
    float fireCd = 2, fireDist = 30, shotDmg = 4; int burst = 1;
    float xp = 50; int drops = 1;   // выпадение: 0 нет, 1 малый набор, 2 большой (гориллы)
    bool neutral = false;           // counted by its spawn point, never by combat objectives
};
// выстрел врага: болт киборга, плазма гориллы, ракета, граната гренадёра
struct EnemyShot { float pos[3], vel[3], from[3]; float grav, dmg, radius, ttl, age = 0; int kind; };

struct Enemy {
    int def = 0;
    Player body;
    float yaw = 0, hp = 0;
    int state = 0;         // 0 — спит, 1 — бежит, 2 — атакует, 3 — получил удар, 4 — мёртв
    float st = 0;          // время в состоянии
    const Clip* clip = nullptr; float animT = 0; bool loop = true;
    float flash = 0, seeT = 0, stepT = 0;
    bool attackDone = false, sees = false;
    int model = 0;                  // своя модель (у зомби — случайный вариант тела)
    const char* anim = nullptr;     // текущая анимация
    float shotT = 0, nextShot = 0; int burstLeft = 0;   // 5 — стреляет
    std::shared_ptr<Ragdoll> rag;   // труп — рэгдолл
    GLuint splitVao = 0;            // разорванный труп: вершины привязаны к своим кускам (SkinnedModel::splitVao)
    float hitDir[3] = {0, 0, 0}, hitK = 0;   // откуда пришёл последний удар и его сила (толчок трупа)
    float boomAt = -1; bool boomed = false;  // мина: когда взорваться после смерти
    float orbit = 0, orbitDir = 1, alt = 4, spin = 0; bool gone = false;   // летун: угол облёта, высота; разбился
    int spawnEnt = -1;                        // точка появления (World), которой сообщить о смерти
    // сценарный план AIGoal (GenericPlan): шаги Move/SteerTo к точке, бег/прыжок по animpath, сон до выстрела, анимация
    struct PlanStep { int kind = 0; int ent = -1; std::string anim, post; bool walk = false; };   // kind 0 идти, 1 animpath, 2 сон, 3 анимация
    std::shared_ptr<std::vector<PlanStep>> plan; bool planLoop = false; int planI = -1, planPh = 0; float planT = 0;
    // обломки гориллы (RagdollExplosion): поза и матрица в момент гибели, у каждого куска — положение и поворот
    struct Debris {
        std::vector<float> pal; float M0[16]; std::vector<int> idx;
        std::vector<float> c0, pos, vel, R, w; std::vector<char> rest;
        float t = 0, radius = .08f;
        std::shared_ptr<Debris> previous; // an older group keeps its own pose and velocity
    };
    std::shared_ptr<Debris> deb;
    GorillaDamage gorilla;
    float empLeft = 0.f, empSpark = 0.f;
    bool empWake = false;
#ifdef HR_PC
    bool gorillaPreview = false;
#endif
    uint8_t gib = 0;       // зомби: 1 — убит разрезом (отлетают части), 2 — сильным ударом (RagdollExplosionOnDamage 65)
    // ИИ: путь по графу waypoints уровня, обход препятствий, выход из застревания
    std::vector<int> path; int pathI = 0;
    float replanT = 0, directT = 0, avoidT = 0, avoidA = 0, progT = 0, progP[2] = {0, 0}, sideT = 0, sideSign = 1;
    bool direct = true;
    // манёвры как в оригинале (Special, Dynamic = true): увороты, прыжки-атаки, таран, топот, насмешки
    int spec = 0;                 // 1 уворот, 2 прыжок-атака, 3 таран: разгон, 4 таран: бег, 5 таран: стоп, 6 топот, 7 насмешка
    float lockYaw = 0, turnK = 1, dodgeCd = 1.5f, specCd = 3, tauntCd = 8, strafeT = 0, strafeSide = 1, hurtT = 10, rmZ = 0;
    bool specHit = false, rootMove = false;
    float procV[2] = {0, 0};      // своё смещение (м/с, в осях врага), если в клипе нет движения
};

// режим оружия — по weapons/kinetic/weapon_modes_kinetic.inc и weapons/electric/weapon_modes_electric.inc
struct WeaponMode {
    const char* name;
    int gun;            // 0 — CLN (патроны EP1), 1 — NRG (энергия EP2)
    int kind;           // 0 очередь, 1 дробовик-конус, 2 граната, 3 ракета, 4 липучка, 5 плазма, 6 электричество, 7 лазер, 9 самонаводящаяся плазма (x-ray)
    float reload, cost, damage, splash, radius, speed, gravity;
    const char *idle, *fire, *anim;   // анимации оружия; anim — имя для переходов X_to_Y (только CLN)
    Sfx shot;
    std::set<std::string> hide;       // HideParts
};

// снаряд (граната, ракета, липучка, плазма)
struct Projectile { float pos[3], vel[3]; int mode; float ttl; bool stuck = false, test = false; int bounces = 0;
                    int pool = -1, slot = -1, target = -1; float zap = 0; float R[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1}, w[3] = {0, 0, 0}, age = 0; };
// след пули (p_trail_test_1: sprites/trail_test) и вспышка света (pointlight из fx оружия)
struct Tracer { float a[3], b[3], life, maxLife; };
struct DynLight { float pos[3], col[3], r, life, maxLife; };
// частица (как системы частиц fx оригинала): текстура, кадр из сетки, аддитивная или с прозрачностью
struct Particle {
    float pos[3], vel[3], size, grow, rot, rotV, life, maxLife, col[3], alpha, grav, drag;
    uint8_t tex, frame, add, bounces = 0;
};
// след на поверхности: дырка от пули (decals/preload/bh_concrete_*), копоть от взрыва (decals/scorch)
struct Decal { float pos[3], ax[3], ay[3]; uint8_t tex; float col; };
// вспышка/след для отрисовки: позиция, размер, цвет, время жизни
// частица вспышки у ствола (в системе камеры: x — вправо, y — вперёд, z — вверх), как p_w1_gun_muzzle_flash
struct MuzzleFx { float pos[3]; float size, grow, rot, life, maxLife, r, g, b; int tex; };

class Game {
    friend struct Survival;
    friend struct Sandbox;
    friend struct Checkpoint;
public:
    bool init(const Archives& A, Mixer* mixer, class Scripts* S = nullptr);
    void startMusic(const Archives& A, const std::vector<std::string>& names, const std::string& ambient, float after) {
        cmusic.start(A, mix, names, ambient, after);
    }
    void stopMusic() { cmusic.stop(); }
    // pickups — предметы уровня, drops — скрытый запас предметов для выпадения из врагов
    void startLevel(const std::vector<SpawnInfo>& spawns, const std::vector<PickupInfo>& pickups, const std::vector<PickupInfo>& drops);
    // объекты уровня: события физ. предметов, появление врагов по триггерам
    void attachWorld(World* w, Level* l);
    void lockButtons(World& w) const;   // кнопки «заблокированы», пока в 30 м есть проснувшиеся живые враги (как AddToCheckAllKilled)
    World* wld = nullptr; Level* curLvl = nullptr;
    std::vector<SpawnInfo> spawnDefs;
    // A cutscene actor is never targetable and never joins combat or blocks a switch.
    struct EscapeActor {
        int source = -1, path = -1;
        float pos[3] = {}, angle = 0, elapsed = 0, duration = 0;
        const Clip* clip = nullptr;
    };
    std::vector<EscapeActor> escapes;
    bool startEscape(const SpawnInfo& s);
    void updateEscapes(float dt);
    std::vector<std::pair<int, std::string>> worldEv;   // события в World — после кадра врагов (\x01 — смерть врага точки)
    float lastPl[3] = {0, 0, 0};   // ступни игрока (последний кадр) — для тряски camera_shake
    int spawnFrom(int ent);
    void buildPlan(Enemy& e, const std::vector<std::string>& tok);
    bool planStep(Enemy& e, const EnemyDef& df, const Collision& col, const float* plPos, float dist, bool justFired, float dt);   // true — кадр обработан планом
    void planNext(Enemy& e);
    const char* clipAlias(Enemy& e, const std::string& a);
    bool addEnemy(const SpawnInfo& s, const float* pos, int spawnEnt, bool awake);
    void physFunc(int i, const std::string& f, float arg);
    Sfx sAlarm, sBip, sScreenTouch, sElevatorButton, sBarOn, sBarOff, sExplCar, sGate, sLiftStart, sLiftStop, sLiftDoor;
    std::map<std::string, GLuint> beamTex;   // текстуры молний (sprites/beam barrier...)
    void drawBeams(const float* cam, const float* R, const float* U);
#ifdef HR_PC
    void testCircuits(Level& level, bool start);
    void testCargo(Level& level);
    int testActivePickups() const {
        int n=0;
        for(const auto& p:pickups)if(p.active)++n;
        return n;
    }
    size_t testRobots() const { return enemies.size(); }
    bool testGorilla(Level& level, const float* feet, float yaw, int phase);
    bool testEmp(Level& level, int phase, float* center);
#endif
    // fwd — направление взгляда; возвращает true, если игрок погиб
    bool update(const Archives& A, Level& lvl, Player& pl, const float* eye, const float* fwd, bool fire, float dt);
    // 0=classic, 1=first person (also VR), 2=third person, 3=seated.
    int avatarView = 0;
    bool avatarExternalItem = false;
    std::string avatarItemId;
    bool hasAvatarViewModel() const {
        return avatarExternalItem && avatarView==1 && !vr && avatarItem.active();
    }
    bool avatarAmmoActive() const { return avatarView && avatarExternalItem && avatarInventory.active(); }
    void reloadAvatarItem() { if (avatarAmmoActive()&&!infAmmo) avatarInventory.requestReload(); }
    void refillAvatarAmmo() { avatarInventory.refill(); avatarItem.cancelReload(mix); }
    int avatarReserve() const { return avatarAmmoActive()?avatarInventory.reserve():0; }
    bool avatarReloading() const { return avatarAmmoActive()&&avatarInventory.reloading(); }
    std::string avatarAmmoText(bool english=false) const;
    float avatarHand[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    void draw(const Archives& A, const float* VP, const float* cam, const float* fog, float fogD, float fogM, const float planes[6][4]);
    // оружие в руках: своя проекция поверх сцены
    void drawWeapon(const Archives& A, float aspect, const float* eye, const float* fwd, const float* fog);
    void stopSounds();
    void destroy();
    // оружие: 0 — CLN, 1 — NRG; режим 0..4 (иконки hud_weapon_kin_icon_N / hud_weapon_el_icon_N)
    void selectWeapon(int gun);
    void selectKatana();
    void cycleWeapon();                    // CLN -> NRG -> катана -> CLN
    bool katanaOn() const { return katana; }
    void nextMode(int dir = 1);
    int weapon() const { return curGun; }
    void setLightLevel(const Level* l) { rend.lightLevel = l; }
    void setNormalMaps(bool on) { rend.normalMaps = on; }
    void setPhysics(const std::vector<PhysInfo>& v, Level& lvl);
    void setSkinProps(const Archives& A, const std::vector<SkinPropInfo>& v, Level& level);
    int terminalEnt = -1, terminalAction = 0;
    enum class TerminalCue { Enter, Hover, Accepted, Denied, Leave };
    void prepareTerminalAudio(int language);
    void terminalCue(TerminalCue cue, bool allowSpeech = true);
    void stopTerminalSpeech();
    void initProjMeshes(const Archives& A, Level& lvl);   // модели ракеты/гранат из data/items (пул экземпляров уровня)
    void drawWorldFx(const float* VP, const float* cam, const float* right, const float* up);   // снаряды, трассеры
    int collectLights(const float* cam, float (*P)[3], float (*C)[3], float* Rr, int maxN) const;
    void drawBlood(int W, int H, float yaw);   // кровь на экране (hud/blood_big, blood_small, damage_indicator)
    const GLuint* deathLayers() const { return bloodTex; }
    float gunFov = 58.f;
    bool fxHigh = true;   // частицы и следы: много / мало (настройка)
    int vibMs = 0, vibAmp = 0;   // запрос вибрации за кадр (урон, взрывы рядом)
    float recoil = 0;
    void playDash() { if (mix && snd.dash.ok()) mix->play(snd.dash.pick(), 0.7f, 0, false, 1.15f); }
    bool startHardLanding();   // false — нет анимации
    bool landing() const { return landT >= 0; }
    // смещение камеры (мир) и поворот взгляда на этом кадре приземления
    bool landingView(float* off, float& dYaw, float& dPitch, float& dRoll);
    void playLand(float k) {   // k 0..1 — сила удара
        const Sfx& s = k > 0.6f && snd.landHard.ok() ? snd.landHard : snd.land;
        if (mix && s.ok()) mix->play(s.pick(), 0.5f + 0.4f * k);
        shake = std::max(shake, 0.07f + 0.64f * k * k);
    }
    void playStep();
    int modeIndex() const { return curMode[curGun]; }
    bool flashlightOn = false;
    void toggleFlashlight() { flashlightOn = !flashlightOn; }
    float flashlightPos[3] = {0, 0, 0};
    bool purchaseUpgrade(int index);
    int upgradeCost(int index) const;
    static constexpr int upgradeMax = 4;
    int totalUpgrades() const { return upgradeLevel[0] + upgradeLevel[1] + upgradeLevel[2]; }
    bool slotThreeAvailable() const { return unlockAll || totalUpgrades() > 0; }
    int availableModes(int branch) const {
        const int count = (int)modes[branch].size();
        return unlockAll ? count : std::min(count, 1 + upgradeLevel[branch]);
    }
    void setUnlockAll(bool enabled);
    int upgradeLevel[3] = {0, 0, 0}; // CLN, NRG и броня
    float healthBonus = 0, armorBonus = 0;
    float maxHealth() const { return healthMax + healthBonus; }
    float maxArmor() const { return armorMax + armorBonus; }
    // сканер M.E.U. в режиме x-ray: враг под прицелом (сквозь стены), время с захвата
    struct ScanInfo { bool on = false; float t = 0; const char* type = "unidentified"; int hp = 0, shield = 0, dist = 0, danger = 1; };
    ScanInfo scan;
    int scanIdx = -1;
    float modeShowT = 0;   // сколько ещё показывать название режима
    float ammoFrac() const {
        if(avatarAmmoActive())return avatarInventory.capacity()?float(avatarInventory.clip())/avatarInventory.capacity():1.f;
        return curGun ? ep2 / ep2Max : ep1 / ep1Max;
    }
    float reloadFrac() const {
        if(avatarAmmoActive())return avatarInventory.progress();
        float r = modes[curGun][curMode[curGun]].reload; return r > 0.05f ? std::max(0.f, std::min(1.f, 1.f - fireCd / r)) : 1.f;
    }
    int ammo() const { return avatarAmmoActive()?avatarInventory.clip():(int)ceilf(curGun ? ep2 : ep1); }
    // светящиеся точки (снаряды, взрывы, лучи) для отрисовки через Hud

    // player.nut: HP_max 100, Armor_max 75, EP1/EP2 по 200; режим automatic тратит 0.5 EP1 за выстрел
    static constexpr float healthMax = 100, armorMax = 75, ep1Max = 200, ep2Max = 200;
    float health = 100, armor = 0, ep1 = 200, ep2 = 200, xp = 0;   // EP1 — патроны CLN, EP2 — энергия NRG
    int kills = 0, total = 0, picked = 0;
    bool god = false, infAmmo = false;   // отладочные тесты из меню
    float hurt = 0, muzzle = 0, hitMark = 0;
    float shake = 0;                        // тряска камеры (minigun_shake: 0.3; взрывы рядом — сильнее)
    float kickY = 0, kickP = 0, kickR = 0;  // направленный рывок взгляда (удар катаны), рад
    float kKickT = 9.f, kKickA = 0, kWindV = 0, kKickD[2] = {0, 0};
    float gaitYaw = 0, gaitRoll = 0;
    float bob[3] = {0, 0, 0};               // покачивание оружия при ходьбе/приземлении (вправо, вперёд, вверх)
    std::string status;
    // устройство с показателями (data/items/hud/hud): матрицы панелей, разметка -> clip
    bool panelsOk = false;
    float panelBars[16], panelStats[16];

    // ---------------- VR (vrplay.inc задаёт позы, game_vr.cpp рисует) ----------------
    // все матрицы — мир игры (Z вверх), по столбцам; оси оружия: X вправо, Y по стволу, Z вверх
    bool vr = false;
    float vrGun[16];                       // оружие в руке
    float vrAimO[3] = {0, 0, 0}, vrAimD[3] = {1, 0, 0};   // откуда и куда стреляет
    float vrVPrel[16];                     // VP глаза относительно точки глаза (как у drawWeapon)
    float vrEyeP[3] = {0, 0, 0};           // точка глаза (мир)
    float swordFix[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};   // оси модели меча -> X плашмя, Y клинок, Z кромка
    bool vrHudShow = false; float vrHud[16]; float vrHudScale = 0.85f;   // устройство HUD на тыльной стороне левой кисти
    struct VrHandDraw { bool show = false; float F[3], S[3], N[3], wrist[3]; float curl[5] = {0.2f, 0.2f, 0.2f, 0.2f, 0.2f}; };
    VrHandDraw vrHands[2];                 // 0 — левая, 1 — правая; F — пальцы, S — от указательного к мизинцу, N — ладонь
    // кобуры: 0 — CLN (правое бедро), 1 — NRG (левое бедро), 2 — катана (за плечом); Hot — рука рядом (0..1)
    bool vrHolsterShow[3] = {false, false, false}; float vrHolsterM[3][16]; float vrHolsterP[3][3]; float vrHolsterHot[3] = {0, 0, 0};
    bool vrSwordShow = false; float vrSword[16];   // катана: X — плашмя, Y — по клинку, Z — режущая кромка
    bool swordOk = false;
    float swordLen = 1.f, swordHandle = 0.25f;   // длина клинка с рукоятью и рукояти (по модели)
    int vrReticle = -1; float vrReticleP[3], vrReticleN[3];   // прицел на точке попадания: 0 точка, 1 кольцо, 2 ромб
    float vrRetSize = 0.04f;
    int shotCount = 0;                     // выстрелы (для вибрации и отдачи)
    bool gunAway = false;                  // оружие убрано в кобуру (не стрелять, не рисовать)
    int modeCount() const { return availableModes(curGun); }
    void setMode(int i);
    const char* modeKind() const;          // "shotgun", "rifle", ... — для формы прицела
    void vrDraw(const float* fog);         // руки, катана, прицел (после drawWeapon, тот же vrVPrel)
    void vrDrawQuad(const float* VP, const float* c, const float* ax, const float* ay, int tex, float r, float g, float b, float a);   // tex: 0 вспышка, 1 искра, 2 плазма
    // рукопашная: отрезок a-b (клинок, кулак, оружие) радиусом rad; урон врагам и предметам. Возвращает: 0 — мимо,
    // 1 — предмет, 2 — враг (живой), к тому же в hitP — точка удара
    int vrMelee(Level& lvl, const float* a, const float* b, float rad, float dmg, float impulse, const float* dir, float* hitP, bool smallOneHit = false);
    int vrPhysRay(const float* o, const float* d, float maxT, float& t) const { return rayPhys(o, d, maxT, t); }
    bool vrPhysGet(int i, float* pos, float& r) const;
    void vrTick(float dt) { for (float& c : vrCd) c -= dt; }
    void vrPhysSet(int i, const float* pos, const float* vel);   // pos == nullptr — только скорость
    bool vrInEnemy(const float* p, float rad) const;
    bool vrEnemyRay(const float* o, const float* d, float maxT, float& t) const;   // луч ствола попал в живого врага (t — расстояние)
    bool vrAimEnemy = false;   // прицел на враге (прицел краснеет)   // точка внутри живого врага (клинок вязнет)

private:
    std::vector<float> vrCd;               // перезарядка удара по врагу (индекс врага)
    std::vector<float> handRefW;           // мировые матрицы позы привязки тела (для рук)
    SkinnedModel sword;
    const Archives* arch = nullptr;
    Mixer* mix = nullptr;
    SoundLib lib;
    std::vector<WeaponMode> modes[2];
    int curGun = 0, curMode[2] = {0, 0};
    bool unlockAll = false, thirdSlotLoaded = false;
    float switchT = 0, lastShot = 10;
    float heat = 0;   // нагрев ствола огнестрела (CW): свечение _e только при долгой стрельбе, остывает в паузах
    float lastEye[3] = {0, 0, -1e9f};                 // идёт переключение — стрелять нельзя
    const Clip* switchClip = nullptr;
    std::vector<Projectile> projs;
    std::vector<MuzzleFx> mfx;
    std::vector<Tracer> tracers;
    std::vector<Particle> parts;
    std::vector<Decal> decals; size_t decalNext = 0;
    GLuint ptex[25] = {};   // +12..14 decal_oil_1..3_d, 15..22 кровь зомби (sprites/, dlc1_sprites/, decal_blood_*)
      // spark_mini, fireball_4, fire_9, smallsmoke, steam, debris_wall, exp_new3, kamulce, scorch_d, bh_concrete_2..4_d
    GLuint arcCore = 0;
    float fxClock = 0.f;
    GLint fxUV = -1;
    void emitFire(const float* pos, float size);
    void spawnImpact(const float* p, const float* n, bool decal, bool metal);
    void spawnExplosion(const Collision& col, const float* p, float radius, bool plasma);
    void addDecal(const float* p, const float* n, float size, int tex, float col);
    void addPart(const Particle& q) { if (parts.size() < (fxHigh ? 320u : 110u) && (fxHigh || rand() % 2)) parts.push_back(q); }
    std::vector<DynLight> dlights;
    std::vector<EnemyShot> eshots;
    void enemyFire(Enemy& e, const EnemyDef& df, const float* target, const Collision& col);
    void updateFlyer(Level& lvl, Enemy& e, const EnemyDef& df, const float* eye, float dt);
    void updateEnemyShots(Level& lvl, const Player& pl, float dt);
    void hurtPlayer(float dmg, const float* from);
    void updatePresses(Level& level,const float* feet);
    const Sfx& voice(int set, int what) const;   // what: 0 пробуждение, 1 атака, 2 боль, 3 смерть, 4 шаг
    GLuint wfxTex[5] = {0, 0, 0, 0, 0};    // flare_g, flare1, sprites/engine, sprites/bird_lightning, sprites/trail_test
    GLuint bloodTex[8] = {}, splatTex = 0; // hud_blood1..4, hud_blood_light1..4, blood_directional_splatter_big
    float bloodT = 0, bloodLen = 1, bloodA = 0, dmgDirAng = 0, dmgDirT = 0; int bloodIdx = 0, bloodMir = 0, bloodCounter = 0; bool bloodBig = false;
    std::vector<int> projPool[3]; std::vector<bool> projBusy[3];   // ракета, осколочная, липкая
    Level* projLvl = nullptr;
    void syncProjMeshes(float dt);
    void playerHit(float dmg, const float* from);
    void fxQuad(const float* c, const float* ax, const float* ay, GLuint tex, float r, float g, float b, float a, int mirror = 0, const float* uv = nullptr);
    struct PhysObj {
        CargoShape cargo;
        bool impactArmed=false;
        int support=-1;
        unsigned supportRevision=0;
        bool cargoFloor(const Collision& col,float above,float below,float& gz,int& id) const;
        float circuitBreak = .05f;
        int inst; float R[9], pos[3], vel[3] = {0, 0, 0}, w[3] = {0, 0, 0}, c[3], r, hz, mass, hp, hpMax, cdRatio, cd;
        float burn = -1, sleep = 0, hitCd = 0; bool explosive, dead = false, ground = false;
        int ent = -1, box = -1, alarmLeft = 0; bool pinned = false, immortal = false, vehicle = false, moved = false;
        float alarm = 0, alarmT = 0, wob = 0, wobPh = 0, hop = -1, hopDir = 1, fireT = 0, M0[16];
        float bE = 0, bRE = 0, bP = 0, bRP = 0, bF = 0;
        bool elec = false; float elecR = 15, elecDps = 6, elecDelay = 5, elecT = -1, elecTick = 0; int elecRays = 5, snd = 0;
        int empIndex = -1;
        // У обычных разрушаемых объектов burn служит только таймером удаления.
        bool flameFx() const { return vehicle || ((bE > 0 || bP > 0) && !elec && snd != 2 && snd != 3); }
    };
    // молния электрического предмета: от предмета к роботу (или в стену — слабая, Beam_lightning_gun_weak)
    struct Arc { float a[3], b[3], life, maxLife; bool env; int seed; };
    std::vector<Arc> arcs;
    // Targets are sampled once, like the template's timed object events.
    // Enemy indices are stable during a level, unlike pointers after a spawn.
    struct EmpHit { size_t enemy; float delay, seconds; bool kill; };
    struct EmpWave { float origin[3], radius, speed, age = 0.f; };
    std::vector<EmpConfig> empBarrels;
    std::vector<EmpHit> empHits;
    std::vector<EmpWave> empWaves;
    Sfx sEmp;
    void detonateEmp(const PhysObj& o);
    void updateEmp(Level& level, float dt);
    bool frozenByEmp(Enemy& e, float dt);
    void drawEmpWaves();
    void wakeEnemy(Enemy& e);
#ifdef HR_PC
    struct EmpTest {
        int barrel = -1, inside = -1, outside = -1;
        float anim = 0, stateTime = 0, outsideAnim = 0, delay = 0, duration = 0;
        int state = -1;
        bool stopped = false, checked = false;
    } empTest;
#endif
    struct Rail { float a[3], b[3], life, maxLife; };   // луч рейлгана (fx_railgun_shot: красный след)
    std::vector<Rail> rails;
public:
    // дождь (areamodifiervolume: RainEnabled, RainBoxMaxZ, fx_rain_cylinder / _light): капли вокруг игрока,
    // Под крышами сухо. Клетки 0,5 м при высоком качестве и 1 м на слабых устройствах.
    void setRain(bool on, float top, float density);
    // Sandbox: 0 clear, 1 rain, 2 snow, 3 thunderstorm. Snow leaves the lens dry.
    void setSandboxWeather(int mode, float top, float density=1.f);
    int weatherMode() const { return sbWeather; }
    int weatherDrawn() const { return sbDrawn; } // In-frustum flakes/streaks submitted for the last eye.
    bool rainEnabled() const { return rainOn && sbWeather != 2 && rainK > 0.f; }
    bool rainExposed(const Level& lvl, const float* cam);
    void updateFly(const Archives& A, const Level& l, const Player& pl, const float* eye, const float* fwd, float dt) {
        updateRain(l,eye,dt);
        updateAvatar(A,pl,fwd,dt);
    }
    bool hasBodyPose() const { return bodyOk && !avatar.palette.empty(); }
private:
    bool rainOn = false; float rainTop = 30, rainK = 1;
    struct Drop { float p[3], gz, v, vx, vy, phase, size; };
    struct Splash { float p[3], life; };
    std::vector<Drop> drops;
    std::vector<Splash> splashes;
    std::unordered_map<uint64_t, float> rainMap;   // клетка -> высота, где капля встречает поверхность
    bool rainFine = false;
    GLuint rainTex = 0, splashTex = 0;
    float rainGround(const Level& lvl, float x, float y);
    void updateRain(const Level& lvl, const float* eye, float dt);
    void drawRain(const float* cam);
    int sbWeather = 0, sbDrawn = 0;
    float sbWeatherTime = 0;
    uint32_t weatherSeed = 0x7d13e749u;
    GLuint weatherAtlas = 0;
    std::vector<float> weatherVerts;
    void updateSandboxWeather(const Level& lvl, const float* eye, float dt);
    void drawSandboxWeather(const float* VP, const float* cam, const float* R, const float* U);
    Sfx sElStart, sElSpark, sElExpl, sFanExpl, sDebris, sCrash;
    Sfx sLeviEngine, sLeviShoot, sLeviRocket, sLeviPain, sLeviBoom;   // dlc1_character_levi
    Sfx sZombHit, sZombGib, sZombTaunt, sZombAttack, sZombPain, sZombDeath, sZombStep;
    CombatMusic cmusic;   // боевая музыка (MusicData.combat уровня)
    void updateElectric(Level& lvl, float dt);
public:
    // fx_explodable_lightning (лавки с неоновой рекламой): разряды в окружение, искры, мерцающий синий свет, треск
    void sparkFx(const float* p, float dt);
private:
    int physByBox(int box) const { for (size_t i = 0; i < phys.size(); i++) if (phys[i].box == box) return (int)i; return -1; }
    void oilHit(Level& lvl, const Enemy& e, const float* p);   // ShotThruDecal: масло робота на стене за ним
    // кровь зомби (dlc1/fx: fx_splat_blood_zombie_hit, fx_blood_zombie_gib, fx_blood_head_zombie, fx_blood_zombie_exp):
    // kind 0 — попадание, 1 — разрез/обрубок (струя, куски мяса), 2 — разрыв тела
    void gore(Level& lvl, const float* p, const float* dir, int kind);
    Level* lvlGore = nullptr;   // уровень последнего урона (кровь из startRagdoll)
public:
    bool cutHit = false; float cutDir[3] = {0, 0, 0};   // удар режет (катана, VR-клинок): выставить перед уроном
private:
    void oilPool(Level& lvl, const float* p, float size);
    void carHit(Level& lvl, PhysObj& o, const float* p, const float* n);   // искры и масло при попадании по машине
    std::vector<PhysObj> phys;
    void updatePhysics(Level& lvl, Player& pl, float dt);
    int rayPhys(const float* o, const float* d, float maxT, float& t) const;
    void hitPhys(Level& lvl, int i, float dmg, const float* dir, float impulse);
    void explodePhys(Level& lvl, int i);
    GLuint fxTex[3] = {0, 0, 0};           // sprites/flash_3, spark_mini, muzzle_plasma
    GLuint fxProg = 0, fxVao = 0, fxVbo = 0; GLint fxMVP = -1, fxCol = -1;
    void spawnMuzzle();
    void drawMuzzle(const float* VP, const float* s, const float* f, const float* u);
    void initModes();
    void applyMode();
    WeaponMode& mode() { return modes[curGun][curMode[curGun]]; }
    float& ammoRef() { return curGun ? ep2 : ep1; }
    int rayEnemies(const float* o, const float* d, float maxT, float& t) const;
    void damageEnemy(Level& lvl, int i, float dmg, const float* at3, bool heavy);
    void finishEnemy(Level& lvl, Enemy& e, float dmg, bool heavy);
    void stepGorilla(Level& lvl, Enemy& e, float dt);
    void detachGorilla(Enemy& e, uint8_t part);
    void loadConcreteMixer(SkinnedModel& model);
    void updateConcreteMixer(Enemy& e, const Collision& col, const float* player, float distance, float dt);
    void startRagdoll(Enemy& e);          // смерть: тело становится рэгдоллом и отлетает от удара
    void bombBoom(Level& lvl, Enemy& e);  // взрыв мины (remains_bomb.nut)
    void explode(Level& lvl, const float* p, float dmg, float radius, float r, float g, float b, float playerDmg = -1, float force = 0, float playerR = -1, bool fx = true);
    void fireMode(Level& lvl, const float* eye, const float* fwd);
    void updateProjectiles(Level& lvl, const float* eye, float dt);
    void glow(const float* p, float size, float r, float g, float b, float life, float grow = 0);
    struct Sounds {
        Sfx switchK, switchE, selectK, selectE, explGren, explRocket, explPlasma, stickyArm, elecLoop, elecStop, laserImpact, plasmaImpact, bounce;
        Sfx fireLoop, fireTail, afterFire, noAmmo, pain, death, impactEnemy, impactWall, step, land, dash, landHard;
        Sfx birdWake, birdAttack, birdPain, birdDeath, bombCount, bombExplo;
        Sfx gorWake, gorAttack, gorPain, gorDeath, gorStep;
        Sfx mixerWake, mixerPain, mixerDeath, mixerStep;
        Sfx cybWake, cybAttack, cybPain, cybDeath, cybStep, none;
        Sfx shotBolt, shotShotgun, shotRocket, shotPlasma, shotGren, shotStacker;
        Sfx hpLarge, hpSmall, enLarge, enSmall, xpLarge, xpSmall;
    } snd;
    int fireVoice = 0;
    float painT = 0, stepT = 0, noAmmoT = 0;
    bool wasGround = true;

    std::vector<std::unique_ptr<SkinnedModel>> models;
    struct SkinProp { SkinnedModel* model; const Clip* clip; float m[16]; float t0; int ent; float c[3], r; int station = -1; };
    struct Station {
        enum State { Closed, Opening, Idle, Closing, Option1, Option2, Option3, Option4 };
        size_t prop = 0;
        const Clip* clips[8] = {};
        int state = Closed, pending = 0, staticInstance = -1;
        float elapsed = 0, away = 0;
    };
    std::vector<Station> stations;
    struct TerminalAudio {
        int language = -1;
        const Pcm* ui[5] = {};
        const Pcm* idle = nullptr;
        const Pcm* doors[2] = {};
        const Pcm* options[4] = {};
        Pcm lines[3];
        int hum = 0, effect = 0, speech = 0, door = 0, option = 0;
        bool open = false;
    } terminalAudio;
    void stopTerminalAudio();
    double lastStationTick = 0;
    void updateStations(const float* eye, float dt);
    std::map<std::string, std::unique_ptr<SkinnedModel>> spModels;
    std::vector<SkinProp> skinProps;
    void drawSkinProps(const float* cam, const float planes[6][4]);
    std::vector<EnemyDef> defs;
    std::vector<Enemy> enemies;
    struct Pickup { PickupInfo info; bool active = false; float ttl = -1; };
    std::vector<Pickup> pickups;
    SkinRenderer rend;
    SkinnedModel guns[2];
    bool gunsOk[2] = {false, false};
    int elecVoice = 0;
    SkinnedModel hudModel;
    bool hudOk = false;
    // жёсткое приземление (m_player.nut: HardLanding -> full_jump_landing_hard1): тело героя из
    // characters/player, камера на camera_attachment головы, оружие идёт за правой рукой
    SkinnedModel bodyModel; bool bodyOk = false; const Clip* landClip = nullptr;
    hr::AvatarRig avatar;
    hr::LocalView avatarItem;
    hr::AvatarInventory avatarInventory;
    struct AvatarBolt { float pos[3]{},velocity[3]{},ttl=3.f; };
    std::vector<AvatarBolt> avatarBolts;
    float traceImpact(Level&,const float* eye,const float* d,float damage,float range,bool walls);
    void advanceAvatarBolts(Level&,float dt);
    void updateAvatar(const Archives& A, const Player& pl, const float* fwd, float dt);
    void drawAvatar(const float* cam);
    int boneHead = -1, boneHand = -1;
    float landT = -1, landEye[3] = {0, 0, 0}, landF[2] = {1, 0};
    float landA[16], landKendInv[16], landKend[16], landGendInv[16], landGun[16];
    void landPose(float t, float* C, float* G);
    int boneBars = -1, boneStats = -1;
    const Clip* hudIdle = nullptr;
    float gunT = 0, fireCd = 0, fireHold = 0;
    const Clip* gunIdle = nullptr; const Clip* gunFire = nullptr;   // клипы текущего режима
    // после выстрела: <режим>_reload (CLN; NRG laser — laser_load), после очереди — <режим>_after_fire (пулемёт, плазма)
    const Clip* gunReload = nullptr; const Clip* gunAfter = nullptr;
    float releaseT = 10;              // время с отпускания огня (для after_fire)
    // что играет сейчас: клип, время, петля; смена клипа — плавный переход за 0.12 с из прошлой позы
    const Clip* gunCur = nullptr; float gunCt = 0, gunPrevCt = 0; bool gunLoop = true;
    std::vector<Xform> gunFrom, gunLast; float gunBlend = 1;
    // звуки событий клипов (animations/<клип>.nut: PlaySound): время -> звук
    struct GunEv { float t; Sfx s; };
    std::map<const Clip*, std::vector<GunEv>> gunEvents;
    void loadGunEvents(const Clip* c, const std::string& name);
    void updateGunAnim(float dt);
    // ---- катана в обычной версии (w1_sword_energetic: AnimationSet Katana, клипы тела animations/sword/top_*) ----
    // руки — тело героя в позе клипа, камера на camera_attachment головы; меч — на кости RightHandSlot
    struct KClip { const Clip* c = nullptr; std::vector<GunEv> ev; float swS = -1, swE = -1, swish = -1; float len = 0.5f; };
    KClip kIdle, kRun, kMount, kReload, kStart[8], kLoop[8], kCut[8], kStop[8], kBack[8], kFast[2];
    bool katana = false, kReady = false, kFirePrev = false, kFirePrevLog = false, kWallDone = false, kSwished = false;
    int kState = 0, kDir = 0, kLastDir = -1;   // 0 покой, 1 достаёт, 2 замах, 3 держит (заряд), 4 удар, 5 возврат
    float kT = 0, kPrevT = -1, kCharge = 0, kBonus = 1, kLook[2] = {0, 0}, kPrevYaw = 1e9f, kPrevPitch = 0, kSpeed = 0, kIdleT = 0;
    const KClip* kCur = nullptr; std::vector<Xform> kFrom, kLast; float kBlend = 1;
    std::vector<char> kHitE, kHitP;
    std::vector<float> kWorld, kPal;
    Sfx kShow, kSwish, kSwishE, kHitFlesh, kImpMetal, kImpStone, kEffort;
    float kCutRate = 1.f / 3.f;   // скорость клипа удара
    float kCutSpeed = 4.3f;       // ускорение удара (пользователь: резко, чуть медленнее 5x)
    float kStartSpeed = 1.8f;     // ускорение замаха
    float kAx[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};   // оси camera_attachment -> (вправо, вперёд, вверх) камеры
    void initKatana(const Archives& A);
    void loadKClip(const Archives& A, KClip& k, const std::string& name);
    void kSet(int st, float t = 0);
    const KClip* kClipNow(bool& loop) const;
    void updateKatana(Level& lvl, const Player& pl, const float* eye, const float* fwd, bool fire, float dt);
    void drawKatana(const float* VP, const float* s, const float* fwd, const float* u, const float* eye, const float* fog);
    std::vector<float> world, pal;
    std::vector<Xform> pose;
    void setAnim(Enemy& e, const char* name, bool loop);
public:
    bool loadWaypoints(const Archives& A, const std::string& rhm);
    // рёбра графа путей: по 6 чисел (a, b) на ребро, каждое один раз — для аудита невидимых стен
    void dropChildBlockers(Level& lvl, int ent);
    int physEntByBox(int box) const { for (size_t i = 0; i < phys.size(); i++) if (phys[i].box == box) return phys[i].ent; return -2; }   // -2 — не физ. предмет
    void navSegments(std::vector<float>& out) const {
        out.clear();
        for (size_t i = 0; i < nav.adj.size(); i++) for (auto& e : nav.adj[i]) if ((size_t)e.first > i)
            for (int k = 0; k < 2; k++) { size_t n = k ? (size_t)e.first : i; out.insert(out.end(), &nav.p[n * 3], &nav.p[n * 3] + 3); }
    }
private:
    // граф путей уровня (<уровень>.waypoints): узлы и рёбра
    struct Nav { std::vector<float> p; std::vector<std::vector<std::pair<int, float>>> adj; } nav;
    int navBudget = 0;
    int navNearest(const Collision& col, const float* pos) const;
    bool navPath(int from, int to, std::vector<int>& out) const;
    void enemySteer(Enemy& e, const EnemyDef& df, const Collision& col, const float* target, float dt, float* dir);
    bool startSpecial(Enemy& e, int spec, const char* anim, float turnK, bool root);
    bool tryDodge(Enemy& e, const Collision& col);
    void rootMotion(Enemy& e, const Collision& col, float dt);
    void at(const Sfx& s, const float* pos, float vol, float range = 40);
    void drop(Level& lvl, const Enemy& e);
    const Sfx* pickupSound(const std::string& name) const;
};
