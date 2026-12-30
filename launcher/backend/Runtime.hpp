#pragma once
#include "../Language.hpp"

#import <Foundation/Foundation.h>
#include <CommonCrypto/CommonDigest.h>
#include "Driver.hpp"
#include <cerrno>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace rt {
inline constexpr int defaultBrightness=2;
namespace detail {

// Exact signed files of the tested 1.0 build. No executable contents are embedded.
struct Entry {
    const char *name;
    off_t size;
    const char *sha256;
};

inline constexpr Entry files[] = {
    {"libSDL3.0.dylib", 2352768, "98fd42aff54e1efd1c0e57554dfa873c148eea50fc83a2e784083da08afef05e"},
    {"libTracyClient.dylib", 318984, "6373aab76d931b82da21a30379c0679185479312451394d2483bca51476b83d7"},
    {"librexapp.dylib", 256624, "63706b86a8cb1f0514919586924f559382eb81048a4ce09c575ced3cd839d7d3"},
    {"librexapu-sdl3.dylib", 161752, "98540346353892bef92046b2f59a643a399a8c2fb8309bea6d83bd9b5e3ea5da"},
    {"librexapu.dylib", 89632, "be6795d507efc9f50f481b3f255684c0cd8ef8ddf48ed0b873f40cd3d843c8b9"},
    {"librexbase.dylib", 2135552, "3c775dd1e1175bfff89f2967e2de8c585cdeb42c0e94b9672698caec22da6c4d"},
    {"librexfilesystem.dylib", 435208, "29b6c8bf2724a664073c125a661b72e465e93095ef959a8db6df9daa974d43bf"},
    {"librexgpu-xenos-metal.dylib", profileRC::driverBytes, profileRC::driverHash},
    {"librexgpu.dylib", 178064, "8403172184542b6492b1d576b812d1d3778ed7a800dcac86f9059df0e6a98cba"},
    {"librexhid-sdl3.dylib", 108816, "29fd6fd79ac41bc8bff132e26d851b087e9f18609fedccc8526f417b979e6768"},
    {"librexhid.dylib", 267520, "beda6f52f2add13edee148288dc9c2070c431788caeaa899db58f8bb877751fb"},
    {"librexkernel.dylib", 2569424, "74f3a53cb689492e9df2d87725337ba7e80e0ec10e9d324745d76cbb179a0e6e"},
    {"librexppc.dylib", 172560, "f1adb8a5b05177ec0344b284980492924b98c388fc4328430b7560bfc8c591ea"},
    {"librexui-sdl3.dylib", 196400, "acda5306e1007d06c989289936aaf13ecc1917123519dc3d0c2ce7d5e5d8a795"},
    {"librexui.dylib", profileRC::uiBytes, profileRC::uiHash},
    {"librexxam.dylib", 929040, "b076f2549f717e5df4892e7f79a1899f0a0d6415ff276a580d072f29d3e333b3"},
    {"librexxbdm.dylib", 229920, "5c17abb8205223b032b784d5fa0f46e1a5a1481ac1d0391970ec393976a708e4"},
    {"watchdogs", profileRC::hostBytes, profileRC::hostHash},
};

inline int openDirectory(NSString *path) {
    if (![path hasPrefix:@"/"]) return -1;
    return open(path.fileSystemRepresentation, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW_ANY);
}

inline bool knownFilesOnly(int dir) {
    int copy = dup(dir);
    if (copy < 0) return false;
    DIR *stream = fdopendir(copy);
    if (!stream) {
        close(copy);
        return false;
    }
    bool ok = true;
    size_t count = 0;
    while (ok) {
        errno = 0;
        auto *item = readdir(stream);
        if (!item) {
            ok = errno == 0;
            break;
        }
        const char *name = item->d_name;
        if (!std::strcmp(name, ".") || !std::strcmp(name, "..")) continue;
        ok = false;
        for (const auto &entry : files) {
            if (!std::strcmp(name, entry.name)) {
                ok = true;
                ++count;
                break;
            }
        }
    }
    closedir(stream);
    return ok && count == sizeof(files) / sizeof(files[0]);
}

inline bool digestMatches(int fd, const Entry &entry) {
    CC_SHA256_CTX ctx;
    if (!CC_SHA256_Init(&ctx)) return false;
    unsigned char block[65536];
    off_t count = 0;
    for (;;) {
        ssize_t n = read(fd, block, sizeof(block));
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) return false;
        if (!n) break;
        count += n;
        if (count > entry.size || !CC_SHA256_Update(&ctx, block, static_cast<CC_LONG>(n)))
            return false;
    }
    unsigned char digest[CC_SHA256_DIGEST_LENGTH];
    if (count != entry.size || !CC_SHA256_Final(digest, &ctx)) return false;
    constexpr char hex[] = "0123456789abcdef";
    for (size_t i = 0; i < sizeof(digest); ++i) {
        if (entry.sha256[i * 2] != hex[digest[i] >> 4] ||
            entry.sha256[i * 2 + 1] != hex[digest[i] & 15]) return false;
    }
    return true;
}

inline bool verify(int dir, const Entry &entry) {
    // Validate the same descriptor used for hashing. Do not block on a FIFO.
    int fd = openat(dir, entry.name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return false;
    struct stat st{};
    bool ok = fstat(fd, &st) == 0 && !(st.st_flags & SF_DATALESS) && S_ISREG(st.st_mode) && st.st_size == entry.size;
    if (ok && entry.sha256) ok = st.st_nlink == 1 && digestMatches(fd, entry);
    close(fd);
    return ok;
}

} // namespace detail

