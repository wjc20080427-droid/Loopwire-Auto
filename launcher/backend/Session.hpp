#pragma once
#include "../Language.hpp"
#import <Foundation/Foundation.h>
#include "Runtime.hpp"
#include "Profile.hpp"
#include <fcntl.h>
#include <libproc.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace launch {
inline NSString* join(NSString* a,NSString* b){return [a stringByAppendingPathComponent:b];}
inline bool directory(NSString* p){
 struct stat s{};
 return p.length && !lstat(p.fileSystemRepresentation,&s) && S_ISDIR(s.st_mode);
}
inline bool unsafeTree(NSString* root){
 profile::Handle dir(rt::detail::openDirectory(root));
 if(dir.fd<0)return true;
 __block bool failed=false;
 auto it=[NSFileManager.defaultManager enumeratorAtURL:[NSURL fileURLWithPath:root isDirectory:YES]
    includingPropertiesForKeys:@[] options:0 errorHandler:^BOOL(NSURL *url,NSError *err){failed=true;return NO;}];
 if(!it)return true;
 for(NSURL *url in it){
  struct stat s{};
  if(lstat(url.fileSystemRepresentation,&s) || (s.st_flags & SF_DATALESS) || !(S_ISDIR(s.st_mode)||(S_ISREG(s.st_mode)&&s.st_nlink==1)))return true;
 }
 return failed;
}
inline int lockSession(NSString* root){
 int fd=open(join(root,@"lock").fileSystemRepresentation,O_RDWR|O_NOFOLLOW_ANY|O_NONBLOCK,0600);
 struct stat info{};
 if(fd<0)return -1;
 if(fstat(fd,&info)||!S_ISREG(info.st_mode)||info.st_nlink!=1||flock(fd,LOCK_EX|LOCK_NB)||fcntl(fd,F_SETFD,0)){
  close(fd);return -1;
 }
 return fd;
}
inline NSString* idleError(){
 int count=proc_listallpids(nullptr,0);
 if(count<=0)return LW(@"无法核对正在运行的游戏。", @"Cannot check whether the game is running.");
 std::vector<pid_t> list(count+256);
 count=proc_listallpids(list.data(),int(list.size()*sizeof(pid_t)));
 if(count<=0||size_t(count)>=list.size())return LW(@"无法确认运行状态，请稍后重试。", @"Cannot confirm the game status. Try again shortly.");
 for(int i=0;i<count;i++){
  if(list[i]<=0||list[i]==getpid())continue;
  char path[PROC_PIDPATHINFO_MAXSIZE]={};
  if(proc_pidpath(list[i],path,sizeof(path))<=0)continue;
  const char* file=strrchr(path,'/');
  if(file && (!strcmp(file+1,"watchdogs") || !strcmp(file+1,"WatchDogsNative")))
   return LW(@"游戏或旧版本正在运行。请先保存并退出。", @"The game or an older version is running. Save and quit first.");
 }
 return nil;
}
inline void rollback(NSString* root,NSString* folder){
 if(!folder.length)return;
 NSFileManager* fs=NSFileManager.defaultManager;
 for(NSString* name in [fs contentsOfDirectoryAtPath:folder error:nil]){
  auto target=[name isEqual:@"rexgpu-xenos-metal.log"]?@"logs/rexgpu-xenos-metal.log":name;
  [fs moveItemAtPath:join(folder,name) toPath:join(root,target) error:nil];
 }
 // Only remove an empty directory we just created.
 rmdir(folder.fileSystemRepresentation);
}
inline NSString* rotate(NSString* root,NSString** folder){
 NSFileManager* fs=NSFileManager.defaultManager;
 NSMutableArray* pending=[NSMutableArray array];
 NSArray* patterns=@[@"prune32.csv",@"reuse24.csv",@"waits.csv",@"frames34.csv",@"frames34_meta.csv",@"archive25.csv",
 @"logs/rexgpu-xenos-metal.log",@"warm35.csv",@"stall35.csv",@"view35.csv",@"memory36.csv",@"mem-long.csv",@"mem-heaps.csv",@"depth37.csv",
 @"probe37.csv",@"eco38.csv",@"upload38.csv",@"guard39.csv",@"lead40a.csv",@"checkpoint40b.csv",@"menu40h.csv",@"rc-timeline.csv",@"rc2-pacing.csv"];
 for(NSString* f in patterns)if([fs fileExistsAtPath:join(root,f)])[pending addObject:f];
 NSArray* children=[fs contentsOfDirectoryAtPath:root error:nil];
 if(!children)return LW(@"无法读取运行目录。", @"Cannot read the runtime folder.");
 for(NSString* f in children)
  if(([f hasPrefix:@"wd-pipeline-"]||[f hasPrefix:@"watchdogs-perf-"])&&[f hasSuffix:@".csv"])[pending addObject:f];
 if(!pending.count)return nil;
 NSString* dest=join(join(root,@"logs"),[@"session-" stringByAppendingString:NSUUID.UUID.UUIDString]);
 if(![fs createDirectoryAtPath:dest withIntermediateDirectories:NO attributes:nil error:nil])return LW(@"无法创建新的日志目录。", @"Cannot create a new log folder.");
 for(NSString* f in pending){
  struct stat s{};
  NSString* source=join(root,f);
  if(lstat(source.fileSystemRepresentation,&s)||!S_ISREG(s.st_mode)||s.st_nlink!=1||
     ![fs moveItemAtPath:source toPath:join(dest,f.lastPathComponent) error:nil]){
   rollback(root,dest);
   return LW(@"无法整理旧日志，已停止启动。", @"Launch stopped because previous logs could not be archived.");
  }
 }
 *folder=dest;return nil;
}
}
