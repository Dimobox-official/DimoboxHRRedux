// HR Redux Mobile — интерпретатор Squirrel 2.2 для оригинальных скриптов игры. Автор: dimobox
#pragma once
#include <functional>
#include <string>
#include "third_party/squirrel/squirrel.h"

// Значение из таблицы скрипта (обёртка над HSQOBJECT с удержанием ссылки)
class SqVal {
public:
    SqVal() { sq_resetobject(&o); }
    SqVal(HSQUIRRELVM v, HSQOBJECT obj);
    SqVal(const SqVal& b);
    SqVal& operator=(const SqVal& b);
    ~SqVal();
    bool valid() const { return v && o._type != OT_NULL; }
    bool isTable() const { return o._type == OT_TABLE; }
    bool isArray() const { return o._type == OT_ARRAY; }
    bool isInstance() const { return o._type == OT_INSTANCE; }
    SqVal get(const char* key) const;      // поле таблицы/экземпляра
    SqVal at(int i) const;                 // элемент массива
    int size() const;                      // длина массива
    std::string str(const char* def = "") const;
    float num(float def = 0) const;
    bool boolean(bool def = false) const;
    // ::Vector(x,y,z) -> out[3]; ::Quaternion(w,x,y,z) -> out[4] (w,x,y,z)
    bool vec3(float* out) const;
    bool quat(float* out) const;
    SqVal withOverrides(const SqVal& override) const;
    void forEachKey(const std::function<void(const std::string&, const SqVal&)>& f) const;

private:
    HSQUIRRELVM v = nullptr;
    HSQOBJECT o;
};

class Scripts {
public:
    bool init();
    void shutdown();
    // компилирует и выполняет файл данных вида "return ( {...} )", возвращает результат
    SqVal runData(const std::string& source, const std::string& name);
    HSQUIRRELVM vm() const { return v; }
private:
    HSQUIRRELVM v = nullptr;
};
