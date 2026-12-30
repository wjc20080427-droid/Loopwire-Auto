#pragma once
#include <string>
#include <string_view>

namespace mac {
struct Model { const char *id, *family, *screen; };
inline constexpr Model catalog[] = {
#include "Catalog.inc"
};
inline const Model *lookup(std::string_view id) {
    for (const auto &row : catalog) if (id == row.id) return &row;
    return nullptr;
}

struct Panel {
    bool builtin = false;
    unsigned width = 0, height = 0; // Native mode only, never the scaled desktop.
    bool matchesDriver() const { return builtin && width == 2560 && height >= 1440; }
};
struct Hardware {
    std::string model, chip;
    unsigned cpu = 0, gpu = 0, gib = 0; // Zero means unknown.
    bool metal = false, fx = false;
    Panel panel;
};

enum class Tier { NoMetal, NoFX, LowMemory, Unknown, Trial, MinimumTarget, Reference, Comparable, Headroom };
struct Advice {
    Tier tier;
    bool panelAvailable; // A capability, independent of our recommendation.
    int initialOutput;   // RC3 settings: 3 = internal 1440p, 1 = 1080p.
};

inline Tier classify(const Hardware &h) {
    if (!h.metal) return Tier::NoMetal;
    if (!h.fx) return Tier::NoFX;
    if (h.gib && h.gib < 8) return Tier::LowMemory;
    if (!h.gib || !h.cpu) return Tier::Unknown;
    if (h.model == "Mac14,2" && h.chip == "Apple M2" &&
        h.cpu == 8 && h.gpu == 8 && h.gib == 8) return Tier::Reference;
    // Base M1 is a provisional 1080p target, including the 7-core Air.
    // Its panel may accept 1440p. That does not make 1440p the initial mode.
    if (h.chip == "Apple M1") {
        if (!h.gpu) return Tier::Unknown;
        return h.cpu >= 8 && h.gpu >= 7 ? Tier::MinimumTarget : Tier::Trial;
    }
    if (h.chip == "Apple A18 Pro") return Tier::Trial;

    // Only classify known chip families. Do not extrapolate from a model
    // number, a future generation, or an unavailable GPU core count.
    constexpr std::string_view families[] = {
        "Apple M1 Pro", "Apple M1 Max", "Apple M1 Ultra",
        "Apple M2", "Apple M2 Pro", "Apple M2 Max", "Apple M2 Ultra",
        "Apple M3", "Apple M3 Pro", "Apple M3 Max", "Apple M3 Ultra",
        "Apple M4", "Apple M4 Pro", "Apple M4 Max",
        "Apple M5", "Apple M5 Pro", "Apple M5 Max", "Apple M5 Ultra", "Apple M6"
    };
    bool recognized = false;
    for (auto name : families) if (name == h.chip) { recognized = true; break; }
    if (!recognized || !h.gpu) return Tier::Unknown;
    if (h.gpu < 8 || h.cpu < 8) return Tier::Trial;
    return h.gib >= 16 ? Tier::Headroom : Tier::Comparable;
}
inline Advice advise(const Hardware &h) {
    auto tier = classify(h);
    bool panel = h.metal && h.fx && h.panel.matchesDriver();
    bool baseline = tier == Tier::Reference || tier == Tier::Comparable || tier == Tier::Headroom;
    return {tier, panel, (panel && baseline) ? 3 : 1};
}
} // namespace mac
