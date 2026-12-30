#pragma once
#include "Runtime.hpp"
#include <map>
#include <string>
#include <vector>

namespace rt {
namespace gameFiles {
// The two supported GDFX images have a partition starting at byte zero.
// Sizes and SHA-256 values from the pinned disc-manifest.json (ce5c35b).
struct Record { off_t pos; uint32_t bytes; bool directory; };
using Table = std::map<std::string, Record>;
using Byte = unsigned char;
constexpr off_t sector = 2048;

inline uint32_t le(const Byte *p, unsigned n = 4) {
    uint32_t v = 0;
    for (unsigned i = 0; i < n; ++i) v |= uint32_t(p[i]) << (8*i);
    return v;
}

struct Image {
    int fd;
    off_t size;
    bool fits(Record r) const {
        return r.pos >= 33*sector && r.pos <= size && r.bytes <= size-r.pos;
    }
    bool readAt(off_t pos, Byte *p, size_t n) const {
        if (pos < 0 || pos > size || n > size_t(size-pos)) return false;
        while (n) {
            ssize_t got = pread(fd, p, n, pos);
            if (got < 0 && errno == EINTR) continue;
            if (got <= 0) return false;
            p += got; pos += got; n -= got;
        }
        return true;
    }
    bool table(Record r, Table &out) const {
        if (!fits(r) || !r.directory || r.bytes < 15 || r.bytes > 256*1024) return false;
        std::vector<Byte> data(r.bytes), used(r.bytes);
        if (!readAt(r.pos, data.data(), r.bytes)) return false;
        std::vector<size_t> todo{0};
        while (!todo.empty()) {
            size_t i = todo.back();
            todo.pop_back();
            if (i+14 > data.size()) return false;
            auto p = data.data()+i;
            size_t end = i+14+p[13];
            if (!p[13] || end > data.size() || i/sector != (end-1)/sector) return false;
            for (size_t j=i; j<end; ++j) if (used[j]++) return false; // overlap or cycle
            std::string name;
            for (size_t j=i+14; j<end; ++j) {
                Byte c = data[j];
                if (c < 32 || c > 126 || c == '/' || c == '\\') return false;
                name += char(c >= 'A' && c <= 'Z' ? c+32 : c);
            }
            Record item{sector*le(p+4), le(p+8), bool(p[12]&16)};
            if ((item.bytes && !fits(item)) || !out.emplace(name,item).second) return false;
            for (auto child : {le(p,2), le(p+2,2)}) if (child) todo.push_back(child*4);
        }
        return true;
    }
    bool executable(Record r, uint32_t bytes, const char *hex) const {
        if (r.directory || r.bytes != bytes || !fits(r)) return false;
        CC_SHA256_CTX ctx;
        CC_SHA256_Init(&ctx);
        Byte buf[65536], digest[CC_SHA256_DIGEST_LENGTH];
        while (r.bytes) {
            uint32_t n = r.bytes < sizeof(buf) ? r.bytes : sizeof(buf);
            if (!readAt(r.pos, buf, n)) return false;
            CC_SHA256_Update(&ctx, buf, n);
            r.bytes -= n; r.pos += n;
        }
        CC_SHA256_Final(digest,&ctx);
        constexpr char digits[] = "0123456789abcdef";
        for (Byte b : digest)
            if (*hex++ != digits[b>>4] || *hex++ != digits[b&15]) return false;
        return true;
    }
    bool matches(bool install) const {
        Byte h[28];
        Table root;
        if (!readAt(32*sector,h,sizeof(h)) || memcmp(h,"MICROSOFT*XBOX*MEDIA",20) ||
            !table({sector*le(h+20),le(h+24),true},root)) return false;
        if (!install)
            return executable(root["default.xex"],2007040,"ac67de22a17b94926b66cd15980db2d7ef9724a9c079bac3f3a305ec94539b73") &&
                   executable(root["game.xex"],13598720,"1df9ed10a49f723e577ee3277a49f71fe6ab985c62e9d40c0618f921561a04aa");
        Table first, worlds, city, second;
        if (!executable(root["default.xex"],2007040,"14b8a303ec03d015de9a7fbead392bf32fd51525ad8238671329258e76e4f361") ||
            !table(root["installation1"],first) || !table(first["worlds"],worlds) ||
            !table(worlds["windy_city"],city) || !table(root["installation2"],second)) return false;
        auto file = [](Record r,uint32_t bytes){ return !r.directory && r.bytes == bytes; };
        if (!file(city["windy_city.dat"],3180144082u) || !file(city["windy_city.dup"],16002520) ||
            !file(city["windy_city.fat"],3138292) || !file(city["windy_city.fatt"],2854580)) return false;
        for (auto [language, bytes] : {std::pair{"english",21044986}, {"french",21007240},
                                        {"german",21011246},{"italian",21104130},{"spanish",20961850}}) {
            std::string stem = std::string("windy_city_")+language;
            if (!file(city[stem+".dat"],bytes) || !file(city[stem+".fat"],731252)) return false;
        }
        return file(second["common.dat"],127649253) && file(second["common.fat"],163781) &&
               file(second["shadersobj.dat"],23783620) && file(second["shadersobj.fat"],212) &&
               file(second["sound.dat"],1497915597) && file(second["sound.fat"],125796);
    }
};
} // namespace gameFiles

inline NSString *gameFilesError(NSString *media) {
    auto offline = LW(@"请在访达中为游戏文件选择“保留下载”，完成后重新检查。",
                      @"Choose Keep Downloaded for the game files in Finder, then recheck.");
    auto invalid = LW(@"请选择包含完整游戏文件的本机文件夹，不能使用链接。",
                      @"Choose a local folder with all game files, without links.");
    struct stat folder{};
    if (!media.length || lstat(media.fileSystemRepresentation,&folder) || !S_ISDIR(folder.st_mode)) return invalid;
    if (folder.st_flags & SF_DATALESS) return offline;
    int dir = detail::openDirectory(media);
    if (dir < 0) return invalid;
    struct CloseDir { int fd; ~CloseDir(){ close(fd); } } guard{dir};
    const char *names[] = {"Watch Dogs Disc 1.iso","Watch Dogs.iso"};
    struct stat before[2]{};
    for (int i=0; i<2; ++i) {
        auto &s = before[i];
        if (fstatat(dir,names[i],&s,AT_SYMLINK_NOFOLLOW))
            return [NSString stringWithFormat:LW(@"请将 %s 放在同一游戏文件夹。",@"Place %s in the same game folder."),names[i]];
        if (s.st_flags & SF_DATALESS) return offline;
        if (!S_ISREG(s.st_mode) || s.st_nlink != 1) return invalid;
    }
    if (NSString *error = mediaError(media)) return error;
    for (int i=0; i<2; ++i) {
        int fd = openat(dir,names[i],O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
        if (fd < 0) return invalid;
        CloseDir handle{fd};
        struct stat s{};
        if (fstat(fd,&s) || s.st_dev != before[i].st_dev || s.st_ino != before[i].st_ino ||
            s.st_size != before[i].st_size || s.st_nlink != 1) return invalid;
        if (s.st_flags & SF_DATALESS) return offline;
        if (!gameFiles::Image{fd,s.st_size}.matches(i==0))
            return [NSString stringWithFormat:LW(@"%s 内容不匹配，请检查游戏版本（0.0.0.6）。",
                      @"%s does not match game version 0.0.0.6."),names[i]];
    }
    return nil;
}
} // namespace rt
