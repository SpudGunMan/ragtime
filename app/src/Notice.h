#ifndef RAGTIME_NOTICE_H
#define RAGTIME_NOTICE_H

#include <wx/string.h>

class wxWindow;

// A desktop notification. On Windows 10 and later it is one of Windows'
// own, listed under Ragtime in Windows' notification settings and kept in
// the Action Center (WindowsToast.h); elsewhere, and when Windows won't,
// it is wxWidgets'.
void showNotice(wxWindow* parent, const wxString& title, const wxString& body);

#endif
