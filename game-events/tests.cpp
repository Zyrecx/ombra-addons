// Tests for cs2_events.h, on posts shaped like CS2's. Prints each failure; exits 1 if any.

#include "cs2_events.h"

#include <cmath>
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

using namespace game_events;
using ombra::Json;

// One post: a competitive match's live round, about the user, unless a test changes it. CS2 sends
// most numbers as strings.
struct Post {
    std::string mode = "competitive", map = "de_dust2", phase = "live", round = "live", who = "1", team = "CT";
    int         kills = 0, total = 0, assists = 0, health = 100, ct = 0, t = 0;
    bool        numbers = false;

    Json N(int n) const { return numbers ? Json(n) : Json(std::to_string(n)); }
    Json Make() const {
        Json s;
        s.Set("provider", Json().Set("steamid", "1"));
        if (!map.empty()) {
            Json m;
            m.Set("mode", mode).Set("name", map).Set("phase", phase);
            m.Set("team_ct", Json().Set("score", N(ct))).Set("team_t", Json().Set("score", N(t)));
            s.Set("map", m).Set("round", Json().Set("phase", round));
        }
        Json p;
        p.Set("steamid", who).Set("team", team);
        p.Set("state", Json().Set("health", N(health)).Set("round_kills", N(kills)));
        p.Set("match_stats", Json().Set("kills", N(total)).Set("assists", N(assists)));
        s.Set("player", p);
        return s;
    }
};

struct Rig {
    Cs2Tracker          tracker;
    std::vector<Moment> last;
    uint64_t            now = 1000;

    // The settings of the moments `p` brings, `seconds` after the post before it.
    std::string At(const Post& p, double seconds = 1) {
        now += static_cast<uint64_t>(seconds * 1000);
        last = tracker.Next(p.Make(), now);
        std::string ids;
        for (const Moment& m : last) ids += (ids.empty() ? "" : " ") + std::string(EventId(m.event));
        return ids;
    }
    bool Since(size_t i, double seconds) const { return i < last.size() && std::abs(last[i].since - seconds) < 0.01; }
    std::string Label(size_t i) const { return i < last.size() ? last[i].label : "none"; }
};

void Rounds() {
    Rig  r;
    Post p;
    p.round = "freezetime";
    CHECK(r.At(p) == "");
    p.round = "live";
    CHECK(r.At(p) == "");
    p.kills = p.total = 1;
    CHECK(r.At(p, 30) == "cs2_kill");
    CHECK(r.At(p, 10) == "");  // a heartbeat
    p.kills = p.total = 2;
    CHECK(r.At(p, 5) == "cs2_kill");
    p.kills = p.total = 3;
    CHECK(r.At(p, 5) == "cs2_3k");
    CHECK(r.Since(0, 20));  // the round's first kill
    CHECK(r.Label(0) == "3K");
    p.kills = p.total = 5;  // two in one post
    CHECK(r.At(p, 5) == "cs2_4k cs2_ace");
    CHECK(r.Since(1, 25));
    CHECK(r.Label(1) == "Ace");
    p.round = "freezetime", p.kills = 0;
    CHECK(r.At(p, 10) == "");
    p.round = "live", p.kills = 1, p.total = 6;
    CHECK(r.At(p, 40) == "cs2_kill");
    p.kills = 3, p.total = 8;
    CHECK(r.At(p, 4) == "cs2_kill cs2_3k");
    CHECK(r.Since(1, 4));  // this round's first kill, not the last round's
    // A new round whose first post already has a kill.
    p.kills = 1, p.total = 9;
    CHECK(r.At(p, 60) == "cs2_kill");
}

// How long a 3K's clip waits for a 4K or an ace.
void MoreMayCome() {
    const auto all  = [](Cs2Event) { return true; };
    const auto quad = [](Cs2Event e) { return e == Cs2Event::kQuad; };
    const auto none = [](Cs2Event) { return false; };
    Rig  r;
    Post p;
    CHECK(!r.tracker.MoreMayCome(all));  // no post yet
    r.At(p);
    p.kills = p.total = 3;
    CHECK(r.At(p) == "cs2_kill cs2_kill cs2_3k");
    CHECK(r.tracker.MoreMayCome(all));
    CHECK(r.tracker.MoreMayCome(quad));
    CHECK(!r.tracker.MoreMayCome(none));
    p.kills = p.total = 4;
    r.At(p);
    CHECK(r.tracker.MoreMayCome(all));
    CHECK(!r.tracker.MoreMayCome(quad));  // it came
    p.round = "over";
    r.At(p);
    CHECK(!r.tracker.MoreMayCome(all));  // the round is decided
    p.kills = p.total = 5;
    CHECK(r.At(p) == "cs2_kill");  // after the end: no ace
    CHECK(!r.tracker.MoreMayCome(all));
    p.round = "freezetime", p.kills = 0;
    r.At(p);
    CHECK(!r.tracker.MoreMayCome(all));
    p.round = "live", p.kills = 2, p.total = 7;
    r.At(p);
    p.round = "over", p.kills = 3, p.total = 8;  // the kill that ended the round
    CHECK(r.At(p) == "cs2_3k");
    CHECK(!r.tracker.MoreMayCome(all));

    // What ends it: dying, watching someone else, the half, the main menu.
    for (int how = 0; how < 4; ++how) {
        Rig  one;
        Post q;
        one.At(q);
        q.kills = q.total = 3;
        one.At(q);
        CHECK(one.tracker.MoreMayCome(all));
        if (how == 0) q.health = 0;
        if (how == 1) q.who = "2";
        if (how == 2) q.phase = "intermission";
        if (how == 3) q.map = "";
        one.At(q);
        CHECK(!one.tracker.MoreMayCome(all));
    }
    Rig  dm;  // no rounds, no 3K
    Post d;
    d.mode = "deathmatch";
    dm.At(d);
    CHECK(!dm.tracker.MoreMayCome(all));
}

