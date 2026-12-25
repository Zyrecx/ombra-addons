// Counter-Strike 2: turns the states CS2 posts (Valve's Game State Integration) into moments worth
// a marker or a clip. No I/O and no clock of its own: tests.cpp replays posts through it.
//
// A post is a whole state and never says what happened, so a moment is a difference between two
// posts about the user. `player` can be someone else (a teammate watched after dying): those posts
// say nothing about the user's kills.
#pragma once

#include "ombra.h"

#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

namespace game_events {

enum class Cs2Event { kKill, kTriple, kQuad, kAce, kDeath, kAssist, kWin, kLoss };

struct Moment {
    Cs2Event    event     = Cs2Event::kKill;
    const char* kind      = "";     // the marker's
    const char* label     = "";     // "3K", "Ace"; the same in every language
    bool        important = false;
    double      since     = 0;      // seconds since the streak it completes began (a 3K's first kill)
};

// The setting that says what to do with it.
inline const char* EventId(Cs2Event e) {
    switch (e) {
        case Cs2Event::kKill:   return "cs2_kill";
        case Cs2Event::kTriple: return "cs2_3k";
        case Cs2Event::kQuad:   return "cs2_4k";
        case Cs2Event::kAce:    return "cs2_ace";
        case Cs2Event::kDeath:  return "cs2_death";
        case Cs2Event::kAssist: return "cs2_assist";
        case Cs2Event::kWin:
        case Cs2Event::kLoss:   return "cs2_match";
    }
    return "";
}

class Cs2Tracker {
public:
    // The moments between the last post and `state`, which came at `now_ms` (any steady clock).
    std::vector<Moment> Next(const ombra::Json& state, uint64_t now_ms) {
        std::vector<Moment> out;
        const ombra::Json&  map = state["map"];
        if (!map.IsObject()) {  // the main menu
            *this = Cs2Tracker();
            return out;
        }
        const std::string& phase = map["phase"].String();
        const std::string& round = state["round"]["phase"].String();
        const std::string& mode  = map["mode"].String();
        // Rounds, and two teams with a score: elsewhere (deathmatch) `round_kills` just grows.
        const bool rounds = mode == "competitive" || mode == "scrimcomp2v2" || mode == "casual";
        const bool live   = phase == "live";
        const bool ended  = phase_ == "live" && !live && phase != "warmup";
        // A warmup's kills don't count; the post that ends a half or the match may bring its last one.
        if ((!live && !ended) || map["name"].String() != map_) have_ = false;
        map_   = map["name"].String();
        phase_ = phase;
        // A round is decided once a post says "over". The kill that ended it may come in that same post;
        // one in a later post is a kill, but no part of a 3K, 4K or ace.
        const bool decided = round == "over" && round_ == "over";
        round_ = round;
        Player(state, mode, rounds && !decided, live, now_ms, out);
        streak_open_ = rounds && live && have_ && in_step_ && alive_ && round == "live";

        // Told once a match; one already over when the add-on started isn't news.
        if (ended && phase == "gameover" && rounds && !team_.empty()) {
            const int ct = Int(map["team_ct"]["score"]), t = Int(map["team_t"]["score"]);
            if (ct != t) {
                const bool won = (ct > t) == (team_ == "CT");
                out.push_back({won ? Cs2Event::kWin : Cs2Event::kLoss, won ? "win" : "loss"});
            }
        }
        return out;
    }

    // True while the user may still get this round's 3K, 4K or ace, of those `wanted` says yes to.
    template <typename Wanted>
    bool MoreMayCome(const Wanted& wanted) const {
        return streak_open_ && ((kills_ < 3 && wanted(Cs2Event::kTriple)) || (kills_ < 4 && wanted(Cs2Event::kQuad)) ||
                                (kills_ < 5 && wanted(Cs2Event::kAce)));
    }

private:
    // Numbers come as numbers or as strings, by field.
    static int Int(const ombra::Json& v) {
        return v.IsString() ? std::atoi(v.String().c_str()) : static_cast<int>(v.Number());
    }

    // What the post says about the user.
    void Player(const ombra::Json& state, const std::string& mode, bool rounds, bool live, uint64_t now_ms,
                std::vector<Moment>& out) {
        const ombra::Json& player = state["player"];
        const std::string& me     = state["provider"]["steamid"].String();
        const std::string& who    = player["steamid"].String();
        if (me.empty() || who != me || !player["state"].IsObject()) {
            // Watching someone else mid-round: the user died, even if no post showed them at 0 health.
            if (have_ && in_step_ && alive_ && !me.empty() && !who.empty() && who != me &&
                state["round"]["phase"].String() == "live")
                out.push_back({Cs2Event::kDeath, "death"});
            alive_   = false;
            in_step_ = false;
            return;
        }
        if (player["team"].String() == "CT" || player["team"].String() == "T") team_ = player["team"].String();
        if (!live && !have_) return;

        const int  kills   = Int(player["state"]["round_kills"]);
        const int  assists = Int(player["match_stats"]["assists"]);
        const int  total   = Int(player["match_stats"]["kills"]);
        const bool alive   = Int(player["state"]["health"]) > 0;
        if (have_ && (total < total_ || assists < assists_)) have_ = false;  // another match on the same map
        if (!have_) {
            streak_ms_ = now_ms;  // the first look at a match: what came before it has no known time
        } else {
            const int before = kills < kills_ ? 0 : kills_;  // fewer: a new round began
            if (before == 0) streak_ms_ = now_ms;
            // Back from watching someone: what a grenade did meanwhile has no known time either.
            if (in_step_ || kills < kills_) {
                for (int n = before + 1; n <= kills; ++n) out.push_back(Kill(n, mode, rounds, now_ms));
                if (assists > assists_) out.push_back({Cs2Event::kAssist, "assist"});
            }
            if (in_step_ && alive_ && !alive) out.push_back({Cs2Event::kDeath, "death"});
        }
        have_    = true;
        in_step_ = true;
        kills_   = kills;
        assists_ = assists;
        total_   = total;
        alive_   = alive;
    }

    // The round's `n`th kill. `rounds`: it counts towards a 3K, 4K or ace.
    Moment Kill(int n, const std::string& mode, bool rounds, uint64_t now_ms) const {
        const double since = static_cast<double>(now_ms - streak_ms_) / 1000;
        if (rounds && n == 3) return {Cs2Event::kTriple, "kill", "3K", true, since};
        if (rounds && n == 4) return {Cs2Event::kQuad, "kill", "4K", true, since};
        // Casual's enemies are ten: five of them are no ace.
        if (rounds && n == 5) return {Cs2Event::kAce, "kill", mode == "casual" ? "5K" : "Ace", true, since};
        return {Cs2Event::kKill, "kill"};
    }

    std::string map_, phase_, team_;
    std::string round_;              // the last post's round phase
    bool        have_      = false;  // the numbers below are this match's
    bool        in_step_   = false;  // the last post was about the user
    bool        alive_     = false;
    bool        streak_open_ = false;  // the round goes on and the user is alive in it
    int         kills_     = 0;      // this round's
    int         assists_   = 0;
    int         total_     = 0;
    uint64_t    streak_ms_ = 0;      // when the round's first kill was seen
};

}  // namespace game_events
