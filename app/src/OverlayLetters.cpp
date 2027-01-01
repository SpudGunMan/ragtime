#include "OverlayLetters.h"

#include <algorithm>
#include <memory>

#include <wx/bitmap.h>
#include <wx/dcmemory.h>
#include <wx/font.h>
#include <wx/graphics.h>
#include <wx/image.h>

#include "ragtime/text/Case.h"

using ragtime::overlay::Letters;
using ragtime::overlay::TextItem;

namespace
{

// Lines are measured this tall and the answer shrunk: fonts round their
// letters' widths to whole pixels when small, and the outline is drawn big.
constexpr double MEASURED = 200.0;

// The item's font with letters pixels tall where gc draws.
wxFont fontFor(const TextItem& style, double pixels, wxGraphicsContext& gc)
{
    wxFontInfo info(10);
    const std::string family = ragtime::text::lower(style.fontFamily);
    if (family == "serif")
        info.Family(wxFONTFAMILY_ROMAN);
    else if (family == "monospace")
        info.Family(wxFONTFAMILY_TELETYPE);
    else if (family == "cursive")
        info.Family(wxFONTFAMILY_SCRIPT);
    else
    {
        info.Family(wxFONTFAMILY_SWISS);
        if (!family.empty() && family != "sans-serif") info.FaceName(wxString::FromUTF8(style.fontFamily));
    }
    info.Bold(style.bold).Italic(style.italic);
    wxFont font(info);
    double dpi = 96.0;
    gc.GetDPI(nullptr, &dpi);
    font.SetFractionalPointSize(std::max(0.5, pixels * 72.0 / std::max(1.0, dpi)));
    return font;
}

class WxLetters : public Letters
{
public:
    Size measure(const TextItem& style, double pixels, const std::string& line) override
    {
        if (!gc_)
        {
            bitmap_.Create(1, 1, 24);
            dc_.SelectObject(bitmap_);
            gc_.reset(wxGraphicsContext::Create(dc_));
            if (!gc_) return Size{pixels * 0.5 * (double)line.size(), pixels * 0.9, pixels * 0.25};
        }
        gc_->SetFont(fontFor(style, MEASURED, *gc_), *wxWHITE);
        double width = 0, height = 0, descent = 0;
        gc_->GetTextExtent(wxString::FromUTF8(line), &width, &height, &descent);
        const double by = pixels / MEASURED;
        return Size{width * by, (height - descent) * by, descent * by};
    }

    std::vector<uint8_t> draw(const TextItem& style, double pixels, const std::vector<Line>& lines, int width,
                              int height) override
    {
        std::vector<uint8_t> out((size_t)width * (size_t)height);
        wxBitmap bitmap(width, height, 24);
        {
            wxMemoryDC dc(bitmap);
            dc.SetBackground(*wxBLACK_BRUSH);
            dc.Clear();
            std::unique_ptr<wxGraphicsContext> gc(wxGraphicsContext::Create(dc));
            if (!gc) return out;
            gc->SetAntialiasMode(wxANTIALIAS_DEFAULT);
            gc->SetFont(fontFor(style, pixels, *gc), *wxWHITE);
            for (const Line& line : lines) gc->DrawText(wxString::FromUTF8(line.text), line.x, line.y);
        }
        // White on black: how light a pixel is, is how much is covered.
        const wxImage image = bitmap.ConvertToImage();
        const unsigned char* rgb = image.GetData();
        for (size_t i = 0; i < out.size(); i++) out[i] = (uint8_t)((rgb[i * 3] + rgb[i * 3 + 1] + rgb[i * 3 + 2]) / 3);
        return out;
    }

private:
    wxBitmap bitmap_;
    wxMemoryDC dc_;
    std::unique_ptr<wxGraphicsContext> gc_;
};

} // namespace

std::shared_ptr<Letters> systemLetters()
{
    return std::make_shared<WxLetters>();
}
