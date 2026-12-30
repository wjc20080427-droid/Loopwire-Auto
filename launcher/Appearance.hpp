#pragma once
#import <AppKit/AppKit.h>
#include <cmath>
#include <algorithm>

constexpr CGFloat W=844,H=554, margin=32, inner=W-2*margin;
static NSColor *rgb(unsigned v,CGFloat a=1){
    return [NSColor colorWithSRGBRed:(v>>16)/255. green:((v>>8)&255)/255. blue:(v&255)/255. alpha:a];
}
constexpr unsigned white=0xf2f6f9,muted=0xa5b0bc,aqua=0x65e4e2,dark=0x12161c;
static NSFont *font(CGFloat n,NSFontWeight w=NSFontWeightRegular){
    return [NSFont systemFontOfSize:n weight:w];
}
static void fill(NSRect r,CGFloat radius,NSColor *c,NSColor *border=nil) {
    auto path=[NSBezierPath bezierPathWithRoundedRect:r xRadius:radius yRadius:radius];
    [c setFill];[path fill];
    if(border){[border setStroke];path.lineWidth=.7;[path stroke];}
}
static void stringAt(NSString *s,NSRect r,NSFont *f,NSColor *c,NSTextAlignment align=NSTextAlignmentLeft,CGFloat spacing=0){
    auto attrs=@{NSFontAttributeName:f,NSForegroundColorAttributeName:c,NSKernAttributeName:@(spacing)};
    auto size=[s sizeWithAttributes:attrs];
    CGFloat x=align==NSTextAlignmentCenter?NSMidX(r)-size.width/2:align==NSTextAlignmentRight?NSMaxX(r)-size.width:r.origin.x;
    [s drawAtPoint:NSMakePoint(round(x*2)/2,round((NSMidY(r)-size.height/2)*2)/2) withAttributes:attrs];
}
static NSImage *symbol(NSString *name,CGFloat pt,NSColor *color){
    NSImage *base=[NSImage imageWithSystemSymbolName:name accessibilityDescription:nil];
    if(!base)return nil;
    auto c=[NSImageSymbolConfiguration configurationWithPointSize:pt weight:NSFontWeightMedium];
    return [base imageWithSymbolConfiguration:[c configurationByApplyingConfiguration:
            [NSImageSymbolConfiguration configurationWithPaletteColors:@[color]]]];
}
static void drawSymbol(NSString *name,CGFloat cx,CGFloat cy,CGFloat pt,NSColor *color){
    auto img=symbol(name,pt,color);
    NSSize size=img.size;
    [img drawInRect:NSMakeRect(round(cx-size.width/2),round(cy-size.height/2),size.width,size.height)
           fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1 respectFlipped:YES hints:nil];
}
@interface Surface : NSView
@end
@implementation Surface
-(BOOL)isFlipped{return YES;}
-(BOOL)mouseDownCanMoveWindow{return YES;}
@end

@interface Canvas : Surface
@property(strong)NSImage *art;
@property BOOL home;
@end
@implementation Canvas
-(BOOL)isOpaque{return YES;}
-(void)drawRect:(NSRect)dirty{
    [rgb(dark) setFill];NSRectFill(self.bounds);
    if(!_home)return;
    NSRect hero=NSMakeRect(0,0,W,296);
    [NSGraphicsContext saveGraphicsState];NSRectClip(hero);
    if(_art){
        CGFloat w=hero.size.height*_art.size.width/_art.size.height;
        [NSGraphicsContext currentContext].imageInterpolation=NSImageInterpolationHigh;
        [_art drawInRect:NSMakeRect((W-w)*.32,0,w,hero.size.height) fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1 respectFlipped:YES hints:nil];
    }
    auto shade=[[NSGradient alloc] initWithColors:@[rgb(0x05090e,.94),rgb(0x060b12,.78),rgb(0x050a10,.42),rgb(0x040913,0)]];
    [shade drawInRect:NSMakeRect(0,0,493,296) angle:0];
    [[[NSGradient alloc] initWithStartingColor:rgb(0x060b14,0) endingColor:rgb(0x060b14,.32)] drawInRect:NSMakeRect(608,0,W-608,296) angle:0];
    [[[NSGradient alloc] initWithColors:@[rgb(dark,0),rgb(dark,.35),rgb(dark,1)]] drawInRect:NSMakeRect(0,176,W,120) angle:90];
    [NSGraphicsContext restoreGraphicsState];

    auto face=[NSFont systemFontOfSize:45 weight:NSFontWeightHeavy width:NSFontWidthStandard];
    auto title=[[NSMutableAttributedString alloc] initWithString:@"LOOPWIRE" attributes:@{
        NSFontAttributeName:face, NSForegroundColorAttributeName:rgb(white), NSKernAttributeName:@(-1.55)}];
    [title addAttribute:NSForegroundColorAttributeName value:rgb(aqua) range:NSMakeRange(4,4)];
    [title drawAtPoint:NSMakePoint(margin-1.5,75)];
    stringAt(@"WATCH DOGS",NSMakeRect(margin+1,133,139,20),font(12,NSFontWeightSemibold),rgb(white,.92),NSTextAlignmentLeft,2.4);
    fill(NSMakeRect(margin+116,142.5,33,1),0,rgb(aqua,.58));
    stringAt(@"1.1.0",NSMakeRect(margin+161,133,73,20),[NSFont monospacedSystemFontOfSize:12 weight:NSFontWeightMedium],rgb(white,.88));
}
@end

