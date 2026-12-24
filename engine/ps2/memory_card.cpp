// SPDX-License-Identifier: MIT
// The library (libmc) starts each request at once and hands over its result when the game asks for it (sceMcSync).
#include "memory_card.h"

#include <fnmatch.h>
#include <sys/stat.h>

#include <algorithm>
#include <ctime>
#include <filesystem>
#include <vector>

#include "library.h"

namespace memory_card {
namespace {

#define NOTE(...) fprintf(g_hle_log, "memory card: " __VA_ARGS__)

enum Command { INFO = 1, OPEN = 2, CLOSE = 3, READ = 5, WRITE = 6, MAKE_DIRECTORY = 11, LIST = 13, DELETE = 15, FORMAT = 16, UNFORMAT = 17 };
enum Result : s32 { OK = 0, NOT_FORMATTED = -2, FULL = -3, NO_ENTRY = -4, DENIED = -5, TOO_MANY = -7, NO_CARD = -11 };
enum Mode : u32 { FOR_READING = 1, FOR_WRITING = 2, CREATE = 0x200 };
constexpr u32 CAPACITY = 8000;                  // KB
constexpr int MOST_OPEN = 3;

std::string in_folder;
Save save;
bool formatted = true;

std::string save_path() { return in_folder + "/" + save.file; }

// ---- names

enum class What { nothing, root, directory, save, other };      // other: the icons, which are taken and not kept

struct Name {
    What what;
    std::string last;
};
Name look_up(const std::string &path)
{
    std::vector<std::string> parts;
    for (size_t from = 0; from <= path.size();) {
        const size_t to = std::min(path.find('/', from), path.size());
        const std::string part = path.substr(from, to - from);
        from = to + 1;
        if (part.size() > 31) return {What::nothing, part};
        if (part == ".." && !parts.empty()) parts.pop_back();
        else if (!part.empty() && part != "." && part != "..") parts.push_back(part);
    }
    if (parts.empty()) return {What::root, ""};
    if (parts[0] != save.directory || parts.size() > 2) return {What::nothing, parts.back()};
    if (parts.size() == 1) return {What::directory, parts[0]};
    return {parts[1] == save.name ? What::save : What::other, parts[1]};
}

// ---- files
// A file that is written is kept in memory until it is closed and then takes the old one's place, so a save is never left half written.

struct Handle {
    bool used = false, writes = false, kept = false;
    std::vector<u8> bytes;
    size_t at = 0;
    bool directory = false;
};
Handle handles[MOST_OPEN];
Handle *handle(u32 n) { return n < MOST_OPEN && handles[n].used ? &handles[n] : nullptr; }

bool read_save(std::vector<u8> &bytes)
{
    FILE *f = fopen(save_path().c_str(), "rb");
    if (!f) return false;
    u8 part[4096];
    bytes.clear();
    while (const size_t n = fread(part, 1, sizeof part, f)) bytes.insert(bytes.end(), part, part + n);
    fclose(f);
    return true;
}

bool write_save(const std::vector<u8> &bytes)
{
    const std::string part = save_path() + ".part";
    FILE *f = fopen(part.c_str(), "wb");
    if (!f) return false;
    bool ok = fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
    ok &= fclose(f) == 0;
    ok = ok && rename(part.c_str(), save_path().c_str()) == 0;
    if (!ok) remove(part.c_str());
    return ok;
}

u32 kilobytes(size_t bytes) { return (u32)((bytes + 1023) / 1024); }

s32 open(const std::string &path, u32 mode)
{
    const Name name = look_up(path);
    const bool writes = mode & FOR_WRITING;
    Handle file{true, writes, name.what == What::save, {}, 0};
    if (name.what == What::save) {
        if (!read_save(file.bytes) && !(mode & CREATE && write_save({}))) return NO_ENTRY;
    } else if (name.what == What::directory) {  // opened only to see that it is there
        if (writes) return DENIED;
        file.directory = true;
    } else if (name.what != What::other || !writes) {
        return NO_ENTRY;
    }
    for (int n = 0; n < MOST_OPEN; n++)
        if (!handles[n].used) {
            handles[n] = std::move(file);
            return n;
        }
    return TOO_MANY;
}

s32 close(u32 n)
{
    Handle *h = handle(n);
    if (!h) return NO_ENTRY;
    const bool ok = !h->writes || !h->kept || write_save(h->bytes);
    if (!ok) NOTE("%s could not be written\n", save_path().c_str());
    *h = {};
    return ok ? OK : DENIED;
}

s32 read(u32 n, u32 to, u32 size)
{
    Handle *h = handle(n);
    if (!h) return NO_ENTRY;
    if (h->directory) return DENIED;
    size = (u32)std::min<size_t>(size, h->bytes.size() - h->at);
    copy_to_guest(to, h->bytes.data() + h->at, size);
    h->at += size;
    return (s32)size;
}

s32 write(u32 n, u32 from, u32 size)
{
    Handle *h = handle(n);
    if (!h) return NO_ENTRY;
    if (!h->writes) return DENIED;
    if (kilobytes(h->at + size) > CAPACITY) return FULL;
    if (h->bytes.size() < h->at + size) h->bytes.resize(h->at + size);
    copy_from_guest(h->bytes.data() + h->at, from, size);
    h->at += size;
    return (s32)size;
}

// ---- the listing

struct Entry {
    std::string name;
    bool directory;
    u32 size;
    time_t changed;
};
std::vector<Entry> listing;                     // what is left of it for the next call

void put(u32 a, const Entry &e)
{
    u8 raw[64] = {};
    const time_t in_japan = e.changed + 9 * 3600;
    struct tm t;
    gmtime_r(&in_japan, &t);
    const u16 year = (u16)(t.tm_year + 1900), attributes = e.directory ? 0x8427 : 0x8497;
    for (u8 *when : {raw, raw + 8}) {
        const u8 fields[] = {0, (u8)t.tm_sec, (u8)t.tm_min, (u8)t.tm_hour, (u8)t.tm_mday, (u8)(t.tm_mon + 1), (u8)year, (u8)(year >> 8)};
        memcpy(when, fields, sizeof fields);
    }
    memcpy(raw + 16, &e.size, 4);
    memcpy(raw + 20, &attributes, 2);
    memcpy(raw + 32, e.name.data(), std::min<size_t>(e.name.size(), 31));
    copy_to_guest(a, raw, sizeof raw);
}

s32 list(const std::string &path, bool goes_on, u32 most, u32 table)
{
    if (!goes_on) {
        listing.clear();
        struct stat file;
        const bool saved = stat(save_path().c_str(), &file) == 0;
        const time_t when = saved ? file.st_mtime : time(nullptr);
        const size_t slash = path.find_last_of('/');
        const Name parent = look_up(slash == std::string::npos ? "" : path.substr(0, slash));
        const std::string pattern = slash == std::string::npos ? path : path.substr(slash + 1);
        std::vector<Entry> all;
        if (parent.what == What::root) all = {{save.directory, true, saved ? 3u : 2u, when}};
        else if (parent.what == What::directory) all = {{".", true, saved ? 3u : 2u, when}, {"..", true, 0, when}};
        else return NO_ENTRY;
        if (parent.what == What::directory && saved) all.push_back({save.name, false, (u32)file.st_size, when});
        for (const Entry &e : all)
            if (pattern.empty() || fnmatch(pattern.c_str(), e.name.c_str(), 0) == 0) listing.push_back(e);
    }
    const u32 count = std::min<u32>(most, (u32)listing.size());
    for (u32 i = 0; i < count; i++) put(table + 64 * i, listing[i]);
    listing.erase(listing.begin(), listing.begin() + count);
    return (s32)count;
}

s32 empty_card(bool becomes_formatted)
{
    for (Handle &h : handles) h = {};
    remove(save_path().c_str());
    formatted = becomes_formatted;
    return OK;
}

// ---- requests

struct Request {
    Command command;
    s32 result;
    bool waits, asked;
} request;

void begin(Ctx &c, Command command, s32 result)
{
    request = {command, result, true, false};
    answer(c, 0);
}

s32 state_of(u32 port) { return port || in_folder.empty() ? NO_CARD : formatted ? OK : NOT_FORMATTED; }

template <class Do> void on_card(Ctx &c, Command command, Do what)
{
    const s32 state = state_of(argument(c, 0));
    begin(c, command, state == OK ? what() : state);
}

}   // namespace

void insert(const std::string &folder, const Save &s)
{
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    in_folder = folder;
    save = s;
    NOTE("%s%s\n", folder.c_str(), error ? " cannot be made" : "");
}

const std::string &folder() { return in_folder; }

}   // namespace memory_card

