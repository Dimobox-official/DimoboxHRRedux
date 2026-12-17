#include <windows.h>
#include <openxr/openxr.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cwchar>
#include <cstring>
#include "mod_config.hpp"

static XrResult probe() {
    const char* extension="XR_KHR_D3D11_enable";
    XrInstanceCreateInfo ci{XR_TYPE_INSTANCE_CREATE_INFO};
    strcpy(ci.applicationInfo.applicationName,"Dimobox HR Redux VR check");
    ci.applicationInfo.apiVersion=XR_MAKE_VERSION(1,0,0);
    ci.enabledExtensionCount=1;
    ci.enabledExtensionNames=&extension;
    XrInstance instance{};
    XrResult result=xrCreateInstance(&ci,&instance);
    if(XR_SUCCEEDED(result)) {
        XrSystemGetInfo info{XR_TYPE_SYSTEM_GET_INFO};
        info.formFactor=XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
        XrSystemId sys{};
        result=xrGetSystem(instance,&info,&sys);
        xrDestroyInstance(instance);
    }
    if(auto log=fopen("OpenXR-check.log","w")) {
        fprintf(log,"OpenXR HMD D3D11: %d\n",int(result));
        fclose(log);
    }
    return result;
}
int WINAPI wWinMain(HINSTANCE,HINSTANCE,LPWSTR args,int) {
    wchar_t path[32768]{};
    DWORD n=GetModuleFileNameW(nullptr,path,_countof(path));
    if(!n || n>=_countof(path)) return 1;
    auto sep=wcsrchr(path,L'\\');
    if(!sep) return 1;
    *sep=0;
    if(!SetCurrentDirectoryW(path)) return 1;
    constexpr auto title=L"Dimobox • Hard Reset Redux VR";
    bool hands=!wcscmp(args,L"--hands");
    bool preview=hands || !wcscmp(args,L"--preview");
    bool mod=mods::enabled(), flat=mod && !wcscmp(args,L"--pc");
    if(!preview && !flat) {
        auto result=probe();
        if(!wcscmp(args,L"--check")) return XR_SUCCEEDED(result)?0:2;
        if(XR_FAILED(result)) {
            wchar_t message[640]{};
            swprintf(message,_countof(message),
                L"Шлем OpenXR недоступен (код %d).\nПодключи шлем и запусти Quest Link или SteamVR с активным OpenXR.\n\n"
                L"Показать стереопару на мониторе? F9 переключает обычное изображение и стерео.",int(result));
            if(MessageBoxW(nullptr,message,title,MB_ICONINFORMATION|MB_YESNO|MB_DEFBUTTON2)!=IDYES) return 2;
            preview=true;
        }
    }
    wchar_t fov[48]{};
    GetPrivateProfileStringW(L"VR",L"VerticalFov",L"95",fov,48,L".\\DimoboxVR.ini");
    wchar_t* end=nullptr;
    auto value=wcstof(fov,&end);
    float degrees=std::isfinite(value) && end!=fov && !*end ? std::clamp(value,55.f,120.f):95.f;
    auto cfg=fopen("dimobox_xr.cfg","w");
    if(!cfg) return 3;
    if(flat) fprintf(cfg,"d_auto_start_menu 1\n");
    else fprintf(cfg,"d_auto_start_menu 1\nr_fov %.3f\ns_camera_shake 0\n"
                "pp_radial_blur_enable 0\npp_screen_blur_enable 0\n",degrees);
    if(!preview || hands) fprintf(cfg,"bind +f8 \"sqrun dimobox_xr\"\nsqrun dimobox_xr\n");
    if(mod && !preview) {
        if(auto list=fopen("dimobox_weapons.txt","w")) fclose(list); else { fclose(cfg);return 3; }
        for(auto& entry:mods::scripts(flat)) if(entry.second) {
            std::string id(entry.first.begin(),entry.first.end());
            fprintf(cfg,"sqrun dbmod_%s\n",id.c_str());
        }
    }
    if(fclose(cfg)!=0) return 3;
    SetEnvironmentVariableW(L"DIMOBOX_MOD_FLAT",flat?L"1":nullptr);
    SetEnvironmentVariableW(L"DIMOBOX_HRVR",flat?L"mods":hands?L"hands":preview?L"preview":L"openxr");
    wchar_t command[]=L"hr.x64.exe -autoexec:dimobox_xr.cfg";
    PROCESS_INFORMATION process{};
    STARTUPINFOW startup{};
    startup.cb=sizeof(startup);
    if(!CreateProcessW(L".\\hr.x64.exe",command,nullptr,nullptr,FALSE,0,nullptr,nullptr,&startup,&process)) {
        MessageBoxW(nullptr,L"Не удалось запустить hr.x64.exe. Проверь папку HRVR_Original\\Game.",title,MB_ICONERROR);
        return 4;
    }
    CloseHandle(process.hThread);
    if(!mod || preview){ CloseHandle(process.hProcess);return 0; }
    HANDLE events[2]{};
    for(int i=0;i<2;++i)
        events[i]=CreateEventW(nullptr,TRUE,FALSE,mods::mapEvent(process.dwProcessId,i+1).c_str());
    WaitForSingleObject(process.hProcess,INFINITE);
    CloseHandle(process.hProcess);
    int map=0;
    for(int i=0;i<2;++i)if(events[i]){
        if(WaitForSingleObject(events[i],0)==WAIT_OBJECT_0)map=i+1;
        CloseHandle(events[i]);
    }
    if(!map || !mods::option(flat,L"Sandbox") || !mods::maps()) return 0;
    SetEnvironmentVariableW(L"HR_MODS_HL2",mods::option(flat,L"HL2")?L"1":L"0");
    SetEnvironmentVariableW(L"DIMOBOX_HRVR",nullptr);
    std::wstring sandbox=std::wstring(path)+L"\\Sandbox", exe=sandbox+L"\\Dimobox-Sandbox.exe";
    std::wstring cmd=L"\""+exe+L"\" -data \"..\\..\\..\" -map "+(map==1?L"gm_construct":L"gm_flatgrass");
    if(!flat)cmd+=L" -vr";
    if(!CreateProcessW(exe.c_str(),cmd.data(),nullptr,nullptr,FALSE,0,nullptr,sandbox.c_str(),&startup,&process)){
        MessageBoxW(nullptr,L"Не удалось запустить Dimobox Sandbox.",title,MB_ICONERROR);
        return 5;
    }
    CloseHandle(process.hThread);
    WaitForSingleObject(process.hProcess,INFINITE);
    DWORD code=0;
    GetExitCodeProcess(process.hProcess,&code);
    CloseHandle(process.hProcess);
    return int(code);
}
