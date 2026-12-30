#pragma once
#include "../Language.hpp"

#include "Session.hpp"
#include "GameFiles.hpp"
#include "Options.hpp"
#include "KeyBindings.hpp"
#include <string>
#include <spawn.h>
#include <sys/wait.h>

namespace bridge {
// Only app-bundled signed executables are eligible. Game files stay separate.
inline NSDictionary<NSString *, NSString *> *environment(NSString *root, NSDictionary *prefs) {
    NSMutableDictionary<NSString *, NSString *> *env = [rt::environment(root, prefs) mutableCopy];
    env[@"WD_RC2_MODE"] = @"phase";
    // Keep the validated memory profile across all UI modes. Runtime.hpp
    // has already filtered inherited WD_* keys and set the base defaults.
    env[@"WD_RC4_MEMORY"] = @"split";
    [env removeObjectsForKeys:@[@"WD_CHECKPOINT40B", @"WD_LEAD40A", @"WD_STABLE35"]];
    // Native 30 starts with WD_ADAPTIVE=0. Keep the user's separate high-rate preference.
    if ([prefs[@"fps"] intValue]==30 && prefs[@"adaptive"] && ![prefs[@"adaptive"] boolValue])
        env[@"WD_MENU_ADAPTIVE"]=@"0";
    return [env copy];
}

namespace detail {

struct SessionLock {
    const int fd;
    explicit SessionLock(NSString *root) : fd(launch::lockSession(root)) {}
    SessionLock(const SessionLock &) = delete;
    SessionLock &operator=(const SessionLock &) = delete;
    ~SessionLock() { if (fd >= 0) close(fd); }
};

// A file provider can evict a shader library after a successful checksum.
// Inspect only the selected renderer's live cache, never old logs or seed data.
inline NSString *localCacheError(NSString *storage, bool allowMissing,
                                 int (*metadata)(const char *, struct stat *) = lstat) {
    auto cache = launch::join(storage, @"cache");
    auto unavailable = LW(@"无法读取渲染缓存，请检查运行目录和权限。",
                          @"Cannot read the renderer cache. Check the runtime folder and permissions.");
    auto offline = LW(@"渲染缓存尚未下载。请在访达中为运行目录选择“保留下载”，完成后重新检查。",
                      @"Renderer cache is online only. Choose Keep Downloaded in Finder, then recheck.");
    struct stat info{};
    if (metadata(cache.fileSystemRepresentation, &info))
        return allowMissing && errno == ENOENT ? nil : unavailable;
    if (!S_ISDIR(info.st_mode)) return unavailable;
    if (info.st_flags & SF_DATALESS) return offline;
    __block bool failed = false;
    auto entries = [NSFileManager.defaultManager enumeratorAtURL:[NSURL fileURLWithPath:cache isDirectory:YES]
        includingPropertiesForKeys:@[] options:0 errorHandler:^BOOL(NSURL *, NSError *){ failed=true; return NO; }];
    if (!entries) return unavailable;
    for (NSURL *url in entries) {
        if (metadata(url.fileSystemRepresentation, &info) ||
            !(S_ISDIR(info.st_mode) || (S_ISREG(info.st_mode) && info.st_nlink==1))) return unavailable;
        if (info.st_flags & SF_DATALESS) return offline;
    }
    return failed ? unavailable : nil;
}

inline NSString *validate(NSString *root, NSString *bin, NSString *media, NSString *storage,
                            bool create, bool *needsMedia=nullptr) {
    if (needsMedia) *needsMedia=false;
    if (auto error = launch::idleError()) return error;
    if (auto err=rt::gameFilesError(media)) {
        if (needsMedia) *needsMedia=true;
        return err;
    }
    if (rt::runtimeError(bin))
        return LW(@"应用内的运行组件不完整或已更改。请重新安装完整的 Loopwire Auto。",
                  @"Runtime components are missing or changed. Reinstall the complete Loopwire Auto app.");
    if (auto error=launch::ensureProfile(root,create)) return error;
    if (launch::unsafeTree(root))
        return LW(@"本机数据包含链接、特殊文件或未下载的文件，请先检查。",
                  @"Local storage contains links, special files or cloud placeholders. Check it before playing.");
    for (NSString *dir in @[storage, launch::join(storage, @"logs"), launch::join(storage, @"cache")]) {
        if ([NSFileManager.defaultManager fileExistsAtPath:dir] &&
            (!launch::directory(dir) || access(dir.fileSystemRepresentation, W_OK))) {
            return LW(@"当前渲染倍率的日志或缓存目录不可写。", @"Cannot write logs or cache files for this render scale.");
        }
    }
    // A new render scale has no cache directory until prepare() runs.
    if (auto error=localCacheError(storage, ![root isEqual:storage])) return error;
    struct stat st{};
    auto marker=launch::join(storage,@"cache/shaders/local/metal/555308B7/pipelines/opening");
    if (!lstat(marker.fileSystemRepresentation,&st) && st.st_size>0)
        return LW(@"上次读取渲染缓存时意外中断，已保留缓存和存档。请检查缓存。",
                  @"The last cache load was interrupted. Check the cache. Your saves have been preserved.");
    return nil;
}

inline NSString *prepare(NSString *root, NSString *storage) {
    if (auto error = launch::ensureProfile(root, false)) return error;
    // Scale-specific logs and renderer caches stay separate, but all
    // configurations share the release run/user progress and exclusive session lock.
    for (NSString *dir in @[storage, launch::join(storage, @"logs"), launch::join(storage, @"cache")]) {
        if (!launch::directory(dir) &&
            ![NSFileManager.defaultManager createDirectoryAtPath:dir withIntermediateDirectories:NO
                                                      attributes:nil error:nil])
            return LW(@"无法建立当前渲染倍率的日志或缓存目录。", @"Cannot create the log or cache folder for this render scale.");
    }
    return nil;
}

// LaunchServices must keep its connection to the original AppKit process.
// The player receives its own working directory and the session lock only.
inline NSString *spawnPlayer(NSString *root, NSArray<NSString *> *args,
                             NSDictionary<NSString *, NSString *> *env, int lock, pid_t &child) {
    child = -1;
    std::vector<std::string> ev, av;
    for (NSString *key in env)
        ev.emplace_back([[NSString stringWithFormat:@"%@=%@", key, env[key]] UTF8String]);
    for (NSString *arg in args) av.emplace_back(arg.UTF8String);
    std::vector<char *> ep, ap;
    for (auto &value : ev) ep.push_back(value.data());
    for (auto &value : av) ap.push_back(value.data());
    ep.push_back(nullptr);
    ap.push_back(nullptr);
    posix_spawn_file_actions_t actions;
    posix_spawnattr_t attributes;
    int code = posix_spawn_file_actions_init(&actions);
    if (!code) {
        code = posix_spawnattr_init(&attributes);
        if (!code) {
            code = posix_spawnattr_setflags(&attributes, POSIX_SPAWN_CLOEXEC_DEFAULT);
            if (!code) code = posix_spawn_file_actions_addchdir(&actions, launch::join(root, @"run").fileSystemRepresentation);
            for (int fd : {STDIN_FILENO, STDOUT_FILENO, STDERR_FILENO, lock}) {
                if (!code && (fd == lock || fcntl(fd, F_GETFD) >= 0))
                    code = posix_spawn_file_actions_addinherit_np(&actions, fd);
            }
            if (!code) code = posix_spawn(&child, args[0].fileSystemRepresentation,
                                         &actions, &attributes, ap.data(), ep.data());
            posix_spawnattr_destroy(&attributes);
        }
        posix_spawn_file_actions_destroy(&actions);
    }
    if (!code) return nil;
    child = -1;
    return [NSString stringWithFormat:LW(@"游戏启动失败（%s）。", @"Could not start the game (%s)."), strerror(code)];
}

inline int waitForPlayer(pid_t child) {
    if (child <= 0) return -1;
    int status = 0;
    pid_t result;
    do { result = waitpid(child, &status, 0); } while (result < 0 && errno == EINTR);
    if (result != child) return -1;
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    return WIFSIGNALED(status) ? 128 + WTERMSIG(status) : -1;
}

} // namespace detail

// Only the setup path may create an empty profile. --check is read-only.
inline NSString *check(NSString *root, NSDictionary *prefs, NSString *media,
                       bool create=false, bool *needsMedia=nullptr) {
    auto bin = launch::runtimeBin();
    auto folder = media;
    auto storage = rt::storageRoot(root, prefs);
    if (auto error = detail::validate(root, bin, folder, storage, create, needsMedia)) return error;
    detail::SessionLock session(root);
    if (session.fd < 0) return LW(@"数据目录正在使用或无法锁定，请先退出游戏。", @"The session lock is busy or inaccessible. Quit the game first.");
    return launch::ensureProfile(root,false);
}

// Run after setup. Recheck even after a green preflight.
// A successful spawn transfers the exclusive session lock to the player.
inline NSString *start(NSString *root, NSDictionary *prefs, NSString *media, NSDictionary *bindings, pid_t &child) {
    child = -1;
    auto options = rt::normalized(prefs);
    auto bin = launch::runtimeBin();
    auto folder = media;
    auto storage = rt::storageRoot(root, options);
    if (auto error = detail::validate(root, bin, folder, storage, false)) return error;
    detail::SessionLock session(root);
    if (session.fd < 0) return LW(@"数据目录正在使用或无法锁定，请先退出游戏。", @"The session lock is busy or inaccessible. Quit the game first.");
    if (auto error = launch::idleError() ?: detail::prepare(root, storage) ?:
                     detail::localCacheError(storage, false) ?: launch::idleError())
        return error;
    auto env = environment(root, options);
    auto args = keys::apply(rt::arguments(bin,folder,root,options),bindings,[options[@"input"] integerValue]);
    NSString *archive = nil;
    if (auto error = launch::rotate(storage, &archive)) return error;
    NSString *error = detail::spawnPlayer(root, args, env, session.fd, child);
    if (error) launch::rollback(storage, archive);
    return error;
}

} // namespace bridge
