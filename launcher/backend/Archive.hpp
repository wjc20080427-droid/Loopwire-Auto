#pragma once
// Read ordinary ZIP/ZIP64 archives containing a plain file tree. No extraction,
// helper processes or password callbacks. Darwin ships libarchive without headers.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <functional>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>
#if __has_include(<archive.h>) && __has_include(<archive_entry.h>)
#include <archive.h>
#include <archive_entry.h>
#else
extern "C" {
struct archive;
struct archive_entry;
struct archive *archive_read_new(void);
int archive_read_support_format_zip_seekable(struct archive *);
int archive_read_set_options(struct archive *, const char *);
int archive_read_open_fd(struct archive *, int, size_t);
int archive_read_next_header(struct archive *, struct archive_entry **);
ssize_t archive_read_data(struct archive *, void *, size_t);
int archive_read_data_skip(struct archive *);
int archive_read_close(struct archive *);
int archive_read_free(struct archive *);
int archive_read_has_encrypted_entries(struct archive *);
const char *archive_entry_pathname(struct archive_entry *);
const char *archive_entry_hardlink(struct archive_entry *);
const char *archive_entry_symlink(struct archive_entry *);
int archive_entry_is_encrypted(struct archive_entry *);
mode_t archive_entry_filetype(struct archive_entry *);
int archive_entry_size_is_set(struct archive_entry *);
int64_t archive_entry_size(struct archive_entry *);
}
#endif

