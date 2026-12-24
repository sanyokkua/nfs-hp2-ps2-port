// SPDX-License-Identifier: MIT
#include "disc.h"

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <filesystem>
#include <vector>

namespace disc {
namespace {

struct Entry {
    std::string name;
    File file;
    int handle;
};
std::vector<Entry> entries;                     // by sector
constexpr u32 FIRST_SECTOR = 1000;

u32 sectors(u32 bytes) { return bytes / SECTOR + (bytes % SECTOR != 0); }

// as the disc has it: \FOLDER\FILE.BIN
std::string plain(std::string name)
{
    if (const size_t device = name.find(':'); device != std::string::npos) name.erase(0, device + 1);
    name = name.substr(0, name.find(';'));
    for (char &c : name) c = c == '/' ? '\\' : (char)toupper((unsigned char)c);
    return name[0] == '\\' ? name : "\\" + name;
}

u32 read_entry(const Entry &e, u64 from, u64 bytes, void *to)
{
    if (from >= e.file.size) return 0;
    bytes = std::min<u64>(bytes, e.file.size - from);
    u64 got = 0;
    while (got < bytes) {
        const ssize_t n = pread(e.handle, (u8 *)to + got, bytes - got, (off_t)(from + got));
        if (n <= 0) break;
        got += (u64)n;
    }
    return (u32)got;
}

}   // namespace

bool open(const std::string &root, const std::string &folder)
{
    namespace fs = std::filesystem;
    std::error_code error;
    for (fs::recursive_directory_iterator i(fs::path(root) / folder, error), end; !error && i != end; i.increment(error)) {
        if (!i->is_regular_file(error)) continue;
        const int handle = ::open(i->path().c_str(), O_RDONLY | O_CLOEXEC);
        if (handle >= 0) entries.push_back({plain(i->path().lexically_relative(root).string()), {0, (u32)i->file_size(error)}, handle});
    }
    std::sort(entries.begin(), entries.end(), [](const Entry &a, const Entry &b) { return a.name < b.name; });
    u32 sector = FIRST_SECTOR;
    for (Entry &e : entries) {
        e.file.sector = sector;
        sector += sectors(e.file.size);
    }
    return !entries.empty();
}

bool find(const std::string &name, File &file)
{
    const std::string wanted = plain(name);
    const auto e = std::find_if(entries.begin(), entries.end(), [&](const Entry &x) { return x.name == wanted; });
    if (e != entries.end()) file = e->file;
    return e != entries.end();
}

bool read(u32 sector, u32 count, void *to)
{
    const u64 bytes = (u64)count * SECTOR;
    auto e = std::upper_bound(entries.begin(), entries.end(), sector, [](u32 s, const Entry &x) { return s < x.file.sector; });
    if (e == entries.begin() || (u64)sector + count > (u64)std::prev(e)->file.sector + sectors(std::prev(e)->file.size)) {
        fprintf(g_hle_log, "disc: %u sectors at %u are in no file\n", count, sector);
        memset(to, 0, bytes);
        return false;
    }
    --e;
    const u64 from = (u64)(sector - e->file.sector) * SECTOR;
    const u32 got = read_entry(*e, from, bytes, to);
    memset((u8 *)to + got, 0, bytes - got);     // the rest of a file's last sector
    return got == std::min<u64>(bytes, e->file.size - from);
}

u32 read(const File &file, u32 from, u32 bytes, void *to)
{
    const auto e = std::find_if(entries.begin(), entries.end(), [&](const Entry &x) { return x.file.sector == file.sector; });
    return e != entries.end() ? read_entry(*e, from, bytes, to) : 0;
}

}   // namespace disc