using namespace memory_card;

ANSWERS(sceMcInit, 0)

void HLE_sceMcGetInfo(Ctx &c)                   // (port, slot, type*, free*, formatted*)
{
    const s32 state = state_of(argument(c, 0));
    if (state != NO_CARD) {
        struct stat file;
        const u32 used = stat(save_path().c_str(), &file) == 0 ? kilobytes((size_t)file.st_size) : 0;
        const u32 values[3] = {2, formatted ? CAPACITY - std::min(used, CAPACITY) : 0, formatted};
        for (int i = 0; i < 3; i++)
            if (const u32 to = argument(c, 2 + i)) SW(to, values[i]);
    }
    begin(c, INFO, state);
}

void HLE_sceMcOpen(Ctx &c)                      // (port, slot, name, mode)
{
    on_card(c, OPEN, [&] {
        const std::string name = guest_text(argument(c, 2));
        const s32 n = open(name, argument(c, 3));
        NOTE("open %s, mode %x: %d\n", name.c_str(), argument(c, 3), n);
        return n;
    });
}
void HLE_sceMcClose(Ctx &c) { begin(c, CLOSE, close(argument(c, 0))); }
void HLE_sceMcRead(Ctx &c) { begin(c, READ, read(argument(c, 0), argument(c, 1), argument(c, 2))); }
void HLE_sceMcWrite(Ctx &c) { begin(c, WRITE, write(argument(c, 0), argument(c, 1), argument(c, 2))); }

