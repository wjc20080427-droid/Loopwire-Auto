#import <AppKit/AppKit.h>
#include "Language.hpp"
#include "backend/Import.hpp"
#include "Appearance.hpp"
#include <algorithm>
#include "models/Probe.hpp"

static NSUserDefaults *prefs(){
    static NSUserDefaults *p=[[NSUserDefaults alloc] initWithSuiteName:@"app.loopwire.auto.preferences"];
    return p;
}
static NSString *joinPath(NSString *root,NSString *rel){return [root stringByAppendingPathComponent:rel];}
static NSString *supportDirectory(BOOL create) {
    using launch::profile::Handle;
    NSString *failure = LW(@"无法使用本机的应用支持目录。请检查账户权限和可用空间。",
                           @"Cannot access Application Support. Check your account permissions and available space.");
    Handle home(rt::detail::openDirectory(NSHomeDirectory()));
    if (home.fd < 0) return failure;
    auto child = [&](int parent, const char *name) -> int {
        constexpr int flags = O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC;
        int dir = openat(parent, name, flags);
        if (dir < 0 && create && errno == ENOENT) {
            if (mkdirat(parent,name,0700) != 0 && errno != EEXIST) return -1;
            dir = openat(parent,name,flags);
        }
        struct stat s{};
        if (dir >= 0 && (fstat(dir,&s) || s.st_uid != geteuid() || (s.st_flags & SF_DATALESS))) {
            close(dir);
            return -1;
        }
        return dir;
    };
    Handle lib(child(home.fd,"Library"));
    if (lib.fd < 0) return failure;
    Handle support(child(lib.fd,"Application Support"));
    return support.fd < 0 ? failure : nil;
}

static NSArray *fpsValues(){return @[@30,@35,@40,@45,@50,@60];}
static NSArray *fpsNames(){return @[@"30",@"35",@"40",@"45",@"50",@"60"];}
static NSArray *outputNames(){return @[LW(@"内屏 1440p",@"Built-in 1440p"),@"1080p",@"Retina"];}
static NSArray *hudNames(){return @[LW(@"关闭",@"Off"),LW(@"仅 FPS",@"FPS only"),LW(@"详细",@"Detailed")];}
static NSArray *lightNames(){return @[LW(@"原色",@"Original"),@"+1",@"+2",@"+3"];}
static NSString *percent(NSInteger v){return [NSString stringWithFormat:@"%ld%%",(long)v];}
static NSRect frame(CGFloat x,CGFloat y,CGFloat w,CGFloat h){return NSMakeRect(x,y,w,h);}

static NSTextField *label(NSView *p,NSString *s,CGFloat x,CGFloat y,CGFloat w,CGFloat h,
                          CGFloat pt,NSFontWeight weight=NSFontWeightRegular,unsigned color=white){
    auto t=[NSTextField labelWithString:s?:@""];
    t.font=font(pt,weight); t.textColor=rgb(color); t.lineBreakMode=NSLineBreakByTruncatingTail;
    t.maximumNumberOfLines=1;
    t.frame=frame(x,y+round((h-t.intrinsicContentSize.height)*.5),w,t.intrinsicContentSize.height);
    [p addSubview:t];return t;
}
static void icon(NSView *p,NSString *name,CGFloat x,CGFloat y,CGFloat pt,unsigned color=aqua){
    auto v=[[NSImageView alloc]initWithFrame:frame(x,y-12,24,24)];
    v.image=symbol(name,pt,rgb(color));v.contentTintColor=rgb(color);
    [v setAccessibilityElement:NO];[p addSubview:v];
}
static void stripe(NSView *p,CGFloat y,CGFloat x=margin,CGFloat w=inner){
    auto v=[[Surface alloc]initWithFrame:frame(x,y,w,1)]; v.wantsLayer=YES;v.layer.backgroundColor=rgb(white,.09).CGColor;[p addSubview:v];
}

static void fillSeparator(NSView *p,CGFloat x,CGFloat y,CGFloat h){
    auto v=[[Surface alloc]initWithFrame:frame(x,y,1,h)];v.wantsLayer=YES;v.layer.backgroundColor=rgb(white,.11).CGColor;[p addSubview:v];
}
enum Page : NSInteger {Home,Video,Thermal,Audio,Files,Shortcuts,Quick,Machine,Bindings};
@interface Launcher : NSObject<NSApplicationDelegate,NSWindowDelegate> {
    mac::Hardware _hardware;
    std::atomic_bool _cancelImport;
}
@property(strong) NSWindow *window;
@property(strong) Canvas *canvas;

