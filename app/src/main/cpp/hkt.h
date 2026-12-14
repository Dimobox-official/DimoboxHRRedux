// HR Redux Mobile — чтение двоичных тег-файлов Havok (hk_2013, тег-версия 4) из .hkt. Автор: dimobox
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

struct HkNode {
    enum Kind : uint8_t { Null, Int, Real, Str, Bytes, Ints, Floats, List, Obj, Ref };
    Kind kind = Null;
    int64_t i = 0;              // Int; Ref — индекс объекта
    float f = 0;                // Real
    std::string s;              // Str; Obj — имя класса
    std::vector<uint8_t> bytes; // Bytes
    std::vector<int64_t> ints;  // Ints (Ref-массивы тоже здесь, refList = true)
    std::vector<float> fl;      // Floats, stride — длина вектора
    int stride = 1;
    bool refList = false;
    std::vector<HkNode> list;   // List
    std::vector<std::pair<std::string, HkNode>> mem;   // Obj

    const HkNode* get(const char* name) const;
    int64_t num(const char* name, int64_t def = 0) const;
    float real(const char* name, float def = 0) const;
};

class HkTag {
public:
    bool parse(const std::vector<uint8_t>& data);
    std::vector<const HkNode*> find(const char* cls) const;
    const HkNode* obj(int64_t ref) const { return ref > 0 && ref < (int64_t)objs.size() ? objs[ref].get() : nullptr; }
    std::string error;

private:
    struct Member { std::string name; int type; int tup; std::string cls; };
    struct Class { std::string name; int parent; std::vector<Member> members; };
    const uint8_t* d = nullptr; size_t n = 0, o = 0;
    int version = 0;
    std::vector<std::string> strings;
    std::vector<Class> classes;
    std::vector<std::unique_ptr<HkNode>> objs;

    int64_t vint();
    std::string str();
    float f32();
    std::vector<Member> members(int ci) const;
    int cidx(const std::string& cn) const;
    void fill(HkNode& obj, int ci);
    HkNode value(int t, int tup, const std::string& cn);
    HkNode array(int t, int tup, const std::string& cn, int64_t cnt);
};
