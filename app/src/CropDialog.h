#ifndef RAGTIME_CROP_DIALOG_H
#define RAGTIME_CROP_DIALOG_H

#include <wx/dialog.h>

#include "ragtime/picture/CropBox.h"
#include "ragtime/picture/Picture.h"

class CropView;
class wxChoice;
class wxStaticText;

// Crop...: the picture with a box over it, its inside what is kept. Drag the
// box about, or its edges and corners; the wheel sizes it. Any shape, or kept
// to one; Square and Subject place one where the most is going on
// (picture/Crop, as Raggety's crops do).
class CropDialog : public wxDialog
{
public:
    CropDialog(wxWindow* parent, const ragtime::picture::Image& picture, const ragtime::picture::Part& part);

    // After OK.
    ragtime::picture::Part part() const;

private:
    void show();

    const ragtime::picture::Image& picture_;
    CropView* view_ = nullptr;
    wxChoice* shape_ = nullptr;
    wxStaticText* size_ = nullptr;
};

#endif
