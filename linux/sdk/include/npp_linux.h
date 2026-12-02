// Notepad++ for Linux: extensions to the plugin interface that have no Windows equivalent.
// Windows plugins edit Notepad++'s Win32 menu directly (GetMenu/InsertMenu...); a Linux port uses
// these messages instead.
#pragma once
#include "windows.h"

// BOOL NPPM_LINUX_MENUITEM(int cmdID, const wchar_t* spec)
// Rearranges the plugin's own menu (call it at NPPN_READY, after the menu exists):
//   spec ""                 removes the flat menu entry of cmdID (items and separators both have one)
//   spec L"Sub|Label"       puts command cmdID in submenu "Sub" of the plugin's menu, shown as "Label".
//                           The first time, the flat entry is moved there (keeping its shortcut);
//                           later calls with the same cmdID add further entries for the command.
//                           A new submenu takes the place of the flat entry it was created from.
//   cmdID 0, L"Sub|-"       appends a separator to submenu "Sub" (of the plugin that made the last call)
#define NPPM_LINUX_MENUITEM (WM_USER + 1000 + 1000)

// GtkWidget* NPPM_LINUX_SCINTILLAWIDGET(int view, 0)
// The real Scintilla widget of a view's current tab (view 0 main, 1 second; -1 = the active
// view), or NULL. nppData's Scintilla handles are stand-ins for SendMessage; this is for plugins
// that need the widget itself (its GTK signals, e.g. mouse buttons, or a popup position).
// A tab's widget lasts until the tab is closed: look it up again on NPPN_BUFFERACTIVATED.
#define NPPM_LINUX_SCINTILLAWIDGET (WM_USER + 1000 + 1001)

// int NPPM_LINUX_GETOPTION(int option, 0)
// An editor setting that plugins may need to stay out of the editor's way:
//   NPPL_OPT_AUTOCLOSETAG  1 while Preferences > Auto-Completion > "html/xml close tag" is on
//                          (the editor then closes HTML and XML tags itself)
// Returns 0 for an unknown option. NPPN_LINUX_PREFSCHANGED is sent when the Preferences change.
#define NPPM_LINUX_GETOPTION (WM_USER + 1000 + 1002)
#define NPPL_OPT_AUTOCLOSETAG 1

// BOOL NPPM_LINUX_ENABLEMENUITEM(int cmdID, BOOL enable)
// Greys out (enable FALSE) or re-enables one of the plugin's menu commands.
#define NPPM_LINUX_ENABLEMENUITEM (WM_USER + 1000 + 1003)

// Notification: the user closed the Preferences dialog with OK (hwndFrom = the editor window).
#define NPPN_LINUX_PREFSCHANGED (1000 + 1000)