namespace lwzip {
namespace detail {
using Byte = unsigned char;
constexpr uint64_t maxFile = 4ull << 30, maxArchive = 16ull << 30;
inline void require(bool ok, const char *reason) {
    if (!ok) throw std::runtime_error(reason);
}
struct Input {
    explicit Input(const std::string &path) {
        require(!path.empty() && path.front() == '/' && path.find('\0') == std::string::npos,
                "Invalid archive path");
        fd = open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW_ANY | O_NONBLOCK);
        require(fd >= 0, "Cannot open ZIP file");
    }
    ~Input() { close(fd); }
    Input(const Input &) = delete;
    Input &operator=(const Input &) = delete;
    int fd;
    void readAt(void *out, size_t bytes, uint64_t offset) const {
        auto p = static_cast<Byte *>(out);
        while (bytes) {
            auto n = pread(fd, p, bytes, static_cast<off_t>(offset));
            if (n < 0 && errno == EINTR) continue;
            require(n > 0, "Truncated ZIP file");
            offset += n;
            p += n;
            bytes -= n;
        }
    }
};
inline bool same(const struct stat &a, const struct stat &b) {
    return a.st_dev == b.st_dev && a.st_ino == b.st_ino && a.st_size == b.st_size &&
        a.st_mtimespec.tv_sec == b.st_mtimespec.tv_sec && a.st_mtimespec.tv_nsec == b.st_mtimespec.tv_nsec &&
        a.st_ctimespec.tv_sec == b.st_ctimespec.tv_sec && a.st_ctimespec.tv_nsec == b.st_ctimespec.tv_nsec;
}
inline unsigned u16(const Byte *p) { return unsigned(p[0]) | unsigned(p[1]) << 8; }
inline uint32_t u32(const Byte *p) { return u16(p) | uint32_t(u16(p+2)) << 16; }
inline uint64_t u64(const Byte *p) { return u32(p) | uint64_t(u32(p+4)) << 32; }

// Check names in both raw headers before libarchive can truncate them at NUL.
// The target game file trees use printable ASCII, including '$' and spaces.
inline std::string clean(std::string s) {
    std::replace(s.begin(), s.end(), '\\', '/');
    if (!s.empty() && s.back() == '/') s.pop_back();
    require(!s.empty() && s.size() <= 512, "Invalid ZIP path length");
    for (unsigned char ch : s)
        require(ch >= 32 && ch < 127 && ch != ':', "Invalid character in ZIP path");
    size_t start = 0;
    for (unsigned depth = 0;; ++depth) {
        auto sep = s.find('/', start);
        auto part = s.substr(start, sep-start);
        require(depth < 16 && !part.empty() && part != "." && part != ".." && part.size() <= 255,
                "Unsafe ZIP path");
        if (sep == std::string::npos) break;
        start = sep+1;
    }
    return s;
}
struct Member { std::string name; bool dir; uint64_t bytes; };
inline std::vector<Member> index(const Input &file, uint64_t length) {
    // Bound allocation before the seekable ZIP reader builds its own index.
    std::vector<Byte> tail(std::min<uint64_t>(length, 65535+22));
    file.readAt(tail.data(), tail.size(), length-tail.size());
    size_t pos = tail.size()-22;
    for (;; --pos) {
        if (u32(tail.data()+pos) == 0x06054b50 && pos+22+u16(tail.data()+pos+20) == tail.size()) break;
        require(pos != 0, "Missing ZIP directory");
    }
    const auto end = tail.data()+pos;
    require(!u16(end+4) && !u16(end+6) && u16(end+8)==u16(end+10), "Split ZIP not supported");
    uint64_t count=u16(end+10), size=u32(end+12), start=u32(end+16), limit=length-tail.size()+pos;
    if (limit >= 20) {
        Byte locator[20];
        file.readAt(locator, sizeof locator, limit-20);
        if (u32(locator)==0x07064b50) {
            const auto zpos = u64(locator+8);
            require(!u32(locator+4) && u32(locator+16)==1 && limit>=76 && zpos<=limit-76,
                    "Invalid ZIP64 locator");
            Byte z[56];
            file.readAt(z, sizeof z, zpos);
            require(u32(z)==0x06064b50 && u64(z+4)==limit-zpos-32 && !u32(z+16) &&
                    !u32(z+20) && u64(z+24)==u64(z+32), "Invalid ZIP64 directory");
            limit=zpos; count=u64(z+32); size=u64(z+40); start=u64(z+48);
        }
    }
    require(count>0 && count<=4096 && size<=8*1024*1024 && start<=limit && size==limit-start,
            "Invalid or oversized ZIP directory");
    std::vector<Byte> buf(size);
    file.readAt(buf.data(), buf.size(), start);
    std::map<uint64_t,Member> members;
    struct Path { std::string name; bool dir, explicitEntry; };
    std::map<std::string,Path> seen;
    size_t cursor=0;
    uint64_t total=0;
    bool hasFile=false;
    for (size_t i=0; i<count; ++i) {
        require(size-cursor>=46, "Truncated ZIP directory");
        auto p=buf.data()+cursor;
        const unsigned flags=u16(p+8), method=u16(p+10), nameLen=u16(p+28), extraLen=u16(p+30);
        require(u32(p)==0x02014b50 && !u16(p+34) && nameLen && nameLen<=513 &&
                46+nameLen+extraLen+u16(p+32)<=size-cursor, "Invalid ZIP entry");
        require(!(flags & (1|64|8192)) && method!=99, "Encrypted ZIP not supported");
        require(method==0 || method==8, "Unsupported ZIP compression");
        std::string raw(reinterpret_cast<const char*>(p+46),nameLen);
        std::string name=clean(raw);
        bool dir=raw.back()=='/' || raw.back()=='\\';
        unsigned attrs=u32(p+38), kind=(attrs>>16) & S_IFMT;
        require((kind==0 || kind==unsigned(dir ? S_IFDIR : S_IFREG)) && !(attrs & 8) &&
                (dir || !(attrs & 16)), "ZIP contains a link or special file");
        uint64_t bytes=u32(p+24), packed=u32(p+20), offset=u32(p+42);
        auto extra=p+46+nameLen, bound=extra+extraLen;
        while (extra<bound) {
            require(bound-extra>=4 && u16(extra+2)<=bound-extra-4, "Invalid ZIP attributes");
            const auto next=extra+4+u16(extra+2);
            if (u16(extra)==1) {
                auto z=extra+4;
                for (auto *value : {&bytes,&packed,&offset}) if (*value==0xffffffffull) {
                    require(next-z>=8, "Invalid ZIP64 entry");
                    *value=u64(z); z+=8;
                }
            }
            extra=next;
        }
        require(bytes<=maxFile && bytes<=maxArchive-total && (!dir || !bytes) &&
                offset<start && start-offset>=30+nameLen, "Invalid ZIP size");
        total+=bytes;
        hasFile |= !dir;
        std::string fold=name;
        for (char &c:fold) if (c>='A' && c<='Z') c+='a'-'A';
        for (size_t at=0;;) {
            const auto cut=fold.find('/',at);
            bool last=cut==std::string::npos;
            auto prefix=name.substr(0,cut);
            auto [where,added]=seen.emplace(fold.substr(0,cut), Path{prefix,!last||dir,last});
            auto &item=where->second;
            if (!added) {
                require(item.name==prefix && item.dir==(!last||dir) && !(last && item.explicitEntry),
                        "Duplicate or conflicting ZIP name");
                if (last) item.explicitEntry=true;
            }
            if (last) break;
            at=cut+1;
        }
        Byte local[30+513];
        file.readAt(local, 30+nameLen, offset);
        require(u32(local)==0x04034b50 && u16(local+6)==flags && u16(local+8)==method &&
                ((flags&8) || u32(local+14)==u32(p+16)) && u16(local+26)==nameLen &&
                !std::memcmp(local+30,raw.data(),nameLen), "Inconsistent ZIP headers");
        auto dataOffset=offset+30+nameLen+u16(local+28);
        require(dataOffset<=start && packed<=start-dataOffset && (method || bytes==packed),
                "Invalid ZIP payload");
        require(members.emplace(offset,Member{name,dir,bytes}).second,"Duplicate ZIP offset");
        cursor+=46+nameLen+extraLen+u16(p+32);
    }
    require(cursor==size && hasFile, "Invalid or empty ZIP");
    std::vector<Member> out;
    out.reserve(count);
    for (const auto &kv : members) out.push_back(kv.second);
    return out;
}
}  // namespace detail