enum WDStyle {Primary,Glass,Plain,Soft,Accent,Keycap,Back};
@interface Button : NSButton
@property WDStyle style;
@property(copy)NSString *glyph;
@property BOOL over;
@property(strong)NSTrackingArea *track;
@end
@implementation Button
-(BOOL)isFlipped{return YES;}
-(void)updateTrackingAreas{
    [super updateTrackingAreas];if(_track)[self removeTrackingArea:_track];
    _track=[[NSTrackingArea alloc]initWithRect:NSZeroRect options:NSTrackingMouseEnteredAndExited|NSTrackingActiveInKeyWindow|NSTrackingInVisibleRect owner:self userInfo:nil];
    [self addTrackingArea:_track];
}
-(void)mouseEntered:(NSEvent*)e{_over=YES;self.needsDisplay=YES;}
-(void)mouseExited:(NSEvent*)e{_over=NO;self.needsDisplay=YES;}
-(void)resetCursorRects{if(self.enabled)[self addCursorRect:self.bounds cursor:NSCursor.pointingHandCursor];}
-(void)drawRect:(NSRect)dirty{
    BOOL over=_over&&self.enabled, pressed=self.highlighted;
    CGFloat w=NSWidth(self.bounds),h=NSHeight(self.bounds),cx=w/2,cy=h/2;
    NSRect rect=NSInsetRect(self.bounds,1,1);
    auto color=rgb(self.enabled?(over?white:0xd3dce5):0x737e8b);
    CGFloat radius=10;
    if(_style==Glass){
        radius=h/2;
        fill(rect,radius,rgb(0x0a1119,pressed?.94:over?.86:.66),rgb(white,over?.5:.22));
        color=rgb(white);
    }
    if(_style==Primary){
        radius=h/2;
        fill(rect,radius,rgb(!self.enabled?0x45545c:pressed?0x47bfc4:over?0x95f7ee:aqua));
        color=rgb(self.enabled?0x071f23:0xbbc4c8);
        auto titleFont=font(15,NSFontWeightSemibold);
        CGFloat titleWidth=[self.title sizeWithAttributes:@{NSFontAttributeName:titleFont}].width;
        CGFloat space=std::min<CGFloat>(w/2-22,std::max<CGFloat>(48,ceil(titleWidth/2)+17));
        drawSymbol(_glyph?:@"play.fill",cx-space,cy,14,color);
        stringAt(self.title,NSMakeRect(0,0,w,h),titleFont,color,NSTextAlignmentCenter);
        drawSymbol(@"return",cx+space,cy,11,[color colorWithAlphaComponent:.7]);
    }else if(_style==Glass&&!self.title.length){
        drawSymbol(_glyph,cx,cy,15,rgb(white));
    }else if(_style==Keycap){
        fill(NSMakeRect(2,cy-9,27,18),5,rgb(white,.055),rgb(white,.18));
        stringAt(_glyph,NSMakeRect(2,0,27,h),[NSFont monospacedSystemFontOfSize:10.5 weight:NSFontWeightMedium],color,NSTextAlignmentCenter);
        stringAt(self.title,NSMakeRect(36,0,w-36,h),font(12),over?rgb(white):rgb(muted));
    }else{
        if(_style==Soft||_style==Back||(over&&_style!=Glass))fill(rect,radius,rgb(white,pressed?.18:over?.13:.075),_style==Soft?rgb(white,.09):nil);
        if(_style==Accent)color=rgb(aqua);
        if(_style==Plain&&!over)color=rgb(self.enabled?muted:0x677483);
        auto f=font(13,NSFontWeightMedium);
        CGFloat gap=_glyph&&self.title.length?22:0;
        if(_glyph){
            CGFloat textW=[self.title sizeWithAttributes:@{NSFontAttributeName:f}].width;
            drawSymbol(_glyph,cx-(textW?textW/2+4:0),cy,13,color);
        }
        stringAt(self.title,NSMakeRect(gap,0,w-gap,h),f,color,NSTextAlignmentCenter);
    }
    if(self.window.firstResponder==self && self.window.isKeyWindow)
        fill(rect,radius,NSColor.clearColor,rgb(aqua,.8));
}
@end
