// Included inside Launcher. This page is read-only. "Recommended" refers to
// the baseline target and never modifies a manually selected FPS or output.
-(void)machineInfo{
    using mac::Tier;
    const auto &h=_hardware;
    auto a=mac::advise(h);
    auto m=mac::lookup(h.model);
    auto os=NSProcessInfo.processInfo.operatingSystemVersion;
    NSString *model=mac::family(h);
    if(m && *m->screen){
        NSString *size=@(m->screen);
        if(LWEnglish())size=[size stringByReplacingOccurrencesOfString:@" 英寸" withString:@"-inch"];
        model=[model stringByAppendingFormat:@"  ·  %@",size];
    }
    if(!h.model.empty())model=[model stringByAppendingFormat:@"  ·  %@",@(h.model.c_str())];
    auto core=[](unsigned n,NSString *type){
        return n?[NSString stringWithFormat:LW(@"%u 核 %@",@"%u-core %@"),n,type]:[type stringByAppendingString:LW(@" 核数未知",@" core count unknown")];
    };
    auto mem=h.gib?[NSString stringWithFormat:LW(@"%u GB 统一内存",@"%u GB unified memory"),h.gib]:LW(@"内存未知",@"Memory unknown");
    auto spec=[NSString stringWithFormat:@"%@    /    %@    /    %@    /    %@",mac::chip(h),core(h.cpu,@"CPU"),core(h.gpu,@"GPU"),mem];
    auto version=[NSString stringWithFormat:@"macOS %ld.%ld.%ld",(long)os.majorVersion,(long)os.minorVersion,(long)os.patchVersion];
    auto fx=!h.metal?LW(@"Metal 不可用",@"Metal unavailable"):h.fx?LW(@"支持 MetalFX 空间放大",@"MetalFX spatial upscaling supported"):LW(@"仅普通缩放",@"Standard scaling only");
    auto display=h.panel.width?[NSString stringWithFormat:@"%@  %u × %u",h.panel.builtin?LW(@"内建主屏",@"Built-in display"):LW(@"外接主屏",@"External display"),h.panel.width,h.panel.height]:LW(@"主屏原生尺寸未知",@"Native resolution unknown");
    label(_canvas,model,margin,120,611,32,20,NSFontWeightSemibold);
    label(_canvas,version,645,121,167,30,13,NSFontWeightMedium,muted).alignment=NSTextAlignmentRight;
    label(_canvas,spec,margin,155,inner,26,14,NSFontWeightMedium);
    label(_canvas,[NSString stringWithFormat:@"%@    /    %@",display,fx],margin,182,inner,25,13,NSFontWeightRegular,muted);
    stripe(_canvas,220);
    auto verdict=mac::assessment(a.tier);
    bool warn=!(a.tier==Tier::MinimumTarget||a.tier==Tier::Reference||a.tier==Tier::Comparable||a.tier==Tier::Headroom);
    auto tone=warn?0xffbd82:aqua;
    icon(_canvas,warn?@"exclamationmark.circle":@"checkmark.circle",margin,248,16,tone);
    label(_canvas,verdict,margin+33,232,370,32,16,NSFontWeightSemibold,tone);
    auto rec=h.metal?[NSString stringWithFormat:LW(@"建议  %@  ·  %@  ·  1×  ·  30 FPS",@"Suggested  %@  ·  %@  ·  1×  ·  30 FPS"),a.initialOutput==3?@"1440p":@"1080p",h.fx?@"MetalFX":LW(@"普通缩放",@"Standard scaling")]:LW(@"启动前请先检查运行环境",@"Check the runtime before starting.");
    label(_canvas,rec,407,232,405,32,15,NSFontWeightSemibold).alignment=NSTextAlignmentRight;
    auto note=!h.metal?LW(@"请在本机图形会话中重新检查 Metal 支持。",@"Check Metal support again from the desktop on this Mac."):
        !h.fx?LW(@"内屏 1440p 需要 MetalFX。普通缩放模式还没有实机性能数据。",@"Built-in 1440p requires MetalFX. Performance with standard scaling has yet to be tested."):
        a.tier==Tier::MinimumTarget?LW(@"建议先用 1080p、原始 1× 和 30 FPS。城区驾驶表现及首次编译耗时仍需在 M1 上验证。",@"Start at 1080p, 1× and 30 FPS. City driving and first-time shader compilation still need testing on M1."):
        !a.panelAvailable?LW(@"当前主屏不符合内屏 1440p 条件。优先选 1080p，也可手动试用 Retina。",@"Built-in 1440p is unavailable on the current main display. Start at 1080p or try Retina."):
        a.initialOutput!=3?LW(@"本机可以选择内屏 1440p。建议先在 1080p 测试城区驾驶时的帧率和温度。",@"Built-in 1440p is available. Try 1080p first and check frame rate and temperature while driving in the city."):
        LW(@"当前主屏满足内屏 1440p 条件。切换屏幕后可在游戏中按 F7 确认输出。",@"Built-in 1440p is available. If you switch displays, press F7 in the game to check the output resolution.");
    [self hint:note y:282 warn:NO];
    stripe(_canvas,308);
    auto column=[&](CGFloat x,NSString *title,NSString *hw,NSString *evidence){
        label(_canvas,title,x,325,236,22,13,NSFontWeightMedium,muted);
        label(_canvas,hw,x,351,236,30,16.5,NSFontWeightSemibold);
        label(_canvas,evidence,x,385,236,22,12.5,NSFontWeightRegular,muted);
    };
    column(margin,LW(@"最低配置（待实测）",@"Minimum target (untested)"),LW(@"M1  ·  7 核 GPU 起  ·  8 GB",@"M1  ·  7+ GPU cores  ·  8 GB"),LW(@"1080p MetalFX，目标 30 FPS",@"1080p MetalFX, 30 FPS target"));
    fillSeparator(_canvas,271,331,70);
    column(303,LW(@"参考机型",@"Reference Mac"),LW(@"M2  ·  8 核 GPU  ·  8 GB",@"M2  ·  8 GPU cores  ·  8 GB"),LW(@"1440p MetalFX，原生 30 FPS",@"1440p MetalFX, native 30 FPS"));
    fillSeparator(_canvas,542,331,70);
    column(574,LW(@"推荐配置（推估）",@"Recommended (estimated)"),LW(@"M2 同级或更高  ·  16 GB 起",@"M2 or better  ·  16 GB+"),LW(@"为系统与后台应用预留内存",@"More memory for macOS and apps"));
    [self hint:LW(@"需要 Apple 芯片和 macOS 27.2 或更高版本。本次核验设备为 M2，系统构建号为 26B131。",@"Requires Apple silicon and macOS 27.2 or later. Checked on M2 with build 26B131.") y:444 warn:NO];
}
