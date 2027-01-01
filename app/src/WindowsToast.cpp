#include "WindowsToast.h"

#include <cstdio>
#include <string>

#include <windows.h>
#include <hstring.h>
#include <inspectable.h>
#include <objbase.h>

// The WinRT interfaces used, as their vtables lie (Windows.UI.Notifications
// and Windows.Data.Xml.Dom). Methods never called only hold their places.
// Never in an unnamed namespace: GCC then knows that nothing here
// implements them, and turns each call into a jump to nowhere.
namespace windowstoast
{
namespace abi
{

const IID IID_ManagerStatics = {0x50ac103f, 0xd235, 0x4598, {0xbb, 0xef, 0x98, 0xfe, 0x4d, 0x1a, 0x3a, 0xd4}};
const IID IID_ManagerStatics2 = {0x7ab93c52, 0x0e48, 0x4750, {0xba, 0x9d, 0x1a, 0x41, 0x13, 0x98, 0x18, 0x47}};
const IID IID_History2 = {0x3bc3d253, 0x2f31, 0x4092, {0x91, 0x29, 0x8a, 0xd5, 0xab, 0xf0, 0x67, 0xda}};
const IID IID_ToastFactory = {0x04124b20, 0x82c6, 0x4229, {0xb1, 0x09, 0xfd, 0x9e, 0xd4, 0x66, 0x2b, 0x53}};
const IID IID_XmlDocumentIO = {0x6cd0e74e, 0xee65, 0x4489, {0x9e, 0xbf, 0xca, 0x43, 0xe8, 0x7b, 0xa6, 0x37}};
const IID IID_XmlDocument = {0xf7f3a506, 0x1e87, 0x42d6, {0xbc, 0xfb, 0xb8, 0xc8, 0x09, 0xfa, 0x54, 0x94}};

struct ToastNotifier : IInspectable
{
    virtual HRESULT STDMETHODCALLTYPE Show(IUnknown* toast) = 0;
    virtual HRESULT STDMETHODCALLTYPE Hide(IUnknown* toast) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Setting(INT32* setting) = 0;
};

struct ManagerStatics : IInspectable
{
    virtual HRESULT STDMETHODCALLTYPE CreateToastNotifier(ToastNotifier** notifier) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateToastNotifierWithId(HSTRING id, ToastNotifier** notifier) = 0;
};

struct ManagerStatics2 : IInspectable
{
    virtual HRESULT STDMETHODCALLTYPE get_History(IInspectable** history) = 0;
};

struct VectorView : IInspectable
{
    virtual HRESULT STDMETHODCALLTYPE GetAt(UINT32 index, IInspectable** item) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Size(UINT32* size) = 0;
};

struct History2 : IInspectable
{
    virtual HRESULT STDMETHODCALLTYPE GetHistory(VectorView** toasts) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetHistoryWithId(HSTRING id, VectorView** toasts) = 0;
};

struct ToastFactory : IInspectable
{
    virtual HRESULT STDMETHODCALLTYPE CreateToastNotification(IUnknown* xml, IInspectable** toast) = 0;
};

struct XmlDocumentIO : IInspectable
{
    virtual HRESULT STDMETHODCALLTYPE LoadXml(HSTRING xml) = 0;
};

} // namespace abi
} // namespace windowstoast

namespace
{

using namespace windowstoast::abi;

// A COM pointer let go of at the end of its scope.
template <typename T> struct Ref
{
    Ref() = default;
    Ref(const Ref&) = delete;
    Ref& operator=(const Ref&) = delete;
    ~Ref()
    {
        if (p != nullptr) p->Release();
    }
    T* operator->() const { return p; }
    void** out() { return reinterpret_cast<void**>(&p); }
    T* p = nullptr;
};

std::wstring wide(const std::string& utf8)
{
    if (utf8.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), nullptr, 0);
    if (n <= 0) return std::wstring();
    std::wstring out((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), &out[0], n);
    return out;
}

// A call's result, a failure too when it gave nothing back.
template <typename T> HRESULT got(HRESULT hr, const Ref<T>& ref)
{
    return SUCCEEDED(hr) && ref.p == nullptr ? E_POINTER : hr;
}

// combase's entry points, which Windows 7 lacks.
struct Combase
{
    HRESULT(WINAPI* createString)(PCWSTR, UINT32, HSTRING*) = nullptr;
    HRESULT(WINAPI* deleteString)(HSTRING) = nullptr;
    HRESULT(WINAPI* factory)(HSTRING, REFIID, void**) = nullptr;
    HRESULT(WINAPI* activate)(HSTRING, IInspectable**) = nullptr;
    bool ok = false;

