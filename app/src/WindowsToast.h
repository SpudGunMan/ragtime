#ifndef RAGTIME_WINDOWS_TOAST_H
#define RAGTIME_WINDOWS_TOAST_H

#include <string>

// Windows' own notifications ("toasts"), which Windows lists under the
// app's name in Settings > System > Notifications and keeps in the
// Action Center until they are cleared. wxWidgets' are balloons on a tray
// icon it takes away again, which Windows does neither for (issue #331),
// and its toasts need headers that MinGW doesn't have. So the few WinRT
// calls are made here, all found at run time: before Windows 10 there are
// none, and show() says so. No wx. Call from one thread, with COM begun.
namespace windowstoast
{

// Names the app to Windows, in the registry under the current user
// (HKCU\Software\Classes\AppUserModelId\<id>), as Microsoft has apps with
// no installer do. icon is a PNG's full path, or empty. All UTF-8.
bool registerApp(const std::string& id, const std::string& name, const std::string& icon);

// Shows one. True when Windows took it, also when the operator has turned
// Ragtime's notifications off in Windows; false when it can't, so the
// caller falls back. why, when given, says which step failed.
bool show(const std::string& id, const std::string& title, const std::string& body, std::string* why = nullptr);

// How many of ours the Action Center holds, or -1 when it can't be asked:
// for the test.
int kept(const std::string& id);

// What show() hands Windows, with text's markup and control characters
// made safe: for the test.
std::string toastXml(const std::string& title, const std::string& body);

} // namespace windowstoast

#endif
