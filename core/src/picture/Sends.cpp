#include "ragtime/picture/Sends.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "ragtime/files/SessionFiles.h"
#include "ragtime/json/Json.h"
#include "ragtime/radio/PathLog.h"
#include "ragtime/text/Case.h"

namespace fs = std::filesystem;

namespace ragtime
{
namespace picture
{

namespace
{
using text::lower;


const char* codecWord(Send::Codec codec)
{
    return codec == Send::Codec::CoolChic ? "coolchic" : "jpeg2000";
}

const char* stateWord(Send::State state)
{
    switch (state)
    {
        case Send::State::Queued: return "queued";
        case Send::State::Making: return "making";
        case Send::State::Ready: return "ready";
        case Send::State::Failed: return "failed";
    }
    return "queued";
}

Send::State stateOf(const std::string& word)
{
    if (word == "making") return Send::State::Making;
    if (word == "ready") return Send::State::Ready;
    if (word == "failed") return Send::State::Failed;
    return Send::State::Queued;
}

bool readFile(const fs::path& path, std::string& out)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return true;
}

// "20261219-201500" for a time, as sendPicture names its folders.
std::string folderStamp(uint64_t ms)
{
    std::string iso = radio::utcStamp(ms);     // "2026-12-19T20:15:00Z"
    std::string out;
    for (char ch : iso)
    {
        if (ch >= '0' && ch <= '9') out += ch;
        if (out.size() == 8 && ch == 'T') out += '-';
    }
    return out;
}

// And back: the time a folder named so was made, or false.
bool stampTime(const std::string& name, uint64_t& ms)
{
    if (name.size() < 15 || name[8] != '-') return false;
    for (size_t i = 0; i < 15; i++)
        if (i != 8 && !std::isdigit((unsigned char)name[i])) return false;
    std::string iso = name.substr(0, 4) + "-" + name.substr(4, 2) + "-" + name.substr(6, 2) + "T" + name.substr(9, 2)
                      + ":" + name.substr(11, 2) + ":" + name.substr(13, 2) + "Z";
    return radio::parseUtcStamp(iso, ms);
}

} // namespace

std::string sendFileName(const std::string& name, Send::Codec codec)
{
    std::string plain;
    for (char ch : name)
    {
        bool keep = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '-'
                    || ch == '_';
        if (keep)
            plain += ch;
        else if (!plain.empty() && plain.back() != '-')
            plain += '-';
        if (plain.size() >= 40) break;
    }
    while (!plain.empty() && plain.back() == '-') plain.pop_back();
    if (plain.empty()) plain = "picture";
    return plain + (codec == Send::Codec::CoolChic ? ".rcc" : ".j2k");
}

std::string sendJson(const Send& send)
{
    json::Value v = json::Value::object();
    v.set("name", json::Value::of(send.name));
    v.set("file", json::Value::of(send.file));
    v.set("codec", json::Value::of(codecWord(send.codec)));
    v.set("side", json::Value::of(send.side));
    v.set("seconds", json::Value::of(send.seconds));
    v.set("mode", json::Value::of(send.mode));
    v.set("gear", json::Value::of(send.gear));
    v.set("budget", json::Value::of(send.budget));
    v.set("text", json::Value::of(send.text));
    if (!send.layout.empty()) v.set("layout", overlay::toJson(send.layout));
    if (!send.crop.whole())
    {
        json::Value crop = json::Value::array();
        for (double n : {send.crop.x, send.crop.y, send.crop.width, send.crop.height}) crop.push(json::Value::of(n));
        v.set("crop", std::move(crop));
    }
    v.set("caption", json::Value::of(send.caption));
    v.set("source", json::Value::of(send.source));
    v.set("state", json::Value::of(stateWord(send.state)));
    if (!send.error.empty()) v.set("error", json::Value::of(send.error));
    v.set("created", json::Value::of(radio::utcStamp(send.createdMs)));
    if (send.madeMs != 0) v.set("made", json::Value::of(radio::utcStamp(send.madeMs)));
    v.set("make_seconds", json::Value::of(send.makeSeconds));
    v.set("bytes", json::Value::of(send.bytes));
    v.set("width", json::Value::of(send.width));
    v.set("height", json::Value::of(send.height));
    return json::write(v) + "\n";
}

bool parseSendJson(const std::string& text, Send& out)
{
    json::Value v;
    if (!json::parse(text, v, nullptr) || !v.isObject()) return false;
    Send s;
    auto str = [&](const char* key, std::string& to) {
        if (const std::string* got = v.stringAt(key)) to = *got;
    };
    auto num = [&](const char* key) { return v.numberAt(key).value_or(0.0); };
    str("name", s.name);
    str("file", s.file);
    std::string codec, state, created, made;
    str("codec", codec);
    s.codec = codec == "coolchic" ? Send::Codec::CoolChic : Send::Codec::Jpeg2000;
    s.side = (int)num("side");
    s.seconds = (int)num("seconds");
    str("mode", s.mode);
    str("gear", s.gear);
    s.budget = (uint64_t)std::max(0.0, num("budget"));
    str("text", s.text);
    if (const json::Value* layout = v.objectAt("layout")) overlay::fromJson(*layout, s.layout, nullptr);
    if (const json::Value* crop = v.arrayAt("crop"))
    {
        const std::vector<json::Value>& n = crop->items;
        if (n.size() == 4 && std::all_of(n.begin(), n.end(), [](const json::Value& one) { return one.isNumber(); })
            && n[2].number > 0.0 && n[3].number > 0.0)
            s.crop = Part{n[0].number, n[1].number, n[2].number, n[3].number};
    }
    str("caption", s.caption);
    str("source", s.source);
    str("state", state);
    s.state = stateOf(state);
    str("error", s.error);
    str("created", created);
    str("made", made);
    radio::parseUtcStamp(created, s.createdMs);
    radio::parseUtcStamp(made, s.madeMs);
    s.makeSeconds = std::max(0.0, num("make_seconds"));
    s.bytes = (uint64_t)std::max(0.0, num("bytes"));
    s.width = (int)num("width");
    s.height = (int)num("height");
    if (s.name.empty() && s.file.empty()) return false;
    // A Send said ready with no stream named can't be sent.
    if (s.file.empty()) s.file = sendFileName(s.name, s.codec);
    out = std::move(s);
    return true;
}

SendStore::SendStore(std::string root)
    : root_(std::move(root))
{
}

std::string SendStore::folder(const std::string& id) const
{
    return files::utf8FromPath(files::pathFromUtf8(root_) / files::pathFromUtf8(id));
}

std::string SendStore::path(const std::string& id, const std::string& name) const
{
    return files::utf8FromPath(files::pathFromUtf8(root_) / files::pathFromUtf8(id) / files::pathFromUtf8(name));
}

std::vector<Send> SendStore::list() const
{
    std::vector<Send> out;
    std::error_code ec;
    fs::path root = files::pathFromUtf8(root_);
    if (!fs::is_directory(root, ec)) return out;
    for (const fs::directory_entry& entry : fs::directory_iterator(root, ec))
    {
        if (!entry.is_directory(ec)) continue;
        std::string text;
        if (!readFile(entry.path() / SEND_INFO, text)) continue;
        Send s;
        if (!parseSendJson(text, s)) continue;
        s.id = files::utf8FromPath(entry.path().filename());
        out.push_back(std::move(s));
    }
    std::sort(out.begin(), out.end(), [](const Send& a, const Send& b) {
        return a.createdMs != b.createdMs ? a.createdMs < b.createdMs : a.id < b.id;
    });
    return out;
}

bool SendStore::load(const std::string& id, Send& out) const
{
    std::string text;
    if (id.empty() || !readFile(files::pathFromUtf8(path(id, SEND_INFO)), text)) return false;
    if (!parseSendJson(text, out)) return false;
    out.id = id;
    return true;
}

bool SendStore::create(Send& send, std::string& error)
{
    std::error_code ec;
    fs::path root = files::pathFromUtf8(root_);
    fs::create_directories(root, ec);
    std::string stamp = folderStamp(send.createdMs);
    for (int n = 1; n < 1000; n++)
    {
        std::string id = n == 1 ? stamp : stamp + "-" + std::to_string(n);
        fs::path dir = root / files::pathFromUtf8(id);
        if (fs::exists(dir, ec)) continue;
        if (!fs::create_directory(dir, ec))
        {
            error = "can't make " + files::utf8FromPath(dir) + ": " + ec.message();
            return false;
        }
        send.id = id;
        return save(send, error);
    }
    error = "too many Sends made in one second";
    return false;
}

bool SendStore::save(const Send& send, std::string& error) const
{
    if (send.id.empty())
    {
        error = "a Send with no folder";
        return false;
    }
    fs::path file = files::pathFromUtf8(path(send.id, SEND_INFO));
    fs::path part = file;
    part += ".part";
    {
        std::ofstream out(part, std::ios::binary | std::ios::trunc);
        out << sendJson(send);
        if (!out)
        {
            error = "can't write " + files::utf8FromPath(part);
            return false;
        }
    }
    std::error_code ec;
    fs::rename(part, file, ec);
    if (ec)
    {
        error = "can't write " + files::utf8FromPath(file) + ": " + ec.message();
        return false;
    }
    return true;
}

bool SendStore::remove(const std::string& id)
{
    if (id.empty() || id.find('/') != std::string::npos || id.find('\\') != std::string::npos || id == ".."
        || id == ".")
        return false;
    std::error_code ec;
    fs::remove_all(files::pathFromUtf8(folder(id)), ec);
    return !ec;
}

int SendStore::requeueUnfinished()
{
    int moved = 0;
    for (Send s : list())
    {
        if (s.state != Send::State::Making) continue;
        s.state = Send::State::Queued;
        std::string error;
        if (save(s, error)) moved++;
    }
    return moved;
}

const std::vector<std::string>& captionFieldNames()
{
    static const std::vector<std::string> names = {"{theircall}", "{mycall}", "{grid}", "{snr}",
                                                   "{utc}",       "{band}",   "{date}"};
    return names;
}

std::string fillCaption(const std::string& caption, const CaptionFields& fields)
{
    const std::pair<const char*, const std::string*> values[] = {
        {"theircall", &fields.theircall}, {"mycall", &fields.mycall}, {"grid", &fields.grid},
        {"snr", &fields.snr},             {"utc", &fields.utc},       {"band", &fields.band},
        {"date", &fields.date}};
    std::string filled;
    for (size_t i = 0; i < caption.size();)
    {
        if (caption[i] == '{')
        {
            size_t close = caption.find('}', i + 1);
            if (close != std::string::npos)
            {
                std::string key = lower(caption.substr(i + 1, close - i - 1));
                const std::string* value = nullptr;
                for (const auto& v : values)
                    if (key == v.first) value = v.second;
                if (value != nullptr)
                {
                    filled += *value;
                    i = close + 1;
                    // No S/N: its unit goes with it ("{snr} dB").
                    if (key == "snr" && value->empty())
                    {
                        size_t at = i;
                        while (at < caption.size() && caption[at] == ' ') at++;
                        if (at + 1 < caption.size() && lower(caption.substr(at, 2)) == "db"
                            && (at + 2 == caption.size() || !std::isalnum((unsigned char)caption[at + 2])))
                            i = at + 2;
                    }
                    continue;
                }
            }
        }
        filled += caption[i++];
    }
    // Tidied: an empty field leaves no doubled space, none at either end,
    // none before a mark.
    std::string out;
    for (char ch : filled)
    {
        if (ch == ' ' || ch == '\t')
        {
            if (!out.empty() && out.back() != ' ') out += ' ';
            continue;
        }
        if ((ch == ',' || ch == '.' || ch == '!' || ch == '?' || ch == ';' || ch == ':') && !out.empty()
            && out.back() == ' ')
            out.pop_back();
        // A mark left with nothing before it ("{theircall}, hi") goes too.
        if ((ch == ',' || ch == ';' || ch == ':') && out.empty()) continue;
        out += ch;
    }
    while (!out.empty() && (out.back() == ' ' || out.back() == ',' || out.back() == ';' || out.back() == ':'))
        out.pop_back();
    return out;
}

std::vector<SentPicture> sentPictures(const std::string& root, size_t most)
{
    std::vector<SentPicture> out;
    std::error_code ec;
    fs::path dir = files::pathFromUtf8(root);
    if (!fs::is_directory(dir, ec)) return out;
    for (const fs::directory_entry& folder : fs::directory_iterator(dir, ec))
    {
        if (!folder.is_directory(ec)) continue;
        uint64_t stamped = 0;
        const bool named = stampTime(files::utf8FromPath(folder.path().filename()), stamped);
        std::error_code inner;
        for (const fs::directory_entry& file : fs::directory_iterator(folder.path(), inner))
        {
            if (!file.is_regular_file(inner)) continue;
            std::string ext = lower(files::utf8FromPath(file.path().extension()));
            if (ext != ".j2k" && ext != ".rcc") continue;
            SentPicture p;
            p.path = files::utf8FromPath(file.path());
            p.name = files::utf8FromPath(file.path().filename());
            p.bytes = (uint64_t)file.file_size(inner);
            if (named)
                p.sentMs = stamped;
            else
            {
                auto when = file.last_write_time(inner);
                auto since = std::chrono::duration_cast<std::chrono::milliseconds>(
                    when - fs::file_time_type::clock::now() + std::chrono::system_clock::now().time_since_epoch());
                p.sentMs = since.count() > 0 ? (uint64_t)since.count() : 0;
            }
            out.push_back(std::move(p));
        }
    }
    std::sort(out.begin(), out.end(), [](const SentPicture& a, const SentPicture& b) {
        return a.sentMs != b.sentMs ? a.sentMs > b.sentMs : a.path > b.path;
    });
    if (out.size() > most) out.resize(most);
    return out;
}

} // namespace picture
} // namespace ragtime
