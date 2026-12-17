// HR Redux Mobile — объекты уровня как в оригинале: имена (ObjectName), вложенность (Objects), события
// (OnUse, OnBreak, OnExplode, OnDamage, OnActivate, OnDeactivate, OnEnter...) со списками действий
// { Object, Func, Delay }. Пути к объектам: "" и "." — сам, ".." — родитель, ".имя" — свой ребёнок,
// "имя.ребёнок" — по имени (сначала среди своих, затем на всём уровне). Функции: "" и Activate(),
// Deactivate(), DestroySelf(), SetVisible(b), Pin(b), SetImmortal(b), ApplyDamage(::QDamageInfo(N)).
// animpath двигает ControlledObjects по точкам Verts (Position, Orientation, T; Duration), blocker — коробка
// столкновений Size. Автор: dimobox
#pragma once
#include <functional>
#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

class Level;

struct EntAct { std::string obj, func; float delay = -1; };

struct Ent {
    bool movedLog = false;   // отладка: двигается без коробки
    enum Kind { Generic, Animpath, Blocker, Button, Barrier, Trigger, Phys, Spawn, Counter, Lift };
    std::string name, ext, chain;
    int kind = Generic;
    int parent = -1;
    std::vector<int> kids;
    float m0[16], m[16];          // мир при расстановке и сейчас
    int inst = -1, box = -1, phys = -1;
    bool active = true, destroyed = false, visible = true;
    bool isCable() const { return ext == "cable" || chain.rfind("cable|",0)==0; }
    bool fieldTrigger() const { return chain.find("barrier_trigger") != std::string::npos; }
    bool fieldRay() const { return !bpts.empty() && btex.find("barrier") != std::string::npos; }
    bool fieldChildren = false; // ActivateChildrenDependent of scripted field banks
    int lostPowerFrom = -1;
    std::map<std::string, std::vector<EntAct>> ev;
    // animpath
    std::vector<std::string> ctrl;
    std::vector<float> T, P, Q;   // время (с), позиции (3), кватернионы (w,x,y,z)
    float t = -1, dir = 1;        // текущее время пути (<0 — стоит)
    bool oneShot = true, usePos = false, loop = false, startEvents = false;
    std::string outro;           // OutroObject при завершении уровня без NextLevel
    float prog = 0, goal = -1;    // где путь стоит (с) и цель GoTo (<0 — нет)
    std::vector<int> ctrlIds;
    // blocker: коробка в локальных координатах; trigger: многоугольник Verts (XY) высотой Height
    float tmin[3] = {-1, -1, -1}, tmax[3] = {1, 1, 1};
    std::vector<float> poly; float height = 3;
    int blockType = 0;            // blocker.BlockType
    bool inside = false, once = false;
    std::string liftFrom, liftTo; // trigger_lift_dirty_hack: парные кабины
    // spawnpoint: сколько врагов, сколько живы, при какой доле убитых OnRatioKilled
    int spawnTotal = 0, spawnAlive = 0, spawnDone = 0, spawnCount = 1, lifetime = 1, activations = 0;
    float ratio = 100; bool ratioFired = false, actor = false;
    bool liftAgent = false;  // SpawnTemplate.Tags содержит "winda" (low3)
    // script_count_activates
    int counter = 0, need = 2; bool resetOnEnd = false;
    float offAt = -1;   // ActivateForTime
    // script_object: ScriptActivate из текста шаблона — вызовы GetObjectByName("x").F() по порядку (у qm_Parent),
    // защиты GetPrivateVal/SetPrivateVal («только один раз», «уже взорвано»)
    bool script = false; std::vector<EntAct> sacts; std::vector<std::string> sguard, sset;
    std::set<std::string> priv;   // SetPrivateVal объекта
    // original scripted dialogue/objective objects; text fields are localization keys
    bool story = false, storyLook = false, storyOnce = true, storyDone = false, storyHint = false;
    int storyKind = 0, hintId = -1; // 1 message, 2 briefing, 3 objective add, 4 objective update
    bool storyBriefing = false;
    enum ObjectiveStatus { None, Available, Completed, Failed } objectiveStatus = None;
    std::string storyText, storyTitle, storyDesc, storyPortrait, storyVoice, objectiveId;
    int fx = 0; float fxTtl = 10;   // 1 — искры fx_explodable_lightning (TimeToLive)
    std::string snd;              // soundemitter: SoundEventName (разово при включении)
    std::string aix; float aixW = 0, aixH = 0, aixAlpha = 1, aixBack=1;
    bool adFallback = false, aixCull=false;
    // camera_shake (script_object): нарастание AttackTime, удержание HoldTime, спад ReleaseTime; сила ShakeAmount в радиусе ShakeDistance
    bool shaker = false; float csA = 0.4f, csH = 0.2f, csR = 1.f, csDist = 8, csAmt = 1, csT = -1; bool csOne = true;
    // кнопка
    std::string extra;            // ExtraType: door, barrier, elevator...; "level_completed" — конец уровня
    std::string next;             // script_level_completed.NextLevel ("_quit" — конец игры)
    float useCd = 0;
    bool upgradeMachine = false, liftButton = false, buttonDisabled = false;
    bool mesh = false;
    bool wantMesh = false;   // у объекта (или его шаблона) есть модель — дети-ореолы/лампы без неё не ставятся
    bool used = false;
    bool locked = false, ignoreUnsafe = false, unusable = false;   // unusable: SetUseable(false)
      // кнопка: «заблокирована», пока рядом живые враги (IgnoreUnsafeArea — без этого)
    // lightning: лучи между точками Verts (локальные), texture, ширина, число жил, разброс изломов (segmentMaxMoveDist)
    std::vector<float> bpts; std::string btex; float bw = 0.1f, bjit = 0; int bn = 1; bool bfx = false;
    // лифт (misc/lift.nut): путь кабины, двери-animpath и какие из них закрыты на этапе 0/1
    std::string liftPath; std::string liftDoor[8]; bool liftClose[2][8] = {}; int liftStage = 0; bool liftRun = false, liftDoorsOp = false;            // кнопка уже нажата (экран button_disabled)            // у объекта есть своя модель (к нему можно прикрепить детей)
};

