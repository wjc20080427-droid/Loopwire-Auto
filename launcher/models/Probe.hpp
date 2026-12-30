#pragma once
#include "../Language.hpp"
#include "Policy.hpp"
#include <sys/sysctl.h>
#import <CoreGraphics/CoreGraphics.h>
#import <IOKit/graphics/IOGraphicsTypes.h>
#import <IOKit/IOKitLib.h>
#import <Metal/Metal.h>
#import <MetalFX/MetalFX.h>

namespace mac {
inline std::string sysString(const char *key){
    char buf[256]{};
    size_t len=sizeof(buf)-1;
    if(sysctlbyname(key,buf,&len,nullptr,0))return {};
    return buf;
}
inline unsigned gpuCores(id<MTLDevice> gpu){
    if(!gpu)return 0;
    // Read only the selected GPU. An unavailable registry property is not
    // evidence for either the highest or the lowest GPU bin of that chip.
    auto service=IOServiceGetMatchingService(kIOMainPortDefault,IORegistryEntryIDMatching(gpu.registryID));
    if(!service)return 0;
    id value=CFBridgingRelease(IORegistryEntryCreateCFProperty(service,CFSTR("gpu-core-count"),kCFAllocatorDefault,0));
    IOObjectRelease(service);
    if([value isKindOfClass:NSNumber.class])return [value unsignedIntValue];
    if([value isKindOfClass:NSData.class] && [value length]==sizeof(unsigned)){
        unsigned n=0;
        [(NSData*)value getBytes:&n length:sizeof(n)];
        return n;
    }
    return 0;
}
inline Panel mainPanel(){
    // Mirror wd_present40g.h's panelWidth() on the likely startup display.
    // A game window moved to a different screen is evaluated by the driver.
    auto screen=CGMainDisplayID();
    Panel panel;
    if(!screen)return panel;
    panel.builtin=CGDisplayIsBuiltin(screen);
    auto modes=CGDisplayCopyAllDisplayModes(screen,nullptr);
    if(!modes)return panel;
    for(CFIndex i=0;i<CFArrayGetCount(modes);++i){
        auto m=(CGDisplayModeRef)CFArrayGetValueAtIndex(modes,i);
        if(!(CGDisplayModeGetIOFlags(m)&kDisplayModeNativeFlag))continue;
        panel.width=unsigned(CGDisplayModeGetPixelWidth(m));
        panel.height=unsigned(CGDisplayModeGetPixelHeight(m));
        if(panel.matchesDriver())break;
    }
    CFRelease(modes);
    return panel;
}
inline Hardware probe(){
    Hardware h;
    h.chip=sysString("machdep.cpu.brand_string");
    h.model=sysString("hw.model");
    h.cpu=unsigned(NSProcessInfo.processInfo.processorCount);
    h.gib=unsigned(NSProcessInfo.processInfo.physicalMemory>>30);
    id<MTLDevice> gpu=MTLCreateSystemDefaultDevice();
    h.metal=gpu && [gpu newCommandQueue]!=nil;
    h.fx=h.metal && [MTLFXSpatialScalerDescriptor supportsDevice:gpu];
    h.gpu=gpuCores(gpu);
    if(h.chip.empty() && gpu.name.length)h.chip=gpu.name.UTF8String;
    h.panel=mainPanel();
    return h;
}
inline NSString *chip(const Hardware &h){
    return h.chip.empty()?LW(@"Apple 芯片", @"Apple silicon"):@(h.chip.c_str());
}
inline NSString *family(const Hardware &h){
    auto m=lookup(h.model);
    return m?@(m->family):@"Mac";
}
inline NSString *machine(const Hardware &h){
    return h.gib?[NSString stringWithFormat:LW(@"%@  ·  %u GB 内存", @"%@  ·  %u GB"),family(h),h.gib]:family(h);
}
inline NSString *metalError(const Hardware &h){
    return h.metal?nil:LW(@"无法创建 Metal 设备或命令队列，请在本机图形会话中重新检查。", @"Cannot create a Metal device or command queue. Retry on the local desktop.");
}

inline NSString *assessment(Tier tier){
    switch(tier){
        case Tier::MinimumTarget:return LW(@"符合最低目标，M1 性能待实测", @"Meets minimum target · M1 untested");
        case Tier::Reference:return LW(@"与实测样机配置一致", @"Matches the tested Mac");
        case Tier::Comparable:return LW(@"达到基准规格，性能待验证", @"Meets baseline specs · untested");
        case Tier::Headroom:return LW(@"符合推荐规格，性能待验证", @"Meets recommended specs · untested");
        case Tier::Trial:return LW(@"建议先试运行，性能待验证", @"Try a test run · performance unverified");
        case Tier::Unknown:return LW(@"硬件信息不足，性能待验证", @"Not enough hardware information");
        case Tier::LowMemory:return LW(@"内存低于最低实测容量", @"Less memory than the tested Mac");
        case Tier::NoFX:return LW(@"未检测到 MetalFX 支持", @"MetalFX support not detected");
        case Tier::NoMetal:return LW(@"无法创建 Metal 命令队列", @"Cannot create a Metal command queue");
    }
}

// This local report also works without the RC4 directory or any game media.
inline int describe(){
    auto h=probe();
    auto a=advise(h);
    auto os=NSProcessInfo.processInfo.operatingSystemVersion;
    NSDictionary *report=@{
        @"system_build":@(sysString("kern.osversion").c_str()),@"tested_build":@"26B131",
        @"model":@(h.model.c_str()),@"family":family(h),@"chip":@(h.chip.c_str()),
        @"macOS":[NSString stringWithFormat:@"%ld.%ld.%ld",(long)os.majorVersion,(long)os.minorVersion,(long)os.patchVersion],
        @"cpu_cores":h.cpu?@(h.cpu):NSNull.null,@"gpu_cores":h.gpu?@(h.gpu):NSNull.null,
        @"memory_gib":h.gib?@(h.gib):NSNull.null,@"metal_queue":@(h.metal),@"metalfx_spatial":@(h.fx),
        @"builtin_main":@(h.panel.builtin),@"native_width":@(h.panel.width),@"native_height":@(h.panel.height),
        @"panel_mode_available":@(a.panelAvailable),@"assessment":assessment(a.tier),
        @"suggested_output":h.metal?(a.initialOutput==3?@"1440p":@"1080p"):NSNull.null,
        @"suggested_cap":h.metal?@30:NSNull.null
    };
    auto data=[NSJSONSerialization dataWithJSONObject:report options:NSJSONWritingPrettyPrinted|NSJSONWritingSortedKeys error:nil];
    if(!data || fwrite(data.bytes,1,data.length,stdout)!=data.length)return 1;
    puts("");
    return 0;
}

// The launcher persists the user's request. Only this derived copy goes to
// the UI, validation, storage selection and RC4 runtime.
inline NSDictionary *options(const Hardware &h,NSDictionary *saved,bool automatic){
    NSMutableDictionary *p=[rt::normalized(saved) mutableCopy];
    auto a=advise(h);
    int requested=automatic?a.initialOutput:[p[@"output"] intValue];
    if(requested==3 && !a.panelAvailable)requested=1;
    if(requested==1 && [p[@"output"] intValue]==3){
        // A screen change must not revive old window or 2x settings that
        // were hidden while the user was in the locked panel mode.
        p=[rt::effective(p) mutableCopy];
    }
    p[@"output"]=@(requested);
    if(!h.fx || !h.metal)p[@"metalfx"]=@0;
    return rt::effective(p);
}
} // namespace mac
