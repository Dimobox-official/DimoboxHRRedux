// HR Redux Mobile — Squirrel. Автор: dimobox
#include "script.h"
#include "archive.h"
#include <algorithm>
#include <android/log.h>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "third_party/squirrel/sqstdmath.h"
#include "third_party/squirrel/sqstdstring.h"
#include "third_party/squirrel/sqstdaux.h"

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "HRMobile", __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "HRMobile", __VA_ARGS__)

SqVal::SqVal(HSQUIRRELVM vm, HSQOBJECT obj) : v(vm), o(obj) { sq_addref(v, &o); }
SqVal::SqVal(const SqVal& b) : v(b.v), o(b.o) { if (v) sq_addref(v, &o); }
SqVal& SqVal::operator=(const SqVal& b) {
    if (this == &b) return *this;
    if (v) sq_release(v, &o);
    v = b.v; o = b.o;
    if (v) sq_addref(v, &o);
    return *this;
}
SqVal::~SqVal() { if (v) sq_release(v, &o); }

SqVal SqVal::get(const char* key) const {
    if (!v || (o._type != OT_TABLE && o._type != OT_INSTANCE && o._type != OT_CLASS)) return SqVal();
    SQInteger top = sq_gettop(v);
    sq_pushobject(v, o);
    sq_pushstring(v, key, -1);
    SqVal r;
    if (SQ_SUCCEEDED(sq_get(v, -2))) {
        HSQOBJECT x; sq_getstackobj(v, -1, &x);
        r = SqVal(v, x);
    }
    sq_settop(v, top);
    return r;
}

SqVal SqVal::at(int i) const {
    if (!v || o._type != OT_ARRAY) return SqVal();
    SQInteger top = sq_gettop(v);
    sq_pushobject(v, o);
    sq_pushinteger(v, i);
    SqVal r;
    if (SQ_SUCCEEDED(sq_get(v, -2))) {
        HSQOBJECT x; sq_getstackobj(v, -1, &x);
        r = SqVal(v, x);
    }
    sq_settop(v, top);
    return r;
}

int SqVal::size() const {
    if (!v || (o._type != OT_ARRAY && o._type != OT_TABLE)) return 0;
    sq_pushobject(v, o);
    int n = (int)sq_getsize(v, -1);
    sq_pop(v, 1);
    return n;
}

std::string SqVal::str(const char* def) const {
    if (o._type != OT_STRING) return def;
    sq_pushobject(v, o);
    const SQChar* s = nullptr; sq_getstring(v, -1, &s);
    std::string r = s ? s : def;
    sq_pop(v, 1);
    return r;
}

float SqVal::num(float def) const {
    if (o._type == OT_FLOAT) return o._unVal.fFloat;
    if (o._type == OT_INTEGER) return (float)o._unVal.nInteger;
    if (o._type == OT_BOOL) return o._unVal.nInteger ? 1.f : 0.f;
    return def;
}

bool SqVal::boolean(bool def) const {
    if (o._type == OT_BOOL || o._type == OT_INTEGER) return o._unVal.nInteger != 0;
    return def;
}

bool SqVal::vec3(float* out) const {
    if (o._type != OT_INSTANCE && o._type != OT_TABLE) return false;
    SqVal x = get("x"), y = get("y"), z = get("z");
    if (!x.valid()) return false;
    out[0] = x.num(); out[1] = y.num(); out[2] = z.num();
    return true;
}

bool SqVal::quat(float* out) const {
    if (o._type != OT_INSTANCE && o._type != OT_TABLE) return false;
    SqVal w = get("w");
    if (!w.valid()) return false;
    out[0] = w.num(1); out[1] = get("x").num(); out[2] = get("y").num(); out[3] = get("z").num();
    return true;
}

void SqVal::forEachKey(const std::function<void(const std::string&, const SqVal&)>& f) const {
    if (!v || o._type != OT_TABLE) return;
    SQInteger top = sq_gettop(v);
    sq_pushobject(v, o);
    sq_pushnull(v);
    while (SQ_SUCCEEDED(sq_next(v, -2))) {
        const SQChar* k = nullptr;
        HSQOBJECT val; sq_getstackobj(v, -1, &val);
        if (SQ_SUCCEEDED(sq_getstring(v, -2, &k)) && k) f(k, SqVal(v, val));
        sq_pop(v, 2);
    }
    sq_settop(v, top);
}

SqVal SqVal::withOverrides(const SqVal& patch) const {
    if (!isTable() || !patch.isTable() || v != patch.v) return patch;
    const std::string replacement = lower(patch.get("Extend").str());
    if (!replacement.empty() && replacement != lower(get("Extend").str())) return patch;

    const SQInteger top = sq_gettop(v);
    sq_newtable(v);
    auto put = [&](const std::string& key, const SqVal& value) {
        sq_pushstring(v, key.c_str(), -1);
        sq_pushobject(v, value.o);
        sq_rawset(v, top + 1);
    };
    forEachKey(put);
    patch.forEachKey([&](const std::string& key, const SqVal& value) {
        const SqVal defaults = key == "Objects" ? get(key.c_str()) : SqVal();
        if (!defaults.isArray() || !value.isArray() || value.size() == 0) { put(key, value); return; }
        std::vector<SqVal> children;
        for (int i = 0; i < defaults.size(); ++i) children.push_back(defaults.at(i));
        for (int i = 0; i < value.size(); ++i) {
            const SqVal child = value.at(i);
            const std::string name = lower(child.get("ObjectName").str());
            auto position = std::find_if(children.begin(), children.end(), [&](const SqVal& entry) {
                return !name.empty() && lower(entry.get("ObjectName").str()) == name;
            });
            if (position == children.end()) children.push_back(child);
            else *position = position->withOverrides(child);
        }
        sq_newarray(v, 0);
        for (const SqVal& child : children) {
            sq_pushobject(v, child.o);
            sq_arrayappend(v, -2);
        }
        HSQOBJECT array;
        sq_getstackobj(v, -1, &array);
        put(key, SqVal(v, array));
        sq_pop(v, 1);
    });
    HSQOBJECT result;
    sq_getstackobj(v, -1, &result);
    SqVal merged(v, result);
    sq_settop(v, top);
    return merged;
}