inline void walk(const std::string &absoluteZipPath,
                 const std::function<void(const std::string &, bool, uint64_t)> &entry,
                 const std::function<void(const void *, size_t)> &data) {
    using detail::require;
    detail::Input file(absoluteZipPath);
    struct stat before{}, after{}, path{};
    require(fstat(file.fd,&before)==0 && S_ISREG(before.st_mode) && before.st_nlink==1 &&
            !(before.st_flags & SF_DATALESS) && before.st_size>=22 &&
            uint64_t(before.st_size)<=detail::maxArchive,"Invalid ZIP file or unavailable locally");
    auto expected=detail::index(file,before.st_size);
    std::unique_ptr<struct archive,decltype(&archive_read_free)> a(archive_read_new(),archive_read_free);
    require(a && !archive_read_support_format_zip_seekable(a.get()) &&
            !archive_read_set_options(a.get(),"zip:!mac-ext") &&
            !archive_read_open_fd(a.get(),file.fd,128*1024), "Cannot read ZIP");
    std::array<unsigned char,128*1024> buffer;
    size_t ordinal=0;
    for (;;) {
        struct archive_entry *item=nullptr;
        int status=archive_read_next_header(a.get(),&item);
        if (status==1) break; // ARCHIVE_EOF
        require(!status && item && ordinal<expected.size(), "Invalid ZIP entry header");
        const auto &m=expected[ordinal++];
        const auto name=archive_entry_pathname(item);
        require(name && detail::clean(name)==m.name && !archive_entry_is_encrypted(item) &&
                !archive_entry_symlink(item) && !archive_entry_hardlink(item) &&
                archive_entry_filetype(item)==(m.dir ? S_IFDIR : S_IFREG) &&
                archive_entry_size_is_set(item) && archive_entry_size(item)==int64_t(m.bytes),
                "ZIP entry mismatch or unsupported file");
        entry(m.name,m.dir,m.bytes);
        if (!data || m.dir) {
            require(!archive_read_data_skip(a.get()),"Cannot skip ZIP entry");
            continue;
        }
        uint64_t remaining=m.bytes;
        for (;;) {
            auto n=archive_read_data(a.get(),buffer.data(),buffer.size());
            require(n>=0 && uint64_t(n)<=remaining, "ZIP data or CRC error");
            if (!n) break;
            data(buffer.data(),size_t(n));
            remaining-=n;
        }
        require(!remaining,"Incomplete ZIP entry");
    }
    require(ordinal==expected.size() && !archive_read_has_encrypted_entries(a.get()) &&
            !archive_read_close(a.get()), "Incomplete or unsupported ZIP");
    require(!fstat(file.fd,&after) && !lstat(absoluteZipPath.c_str(),&path) &&
            detail::same(before,after) && detail::same(before,path), "ZIP changed while reading");
}
}  // namespace lwzip
