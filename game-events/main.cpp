// Game events: runs while a covered game runs and marks, or clips, what happens to the user in it.
// Confined, and it sees only what the game itself publishes (Counter-Strike 2: cs2_events.h).

#include "ombra.h"
#include "ombra_cs2.h"

#include "cs2_events.h"

namespace {

// What a clip holds around its moment.
constexpr double kBeforeS = 10;
constexpr double kAfterS  = 10;

// Marks or saves `m` as the user chose. Both fail while nothing is being recorded: no reason to stop.
void Tell(ombra::Connection& ombra, const game_events::Moment& m) {
    const std::string choice = ombra.Settings()[game_events::EventId(m.event)].String();
    if (choice != "marker" && choice != "clip") return;
    ombra.Mark(m.kind, m.label, 0, m.important);
    // One more kill while the clip is still open makes it longer (Ombra does that).
    if (choice == "clip") ombra.SaveClip(m.since + kBeforeS, kAfterS, m.label);
}

int Cs2(ombra::Connection& ombra) {
    ombra::Cs2Data cs2;
    if (!cs2.Open(ombra)) return 1;
    game_events::Cs2Tracker tracker;
    ombra::Json             state, event;
    for (;;) {
        if (cs2.Next(state, 500))
            for (const game_events::Moment& m : tracker.Next(state, GetTickCount64())) Tell(ombra, m);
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
