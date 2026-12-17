// HR Redux Mobile — объекты уровня: имена, события, animpath, блокеры. Автор: dimobox
#include "world.h"
#include "level.h"
#include <android/log.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "HRMobile", __VA_ARGS__)

static bool traceScripts() {
    static const bool enabled = std::getenv("HR_SCRIPTLOG") != nullptr;
    return enabled;
}

static void mulM(const float* a, const float* b, float* r) {
    float t[16];
    for (int c = 0; c < 4; c++) for (int i = 0; i < 4; i++)
        t[c * 4 + i] = a[i] * b[c * 4] + a[4 + i] * b[c * 4 + 1] + a[8 + i] * b[c * 4 + 2] + a[12 + i] * b[c * 4 + 3];
    memcpy(r, t, 64);
}
// обратная аффинная (поворот с масштабом + перенос)
static void invAffine(const float* m, float* r) {
    float a = m[0], b = m[4], c = m[8], d = m[1], e = m[5], f = m[9], g = m[2], h = m[6], k = m[10];
    float det = a * (e * k - f * h) - b * (d * k - f * g) + c * (d * h - e * g);
    if (fabsf(det) < 1e-12f) det = 1e-12f;
    float id = 1.f / det;
    float R[9] = {(e * k - f * h) * id, -(b * k - c * h) * id, (b * f - c * e) * id,
                  -(d * k - f * g) * id, (a * k - c * g) * id, -(a * f - c * d) * id,
                  (d * h - e * g) * id, -(a * h - b * g) * id, (a * e - b * d) * id};
    // R — по строкам: R[0..2] — первая строка обратной
    memset(r, 0, 64);
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) r[j * 4 + i] = R[i * 3 + j];
    for (int i = 0; i < 3; i++) r[12 + i] = -(r[i] * m[12] + r[4 + i] * m[13] + r[8 + i] * m[14]);
    r[15] = 1;
}
static void quatMat(const float* q, float* m) {   // q = (w,x,y,z) -> 3x3 по столбцам в 4x4
    float w = q[0], x = q[1], y = q[2], z = q[3];
    float n = sqrtf(w * w + x * x + y * y + z * z); if (n > 0) { w /= n; x /= n; y /= n; z /= n; }
    float M[16] = {1 - 2 * (y * y + z * z), 2 * (x * y + w * z), 2 * (x * z - w * y), 0,
                   2 * (x * y - w * z), 1 - 2 * (x * x + z * z), 2 * (y * z + w * x), 0,
                   2 * (x * z + w * y), 2 * (y * z - w * x), 1 - 2 * (x * x + y * y), 0, 0, 0, 0, 1};
    memcpy(m, M, 64);
}
static void slerp(const float* a, const float* b, float t, float* r) {
    float d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
    float bb[4] = {b[0], b[1], b[2], b[3]};
    if (d < 0) { d = -d; for (float& x : bb) x = -x; }
    float k0 = 1 - t, k1 = t;
    if (d < 0.9995f) { float th = acosf(d), s = sinf(th); k0 = sinf((1 - t) * th) / s; k1 = sinf(t * th) / s; }
    for (int i = 0; i < 4; i++) r[i] = a[i] * k0 + bb[i] * k1;
}

void World::clear() {
    presses.clear();
    checkpointCall = {};
    doors.clear();
    ents.clear(); byName.clear(); pending.clear(); liftFloors.clear(); time = 0; unknownFuncs = 0; levelDone = false; levelNext.clear();
    lookHints.clear(); currentHint = currentLook = -1; checkLookAt = lookSince = 0;
}

int World::add(const Ent& e) {
    int id = (int)ents.size();
    ents.push_back(e);
    // Загрузчик передаёт name, chain и ext в нижнем регистре. Не собирать
    // строку и не переводить её заново для каждого объекта на каждом кадре.
    ents.back().upgradeMachine = e.name.find("upgrade_machine") != std::string::npos ||
        e.ext.find("upgrade_machine") != std::string::npos || e.chain.find("upgrade_machine") != std::string::npos;
    if (e.kind == Ent::Button && e.parent >= 0 && e.parent < id) {
        int lift = ents[e.parent].parent;
        ents.back().liftButton = lift >= 0 && lift < id && ents[lift].kind == Ent::Lift;
    }
    if (!e.name.empty()) byName.emplace(e.name, id);
    if (e.parent >= 0 && e.parent < id) ents[e.parent].kids.push_back(id);
    return id;
}

static int childByName(const std::vector<Ent>& ents, int e, const std::string& n, int depth = 0) {
    if (e < 0 || depth > 12) return -1;
    for (int k : ents[e].kids) if (ents[k].name == n) return k;
    for (int k : ents[e].kids) { int r = childByName(ents, k, n, depth + 1); if (r >= 0) return r; }
    return -1;
}

int World::find(int from, const std::string& path) const {
    if (path.empty() || path == ".") return from;
    auto descend = [&](int cur, size_t offset) {
        while (cur >= 0 && offset < path.size()) {
            size_t dot = path.find('.', offset);
            cur = childByName(ents, cur, path.substr(offset, dot - offset));
            if (dot == std::string::npos) break;
            offset = dot + 1;
        }
        return cur;
    };
    if (path[0] == '.') {
        // Один и тот же поиск для действий и ControlledObjects: например,
        // .mesh у lift_path — сосед, .on_door_closed у створки — у лифта.
        bool parent = path.size() > 1 && path[1] == '.';
        int scope = parent && from >= 0 ? ents[from].parent : from;
        size_t start = parent ? 2 : 1;
        if (start < path.size() && path[start] == '.') ++start;
        for (int k = 0; scope >= 0 && k <= 4; ++k, scope = ents[scope].parent) {
            int id = descend(scope, start);
            if (id >= 0) return id;
            if (ents[scope].kind == Ent::Lift) break; // не перейти в соседнюю кабину
        }
        return -1;
    }
    int cur;
    size_t dot = path.find('.');
    {
        // первое имя: среди своих, у соседей, затем на всём уровне
        std::string first = path.substr(0, dot);
        cur = childByName(ents, from, first);
        // mesh.blocker_000 у кнопки принадлежит её кабине, даже если
        // соседняя кабина с тем же именем в данный момент ближе.
        if (cur < 0 && dot != std::string::npos && from >= 0 &&
            ents[from].parent >= 0 && ents[ents[from].parent].name == first)
            cur = ents[from].parent;
        if (cur < 0 && from >= 0 && ents[from].parent >= 0) cur = childByName(ents, ents[from].parent, first);
        if (cur < 0) {
            auto r = byName.equal_range(first);
            // одинаковые имена в разных группах (bariera_00_lightning_005 у каждой перегородки) — берём ближайший к вызывающему
            float bd = 1e30f;
            bool sameScope = false;
            for (auto it = r.first; it != r.second; ++it) {
                const Ent& C = ents[it->second];
                if (C.destroyed) continue;
                float d = 0;
                if (from >= 0) for (int k = 0; k < 3; k++) { float q = C.m[12 + k] - ents[from].m[12 + k]; d += q * q; }
                // A top-level gate controller and six nested copies share the same name.
                // A bare reference from the level addresses its sibling before template children.
                const bool local = from >= 0 && ents[from].parent<0 && C.parent<0 &&
                                   first.rfind("garage_gate_engine_",0)==0;
                if ((local && !sameScope) || (local==sameScope && d<bd)) {
                    bd = d; cur = it->second; sameScope=local;
                }
            }
            if (cur < 0 && r.first != r.second) cur = r.first->second;
        }
        if (cur < 0) return -1;
    }
    return dot == std::string::npos ? cur : descend(cur, dot + 1);
}

void World::fire(int e, const std::string& ev) {
    if (e < 0 || e >= (int)ents.size()) return;
    auto it = ents[e].ev.find(ev);
    if (it == ents[e].ev.end()) return;
    if (traceScripts()) LOGI("event %.3f #%d %s.%s actions=%zu", time, e, ents[e].name.c_str(), ev.c_str(), it->second.size());
    std::vector<EntAct> acts = it->second;   // копия: действия могут менять объекты
    for (auto& a : acts) {
        int t = find(e, a.obj);
        if (t < 0 && (a.func.empty() || a.func.rfind("Activate(", 0) == 0) &&
            liftRef(e, a.obj, a.delay)) continue;   // виртуальный script_object из lift.nut
        if (t < 0) { if (unknownFuncs++ < 30 || traceScripts()) LOGI("world: %s.%s — нет объекта '%s' (%s)", ents[e].name.c_str(), ev.c_str(), a.obj.c_str(), a.func.c_str()); continue; }
        if (traceScripts()) LOGI("event link #%d -> #%d %s delay=%.3f %s", e, t, a.obj.c_str(), a.delay, a.func.empty() ? "Activate()" : a.func.c_str());
        const Ent& dst = ents[t];
        // The original OnLeave holds the beams for 0.4 s. A queued
        // Deactivate() must not kill them again after a rapid re-entry.
        if (ev=="OnLeave" && a.delay>0.f && ents[e].fieldTrigger() && dst.parent==e &&
            dst.fieldRay() && a.func=="Deactivate()") {
            if (dst.active) ents[t].offAt = time + a.delay;
            continue;
        }
        const bool circuit = ev=="OnBreak" && ents[e].kind==Ent::Phys &&
             a.func.rfind("Deactivate(",0)==0 && (dst.isCable() || dst.kind==Ent::Barrier ||
             dst.fieldTrigger() || dst.fieldRay() || dst.kind==Ent::Blocker);
        if (a.delay > 0) pending.push_back({time + a.delay, t, a.func, circuit?e:-1});
        else deliver(t, a.func, circuit?e:-1);
    }
}