    Combase()
    {
        HMODULE dll = LoadLibraryExW(L"combase.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (dll == nullptr) return;
        find(dll, "WindowsCreateString", createString);
        find(dll, "WindowsDeleteString", deleteString);
        find(dll, "RoGetActivationFactory", factory);
        find(dll, "RoActivateInstance", activate);
        ok = createString != nullptr && deleteString != nullptr && factory != nullptr && activate != nullptr;
    }

    template <typename F> static void find(HMODULE dll, const char* name, F& fn)
    {
        fn = reinterpret_cast<F>(reinterpret_cast<void*>(GetProcAddress(dll, name)));
    }
};

const Combase& combase()
{
    static const Combase c;
    return c;
}

// A WinRT string; only made once combase() is ok.
struct Text
{
    explicit Text(const std::wstring& s) { combase().createString(s.c_str(), (UINT32)s.size(), &h); }
    Text(const Text&) = delete;
    Text& operator=(const Text&) = delete;
    ~Text() { combase().deleteString(h); }
    HSTRING h = nullptr;
};

const wchar_t MANAGER[] = L"Windows.UI.Notifications.ToastNotificationManager";
const wchar_t TOAST[] = L"Windows.UI.Notifications.ToastNotification";

} // namespace

namespace windowstoast
{

std::string toastXml(const std::string& title, const std::string& body)
{
    auto safe = [](const std::string& s) {
        std::string out;
        for (char c : s)
        {
            if (c == '&')
                out += "&amp;";
            else if (c == '<')
                out += "&lt;";
            else if (c == '>')
                out += "&gt;";
            else if ((unsigned char)c < 0x20)
                // XML takes no others, and a line break is shown as a space.
                out += ' ';
            else
                out += c;
        }
        return out;
    };
    return "<toast><visual><binding template=\"ToastGeneric\"><text>" + safe(title) + "</text><text>" + safe(body)
           + "</text></binding></visual></toast>";
}

bool registerApp(const std::string& id, const std::string& name, const std::string& icon)
{
    const std::wstring key = L"Software\\Classes\\AppUserModelId\\" + wide(id);
    auto set = [&key](const wchar_t* value, const std::string& utf8) {
        const std::wstring text = wide(utf8);
        return RegSetKeyValueW(HKEY_CURRENT_USER, key.c_str(), value, REG_SZ, text.c_str(),
                               (DWORD)((text.size() + 1) * sizeof(wchar_t)))
               == ERROR_SUCCESS;
    };
    return set(L"DisplayName", name) && (icon.empty() || set(L"IconUri", icon));
}

bool show(const std::string& id, const std::string& title, const std::string& body, std::string* why)
{
    HRESULT hr = S_OK;
    auto failed = [&hr, why](const char* step, HRESULT result) {
        hr = result;
        if (SUCCEEDED(hr)) return false;
        char buf[96];
        std::snprintf(buf, sizeof buf, "%s: 0x%08lx", step, (unsigned long)hr);
        if (why != nullptr) *why = buf;
        return true;
    };
    const Combase& c = combase();
    if (failed("combase", c.ok ? S_OK : E_NOTIMPL)) return false;

    Ref<ManagerStatics> manager;
    Ref<ToastNotifier> notifier;
    if (failed("manager", got(c.factory(Text(MANAGER).h, IID_ManagerStatics, manager.out()), manager))) return false;
    if (failed("notifier", got(manager->CreateToastNotifierWithId(Text(wide(id)).h, &notifier.p), notifier)))
        return false;
    // Turned off by the operator or a policy: as asked, nothing shows. An
    // app that has shown none yet has no setting, and the call fails.
    INT32 setting = 0;
    if (SUCCEEDED(notifier->get_Setting(&setting)) && setting != 0) return true;

    Ref<IInspectable> document;
    Ref<XmlDocumentIO> io;
    Ref<IUnknown> xml;
    if (failed("document", got(c.activate(Text(L"Windows.Data.Xml.Dom.XmlDocument").h, &document.p), document)))
        return false;
    if (failed("document io", got(document->QueryInterface(IID_XmlDocumentIO, io.out()), io))) return false;
    if (failed("xml", io->LoadXml(Text(wide(toastXml(title, body))).h))) return false;
    if (failed("document xml", got(document->QueryInterface(IID_XmlDocument, xml.out()), xml))) return false;

    Ref<ToastFactory> factory;
    Ref<IInspectable> toast;
    if (failed("factory", got(c.factory(Text(TOAST).h, IID_ToastFactory, factory.out()), factory))) return false;
    if (failed("toast", got(factory->CreateToastNotification(xml.p, &toast.p), toast))) return false;
    return !failed("show", notifier->Show(toast.p));
}

int kept(const std::string& id)
{
    const Combase& c = combase();
    Ref<ManagerStatics2> manager;
    Ref<IInspectable> history;
    Ref<History2> history2;
    Ref<VectorView> toasts;
    UINT32 count = 0;
    if (!c.ok) return -1;
    if (FAILED(got(c.factory(Text(MANAGER).h, IID_ManagerStatics2, manager.out()), manager))) return -1;
    if (FAILED(got(manager->get_History(&history.p), history))) return -1;
    if (FAILED(got(history->QueryInterface(IID_History2, history2.out()), history2))) return -1;
    if (FAILED(got(history2->GetHistoryWithId(Text(wide(id)).h, &toasts.p), toasts))) return -1;
    return FAILED(toasts->get_Size(&count)) ? -1 : (int)count;
}

} // namespace windowstoast
