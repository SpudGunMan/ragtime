// Windows' own notifications (app/src/WindowsToast.h): the XML on any
// Windows, and one really shown and kept in the Action Center where there
// is one. Wine has none, so there only the XML is checked; --need fails
// without one, for CI's run on a real Windows.

#include <cstdio>
#include <cstring>
#include <string>

#include <windows.h>
#include <objbase.h>

#include "Check.h"
#include "WindowsToast.h"

int main(int argc, char** argv)
{
    // Unbuffered: a crash in Windows' calls still says how far it got.
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    const bool need = argc > 1 && std::strcmp(argv[1], "--need") == 0;
    CHECK_EQ(windowstoast::toastXml("W1AW & co", "<b>\n73"),
             std::string("<toast><visual><binding template=\"ToastGeneric\"><text>W1AW &amp; co</text>"
                         "<text>&lt;b&gt; 73</text></binding></visual></toast>"));

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const std::string id = "AG7EW.Ragtime.Test";
    CHECK(windowstoast::registerApp(id, "Ragtime test", ""));
    std::string why;
    const bool shown = windowstoast::show(id, "W1AW on D2G", "Un caf\xc3\xa9 & 73", &why);
    std::printf("shown %d %s\n", (int)shown, why.c_str());
    if (need)
    {
        CHECK(shown);
        // Windows puts it there a moment later, and it stays after the
        // pop-up has gone (5 s).
        Sleep(10000);
        const int after = windowstoast::kept(id);
        std::printf("kept %d after\n", after);
        CHECK_EQ(after, 1);
    }
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\AppUserModelId\\AG7EW.Ragtime.Test");
    CoUninitialize();
    return ragtime_test::finish();
}