static bool argBool(const std::string& f) {
    size_t p = f.find('(');
    if (p == std::string::npos) return true;
    const size_t start = f.find_first_not_of(" \t\r\n", p + 1);
    if (start == std::string::npos) return true;
    return f.compare(start, 5, "false") != 0 && f[start] != '0';
}

void World::deliver(int t, const std::string& fn, int source) {
    // Only explicit OnBreak links disconnect a circuit. Keep the original delays.
    if (source>=0 && t>=0 && t<(int)ents.size() && !ents[t].destroyed) {
        auto& dst=ents[t];
        if (dst.lostPowerFrom>=0) return;
        dst.lostPowerFrom=source;
        if (lvl && dst.inst>=0) lvl->lightsOff(dst.inst);
        LOGI("power: #%d -> #%d %s off t=%.3f",source,t,dst.name.c_str(),time);
    }
    call(t,fn);
}

void World::call(int e, const std::string& fn) {
    if (e < 0 || e >= (int)ents.size()) return;
    if (ents[e].destroyed || callDepth >= 48) {
        if (traceScripts()) LOGI("call skipped %.3f #%d %s (%s) %s", time, e, ents[e].name.c_str(), ents[e].destroyed ? "destroyed" : "recursion", fn.c_str());
        return;
    }
    struct CallScope { int& depth; ~CallScope() { --depth; } } scope{callDepth};
    ++callDepth;
    std::string f = fn;
    size_t start = f.find_first_not_of(" \t\r\n");
    f.erase(0, start);
    Ent& E = ents[e];
    if (traceScripts()) LOGI("call %.3f #%d %s %s", time, e, E.name.c_str(), f.empty() ? "Activate()" : f.c_str());
    if (f.empty() || f.rfind("Activate(", 0) == 0) setActive(e, true);
    else if (f.rfind("Deactivate(", 0) == 0) setActive(e, false);
    else if (f.rfind("DestroySelf(", 0) == 0) destroy(e);
    else if (f.rfind("SetVisible(", 0) == 0) setVisible(e, argBool(f));
    else if (f.rfind("PlayAnimation(", 0)==0 && E.ext=="junkyard_wagon" && lvl)
        lvl->playWagon(E.inst,f);
    else if (f.rfind("Pin(", 0) == 0) { if (E.phys >= 0 && physCall) physCall(E.phys, "Pin", argBool(f) ? 1.f : 0.f); }
    else if (f.rfind("SetImmortal(", 0) == 0) { if (E.phys >= 0 && physCall) physCall(E.phys, "SetImmortal", argBool(f) ? 1.f : 0.f); }
    else if (f.rfind("ApplyDamage(", 0) == 0) {
        float dmg = 100;
        size_t p = f.find("QDamageInfo(");
        if (p != std::string::npos) dmg = (float)atof(f.c_str() + p + 12);
        if (E.phys >= 0 && physCall) physCall(E.phys, "ApplyDamage", dmg);
    }
    else if (f.rfind("Use(", 0) == 0) use(e);
    else if (f.rfind("ActivateForTime(", 0) == 0) { setActive(e, true); E.offAt = time + (float)atof(f.c_str() + 16); }
    else if (f.rfind("FireEvent(", 0) == 0) {
        size_t q = f.find('"'), q2 = q == std::string::npos ? q : f.find('"', q + 1);
        if (q2 != std::string::npos) fire(e, f.substr(q + 1, q2 - q - 1));
    }
    else if (f.rfind("__lift ", 0) == 0) liftRef(e, f.substr(7));
    else if (f.rfind("GoTo(", 0) == 0) goTo(e, (float)atof(f.c_str() + 5));
    else if (f.rfind("ActivateIfParentActivated(", 0) == 0) { if (E.parent >= 0 && ents[E.parent].active && !ents[E.parent].destroyed) setActive(e, true); }
    else if (f.rfind("DeactivateChildrenOfType(", 0) == 0 || f.rfind("ActivateChildrenOfType(", 0) == 0) {
        size_t p = f.find("TYPE_");
        if (p != std::string::npos) { std::string ty = f.substr(p + 5); ty = ty.substr(0, ty.find(')')); childrenOfType(e, ty, f[0] == 'A'); }
    }
    else if (f.rfind("SetUseable(", 0) == 0) {
        E.unusable = !argBool(f);
        // OnButtonEnable может прийти после поездки, начатой внешним
        // триггером, когда AutoActivate=false и игрок кнопку ещё не нажимал.
        if (E.liftButton && !E.unusable && !E.buttonDisabled) {
            E.active = true;
            E.used = false;
        }
    }
    else if (f.rfind("AddObjectEvent(", 0) == 0) {   // AddObjectEvent(0.5, "Activate()")
        size_t q = f.find('"'), q2 = q == std::string::npos ? q : f.find('"', q + 1);
        if (q2 != std::string::npos) pending.push_back({time + std::max(0.f, (float)atof(f.c_str() + 15)), e, f.substr(q + 1, q2 - q - 1)});
    }
    else if (f.rfind("IterateChildren(", 0) == 0 && f.find("wakeup") != std::string::npos) { if (wakeCall) wakeCall(e); }
    else if (f.rfind("SetCurrentHint(", 0) == 0) {
        // trigger.nut: адресат сам является контрольной точкой. Ближайшая реплика с ней не связана.
        if (E.hintId >= 0) {
            currentHint = e;
            if (traceScripts()) LOGI("hint checkpoint: #%d %s id=%d", e, E.name.c_str(), E.hintId);
        }
    }
    else if (f.rfind("PassHint(", 0) == 0) { if (currentHint == e) currentHint = -1; }
    else if (f.rfind("SetPrivateVal(", 0) == 0) {
        // Логические флаги для проверок GetPrivateVal в ScriptActivate.
        size_t begin = f.find('"'), end = begin == std::string::npos ? begin : f.find('"', begin + 1);
        size_t comma = f.find(',', end), close = f.find(')', comma);
        if (close != std::string::npos) {
            std::string key = f.substr(begin + 1, end - begin - 1);
            for (char& c : key) c = (char)tolower((unsigned char)c);
            std::string val = f.substr(comma + 1, close - comma - 1);
            val.erase(std::remove_if(val.begin(), val.end(), [](unsigned char c) { return isspace(c); }), val.end());
            if (val == "true" || val == "1") { E.priv.insert(key); return; }
            if (val == "false" || val == "0" || val == "null") { E.priv.erase(key); return; }
        }
        if (unknownFuncs++ < 40 || traceScripts()) LOGI("world: %s — неизвестное значение '%s'", E.name.c_str(), f.c_str());
    }
    else if (f.rfind("IterateChildren(", 0) == 0 || f.find("q_squadManager") != std::string::npos
             || f.rfind("SetBlinking(", 0) == 0 || f.rfind("SetShadowState(", 0) == 0 || f.rfind("IgnoreParentShadowcaster(", 0) == 0
             || f.rfind("SetTarget(", 0) == 0) {
        if (traceScripts()) LOGI("call unsupported %.3f #%d %s %s", time, e, E.name.c_str(), f.c_str());
    } else if (unknownFuncs++ < 40 || traceScripts()) LOGI("world: %s — функция '%s' не поддержана", E.name.c_str(), f.c_str());
}

#include "spawn_groups.inc"

