#pragma once
#include <windows.h>
#include <string>
#include <fstream>
#include <vector>
#include <algorithm>
namespace mods {
constexpr auto ini=L".\\Mods.ini";
inline bool enabled() {
    wchar_t s[4]{};
    return GetEnvironmentVariableW(L"DIMOBOX_MODS",s,4)==1 && s[0]==L'1';
}
inline bool option(bool flat,const std::wstring& key,bool fallback=true) {
    return GetPrivateProfileIntW(flat?L"PC":L"VR",key.c_str(),fallback,ini)!=0;
}
inline bool save(bool flat,const std::wstring& key,bool value) {
    return WritePrivateProfileStringW(flat?L"PC":L"VR",key.c_str(),value?L"1":L"0",ini)!=0;
}
inline std::vector<std::pair<std::wstring,bool>> scripts(bool flat){
    std::ifstream in("mods.list");
    std::vector<std::pair<std::wstring,bool>> result;
    std::string name;
    while(std::getline(in,name)){
        if(name.empty() || name.size()>48 || name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=name.npos) continue;
        std::wstring id(name.begin(),name.end());
        result.emplace_back(id,option(flat,L"Script_"+id,false));
    }
    return result;
}
inline std::wstring mapEvent(unsigned pid,int which){
    return L"Local\\Dimobox.Mods.Map."+std::to_wstring(pid)+L"."+std::to_wstring(which);
}
inline bool maps(){
    for(const auto path:{L"Sandbox\\Dimobox-Sandbox.exe",L"..\\..\\pc_arch_dimobox_gm_flatgrass.bin",
        L"..\\..\\pc_arch_dimobox_gm_construct.bin",L"..\\..\\pc_arch_dimobox_models.bin"})
        if(GetFileAttributesW(path)==INVALID_FILE_ATTRIBUTES) return false;
    return true;
}
inline bool requestMap(HWND hwnd,int map){
    if(map<1 || map>2 || !maps())return false;
    auto h=OpenEventW(EVENT_MODIFY_STATE,FALSE,mapEvent(GetCurrentProcessId(),map).c_str());
    if(!h)return false;
    bool ok=SetEvent(h) && PostMessageW(hwnd,WM_CLOSE,0,0);
    if(!ok) ResetEvent(h);
    CloseHandle(h);
    return ok;
}
}
