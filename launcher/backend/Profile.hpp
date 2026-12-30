#pragma once
#include "Runtime.hpp"
#include <initializer_list>
#include <stdio.h>

// No developer tree, external interpreter, or imported saves. The bundle is
// read-only. Only this application-specific directory is ever bootstrapped.
namespace launch {
inline NSString *profileRoot() {
    return [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Application Support/Loopwire Auto"];
}
inline NSString *runtimeBin() {
    return [NSBundle.mainBundle.bundlePath stringByAppendingPathComponent:@"Contents/Helpers"];
}
namespace profile {
struct Handle {
    int fd;
    explicit Handle(int f) : fd(f) {}
    Handle(const Handle&)=delete;
    ~Handle(){ if(fd>=0) close(fd); }
};
constexpr char schema[]="loopwire-auto-v1\n";
inline bool local(const struct stat &s) {
    return s.st_uid==geteuid() && !(s.st_flags & SF_DATALESS) && !(s.st_mode & 0022);
}
inline bool valid(int dir) {
    struct stat s{};
    if(dir<0 || fstat(dir,&s) || !local(s) || faccessat(dir,".",W_OK|X_OK,0)) return false;
    for(auto p:{"run","run/user","cache","logs"}){
        Handle sub(openat(dir,p,O_DIRECTORY|O_NOFOLLOW_ANY|O_RDONLY|O_CLOEXEC));
        if(sub.fd<0 || fstat(sub.fd,&s) || !local(s) || faccessat(sub.fd,".",W_OK|X_OK,0))return false;
    }
    for(auto p:{"profile.version","lock"}){
        if(fstatat(dir,p,&s,AT_SYMLINK_NOFOLLOW) || !S_ISREG(s.st_mode) || !local(s) || s.st_nlink!=1)return false;
    }
    Handle mark(openat(dir,"profile.version",O_RDONLY|O_CLOEXEC|O_NONBLOCK|O_NOFOLLOW));
    char buf[sizeof(schema)]{};
    return mark.fd>=0 && read(mark.fd,buf,sizeof(buf))==ssize_t(sizeof(schema)-1) &&
        !memcmp(buf,schema,sizeof(schema)-1);
}
inline bool populate(int dir) {
    if(dir<0)return false;
    for(auto p:{"run","run/user","cache","logs"})if(mkdirat(dir,p,0700))return false;
    const int flags=O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC;
    Handle lock(openat(dir,"lock",flags,0600));
    Handle mark(openat(dir,"profile.version",flags,0600));
    return lock.fd>=0 && mark.fd>=0 && write(mark.fd,schema,sizeof(schema)-1)==ssize_t(sizeof(schema)-1)
        && !fsync(mark.fd) && valid(dir);
}
}
// A check never creates directories. Publish only a complete, empty profile.
// An incomplete existing profile is a recovery case, never a new installation.
inline NSString *ensureProfile(NSString *root,bool create) {
    auto blocked=LW(@"无法建立独立数据目录，请检查可用空间和权限。",@"Cannot set up local storage. Check free space and permissions.");
    auto damaged=LW(@"本机数据不完整或含链接。已保留原文件，请核对存档目录。",@"Local data is incomplete or contains links. Check your saves. Existing files were preserved.");
    if(!root.isAbsolutePath || root.length<2 || [root.pathComponents containsObject:@".."] ||
       [root.pathComponents containsObject:@"."] || [root hasSuffix:@"/"])return blocked;
    using profile::Handle;
    Handle parent(rt::detail::openDirectory(root.stringByDeletingLastPathComponent));
    if(parent.fd<0)return blocked;
    auto name=root.lastPathComponent;
    const int flags=O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW;
    Handle old(openat(parent.fd,name.fileSystemRepresentation,flags));
    if(old.fd>=0)return profile::valid(old.fd)?nil:damaged;
    if(errno!=ENOENT)return damaged;
    if(!create)return LW(@"请打开 Loopwire，首次启动会自动配置。",@"Open Loopwire to set up local storage automatically.");
    auto tmp=[@".lw-first-" stringByAppendingString:NSUUID.UUID.UUIDString];
    if(mkdirat(parent.fd,tmp.fileSystemRepresentation,0700))return blocked;
    Handle stage(openat(parent.fd,tmp.fileSystemRepresentation,flags));
    bool complete=profile::populate(stage.fd);
    if(complete && !renameatx_np(parent.fd,tmp.fileSystemRepresentation,parent.fd,name.fileSystemRepresentation,RENAME_EXCL))return nil;
    const bool concurrent=complete && errno==EEXIST;
    // Only clean entries of this private, unpublished staging directory.
    if(stage.fd>=0){
        for(auto p:{"profile.version","lock"})unlinkat(stage.fd,p,0);
        for(auto p:{"run/user","run","cache","logs"})unlinkat(stage.fd,p,AT_REMOVEDIR);
    }
    unlinkat(parent.fd,tmp.fileSystemRepresentation,AT_REMOVEDIR);
    return concurrent?ensureProfile(root,false):blocked;
}
}