void World::setActive(int e, bool on) {
    Ent& E = ents[e];
    if (E.destroyed) return;
    if (on && E.lostPowerFrom>=0) return;
    if (on && checkpointCall && (E.ext=="script_save_game" || E.chain.find("script_save_game|")!=std::string::npos)) {
        checkpointCall(e);
        return;
    }
    if (E.ext=="script_barrier_fx" && E.parent>=0 && ents[E.parent].fieldTrigger()) {
        // Squirrel constructs the sibling names in a loop. A static script
        // parser cannot recover those calls. Never address a neighbouring bank
        // with the same child names (notably the multiple Atlas triggers).
        const Ent& bank=ents[E.parent];
        if (on && (!bank.active || bank.destroyed || bank.lostPowerFrom>=0)) return;
        E.active=on;
        int rays=0;
        for (int id:bank.kids) {
            Ent& ray=ents[id];
            if (!ray.fieldRay() || ray.destroyed) continue;
            if (on) setActive(id,true);
            else if (ray.active && ray.offAt<0.f) ray.offAt=time+.4f;
            ++rays;
        }
        if (traceScripts()) LOGI("power: %s %s rays=%d t=%.3f", bank.name.c_str(),on?"enter":"leave",rays,time);
        return;
    }
    if (E.fieldRay()) E.offAt=-1.f;
    if (E.name == "controller" && E.parent >= 0 && ents[E.parent].chain.find("|door|") != std::string::npos) {
        // Запрос кнопки хранится пять секунд. Повторный вызов продлевает
        // его, независимый запрос триггера действует, пока игрок внутри.
        E.active = on;
        E.offAt = on ? time + 5.f : -1.f;
        return;
    }
    if (on && E.kind == Ent::Generic && (E.name == "on_activate" || E.name == "on_arrive" || E.name == "on_door_closed" || E.name == "forcegodown" || E.name == "forcegoup")) {
        int L = E.parent;
        for (int k = 0; L >= 0 && ents[L].kind != Ent::Lift && k < 3; k++) L = ents[L].parent;
        if (L >= 0 && ents[L].kind == Ent::Lift) {   // script_object лифта (ScriptActivate в lift.nut) — нативно
            if ((E.name == "forcegodown" || E.name == "forcegoup") && (ents[L].liftRun || ents[L].liftDoorsOp)) { pending.push_back({time + 1.f, e, "Activate()"}); return; }
            liftCmd(L, E.name);
            return;
        }
    }
    if (on && E.ext == "script_activate_ai_by_tag3" && wakeCall) {
        // low3: winda_stop по сигналу из башни будит оставшихся агентов
        // группы winda. Их координаты при этом не меняются.
        for (size_t i = 0; i < ents.size(); ++i)
            if (ents[i].kind == Ent::Spawn && ents[i].liftAgent && !ents[i].actor && !ents[i].destroyed)
                wakeCall((int)i);
    }
    if (E.shaker) { if (on) E.csT = 0; else E.csT = -1; }
    if (!on && currentLook == e) currentLook = -1;
    if (on && E.story && !E.storyLook && (!E.storyOnce || !E.storyDone)) {
        E.storyDone = E.storyOnce;
        if (storyCall) storyCall(E);
    }
    if (on && E.script) {   // ScriptActivate: защиты PrivateVal у владельца, затем вызовы по порядку
        int ow = E.parent >= 0 ? E.parent : e;
        for (auto& g : E.sguard) if (ents[ow].priv.count(g)) {
            if (traceScripts()) LOGI("script guard #%d %s blocked by #%d %s", e, E.name.c_str(), ow, g.c_str());
            return;
        }
        for (auto& s : E.sset) ents[ow].priv.insert(s);
        std::vector<EntAct> acts = E.sacts;
        for (auto& a : acts) {
            int t = find(ow, a.obj); if (t < 0) t = find(e, a.obj);
            if (t >= 0 && t != e) call(t, a.func);
            else if (traceScripts()) LOGI("script skipped #%d %s target '%s' %s (%s)", e, E.name.c_str(), a.obj.c_str(), a.func.c_str(), t < 0 ? "missing" : "self");
        }
        return;
    }
    if (on && E.fx == 1 && !E.active && E.fxTtl > 0) E.offAt = time + E.fxTtl;
    if (on && !E.active && !E.snd.empty() && sound) sound(E.snd, &E.m[12]);
    bool was = E.active;
    E.active = on;
    if (E.liftButton) E.buttonDisabled = !on;
    else if (E.kind==Ent::Button && E.chain.find("button_panel")!=std::string::npos) {
        // An explicitly reactivated panel is reusable (e.g. low3b after
        // po_barierze_000). It must also switch back from the "used" screen.
        if (on) { E.used=false; E.unusable=false; }
        if (was!=on) fire(e,on?"OnButtonEnable":"OnButtonDisable");
    }
    if (lvl && E.isCable()) lvl->setPowered(E.inst,on);
    if (E.fieldTrigger() && (!on || E.fieldChildren)) {
        // Power cut overrides the visual hold. Arming a proximity trigger
        // while the player stands inside must detect a fresh entry.
        if (!on) E.inside=false;
        for (int child : E.kids) {
            Ent& c=ents[child];
            if (!on && c.ext=="script_barrier_fx") c.active=false;
            if (!c.fieldRay() && c.chain.find("flare_barrier")==std::string::npos) continue;
            if (E.lostPowerFrom>=0) c.lostPowerFrom=E.lostPowerFrom;
            if (c.active!=on || c.offAt>=0) setActive(child,on);
            if (!on && lvl && c.box>=0) lvl->col.enableBox(c.box,false);
        }
    }
    if (on && E.extra == "level_completed" && !levelDone) {
        // Финал dlc1_boss_arena задаёт OutroObject вместо NextLevel.
        // Без него обработчик пустого NextLevel отправлял игрока на следующую карту.
        if (E.next.empty() && !E.outro.empty()) {
            int target = find(e, E.outro);
            if (target >= 0 && target != e && !ents[target].destroyed) {
                LOGI("world: outro %s -> %s", E.name.c_str(), E.outro.c_str());
                call(target, "Activate()");
                if (levelDone) return;
            } else LOGI("world: outro missing %s -> %s", E.name.c_str(), E.outro.c_str());
        }
        levelDone = true; levelNext = E.next;
        LOGI("world: конец уровня (%s), дальше '%s'", E.name.c_str(), E.next.c_str());
    }
    if (E.kind == Ent::Spawn) {
        if (on && E.activations < E.lifetime) {
            E.activations++;
            int n = spawnCall && !E.actor ? spawnCall(e) : 0;
            E.spawnTotal += n; E.spawnAlive += n; E.ratioFired = false;
            if (n > 0) fire(e, "OnChildrenSpawn");
        }
        E.active = false;
        return;
    }
    if (E.kind == Ent::Counter) {
        if (on && E.ext=="spawnpointgroup") {
            if (updateSpawnGroup(*this,E)) fire(e,"OnCounterHit");
        } else if (on) {
            E.counter++;
            if (E.counter == E.need) { fire(e, "OnCounterHit"); if (E.resetOnEnd) E.counter = 0; }
        }
        E.active = false;
        return;
    }
    if (E.kind == Ent::Animpath) {
        if (on) {
            E.ctrlIds.clear();
            for (auto& c : E.ctrl) { int id = find(e, c); if (id >= 0) E.ctrlIds.push_back(id); }
            E.t = 0; E.dir = 1; E.goal = -1;
            if (E.startEvents && !E.T.empty()) fire(e, "OnPathStarted");
        } else E.t = -1;
    } else if (E.kind == Ent::Blocker) {
        if (lvl) lvl->col.enableBox(E.box, on);
    } else if (!E.bpts.empty() && E.box >= 0) {   // лучевая перегородка: невидимая стена, пока луч включён
        if (lvl) lvl->col.enableBox(E.box, on && E.visible && !E.destroyed);
    } else if (E.kind == Ent::Barrier) {
        if (lvl) { lvl->col.enableBox(E.box, on && E.visible); lvl->setHidden(E.inst, !on || !E.visible); }
        if (sound && was != on) sound(on ? "energy_barrier_start" : "energy_barrier_stop", &E.m[12]);
    }
    if (was != on || E.kind == Ent::Animpath || E.kind == Ent::Generic) fire(e, on ? "OnActivate" : "OnDeactivate");
}

void World::destroy(int e) {
    Ent& E = ents[e];
    if (E.destroyed) return;
    E.destroyed = true; E.active = false; E.t = -1;
    if (currentHint == e) currentHint = -1;
    if (currentLook == e) currentLook = -1;
    if (lvl) { if (E.inst >= 0) lvl->setHidden(E.inst, true); if (E.box >= 0) lvl->col.enableBox(E.box, false); }
    if (E.phys >= 0 && physCall) physCall(E.phys, "DestroySelf", 0);
    if (E.kind == Ent::Barrier && sound) sound("energy_barrier_stop", &E.m[12]);
    fire(e, "OnDestroy");
    std::vector<int> kids = E.kids;
    for (int k : kids) destroy(k);
}

void World::setVisible(int e, bool v) {
    Ent& E = ents[e];
    E.visible = v;
    const bool field = E.kind==Ent::Barrier || E.fieldRay();
    const bool show = v && !E.destroyed && (!field || (E.active && E.lostPowerFrom<0));
    if (lvl && E.inst >= 0) lvl->setHidden(E.inst, !show);
    if (E.phys>=0 && physCall) physCall(E.phys,"SetVisible",show?1.f:0.f);
    if (lvl && field) lvl->col.enableBox(E.box,show);
}

