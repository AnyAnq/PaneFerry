#include "app/preferences.h"
#include <cstdio>
#include <string>
int main() {
    auto name=L"Software\\PaneFerry.Test."+std::to_wstring(GetCurrentProcessId())+L"."+std::to_wstring(GetTickCount64());
    HKEY root{};DWORD created{};
    const auto status=RegCreateKeyExW(HKEY_CURRENT_USER,name.c_str(),0,nullptr,REG_OPTION_NON_VOLATILE,KEY_ALL_ACCESS,nullptr,&root,&created);
    if(status!=ERROR_SUCCESS || created!=REG_CREATED_NEW_KEY) {
        std::fprintf(stderr,"Could not create the isolated test key (registry status %ld).\n",status);
        if(root) RegCloseKey(root);
        return 1;
    }
    bool good=!ferry::slatePreference(root) && ferry::savePalette(true,root) && ferry::slatePreference(root) &&
        ferry::savePalette(false,root) && !ferry::slatePreference(root) && !ferry::isStartup(root) &&
        ferry::startup(true,root) && ferry::isStartup(root) && ferry::startup(false,root) && !ferry::isStartup(root) && ferry::startup(false,root);
    using ferry::SwitchMode;
    good=good && ferry::switchPreference(root)==SwitchMode::onRelease;
    for(auto mode : {SwitchMode::pinOnHold,SwitchMode::alwaysPin,SwitchMode::onRelease})
        good=good && ferry::saveSwitchMode(mode,root) && ferry::switchPreference(root)==mode;
    DWORD invalid=99;
    good=good && ferry::shortcutPreference(root)==(ferry::altTab|ferry::sameApp);
    for(unsigned keys=0;keys<=7;++keys)
        good=good && ferry::saveShortcuts(keys,root) && ferry::shortcutPreference(root)==keys;
    good=good && !ferry::saveShortcuts(invalid,root) &&
        RegSetKeyValueW(root,L"Software\\PaneFerry",L"Shortcuts",REG_DWORD,&invalid,sizeof(invalid))==ERROR_SUCCESS &&
        ferry::shortcutPreference(root)==(ferry::altTab|ferry::sameApp);
    good=good && RegSetKeyValueW(root,L"Software\\PaneFerry",L"SwitchMode",REG_DWORD,&invalid,sizeof(invalid))==ERROR_SUCCESS &&
        ferry::switchPreference(root)==SwitchMode::onRelease;
    using ferry::MonitorChoice;
    good=good && ferry::monitorPreference(root)==MonitorChoice::activeWindow &&
        ferry::saveMonitorChoice(MonitorChoice::cursor,root) && ferry::monitorPreference(root)==MonitorChoice::cursor &&
        ferry::saveMonitorChoice(MonitorChoice::activeWindow,root) && ferry::monitorPreference(root)==MonitorChoice::activeWindow &&
        !ferry::saveMonitorChoice(static_cast<MonitorChoice>(invalid),root);
    using ferry::AppGrouping;
    using ferry::GroupDisplay;
    good=good && ferry::groupDisplayPreference(root)==GroupDisplay::page &&
        ferry::saveGroupDisplay(GroupDisplay::hover,root) && ferry::groupDisplayPreference(root)==GroupDisplay::hover &&
        ferry::saveGroupDisplay(GroupDisplay::page,root) && ferry::groupDisplayPreference(root)==GroupDisplay::page &&
        !ferry::saveGroupDisplay(static_cast<GroupDisplay>(invalid),root);
    const auto editor=L"EXE:C:\\TOOLS\\EDITOR.EXE", browser=L"APP:EXAMPLE.BROWSER";
    good=good && !ferry::groupByApp(root) && ferry::saveGroupByApp(true,root) && ferry::groupByApp(root) &&
        ferry::appGrouping(editor,root)==AppGrouping::followDefault &&
        ferry::saveAppGrouping(editor,AppGrouping::never,root) && ferry::appGrouping(editor,root)==AppGrouping::never &&
        ferry::saveGroupByApp(false,root) && !ferry::groupByApp(root) &&
        ferry::saveAppGrouping(browser,AppGrouping::always,root) && ferry::appGrouping(browser,root)==AppGrouping::always &&
        ferry::saveAppGrouping(editor,AppGrouping::followDefault,root) &&
        ferry::appGrouping(editor,root)==AppGrouping::followDefault && ferry::appGrouping(browser,root)==AppGrouping::always;
    RegCloseKey(root);
    // This exact, newly created test key only contains preferences written above.
    bool removed=RegDeleteTreeW(HKEY_CURRENT_USER,name.c_str())==ERROR_SUCCESS;
    std::puts(good && removed?"PASS palette, switch mode, monitor, grouping and startup preferences":"FAIL preferences");
    return good && removed?0:1;
}
