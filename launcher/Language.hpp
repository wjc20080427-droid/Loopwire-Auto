#pragma once
#import <Foundation/Foundation.h>
#include <atomic>

// The worker queue also produces localized preflight errors. A language
// switch starts a fresh check and the UI discards the previous result.
inline std::atomic_bool lwUseEnglish{false};
inline bool LWEnglish(){return lwUseEnglish.load(std::memory_order_relaxed);}
inline void LWSetEnglish(bool value){lwUseEnglish.store(value,std::memory_order_relaxed);}
inline NSString *LW(NSString *zh, NSString *en){return LWEnglish()?en:zh;}
inline bool LWPreferredEnglish(NSString *saved,NSString *system){
    if([saved isEqual:@"en"])return true;
    if([saved isEqual:@"zh-Hans"])return false;
    return ![system.lowercaseString hasPrefix:@"zh"];
}