void World::place(int e, const float* M) {
    Ent& E = ents[e];
    float inv[16]; invAffine(E.m, inv);
    float rel[16]; mulM(M, inv, rel);   // приращение: новое = rel * старое
    memcpy(E.m, M, 64);
    if (lvl) { if (E.inst >= 0) lvl->moveInstance(E.inst, M); if (E.box >= 0) lvl->col.setBox(E.box, M); }
    if (lvl && E.inst >= 0 && E.box < 0 && !E.movedLog && lvl->col.groupTris(E.inst) > 0) {   // двигается, а сталкивается на старом месте
        E.movedLog = true; LOGI("world: %s (%s) двигается без коробки, %zu треугольников на месте", E.name.c_str(), E.chain.c_str(), lvl->col.groupTris(E.inst));
    }
    std::vector<int> kids = E.kids;
    for (int k : kids) { float km[16]; mulM(rel, ents[k].m, km); place(k, km); }
}

bool World::pathAt(int id, float t, float* pos) const {
    if (id < 0 || id >= (int)ents.size()) return false;
    const Ent& a = ents[id];
    if (a.T.empty() || a.P.size() < a.T.size() * 3) return false;
    size_t n = a.T.size(), i = 0;
    while (i + 1 < n && a.T[i + 1] < t) i++;
    float p[3];
    if (i + 1 >= n || t <= a.T[0]) memcpy(p, &a.P[(t <= a.T[0] ? 0 : n - 1) * 3], 12);
    else {
        float d = a.T[i + 1] - a.T[i], k = d > 1e-6f ? (t - a.T[i]) / d : 1.f;
        k = std::max(0.f, std::min(1.f, k));
        for (int j = 0; j < 3; j++) p[j] = a.P[i * 3 + j] + (a.P[(i + 1) * 3 + j] - a.P[i * 3 + j]) * k;
    }
    // ключи пути движения ИИ — в осях, обратных повороту animpath (проверено: прыжок гориллы level2 animpath_006
    // приземляется у camera_shake_001/002 на улице, а не за стеной)
    const float* A = a.m0;
    for (int j = 0; j < 3; j++) pos[j] = A[4 * j] * p[0] + A[4 * j + 1] * p[1] + A[4 * j + 2] * p[2] + A[12 + j];
    return true;
}

void World::animStep(Ent& a, float dt, bool initializing) {
    if (a.T.empty() || a.P.size() < a.T.size()*3 || a.Q.size() < a.T.size()*4) { a.t = -1; return; }
    float maxT = a.T.back();
    bool end = false;
    if (a.goal >= 0) {   // GoTo: к цели в любую сторону
        a.t += dt * a.dir;
        if ((a.dir > 0 && a.t >= a.goal) || (a.dir < 0 && a.t <= a.goal)) { a.t = a.goal; end = true; }
    } else {
        a.t += dt;
        if (a.t >= maxT) { if (a.loop && maxT > 0) a.t = fmodf(a.t, maxT); else { a.t = maxT; end = true; } }
    }
    a.prog = a.t;
    size_t n = a.T.size(), i = 0;
    while (i + 1 < n && a.T[i + 1] < a.t) i++;
    float p[3], q[4];
    if (i + 1 >= n) { memcpy(p, &a.P[(n - 1) * 3], 12); memcpy(q, &a.Q[(n - 1) * 4], 16); }
    else {
        float d = a.T[i + 1] - a.T[i], k = d > 1e-6f ? (a.t - a.T[i]) / d : 1.f;
        k = std::max(0.f, std::min(1.f, k));
        k = k * k * (3 - 2 * k);   // плавно, как кривые Безье пути
        for (int j = 0; j < 3; j++) p[j] = a.P[i * 3 + j] + (a.P[(i + 1) * 3 + j] - a.P[i * 3 + j]) * k;
        slerp(&a.Q[i * 4], &a.Q[(i + 1) * 4], k, q);
    }
    // путь в системе координат animpath: смещение и поворот относительно начального положения объекта
    float R[16]; quatMat(q, R);
    float A[16]; memcpy(A, a.m, 64);
    float Ai[16]; invAffine(A, Ai);
    float Ap[3] = {A[0] * p[0] + A[4] * p[1] + A[8] * p[2], A[1] * p[0] + A[5] * p[1] + A[9] * p[2], A[2] * p[0] + A[6] * p[1] + A[10] * p[2]};
    for (int id : a.ctrlIds) {
        Ent& c = ents[id];
        if (c.destroyed) continue;
        float M[16];
        if (a.usePos) {
            float L[16]; memcpy(L, R, 64); memcpy(&L[12], p, 12); L[15] = 1;
            mulM(A, L, M);
        } else {
            // повернуть вокруг своей точки: A·R·A⁻¹ (без переноса) · m0, затем сдвинуть на A·p
            float AR[16]; mulM(A, R, AR);
            float W[16]; mulM(AR, Ai, W);
            W[12] = W[13] = W[14] = 0;
            // путь мог уехать вместе с родителем (двери в кабине лифта): начальное положение — вслед за путём
            float A0i[16]; invAffine(a.m0, A0i);
            float Dm[16]; mulM(A, A0i, Dm);
            float m0[16]; mulM(Dm, c.m0, m0);
            float pos[3] = {m0[12], m0[13], m0[14]};
            m0[12] = m0[13] = m0[14] = 0;
            mulM(W, m0, M);
            for (int k = 0; k < 3; k++) M[12 + k] = pos[k] + Ap[k];
        }
        if (c.phys >= 0 && physCall) continue;   // физ. предметы двигает Game
        place(id, M);
    }
    if (end || initializing) {
        a.t = -1; a.goal = -1;
        if (!initializing) fire((int)(&a - ents.data()), "OnPathCompleted");
    }
}

bool World::Press::contains(const Ent& volume, const float* feet) const {
    float p[3];
    for (int k=0;k<3;++k)
        p[k]=inverse[k]*feet[0]+inverse[k+4]*feet[1]+inverse[k+8]*(feet[2]+.5f)+inverse[k+12];
    if (p[2]<0 || p[2]>volume.height) return false;
    bool inside=false;
    const size_t n=volume.poly.size()/2;
    for (size_t i=0,j=n-1;i<n;j=i++) {
        const float* a=&volume.poly[i*2], *b=&volume.poly[j*2];
        if ((a[1]>p[1])!=(b[1]>p[1]) &&
            p[0]<(b[0]-a[0])*(p[1]-a[1])/(b[1]-a[1])+a[0]) inside=!inside;
    }
    return inside;
}

