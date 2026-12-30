#pragma once
#include "Runtime.hpp"

namespace rt {

// No legacy window-only output profile in the RC preferences domain.
inline NSArray<NSNumber *> *outputOrder() {
    return @[@3,@1,@2];
}

inline NSArray<NSString *> *brightnessNames() {
    return @[@"0 原色",@"+1 轻提亮",@"+2 明亮",@"+3 更亮"];
}

// Indices are persisted, so use one key per choice, including mutually exclusive modes.
// "adaptive" is the user's preference for high frame rates, even when currently at 30.
inline NSDictionary<NSString *, NSNumber *> *defaults() {
    return @{
        @"fps": @30, @"fullscreen": @1, @"size": @1, @"input": @0,
        @"volume": @100, @"sensitivity": @100, @"quiet": @0, @"vibration": @1,
        @"hud": @0, @"hudRight": @0, @"vsync": @1, @"adaptive": @1,
        @"render": @0, @"output": @3, @"metalfx": @1, @"fxaa": @0, @"brightness": @(defaultBrightness)
    };
}

inline NSDictionary<NSString *, NSNumber *> *normalized(NSDictionary *prefs) {
    auto base = defaults();
    if (![prefs isKindOfClass:NSDictionary.class]) return base;
    NSMutableDictionary<NSString *, NSNumber *> *out = [base mutableCopy];
    for (NSString *key in base) {
        NSNumber *value = prefs[key];
        if (![value isKindOfClass:NSNumber.class]) continue;
        double n = value.doubleValue;
        if (!(n >= 0 && n <= 300) || n != int(n)) continue;
        if ([key isEqual:@"fps"]) {
            if (n != 30 && n != 35 && n != 40 && n != 45 && n != 50 && n != 60) continue;
        } else if ([key isEqual:@"sensitivity"]) {
            if (n < 25) continue;
        } else if ([key isEqual:@"volume"]) {
            if (n > 100) continue;
        } else if ([key isEqual:@"size"] || [key isEqual:@"output"] || [key isEqual:@"brightness"]) {
            if (n > 3 || ([key isEqual:@"output"] && n == 0)) continue;
        } else if ([key isEqual:@"input"] || [key isEqual:@"hud"] || [key isEqual:@"render"]) {
            if (n > 2) continue;
        } else if (n > 1) continue;
        out[key] = @(int(n));
    }
    return [out copy];
}

// Fixed display choices are temporary overrides. Keep the stored window size,
// draw scale, fullscreen and MetalFX preferences for switching back.
inline NSDictionary<NSString *, NSNumber *> *effective(NSDictionary *prefs) {
    auto saved=normalized(prefs);
    int output=saved[@"output"].intValue;
    if (output!=3) return saved;
    NSMutableDictionary *p=[saved mutableCopy];
    p[@"size"]=@1; p[@"render"]=@0;
    p[@"fullscreen"]=p[@"metalfx"]=@1;
    return [p copy];
}

// Presets inherit brightness from normalized preferences. A missing value
// uses the default, while a saved zero explicitly requests the original image.
inline NSDictionary<NSString *, NSNumber *> *preset(NSDictionary *prefs, NSInteger index) {
    auto current = normalized(prefs);
    if (index < 0 || index > 2) return current;
    NSMutableDictionary<NSString *, NSNumber *> *out = [current mutableCopy];
    out[@"fps"] = @(30+index*5);
    out[@"size"] = @1;
    out[@"render"] = @0;
    out[@"output"] = @3;
    out[@"fullscreen"] = out[@"metalfx"] = @1;
    out[@"fxaa"] = @0;
    out[@"vsync"] = @1;
    if (index != 0) out[@"adaptive"] = @1;
    return [out copy];
}

inline NSArray<NSString *> *arguments(NSString *bin, NSString *media, NSString *root, NSDictionary *prefs) {
    auto p = effective(prefs);
    NSMutableArray<NSString *> *argv = [arguments(bin, media, root, bool(p[@"fullscreen"].boolValue)) mutableCopy];
    auto set = [&](NSString *key, NSString *value) {
        NSString *prefix = [key stringByAppendingString:@"="];
        NSString *arg = [prefix stringByAppendingString:value];
        for (NSUInteger i = 1; i < argv.count; ++i) {
            if ([argv[i] hasPrefix:prefix]) {
                argv[i] = arg;
                return;
            }
        }
        [argv addObject:arg];
    };
    // Keep the guest video mode fixed. Window size and output scaling are independent.
    constexpr int widths[] = {960, 1280, 1600, 1920};
    int width = widths[p[@"size"].intValue];
    set(@"--ui.window_width", @(width).stringValue);
    set(@"--ui.window_height", @(width * 9 / 16).stringValue);

    // Omit unchanged host defaults to keep the base command line identical.
    int volume = p[@"volume"].intValue;
    if (volume == 0) set(@"--apu.mute", @"true");
    if (volume != 100) set(@"--apu.gain", [NSString stringWithFormat:@"%.6f", volume / 100.0]);
    if (p[@"quiet"].boolValue) set(@"--apu.mute_unfocused", @"true");
    if (!p[@"vibration"].boolValue) set(@"--hid.vibration", @"false");
    int input = p[@"input"].intValue;
    if (input == 2) set(@"--hid.mnk_mode", @"false");
    if (input == 1) {
        set(@"--hid.mnk_mouse", @"true");
        set(@"--hid.mnk_sensitivity", [NSString stringWithFormat:@"%.6f", p[@"sensitivity"].intValue / 100.0]);
        set(@"--hid.keybind_left_trigger", @"Q,I,RMB");
        set(@"--hid.keybind_right_trigger", @"E,O,LMB");
    }
    return [argv copy];
}

// The driver locates its shader cache relative to WD_TRACE_DIR. Never share
// renderer-specific data across draw scales. Game progress remains under root/run.
inline NSString *storageRoot(NSString *root, NSDictionary *prefs) {
    int render=effective(prefs)[@"render"].intValue;
    if (!render) return root;
    return [root stringByAppendingPathComponent:render==1?@"scale-2x1":@"scale-2x2"];
}

inline NSDictionary<NSString *, NSString *> *environment(NSString *root, NSDictionary *prefs) {
    auto p = effective(prefs);
    // Keep all mandatory cache, trace and driver settings from the verified runtime.
    NSMutableDictionary<NSString *, NSString *> *env = [environment(storageRoot(root,p)) mutableCopy];
    int fps = p[@"fps"].intValue;
    int render = p[@"render"].intValue;
    int output = p[@"output"].intValue;
    env[@"WD_TARGET_FPS"] = fps > 30 ? @"60" : @"30";
    env[@"WD_LIMIT"] = p[@"fps"].stringValue;
    env[@"WD_ADAPTIVE"] = fps > 30 && p[@"adaptive"].boolValue ? @"1" : @"0";
    env[@"WD_HUD"] = p[@"hud"].stringValue;
    env[@"WD_HUD_RIGHT"] = p[@"hudRight"].stringValue;
    env[@"WD_MOUSE_CAPTURE"] = p[@"input"].intValue == 1 ? @"1" : @"0";
    env[@"WD_FXAA"] = p[@"fxaa"].stringValue;
    env[@"WD_VSYNC"] = p[@"vsync"].stringValue;
    env[@"WD_RENDER_SCALE"] = render == 2 ? @"2" : render == 1 ? @"2x1" : @"1";
    env[@"WD_OUTPUT_1080"] = output == 1 ? @"1" : @"0";
    env[@"WD_PANEL40G"] = output == 3 ? @"1" : @"0";
    env[@"WD_LIGHT40G"] = p[@"brightness"].stringValue;
    env[@"WD_METALFX"] = p[@"metalfx"].stringValue;

    // Native 30 and the 60 Hz path use the game's cadence without an extra limiter.
    int hostLimit = fps > 30 && fps < 60 ? fps : 0;
    NSMutableArray<NSString *> *flags = [NSMutableArray arrayWithObject:@"--async_shader_skip_draws=false"];
    if (output == 2) [flags addObject:@"--metal_presenter_use_backing_scale=true"];
    [flags addObject:p[@"vsync"].boolValue ? @"--metal_allow_tearing=false" : @"--metal_allow_tearing=true"];
    if (p[@"metalfx"].boolValue) [flags addObject:@"--metal_presenter_use_metalfx=true"];
    [flags addObject:[NSString stringWithFormat:@"--framerate_limit=%d", hostLimit]];
    if (render != 0) [flags addObject:@"--strip_merge=false"];
    env[@"REX_METAL_OPTIONS"] = [flags componentsJoinedByString:@" "];
    return [env copy];
}

} // namespace rt
