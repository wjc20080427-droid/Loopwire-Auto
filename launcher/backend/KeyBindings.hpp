#pragma once
#include "../Language.hpp"
#import <Foundation/Foundation.h>

// Map keyboard input onto the existing ReX virtual controller. The game
// decides what each controller button does in the current context.
namespace keys {
using Map = NSDictionary<NSString *,NSString *>;

namespace detail {
struct Binding {
    const char *id, *name, *english, *primary, *secondary;
};
inline constexpr Binding bindings[] = {
    {"lstick_up",    "前进", "Move forward", "W", nullptr},
    {"lstick_down",  "后退", "Move back", "S", nullptr},
    {"lstick_left",  "向左移动", "Move left", "A", nullptr},
    {"lstick_right", "向右移动", "Move right", "D", nullptr},
    {"rstick_up",    "视角向上", "Look up", "Up", nullptr},
    {"rstick_down",  "视角向下", "Look down", "Down", nullptr},
    {"rstick_left",  "视角向左", "Look left", "Left", nullptr},
    {"rstick_right", "视角向右", "Look right", "Right", nullptr},
    {"a", "A · 确认", "A · Confirm", "Space", "Semicolon"},
    {"b", "B · 返回", "B · Back", "Backspace", "Quote"},
    {"x", "X · 互动", "X · Interact", "L", nullptr},
    {"y", "Y · 操作", "Y · Action", "P", nullptr},
    {"left_shoulder",  "LB · 左肩键", "LB · Left bumper", "1", nullptr},
    {"right_shoulder", "RB · 右肩键", "RB · Right bumper", "3", nullptr},
    {"left_trigger",   "LT · 左扳机", "LT · Left trigger", "Q", "I"},
    {"right_trigger",  "RT · 右扳机", "RT · Right trigger", "E", "O"},
    {"lstick_press", "按下左摇杆", "Press left stick", "F", nullptr},
    {"rstick_press", "按下右摇杆", "Press right stick", "K", nullptr},
    {"back",  "Back · 地图", "Back · Map", "Tab", "Z"},
    {"start", "Start · 暂停", "Start · Pause", "Return", "X"},
    {"dpad_up",    "十字键上", "D-pad up", "Shift+Up", nullptr},
    {"dpad_down",  "十字键下", "D-pad down", "Shift+Down", nullptr},
    {"dpad_left",  "十字键左", "D-pad left", "Shift+Left", nullptr},
    {"dpad_right", "十字键右", "D-pad right", "Shift+Right", nullptr},
};

// Physical macOS key codes (kVK_ANSI_*, kVK_*). ReX uses SDL scancodes,
// so the captured key should not change with IME, layout or Caps Lock.
inline NSDictionary<NSNumber *, NSString *> *codeTable() {
    static NSDictionary *table = @{
        @0:@"A", @1:@"S", @2:@"D", @3:@"F", @4:@"H", @5:@"G", @6:@"Z", @7:@"X",
        @8:@"C", @9:@"V", @11:@"B", @12:@"Q", @13:@"W", @14:@"E", @15:@"R",
        @16:@"Y", @17:@"T", @18:@"1", @19:@"2", @20:@"3", @21:@"4", @22:@"6",
        @23:@"5", @24:@"Plus", @25:@"9", @26:@"7", @27:@"Minus", @28:@"8", @29:@"0",
        @30:@"RBracket", @31:@"O", @32:@"U", @33:@"LBracket", @34:@"I", @35:@"P",
        @36:@"Return", @37:@"L", @38:@"J", @39:@"Quote", @40:@"K", @41:@"Semicolon",
        @42:@"Backslash", @43:@"Comma", @44:@"Slash", @45:@"N", @46:@"M", @47:@"Period",
        @48:@"Tab", @49:@"Space", @51:@"Backspace", @76:@"Return", @117:@"Delete",
        @123:@"Left", @124:@"Right", @125:@"Down", @126:@"Up"
    };
    return table;
}
inline Map *aliases() {
    static Map *table = [] {
        auto result = [NSMutableDictionary dictionary];
        for (auto &b : bindings) if (b.secondary) result[@(b.id)] = @(b.secondary);
        return [result copy];
    }();
    return table;
}
} // namespace detail

inline NSArray<NSString *> *actions() {
    static NSArray *names = [] {
        auto result = [NSMutableArray array];
        for (auto &b : detail::bindings) [result addObject:@(b.id)];
        return [result copy];
    }();
    return names;
}
inline NSString *title(NSString *action) {
    for (auto &b : detail::bindings) if ([action isEqual:@(b.id)]) return LW(@(b.name), @(b.english));
    return @"";
}
inline Map *defaults() {
    static Map *base = [] {
        auto result = [NSMutableDictionary dictionary];
        for (auto &b : detail::bindings) result[@(b.id)] = @(b.primary);
        return [result copy];
    }();
    return base;
}
inline NSString *fromKeyCode(unsigned short code, bool shift=false) {
    NSString *key = detail::codeTable()[@(code)];
    return shift && key ? [@"Shift+" stringByAppendingString:key] : key;
}
inline NSArray<NSString *> *tokens() {
    static NSArray *list = [] {
        auto names = [NSSet setWithArray:detail::codeTable().allValues];
        auto base = [names.allObjects sortedArrayUsingSelector:@selector(compare:)];
        NSMutableArray *result = [base mutableCopy];
        for (NSString *name in base) [result addObject:[@"Shift+" stringByAppendingString:name]];
        return [result copy];
    }();
    return list;
}
inline NSString *label(NSString *key) {
    if (!key.length) return @"—";
    static Map *names = @{
        @"Up":@"↑", @"Down":@"↓", @"Left":@"←", @"Right":@"→",
        @"Plus":@"=", @"Minus":@"-", @"Comma":@",", @"Period":@".", @"Slash":@"/",
        @"Backslash":@"\\", @"LBracket":@"[", @"RBracket":@"]", @"Semicolon":@";", @"Quote":@"'"
    };
    const bool shifted = [key hasPrefix:@"Shift+"];
    NSString *name = shifted ? [key substringFromIndex:6] : key;
    // Keep the token map independent of the active language. The user can
    // switch languages without restarting the launcher.
    static Map *words = @{@"Return":@"回车", @"Backspace":@"退格", @"Delete":@"前删", @"Space":@"空格"};
    NSString *shown = names[name] ?: LW(words[name] ?: name, name);
    return shifted ? [@"⇧" stringByAppendingString:shown] : shown;
}

// Treat a malformed or colliding saved layout as a single invalid profile:
// falling back row by row can silently bind two actions to the same key.
inline Map *normalized(id prefs) {
    if (![prefs isKindOfClass:NSDictionary.class]) return defaults();
    NSMutableDictionary *result = [defaults() mutableCopy];
    for (NSString *action in actions()) {
        id key = prefs[action];
        if (!key) continue;
        if (![key isKindOfClass:NSString.class] || ![tokens() containsObject:key]) return defaults();
        result[action] = [key copy];
    }
    return [NSSet setWithArray:result.allValues].count == result.count ? [result copy] : defaults();
}

inline NSString *assign(NSMutableDictionary *map, NSString *action, NSString *key) {
    if (!map || !action || ![actions() containsObject:action]) return LW(@"请选择要修改的操作。", @"Select an action to remap.");
    if (!key || ![tokens() containsObject:key]) return LW(@"此键不可用，请换一个按键。", @"Unsupported key. Choose another key.");
    Map *current = normalized(map);
    for (NSString *other in actions()) {
        if (![action isEqual:other] && [current[other] isEqual:key])
            return [NSString stringWithFormat:LW(@"%@ 已用于「%@」，请换一个按键。", @"%@ is bound to %@. Choose another key."),label(key),title(other)];
    }
    [map setDictionary:current];
    map[action] = [key copy];
    return nil;
}

// A freely assigned primary key always takes precedence over a host alias.
// Drop that alias on the displaced action, then restore it when free again.
inline NSString *alternate(NSDictionary *map, NSString *action) {
    NSString *key = action ? detail::aliases()[action] : nil;
    return key && ![map.allValues containsObject:key] ? key : nil;
}

inline NSArray<NSString *> *apply(NSArray<NSString *> *argv, NSDictionary *map, NSInteger input) {
    if (input!=0 && input!=1) return argv; // Includes controller-only mode.
    Map *current = normalized(map);
    if ([current isEqual:defaults()]) return argv;
    NSMutableArray<NSString *> *result = [argv mutableCopy];
    for (NSString *action in actions()) {
        NSString *key = current[action];
        NSString *alias = alternate(current,action);
        if ([key isEqual:defaults()[action]] && (alias || !detail::aliases()[action])) continue;
        NSString *prefix = [NSString stringWithFormat:@"--hid.keybind_%@=",action];
        auto parts = [NSMutableArray arrayWithObject:key];
        if (alias) [parts addObject:alias];
        if (input==1 && [action isEqual:@"left_trigger"]) [parts addObject:@"RMB"];
        if (input==1 && [action isEqual:@"right_trigger"]) [parts addObject:@"LMB"];
        NSString *flag = [prefix stringByAppendingString:[parts componentsJoinedByString:@","]];
        // Options.hpp may already have provided a mouse-enabled trigger.
        NSUInteger index = 0;
        while (index<result.count && ![result[index] hasPrefix:prefix]) ++index;
        if (index<result.count) result[index] = flag;
        else [result addObject:flag];
    }
    return [result copy];
}
} // namespace keys
