#include "Notice.h"

#include <wx/notifmsg.h>

#ifdef __WXMSW__
#include <string>

#include <wx/bitmap.h>
#include <wx/filename.h>
#include <wx/icon.h>
#include <wx/iconbndl.h>
#include <wx/image.h>

#include "AppIcon.h"
#include "Prefs.h"
#include "WindowsToast.h"

namespace
{

const char APP_ID[] = "AG7EW.Ragtime";

// Ragtime's name and icon, told to Windows at the first notification of a
// run. The icon is a file of its own, since Windows can't take the exe's.
void registerOnce()
{
    static bool done = false;
    if (done) return;
    done = true;
    const wxFileName file(wxString::FromUTF8(appDataDir()), "notification-icon.png");
    bool icon = file.FileExists();
    if (!icon && wxFileName::Mkdir(file.GetPath(), wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL))
    {
        if (wxImage::FindHandler(wxBITMAP_TYPE_PNG) == nullptr) wxImage::AddHandler(new wxPNGHandler);
        const wxIcon leaf = appIcons().GetIcon(wxSize(64, 64));
        wxBitmap bitmap;
        if (leaf.IsOk() && bitmap.CopyFromIcon(leaf))
            icon = bitmap.ConvertToImage().SaveFile(file.GetFullPath(), wxBITMAP_TYPE_PNG);
    }
    windowstoast::registerApp(APP_ID, "Ragtime",
                              icon ? std::string(file.GetFullPath().utf8_str()) : std::string());
}

} // namespace
#endif

void showNotice(wxWindow* parent, const wxString& title, const wxString& body)
{
#ifdef __WXMSW__
    registerOnce();
    if (windowstoast::show(APP_ID, std::string(title.utf8_str()), std::string(body.utf8_str()))) return;
#endif
    wxNotificationMessage notice(title, body, parent);
    notice.Show();
}