@property(copy) NSString *root,*media,*failure,*note;
@property(copy) NSDictionary *config,*favorite,*snapshot;
@property(strong) Button *play;
@property(strong) NSMutableDictionary<NSString*,NSTextField*> *values;
@property(strong) id monitor;
@property Page page,returnPage;
@property(copy) NSDictionary *bindings;
@property(strong) NSMutableDictionary *draft;
@property(copy) NSString *capture,*bindingError,*conflict;
@property BOOL needsMedia,importing,checking,launching,testing,autoOutput,favoriteAuto,snapshotAuto;
@property NSInteger percentDone;
@property pid_t player;
@property NSUInteger epoch,quickRow;
@property(strong) dispatch_queue_t checks;
-(void)refresh;
-(void)rebuildMenu;
-(void)switchLanguage:(id)sender;
-(BOOL)keys:(NSEvent*)event;
-(void)build;
-(void)showPage:(Page)p;
-(void)verify;
-(void)start:(id)sender;
@end
@implementation Launcher
-(BOOL)applicationShouldHandleReopen:(NSApplication*)sender hasVisibleWindows:(BOOL)visible{
    if(_launching){
        // Reopening from Finder or the Dock must never create a second game.
        if(_player>0)[[NSRunningApplication runningApplicationWithProcessIdentifier:_player] activateWithOptions:0];
        return NO;
    }
    if(!visible)[_window makeKeyAndOrderFront:nil];
    return YES;
}
-(BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)sender{return YES;}
-(BOOL)windowShouldClose:(id)sender{return !_launching&&!_importing;}
-(NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication*)sender{return (_launching||_importing)?NSTerminateCancel:NSTerminateNow;}
-(void)applicationWillTerminate:(NSNotification*)notification{if(!_testing)[prefs() synchronize];}
-(void)windowWillClose:(NSNotification*)n{if(_monitor){[NSEvent removeMonitor:_monitor];_monitor=nil;}}
-(instancetype)init{
    if((self=[super init])){_hardware=mac::probe();_cancelImport=false;}
    return self;
}
-(NSDictionary*)runtimeOptions{return mac::options(_hardware,_config,_autoOutput);}
-(NSInteger)v:(NSString*)key{return [[self runtimeOptions][key] integerValue];}
-(void)applicationDidChangeScreenParameters:(NSNotification*)note{
    if(!_canvas || _launching || _testing)return;
    auto previous=rt::storageRoot(_root,[self runtimeOptions]);
    _hardware.panel=mac::mainPanel();
    if(_root&&![previous isEqual:rt::storageRoot(_root,[self runtimeOptions])])[self verify];
    else [self refresh];
}
-(Button*)button:(NSString*)title glyph:(NSString*)glyph style:(WDStyle)style rect:(NSRect)rect action:(SEL)action{
    Button *b=[[Button alloc]initWithFrame:rect];
    b.title=title;b.glyph=glyph;b.style=style;b.bordered=NO;b.target=self;b.action=action;
    b.focusRingType=NSFocusRingTypeNone;
    [b setButtonType:NSButtonTypeMomentaryChange];b.font=font(13);
    if(title.length)[b setAccessibilityLabel:title];
    [_canvas addSubview:b];return b;
}
-(Button*)nav:(NSString*)title icon:(NSString*)glyph style:(WDStyle)style rect:(NSRect)rect page:(Page)p{
    auto b=[self button:title glyph:glyph style:style rect:rect action:@selector(navigate:)];
    b.tag=p;return b;
}
-(void)save{
    if(!_testing){
        NSMutableDictionary *saved=[_config mutableCopy];saved[@"autoOutput"]=@(_autoOutput);
        [prefs() setObject:saved forKey:@"Options"];
    }
}
-(void)apply:(NSDictionary*)options automatic:(BOOL)automatic{
    auto old=rt::storageRoot(_root,[self runtimeOptions]);
    _autoOutput=automatic;_config=rt::normalized(options);
    [self save];
    if(!_testing && _root && ![old isEqual:rt::storageRoot(_root,[self runtimeOptions])])[self verify];
    else [self refresh];
}
-(void)change:(NSString*)key number:(NSInteger)n{
    _note=nil;NSMutableDictionary *p=[_config mutableCopy];p[key]=@(n);
    BOOL automatic=_autoOutput;
    if([key isEqual:@"output"])automatic=NO;
    if([self v:@"output"]==1 && [_config[@"output"] integerValue]==3 &&
       [@[@"render",@"fullscreen",@"metalfx",@"size"] containsObject:key]){
        // Editing a 1080p-only setting pins this output, just like selecting it.
        p=[[self runtimeOptions] mutableCopy];p[key]=@(n);automatic=NO;
    }
    [self apply:p automatic:automatic];
}
-(void)segmentChanged:(NSSegmentedControl*)s{
    if(s.selectedSegment<0 || !s.enabled || ![s isEnabledForSegment:s.selectedSegment])return;
    NSString *key=s.identifier;
    NSInteger n=s.selectedSegment;
    if([key isEqual:@"tabs"]){[self showPage:(Page)(n+1)];return;}
    if([key isEqual:@"output"])n=[rt::outputOrder()[n] integerValue];
    if([key isEqual:@"fps"])n=[fpsValues()[n] integerValue];
    [self change:key number:n];
}
-(void)toggle:(NSSwitch*)s{[self change:s.identifier number:s.state==NSControlStateValueOn];}
-(void)slide:(NSSlider*)s{
    NSMutableDictionary *p=[_config mutableCopy];p[s.identifier]=@(lround(s.doubleValue));_config=rt::normalized(p);
    _values[s.identifier].stringValue=percent([self v:s.identifier]);[self save];
}
-(void)row:(NSString*)name symbol:(NSString*)glyph y:(CGFloat)y{
    icon(_canvas,glyph,margin,y,15);
    label(_canvas,name,margin+33,y-13,185,26,14,NSFontWeightMedium);
}
-(NSSegmentedControl*)seg:(NSString*)key name:(NSString*)name labels:(NSArray*)labels x:(CGFloat)x y:(CGFloat)y width:(CGFloat)w enabled:(BOOL)enabled{
    auto s=[NSSegmentedControl segmentedControlWithLabels:labels trackingMode:NSSegmentSwitchTrackingSelectOne target:self action:@selector(segmentChanged:)];
    s.segmentStyle=NSSegmentStyleRounded;s.controlSize=NSControlSizeLarge;s.font=font(13,NSFontWeightMedium);
    s.segmentDistribution=NSSegmentDistributionFillEqually;
    s.selectedSegmentBezelColor=rgb(0x247275);
    CGFloat h=s.intrinsicContentSize.height;
    s.frame=frame(x,round(y-h/2),w,h);s.identifier=key;
    NSInteger n=[self v:key];
    if([key isEqual:@"output"])n=[rt::outputOrder() indexOfObject:@(n)];
    if([key isEqual:@"fps"])n=[fpsValues() indexOfObject:@(n)];
    if([key isEqual:@"tabs"])n=(NSInteger)_page-1;

    s.selectedSegment=n;s.enabled=enabled;
    if([key isEqual:@"output"]&&!mac::advise(_hardware).panelAvailable){
        [s setEnabled:NO forSegment:0];
        [s setToolTip:_hardware.fx?LW(@"此档需主显示器为原生宽度 2560、高度至少 1440 像素的内屏。",@"Requires a built-in main display 2560 pixels wide and at least 1440 pixels tall."):LW(@"此档需 MetalFX 空间放大。",@"Requires MetalFX spatial upscaling.") forSegment:0];
    }
    [s setAccessibilityLabel:name];[_canvas addSubview:s];return s;
}
-(void)choice:(NSString*)key name:(NSString*)name icon:(NSString*)glyph labels:(NSArray*)labels y:(CGFloat)y enabled:(BOOL)on{
    [self row:name symbol:glyph y:y];
    [self seg:key name:name labels:labels x:292 y:y width:W-margin-292 enabled:on];
}
-(void)flag:(NSString*)key name:(NSString*)name icon:(NSString*)glyph y:(CGFloat)y hint:(NSString*)hint enabled:(BOOL)on{
    [self row:name symbol:glyph y:y];
    auto s=[NSSwitch new];s.controlSize=NSControlSizeRegular;[s sizeToFit];
    s.frameOrigin=NSMakePoint(W-margin-s.frame.size.width,round(y-s.frame.size.height/2));
    s.enabled=on;s.identifier=key;s.state=([self v:key]&&(![key isEqual:@"adaptive"]||[self v:@"fps"]>30))?NSControlStateValueOn:NSControlStateValueOff;
    s.target=self;s.action=@selector(toggle:);[s setAccessibilityLabel:name];[_canvas addSubview:s];
    label(_canvas,hint,240,y-12,510,24,12.5,NSFontWeightRegular,muted);
}
-(void)slider:(NSString*)key name:(NSString*)name icon:(NSString*)glyph y:(CGFloat)y low:(int)lo high:(int)hi enabled:(BOOL)on{
    [self row:name symbol:glyph y:y];
    auto s=[NSSlider sliderWithValue:[self v:key] minValue:lo maxValue:hi target:self action:@selector(slide:)];
    s.frame=frame(292,y-12,450,24);s.continuous=YES;s.enabled=on;s.identifier=key;s.trackFillColor=rgb(aqua);
    [s setAccessibilityLabel:name];[_canvas addSubview:s];
    auto t=label(_canvas,on?percent([self v:key]):LW(@"未启用",@"Disabled"),744,y-13,68,26,13,NSFontWeightMedium,on?aqua:muted);
    t.alignment=NSTextAlignmentRight;_values[key]=t;
}
-(void)launchAt:(CGFloat)x top:(CGFloat)y{
    NSString *t=_importing?[NSString stringWithFormat:LW(@"导入中  %ld%%",@"Import  %ld%%"),(long)_percentDone]:_needsMedia?LW(@"选择游戏文件",@"Choose Files"):_launching?LW(@"启动中…",@"Starting…"):_checking?LW(@"检查中…",@"Checking…"):_failure?LW(@"重新检查",@"Recheck"):LW(@"启动游戏",@"Play");
    _play=[self button:t glyph:_needsMedia?@"folder":_failure?@"arrow.clockwise":@"play.fill" style:Primary rect:frame(x,y,180,48) action:@selector(start:)];
    _play.enabled=!_checking&&!_launching;
    _play.keyEquivalent=@"\r";_play.keyEquivalentModifierMask=0;
    _play.toolTip=_failure?:LW(@"按回车键启动当前配置",@"Press Return to play with these settings");
}
-(NSString*)scaling{
    if(![self v:@"metalfx"])return LW(@"普通缩放",@"Standard");
    if([self v:@"output"]==1 && [self v:@"render"]!=0)return LW(@"普通缩放",@"Standard");
    return [self v:@"output"]==2?LW(@"按需 MetalFX",@"Auto MetalFX"):@"MetalFX";
}
-(NSString*)summary{
    int out=int([self v:@"output"]);
    NSString *size=out==3?@"1440p":out==1?@"1080p":@"Retina";
    NSString *scale=[self scaling];
    return [NSString stringWithFormat:@"%@  ·  %@  ·  %@  ·  %ld FPS",[self v:@"fullscreen"]?LW(@"全屏",@"Full Screen"):LW(@"窗口",@"Windowed"),size,scale,(long)[self v:@"fps"]];
}
-(NSString*)rate{
    NSInteger n=[self v:@"fps"];
    return [NSString stringWithFormat:@"%@ %ld FPS",n==30?LW(@"原生",@"Native"):[self v:@"adaptive"]?LW(@"自适应",@"Adaptive"):LW(@"上限",@"Cap"),(long)n];
}
-(NSString*)languageTitle{return LW(@"English",@"简体中文");}
-(void)switchLanguage:(id)sender{
    if(_launching || _importing || _capture)return;
    LWSetEnglish(!LWEnglish());
    _failure=nil;_note=nil;_bindingError=nil;
    if(_testing){[self refresh];return;}
    [prefs() setObject:LW(@"zh-Hans",@"en") forKey:@"Language"];
    [self rebuildMenu];
    [self verify];
}
-(void)home{
    auto language=[self button:[self languageTitle] glyph:@"globe" style:Glass
                           rect:frame(W-220,18,104,37) action:@selector(switchLanguage:)];
    language.identifier=@"language";
    language.toolTip=LW(@"Switch to English",@"切换到简体中文");
    [self launchAt:margin-1 top:183];
    auto info=_needsMedia?LW(@"等待导入",@"Setup"):_checking?LW(@"正在检查…",@"Checking…"):_failure?LW(@"检查环境",@"Check setup"):LW(@"已就绪",@"Ready");
    NSString *sign=_failure?@"exclamationmark.circle.fill":_checking?@"clock":@"checkmark.circle.fill";
    icon(_canvas,sign,225,207,_checking||_failure?13:8,_failure?0xffbb78:_checking?muted:0x80e0b6);
    auto st=[self nav:info icon:nil style:Plain rect:frame(246,192,_failure?102:_checking?90:60,30) page:Files];
    st.toolTip=_failure?:LW(@"检查运行环境和游戏文件",@"Check the runtime and game files");
    for(int i=0;i<2;i++){
        auto b=[self nav:@"" icon:i?@"folder":@"keyboard" style:Glass rect:frame(W-109+i*44,18,37,37) page:i?Files:Shortcuts];
        b.toolTip=i?LW(@"本机数据",@"Local Data"):LW(@"按键说明",@"Shortcuts");[b setAccessibilityLabel:b.toolTip];
    }
    label(_canvas,LW(@"当前状态",@"Current Setup"),margin-1,289,185,34,19,NSFontWeightSemibold);
    auto more=[self nav:LW(@"画面设置",@"Graphics") icon:@"slider.horizontal.3" style:Soft rect:frame(W-margin-119,288,120,36) page:Video];
    more.toolTip=LW(@"画面、性能、操控和本机数据  ⌘,",@"Graphics, performance, controls and files  ⌘,");
    NSInteger out=[self v:@"output"];
    auto mode=out==3?LW(@"内屏 1440p",@"Built-in 1440p"):out==1?@"1080p":@"Retina";
    NSString *scale=[self scaling];
    NSString *sync=[self v:@"vsync"]?LW(@"垂直同步开启",@"VSync on"):LW(@"垂直同步关闭",@"VSync off");
    auto captions=@[LW(@"帧率模式",@"Frame Rate"),LW(@"分辨率模式",@"Resolution"),LW(@"本机配置",@"This Mac")];
    auto names=@[[self rate],mode,mac::chip(_hardware)];
    auto details=@[sync,[NSString stringWithFormat:@"%@  ·  %@",scale,[self v:@"fullscreen"]?LW(@"全屏",@"Full Screen"):LW(@"窗口",@"Windowed")],mac::machine(_hardware)];
    auto images=@[@"speedometer",@"display",[mac::family(_hardware) hasPrefix:@"MacBook"]?@"laptopcomputer":@"desktopcomputer"];
    for(int i=0;i<3;i++){
        CGFloat x=margin+i*271;
        if(i)fillSeparator(_canvas,x-32,354,91);
        icon(_canvas,images[i],x-3,365,14);
        label(_canvas,captions[i],x+25,352,105,26,13,NSFontWeightMedium,muted);
        label(_canvas,names[i],x-2,384,226,32,23,NSFontWeightSemibold);
        label(_canvas,details[i],x-1,421,235,25,13,NSFontWeightRegular,muted);
    }
    auto advice=[self nav:LW(@"配置建议",@"Specs") icon:@"info.circle" style:Accent rect:frame(710,348,103,34) page:Machine];
    advice.toolTip=LW(@"查看本机检测结果、最低实测配置和推荐配置",@"View hardware, tested settings and recommendations");
    stripe(_canvas,479);
    [self nav:LW(@"快捷设置",@"Quick Menu") icon:@"F7" style:Keycap rect:frame(margin-2,500,102,34) page:Quick];
    [self button:LW(@"性能浮窗",@"Overlay") glyph:@"F8" style:Keycap rect:frame(margin+113,500,98,34) action:@selector(hud:)];
    if(_note.length||_failure.length){
        auto t=label(_canvas,_failure?:_note,244,500,570,34,12,NSFontWeightMedium,_failure?0xffb976:aqua);
        t.alignment=NSTextAlignmentRight;t.toolTip=t.stringValue;
    }else{
        [self nav:LW(@"性能与温控",@"Performance") icon:@"gauge.with.dots.needle.33percent" style:Plain rect:frame(574,500,120,34) page:Thermal];
        [self nav:LW(@"操控与声音",@"Input & Audio") icon:@"gamecontroller" style:Plain rect:frame(703,500,120,34) page:Audio];
    }
}
-(void)details{
    [self nav:LW(@"返回首页",@"Home") icon:@"chevron.left" style:Back rect:frame(margin-1,49,112,36) page:Home];
    if(_page>=Video&&_page<=Files)
        [self seg:@"tabs" name:LW(@"设置分类",@"Settings") labels:@[LW(@"画面设置",@"Graphics"),LW(@"性能与温控",@"Performance"),LW(@"操控与声音",@"Input & Audio"),LW(@"本机数据",@"Local Data")] x:205 y:67 width:inner-173 enabled:!_importing];
    else label(_canvas,_page==Machine?LW(@"本机与配置建议",@"Mac & Recommendations"):_page==Shortcuts?LW(@"按键说明",@"Shortcuts"):LW(@"快捷设置",@"Quick Menu"),176,42,310,48,20,NSFontWeightSemibold);
    stripe(_canvas,104);
    stripe(_canvas,478);
    if(_page==Quick){
        [self button:LW(@"还原此次调整",@"Undo Changes") glyph:@"arrow.uturn.backward" style:Plain rect:frame(25,497,142,36) action:@selector(reset:)];
        [self nav:LW(@"完成",@"Done") icon:@"checkmark" style:Soft rect:frame(W-margin-108,496,108,39) page:Home];
    }else{
        if(_page==Machine){
            [self nav:LW(@"画面设置",@"Graphics") icon:@"slider.horizontal.3" style:Soft rect:frame(margin,498,119,36) page:Video];
        }else if(_page!=Files&&_page!=Shortcuts){
            [self button:LW(@"恢复默认",@"Defaults") glyph:@"arrow.counterclockwise" style:Plain rect:frame(18,498,110,36) action:@selector(reset:)];
            [self button:LW(@"收藏",@"Saved") glyph:_favorite?@"bookmark.fill":@"bookmark" style:Plain rect:frame(130,498,80,36) action:@selector(favorites:)];
        }
        auto msg=_needsMedia?LW(@"选择一次，下次自动识别",@"Choose once. Remembered next time."):_checking?LW(@"正在自动配置…",@"Setting up…"):_failure?LW(@"检查失败，点击重新检查",@"Check failed. Try again."):_note?:[self summary];
        auto t=label(_canvas,msg,226,497,375,38,12.5,NSFontWeightMedium,_failure?0xffbb78:muted);
        t.toolTip=_failure?:LW(@"修改自动保存，启动游戏时生效。",@"Changes are saved automatically and applied at launch.");t.alignment=NSTextAlignmentRight;
        [self launchAt:W-margin-179 top:492];
    }
}
-(void)hint:(NSString*)s y:(int)y warn:(BOOL)warn{
    auto t=label(_canvas,s,margin,y-12,inner,24,12.5,NSFontWeightRegular,warn?0xffbd82:muted);t.toolTip=s;
}
#include "models/InfoPage.inc"
-(void)video{
    BOOL panel=[self v:@"output"]==3, full=[self v:@"fullscreen"];
    [self choice:@"output" name:LW(@"输出分辨率",@"Output resolution") icon:@"display" labels:outputNames() y:134 enabled:YES];
    [self choice:@"fps" name:LW(@"帧率上限",@"Frame rate limit") icon:@"speedometer" labels:fpsNames() y:178 enabled:YES];
    [self choice:@"brightness" name:LW(@"暗部提亮",@"Shadow boost") icon:@"sun.max" labels:lightNames() y:222 enabled:YES];
    [self choice:@"fullscreen" name:LW(@"显示模式",@"Display mode") icon:@"rectangle.expand.vertical" labels:@[LW(@"窗口",@"Windowed"),LW(@"全屏",@"Full Screen")] y:266 enabled:!panel];
    CGFloat y=310;
    if(!full){
        [self choice:@"size" name:LW(@"窗口尺寸",@"Window size") icon:@"macwindow" labels:@[@"960 × 540",@"1280 × 720",@"1600 × 900",@"1920 × 1080"] y:y enabled:YES];
        y+=43;
    }
    [self choice:@"render" name:LW(@"内部渲染",@"Render scale") icon:@"square.3.layers.3d" labels:@[LW(@"原始 1×",@"Original 1×"),LW(@"横向 2×",@"Horizontal 2×"),LW(@"双轴 2×",@"Both axes 2×")] y:y enabled:!panel];
    BOOL skip=[self v:@"output"]==1 && [self v:@"render"]!=0 && [self v:@"metalfx"];
    [self flag:@"metalfx" name:LW(@"MetalFX 空间放大",@"MetalFX upscaling") icon:@"viewfinder" y:y+43
          hint:!_hardware.fx?LW(@"本机未检测到空间放大支持，使用普通缩放。",@"MetalFX is unavailable. Standard scaling is active."):panel?LW(@"内屏 1440p 固定全屏、1× 渲染和 MetalFX。",@"Built-in 1440p uses full screen, 1× rendering and MetalFX."):skip?LW(@"当前倍率超过 1080p 宽度，MetalFX 将跳过。",@"MetalFX is skipped when the render width exceeds 1920 pixels."):LW(@"仅在需要放大画面时生效。",@"Only used when the image needs upscaling.") enabled:!panel&&_hardware.fx];
    [self flag:@"fxaa" name:LW(@"FXAA 抗锯齿",@"FXAA anti-aliasing") icon:@"circle.lefthalf.filled" y:y+83 hint:LW(@"减少边缘锯齿，细节可能稍微变柔和。",@"Smooths jagged edges and may soften fine detail.") enabled:YES];
    if(full){
        BOOL heavy=[self v:@"render"]!=0||[self v:@"fps"]>=40;
        [self hint:!mac::advise(_hardware).panelAvailable?LW(@"内屏档需要原生宽 2560、高至少 1440 像素的内建主屏及 MetalFX。可在首页查看「配置建议」。",@"Built-in mode needs MetalFX and a 2560-pixel-wide main panel at least 1440 pixels tall. See Specs on Home."):heavy?LW(@"高帧率或高倍率会增加 GPU 负载，这台 Mac 建议使用 1×、30 FPS。",@"Higher rates and scales increase GPU load. We suggest 1× and 30 FPS on this Mac."):LW(@"设置自动保存。35 FPS 及以上可在「性能与温控」中开启自适应降档。",@"Changes save automatically. At 35 FPS or above, Performance offers adaptive limits.") y:449 warn:heavy];
    }
}
-(void)thermal{
    NSInteger fps=[self v:@"fps"];
    [self flag:@"adaptive" name:LW(@"自适应降档",@"Adaptive frame limit") icon:@"thermometer.medium" y:140
          hint:fps==30?LW(@"原生 30 FPS 不需要降档，选择 35 FPS 及以上可调。",@"Select 35 FPS or above to use an adaptive limit."):LW(@"温度读数达到 95°C 持续 4 秒后降档，降温后逐档恢复。",@"Lowers the limit after 4 seconds at 95°C. Restores it in steps as the Mac cools.") enabled:fps>30];
    [self flag:@"vsync" name:LW(@"垂直同步",@"VSync") icon:@"rectangle.2.swap" y:191 hint:LW(@"同步显示器刷新，减少画面撕裂。",@"Matches display refreshes to reduce tearing.") enabled:YES];
    stripe(_canvas,224);
    [self choice:@"hud" name:LW(@"性能浮窗",@"Overlay") icon:@"chart.bar" labels:hudNames() y:263 enabled:YES];
    [self choice:@"hudRight" name:LW(@"浮窗位置",@"Overlay position") icon:@"rectangle.inset.filled" labels:@[LW(@"左上角",@"Top left"),LW(@"右上角",@"Top right")] y:316 enabled:[self v:@"hud"]!=0];
    [self hint:LW(@"按 F8 切换浮窗。详细模式显示本机负载、芯片温度和整机功耗。温度不可用时显示系统热状态。",@"F8 cycles the overlay. Detailed view shows load, temperature or thermal status, and estimated system power.") y:358 warn:NO];
    stripe(_canvas,388);
    icon(_canvas,@"checkmark.shield",margin,429,17);
    label(_canvas,LW(@"温控保护",@"Heat protection"),margin+33,413,135,32,14,NSFontWeightMedium);
    label(_canvas,LW(@"可读取温度时 97°C 预警。达到 99°C 或系统热压力严重时降至 30 FPS。",@"Warning at 97°C. At 99°C or severe thermal pressure, the limit drops to 30 FPS."),240,412,570,35,13,NSFontWeightRegular,muted);
}
-(void)audio{
    NSInteger mode=[self v:@"input"];
    [self choice:@"input" name:LW(@"输入方式",@"Input mode") icon:@"keyboard" labels:@[LW(@"键盘与手柄",@"Keyboard + pad"),LW(@"键鼠与手柄",@"Keyboard, mouse + pad"),LW(@"仅手柄",@"Controller only")] y:141 enabled:YES];
    NSString *help=mode==2?LW(@"仅手柄模式会保留已保存的键位，游戏中不启用键盘。",@"Your bindings stay saved. Keyboard input is off in controller mode."):
        mode==1?LW(@"鼠标控制视角，右键瞄准、左键射击。键盘按键可以自定义。",@"Move the mouse to look. Right-click to aim and left-click to fire."):
        [_bindings isEqual:keys::defaults()]?LW(@"使用默认键位。可以修改移动、视角、互动和菜单等按键。",@"Default bindings. Customize movement, camera, actions and menus."):LW(@"已使用自定义键位。可以在按键说明中查看当前设置。",@"Custom bindings active. See Shortcuts for the current layout.");
    label(_canvas,help,margin,171,607,30,12.5,NSFontWeightRegular,mode==2?0xffbd82:muted);
    [self nav:LW(@"键位设置",@"Key Bindings") icon:@"keyboard" style:Soft rect:frame(676,169,136,34) page:Bindings];
    [self slider:@"sensitivity" name:LW(@"鼠标灵敏度",@"Mouse sensitivity") icon:@"computermouse" y:235 low:25 high:300 enabled:mode==1];
    [self flag:@"vibration" name:LW(@"手柄振动",@"Controller vibration") icon:@"gamecontroller" y:293 hint:LW(@"使用手柄时接收振动反馈。",@"Enable vibration on supported controllers.") enabled:YES];
    stripe(_canvas,335);
    [self slider:@"volume" name:LW(@"游戏音量",@"Game volume") icon:@"speaker.wave.2" y:373 low:0 high:100 enabled:YES];
    [self flag:@"quiet" name:LW(@"后台静音",@"Mute in background") icon:@"speaker.slash" y:432 hint:LW(@"切换到其他应用时关闭游戏声音。",@"Mute the game when you switch to another app.") enabled:YES];
}
-(void)files{
    BOOL ok=!_failure&&!_checking;
    icon(_canvas,ok?@"checkmark.circle.fill":_failure?@"exclamationmark.circle.fill":@"clock",margin,138,16,ok?0x80e0b6:_failure?0xffb976:muted);
    label(_canvas,_importing?(_percentDone>=85?LW(@"正在校验两张盘…",@"Verifying images…"):LW(@"正在准备本机游戏文件…",@"Preparing game files…")):_checking?LW(@"正在检查…",@"Checking…"):_needsMedia?LW(@"导入游戏文件",@"Import game files"):_failure?LW(@"无法完成检查",@"Check failed"):LW(@"游戏文件与运行环境已就绪",@"Runtime and game files are ready"),margin+34,121,580,34,15,NSFontWeightSemibold).identifier=@"files.status";
    auto detail=[[_failure componentsSeparatedByCharactersInSet:NSCharacterSet.newlineCharacterSet] componentsJoinedByString:@" "];
    auto t=label(_canvas,_importing?LW(@"请保持启动器开启，完成后会自动返回首页。",@"Keep this window open. Home will appear when ready."):detail?:@"",margin+34,155,735,24,12,NSFontWeightRegular,0xffbd82);
    t.identifier=@"files.detail";t.toolTip=t.stringValue;
    if(_importing){
        auto cancel=[self button:_cancelImport.load()?LW(@"取消中…",@"Stopping…"):LW(@"取消导入",@"Cancel") glyph:@"xmark" style:Soft rect:frame(690,120,122,34) action:@selector(cancelSetup:)];
        cancel.enabled=!_cancelImport.load()&&_percentDone<99;
    }else if(_media){
        auto retry=[self button:LW(@"重新检查",@"Recheck") glyph:@"arrow.clockwise" style:Soft rect:frame(697,120,115,34) action:@selector(verifyAction:)];
        retry.enabled=!_checking;
    }
    [self row:LW(@"游戏文件",@"Game files") symbol:@"doc.on.doc" y:199];
    auto location=_media.stringByAbbreviatingWithTildeInPath?:LW(@"00007000.zip、文件夹或 ISO",@"00007000.zip, folder or ISO");
    auto value=label(_canvas,location,224,184,342,30,12.5,NSFontWeightRegular,muted);
    value.lineBreakMode=NSLineBreakByTruncatingMiddle;value.toolTip=_media;
    if(launch::directory(mediaSetup::installed(_root))){
        auto use=[self button:LW(@"使用已导入文件",@"Use Imported") glyph:nil style:Plain rect:frame(568,182,126,34) action:@selector(useImported:)];
        use.enabled=!_checking;
    }
    auto pick=[self button:LW(@"浏览…",@"Browse…") glyph:nil style:Soft rect:frame(706,182,106,34) action:@selector(choose:)];
    pick.enabled=!_checking;
    [self row:LW(@"运行组件",@"Runtime") symbol:@"gearshape" y:248];
    auto state=ok?LW(@"18 个组件已验证，存档和缓存已就绪",@"18 components checked. Saves and cache are ready."):
        _checking?LW(@"正在检查…",@"Checking…"):LW(@"选好游戏文件后自动配置",@"Automatic setup after selecting game files");
    if(_importing){
        auto bar=[[NSProgressIndicator alloc] initWithFrame:frame(224,242,570,12)];
        bar.indeterminate=NO;bar.minValue=0;bar.maxValue=100;bar.doubleValue=_percentDone;
        [bar setAccessibilityLabel:LW(@"导入进度",@"Import progress")];[_canvas addSubview:bar];
    }else label(_canvas,state,224,233,578,30,13,NSFontWeightRegular,ok?aqua:muted);
    stripe(_canvas,279);
    [self row:LW(@"本机存档",@"Save data") symbol:@"internaldrive" y:313];
    label(_canvas,LW(@"独立保存，不会覆盖旧版游戏进度",@"Stored separately from earlier versions"),224,298,578,30,13,NSFontWeightRegular,muted);
    for(int i=0;i<3;i++){
        auto b=[self button:(@[LW(@"定位存档",@"Show Saves"),LW(@"定位日志",@"Show Logs"),LW(@"定位缓存",@"Show Cache")])[i] glyph:@"folder" style:Soft rect:frame(margin+i*264,356,250,37) action:@selector(openFolder:)];
        b.tag=i;b.enabled=ok;
    }
    icon(_canvas,@"info.circle",margin,422,15);
    auto edition=LW(@"一个 00007000.zip 即可。也可选解压后的文件夹或一对现成 ISO。",
                    @"Select 00007000.zip, its expanded folder, or the folder with both ISO images.");
    auto check=LW(@"支持 Xbox 360 版 0.0.0.6。首次导入需 12 GB 空间。已有 ISO 可原地读取，联网提示按 L 跳过。",
                  @"Xbox 360 v0.0.0.6. Allow 12 GB for import. ISOs stay in place. Press L to skip online sign-in.");
    label(_canvas,edition,margin+34,410,inner-34,24,13.5,NSFontWeightSemibold,aqua).identifier=@"media.edition";
    label(_canvas,check,margin+34,434,inner-34,24,12.5,NSFontWeightRegular,muted).identifier=@"media.check";
}
#include "Bindings.inc"
-(void)shortcuts{
    [self nav:LW(@"键位设置",@"Key Bindings") icon:@"keyboard" style:Soft rect:frame(676,50,136,34) page:Bindings];
    auto key=[&](NSString *action){return keys::label(_bindings[action]);};
    auto moves=[NSString stringWithFormat:@"%@ %@ %@ %@",key(@"lstick_up"),key(@"lstick_left"),key(@"lstick_down"),key(@"lstick_right")];
    if(moves.length>17)moves=LW(@"移动键",@"Movement");
    auto actions=[NSString stringWithFormat:@"%@   /   %@",key(@"a"),key(@"b")];
    auto use=[NSString stringWithFormat:LW(@"确认或返回。按 %@ 互动，按 %@ 使用其他操作。",@"Confirm or go back. Use %@ to interact and %@ for other actions."),key(@"x"),key(@"y")];
    auto rows=@[@[@"F7",LW(@"打开或关闭快捷设置。部分键盘需要同时按 fn。",@"Toggle the quick menu. Some keyboards also require Fn.")],
                @[@"F8",LW(@"循环切换详细浮窗、关闭浮窗、仅显示 FPS。",@"Cycle through detailed view, off and FPS only.")],
                @[@"↑ ↓   /   ← →",LW(@"选择项目和调整数值。在快捷设置中按 R 撤销本次调整。",@"Select and adjust items. Press R to undo changes in the quick menu.")],
                @[moves,LW(@"移动。使用键鼠时，右键瞄准、左键射击。",@"Move. With a mouse, right-click to aim and left-click to fire.")],
                @[actions,use],
                @[LW(@"Q   /   手柄 Y",@"Q   /   Pad Y"),LW(@"游戏中打开快捷设置后可请求退出。回车或 A 确认，Esc 或 B 取消。",@"Quit from the in-game menu. Return or A confirms. Esc or B cancels.")]];
    for(NSInteger i=0;i<(NSInteger)rows.count;i++){
        CGFloat y=135+i*50;
        label(_canvas,rows[i][0],margin,y-13,206,26,14,NSFontWeightMedium,aqua);
        label(_canvas,rows[i][1],212,y-13,596,26,13,NSFontWeightRegular,white);
    }
    stripe(_canvas,417);[self hint:LW(@"快捷菜单不会暂停游戏。退出前请先保存游戏进度。",@"The quick menu keeps the game running. Save your progress before quitting.") y:448 warn:NO];
}
-(NSArray*)quickKeys{return @[@"fps",@"adaptive",@"vsync",@"fxaa",@"metalfx",@"hud",@"hudRight",@"brightness",@"volume",@"sensitivity"];}
-(BOOL)editable:(NSInteger)i{
    switch(i){
        case 0:return YES;
        case 1:return [self v:@"fps"]>30;
        case 4:return _hardware.fx && [self v:@"output"]!=3;
        case 6:return [self v:@"hud"]!=0;
        case 9:return [self v:@"input"]==1;
        default:return YES;
    }
}
-(void)quick{
    auto names=@[LW(@"帧率上限",@"Frame rate limit"),LW(@"自适应降档",@"Adaptive frame limit"),LW(@"垂直同步",@"VSync"),LW(@"FXAA 抗锯齿",@"FXAA anti-aliasing"),LW(@"MetalFX 空间放大",@"MetalFX upscaling"),LW(@"性能浮窗",@"Overlay"),LW(@"浮窗位置",@"Overlay position"),LW(@"暗部提亮",@"Shadow boost"),LW(@"游戏音量",@"Game volume"),LW(@"鼠标灵敏度",@"Mouse sensitivity")];
    for(int i=0;i<10;i++){
        CGFloat x=margin+(i/5)*396,y=124+(i%5)*56;
        NSInteger v=[self v:[self quickKeys][i]];BOOL on=[self editable:i];
        auto value=v?LW(@"开启",@"On"):LW(@"关闭",@"Off");
        if(i==0)value=[NSString stringWithFormat:@"%ld FPS",(long)v];
        if(i==1&&!on)value=LW(@"关闭",@"Off");
        if(i==5)value=hudNames()[v];
        if(i==6)value=v?LW(@"右上",@"Top right"):LW(@"左上",@"Top left");
        if(i==7)value=lightNames()[v];
        if(i==8||i==9)value=on?percent(v):LW(@"未启用",@"Disabled");
        auto b=[self button:names[i] glyph:nil style:_quickRow==NSUInteger(i)?Soft:Plain rect:frame(x,y,153,43) action:@selector(quickSelect:)];
        b.tag=i;
        for(int dir:{-1,1}){
            auto step=[self button:@"" glyph:dir<0?@"chevron.left":@"chevron.right" style:Plain rect:frame(x+(dir<0?180:330),y,40,43) action:@selector(quickStep:)];
            step.tag=dir*(i+1);step.enabled=on;[step setAccessibilityLabel:[names[i] stringByAppendingString:dir<0?LW(@" 上一个",@" previous"):LW(@" 下一个",@" next")]];
        }
        auto t=label(_canvas,value,x+220,y,110,43,14,NSFontWeightSemibold,on?aqua:muted);t.alignment=NSTextAlignmentCenter;
    }
    [self hint:LW(@"↑ ↓ 选择项目，← → 调整。按 R 还原，F7 返回。游戏内调整只对本局生效。",@"↑ ↓ Select   ← → Adjust   R Undo   F7 Back. In-game changes last for the current session only.") y:428 warn:NO];
}
-(void)quickSelect:(Button*)b{_quickRow=b.tag;[self refresh];}
-(void)quickStep:(Button*)b{_quickRow=labs(b.tag)-1;[self step:b.tag<0?-1:1];}
-(void)step:(NSInteger)d{
    if(![self editable:_quickRow])return;
    NSString *k=[self quickKeys][_quickRow];NSInteger v=[self v:k];
    switch(_quickRow){
        case 0:v=[fpsValues()[std::clamp<NSInteger>((NSInteger)[fpsValues() indexOfObject:@(v)]+d,0,5)] integerValue];break;
        case 5:v=(v+3+d)%3;break;
        case 7:v=std::clamp<NSInteger>(v+d,0,3);break;
        case 8:v=MAX(0,MIN(100,v+d*5));break;
        case 9:v=MAX(25,MIN(300,v+d*10));break;
        default:v=!v;
    }
    [self change:k number:v];
}
-(void)refresh{
    _play=nil;_values=[NSMutableDictionary dictionary];
    NSString *restore=nil;
    if([_window.firstResponder isKindOfClass:NSControl.class]){
        NSControl *c=(NSControl*)_window.firstResponder;
        if(c.superview==_canvas)restore=c.identifier;
    }
    [_canvas setSubviews:@[]];
    _canvas.home=_page==Home;_canvas.needsDisplay=YES;
    if(_page!=Home&&_page!=Bindings)[self details];
    switch(_page){
        case Home:[self home];break;
        case Video:[self video];break;
        case Thermal:[self thermal];break;
        case Audio:[self audio];break;
        case Files:[self files];break;
        case Shortcuts:[self shortcuts];break;
        case Quick:[self quick];break;
        case Machine:[self machineInfo];break;
        case Bindings:[self bindingPage];break;
    }
    [_window recalculateKeyViewLoop];
    if(restore)for(NSView *v in _canvas.subviews)
        if([v.identifier isEqual:restore]&&v.acceptsFirstResponder){[_window makeFirstResponder:v];break;}
}
-(void)showPage:(Page)page{
    if(_launching||_importing)return;
    if(page==Bindings&&_page!=Bindings){
        _returnPage=_page;_draft=[_bindings mutableCopy];[self stopCapture];
    }else if(page!=Bindings&&_page==Bindings){[self stopCapture];_draft=nil;}
    if(page==Quick&&_page!=Quick){_snapshot=_config;_snapshotAuto=_autoOutput;_quickRow=0;}
    if(page!=Quick)_snapshot=nil;
    _note=nil;_page=page;[self refresh];
}
-(void)navigate:(Button*)sender{[self showPage:(Page)sender.tag];}
-(void)notice:(NSString*)message{
    _note=message;[self refresh];
    if(_testing)return;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,2*NSEC_PER_SEC),dispatch_get_main_queue(),^{
        if(self.note==message&&!self.launching){
            self.note=nil;
            if(!NSApp.currentEvent || NSApp.currentEvent.type!=NSEventTypeLeftMouseDragged)[self refresh];
        }
    });
}
-(void)reset:(id)sender{
    [self apply:(_page==Quick?_snapshot:rt::defaults()) automatic:(_page==Quick?_snapshotAuto:YES)];
    if(_page!=Quick)[self notice:LW(@"已恢复默认设置",@"Defaults restored")];
}
-(void)hud:(id)sender{
    NSInteger next=([self v:@"hud"]+1)%3;
    [self change:@"hud" number:next];
    [self notice:[LW(@"性能浮窗  ·  ",@"Overlay  ·  ") stringByAppendingString:hudNames()[next]]];
}
-(void)favorites:(Button*)sender{
    NSMenu *menu=[NSMenu new];menu.autoenablesItems=NO;
    auto save=[menu addItemWithTitle:_favorite?LW(@"更新收藏的设置",@"Update Saved Settings"):LW(@"收藏当前设置",@"Save Current Settings") action:@selector(saveFavorite:) keyEquivalent:@""];
    save.target=self;
    auto load=[menu addItemWithTitle:LW(@"载入收藏的设置",@"Load Saved Settings") action:@selector(loadFavorite:) keyEquivalent:@""];
    load.target=self;load.enabled=_favorite!=nil;
    [menu popUpMenuPositioningItem:nil atLocation:NSMakePoint(0,0) inView:sender];
}
-(void)saveFavorite:(id)sender{
    if(_favorite&&(![_favorite isEqual:_config]||_favoriteAuto!=_autoOutput)&&!_testing){
        NSAlert *a=[NSAlert new];a.messageText=LW(@"替换收藏的设置？",@"Replace saved settings?");[a addButtonWithTitle:LW(@"替换",@"Replace")];[a addButtonWithTitle:LW(@"取消",@"Cancel")];
        if([a runModal]!=NSAlertFirstButtonReturn)return;
    }
    _favorite=_config;_favoriteAuto=_autoOutput;
    if(!_testing){
        NSMutableDictionary *saved=[_favorite mutableCopy];saved[@"autoOutput"]=@(_favoriteAuto);
        [prefs() setObject:saved forKey:@"Favorite"];
    }
    [self notice:LW(@"已收藏当前设置",@"Settings saved")];
}
-(void)loadFavorite:(id)sender{
    if(_favorite){[self apply:_favorite automatic:_favoriteAuto];[self notice:LW(@"已载入收藏的设置",@"Saved settings loaded")];}
}
-(void)openFolder:(Button*)sender{
    if(_testing||_checking||_failure||!_root)return;
    auto storage=rt::storageRoot(_root,[self runtimeOptions]);
    auto dir=sender.tag==0?joinPath(_root,@"run/user"):joinPath(storage,sender.tag==1?@"logs":@"cache");
    // Reveal in the parent. The cache scanner rejects extraneous Finder files.
    if(launch::directory(dir)&&[dir.stringByResolvingSymlinksInPath isEqual:dir])
        [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[[NSURL fileURLWithPath:dir isDirectory:YES]]];
    else{[self notice:LW(@"此目录将在首次运行后建立",@"This folder will appear after the first launch.")];}
}
-(void)cancelSetup:(id)sender{
    if(_importing&&_percentDone<99){_cancelImport=true;[self refresh];}
}
-(void)choose:(id)sender{
    if(_testing||_checking||_launching)return;
    NSOpenPanel *p=[NSOpenPanel openPanel];
    p.canChooseDirectories=YES;p.canChooseFiles=YES;p.allowsMultipleSelection=NO;
    p.canCreateDirectories=NO;p.resolvesAliases=NO;
    p.message=mediaSetup::prompt();p.prompt=LW(@"选择",@"Choose");
    if([p runModal]!=NSModalResponseOK)return;
    _media=p.URL.path;
    [self showPage:Files];[self verify];
}
-(void)useImported:(id)sender{
    if(_checking||_launching)return;
    _media=mediaSetup::installed(_root);[self verify];
}
-(void)verifyAction:(id)sender{_hardware=mac::probe();[self verify];}
-(void)verify{
    if(_testing||_launching||_importing)return;
    _cancelImport=false;_checking=YES;_needsMedia=NO;_failure=nil;_note=nil;_percentDone=0;auto ticket=++_epoch;
    if(!_hardware.metal){
        _checking=NO;_failure=mac::metalError(_hardware);[self refresh];return;
    }
    auto root=_root;auto cfg=[self runtimeOptions];auto source=_media;
    [self refresh];
    dispatch_async(_checks,^{
        @autoreleasepool{
            bool pick=false;NSString *resolved=nil;
            auto notify=[self,ticket](int amount){
                if(self->_cancelImport.load())throw std::runtime_error("User cancelled");
                dispatch_async(dispatch_get_main_queue(),^{
                    if(self.epoch!=ticket)return;
                    self.importing=YES;self.percentDone=amount;
                    self.page=Files;[self refresh];
                });
            };
            auto err=supportDirectory(YES) ?: mediaSetup::prepare(root,cfg,source,true,&resolved,&pick,notify);
            dispatch_async(dispatch_get_main_queue(),^{
                if(self.epoch!=ticket)return;
                self.importing=NO;self.checking=NO;self.failure=err;self.needsMedia=pick;
                if(!err){
                    self.media=resolved;[prefs() setObject:resolved forKey:@"Media"];
                    [prefs() synchronize];
                    if(self.page==Files){[self showPage:Home];return;}
                }
                [self refresh];
            });
        }
    });
}
-(void)start:(id)sender{
    if(_testing||_checking||_launching||_page==Quick||_page==Bindings)return;
    if(_failure){
        if(_needsMedia){[self choose:nil];return;}
        if(_page!=Files)[self showPage:Files];
        [self verifyAction:nil];return;
    }
    _launching=YES;[self save];[prefs() synchronize];
    [self refresh];[_window displayIfNeeded];
    pid_t pid=-1;
    NSString *err=bridge::start(_root,[self runtimeOptions],_media,_bindings,pid);
    if(!err){
        _player=pid;
        [_window orderOut:nil];
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY,0),^{
            const int code=bridge::detail::waitForPlayer(pid);
            dispatch_async(dispatch_get_main_queue(),^{
                self.player=0;
                self.launching=NO;
                if(code==0){[NSApp terminate:nil];return;}
                self.failure=[NSString stringWithFormat:LW(@"游戏已退出（状态 %d）。可在本机数据中查看日志。",
                    @"Game exited with status %d. Check the logs in Local Data."),code];
                [self showPage:Files];
                [self.window makeKeyAndOrderFront:nil];
                [NSApp activate];
            });
        });
        return;
    }
    _launching=NO;_failure=err?:LW(@"游戏启动未完成，请检查运行环境。",@"Launch failed. Check your runtime.");[self showPage:Files];
    auto a=[NSAlert new];a.messageText=LW(@"未能启动游戏",@"Could not start the game");a.informativeText=_failure;[a runModal];
}
-(BOOL)keys:(NSEvent*)event{
    if(event.window!=_window||NSApp.modalWindow||_launching)return NO;
    if(_importing)return NO;
    if(_page==Bindings)return [self bindingInput:event];
    auto chars=event.charactersIgnoringModifiers;
    if(!chars.length)return NO;
    unichar c=[chars characterAtIndex:0];
    auto mod=event.modifierFlags;
    if(mod&NSEventModifierFlagCommand){
        if(c==','){[self showPage:Video];return YES;}
        if(c=='1'){[self showPage:Home];return YES;}
        return NO;
    }
    if(mod&(NSEventModifierFlagControl|NSEventModifierFlagOption))return NO;
    if(c==NSF7FunctionKey){if(!event.isARepeat)[self showPage:_page==Quick?Home:Quick];return YES;}
    if(c==NSF8FunctionKey){if(!event.isARepeat)[self hud:nil];return YES;}
    if(c==27&&_page!=Home){[self showPage:Home];return YES;}
    if(_page!=Quick)return NO;
    if(c==NSUpArrowFunctionKey||c==NSDownArrowFunctionKey||c=='\t'||c==NSBackTabCharacter){
        NSInteger d=c==NSUpArrowFunctionKey||c==NSBackTabCharacter||(mod&NSEventModifierFlagShift)?-1:1;
        _quickRow=(_quickRow+10+d)%10;[self refresh];return YES;
    }
    if(c==NSLeftArrowFunctionKey||c==NSRightArrowFunctionKey||c==13||c==32){[self step:c==NSLeftArrowFunctionKey?-1:1];return YES;}
    if(c=='r'||c=='R'){[self reset:nil];return YES;}
    return NO;
}
-(void)settings:(id)sender{[self showPage:Video];}
-(void)rebuildMenu{
    auto bar=[NSMenu new];auto app=[NSMenu new];auto item=[bar addItemWithTitle:@"Loopwire" action:NULL keyEquivalent:@""];
    item.submenu=app;
    [app addItemWithTitle:LW(@"画面设置…",@"Graphics…") action:@selector(settings:) keyEquivalent:@","].target=self;
    [app addItemWithTitle:[self languageTitle] action:@selector(switchLanguage:) keyEquivalent:@""].target=self;
    [app addItem:NSMenuItem.separatorItem];
    [app addItemWithTitle:LW(@"关闭窗口",@"Close Window") action:@selector(performClose:) keyEquivalent:@"w"];
    [app addItemWithTitle:LW(@"最小化",@"Minimize") action:@selector(performMiniaturize:) keyEquivalent:@"m"];
    [app addItemWithTitle:LW(@"隐藏 Loopwire Auto",@"Hide Loopwire Auto") action:@selector(hide:) keyEquivalent:@"h"];
    [app addItemWithTitle:LW(@"退出 Loopwire Auto",@"Quit Loopwire Auto") action:@selector(terminate:) keyEquivalent:@"q"];
    NSApp.mainMenu=bar;
}
-(void)build{
    _checks=dispatch_queue_create("app.loopwire.auto.checks",DISPATCH_QUEUE_SERIAL);
    _window=[[NSWindow alloc]initWithContentRect:frame(0,0,W,H) styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskMiniaturizable|NSWindowStyleMaskFullSizeContentView backing:NSBackingStoreBuffered defer:NO];
    _window.releasedWhenClosed=NO;_window.delegate=self;
    _window.title=@"Loopwire Auto";_window.titlebarAppearsTransparent=YES;_window.titleVisibility=NSWindowTitleHidden;
    _window.appearance=[NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];_window.backgroundColor=rgb(dark);
    _window.movableByWindowBackground=YES;_window.tabbingMode=NSWindowTabbingModeDisallowed;
    _window.titlebarSeparatorStyle=NSTitlebarSeparatorStyleNone;
    _canvas=[[Canvas alloc]initWithFrame:frame(0,0,W,H)];_window.contentView=_canvas;[_window center];
    NSURL *banner=[NSBundle.mainBundle URLForResource:@"watch-dogs-banner" withExtension:@"jpg"];
    if(banner)_canvas.art=[[NSImage alloc] initWithContentsOfURL:banner];
    if(!_testing){
        __weak Launcher *weak=self;
        _monitor=[NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown handler:^NSEvent*(NSEvent *e){
            return [weak keys:e]?nil:e;
        }];
        [self rebuildMenu];
    }
    [self refresh];
}
@end

