// Tests for overlay_line.h. Prints each failure; exits 1 if any.

#include "overlay_line.h"

#include <cstdio>

namespace {

int g_failures = 0;

#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            std::printf("%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #cond); \
            ++g_failures;                                               \
        }                                                               \
    } while (0)

using namespace performance;
using ombra::Json;

// A layout's lines as text, one per row.
std::string Text(const Json& layout) {
    std::string out;
    for (const Json& line : layout["column"].Items()) {
        if (!out.empty()) out += "\n";
        if (line.Has("row"))
            for (const Json& item : line["row"].Items()) out += item["text"].String();
        else
            out += line["text"].String();
    }
    return out;
}

Json Numbers() {
    return Json::Object().Set("fps", 143.6).Set("gpu_load", 97).Set("gpu_temp", 62).Set("gpu_memory_clock", 2000).Set("dropped", 0);
}

void TheLine() {
    const std::string line = "{fps} fps · GPU {gpu_temp} {gpu_load} {gpu_power} {gpu_memory_clock} {dropped}";
    // This graphics card doesn't report its power: the rest stays where it is.
    CHECK(Text(Layout({line}, Numbers())) == "144 fps · GPU 62 °C 97% – 2000 MHz 0");
    CHECK(Text(Layout({line}, Json())) == "– fps · GPU – – – – –");
    // Before a number is known, the panel has the pieces it will have after.
    CHECK(Layout({line}, Json())["column"][0]["row"].size() == Layout({line}, Numbers())["column"][0]["row"].size());
    CHECK(Text(Layout({"{cpu} {fps {fps}}"}, Numbers())) == "{cpu} {fps 144}");
    CHECK(Text(Layout({"{gpu_power}"}, Json().Set("gpu_power", 80))) == "80%");
}

void TheWarning() {
    Json lost = Numbers().Set("dropped", 12);
    CHECK(Text(Layout({"{fps}"}, lost)) == "144\nClips lost 12 frames");
    CHECK(Text(Layout({"{fps}", true, false, "ru"}, lost)) == "144\nПотеряно кадров в клипах: 12");
    CHECK(Text(Layout({"{fps}"}, lost.Set("dropped", 1))) == "144\nClips lost 1 frame");
    CHECK(Text(Layout({"{fps}", false}, lost)) == "144");
    CHECK(Text(Layout({"{fps}"}, Numbers())) == "144");
    CHECK(Text(Layout({"{fps}", true, true}, Numbers())) == "144\nThis game doesn't let Ombra read its fps");
    // An empty line leaves the warning alone, and no panel without one.
    CHECK(Layout({" "}, Numbers()).IsNull());
    CHECK(Text(Layout({""}, lost)) == "Clips lost 1 frame");
}

void WhatItAsksFor() {
    using Names = std::vector<std::string>;
    CHECK(Wanted("{fps} fps", true) == (Names{"fps", "dropped"}));
    CHECK(Wanted("{fps} {fps} {gpu_temp}", false) == (Names{"fps", "gpu_temp"}));
    CHECK(Wanted("{dropped}", true) == (Names{"dropped"}));
    CHECK(Wanted("hello {cpu}", false).empty());
}

// A number keeps the room of the most digits it had, up to three.
void TheRoom() {
    Digits     digits;
    const auto at = [&](double fps) { return Text(Layout({"{fps} fps", true, false, {}, &digits}, Json().Set("fps", fps))); };
    CHECK(at(99) == "99 fps");
    CHECK(at(100) == "100 fps");
    CHECK(at(99) == "\u200799 fps");
    CHECK(at(2400) == "2400 fps");
    CHECK(at(60) == "\u200760 fps");
    CHECK(Text(Layout({"{fps} fps", true, false, {}, &digits}, Json())) == "\u2007\u2007– fps");
}

// Ombra takes at most 64 pieces: the longest line the setting allows has to stay under it.
void TheLongestLine() {
    std::string line;
    while (line.size() + 6 <= 120) line += "{fps} ";
    CHECK(Layout({line, true, true}, Numbers().Set("dropped", 9))["column"][0]["row"].size() + 4 <= 64);
}

}  // namespace

int main() {
    TheLine();
    TheWarning();
    WhatItAsksFor();
    TheRoom();
    TheLongestLine();
    if (!g_failures) std::puts("ok");
    return g_failures ? 1 : 0;
}