void World::build(Level& L) {
    lvl = &L;
    presses.clear();
    int boxes = 0, anims = 0;
    for (size_t i = 0; i < ents.size(); i++) {
        Ent& E = ents[i];
        if (E.isCable()) L.setPowered(E.inst,E.active);
        if (E.kind == Ent::Blocker) {
            float mn[3] = {E.tmin[0], E.tmin[1], E.tmin[2]}, mx[3] = {E.tmax[0], E.tmax[1], E.tmax[2]};
            // BlockType 1 стоят прямо перед пультами и рядами столбов по маршрутам ИИ (dlc1_factory_inside, level2) — игрока не держат;
            // игрока держит только 0
            if (E.blockType != 0) continue;
            if (E.parent < 0 && E.name.rfind("blocker_poch", 0) == 0 &&
                L.col.alignStairRamp(E.m, mn, mx))
                LOGI("stairs: aligned %s at %.2f %.2f %.2f", E.name.c_str(), E.m[12], E.m[13], E.m[14]);
            E.box = L.col.addBox(E.m, mn, mx); boxes++;
            L.col.enableBox(E.box, E.active);
        } else if (E.bpts.size() >= 6 && E.btex.find("barrier") != std::string::npos) {
            // лучевая перегородка (texture "beam barrier"): лучи горизонтальные, ~0.3-0.8 м друг от друга —
            // коробка вокруг луча, вниз до соседнего (0.6 м) и чуть вверх; толщина 0.4 м
            float mn[3] = {1e9f, 1e9f, 1e9f}, mx[3] = {-1e9f, -1e9f, -1e9f};
            for (size_t k = 0; k + 2 < E.bpts.size(); k += 3)
                for (int a = 0; a < 3; a++) { mn[a] = std::min(mn[a], E.bpts[k + a]); mx[a] = std::max(mx[a], E.bpts[k + a]); }
            for (int a = 0; a < 2; a++) { mn[a] -= 0.2f; mx[a] += 0.2f; }
            mn[2] -= 0.6f; mx[2] += 0.45f;
            E.box = L.col.addBox(E.m, mn, mx); boxes++;
            L.col.enableBox(E.box, E.active && E.visible && !E.destroyed);
        } else if ((E.kind == Ent::Barrier || E.box == -2) && E.inst >= 0) {
            float mn[3], mx[3];
            float sc = 1.f;
            for (int a = 0; a < 3; a++) sc = std::max(sc, sqrtf(E.m[a * 4] * E.m[a * 4] + E.m[a * 4 + 1] * E.m[a * 4 + 1] + E.m[a * 4 + 2] * E.m[a * 4 + 2]));
            if (E.kind == Ent::Barrier && E.box != -2 && L.col.groupTris(E.inst) > 0) {   // неподвижный барьер с твёрдой моделью: сталкивается её треугольниками
                E.box = -1; L.setHidden(E.inst, !E.active || !E.visible || E.destroyed); continue;
            }
            bool got = L.instModelBox(E.inst, mn, mx);
            // фон (корабли и небо из background_anims): огромные модели на путях — без столкновений, иначе выталкивают героя
            if (got && E.kind != Ent::Barrier && std::max(mx[0] - mn[0], std::max(mx[1] - mn[1], mx[2] - mn[2])) * sc > 60.f) {
                LOGI("world: %s — фон %.0f м, без коробки", E.name.c_str(), std::max(mx[0] - mn[0], std::max(mx[1] - mn[1], mx[2] - mn[2])) * sc);
                got = false;
            }
            // лопасти вентиляторов крутятся по кругу: коробка по габаритам вращалась бы вместе с ними — невидимая стена
            if (got && E.kind != Ent::Barrier && E.chain.find("fan") != std::string::npos) got = false;
            if (got && E.parent >= 0 && ents[E.parent].kind == Ent::Lift) {   // кабина лифта: твёрдый только пол, внутрь можно войти
                LOGI("world: кабина %s коробка z %.2f..%.2f", ents[E.parent].name.c_str(), mn[2], mx[2]);
                mn[2] = -0.3f; mx[2] = 0.02f; E.active = true;   // пол — у точки опоры модели (низ модели бывает ниже: шахта, механизм)
            }
            if (got) {
                if (E.kind == Ent::Barrier) { float c = (mn[1] + mx[1]) * 0.5f; mn[1] = std::min(mn[1], c - 0.15f); mx[1] = std::max(mx[1], c + 0.15f); }
                E.box = L.col.addBox(E.m, mn, mx); boxes++;
                bool cab = E.parent >= 0 && ents[E.parent].kind == Ent::Lift;
                if (!cab) L.col.setBoxMesh(E.box, L.instColTris(E.inst), E.m);   // форма модели, а не её габарит (ворота tk_gate_03 — 36 м)
                L.col.enableBox(E.box, E.active && !E.destroyed);
            } else E.box = -1;
            if (E.kind == Ent::Barrier) { L.setHidden(E.inst, !E.active || !E.visible || E.destroyed); L.col.enableBox(E.box,E.active && E.visible && !E.destroyed); }
        }
    }
    {   // проверка: что поедет по путям, но сталкивается неподвижными треугольниками (после открытия — невидимая стена)
        int nStuck = 0;
        for (size_t i = 0; i < ents.size(); i++) {
            if (ents[i].kind != Ent::Animpath) continue;
            for (auto& c : ents[i].ctrl) {
                int id = find((int)i, c); if (id < 0) continue;
                std::vector<int> st{id};
                while (!st.empty()) {
                    int k = st.back(); st.pop_back();
                    const Ent& K = ents[k];
                    if (K.inst >= 0 && K.box < 0 && L.col.groupTris(K.inst) > 0) {
                        if (nStuck++ < 30) LOGI("world: %s (%s) едет по %s, но сталкивается на месте (%zu тр.)", K.name.c_str(), K.chain.c_str(), ents[i].name.c_str(), L.col.groupTris(K.inst));
                    }
                    for (int g : K.kids) st.push_back(g);
                }
            }
        }
        LOGI("world: подвижных без коробки %d", nStuck);
    }
#ifdef HR_PC
    if (getenv("HR_BOXDBG")) for (size_t i = 0; i < ents.size(); i++) {
        const Ent& E = ents[i];
        if (E.kind == Ent::Button) for (int dk = 0; dk < 8; dk++) for (int hz = 0; hz < 2; hz++) {   // лучи к пульту с 8 сторон: что мешает подойти
            float an = dk * 0.785398f, o[3] = {E.m[12] + cosf(an) * 3.f, E.m[13] + sinf(an) * 3.f, E.m[14] + (hz ? -0.6f : 0.3f)};
            float dd[3] = {-cosf(an), -sinf(an), 0}, t = 0;
            if (!L.col.raycast(o, dd, 2.6f, t)) continue;
            const char* what = "?"; std::string bn;
            if (L.col.lastBox >= 0) { for (auto& B : ents) if (B.box == L.col.lastBox) { bn = "box " + B.name + " (" + B.chain + ")"; break; } what = bn.c_str(); }
            else { bn = std::string(L.instPath(L.col.lastOwner)) + " | " + L.matInfo(L.col.lastTag); what = bn.c_str(); }
            LOGI("btnray %s dir %d z%+.1f: hit %.2f m from start -> %s", E.name.c_str(), dk, hz ? -0.6f : 0.3f, t, what);
        }
        if (E.kind == Ent::Button) LOGI("btndbg %s | chain %s | p %.1f %.1f %.1f", E.name.c_str(), E.chain.c_str(), E.m[12], E.m[13], E.m[14]);
        if (E.box < 0) continue;
        float c[3], be[3] = {0, 0, 0}, za[3] = {0, 0, 0}; L.col.boxCenter(E.box, c); L.col.boxExt(E.box, be, za);
        LOGI("boxdbg %s | kind %d bt %d | chain %s | on %d | c %.1f %.1f %.1f | half %.1f %.1f %.1f | zax %.2f %.2f %.2f | ext %.1f %.1f %.1f", E.name.c_str(), (int)E.kind, E.blockType, E.chain.c_str(), L.col.boxOn(E.box) ? 1 : 0,
             c[0], c[1], c[2], be[0], be[1], be[2], za[0], za[1], za[2], E.tmax[0] - E.tmin[0], E.tmax[1] - E.tmin[1], E.tmax[2] - E.tmin[2]);
    }
#endif
    for (int i=0;i<int(ents.size());++i) if (ents[i].ext=="press_01_a_working") {
        const int first=childByName(ents,i,"animpath_000"), other=childByName(ents,i,"a_animpath_000");
        const int id=childByName(ents,i,"trigger_killer_instant_000");
        if (first<0 || other<0 || id<0 || ents[first].T.size()<5 || ents[other].T.size()<5) continue;
        const Ent& volume=ents[id];
        if (volume.poly.size()<6 || volume.height<=0) continue;
        // All ten paths in this template store complete local transforms.
        // A second multiplication by the original jaw flips the opposite half
        // and displaces both jaws by their initial offsets.
        for (int child:ents[i].kids) if (ents[child].kind==Ent::Animpath)
            ents[child].usePos=true;
        // The small central clearance between the closed meshes is impassable
        // only during the hold. Leave the sides of the machine walkable.
        float lo[3]={volume.poly[0],volume.poly[1],0},hi[3]={lo[0],lo[1],volume.height};
        for (size_t k=2;k<volume.poly.size();++k) {
            lo[k%2]=std::min(lo[k%2],volume.poly[k]);
            hi[k%2]=std::max(hi[k%2],volume.poly[k]);
        }
        float mid=(lo[0]+hi[0])*.5f;
        lo[0]=mid-.45f; hi[0]=mid+.45f;
        const int gap=L.col.addBox(volume.m,lo,hi);
        L.col.enableBox(gap,false);
        presses.push_back({i,first,other,id,gap});
        invAffine(volume.m,presses.back().inverse);
    }
    for (size_t i = 0; i < ents.size(); i++) {
        Ent& E = ents[i];
        if (E.kind != Ent::Animpath) continue;
        anims++;
        if (E.active) { E.active = false; setActive((int)i, true); }
    }
    int nLift = 0;
    liftFloors.clear();
    for (size_t i = 0; i < ents.size(); i++) {
        // Отдельные платформы, например спуск на 33 м в mid1, привязаны
        // напрямую к animpath и не имеют родительского объекта lift.
        if (ents[i].box >= 0 && ents[i].chain.find("|elevator|") != std::string::npos)
            liftFloors.push_back(ents[i].box);
        if (ents[i].kind != Ent::Lift) continue;
        nLift++;
        const int mesh = find((int)i, ".mesh");
        if (mesh >= 0 && ents[mesh].box >= 0) liftFloors.push_back(ents[mesh].box);
        for (int d = 0; d < 8; d++) {
            if (ents[i].liftDoor[d].empty()) continue;
            int path = find((int)i, "." + ents[i].liftDoor[d]);
            if (path < 0 || ents[path].kind != Ent::Animpath) continue;
            Ent& a = ents[path];
            if (a.T.size() < 2 || a.ctrl.size() != 1) continue;
            int door = find(path, a.ctrl.front());
            if (door < 0 || ents[door].parent != mesh || ents[door].destroyed) continue;
            // У lift_hospital и lift_industrial ключи задают готовые позы в
            // осях пути. Повторное умножение на позу модели сдвигало створки
            // на ширину кабины и дважды поворачивало правую створку.
            a.usePos = true;
            a.ctrlIds.assign(1, door);
            // OnSpawn задаёт положение без события завершения и звука дверей.
            a.t = ents[i].liftClose[0][d] ? a.T.back() : a.T.front();
            a.goal = -1;
            animStep(a, 0, true);
        }
    }
    if (nLift) LOGI("world: лифтов %d", nLift);
    updateDoors(true);
    if (!doors.empty()) LOGI("world: door controllers %zu", doors.size());
    int nBlk = 0, nBeam = 0, nBtn = 0, nBtnOn = 0, nBar = 0;
    for (auto& E : ents) {
        if (E.kind == Ent::Blocker) nBlk++;
        if (E.kind == Ent::Barrier) nBar++;
        if (E.kind == Ent::Button) { nBtn++; if (E.active) nBtnOn++; }
        if (!E.bpts.empty() && E.box >= 0) nBeam++;
    }
    LOGI("world: %zu объектов, %zu имён, коробок %d, путей %d; блокеров %d, лучей-стен %d, перегородок %d, кнопок %d (вкл %d)",
         ents.size(), byName.size(), boxes, anims, nBlk, nBeam, nBar, nBtn, nBtnOn);
}

