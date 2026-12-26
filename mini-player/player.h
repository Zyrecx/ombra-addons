// The mini player's decisions, without Windows: which player it follows and what its panel says.
#pragma once

#include "ombra.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace mini_player {

// One app that has something to play, as Windows tells it.
struct Session {
    std::string id;
    bool        playing = false;
    bool        current = false;  // the one Windows gives the media keys to
};

// Which of the players the panel is about. By itself it goes where something plays; the one the user
// switched to it keeps, until that one closes, or is paused and another starts.
class Follower {
public:
    // The players as they are now. The index of the one to show, -1 with none.
    int Look(const std::vector<Session>& sessions) {
        int pick = Find(sessions, id_);
        if (chosen_ && pick >= 0) {
            if (!sessions[static_cast<size_t>(pick)].playing) {
                const int started = Started(sessions);
                if (started >= 0) pick = started, chosen_ = false;
            }
        } else {
            pick    = Best(sessions);
            chosen_ = false;
        }
        return Keep(sessions, pick);
    }

    // The user's press: on to the next of them.
    int Switch(const std::vector<Session>& sessions) {
        if (sessions.size() < 2) return Look(sessions);
        chosen_ = true;
        return Keep(sessions, (Find(sessions, id_) + 1) % static_cast<int>(sessions.size()));
    }

private:
    static int Find(const std::vector<Session>& sessions, const std::string& id) {
        for (size_t i = 0; i < sessions.size(); ++i)
            if (sessions[i].id == id) return static_cast<int>(i);
        return -1;
    }

    // One that plays before one that doesn't, then the one followed, then Windows' choice. So a paused
    // player doesn't lose the panel to another paused one.
    int Best(const std::vector<Session>& sessions) const {
        int best = -1, best_score = -1;
        for (size_t i = 0; i < sessions.size(); ++i) {
            const Session& s     = sessions[i];
            const int      score = (s.playing ? 4 : 0) + (s.id == id_ ? 2 : 0) + (s.current ? 1 : 0);
            if (score > best_score) best = static_cast<int>(i), best_score = score;
        }
        return best;
    }

    // One that plays now and didn't at the last look.
    int Started(const std::vector<Session>& sessions) const {
        for (size_t i = 0; i < sessions.size(); ++i)
            if (sessions[i].playing && std::find(playing_.begin(), playing_.end(), sessions[i].id) == playing_.end()) return static_cast<int>(i);
        return -1;
    }

    int Keep(const std::vector<Session>& sessions, int pick) {
        id_ = pick < 0 ? std::string() : sessions[static_cast<size_t>(pick)].id;
        playing_.clear();
        for (const Session& s : sessions)
            if (s.playing) playing_.push_back(s.id);
        return pick;
    }

    std::string              id_;
    bool                     chosen_ = false;  // by the user
    std::vector<std::string> playing_;         // at the last look
};

// A session as far as it can be recognised: Windows makes new objects of all of them whenever one opens
// or closes, and an app can have several.
struct Known {
    std::string app, title, artist;
    std::string id;  // empty: not named yet
};

// Gives each of `now` the id it had in `before`: by what it plays, else as the only one left of its app.
// The others get a new one, counted by `last`.
inline void Name(std::vector<Known> before, std::vector<Known>& now, uint64_t& last) {
    const auto take = [&](Known& k, size_t i) {
        k.id = std::move(before[i].id);
        before.erase(before.begin() + static_cast<std::ptrdiff_t>(i));
    };
    for (Known& k : now)
        for (size_t i = 0; i < before.size(); ++i)
            if (before[i].app == k.app && before[i].title == k.title && before[i].artist == k.artist) {
                take(k, i);
                break;
            }
    for (Known& k : now) {
        if (!k.id.empty()) continue;
        const auto left   = std::count_if(now.begin(), now.end(), [&](const Known& o) { return o.id.empty() && o.app == k.app; });
        const auto had    = std::count_if(before.begin(), before.end(), [&](const Known& o) { return o.app == k.app; });
        if (left == 1 && had == 1)
            take(k, static_cast<size_t>(std::find_if(before.begin(), before.end(), [&](const Known& o) { return o.app == k.app; }) - before.begin()));
    }
    for (Known& k : now)
        if (k.id.empty()) k.id = std::to_string(++last);
}

// When to ask again an app that didn't answer: after 2 s, then ever later, up to a minute.
class Retry {
public:
    void Failed(uint64_t now) {
        at_ = now + (std::min)(uint64_t{2000} << times_, uint64_t{60000});
        if (times_ < 5) ++times_;
    }
    void Answered() { at_ = 0, times_ = 0; }
    // True once, when the time has come.
    bool Due(uint64_t now) {
        if (!at_ || now < at_) return false;
        at_ = 0;
        return true;
    }

private:
    uint64_t at_    = 0;
    int      times_ = 0;
};

