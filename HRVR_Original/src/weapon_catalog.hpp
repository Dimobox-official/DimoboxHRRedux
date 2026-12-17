#pragma once
#include <string>
#include <vector>
#include <sstream>
struct ExtraWeapon {
    int model=0,key=0,capacity=0;
    std::wstring tag,title;
};
struct WeaponCatalog {
    static constexpr int builtin=14,limit=20;
    std::vector<ExtraWeapon> extra;
    int count() const { return builtin+int(extra.size()); }
    const ExtraWeapon* get(int id) const {
        return id>=builtin && id<count()?&extra[id-builtin]:nullptr;
    }
    int model(int id) const {
        if(auto p=get(id))return p->model;
        return id>0 && id<builtin?id:0;
    }
    // Registered at startup by the optional local scripts. Commit only a
    // complete list, so an interrupted write cannot shift an existing ID.
    bool extend(std::istream& source) {
        std::string line;
        std::vector<ExtraWeapon> candidate;
        while(std::getline(source,line)){
            if(!line.empty()&&line.back()=='\r')line.pop_back();
            if(line.empty())continue;
            if(line.size()>96 || candidate.size()>=limit-builtin)return false;
            std::istringstream s(line);
            ExtraWeapon item;
            std::string tag,title;
            if(!(s>>item.model>>item.key>>item.capacity>>tag) || s.get()!=' ' ||
               !std::getline(s,title) || item.model<1 || item.model>7 || item.key<1 || item.key>254 ||
               item.capacity<1 || item.capacity>9999 || tag.size()>6 || title.size()>32 ||
               tag.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=tag.npos)return false;
            for(unsigned char c:title)if(c<32 || c>126)return false;
            item.title.assign(title.begin(),title.end());
            item.tag.assign(tag.begin(),tag.end());
            candidate.push_back(item);
        }
        if(candidate.size()<=extra.size() || !source.eof())return false;
        extra.swap(candidate);
        return true;
    }
};