static void printFunc(HSQUIRRELVM, const SQChar* fmt, ...) {
    char buf[1024]; va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
    LOGI("sq: %s", buf);
}
static void errorFunc(HSQUIRRELVM, const SQChar* fmt, ...) {
    char buf[1024]; va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
    LOGE("sq: %s", buf);
}
static void compileError(HSQUIRRELVM, const SQChar* desc, const SQChar* src, SQInteger line, SQInteger col) {
    LOGE("sq compile %s:%d:%d %s", src, (int)line, (int)col, desc);
}

// Типы движка, которые нужны файлам данных. Неизвестные глобальные имена отдают заглушку,
// чтобы шаблоны с вызовами движка (::QDamageInfo(...) и т.п.) всё равно читались как данные.
static const char* PRELUDE = R"(
// Численные константы из main/common/const.nut нужны уже при загрузке таблиц.
// Без PIHALF вместо числа возвращалась заглушка, и всё выражение PIHALF * 0.75 падало.
::PIHALF <- ::PI * 0.5;
::PIDIV4 <- ::PI * 0.25;
::DEG2RAD <- ::PI / 180.0;
::RAD2DEG <- 180.0 / ::PI;
::SQRT2 <- ::sqrt(2.0);
::SQRT2DIV2 <- ::SQRT2 * 0.5;
::COS30 <- ::sqrt(3.0) * 0.5;
::COS45 <- ::SQRT2DIV2;
::COS60 <- 0.5;
::GRAVITY <- 9.81;
class Vector {
  x = 0.0; y = 0.0; z = 0.0;
  constructor(...) { if (vargc > 0) x = vargv[0].tofloat(); if (vargc > 1) y = vargv[1].tofloat(); if (vargc > 2) z = vargv[2].tofloat(); }
}
class Quaternion {
  w = 1.0; x = 0.0; y = 0.0; z = 0.0;
  constructor(...) { if (vargc >= 4) { w = vargv[0].tofloat(); x = vargv[1].tofloat(); y = vargv[2].tofloat(); z = vargv[3].tofloat(); } }
}
// заглушка: любое поле и любой вызов возвращают её же (EBlendTreeClasses.NPC, ::QArea.DoExplosion(...) и т.п.)
// Squirrel 2.2: делегат задаётся словом delegate (setdelegate нет); делегат корня ставит Scripts::init
::__stubd <- { _get = function(k) { return ::__stub; }, _call = function(...) { return ::__stub; } };
::__stub <- delegate ::__stubd : {};
::__rootd <- { _get = function(k) { return ::__stub; } };
)";

bool Scripts::init() {
    v = sq_open(1024);
    if (!v) return false;
    sq_setprintfunc(v, printFunc);
    (void)errorFunc;
    sq_setcompilererrorhandler(v, compileError);
    sq_pushroottable(v);
    sqstd_register_mathlib(v);
    sqstd_register_stringlib(v);
    sqstd_seterrorhandlers(v);
    sq_pop(v, 1);
    SqVal r = runData(PRELUDE, "prelude");
    {   // неизвестные глобальные имена (EObjectType, EPhysicsLayer, q_*...) -> заглушка
        sq_pushroottable(v);
        sq_pushstring(v, _SC("__rootd"), -1);
        if (SQ_SUCCEEDED(sq_get(v, -2))) { if (SQ_FAILED(sq_setdelegate(v, -2))) LOGE("sq: делегат корня не поставлен"); }
        sq_pop(v, 1);
    }
    LOGI("Squirrel: %s", SQUIRREL_VERSION);
    return true;
}

void Scripts::shutdown() { if (v) sq_close(v); v = nullptr; }

SqVal Scripts::runData(const std::string& source, const std::string& name) {
    static const bool trace = std::getenv("HR_SCRIPTLOG") != nullptr;
    SQInteger top = sq_gettop(v);
    SqVal r;
    if (SQ_SUCCEEDED(sq_compilebuffer(v, source.c_str(), (SQInteger)source.size(), name.c_str(), SQTrue))) {
        sq_pushroottable(v);
        if (SQ_SUCCEEDED(sq_call(v, 1, SQTrue, SQTrue))) {
            HSQOBJECT x; sq_getstackobj(v, -1, &x);
            r = SqVal(v, x);
            if (trace) LOGI("sq data ok: %s (%s, %d)", name.c_str(), r.isTable() ? "table" : r.isArray() ? "array" : r.valid() ? "value" : "null", r.size());
        } else {
            static int nErr = 0;
            sq_getlasterror(v);
            const SQChar* e = nullptr;
            if (trace || nErr++ < 40) { if (SQ_SUCCEEDED(sq_getstring(v, -1, &e)) && e) LOGE("sq run %s: %s", name.c_str(), e); else LOGE("sq run %s: ошибка", name.c_str()); }
        }
    }
    sq_settop(v, top);
    return r;
}