void HLE_sceMcMkdir(Ctx &c)                     // the one there is is there
{
    on_card(c, MAKE_DIRECTORY, [] { return NO_ENTRY; });
}
void HLE_sceMcGetDir(Ctx &c)                    // (port, slot, pattern, goes on, most, table)
{
    on_card(c, LIST, [&] { return list(guest_text(argument(c, 2)), argument(c, 3), argument(c, 4), argument(c, 5)); });
}
void HLE_sceMcDelete(Ctx &c)                    // (port, slot, name)
{
    on_card(c, DELETE, [&] {
        const What what = look_up(guest_text(argument(c, 2))).what;
        if (what == What::directory) return std::filesystem::exists(save_path()) ? (s32)-6 : (s32)OK;
        return what == What::save && remove(save_path().c_str()) == 0 ? (s32)OK : (s32)NO_ENTRY;
    });
}
void HLE_sceMcFormat(Ctx &c) { begin(c, FORMAT, state_of(argument(c, 0)) == NO_CARD ? (s32)NO_CARD : empty_card(true)); }
void HLE_sceMcUnformat(Ctx &c) { begin(c, UNFORMAT, state_of(argument(c, 0)) == NO_CARD ? (s32)NO_CARD : empty_card(false)); }

void HLE_sceMcSync(Ctx &c)                      // (1: do not wait, command*, result*)
{
    if (!request.waits) return answer(c, -1);
    if (argument(c, 0) == 1 && !std::exchange(request.asked, true)) return answer(c, 0);     // a card is never done at once
    request.waits = false;
    if (const u32 to = argument(c, 1)) SW(to, request.command);
    if (const u32 to = argument(c, 2)) SW(to, (u32)request.result);
    answer(c, 1);
}