class World {
    friend struct Checkpoint;
public:
    void clear();
    int add(const Ent& e);
    // путь к объекту относительно from (см. описание выше); -1 — не найден
    int find(int from, const std::string& path) const;
    void fire(int e, const std::string& ev);       // событие объекта: выполнить его список действий
    void call(int e, const std::string& func);     // функция над объектом
    void build(Level& lvl);                        // после Level::finish: коробки столкновений, связи animpath
    void update(float dt, float* player, const float* eye = nullptr, const float* fwd = nullptr, float* yaw = nullptr);   // player: ступни, yaw в радианах
    // кнопка рядом с игроком (для значка «использовать»): индекс или -1
    int usable(const float* eye, const float* fwd) const;
    void use(int e);
    void liftCmd(int lift, const std::string& what);
    int named(const std::string& n) const { auto it = byName.find(n); return it == byName.end() ? -1 : it->second; }
    bool pathAt(int id, float t, float* pos) const;   // точка animpath (мир) во время t
    std::function<void(int ent)> wakeCall;
    std::function<void(const Ent&)> storyCall;
    // Условия взгляда храним только у соответствующих скриптов, не у каждого объекта.
    struct LookHint {
        int ent;
        float minDist, maxDist, cosAngle, radius;
        bool horizontal, trace, fromParent, keepBeyondRange;
        bool visible = false;
    };
    std::vector<LookHint> lookHints;
    int currentHint = -1, currentLook = -1; // контрольная точка маршрута и видимая подсказка независимы
    float checkLookAt = 0, lookSince = 0;
    std::function<void(float amount, float dist, const float* pos)> shakeCall;          // IterateChildren("wakeup"): разбудить врагов точки   // on_activate / on_arrive / on_door_closed / forcegodown / forcegoup

    std::vector<Ent> ents;
    // placeables/doors/door.nut. Храним только у корневых объектов door.
    struct Door {
        int owner=-1, controller=-1, area=-1, occluder=-1;
        int openPath[2]={-1,-1}, closePath[2]={-1,-1}, button[2]={-1,-1};
        float duration=1.5f, busyUntil=0;
        bool open=false, enabled=false;
    };
    std::vector<Door> doors;
    struct Press {
        int owner, path, other, trigger, gap;
        bool live = false, closed = false, checkedProps = false;
        float inverse[16] = {};
        bool contains(const Ent& volume, const float* feet) const;
    };
    std::vector<Press> presses;
    Level* lvl = nullptr;
    // действия над физ. предметом (Game): Pin / SetImmortal / ApplyDamage / DestroySelf
    std::function<void(int phys, const std::string& func, float arg)> physCall;
    std::function<void(int)> checkpointCall;
    std::function<void(const std::string& snd, const float* pos)> sound;
    // spawnpoint включён: Game создаёт врагов (возвращает сколько создано)
    std::function<int(int ent)> spawnCall;
    void childDied(int ent);                       // враг этой точки погиб
    void start();                                  // начало уровня: OnLevelStarted, точки появления с AutoActivate
    float time = 0;
    int unknownFuncs = 0;
    // конец уровня (script_level_completed / script_end_game включён): main грузит следующий уровень
    bool levelDone = false; std::string levelNext;
private:
    std::unordered_multimap<std::string, int> byName;
    struct Pending { float at; int ent; std::string func; int powerSource = -1; };
    void deliver(int target, const std::string& action, int powerSource);
    std::vector<Pending> pending;
    std::vector<int> liftFloors; // ID динамических коробок кабин
    int callDepth = 0;
    void setActive(int e, bool on);
    void destroy(int e);
    void setVisible(int e, bool v);
    void animStep(Ent& a, float dt, bool initializing = false);
    void transferLift(int trigger, float* player, float* yaw);
    void updateDoors(bool initialize = false);
    void goTo(int e, float v);                     // animpath.GoTo(v): к вершине v (дробное — между)
    void liftGo(int lift);
    bool liftRef(int from, const std::string& path, float delay = -1);   // ссылка на script_object лифта
    bool liftDoors(int lift, float to);
    void liftSnd(int lift, const char* path, bool on);
    void childrenOfType(int e, const std::string& type, bool on);
    void place(int e, const float* m);
};