int main(int argc,char**argv){
    @autoreleasepool {
        umask(077);
        bool gui=argc==1||(argc==2&&!strncmp(argv[1],"-psn_",5));
        bool setup=(argc==2||argc==3)&&!strcmp(argv[1],"--setup");
        bool plan=(argc==2||argc==3)&&!strcmp(argv[1],"--plan");
        bool check=(argc==2||argc==3)&&!strcmp(argv[1],"--check");
        if(argc==2&&!strcmp(argv[1],"--hardware"))return mac::describe();
        if(!gui&&!setup&&!check&&!plan)return 2;
        LWSetEnglish(LWPreferredEnglish([prefs() stringForKey:@"Language"],NSLocale.preferredLanguages.firstObject));
        auto root=launch::profileRoot();
        NSString *media=argc==3?@(argv[2]):(gui?[prefs() stringForKey:@"Media"]:nil);
        if(!media)media=mediaSetup::find(root);
        auto saved=[prefs() dictionaryForKey:@"Options"];
        __attribute__((objc_precise_lifetime)) Launcher *ui=[Launcher new];
        ui.testing=NO; ui.root=root; ui.media=media;
        ui.config=rt::normalized(saved);
        ui.bindings=keys::normalized([prefs() dictionaryForKey:@"KeyboardBindings"]);
        ui.autoOutput=!saved[@"output"]||[saved[@"autoOutput"] boolValue];
        if(!gui){
            auto options=[ui runtimeOptions];
            NSString *resolved=nil;bool pick=false;
            auto err=mac::metalError(mac::probe()) ?: supportDirectory(setup) ?: mediaSetup::prepare(root,options,media,setup,&resolved,&pick);
            media=resolved;
            if(err){fprintf(stderr,"%s\n",err.UTF8String);return 1;}
            if(!plan){puts("OK");return 0;}
            auto env=bridge::environment(root,options);
            auto args=keys::apply(rt::arguments(launch::runtimeBin(),media,root,options),ui.bindings,[options[@"input"] integerValue]);
            NSDictionary *report=@{
                @"profile":root, @"media":media, @"executable":args[0],
                @"args":args, @"working_directory":launch::join(root,@"run"),
                @"settings":options,
                @"runtime":[env dictionaryWithValuesForKeys:@[@"WD_LIMIT",@"WD_TARGET_FPS",@"WD_RC2_MODE",@"WD_RC4_MEMORY",
                    @"WD_METALFX",@"WD_TRACE_DIR",@"WD_METAL_LOG_DIR",@"WD_LIGHT40G",@"WD_RENDER_SCALE",
                    @"WD_VSYNC",@"WD_HUD",@"WD_OUTPUT_1080",@"WD_PANEL40G"]]
            };
            auto data=[NSJSONSerialization dataWithJSONObject:report options:NSJSONWritingSortedKeys error:nil];
            if (!data || fwrite(data.bytes,1,data.length,stdout)!=data.length) return 1;
            puts("");
            return 0;
        }

        [NSApplication sharedApplication];
        NSApp.appearance=[NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
        NSApp.delegate=ui;
        auto fav=[prefs() dictionaryForKey:@"Favorite"];
        if(fav){ui.favorite=rt::normalized(fav);ui.favoriteAuto=[fav[@"autoOutput"] boolValue];}
        ui.checking=YES;
        ui.page=Home;
        [ui build];
        [ui.window makeKeyAndOrderFront:nil];
        [NSApp activate];
        [ui verify];
        [NSApp run];
        return 0;
    }
}
