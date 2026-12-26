// What the panel says: the user's line with the numbers put in, and a second line when something is
// worth saying. No Windows and no Ombra connection here, so the tests need neither.
#pragma once

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "ombra.h"

namespace performance {

// The setting's variables are named as Ombra's numbers are.
inline const std::vector<std::string> kNumbers = {"fps", "gpu_load", "gpu_temp", "gpu_power", "gpu_memory_clock", "dropped"};

// Shown for a number that can't be read just then, so the line keeps its shape.
inline constexpr std::string_view kMissing = "\xE2\x80\x93";  // en dash

inline std::string ValueText(std::string_view name, const ombra::Json& numbers) {
    const ombra::Json& value = numbers[name];
    if (!value.IsNumber()) return std::string(kMissing);
    const std::string number = std::to_string(std::llround(value.Number()));
    if (name == "gpu_load" || name == "gpu_power") return number + "%";
    if (name == "gpu_temp") return number + " \xC2\xB0""C";
    if (name == "gpu_memory_clock") return number + " MHz";
    return number;
}

// The most digits each number has had, up to three: it keeps their room, so 99 to 100 fps moves nothing.
using Digits = std::map<std::string, size_t, std::less<>>;

inline std::string KeepRoom(std::string_view name, std::string value, Digits& digits) {
    const size_t now  = value == kMissing ? 1 : std::min(value.find_first_not_of("0123456789"), value.size());
    size_t&      most = digits[std::string(name)];
    most = std::max(most, std::min<size_t>(now, 3));
    for (size_t i = now; i < most; ++i) value.insert(0, "\xE2\x80\x87");  // a space as wide as a digit
    return value;
}

// The numbers to ask Ombra for: those in the line, and the lost frames for the warning.
inline std::vector<std::string> Wanted(std::string_view line, bool warn_lost) {
    std::vector<std::string> names;
    const auto add = [&](const std::string& name) {
        for (const std::string& n : names)
            if (n == name) return;
        names.push_back(name);
    };
    for (const ombra::TemplatePart& p : ombra::TemplateParts(line, kNumbers))
        if (p.variable) add(p.text);
    if (warn_lost) add("dropped");
    return names;
}

inline std::string LostText(std::string_view language, long long frames) {
    const std::string n = std::to_string(frames);
    if (language == "pt-BR") return frames == 1 ? "Os clipes perderam 1 quadro" : "Os clipes perderam " + n + " quadros";
    if (language == "ru") return "Потеряно кадров в клипах: " + n;
    if (language == "zh-CN") return "剪辑丢失了 " + n + " 帧";
    return frames == 1 ? "Clips lost 1 frame" : "Clips lost " + n + " frames";
}

inline std::string HiddenFpsText(std::string_view language) {
    if (language == "pt-BR") return "Este jogo não deixa o Ombra ler o FPS";
    if (language == "ru") return "Эта игра не даёт Ombra узнать FPS";
    if (language == "zh-CN") return "此游戏不允许 Ombra 读取 FPS";
    return "This game doesn't let Ombra read its fps";
}

struct Shown {
    std::string_view line;                // the setting
    bool             warn_lost  = true;   // the other setting
    bool             hidden_fps = false;  // say that this game's fps can't be read
    std::string_view language;
    Digits*          digits = nullptr;    // kept from one layout to the next
};

inline bool Blank(std::string_view text) { return text.find_first_not_of(' ') == std::string_view::npos; }

// The panel's layout, or null when there is nothing to show.
inline ombra::Json Layout(const Shown& shown, const ombra::Json& numbers) {
    using ombra::Json;
    Json lines = Json::Array();
    if (!Blank(shown.line)) {
        Json row = Json::Array();
        for (const ombra::TemplatePart& p : ombra::TemplateParts(shown.line, kNumbers)) {
            Json item = Json::Object();
            if (p.variable) {
                std::string value = ValueText(p.text, numbers);
                if (shown.digits) value = KeepRoom(p.text, std::move(value), *shown.digits);
                item.Set("text", std::move(value)).Set("weight", "bold");
            } else {
                item.Set("text", p.text).Set("color", "muted");
            }
            row.Push(std::move(item));
        }
        lines.Push(Json::Object().Set("row", std::move(row)).Set("gap", 0));
    }
    if (shown.hidden_fps)
        lines.Push(Json::Object().Set("text", HiddenFpsText(shown.language)).Set("size", 12).Set("color", "muted"));
    if (const long long lost = std::llround(numbers["dropped"].Number()); shown.warn_lost && lost > 0)
        lines.Push(Json::Object().Set("text", LostText(shown.language, lost)).Set("size", 12).Set("color", "warning"));
    if (lines.size() == 0) return {};
    return Json::Object().Set("column", std::move(lines)).Set("gap", 2);
}

}  // namespace performance
