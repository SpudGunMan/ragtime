// Sends (core/src/picture/Sends): the store of pictures made ahead of time,
// their file names and captions, the sent-pictures list; and cutting a
// coded picture short to fit a slower gear (image/src/Cut), both kinds.

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "Check.h"
#include "ragtime/files/SessionFiles.h"
#include "ragtime/image/Codec.h"
#include "ragtime/image/CoolChic.h"
#include "ragtime/image/Cut.h"
#include "ragtime/picture/Picture.h"
#include "ragtime/picture/Sends.h"

using namespace ragtime;
using picture::Send;

namespace fs = std::filesystem;

namespace
{

std::vector<uint8_t> readFile(const std::string& path)
{
    std::ifstream f(path, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

fs::path freshDir(const std::string& name)
{
    fs::path dir = fs::temp_directory_path() / name;
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir);
    return dir;
}

void fileNames()
{
    CHECK_EQ(picture::sendFileName("Tower at sunset", Send::Codec::CoolChic), std::string("Tower-at-sunset.rcc"));
    CHECK_EQ(picture::sendFileName("QSL card v1.2", Send::Codec::Jpeg2000), std::string("QSL-card-v1-2.j2k"));
    CHECK_EQ(picture::sendFileName("  ", Send::Codec::Jpeg2000), std::string("picture.j2k"));
    CHECK_EQ(picture::sendFileName("Größe!", Send::Codec::Jpeg2000), std::string("Gr-e.j2k"));
}

void captions()
{
    picture::CaptionFields f;
    f.theircall = "W1AW";
    f.mycall = "AG7EW";
    f.snr = "-6";
    f.utc = "2015";
    f.band = "20 m";
    f.grid = "CN85";
    CHECK_EQ(picture::fillCaption("{theircall} de {mycall}, UR {snr} dB, 73", f),
             std::string("W1AW de AG7EW, UR -6 dB, 73"));
    CHECK_EQ(picture::fillCaption("{MyCall} in {grid} on {band} at {utc}Z", f),
             std::string("AG7EW in CN85 on 20 m at 2015Z"));
    // An empty field takes its place out, and its space.
    picture::CaptionFields none;
    none.mycall = "AG7EW";
    CHECK_EQ(picture::fillCaption("{theircall} de {mycall} {snr}", none), std::string("de AG7EW"));
    CHECK_EQ(picture::fillCaption("{theircall}, here it is again", none), std::string("here it is again"));
    // No S/N: its unit goes too, but not a word that only starts so.
    CHECK_EQ(picture::fillCaption("de {mycall} {snr} dB 73", none), std::string("de AG7EW 73"));
    CHECK_EQ(picture::fillCaption("{snr} dBm here", none), std::string("dBm here"));
    CHECK_EQ(picture::fillCaption("Hi {theircall}!", none), std::string("Hi!"));
    // Anything else in braces stays as typed.
    CHECK_EQ(picture::fillCaption("{nope} {mycall}", none), std::string("{nope} AG7EW"));
    CHECK_EQ(picture::fillCaption("", none), std::string());
}

void store()
{
    fs::path root = freshDir("ragtime-sends-test");
    picture::SendStore sends(files::utf8FromPath(root / "sends"));
    CHECK(sends.list().empty());

    Send a;
    a.name = "Tower at sunset";
    a.codec = Send::Codec::CoolChic;
    a.file = picture::sendFileName(a.name, a.codec);
    a.side = 480;
    a.seconds = 60;
    a.mode = "E2C";
    a.gear = "gear E2C";
    a.budget = 3912;
    a.text = "{mycall} · {grid}";
    a.caption = "{theircall} de {mycall}";
    a.source = "/home/op/Pictures/tower.jpg";
    a.createdMs = 1766175300000ull;     // 2025-12-19T20:15:00Z
    std::string error;
    CHECK(sends.create(a, error));
    CHECK_EQ(a.id, std::string("20251219-201500"));
    Send b = a;
    b.name = "Second";
    CHECK(sends.create(b, error));
    CHECK_EQ(b.id, std::string("20251219-201500-2"));

    std::vector<Send> all = sends.list();
    CHECK_EQ(all.size(), (size_t)2);
    if (all.size() == 2)
    {
        CHECK_EQ(all[0].id, a.id);
        CHECK_EQ(all[0].name, a.name);
        CHECK_EQ(all[0].text, a.text);
        CHECK(all[0].codec == Send::Codec::CoolChic);
        CHECK(all[0].state == Send::State::Queued);
        CHECK_EQ(all[0].budget, (uint64_t)3912);
        CHECK_EQ(all[0].createdMs, a.createdMs);
        CHECK_EQ(all[0].source, a.source);
        CHECK(all[0].layout.empty() && all[0].crop.whole());    // from before there were any
    }

    // Made, saved, read back.
    a.state = Send::State::Ready;
    a.bytes = 3900;
    a.width = 480;
    a.height = 360;
    a.madeMs = a.createdMs + 252000;
    a.makeSeconds = 252.5;
    a.layout = overlay::builtInTemplates()[0];
    a.crop = picture::Part{0.25, 0.0, 0.5, 1.0};
    CHECK(sends.save(a, error));
    Send back;
    CHECK(sends.load(a.id, back));
    CHECK(back.ready());
    CHECK_EQ(back.width, 480);
    CHECK_EQ(overlay::write(back.layout), overlay::write(a.layout));
    CHECK(back.crop == a.crop);
    CHECK_EQ(back.madeMs, a.madeMs);
    CHECK(back.makeSeconds > 252.0 && back.makeSeconds < 253.0);
    CHECK_EQ(sends.path(a.id, picture::SEND_THUMB),
             files::utf8FromPath(root / "sends" / a.id / picture::SEND_THUMB));

    // One left Making by a Ragtime that closed goes back in the queue.
    b.state = Send::State::Making;
    CHECK(sends.save(b, error));
    CHECK_EQ(sends.requeueUnfinished(), 1);
    CHECK(sends.load(b.id, back));
    CHECK(back.state == Send::State::Queued);

    // A folder whose send.json doesn't read is left out.
    fs::create_directories(root / "sends" / "junk");
    std::ofstream(root / "sends" / "junk" / picture::SEND_INFO) << "not json";
    CHECK_EQ(sends.list().size(), (size_t)2);

    CHECK(!sends.remove(".."));
    CHECK(sends.remove(b.id));
    CHECK_EQ(sends.list().size(), (size_t)1);
    CHECK(!fs::exists(root / "sends" / b.id));
}

void sent()
{
    fs::path root = freshDir("ragtime-sent-pictures-test");
    fs::create_directories(root / "20261219-194300");
    fs::create_directories(root / "20261218-101500");
    fs::create_directories(root / "20261219-194300-2");
    std::ofstream(root / "20261219-194300" / "tower.rcc") << "xyz";
    std::ofstream(root / "20261218-101500" / "shack.j2k") << "abcdef";
    std::ofstream(root / "20261219-194300-2" / "notes.txt") << "not a picture";
    std::vector<picture::SentPicture> list = picture::sentPictures(files::utf8FromPath(root));
    CHECK_EQ(list.size(), (size_t)2);
    if (list.size() == 2)
    {
        CHECK_EQ(list[0].name, std::string("tower.rcc"));
        CHECK_EQ(list[1].name, std::string("shack.j2k"));
        CHECK_EQ(list[1].bytes, (uint64_t)6);
        CHECK(list[0].sentMs > list[1].sentMs);
    }
    CHECK(picture::sentPictures(files::utf8FromPath(root / "missing")).empty());
}

// A test picture: soft bands and a disc, so the codec has some detail.
picture::Image testPicture(int w, int h)
{
    picture::Image img;
    img.width = w;
    img.height = h;
    img.channels = 3;
    img.pixels.resize((size_t)w * h * 3);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
        {
            uint8_t* p = &img.pixels[((size_t)y * w + x) * 3];
            int dx = x - w / 2, dy = y - h / 2;
            bool disc = dx * dx + dy * dy < (h / 4) * (h / 4);
            p[0] = (uint8_t)(disc ? 240 : (x * 255 / w));
            p[1] = (uint8_t)(disc ? 200 : (y * 255 / h));
            p[2] = (uint8_t)(((x / 8 + y / 8) % 2) ? 90 : 160);
        }
    return img;
}

void cutJpeg2000()
{
    if (!image::available()) return;
    image::Coded coded;
    std::string error;
    CHECK(image::encode(testPicture(320, 240), 6000, coded, error));
    const std::vector<uint8_t>& bytes = coded.bytes;
    CHECK(bytes.size() > 2000);
    const size_t least = image::smallestCut(bytes.data(), bytes.size());
    CHECK(least >= picture::MIN_PICTURE_BYTES);
    CHECK(least < 1000);
    // Room for it all: all of it.
    CHECK_EQ(image::cutToFit(bytes.data(), bytes.size(), bytes.size() + 100), bytes.size());
    // Too little: nothing.
    CHECK_EQ(image::cutToFit(bytes.data(), bytes.size(), least - 1), (size_t)0);
    // Cut to 2,000 bytes, it decodes to the whole picture, softer.
    const size_t cut = image::cutToFit(bytes.data(), bytes.size(), 2000);
    CHECK_EQ(cut, (size_t)2000);
    picture::Image out;
    CHECK(image::decode(bytes.data(), cut, out, error));
    CHECK_EQ(out.width, 320);
    CHECK_EQ(out.height, 240);
    // So does the least.
    CHECK(image::decode(bytes.data(), least, out, error));
    CHECK_EQ(out.width, 320);
}

void cutCoolChic()
{
    const std::vector<uint8_t> bytes = readFile(std::string(RAGTIME_SOURCE_DIR) + "/tests/data/coolchic/tiny.rcc");
    CHECK(!bytes.empty());
    if (bytes.empty()) return;
    const size_t least = image::smallestCut(bytes.data(), bytes.size());
    CHECK(least > 0);
    CHECK(least <= bytes.size());
    image::coolchic::Decoder header;
    header.feed(bytes.data(), bytes.size());
    CHECK(least > header.latentStart());
    CHECK_EQ(image::cutToFit(bytes.data(), bytes.size(), bytes.size()), bytes.size());
    if (least < bytes.size())
    {
        const size_t cut = image::cutToFit(bytes.data(), bytes.size(), least);
        CHECK_EQ(cut, least);
        picture::Image out;
        std::string error;
        CHECK(image::coolchicDecode(bytes.data(), cut, out, error));
        CHECK_EQ(out.width, header.architecture()->width);
    }
    // Not a picture at all.
    const uint8_t junk[] = {1, 2, 3, 4, 5, 6, 7, 8};
    CHECK_EQ(image::smallestCut(junk, sizeof junk), (size_t)0);
    CHECK_EQ(image::cutToFit(junk, sizeof junk, 1000), (size_t)0);
}

} // namespace

int main()
{
    fileNames();
    captions();
    store();
    sent();
    cutJpeg2000();
    cutCoolChic();
    return ragtime_test::finish();
}
