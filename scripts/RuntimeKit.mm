// Assemble a local runtime from known files. No source game or user data is read.
// Use the same component digests as the launcher's preflight.
#include "Runtime.hpp"
#include <copyfile.h>
#include <sys/clonefile.h>
#include <cstdio>
#include <string>

namespace {
using rt::detail::Entry;
constexpr Entry resources[] = {
    {"Resources/Loopwire.icns", 1164585, "0d32ded083ae11535d6d111b04c3cbeb50a91b09c3ee1c887fbd6964aae0df11"},
    {"Resources/Licenses/ReXGlue.txt", 1659, "8e065be1da2ff9a16b1f063d4636d8b67e6a654bb90583ea4332e66ac421bb18"},
    {"Resources/Licenses/SDL3.txt", 884, "1c040b8271b37e5076359f8fd54240e371114112924d2df81ef87c7d6a1dfdfd"},
    {"Resources/Licenses/Tracy.txt", 1618, "16f7df4828bd89c880c17dd2f45e834b754b6d5e8c9a9ee886af1be4b89475ca"},
    {"Resources/Licenses/FFmpeg.md", 4376, "cb48bf09a11f5fb576cddb0431c8f5ed0a60157a9ec942adffc13907cbe083f2"},
    {"Resources/Licenses/FFmpeg-LGPL.txt", 26526, "b634ab5640e258563c536e658cad87080553df6f34f62269a21d554844e58bfe"},
    {"Resources/Licenses/libmspack-LGPL.txt", 26430, "a190dc9c8043755d90f8b0a75fa66b9e42d4af4c980bf5ddc633f0124db3cee7"},
    {"Resources/Licenses/Readme.txt", 873, "6f8f011973d39ab17e9db573ee016f194c6fc106629faff446e9d32b0e53bc24"}
};
static_assert(sizeof(rt::detail::files) / sizeof(Entry) == 18);

struct Descriptor {
    int fd;
    explicit Descriptor(int value) : fd(value) {}
    Descriptor(const Descriptor &) = delete;
    ~Descriptor(){ if (fd >= 0) close(fd); }
};

bool check(int fd, const Entry &pin) {
    struct stat s{};
    return fd >= 0 && !fstat(fd,&s) && S_ISREG(s.st_mode) && s.st_nlink == 1 &&
           !(s.st_flags & SF_DATALESS) && s.st_size == pin.size && pin.sha256 &&
           !lseek(fd,0,SEEK_SET) && rt::detail::digestMatches(fd,pin);
}

bool include(int src, int dst, const Entry &pin, const char *prefix, mode_t mode) {
    const std::string path = std::string(prefix) + pin.name;
    const int flags = O_NOFOLLOW_ANY | O_CLOEXEC | O_NONBLOCK;
    Descriptor in(openat(src,path.c_str(),O_RDONLY|flags));
    if (!check(in.fd,pin) || lseek(in.fd,0,SEEK_SET)) return false;
    // APFS can share the file's data blocks. Other filesystems get a data-only copy.
    if (fclonefileat(in.fd,dst,path.c_str(),CLONE_NOOWNERCOPY)) {
        if (errno != EXDEV && errno != ENOTSUP) return false;
        Descriptor out(openat(dst,path.c_str(),O_WRONLY|O_CREAT|O_EXCL|flags,0600));
        if (out.fd < 0 || fcopyfile(in.fd,out.fd,nullptr,COPYFILE_DATA)) return false;
    }
    Descriptor result(openat(dst,path.c_str(),O_RDONLY|flags));
    return check(result.fd,pin) && !fchmod(result.fd,mode);
}
}

int main(int argc,char **argv) {
    if (argc != 3) return 2;
    const int flags = O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW_ANY;
    Descriptor src(open(argv[1],flags)),dst(open(argv[2],flags));
    if (src.fd < 0 || dst.fd < 0) return 2;
    Descriptor helpers(openat(src.fd,"Helpers",flags));
    if (helpers.fd < 0 || !rt::detail::knownFilesOnly(helpers.fd)) {
        fprintf(stderr,"Expected a Helpers directory containing exactly the 18 supported components.\n");
        return 1;
    }
    for (auto path : {"Helpers","Resources","Resources/Licenses"}) {
        if (mkdirat(dst.fd,path,0755) || fchmodat(dst.fd,path,0755,0)) return 1;
    }
    for (const auto &pin : resources) {
        if (!include(src.fd,dst.fd,pin,"",0644)) {
            fprintf(stderr,"Missing or changed resource: %s\n",pin.name);
            return 1;
        }
    }
    for (const auto &pin : rt::detail::files) {
        if (!include(src.fd,dst.fd,pin,"Helpers/",0755)) {
            fprintf(stderr,"Cannot verify and bundle component: %s\n",pin.name);
            return 1;
        }
    }
    puts("Verified 18 components, application icon and seven notice files.");
}
