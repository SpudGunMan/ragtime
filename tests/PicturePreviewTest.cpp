// The preview pane in the dialogs that pick a picture (app/src/PicturePreview),
// on GTK: the dialog the pane is in must be the one on the screen (wxWidgets
// 3.3 shows another unless asked for a preview), and picking a picture must
// show it there. Needs a display: without one it is skipped (exit 77).

#include <cstdio>
#include <string>

#include <gtk/gtk.h>

#include <wx/app.h>
#include <wx/filedlg.h>
#include <wx/filefn.h>
#include <wx/filename.h>
#include <wx/image.h>
#include <wx/init.h>
#include <wx/timer.h>

#include "Check.h"
#include "PicturePreview.h"

namespace
{

class TestApp : public wxApp
{
public:
    bool OnInit() override { return true; }
};

// The picture in the pane, or null: the pane is a box, the picture first.
GdkPixbuf* paneImage(GtkFileChooser* chooser)
{
    GtkWidget* pane = gtk_file_chooser_get_preview_widget(chooser);
    if (pane == nullptr || !GTK_IS_CONTAINER(pane)) return nullptr;
    GList* children = gtk_container_get_children(GTK_CONTAINER(pane));
    GdkPixbuf* pixbuf = nullptr;
    if (children != nullptr && GTK_IS_IMAGE(children->data)) pixbuf = gtk_image_get_pixbuf(GTK_IMAGE(children->data));
    g_list_free(children);
    return pixbuf;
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
    int result = 0;
    {
        // A folder of its own with one picture, 400 x 200.
        const wxString folder = wxFileName::CreateTempFileName("ragtime-preview");
        wxRemoveFile(folder);
        CHECK(wxFileName::Mkdir(folder));
        const wxString file = folder + "/wide.png";
        wxImage::AddHandler(new wxPNGHandler);
        wxImage picture(400, 200);
        picture.SetRGB(wxRect(0, 0, 400, 200), 200, 40, 40);
        CHECK(picture.SaveFile(file, wxBITMAP_TYPE_PNG));

        wxFileDialog dialog(nullptr, "Pick a picture", folder, "", "*", PICK_PICTURE_STYLE);
        PicturePreview preview(dialog);
        auto* chooser = GTK_FILE_CHOOSER(dialog.GetHandle());

        bool mapped = false, shown = false;
        int width = 0, height = 0, ticks = 0;
        wxTimer timer;
        timer.Bind(wxEVT_TIMER, [&](wxTimerEvent&) {
            ticks++;
            mapped = mapped || gtk_widget_get_mapped(dialog.GetHandle());
            if (ticks == 5) gtk_file_chooser_select_filename(chooser, file.utf8_str());
            GdkPixbuf* image = paneImage(chooser);
            if (image != nullptr && gtk_file_chooser_get_preview_widget_active(chooser))
            {
                shown = true;
                width = gdk_pixbuf_get_width(image);
                height = gdk_pixbuf_get_height(image);
            }
            if ((mapped && shown) || ticks >= 100)
            {
                timer.Stop();
                dialog.EndModal(wxID_CANCEL);
            }
        });
        timer.Start(100);
        dialog.ShowModal();

        CHECK(mapped);
        CHECK(shown);
        CHECK_EQ(width, 220);
        CHECK_EQ(height, 110);
        wxFileName::Rmdir(folder, wxPATH_RMDIR_RECURSIVE);
        result = ragtime_test::finish();
    }
    wxEntryCleanup();
    return result;
}
