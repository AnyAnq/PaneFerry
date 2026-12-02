#include "app/preferences.h"
#include <string>
namespace ferry {
namespace {
constexpr wchar_t RunKey[]=L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t PrefKey[]=L"Software\\PaneFerry";
constexpr wchar_t AppGroupingKey[]=L"Software\\PaneFerry\\AppGrouping";
std::wstring command() {
    std::wstring path(32768,L'\0');
    auto length=GetModuleFileNameW(nullptr,path.data(),static_cast<DWORD>(path.size()));
    if(!length || length>=path.size())return {};
    path.resize(length);return L"\""+path+L"\"";
}
}
bool saveShortcuts(unsigned shortcuts,HKEY root) {
    DWORD value=shortcuts;
    return value<=(altTab|winTab|sameApp) && RegSetKeyValueW(root,PrefKey,L"Shortcuts",REG_DWORD,&value,sizeof(value))==ERROR_SUCCESS;
}
unsigned shortcutPreference(HKEY root) {
    DWORD value{},bytes=sizeof(value);
    if(RegGetValueW(root,PrefKey,L"Shortcuts",RRF_RT_REG_DWORD,nullptr,&value,&bytes)==ERROR_SUCCESS && value<=(altTab|winTab|sameApp))
        return value;
    return altTab|sameApp;
}
bool slatePreference(HKEY root) {
    DWORD value{},bytes=sizeof(value);
    return RegGetValueW(root,PrefKey,L"Slate",RRF_RT_REG_DWORD,nullptr,&value,&bytes)==ERROR_SUCCESS && value==1;
}
bool savePalette(bool slate,HKEY root) {
    DWORD value=slate?1:0;
    return RegSetKeyValueW(root,PrefKey,L"Slate",REG_DWORD,&value,sizeof(value))==ERROR_SUCCESS;
}
SwitchMode switchPreference(HKEY root) {
    DWORD value{}, bytes=sizeof(value);
    if(RegGetValueW(root,PrefKey,L"SwitchMode",RRF_RT_REG_DWORD,nullptr,&value,&bytes)!=ERROR_SUCCESS ||
       value>static_cast<DWORD>(SwitchMode::alwaysPin)) return SwitchMode::onRelease;
    return static_cast<SwitchMode>(value);
}
bool saveSwitchMode(SwitchMode mode,HKEY root) {
    DWORD value=static_cast<DWORD>(mode);
    return value<=static_cast<DWORD>(SwitchMode::alwaysPin) &&
           RegSetKeyValueW(root,PrefKey,L"SwitchMode",REG_DWORD,&value,sizeof(value))==ERROR_SUCCESS;
}
MonitorChoice monitorPreference(HKEY root) {
    DWORD value{}, bytes=sizeof(value);
    return RegGetValueW(root,PrefKey,L"MonitorChoice",RRF_RT_REG_DWORD,nullptr,&value,&bytes)==ERROR_SUCCESS &&
           value==static_cast<DWORD>(MonitorChoice::cursor)?MonitorChoice::cursor:MonitorChoice::activeWindow;
}
bool saveMonitorChoice(MonitorChoice choice,HKEY root) {
    DWORD value=static_cast<DWORD>(choice);
    return value<=static_cast<DWORD>(MonitorChoice::cursor) &&
           RegSetKeyValueW(root,PrefKey,L"MonitorChoice",REG_DWORD,&value,sizeof(value))==ERROR_SUCCESS;
}
bool groupByApp(HKEY root) {
    DWORD value{}, bytes=sizeof(value);
    return RegGetValueW(root,PrefKey,L"GroupByApp",RRF_RT_REG_DWORD,nullptr,&value,&bytes)==ERROR_SUCCESS && value==1;
}
bool saveGroupByApp(bool enabled,HKEY root) {
    DWORD value=enabled?1:0;
    return RegSetKeyValueW(root,PrefKey,L"GroupByApp",REG_DWORD,&value,sizeof(value))==ERROR_SUCCESS;
}
GroupDisplay groupDisplayPreference(HKEY root) {
    DWORD value{}, bytes=sizeof(value);
    return RegGetValueW(root,PrefKey,L"GroupDisplay",RRF_RT_REG_DWORD,nullptr,&value,&bytes)==ERROR_SUCCESS &&
           value==static_cast<DWORD>(GroupDisplay::hover)?GroupDisplay::hover:GroupDisplay::page;
}
bool saveGroupDisplay(GroupDisplay display,HKEY root) {
    DWORD value=static_cast<DWORD>(display);
    return value<=static_cast<DWORD>(GroupDisplay::hover) &&
           RegSetKeyValueW(root,PrefKey,L"GroupDisplay",REG_DWORD,&value,sizeof(value))==ERROR_SUCCESS;
}
AppGrouping appGrouping(const wchar_t* appKey,HKEY root) {
    DWORD value{}, bytes=sizeof(value);
    if(!*appKey || RegGetValueW(root,AppGroupingKey,appKey,RRF_RT_REG_DWORD,nullptr,&value,&bytes)!=ERROR_SUCCESS ||
       value>static_cast<DWORD>(AppGrouping::never)) return AppGrouping::followDefault;
    return static_cast<AppGrouping>(value);
}
bool saveAppGrouping(const wchar_t* appKey,AppGrouping mode,HKEY root) {
    DWORD value=static_cast<DWORD>(mode);
    if(!*appKey || value>static_cast<DWORD>(AppGrouping::never)) return false;
    if(mode==AppGrouping::followDefault) {
        auto result=RegDeleteKeyValueW(root,AppGroupingKey,appKey);
        return result==ERROR_SUCCESS || result==ERROR_FILE_NOT_FOUND || result==ERROR_PATH_NOT_FOUND;
    }
    return RegSetKeyValueW(root,AppGroupingKey,appKey,REG_DWORD,&value,sizeof(value))==ERROR_SUCCESS;
}
bool isStartup(HKEY root) {
    wchar_t value[32768]{};DWORD bytes=sizeof(value);
    return RegGetValueW(root,RunKey,L"PaneFerry",RRF_RT_REG_SZ,nullptr,value,&bytes)==ERROR_SUCCESS && command()==value;
}
bool startup(bool enable,HKEY root) {
    if(!enable) {
        auto result=RegDeleteKeyValueW(root,RunKey,L"PaneFerry");
        return result==ERROR_SUCCESS || result==ERROR_FILE_NOT_FOUND || result==ERROR_PATH_NOT_FOUND;
    }
    auto path=command(); if(path.empty())return false;
    return RegSetKeyValueW(root,RunKey,L"PaneFerry",REG_SZ,path.c_str(),static_cast<DWORD>((path.size()+1)*sizeof(wchar_t)))==ERROR_SUCCESS;
}
}
