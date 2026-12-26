// Performance overlay: a line of the user's own with the game's frame rate and the graphics card's
// numbers in it. Ombra reads the numbers and draws the panel; this only puts one into the other.

#include "ombra.h"

#include "overlay_line.h"

#include <algorithm>

namespace {

constexpr char kPanel[] = "numbers";

// How many times the numbers come (once a second) before the note about a hidden frame rate goes.
constexpr int kNoteTicks = 15;

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    ombra::Connection ombra;
    ombra::Run        run;
    if (!ombra.Open() || !ombra.Hello(&run)) return 1;

    ombra::Json numbers;             // the last ones
    std::string sent;                // the layout that is up, empty for none
    int         note      = 0;       // ticks left for the note
    bool        note_done = false;   // said once a run
    bool        seen      = true;    // false: the panel is up, and nobody sees it
    performance::Digits digits;

    const auto line = [&] { return ombra.Settings()["line"].String(); };
    const auto warn = [&] { return ombra.Settings()["lost"].Bool(true); };
    // Nothing is read for a panel nobody sees.
    const auto watch = [&] {
        if (!seen) {
            ombra.WatchNumbers({});
            return;
        }
        std::vector<std::string> unreadable;
        if (!ombra.WatchNumbers(performance::Wanted(line(), warn()), &unreadable)) return;
        const bool hidden = std::find(unreadable.begin(), unreadable.end(), "fps") != unreadable.end();
        if (!hidden) note = 0;
        if (!hidden || note_done) return;
        note_done = true;
        note      = kNoteTicks;
        ombra.Log("this game's fps can't be read");
    };
    const auto show = [&] {
        const std::string text = line();
        ombra::Json layout = performance::Layout({text, warn(), note > 0, ombra.Language(), &digits}, numbers);
        std::string now    = layout.IsNull() ? std::string() : layout.Dump();
        if (now == sent) return;
        const bool ok = now.empty() ? ombra.HidePanel(kPanel) : ombra.ShowPanel(kPanel, std::move(layout));
        if (ok) sent = std::move(now);
    };

    watch();
    show();
    ombra::Json event;
    while (ombra.NextEvent(event)) {
        const std::string& name = event["event"].String();
        if (name == "stopping") return 0;
        if (name == "numbers") {
            if (!seen) continue;  // sent before Ombra heard to stop
            numbers = event["numbers"];
            if (note > 0) --note;
            show();
        } else if (name == "settings") {
            digits = {};
            show();
            if (sent.empty()) seen = true;  // with no panel up the warning still has to come
            watch();
        } else if (name == "panels" && !sent.empty()) {
            seen = event["shown"].Bool();
            // Old numbers aren't what it should come back with. A panel of the warning alone stays: without
            // it Ombra wouldn't say when the game is back.
            if (!seen && !performance::Blank(line())) {
                numbers = {};
                show();
            }
            watch();
        }
    }
    return 0;
}