inline NSString *runtimeError(NSString *bin) {
    int dir = detail::openDirectory(bin);
    if (dir < 0) return LW(@"请选择可读取的 1.0 程序目录，不能使用符号链接。", @"Select a readable 1.0 program folder without symbolic links.");
    NSString *error = nil;
    if (!detail::knownFilesOnly(dir)) {
        error = LW(@"1.0 程序目录应只含 watchdogs 和配套的 17 个动态库。", @"The 1.0 program folder must contain only watchdogs and its 17 libraries.");
    } else if (faccessat(dir, "watchdogs", X_OK, AT_SYMLINK_NOFOLLOW) != 0) {
        error = LW(@"watchdogs 没有执行权限。", @"The watchdogs executable lacks permission to run.");
    } else {
        for (const auto &entry : detail::files) {
            if (!detail::verify(dir, entry)) {
                error = [NSString stringWithFormat:LW(@"1.0 文件 %s 未通过校验。", @"The 1.0 file %s failed verification."), entry.name];
                break;
            }
        }
    }
    close(dir);
    return error;
}

inline NSString *mediaError(NSString *media) {
    int dir = detail::openDirectory(media);
    if (dir < 0) return LW(@"请选择可读取的游戏文件或所在文件夹。", @"Select readable game files or their folder.");
    // Check names, readability and lengths only. Do not read or copy disc data.
    constexpr detail::Entry discs[] = {
        {"Watch Dogs.iso", 4312137728LL, nullptr},
        {"Watch Dogs Disc 1.iso", 7215448064LL, nullptr},
    };
    NSString *error = nil;
    for (const auto &entry : discs) {
        if (!detail::verify(dir, entry)) {
            error = [NSString stringWithFormat:LW(@"找不到可读且大小匹配的 %s。", @"%s is missing, unreadable, or the wrong size."), entry.name];
            break;
        }
    }
    close(dir);
    return error;
}

inline NSArray<NSString *> *arguments(NSString *bin, NSString *media, NSString *root, bool fullscreen) {
    NSMutableArray<NSString *> *argv = [@[
        [bin stringByAppendingPathComponent:@"watchdogs"],
        [@"--app.root=" stringByAppendingString:[root stringByAppendingPathComponent:@"run"]],
        [@"--title.game_root=" stringByAppendingString:[media stringByAppendingPathComponent:@"Watch Dogs.iso"]],
        @"--gpu.driver=metal", @"--kernel.user_language=8", @"--apu.mute=false",
        @"--kernel.headless=false", fullscreen ? @"--ui.fullscreen=true" : @"--ui.fullscreen=false",
        @"--ui.window_width=1280", @"--ui.window_height=720",
        @"--ui.video_mode_width=1280", @"--ui.video_mode_height=720",
        @"--hid.shared_pads=true", @"--hid.mnk_mode=true", @"--hid.mnk_mouse=false"
    ] mutableCopy];
    if (fullscreen) [argv addObject:@"--ui.fullscreen_exclusive=false"];
    return [argv copy];
}

inline NSDictionary<NSString *, NSString *> *environment(NSString *root) {
    NSDictionary<NSString *, NSString *> *inherited = NSProcessInfo.processInfo.environment;
    NSMutableDictionary<NSString *, NSString *> *env = [inherited mutableCopy];
    for (NSString *key in inherited) {
        if ([key hasPrefix:@"WD_"] || [key hasPrefix:@"WATCHDOGS_"] ||
            [key hasPrefix:@"REX_"] || [key hasPrefix:@"DYLD_"] || [key hasPrefix:@"SDL_"])
            [env removeObjectForKey:key];
    }
    [env addEntriesFromDictionary:@{
        @"WD_REUSE24": @"on", @"WD_METAL_LOG_DIR": [root stringByAppendingPathComponent:@"logs"],
        @"WD_TARGET_FPS": @"30", @"WD_LIMIT": @"30", @"WD_ADAPTIVE": @"0", @"WD_VSYNC": @"1",
        @"WD_FXAA": @"0", @"WD_RENDER_SCALE": @"1", @"WD_OUTPUT_1080": @"0", @"WD_METALFX": @"1",
        @"WD_HUD": @"2", @"WD_HUD_RIGHT": @"0", @"WD_MOUSE_CAPTURE": @"0",
        @"WATCHDOGS_BACKGROUND_SHADERS": @"0",
        @"REX_METAL_OPTIONS": @"--async_shader_skip_draws=false --metal_allow_tearing=false --metal_presenter_use_metalfx=true --framerate_limit=0",
        @"WD_TRACE_DIR": root, @"WD_PRUNE32": @"on", @"WD_SMOOTH34": @"on", @"WD_TAIL25": @"on",
        @"WD_STABLE35": @"on", @"WD_MEMORY36": @"on", @"WD_DEPTH37": @"on", @"WD_PROBE37": @"on",
        @"WD_ECO38": @"on", @"WD_UPLOAD38": @"on", @"WD_GUARD39": @"on", @"WD_LEAD40A": @"on",
        @"WD_CHECKPOINT40B": @"on", @"WD_CURSOR40B": @"on", @"WD_RECOVERY40C": @"on",
        @"WD_SAFETY40D": @"on", @"WD_PANEL40G": @"1", @"WD_LIGHT40G": @(defaultBrightness).stringValue
    }];
    return [env copy];
}

inline NSDictionary<NSString *, NSString *> *experiment(NSString *root, NSString *mode) {
    NSMutableDictionary<NSString *,NSString *> *env=[environment(root) mutableCopy];
    env[@"WD_RC2_MODE"]=mode;
    return [env copy];
}
} // namespace rt
