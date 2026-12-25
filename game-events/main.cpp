// Game events: runs while a covered game runs and marks, or clips, what happens to the user in it.
// Confined, and it sees only what the game itself publishes (Counter-Strike 2: cs2_events.h).

#include "ombra.h"
#include "ombra_cs2.h"

#include "cs2_events.h"

namespace {

// What a clip holds around its moment.
constexpr double kBeforeS = 10;
constexpr double kAfterS  = 10;

bool Clipped(ombra::Connection& ombra, game_events::Cs2Event e) {
    return ombra.Settings()[game_events::EventId(e)].String() == "clip";
}

// Marks or saves `m` as the user chose. Both fail while nothing is being recorded: no reason to stop.
// `hold`: a 3K or 4K that may still grow, so the clip waits for that. True when Ombra holds it.
bool Tell(ombra::Connection& ombra, const game_events::Moment& m, bool hold) {
    const std::string choice = ombra.Settings()[game_events::EventId(m.event)].String();
    if (choice != "marker" && choice != "clip") return false;
    ombra.Mark(m.kind, m.label, 0, m.important);
    // While the last clip is open this one joins it: one file, under the last label (Ombra does that).
    if (choice != "clip") return false;
    if (hold && *m.label) return ombra.HoldClip(m.since + kBeforeS, kAfterS, m.label);
    ombra.SaveClip(m.since + kBeforeS, kAfterS, m.label);
    return false;
}

int Cs2(ombra::Connection& ombra) {
    ombra::Cs2Data cs2;
    if (!cs2.Open(ombra)) return 1;
    game_events::Cs2Tracker tracker;
    ombra::Json             state, event;
    bool                    held = false;
    for (;;) {
        if (cs2.Next(state, 500)) {
            const auto moments = tracker.Next(state, GetTickCount64());
            const bool more    = tracker.MoreMayCome([&](game_events::Cs2Event e) { return Clipped(ombra, e); });
            for (const game_events::Moment& m : moments) held |= Tell(ombra, m, more);
            // The round is over, the user died, or this was the most there is: after its last moment.
            if (held && !more) {
                ombra.ReleaseClip();
                held = false;
            }
        }
        while (ombra.PollEvent(event))
            if (event["event"].String() == "stopping") return 0;
        if (ombra.ErrorCode() == "disconnected") return 0;
    }
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    ombra::Connection ombra;
    ombra::Run        run;
    if (!ombra.Open() || !ombra.Hello(&run)) return 1;
    return _stricmp(run.game.c_str(), "cs2.exe") == 0 ? Cs2(ombra) : 0;
}
