// The Send window's picture to arrange (ComposerView), its letters from the
// system's fonts, and the window round them (SendEditor): items picked, moved
// and taken off by the mouse and the keys as they come from wx, and a Send
// from before there were layouts opened with its line of text. Needs a
// display: without one it is skipped (exit 77).

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <variant>

#include <wx/app.h>
#include <wx/config.h>
#include <wx/filename.h>
#include <wx/fileconf.h>
#include <wx/frame.h>
#include <wx/init.h>
#include <wx/panel.h>
#include <wx/utils.h>

#include "Check.h"
#include "ComposerView.h"
#include "OverlayLetters.h"
#include "PictureDialog.h"
#include "Pictures.h"
#include "SendEditor.h"

namespace overlay = ragtime::overlay;
namespace picture = ragtime::picture;

namespace
{

class TestApp : public wxApp
{
public:
    bool OnInit() override { return true; }
};

picture::Image blue(int width, int height)
{
    picture::Image image = picture::Image::blank(width, height, 3);
    for (size_t i = 2; i < image.pixels.size(); i += 3) image.pixels[i] = 200;
    return image;
}

// The pixels that differ, and the columns they are in.
struct Changed
{
    int count = 0;
    int left = 1 << 20;
    int right = -1;
};
Changed changed(const picture::Image& a, const picture::Image& b)
{
    Changed out;
    for (int y = 0; y < a.height; y++)
        for (int x = 0; x < a.width; x++)
        {
            const size_t at = ((size_t)y * a.width + x) * 3;
            if (std::equal(&a.pixels[at], &a.pixels[at] + 3, &b.pixels[at])) continue;
            out.count++;
            out.left = std::min(out.left, x);
            out.right = std::max(out.right, x);
        }
    return out;
}

void mouse(wxWindow* window, wxEventType type, int x, int y)
{
    wxMouseEvent event(type);
    event.SetEventObject(window);
    event.m_x = x;
    event.m_y = y;
    event.m_leftDown = type == wxEVT_MOTION;
    window->ProcessWindowEvent(event);
}

void key(wxWindow* window, int code)
{
    wxKeyEvent event(wxEVT_KEY_DOWN);
    event.SetEventObject(window);
    event.m_keyCode = code;
    event.m_uniChar = code < 128 ? code : 0;
    window->ProcessWindowEvent(event);
}

// The letters themselves: wider for more of them, as tall as asked for, and
// where they were measured to be.
void letters()
{
    overlay::Painter painter(systemLetters(), nullptr);
    overlay::TextItem item;
    item.text = "AG7EW";
    item.x = 0.1;
    item.y = 0.1;
    item.size = 0.2;
    item.strokeWidth = 0.0;
    overlay::Layout layout;
    layout.items.push_back(item);
    const picture::Image base = blue(400, 300);
    const overlay::Box box = painter.box(layout.items[0], 400, 300);
    CHECK(box.width > 100 && box.width < 300);
    const Changed ink = changed(base, painter.paint(base, layout));
    CHECK(ink.count > 500);
    CHECK(ink.left >= box.x - 3 && ink.right <= box.x + box.width + 3);
    CHECK(ink.right - ink.left > box.width * 0.8);

    item.text = "AG7EW AG7EW";
    CHECK(painter.box(item, 400, 300).width > box.width * 1.8);
    item.text = "AG7EW\nAG7EW";
    CHECK(painter.box(item, 400, 300).height > box.height * 1.7);
    // The same layout on a picture twice as big is twice as big.
    CHECK(std::fabs(painter.box(layout.items[0], 800, 600).width - 2 * box.width) < box.width * 0.1);
}

void arranging()
{
    auto* frame = new wxFrame(nullptr, wxID_ANY, "Composer", wxDefaultPosition, wxSize(500, 400));
    auto painter = std::make_shared<overlay::Painter>(systemLetters(), nullptr);
    auto* room = new wxPanel(frame);
    auto* view = new ComposerView(room, wxSize(412, 312), painter);
    view->SetSize(412, 312);
    frame->Show();
    // Until it is drawn: GTK takes a few turns to make a window.
    auto drawn = std::make_shared<bool>(false);
    view->Bind(wxEVT_PAINT, [drawn](wxPaintEvent& e) {
        *drawn = true;
        e.Skip();
    });
    for (int i = 0; i < 100 && !*drawn; i++)
    {
        wxYield();
        wxMilliSleep(20);
    }
    CHECK(*drawn);
    // One screen pixel to one of its own, 6 in from the corner (at the usual
    // scale of a screen; the steps below hold at any).
    view->setBase(blue(400, 300));
    int changes = 0;
    view->onChange = [&changes]() { changes++; };
    overlay::RectItem box;
    box.fillKind = "solid";
    box.x = 0.25;
    box.y = 0.25;
    box.width = 0.25;
    box.height = 0.25;
    view->composer().add(box);
    view->composer().pick(-1);
    view->changed();
    CHECK_EQ(changes, 1);

    mouse(view, wxEVT_LEFT_DOWN, 156, 118);
    CHECK_EQ(view->composer().picked(), 0);
    mouse(view, wxEVT_MOTION, 196, 148);
    mouse(view, wxEVT_LEFT_UP, 196, 148);
    const overlay::RectItem* moved = view->composer().itemAs<overlay::RectItem>();
    CHECK(moved != nullptr);
    if (moved == nullptr) return;
    CHECK(moved->x > 0.3 && moved->y > 0.3);
    CHECK(std::fabs(moved->width - 0.25) < 1e-6);
    CHECK_EQ(changes, 2);

    const double x = moved->x, width = moved->width;
    key(view, WXK_RIGHT);
    CHECK(std::fabs(moved->x - x - 1.0 / 400) < 1e-6);
    key(view, '+');
    CHECK(moved->width > width);
    key(view, '[');
    CHECK(std::fabs(moved->rotation - 1.0) < 1e-6);
    CHECK_EQ(changes, 5);
    wxYield();
    key(view, WXK_DELETE);
    CHECK(view->composer().layout().empty());
    CHECK_EQ(view->composer().picked(), -1);
    frame->Destroy();
}

void window(const std::string& folder)
{
    SendEditorContext context;
    context.callsign = "W1AW";
    context.templates = folder;
    PictureGear gear;
    gear.mode = {"fast", 2400, 121, 32, 2.12, 46.76, {}};
    gear.label = gear.words = gear.mode.name;
    context.gears.push_back(gear);

    // A Send from before layouts, its picture gone from where it was picked:
    // its line of text is an item now, along the bottom.
    picture::Send old;
    old.name = "73";
    old.text = "73 de {mycall}";
    old.source = folder + "/gone.png";
    old.side = 320;
    old.seconds = 60;
    old.mode = gear.mode.name;
    const wxImage base = toWxImage(blue(320, 240));
    SendEditor editor(nullptr, context, old, base, base);
    CHECK(editor.ready());
    const std::vector<overlay::Item>& items = editor.view().composer().layout().items;
    CHECK_EQ(items.size(), (size_t)1);
    const overlay::TextItem* line = items.empty() ? nullptr : std::get_if<overlay::TextItem>(&items[0]);
    CHECK(line != nullptr && line->text == "73 de {mycall}" && line->y > 0.9);
    const Changed ink = changed(blue(320, 240), editor.view().painted());
    CHECK(ink.count > 100);
    CHECK(std::abs(ink.left + ink.right - 320) < 12);
    // It fits the smallest screen Ragtime is made for.
    CHECK(editor.GetSize().x <= 1366 && editor.GetSize().y <= 728);

    // Saved as it was, it isn't made again; with an item moved it is.
    editor.view().composer().pick(-1);
    auto save = [&editor]() {
        editor.CallAfter([&editor]() {
            wxCommandEvent ok(wxEVT_BUTTON, wxID_OK);
            if (wxWindow* button = editor.FindWindow(wxID_OK)) button->ProcessWindowEvent(ok);
            if (editor.IsModal()) editor.EndModal(wxID_CANCEL);
        });
        return editor.ShowModal();
    };
    CHECK_EQ(save(), (int)wxID_OK);
    CHECK(!editor.remake());
    CHECK_EQ(editor.send().text, std::string("73 de {mycall}"));
    editor.view().composer().pick(0);
    editor.view().composer().nudge(0, -5);
    CHECK_EQ(save(), (int)wxID_OK);
    CHECK(editor.remake());
    CHECK(editor.picture().IsOk() && editor.picture().GetWidth() == 320);
    CHECK_EQ(editor.send().layout.items.size(), (size_t)1);
}

} // namespace

wxIMPLEMENT_APP_NO_MAIN(TestApp);

int main(int argc, char** argv)
{
    wxApp::SetInstance(new TestApp);
    if (!wxEntryStart(argc, argv) || !wxGetApp().CallOnInit())
    {
        std::printf("No display: skipped\n");
        return 77;
    }
    // A failed assertion fails the test, and doesn't stop to ask.
    wxSetAssertHandler([](const wxString& file, int line, const wxString&, const wxString& cond, const wxString&) {
        std::printf("%s:%d: %s\n", static_cast<const char*>(file.utf8_str()), line,
                    static_cast<const char*>(cond.utf8_str()));
        CHECK(!"wxWidgets assertion");
    });
    // Settings of its own, never the operator's.
    const wxString file = wxFileName::CreateTempFileName("ragtime-send-composer");
    wxConfigBase::Set(new wxFileConfig("", "", file, "", wxCONFIG_USE_LOCAL_FILE));
    letters();
    arranging();
    window(std::string(wxFileName(file).GetPath().utf8_str()));
    delete wxConfigBase::Set(nullptr);
    wxRemoveFile(file);
    wxTheApp->ProcessPendingEvents();
    wxEntryCleanup();
    return ragtime_test::finish();
}