void World::update(float dt, float* pl, const float* eye, const float* fwd, float* yaw) {
    time += dt;
    if (lvl && lvl->hasWagons()) lvl->stepWagons(dt);
    // опора под ногами — коробка (кабина лифта, платформа): после движения путей сдвигаем игрока вместе с ней
    int carry = -1; float c0[3] = {0, 0, 0};
    if (pl && lvl) { carry = lvl->col.boxUnder(pl[0], pl[1], pl[2] + 0.4f, pl[2] - 0.35f); if (carry >= 0) lvl->col.boxCenter(carry, c0); }
    std::vector<Pending> ready;
    auto first = std::stable_partition(pending.begin(), pending.end(), [&](const Pending& p) { return p.at > time; });
    for (auto it = first; it != pending.end(); ++it) ready.push_back(std::move(*it));
    pending.erase(first, pending.end());
    std::stable_sort(ready.begin(), ready.end(), [](const Pending& a, const Pending& b) { return a.at < b.at; });
    for (const Pending& p : ready) deliver(p.ent, p.func, p.powerSource);
    for (auto& E : ents) {
        if (E.kind == Ent::Animpath && E.t >= 0 && !E.destroyed) animStep(E, dt);
        if (E.useCd > 0) E.useCd -= dt;
    }
    for (auto& press:presses) {
        const auto& owner=ents[press.owner];
        const auto& path=ents[press.path];
        const auto& other=ents[press.other];
        const auto& trigger=ents[press.trigger];
        const bool moving=owner.active && !owner.destroyed && !path.destroyed && !other.destroyed &&
                          path.t>=0 && other.t>=0;
        const bool closed=moving && path.t>=path.T[2] && path.t<=path.T[3];
        if (closed!=press.closed) lvl->col.enableBox(press.gap,closed);
        press.closed=closed;
        press.live=moving && trigger.active && !trigger.destroyed;
        if (!press.live) press.checkedProps=false;
        // OnDeactivate destroys the driving paths, including mid-stroke.
        // Return the moving collision and art together instead of sealing the lane.
        if (!moving && (path.destroyed || other.destroyed)) {
            for (int idx:{press.path,press.other}) {
                for (int part:ents[idx].ctrlIds) place(part,ents[part].m0);
                ents[idx].ctrlIds.clear();
            }
        }
    }
    for (size_t i = 0; i < ents.size(); i++)
        if (ents[i].offAt >= 0 && ents[i].offAt <= time) { ents[i].offAt = -1; setActive((int)i, false); }
    for (size_t i = 0; i < ents.size(); i++) {   // camera_shake
        Ent& E = ents[i];
        if (!E.shaker || E.csT < 0 || E.destroyed) continue;
        E.csT += dt;
        float t = E.csT, lv;
        if (t < E.csA) lv = E.csA > 0.001f ? t / E.csA : 1.f;
        else if (E.csH < 0 || t < E.csA + E.csH) lv = 1.f;
        else if (t < E.csA + E.csH + E.csR) lv = 1.f - (t - E.csA - E.csH) / std::max(0.001f, E.csR);
        else { E.csT = -1; if (E.csOne) destroy((int)i); else E.active = false; continue; }
        if (shakeCall) shakeCall(E.csAmt * lv, E.csDist, &E.m[12]);
    }
    if (carry >= 0) {
        float c1[3]; lvl->col.boxCenter(carry, c1);
        float d[3] = {c1[0] - c0[0], c1[1] - c0[1], c1[2] - c0[2]};
        // Кабина B поднимается на 60 м за 5 с, на пике 18 м/с. При 10–15
        // кадрах в секунду это больше метра. Скачок старта пути на 55–60 м
        // по-прежнему не переносит пассажира.
        float maxStep = 1.f;
        if (dt > 0.05f && std::find(liftFloors.begin(), liftFloors.end(), carry) != liftFloors.end())
            maxStep = std::min(3.f, 20.f * dt);
        if (d[0]*d[0] + d[1]*d[1] + d[2]*d[2] < maxStep*maxStep)
            for (int k = 0; k < 3; k++) pl[k] += d[k];
    }
    if (!pl) { updateDoors(); return; }
    // script_lookat_message: один текущий объект, проверка примерно каждые 0.1 с.
    // В речевую очередь такие сообщения не попадают даже при MessageOnce=false.
    if (eye && fwd && time >= checkLookAt) {
        checkLookAt = time + .1f;
        int next = -1;
        float score = -2.f;
        for (auto& hint : lookHints) {
            Ent& E = ents[hint.ent];
            const Ent* parent = hint.fromParent && E.parent >= 0 ? &ents[E.parent] : nullptr;
            if (!E.active || E.destroyed || (parent && parent->destroyed)) {
                hint.visible = false;
                if (currentLook == hint.ent) currentLook = -1;
                continue;
            }
            if (E.storyDone && currentLook != hint.ent && !hint.visible) continue;
            float p[3] = {E.m[12], E.m[13], E.m[14]};
            if (parent && lvl) {
                float mn[3], mx[3];
                if (lvl->instModelBox(parent->inst,mn,mx)) {
                    const float* m = lvl->instM(parent->inst);
                    for (int j=0; j<3; ++j) {
                        p[j] = m[12+j];
                        for (int k=0; k<3; ++k) p[j] += .5f*(mn[k]+mx[k])*m[k*4+j];
                    }
                } else if (parent->box >= 0) lvl->col.boxCenter(parent->box,p);
            }
            float d[3] = {p[0]-eye[0],p[1]-eye[1],p[2]-eye[2]};
            const float dist = sqrtf(d[0]*d[0]+d[1]*d[1]+d[2]*d[2]);
            const bool nearEnough = dist >= hint.minDist && dist <= hint.maxDist && dist > .001f;
            if (currentLook == hint.ent && !nearEnough && !hint.keepBeyondRange) currentLook = -1;
            if (!nearEnough && !hint.visible) continue;
            float facing = d[0]*fwd[0]+d[1]*fwd[1];
            if (hint.horizontal) facing /= std::max(.0001f,sqrtf(fwd[0]*fwd[0]+fwd[1]*fwd[1]));
            else facing += d[2]*fwd[2];
            bool visible = nearEnough && facing >= hint.cosAngle*dist;
            if (visible && hint.trace && lvl) {
                if (!parent) for (int k=0; k<3; ++k) d[k] -= fwd[k]*hint.radius;
                const float len = sqrtf(d[0]*d[0]+d[1]*d[1]+d[2]*d[2]);
                if (len > .001f) {
                    for (float& x : d) x /= len;
                    auto& c = lvl->col;
                    float t;
                    if (c.raycast(eye,d,len,t)) visible = parent &&
                        ((c.lastBox >= 0 && c.lastBox == parent->box) || (c.lastOwner >= 0 && c.lastOwner == parent->inst));
                }
            }
            if (visible == hint.visible) continue;
            hint.visible = visible;
            fire(hint.ent, visible ? "OnAppear" : "OnDissappear");
            if (!visible || E.storyDone || E.destroyed || !E.active || E.storyText.empty() || currentLook == hint.ent) continue;
            if (facing/dist > score) { score = facing/dist; next = hint.ent; }
        }
        if (next >= 0 && !ents[next].destroyed && ents[next].active) {
            currentLook = next;
            lookSince = time;
            ents[next].storyDone = ents[next].storyOnce;
            if (traceScripts()) LOGI("look hint: #%d %s", next, ents[next].storyText.c_str());
        }
    }
    for (size_t i = 0; i < ents.size(); i++) {
        Ent& E = ents[i];
        if (E.kind != Ent::Trigger || E.destroyed || !E.active) continue;
        if (fabsf(pl[0] - E.m[12]) > E.tmax[0] + 2 || fabsf(pl[1] - E.m[13]) > E.tmax[1] + 2) { if (E.inside) { E.inside = false; fire((int)i, "OnLeave"); } continue; }
        float inv[16]; invAffine(E.m, inv);
        float p[3] = {pl[0], pl[1], pl[2] + 0.5f}, l[3];
        for (int k = 0; k < 3; k++) l[k] = inv[k] * p[0] + inv[4 + k] * p[1] + inv[8 + k] * p[2] + inv[12 + k];
        bool in = l[2] >= -1.0f && l[2] <= E.height + 0.5f;
        if (in) {   // точка в многоугольнике (чётность пересечений)
            bool c = false; size_t n = E.poly.size() / 2;
            for (size_t a = 0, b = n - 1; a < n; b = a++) {
                float xa = E.poly[a * 2], ya = E.poly[a * 2 + 1], xb = E.poly[b * 2], yb = E.poly[b * 2 + 1];
                if ((ya > l[1]) != (yb > l[1]) && l[0] < (xb - xa) * (l[1] - ya) / (yb - ya) + xa) c = !c;
            }
            in = c && n >= 3;
        }
        if (in != E.inside) {
            E.inside = in;
            if (E.fieldTrigger() && sound && E.ev.count("OnEnter"))
                sound(in?"energy_barrier_start":"energy_barrier_stop",&E.m[12]);
            if (in) LOGI("world: триггер %s", E.name.c_str());
            if (in && !E.liftFrom.empty() && !E.liftTo.empty()) transferLift((int)i, pl, yaw);
            fire((int)i, in ? "OnEnter" : "OnLeave");
            if (in && E.once) setActive((int)i, false);
        }
    }
    updateDoors();
}