void NumbersAsNumbers() {
    Rig  r;
    Post p;
    p.numbers = true;
    CHECK(r.At(p) == "");
    p.kills = p.total = 1;
    CHECK(r.At(p) == "cs2_kill");
    p.health = 0;
    CHECK(r.At(p) == "cs2_death");
}

// The add-on starts mid-round: what it finds isn't news, what follows is.
void StartedMidRound() {
    Rig  r;
    Post p;
    p.kills = 2, p.total = 14, p.assists = 3;
    CHECK(r.At(p) == "");
    p.kills = 3, p.total = 15;
    CHECK(r.At(p, 5) == "cs2_3k");
    CHECK(r.Since(0, 5));  // no further back than it saw
    p.assists = 4;
    CHECK(r.At(p) == "cs2_assist");
}

void Spectating() {
    Rig  r;
    Post me;
    CHECK(r.At(me) == "");
    me.health = 0;
    CHECK(r.At(me) == "cs2_death");
    CHECK(r.At(me) == "");
    Post mate;
    mate.who = "2", mate.kills = 4, mate.total = 20;
    CHECK(r.At(mate) == "");
    mate.kills = 5, mate.total = 21;
    CHECK(r.At(mate) == "");
    me.kills = me.total = 1;  // a grenade of the user's, found out when the view comes back
    CHECK(r.At(me) == "");
    me.round = "freezetime", me.health = 100, me.kills = 0;
    CHECK(r.At(me) == "");
    me.round = "live";
    CHECK(r.At(me) == "");
    CHECK(r.At(mate) == "cs2_death");  // CS2 may switch without a post at 0 health
    CHECK(r.At(mate) == "");
    CHECK(r.At(me) == "");
    me.kills = 1, me.total = 2;
    CHECK(r.At(me) == "cs2_kill");
}

void WarmupAndMenu() {
    Rig  r;
    Post p;
    p.phase = "warmup";
    CHECK(r.At(p) == "");
    p.kills = p.total = 3, p.health = 0;
    CHECK(r.At(p) == "");
    p.phase = "live", p.kills = p.total = 0, p.health = 100;
    CHECK(r.At(p) == "");
    p.kills = p.total = 1;
    CHECK(r.At(p) == "cs2_kill");
    Post menu;
    menu.map = "";
    CHECK(r.At(menu) == "");
    p.kills = 2, p.total = 9;  // another match, joined late
    CHECK(r.At(p) == "");
    p.map = "de_nuke", p.kills = 3, p.total = 12;
    CHECK(r.At(p) == "");
}

// No rounds: kills only, never a 3K out of the third.
void Deathmatch() {
    Rig  r;
    Post p;
    p.mode = "deathmatch";
    CHECK(r.At(p) == "");
    for (int n = 1; n <= 6; ++n) {
        p.kills = p.total = n;
        CHECK(r.At(p) == "cs2_kill");
    }
    p.phase = "gameover", p.ct = 3;
    CHECK(r.At(p) == "");
}

void Casual() {
    Rig  r;
    Post p;
    p.mode = "casual";
    CHECK(r.At(p) == "");
    p.kills = p.total = 5;
    CHECK(r.At(p) == "cs2_kill cs2_kill cs2_3k cs2_4k cs2_ace");
    CHECK(r.Label(4) == "5K");
}

void MatchEnd() {
    for (const bool ct : {true, false}) {
        Rig  r;
        Post p;
        p.team = ct ? "CT" : "T";
        p.ct = 12, p.t = 7;
        CHECK(r.At(p) == "");
        p.phase = "gameover", p.round = "over", p.ct = 13, p.kills = p.total = 1;  // the last kill with it
        CHECK(r.At(p) == "cs2_kill cs2_match");
        CHECK(r.last.size() == 2 && r.last[1].event == (ct ? Cs2Event::kWin : Cs2Event::kLoss));
        CHECK(r.At(p) == "");
        p.kills = p.total = 2;  // after the end
        CHECK(r.At(p) == "");
    }
    Rig  tie;
    Post p;
    p.ct = 12, p.t = 11;
    CHECK(tie.At(p) == "");
    p.phase = "gameover", p.t = 12;
    CHECK(tie.At(p) == "");
    Rig started_on_the_scoreboard;
    p.t = 5;
    CHECK(started_on_the_scoreboard.At(p) == "");
    // Dead at the end, watching a teammate: still the user's match.
    Rig watching;
    p.phase = "live";
    CHECK(watching.At(p) == "");
    p.who = "2";
    CHECK(watching.At(p) == "cs2_death");
    p.phase = "gameover", p.ct = 13;
    CHECK(watching.At(p) == "cs2_match");
    // A half's last kill comes with the break.
    Rig  half;
    Post h;
    CHECK(half.At(h) == "");
    h.phase = "intermission", h.round = "over", h.kills = h.total = 1;
    CHECK(half.At(h) == "cs2_kill");
}

}  // namespace

int main() {
    Rounds();
    MoreMayCome();
    NumbersAsNumbers();
    StartedMidRound();
    Spectating();
    WarmupAndMenu();
    Deathmatch();
    Casual();
    MatchEnd();
    if (g_failures) {
        std::printf("%d failed\n", g_failures);
        return 1;
    }
    std::printf("game-events: all passed\n");
    return 0;
}
