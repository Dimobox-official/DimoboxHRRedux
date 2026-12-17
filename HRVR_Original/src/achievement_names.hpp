#pragma once
#include "archive.h"
#include <cstdint>
#include <string>
#include <unordered_map>

// Resolve the actual installation's UTF-16 localization tokens at runtime.
// Names and artwork from the game never become part of the launcher.
class AchievementNames {
    std::unordered_map<unsigned,std::wstring> entries[2];
    void parse(int lang,const std::vector<uint8_t>& bytes) {
        if(bytes.size()<4 || bytes.size()>1024*1024 || bytes[0]!=255 || bytes[1]!=254) return;
        std::wstring text;
        for(size_t i=2;i+1<bytes.size();i+=2)
            text+=wchar_t(bytes[i]|(unsigned(bytes[i+1])<<8));
        for(size_t at=0;at<text.size();) {
            size_t end=text.find(L'\n',at);
            auto line=text.substr(at,end-at);
            at=end==std::wstring::npos?text.size():end+1;
            size_t start=line.find_first_not_of(L" \t");
            if(start==std::wstring::npos || line.compare(start,6,L"ach_n_")) continue;
            size_t sep=line.find_first_of(L" \t=",start);
            if(sep==std::wstring::npos) continue;
            size_t first=line.find(L'"',sep);
            if(first==std::wstring::npos) continue;
            size_t last=line.find(L'"',first+1);
            if(last==std::wstring::npos || last<=first+1 || last-first>96) continue;
            unsigned key=0;
            for(size_t k=start;k<sep;++k) {
                unsigned c=line[k];
                if(c>='A'&&c<='Z') c+='a'-'A';
                key=(key*31+c)&0x03ffffff;
            }
            entries[lang][key?key:1]=line.substr(first+1,last-first-1);
        }
    }
public:
    void load(const char* root) {
        Archives game;
        if(!root || !game.open(root)) return;
        for(int lang=0;lang<2;++lang) {
            std::string base=std::string("data/localisation_unicode/")+(lang?"en":"ru")+"/original/";
            for(auto name:{"achievements.uni","dlc1_achievements.uni","patch_03.uni"}) {
                std::vector<uint8_t> bytes;
                if(game.read(base+name,bytes)) parse(lang,bytes);
            }
        }
    }
    size_t size(bool english) const {return entries[english].size();}
    const wchar_t* get(bool english,unsigned key) const {
        auto& table=entries[english];
        auto it=table.find(key);
        if(it!=table.end()) return it->second.c_str();
        return english?L"New achievement":L"Новое достижение";
    }
};
