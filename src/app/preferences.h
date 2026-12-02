#pragma once
#include <windows.h>
#include "switcher/session.h"
namespace ferry {
enum Shortcut : unsigned { noShortcut=0, altTab=1, winTab=2, sameApp=4 };
unsigned shortcutPreference(HKEY root=HKEY_CURRENT_USER);
bool saveShortcuts(unsigned shortcuts,HKEY root=HKEY_CURRENT_USER);
bool slatePreference(HKEY root=HKEY_CURRENT_USER);
bool savePalette(bool slate,HKEY root=HKEY_CURRENT_USER);
SwitchMode switchPreference(HKEY root=HKEY_CURRENT_USER);
bool saveSwitchMode(SwitchMode mode,HKEY root=HKEY_CURRENT_USER);
enum class MonitorChoice : DWORD { activeWindow, cursor };
MonitorChoice monitorPreference(HKEY root=HKEY_CURRENT_USER);
bool saveMonitorChoice(MonitorChoice choice,HKEY root=HKEY_CURRENT_USER);
enum class AppGrouping : DWORD { followDefault, always, never };
bool groupByApp(HKEY root=HKEY_CURRENT_USER);
bool saveGroupByApp(bool enabled,HKEY root=HKEY_CURRENT_USER);
GroupDisplay groupDisplayPreference(HKEY root=HKEY_CURRENT_USER);
bool saveGroupDisplay(GroupDisplay display,HKEY root=HKEY_CURRENT_USER);
AppGrouping appGrouping(const wchar_t* appKey,HKEY root=HKEY_CURRENT_USER);
bool saveAppGrouping(const wchar_t* appKey,AppGrouping mode,HKEY root=HKEY_CURRENT_USER);
bool isStartup(HKEY root=HKEY_CURRENT_USER);
bool startup(bool enable,HKEY root=HKEY_CURRENT_USER);
}
