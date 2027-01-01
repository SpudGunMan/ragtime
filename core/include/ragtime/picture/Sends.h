#ifndef RAGTIME_PICTURE_SENDS_H
#define RAGTIME_PICTURE_SENDS_H

// Sends (Jeff, 2026-12-19, after Andrew's ask): pictures coded ahead of
// time and kept, ready to go, so a Cool-chic fit's minutes pass while the
// operator chats or sleeps rather than while the net waits. Each Send is a
// folder of its own under the store's root:
//
//   send.json      what it is (Send, below), as the window last saved it
//   picture.png    the picture as it is coded: cropped, shrunk, its layout
//                  (text, boxes, smaller pictures) painted on
//   base.png       the same with nothing on it, for the window to paint anew
//   <file>         the coded stream, once made: what goes on the air
//   thumb.png      a small copy of the coded picture, for the windows
//
// A Send is made once, for the most airtime the operator would give it;
// a slower gear gets the progressive stream cut short to fit
// (image::cutToFit), with no new fit. The text that changes with each
// contact goes in a caption line sent with it (fillCaption), never painted
// in, so the picture never has to be made again.
//
// No codecs and no drawing here: the app paints, shrinks and codes the
// pictures; this keeps the list on disk and fills in the captions.

#include <cstdint>
#include <string>
#include <vector>

#include "ragtime/overlay/Layout.h"
#include "ragtime/picture/CropBox.h"

namespace ragtime
{
namespace picture
{

struct Send
{
    enum class Codec
    {
        Jpeg2000,
        CoolChic
    };
    enum class State
    {
        Queued,     // waiting its turn to be made
        Making,     // being made now
        Ready,      // made: file is there
        Failed      // couldn't be made: error says why
    };

    std::string id;             // its folder's name, given by SendStore::create
    std::string name;           // the operator's: "Tower at sunset"
    std::string file;           // the stream's name on the air: "Tower-at-sunset.rcc"
    Codec codec = Codec::Jpeg2000;
    int side = 0;               // the longest side asked for, in pixels
    int seconds = 0;            // the most airtime it is made for
    std::string mode;           // in this mode (data2g-host's name for it)
    std::string gear;           // and those words for it: "gear E2C"
    uint64_t budget = 0;        // so at most this many bytes
    Part crop;                  // the part of the picture picked that it shows
    overlay::Layout layout;     // painted on it, its fields filled in when made
    // The words on it, on one line, for the search. In a Send from before
    // there were layouts, a line painted along the bottom.
    std::string text;
    std::string caption;        // sent with it, filled in as it goes: "{theircall} de {mycall}"
    std::string source;         // the picture picked, UTF-8 (shown, and read again by Edit)
    State state = State::Queued;
    std::string error;
    uint64_t createdMs = 0;     // UTC milliseconds
    uint64_t madeMs = 0;
    double makeSeconds = 0.0;   // how long it took to make
    uint64_t bytes = 0;         // the stream's
    int width = 0;              // the picture's, as coded
    int height = 0;

    bool ready() const { return state == State::Ready && bytes > 0; }
    bool waiting() const { return state == State::Queued || state == State::Making; }
};

// The file names in a Send's folder.
constexpr const char* SEND_INFO = "send.json";
constexpr const char* SEND_PICTURE = "picture.png";
constexpr const char* SEND_THUMB = "thumb.png";

// The stream's name for a Send called name: its letters, digits, '-' and
// '_', the rest made '-', cut to 40 bytes, with ".j2k" or ".rcc".
std::string sendFileName(const std::string& name, Send::Codec codec);

// The Sends kept under one folder.
class SendStore
{
public:
    explicit SendStore(std::string root);
    const std::string& root() const { return root_; }

    // Every Send whose send.json reads, the oldest first.
    std::vector<Send> list() const;
    bool load(const std::string& id, Send& out) const;
    // A new folder for send, named by its createdMs (UTC "20261219-201500",
    // with "-2" and on when taken), its id set and send.json written.
    bool create(Send& send, std::string& error);
    // send.json written again, by way of a file beside it, so a crash
    // never leaves half of one.
    bool save(const Send& send, std::string& error) const;
    // The folder and all in it.
    bool remove(const std::string& id);
    // A path in a Send's folder, UTF-8.
    std::string path(const std::string& id, const std::string& name) const;
    std::string folder(const std::string& id) const;

    // Sends left Making by a Ragtime that closed or crashed while making
    // them, put back to Queued; how many.
    int requeueUnfinished();

private:
    std::string root_;
};

// send.json's text, and back. False if it isn't one.
std::string sendJson(const Send& send);
bool parseSendJson(const std::string& text, Send& out);

// What a caption's fields are filled with. One left empty takes its
// field out, with the space before it ("de {mycall} {snr}" with no S/N
// is "de AG7EW").
struct CaptionFields
{
    std::string theircall;      // the station it goes to, or the one picked
    std::string mycall;
    std::string grid;           // our locator
    std::string snr;            // how we hear theirs: "-6"
    std::string utc;            // "2015"
    std::string band;           // "20 m"
    std::string date;           // "2026-12-19"
};

// The caption with its fields filled: {theircall}, {mycall}, {grid},
// {snr}, {utc}, {band} and {date}, any case. Anything else in braces is
// left as typed. Spaces are tidied: none doubled, none at either end, none
// before , . ! or ?.
std::string fillCaption(const std::string& caption, const CaptionFields& fields);

// The fields a caption or a picture's text may use, for the windows to
// list: "{theircall}", "{mycall}", ...
const std::vector<std::string>& captionFieldNames();

// Pictures already sent (sendPicture keeps each in a folder of its own
// under root, named by the UTC time it went): the newest first. Only
// JPEG 2000 (.j2k) and Cool-chic (.rcc) files.
struct SentPicture
{
    std::string path;       // UTF-8
    std::string name;       // its file name
    uint64_t bytes = 0;
    uint64_t sentMs = 0;    // from its folder's name, else the file's time
};
std::vector<SentPicture> sentPictures(const std::string& root, size_t most = 500);

} // namespace picture
} // namespace ragtime

#endif