void World::updateDoors(bool initialize) {
    for (Door& d : doors) {
        const Ent& owner = ents[d.owner];
        if (owner.destroyed || ents[d.controller].destroyed) continue;
        if (initialize) {
            // Левые и правые створки заданы абсолютными позами в системе
            // двери. У f_door_01 дополнительные створки включаются OnActivate.
            for (int id : owner.kids) if (ents[id].kind == Ent::Animpath)
                ents[id].usePos = true;
        }
        bool completed = d.busyUntil > 0 && time >= d.busyUntil;
        if (completed) d.busyUntil = 0;
        if (initialize || d.enabled != owner.active || (completed && !d.open)) {
            d.enabled = owner.active;
            for (int id : d.button) if (id >= 0 && !ents[id].destroyed) {
                bool ready = d.enabled && !d.open && !d.busyUntil;
                if (ready) { ents[id].used = false; ents[id].unusable = false; }
                setActive(id, ready);
            }
        }
        if (d.busyUntil > time) continue;
        bool inside = d.area >= 0 && ents[d.area].active && !ents[d.area].destroyed && ents[d.area].inside;
        // Для trigger_door используем уже рассчитанную Game::lockButtons
        // безопасность зоны. Пока игрок в открытом проходе, не зажать его.
        if (!d.open) for (int id : d.button) if (id >= 0 && ents[id].locked) inside = false;
        bool open = d.enabled && (inside || ents[d.controller].active);
        if (open == d.open) continue;
        d.open = open;
        d.busyUntil = time + std::max(.01f, d.duration);
        for (int k = 0; k < 2; ++k) {
            int path = open ? d.openPath[k] : d.closePath[k];
            if (path >= 0 && ents[path].kind == Ent::Animpath) setActive(path, true);
            int button = d.button[k];
            if (open && button >= 0) {
                ents[button].used = true;
                ents[button].unusable = true;
            }
        }
        if (d.occluder >= 0) setActive(d.occluder, !open);
        fire(d.owner, open ? "OnOpen" : "OnClose");
        if (traceScripts()) LOGI("door %.3f #%d %s", time, d.owner, open ? "open" : "close");
    }
}

void World::transferLift(int trigger, float* player, float* yaw) {
    // mid3: в двух шахтах по две независимые кабины. В момент входа
    // в trigger_lift_dirty_hack меняется система координат игрока.
    const Ent& area = ents[trigger];
    auto cabin = [&](const std::string& name) {
        int lift = find(trigger, name);
        if (lift < 0 || ents[lift].kind != Ent::Lift || ents[lift].destroyed) return -1;
        int id = find(lift, ".mesh");
        return id >= 0 && !ents[id].destroyed && ents[id].parent == lift ? id : -1;
    };
    int src = cabin(area.liftFrom), dst = cabin(area.liftTo);
    if (src < 0 || dst < 0 || src == dst) {
        LOGI("world: invalid transfer %s -> %s", area.liftFrom.c_str(), area.liftTo.c_str());
        return;
    }
    float inverse[16], transform[16], point[3];
    invAffine(ents[src].m, inverse);
    mulM(ents[dst].m, inverse, transform);
    for (int j = 0; j < 3; ++j)
        point[j] = transform[j]*player[0] + transform[4+j]*player[1] + transform[8+j]*player[2] + transform[12+j];
    memcpy(player, point, sizeof point);
    if (yaw) *yaw += atan2f(transform[1], transform[0]);
    LOGI("world: transfer %s -> %s (%.2f %.2f %.2f)", area.liftFrom.c_str(), area.liftTo.c_str(), point[0], point[1], point[2]);
}

void World::start() {
    bindSpawnGroups(*this);
    size_t actions = 0, paths = 0, scripts = 0, exits = 0;
    for (const auto& E : ents) {
        for (const auto& ev : E.ev) actions += ev.second.size();
        if (E.script) ++scripts;
        if (E.kind == Ent::Animpath && E.startEvents && E.ev.count("OnPathStarted")) ++paths;
        if (E.extra == "level_completed") ++exits;
    }
    LOGI("scripts: actions=%zu ScriptActivate=%zu OnPathStarted=%zu exits=%zu trace=%d", actions, scripts, paths, exits, (int)traceScripts());
    for (size_t i = 0; i < ents.size(); i++)
        if (ents[i].kind == Ent::Spawn && ents[i].active && !ents[i].destroyed) { ents[i].active = false; setActive((int)i, true); }
    auto r = byName.equal_range("level");
    std::vector<int> ids; for (auto it = r.first; it != r.second; ++it) ids.push_back(it->second);
    for (int id : ids) fire(id, "OnLevelStarted");
}

void World::childDied(int e) {
    if (e < 0 || e >= (int)ents.size()) return;
    Ent& E = ents[e];
    E.spawnAlive = std::max(0, E.spawnAlive - 1);
    E.spawnDone++;
    if (!E.ratioFired && E.spawnTotal > 0 && E.spawnDone * 100.f >= E.ratio * E.spawnTotal - 0.01f) { E.ratioFired = true; fire(e, "OnRatioKilled"); }
    if (E.spawnAlive == 0) fire(e, "OnChildrenDeath");
}

int World::usable(const float* eye, const float* fwd) const {
    int best = -1; float bd = 2.4f;
    for (size_t i = 0; i < ents.size(); i++) {
        const Ent& E = ents[i];
        bool upgradeMachine = E.upgradeMachine;
        if ((E.kind != Ent::Button && !upgradeMachine) || E.destroyed || E.useCd > 0 || !E.active || E.locked || E.unusable) continue;
        float c[3] = {E.m[12] + E.m[8] * 1.3f, E.m[13] + E.m[9] * 1.3f, E.m[14] + E.m[10] * 1.3f};
        if (E.liftButton) {
            // У компактных панелей начало координат уже на высоте руки.
            // Индикатор движется вместе с кабиной и отмечает саму кнопку.
            for (int child : E.kids) if (ents[child].name == "green") {
                memcpy(c, &ents[child].m[12], sizeof c);
                break;
            }
        } else if (E.kind == Ent::Button && E.chain.find("button_panel_02_a_useable") != std::string::npos) {
            // The wall switch origin is already above ground. Aim at its actual display.
            memcpy(c,&E.m[12],sizeof c);
            for(int child:E.kids) if(ents[child].name.find("animatix_env_button_enabled")==0) {
                memcpy(c,&ents[child].m[12],sizeof c); break;
            }
        } else if (E.kind == Ent::Button && E.chain.find("button_panel_03_a_useable") != std::string::npos) {
            // Эта панель крепится прямо на створку на высоте 1.5 м.
            memcpy(c, &E.m[12], sizeof c);
        } else if (upgradeMachine) {
            // The interactable display sits in front of the cabinet, at upgrade_000.
            bool behind=false;
            for (int child : E.kids) if (ents[child].name=="upgrade_000") {
                for (int j=0;j<3;j++) c[j]=ents[child].m[12+j];
                // Look towards the cabinet even when already inside the display's curve.
                float depth=0;
                for (int j=0;j<3;j++) depth+=(eye[j]-c[j])*E.m[4+j];
                behind=depth>1.f;
                if (depth>-.35f) for (int j=0;j<3;j++) c[j]+=E.m[4+j]*(depth+.35f);
                break;
            }
            if (behind) continue;
        }
        float d[3] = {c[0] - eye[0], c[1] - eye[1], c[2] - eye[2]};
        float l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        if (l > bd) continue;
        float hl = sqrtf(d[0] * d[0] + d[1] * d[1]), hf = sqrtf(fwd[0] * fwd[0] + fwd[1] * fwd[1]);
        if (hl > 0.3f && hf > 1e-3f && (d[0] * fwd[0] + d[1] * fwd[1]) / (hl * hf) < 0.35f) continue;
        bd = l; best = (int)i;
    }
    return best;
}