// A player's words as one line, which is all a panel takes: control characters and line separators
// become spaces, and none stay at the ends.
inline std::string OneLine(const std::string& s) {
    std::string out;
    const auto  at = [&](size_t i) { return i < s.size() ? static_cast<unsigned char>(s[i]) : 0u; };
    for (size_t i = 0; i < s.size(); ++i) {
        const unsigned c = at(i);
        if (c < 0x20 || c == 0x7f) {
            out += ' ';
        } else if (c == 0xc2 && at(i + 1) >= 0x80 && at(i + 1) <= 0x9f) {  // U+0080 to U+009F
            out += ' ', i += 1;
        } else if (c == 0xe2 && at(i + 1) == 0x80 && (at(i + 2) == 0xa8 || at(i + 2) == 0xa9)) {  // U+2028, U+2029
            out += ' ', i += 2;
        } else {
            out += s[i];
        }
    }
    const size_t from = out.find_first_not_of(' ');
    return from == std::string::npos ? std::string() : out.substr(from, out.find_last_not_of(' ') - from + 1);
}

// A text of at most `max` bytes, cut between characters.
inline std::string Cut(std::string s, size_t max) {
    if (s.size() <= max) return s;
    while (max > 0 && (static_cast<unsigned char>(s[max]) & 0xc0) == 0x80) --max;
    s.resize(max);
    return s;
}

struct Track {
    std::string title, artist;
    std::string cover;  // its name at Ombra; empty: none
    bool        playing = false;
    bool        can_toggle = false, can_next = false, can_previous = false;
    bool        others = false;  // there are other players to switch to
};

inline constexpr int kText = 150;       // the most a title takes, and the large cover's side
inline constexpr int kSmallCover = 44;

// The panel, in one row or with the cover large on top. Null with nothing to show.
inline ombra::Json Layout(const Track& track, bool large) {
    using ombra::Json;
    if (track.title.empty() && track.artist.empty()) return Json();
    const char* align = large ? "center" : "start";

    const auto line = [&](const std::string& text) {
        return Json::Object().Set("text", Cut(text, 256)).Set("align", align).Set("max_width", kText);
    };
    Json lines = Json::Array();
    lines.Push(line(track.title.empty() ? track.artist : track.title).Set("weight", "semibold"));
    if (!track.title.empty() && !track.artist.empty()) lines.Push(line(track.artist).Set("size", 12).Set("color", "muted"));

    const int side = large ? kText : kSmallCover;
    Json      cover;
    if (track.cover.empty()) {
        const int icon = large ? 66 : 20;  // with its room on both sides exactly the cover's side
        Json      box  = Json::Array();
        box.Push(Json::Object().Set("icon", "music").Set("size", icon).Set("color", "muted"));
        cover = Json::Object().Set("column", std::move(box)).Set("pad", (side - icon) / 2).Set("background", "#8080802e").Set("radius", "theme");
    } else {
        cover = Json::Object().Set("picture", track.cover).Set("width", side).Set("height", side).Set("radius", "theme");
    }

    const auto button = [](const char* name, const char* icon, bool enabled) {
        Json b = Json::Object().Set("button", name).Set("icon", icon);
        if (!enabled) b.Set("enabled", false);
        return b;
    };
    const auto other   = [&] { return button("switch", "switch", true).Set("color", "muted"); };
    Json       toggle  = button("toggle", track.playing ? "pause" : "play", track.can_toggle);
    Json       buttons = Json::Array();
    if (large) toggle.Set("primary", true);
    buttons.Push(button("previous", "previous", track.can_previous));
    buttons.Push(std::move(toggle));
    buttons.Push(button("next", "next", track.can_next));
    if (!large && track.others) buttons.Push(other());
    Json controls = Json::Object().Set("row", std::move(buttons)).Set("gap", 4);
    if (large && track.others) {
        // As much room before the three as the switch takes after them: Pause stays under the cover's middle.
        Json row = Json::Array();
        row.Push(Json::Object().Set("bar", 0).Set("width", 28).Set("height", 1).Set("opacity", 0));
        row.Push(std::move(controls));
        row.Push(other());
        controls = Json::Object().Set("row", std::move(row)).Set("gap", 1);
    }

    Json parts = Json::Array();
    parts.Push(std::move(cover));
    parts.Push(Json::Object().Set("column", std::move(lines)).Set("gap", 2).Set("align", align));
    parts.Push(std::move(controls));
    if (large) return Json::Object().Set("column", std::move(parts)).Set("gap", 10).Set("align", "center");
    return Json::Object().Set("row", std::move(parts)).Set("gap", 12);
}

}  // namespace mini_player
