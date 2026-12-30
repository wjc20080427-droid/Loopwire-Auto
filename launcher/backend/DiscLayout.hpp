#pragma once
// Portable data-only filesystem writer for already expanded local files.
// Directory order, sector padding, and traversal match the project's pack.py.
// No interpretation of game executables or reads outside the chosen dataset.
#include <algorithm>
#include <map>
#include <string>
#include <stdexcept>
#include <vector>
#include <cstdint>
#include <cstring>
#include <unistd.h>
#include <cerrno>

namespace lwdisc {
using std::string;
inline void expect(bool ok, const char *why) { if (!ok) throw std::runtime_error(why); }
constexpr uint64_t sector = 2048;
inline uint64_t roundUp(uint64_t value, uint64_t step) { return (value+step-1)/step*step; }
inline void put(unsigned char *p,uint32_t value,int n) {
    for(int i=0;i<n;++i) p[i]=static_cast<unsigned char>(value>>(i*8));
}
inline string folded(string s) {
    for(char &c:s) if(c>='a'&&c<='z')c-=32;
    return s;
}
inline void writeAll(int fd,const void *data,size_t size,uint64_t offset) {
    auto p=static_cast<const unsigned char *>(data);
    while(size){
        ssize_t n=pwrite(fd,p,size,static_cast<off_t>(offset));
        if(n<0&&errno==EINTR)continue;
        expect(n>0,"Cannot write image. Check free space.");
        p+=n; size-=n; offset+=n;
    }
}
struct Node {
    string name;
    bool dir=true,listed=false,written=false;
    uint32_t size=0,block=0,offset=0,left=0,right=0;
    std::map<string,Node> children;
    uint32_t place(std::vector<Node*> &items,size_t lo,size_t hi) {
        if(lo>=hi)return 0;
        size_t mid=(lo+hi)/2;
        Node &item=*items[mid];
        uint32_t bytes=uint32_t(roundUp(14+item.name.size(),4));
        if(size%sector+bytes>sector)size=uint32_t(roundUp(size,sector));
        expect(size/4<65535,"Directory too large");
        item.offset=size; size+=bytes;
        item.left=place(items,lo,mid);
        item.right=place(items,mid+1,hi);
        return item.offset/4;
    }
    void arrange() {
        std::vector<Node*> v;
        for(auto &[key,n]:children)v.push_back(&n);
        std::sort(v.begin(),v.end(),[](const Node *a,const Node *b){ return folded(a->name)<folded(b->name); });
        for(size_t i=1;i<v.size();++i)
            expect(folded(v[i-1]->name)!=folded(v[i]->name),"Ambiguous file names");
        place(v,0,v.size());
        size=uint32_t(roundUp(size,sector));
    }
    void index(int fd) const {
        if(!size)return;
        std::vector<unsigned char> out(size,0xff);
        for(const auto &[key,n]:children){
            unsigned char *q=out.data()+n.offset;
            put(q,n.left,2); put(q+2,n.right,2); put(q+4,n.block,4); put(q+8,n.size,4);
            q[12]=n.dir?16:32; q[13]=static_cast<unsigned char>(key.size());
            memcpy(q+14,key.data(),key.size());
        }
        writeAll(fd,out.data(),size,sector*block);
    }
};
struct Layout {
    Node root;
    std::map<string,Node*> byName;
    std::vector<Node*> dirs,files;
    uint64_t total=0,length=0;
    void add(const string &path,bool directory,uint64_t bytes) {
        expect(!path.empty()&&path.size()<1024&&bytes<=UINT32_MAX&&(!directory||!bytes),"Invalid member");
        Node *n=&root;
        size_t from=0;
        for(int depth=0;;depth++){
            size_t slash=path.find('/',from);
            string name=path.substr(from,slash-from);
            expect(depth<16&&name.size()<=255&&!name.empty()&&name!="."&&name!="..","Invalid path");
            for(unsigned char c:name)expect(c>=32&&c<=126&&c!=':'&&c!='\\',"Unsupported name");
            expect(n->dir,"File used as directory");
            n=&n->children[name]; n->name=name;
            if(slash==string::npos)break;
            from=slash+1;
        }
        expect(!n->listed&&(directory||n->children.empty()),"Duplicate or conflicting entry");
        n->listed=true;n->dir=directory;n->size=uint32_t(bytes);
        if(!directory){byName.emplace(path,n);total+=bytes;}
    }
    void arrange() {
        dirs.push_back(&root);
        for(size_t i=0;i<dirs.size();++i){
            Node *dir=dirs[i];
            dir->arrange();
            for(auto &[name,item]:dir->children)(item.dir?dirs:files).push_back(&item);
        }
        uint64_t next=34;
        for(const auto *group:{&dirs,&files})for(Node *n:*group)if(n->size){
            n->block=uint32_t(next);
            next+=roundUp(n->size,sector)/sector;
        }
        length=roundUp(next,32)*sector;
    }
    void initialize(int fd) const {
        expect(ftruncate(fd,static_cast<off_t>(length))==0,"Cannot allocate local images");
        unsigned char desc[sector]={};
        constexpr char magic[]="MICROSOFT*XBOX*MEDIA";
        memcpy(desc,magic,20);memcpy(desc+sector-20,magic,20);
        put(desc+20,root.block,4);put(desc+24,root.size,4);
        writeAll(fd,desc,sector,32*sector);
        for(Node *d:dirs)d->index(fd);
    }
};
}
