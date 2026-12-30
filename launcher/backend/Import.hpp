#pragma once
#include "Bridge.hpp"
#include "Archive.hpp"
#include "DiscLayout.hpp"
#include <functional>
#include <sys/mount.h>


// One ordinary ZIP or its expanded directory. No executable supplied by
// the selection is launched. Both output names and all write paths are fixed.
namespace mediaSetup {
using lwdisc::expect;
using std::string;
using launch::profile::Handle;
using Progress=std::function<void(int)>;
using List=std::function<void(const string&,bool,uint64_t)>;
using Chunk=std::function<void(const void*,size_t)>;
constexpr uint64_t payload=11526777445ULL;
constexpr rt::detail::Entry images[]={
    {"Watch Dogs.iso",4312137728LL,"34a69c44d087f21441586713949e7c6b0763d4a59fa28020449ddffc5389adb7"},
    {"Watch Dogs Disc 1.iso",7215448064LL,"92457e8921e4f4b689b4746b6ac74f4b387159846b8e54ac17ccc0613bea9de2"}
};
inline NSString *installed(NSString *root){return launch::join(root,@"Game Files");}
inline NSString *find(NSString *root){
    for(NSString *dir in @[installed(root),launch::join(NSHomeDirectory(),@"Library/Application Support/Loopwire/Game Files")]){
        if(launch::directory(dir)&&!rt::mediaError(dir))return dir;
    }
    return nil;
}
inline NSString *prompt(){
    return LW(@"请选择 00007000.zip、解压后的 00007000 文件夹，或已备好的双盘 ISO 所在文件夹。",
              @"Choose 00007000.zip, its expanded folder, or the folder with both ISO files.");
}
inline void visitFolder(int fd,const string &base,int level,int &count,const List &entry,const Chunk &data){
    expect(level<18,"Folder nesting limit");
    int duplicate=dup(fd);
    expect(duplicate>=0,"Cannot read folder");
    DIR *dir=fdopendir(duplicate);
    if(!dir){close(duplicate);throw std::runtime_error("Cannot read folder");}
    struct Closer{DIR *d;~Closer(){closedir(d);}} closer{dir};
    while(true){
        errno=0;auto *item=readdir(dir);
        if(!item){expect(!errno,"Cannot list folder");break;}
        string name=item->d_name;
        if(name=="."||name==".."||name==".DS_Store"||name.rfind("._",0)==0)continue;
        expect(++count<=2048,"Too many files");
        struct stat info{};
        expect(!fstatat(fd,name.c_str(),&info,AT_SYMLINK_NOFOLLOW),"Cannot read entry");
        expect(!(info.st_flags&SF_DATALESS),"Download the folder in Finder first");
        bool isDir=S_ISDIR(info.st_mode);
        expect(isDir||(S_ISREG(info.st_mode)&&info.st_nlink==1),"Links and special files are unsupported");
        string path=base.empty()?name:base+"/"+name;
        entry(path,isDir,isDir?0:info.st_size);
        if(!isDir&&!data)continue;
        Handle file(openat(fd,name.c_str(),O_RDONLY|O_CLOEXEC|O_NONBLOCK|O_NOFOLLOW|(isDir?O_DIRECTORY:0)));
        struct stat now{};
        auto unchanged=[&]{
            return file.fd>=0&&!fstat(file.fd,&now)&&info.st_dev==now.st_dev&&info.st_ino==now.st_ino&&
              info.st_size==now.st_size&&info.st_mode==now.st_mode&&info.st_nlink==now.st_nlink&&
              info.st_mtimespec.tv_sec==now.st_mtimespec.tv_sec&&info.st_mtimespec.tv_nsec==now.st_mtimespec.tv_nsec&&!(now.st_flags&SF_DATALESS);
        };
        expect(unchanged(),"Source changed or is unavailable");
        if(isDir)visitFolder(file.fd,path,level+1,count,entry,data);
        else{
            std::vector<char> buffer(512*1024);
            off_t left=info.st_size;
            while(left>0){
                ssize_t n=read(file.fd,buffer.data(),std::min<off_t>(left,buffer.size()));
                if(n<0&&errno==EINTR)continue;
                expect(n>0,"Incomplete file");
                data(buffer.data(),size_t(n));left-=n;
            }
        }
        expect(unchanged(),"Source changed during import");
    }
}
struct Stage {
    int parent;
    string name;
    int dir=-1;
    int out[2]={-1,-1};
    bool published=false;
    explicit Stage(int parentFD):parent(parentFD),name(string(".lw-import-")+NSUUID.UUID.UUIDString.UTF8String){}
    void openFiles(){
        expect(!mkdirat(parent,name.c_str(),0700),"Cannot create private import folder");
        dir=openat(parent,name.c_str(),O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC|O_RDONLY);
        expect(dir>=0,"Cannot open private import folder");
        for(int i=0;i<2;i++){
            out[i]=openat(dir,images[i].name,O_RDWR|O_CREAT|O_EXCL|O_CLOEXEC|O_NOFOLLOW,0600);
            expect(out[i]>=0,"Cannot create local image");
        }
    }
    ~Stage(){
        for(int i=0;i<2;i++)if(out[i]>=0){
            close(out[i]);if(!published)unlinkat(dir,images[i].name,0);
        }
        if(dir>=0){
            close(dir);
            if(!published)unlinkat(parent,name.c_str(),AT_REMOVEDIR);
        }
    }
    Stage(const Stage&)=delete;
};
struct Pair {
    lwdisc::Layout discs[2];
    std::map<string,std::pair<bool,uint64_t>> entries;
    string roots[2];
    void add(const string &name,bool dir,uint64_t size) {
        expect(entries.emplace(name,std::make_pair(dir,size)).second,"Duplicate name");
        if(dir)return;
        for(int i=0;i<2;i++){
            string suffix=i?"/installation2/common.dat":"/game.xex";
            if(name.size()>suffix.size()&&name.compare(name.size()-suffix.size(),suffix.size(),suffix)==0){
                expect(roots[i].empty(),"Multiple copies of a disc");
                roots[i]=name.substr(0,name.size()-suffix.size());
            }
        }
    }
    void plan(){
        for(auto &r:roots)expect(!r.empty(),"Missing game disc or installation disc");
        expect(roots[0]!=roots[1],"Two distinct source folders are required");
        for(auto &[name,desc]:entries){
            bool found=false;
            for(int i=0;i<2;i++){
                if(name.rfind(roots[i]+"/",0)!=0)continue;
                expect(!found,"Overlapping disc folders");found=true;
                discs[i].add(name.substr(roots[i].size()+1),desc.first,desc.second);
            }
            expect(found||desc.first,"Select only the base game folder");
        }
        for(int i=0;i<2;i++){
            auto &d=discs[i];
            expect(d.byName.size()==(i?440:173)&&d.total==(i?7214865126ULL:4311912319ULL),
                    "Incomplete or unsupported 0.0.0.6 files");
            d.arrange();
            expect(d.length==uint64_t(images[i].size),"Unsupported file layout");
        }
    }
    void build(NSString *root,NSString *source,bool zip,const Progress &progress){
        auto walk=[&](const List &entry,const Chunk &data){
            if(zip)lwzip::walk(source.fileSystemRepresentation,entry,data);
            else{
                Handle fd(rt::detail::openDirectory(source));
                expect(fd.fd>=0,"Cannot read selected folder");
                int count=0;visitFolder(fd.fd,"",0,count,entry,data);
            }
        };
        walk([&](auto &path,bool dir,uint64_t n){add(path,dir,n);},{});
        plan();
        Handle parent(rt::detail::openDirectory(root));
        struct statfs space{};
        expect(parent.fd>=0&&!fstatfs(parent.fd,&space)&&uint64_t(space.f_bavail)*space.f_bsize>=12000000000ULL,
               "12 GB free space required");
        if(progress)progress(0);
        Stage s(parent.fd);s.openFiles();
        for(int i=0;i<2;i++)discs[i].initialize(s.out[i]);
        int dest=-1,last=-1;uint64_t offset=0,remaining=0,total=0;
        walk([&](const string &path,bool dir,uint64_t n){
            auto it=entries.find(path);
            expect(remaining==0&&it!=entries.end()&&it->second==std::make_pair(dir,n),"Source changed");
            entries.erase(it);
            if(dir)return;
            int i=path.rfind(roots[0]+"/",0)==0?0:1;
            auto &d=discs[i];
            auto node=d.byName.at(path.substr(roots[i].size()+1));
            expect(!node->written&&n==node->size,"Inconsistent member");
            node->written=true;offset=lwdisc::sector*node->block;remaining=n;dest=s.out[i];
        },[&](const void *data,size_t n){
            expect(dest>=0&&n<=remaining,"Unexpected data length");
            lwdisc::writeAll(dest,data,n,offset);
            offset+=n;remaining-=n;total+=n;
            int current=int(total*85/payload);
            if(progress&&current!=last){last=current;progress(current);}
        });
        expect(entries.empty()&&remaining==0&&total==payload,"Incomplete input");
        for(int i=0;i<2;i++){
            expect(!fsync(s.out[i])&&lseek(s.out[i],0,SEEK_SET)==0,"Cannot sync images");
            expect(rt::detail::digestMatches(s.out[i],images[i]),"Unexpected game file contents");
            if(progress)progress(i?99:91);
        }
        auto temp=launch::join(root,[NSString stringWithUTF8String:s.name.c_str()]);
        expect(!rt::gameFilesError(temp),"Disc layout failed verification");
        expect(!renameatx_np(parent.fd,s.name.c_str(),parent.fd,"Game Files",RENAME_EXCL),"Game Files already exists");
        s.published=true;
    }
};
inline NSString *prepare(NSString *root,NSDictionary *options,NSString *input,bool create,NSString **result,
                         bool *pick,const Progress &progress={}){
    *pick=true;*result=nil;
    if(!input.length)return prompt();
    if(!input.isAbsolutePath||[input.pathComponents containsObject:@".."])return prompt();
    struct stat s{};
    if(lstat(input.fileSystemRepresentation,&s))
        return LW(@"找不到游戏文件，请重新选择。",@"Game files not found. Choose them again.");
    if(s.st_flags&SF_DATALESS)return LW(@"请先在访达中下载游戏文件。",@"Download the selected files in Finder first.");
    bool folder=S_ISDIR(s.st_mode);
    bool iso=S_ISREG(s.st_mode)&&([input.lastPathComponent isEqual:@"Watch Dogs.iso"]||[input.lastPathComponent isEqual:@"Watch Dogs Disc 1.iso"]);
    bool zip=S_ISREG(s.st_mode)&&[input.pathExtension.lowercaseString isEqual:@"zip"]&&s.st_nlink==1;
    if(!folder&&!iso&&!zip)return prompt();
    if(folder&&![[input.lastPathComponent lowercaseString] isEqual:@"00007000"]&&
       !launch::directory(launch::join(input,@"00007000"))&&
       !launch::directory(launch::join(input,@"5A0C3926DE396B560D64"))&&
       ![NSFileManager.defaultManager fileExistsAtPath:launch::join(input,@"Watch Dogs.iso")]&&
       ![NSFileManager.defaultManager fileExistsAtPath:launch::join(input,@"Watch Dogs Disc 1.iso")])
        return prompt();
    NSString *target=iso?input.stringByDeletingLastPathComponent:input;

    bool direct=iso;
    if(folder)for(const auto &disc:images){
        struct stat item{};
        if(!lstat(launch::join(target,@(disc.name)).fileSystemRepresentation,&item))direct=true;
    }
    if(folder&&!direct&&launch::directory(launch::join(input,@"00007000")))target=launch::join(input,@"00007000");
    if(!direct){
        if(!create)return LW(@"请先在启动器中导入游戏文件。",@"Import the files in the launcher first.");
        if(auto e=launch::idleError()){*pick=false;return e;}
        if(rt::runtimeError(launch::runtimeBin())){*pick=false;return LW(@"运行组件不完整，请重新安装。",@"Runtime incomplete. Reinstall the launcher.");}
        if(auto e=launch::ensureProfile(root,true)){*pick=false;return e;}
        if(launch::unsafeTree(root))return LW(@"本机目录中存在链接或未下载的文件。",@"Check local storage for links or offline files.");
        bridge::detail::SessionLock lock(root);
        if(lock.fd<0){*pick=false;return LW(@"其他进程正在使用存档，请稍后重试。",@"Storage busy. Try again shortly.");}
        auto dest=installed(root);
        struct stat existing{};
        if(!lstat(dest.fileSystemRepresentation,&existing)){
            if(rt::gameFilesError(dest))return LW(@"已有导入数据不完整，已保留。请检查本机游戏文件。",@"Existing imported files are incomplete and have been preserved.");
            return LW(@"已有一份已导入的游戏。请在「本机数据」选择使用已导入文件。",@"A copy is already installed. Select Use Imported in Local Data.");
        }
        if(errno!=ENOENT)return prompt();
        if(folder&&([root hasPrefix:[target stringByAppendingString:@"/"]]||[target isEqual:root]))return prompt();
        try{Pair{}.build(root,target,zip,progress);}
        catch(const std::exception &e){
            if(strstr(e.what(),"User cancelled"))return LW(@"已取消导入。原文件未改变。",@"Import cancelled. Your originals were left in place.");
            if(strstr(e.what(),"12 GB"))return LW(@"首次导入至少需要 12 GB 可用空间。",@"Free at least 12 GB to import.");
            if(strstr(e.what(),"Download"))return LW(@"请在访达中将整个文件夹下载到本机。",@"Download the entire folder in Finder first.");
            return [NSString stringWithFormat:LW(@"导入未完成。请核对 00007000 的双盘内容（%s）。",@"Import failed. Check both discs in 00007000 (%s)."),e.what()];
        }
        target=dest;
    }
    auto error=bridge::check(root,options,target,create,pick);
    if(!error)*result=target;
    return error;
}
}