void World::use(int e) {
    if (e < 0 || e >= (int)ents.size()) return;
    Ent& E = ents[e];
    if (E.destroyed || E.useCd > 0) return;
    E.useCd = 1.5f;
    LOGI("world: использован %s%s", E.name.c_str(), E.locked ? " (заблокирован)" : "");
    const int terminalCue = childByName(ents, e, "sound_onterminalactivated");
    if (terminalCue >= 0 && !ents[terminalCue].snd.empty()) {
        // Пульт запускает активацию через скрипт. Нативный Use включает тот же эмиттер один раз.
        ents[terminalCue].active = false;
        setActive(terminalCue, true);
    } else if (sound && E.chain.find("button_panel") != std::string::npos) {
        sound("screen-touch", &E.m[12]);
    }
    fire(e, "OnUse");
    E.used = true;
    E.active = false;   // кнопка срабатывает один раз (как в оригинале: дальше «выключена»)
    fire(e, "OnButtonDisable");
}

// ---------------- GoTo, лифты ----------------
void World::goTo(int e, float v) {
    if (e < 0 || e >= (int)ents.size()) return;
    Ent& E = ents[e];
    if (E.kind != Ent::Animpath || E.T.empty() || E.destroyed) return;
    int n = (int)E.T.size();
    v = std::max(0.f, std::min((float)(n - 1), v));
    int i = (int)v; float fr = v - i;
    float tg = i + 1 < n ? E.T[i] + (E.T[i + 1] - E.T[i]) * fr : E.T[n - 1];
    if (E.ctrlIds.empty()) for (auto& c : E.ctrl) { int id = find(e, c); if (id >= 0) E.ctrlIds.push_back(id); }
    float cur = E.t >= 0 ? E.t : E.prog;
    bool starting = E.t < 0 && tg != cur;
    E.t = cur; E.goal = tg; E.dir = tg >= cur ? 1.f : -1.f;   // уже на месте — завершится на следующем шаге
    E.active = true;
    if (starting) fire(e, "OnActivate");
    if (E.startEvents && tg != cur) fire(e, "OnPathStarted");
}

void World::liftSnd(int L, const char* path, bool on) {
    int id = find(L, std::string(".") + path);
    if (id >= 0) { ents[id].active = false; if (on) setActive(id, true); }
    if (sound && on) {
        std::string p = path;
        int mesh = find(L, ".mesh");
        const float* at = mesh >= 0 ? &ents[mesh].m[12] : &ents[L].m[12];
        const char* s = p.find("door") != std::string::npos ? "lift_doors" : p.find("start") != std::string::npos ? "lift_start"
                      : p.find("stop") != std::string::npos ? "lift_stop" : "";
        if (*s) sound(s, at);
    }
}

bool World::liftDoors(int L, float to) {
    bool any = false;
    for (int i = 0; i < 8; i++) {
        Ent& Lf = ents[L];
        if (Lf.liftDoor[i].empty() || Lf.liftClose[Lf.liftStage][i]) continue;   // CloseDoorNOnStageM == false — эти двери ходят
        int id = find(L, "." + Lf.liftDoor[i]);
        if (id >= 0 && ents[id].kind == Ent::Animpath && !ents[id].destroyed && !ents[id].T.empty()) {
            // Раздвижные двери башни проходят четыре ключа с поворотом.
            goTo(id, to * (float)(ents[id].T.size() - 1));
            any = true;
        }
        else if (unknownFuncs++ < 40) LOGI("world: лифт %s — нет двери '%s'", Lf.name.c_str(), Lf.liftDoor[i].c_str());
    }
    if (any) liftSnd(L, "mesh.lift_doors", true);
    return any;
}

void World::liftGo(int L) {
    int p = find(L, "." + ents[L].liftPath);
    if (p < 0 || ents[p].kind != Ent::Animpath) { LOGI("world: лифт %s — нет пути '%s'", ents[L].name.c_str(), ents[L].liftPath.c_str()); ents[L].liftRun = false; return; }
    ents[L].liftRun = true;
    if (ents[L].liftStage == 0) { fire(L, "OnLiftStage0"); goTo(p, 1.f); ents[L].liftStage = 1; }
    else { fire(L, "OnLiftStage1"); goTo(p, 0.f); ents[L].liftStage = 0; }
    LOGI("world: лифт %s едет (этап %d)", ents[L].name.c_str(), ents[L].liftStage);
    if (ents[L].name.find("high") == std::string::npos) liftSnd(L, "mesh.lift_start", true);
    liftSnd(L, "mesh.lift_running", true);
    int btn = find(L, ".mesh.button");
    if (btn >= 0) pending.push_back({time + 0.1f, btn, "FireEvent(\"OnButtonDisable\")"});
}

void World::liftCmd(int L, const std::string& w) {
    if (w == "on_activate") {
        if (ents[L].liftRun) return;
        if (liftDoors(L, 1.f)) { ents[L].liftDoorsOp = true; ents[L].liftRun = true; }   // сначала закрыть двери
        else liftGo(L);
    } else if (w == "on_door_closed") {
        if (ents[L].liftDoorsOp) { ents[L].liftDoorsOp = false; if (ents[L].liftRun) liftGo(L); }
    } else if (w == "on_arrive") {
        ents[L].liftRun = false;
        int btn = find(L, ".mesh.button");
        if (btn >= 0 && !ents[btn].buttonDisabled) fire(btn, "OnButtonEnable");
        fire(L, "OnLiftArrive" + std::to_string(ents[L].liftStage));
        if (liftDoors(L, 0.f)) ents[L].liftDoorsOp = true;   // открыть
        liftSnd(L, "mesh.lift_stop", true);
        liftSnd(L, "mesh.lift_running", false);
        liftSnd(L, "mesh.lift_stop_loop", false);
        LOGI("world: лифт %s приехал (этап %d)", ents[L].name.c_str(), ents[L].liftStage);
    } else if (w == "forcegodown") { if (ents[L].liftStage != 0) liftGo(L); }
    else if (w == "forcegoup") { if (ents[L].liftStage != 1) liftGo(L); }
}

void World::childrenOfType(int e, const std::string& type, bool on) {
    std::string ty = type;
    for (auto& c : ty) c = (char)tolower((unsigned char)c);
    std::vector<int> st(ents[e].kids.begin(), ents[e].kids.end());
    while (!st.empty()) {
        int k = st.back(); st.pop_back();
        const std::string ch = ents[k].chain;
        bool m = false;
        if (ty == "light") m = (ch.find("light") != std::string::npos && ch.find("lightning") == std::string::npos) || ch.find("omni") != std::string::npos || ch.find("spot") != std::string::npos;
        else if (ty == "flare") m = ch.find("flare") != std::string::npos;
        else if (ty == "curve") m = ch.find("curve") != std::string::npos;
        else if (ty == "sound_emitter") m = ch.find("soundemitter") != std::string::npos || ch.find("sound_emitter") != std::string::npos;
        else if (ty == "animpath") m = ents[k].kind == Ent::Animpath;
        if (m) setActive(k, on);
        for (int g : ents[k].kids) st.push_back(g);
    }
}

bool World::liftRef(int e, const std::string& path, float delay) {
    size_t dot = path.find_last_of('.');
    std::string nm = dot == std::string::npos ? path : path.substr(dot + 1);
    for (auto& c : nm) c = (char)tolower((unsigned char)c);
    if (nm != "on_activate" && nm != "on_arrive" && nm != "on_door_closed" && nm != "forcegodown" && nm != "forcegoup") return false;
    std::string pre = dot == std::string::npos ? "" : path.substr(0, dot);
    int L = -1;
    if (!pre.empty() && pre.find_first_not_of('.') != std::string::npos) {
        L = find(e, pre);
        if (L < 0 || ents[L].kind != Ent::Lift) return false;
    }
    for (int up = e, k = 0; L < 0 && up >= 0 && k < 6; up = ents[up].parent, k++) if (ents[up].kind == Ent::Lift) L = up;
    if (L < 0) return false;
    if (delay > 0) { pending.push_back({time + delay, L, "__lift " + nm}); return true; }
    if ((nm == "forcegodown" || nm == "forcegoup") && (ents[L].liftRun || ents[L].liftDoorsOp)) { pending.push_back({time + 1.f, L, "__lift " + nm}); return true; }
    liftCmd(L, nm);
    return true;
}
