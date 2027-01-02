#ifndef RAGTIME_UPDATE_DIALOG_H
#define RAGTIME_UPDATE_DIALOG_H

#include <functional>
#include <vector>

#include <wx/dialog.h>

#include "ragtime/update/Checker.h"

// What is newer: Ragtime, Data2G or both, each with a button that gets it
// and one that skips that version. Not modal: show it with
// ShowWithoutActivating(), so the keys stay where they were, and if a
// desktop hands it them all the same, Enter and Escape only mean Later. It deletes itself when closed.
class UpdateDialog : public wxDialog
{
public:
    // skip: the operator doesn't want to hear of this one again.
    UpdateDialog(wxWindow* parent, const std::vector<ragtime::update::Offer>& offers,
                 std::function<void(const ragtime::update::Offer&)> skip);

private:
    void done(wxWindow* get, wxWindow* skip);

    int left_ = 0;      // offers not yet answered
};

#endif
