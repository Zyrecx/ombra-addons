// Mini player: what is playing, with its cover and buttons, on a panel. Windows knows it from the app
// that plays (GlobalSystemMediaTransportControlsSessionManager); Ombra draws the panel and tells which button was
// pressed. What is played is never logged or kept.

#include "ombra.h"

#include "cover.h"
#include "player.h"

#include <shlwapi.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Storage.Streams.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#pragma comment(lib, "windowsapp.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "ole32.lib")

namespace {

using namespace winrt::Windows::Media::Control;
namespace Streams = winrt::Windows::Storage::Streams;
using Manager = GlobalSystemMediaTransportControlsSessionManager;
using Media   = GlobalSystemMediaTransportControlsSession;

constexpr char kPanel[] = "player";

// How often Ombra's messages are looked at: a pressed button waits no longer than this. Shorter while
// an answer is on its way, longer while the panel can't be seen.
constexpr DWORD kLookMs = 50, kBusyLookMs = 10, kHiddenLookMs = 200;
// A new song comes as several changes in a row: they are read once, this long after the first.
constexpr uint64_t kSettleMs = 80;
// Nothing here waits for another app, which may hang. Without an answer for this long it is asked again later.
// GetCurrentSession would wait, so it isn't used. GetSessions has a thread of its own and is waited for as long
// as it takes: until then the list stays as it was.
constexpr uint64_t kAnswerMs = 2000, kForever = UINT64_MAX;
// Between two songs some players stop, or have no title: for this long they stay as they were.
constexpr uint64_t kGapMs = 1500;
// A new song's words wait this long for its cover, so the panel changes once.
constexpr uint64_t kCoverMs = 500;
// A new list of sessions waits this long for all of them to say what they play.
constexpr uint64_t kListMs = 300;
constexpr uint64_t kMaxPicture = 16 * 1024 * 1024;

using Words  = GlobalSystemMediaTransportControlsSessionMediaProperties;
using Medias = winrt::Windows::Foundation::Collections::IVectorView<Media>;

// A question to Windows or another app, whose answer is looked for now and then.
template <typename T>
class Question {
public:
    enum class State { kNone, kWaiting, kAnswered, kFailed };

    void Ask(winrt::Windows::Foundation::IAsyncOperation<T> op, uint64_t now, uint64_t patience = kAnswerMs) {
        op_ = std::move(op), since_ = now, patience_ = patience;
    }
    bool Asked() const { return op_ != nullptr; }
    void Drop() {
        const auto op = std::exchange(op_, nullptr);
        try {
            if (op) op.Cancel();
        } catch (const winrt::hresult_error&) {
        }
    }

    // An answer or a failure is told once.
    State Look(uint64_t now, T& answer) {
        using winrt::Windows::Foundation::AsyncStatus;
        if (!op_) return State::kNone;
        const auto op = std::exchange(op_, nullptr);
        try {
            const AsyncStatus status = op.Status();
            if (status == AsyncStatus::Started && now - since_ < patience_) {
                op_ = op;
                return State::kWaiting;
            }
            if (status == AsyncStatus::Completed) {
                answer = op.GetResults();
                return State::kAnswered;
            }
            if (status == AsyncStatus::Started) op.Cancel();
        } catch (const winrt::hresult_error&) {
        }
        return State::kFailed;
    }

private:
    winrt::Windows::Foundation::IAsyncOperation<T> op_{nullptr};
    uint64_t                                       since_ = 0, patience_ = 0;
};

winrt::Windows::Foundation::IAsyncOperation<Medias> ReadSessions(Manager from) {
    co_await winrt::resume_background();  // doesn't return while one of the apps hangs
    co_return from.GetSessions();
}

// The picture's file. Null when it is empty or absurdly large.
winrt::Windows::Foundation::IAsyncOperation<Streams::IBuffer> ReadPicture(Streams::IRandomAccessStreamReference from) {
    co_await winrt::resume_background();  // the picture may be the app's own object, and the app may hang
    const auto     stream = co_await from.OpenReadAsync();
    const uint64_t size   = stream.Size();
    if (!size || size > kMaxPicture) co_return nullptr;
    co_return co_await stream.ReadAsync(Streams::Buffer(static_cast<uint32_t>(size)), static_cast<uint32_t>(size), Streams::InputStreamOptions::None);
}

class Player {
public:
    explicit Player(ombra::Connection& ombra) : ombra_(ombra), changed_(CreateEventW(nullptr, FALSE, TRUE, nullptr)) {}

    // Looks after everything that is due, then returns: how long until it should be called again, unless
    // Changed() is set before.
    DWORD Tick() {
        const uint64_t now = GetTickCount64();
        if (!manager_) {
            Open(now);
            return manager_ || opening_.Asked() ? kBusyLookMs : kLookMs;
        }
        if (heard_.exchange(false) && !due_) due_ = now + kSettleMs;
        const bool settled = due_ && now >= due_;
        if (settled) due_ = 0;

        bool look = settled || (recheck_ && now >= recheck_);
        if (watch_retry_.Due(now) || (settled && apps_changed_.exchange(false))) watch_ = true;
        if (watch_ && !sessions_asked_.Asked()) {  // one at a time: each unanswered one holds a thread
            watch_ = false;
            sessions_asked_.Ask(ReadSessions(manager_), now, kForever);
        }
        Watch(now);
        if (!manager_) return kLookMs;
        for (const auto& app : coming_) ReadWords(*app, true, now);
        if (Adopt(now)) look = true;
        for (const auto& app : apps_)
            if (ReadWords(*app, settled, now)) look = true;
        if (LookForCover(now)) look = true;
        if (look) {
            List(now);
            Follow(follower_.Look(Sessions()), now);
        }
        const bool busy = cover_asked_.Asked() || !coming_.empty() || std::any_of(apps_.begin(), apps_.end(), [](const auto& a) { return a->asked.Asked(); });
        return busy ? kBusyLookMs : kLookMs;
    }

    // Set when what is played may have changed.
    HANDLE Changed() const { return changed_.get(); }

    // The panel again, as the settings now want it.
    void Show() {
        ombra::Json layout = mini_player::Layout(track_, ombra_.Settings()["layout"].String() == "large");
        std::string now    = layout.IsNull() ? std::string() : layout.Dump();
        if (now == sent_) return;
        const bool ok = now.empty() ? ombra_.HidePanel(kPanel) : ombra_.ShowPanel(kPanel, std::move(layout));
        if (ok) sent_ = std::move(now);
    }

    // Whether a panel is up. Without one Ombra's "shown" says nothing: the player has to look on for something to play.
    bool Up() const { return !sent_.empty(); }

    // What a press does comes back as a change of the app's own.
    void Press(const std::string& button) {
        if (button == "switch") return Follow(follower_.Switch(Sessions()), GetTickCount64());
        if (!shown_) return;
        const Media& media = shown_->media;
        try {
            if (button == "toggle") {
                const auto info     = media.GetPlaybackInfo();
                const auto controls = info ? info.Controls() : nullptr;
                if (controls && track_.playing && controls.IsPauseEnabled()) media.TryPauseAsync();
                else if (controls && !track_.playing && controls.IsPlayEnabled()) media.TryPlayAsync();
                else media.TryTogglePlayPauseAsync();
            }
            if (button == "next") media.TrySkipNextAsync();
            if (button == "previous") media.TrySkipPreviousAsync();
        } catch (const winrt::hresult_error&) {
            Lost(GetTickCount64());
        }
    }

private:
    // One session of an app.
    struct App {
        std::string                           name;  // the app's
        Media                                 media{nullptr};
        std::atomic<bool>                     words_changed{true}, cover_changed{false};
        bool                                  settled = false;  // the change can be read, once an earlier question is answered
        Question<Words>                       asked;
        mini_player::Retry                    retry;
        std::string                           title, artist;  // the last it had
        bool                                  answered = false, silent = true;  // it said what it plays; that was nothing
        Streams::IRandomAccessStreamReference picture{nullptr};
        bool                                  can_toggle = false, can_next = false, can_previous = false;
        mini_player::Session                  session;
        bool                                  listed = false;  // it has something to play
        uint64_t                              gap    = 0;      // since when it hasn't, while still listed
        Media::PlaybackInfoChanged_revoker    on_playback;
        Media::MediaPropertiesChanged_revoker on_words;
    };

    void Heard() {
        heard_ = true;
        SetEvent(changed_.get());
    }

    // A session failed: it closed, which comes as a change too, or the service is gone, which nothing tells.
    void Lost(uint64_t now) {
        if (!watch_retry_.Waiting()) watch_retry_.Failed(now);
    }

    void Open(uint64_t now) {
        try {
            Manager manager{nullptr};
            const auto state = opening_.Look(now, manager);
            if (state == Question<Manager>::State::kAnswered && manager) {
                on_apps_ = manager.SessionsChanged(winrt::auto_revoke, [this](auto&&, auto&&) {
                    apps_changed_ = true;
                    Heard();
                });
                manager_ = manager;
                return;
            }
            if (state == Question<Manager>::State::kWaiting) return;
            if (state == Question<Manager>::State::kNone) {
                if (!asked_once_ || open_retry_.Due(now)) opening_.Ask(Manager::RequestAsync(), now), asked_once_ = true;
                return;
            }
        } catch (const winrt::hresult_error&) {
        }
        if (!std::exchange(told_, true)) ombra_.Log("Windows' media service doesn't answer; trying again");
        asked_once_ = true;
        open_retry_.Failed(now);
    }

    // Hears of every app's changes, not only the followed one's: another may start to play. The new list
    // takes over once each has said what it plays, by which it is recognised.
    void Watch(uint64_t now) {
        Medias     sessions{nullptr};
        const auto state = sessions_asked_.Look(now, sessions);
        if (state == Question<Medias>::State::kNone || state == Question<Medias>::State::kWaiting) return;
        coming_.clear();
        if (!adopt_by_) adopt_by_ = now + kListMs;
        try {
            if (!sessions) throw winrt::hresult_error(E_FAIL);
            for (const Media& media : sessions) {
#ifdef MINI_PLAYER_ONLY_APP  // a test build leaves the other apps alone
                if (media.SourceAppUserModelId() != MINI_PLAYER_ONLY_APP) continue;
#endif
                auto app         = std::make_shared<App>();
                app->name        = winrt::to_string(media.SourceAppUserModelId());
                app->media       = media;
                app->on_playback = media.PlaybackInfoChanged(winrt::auto_revoke, [this](auto&&, auto&&) { Heard(); });
                app->on_words    = media.MediaPropertiesChanged(winrt::auto_revoke, [this, weak = std::weak_ptr(app)](auto&&, auto&&) {
                    if (const auto a = weak.lock()) a->words_changed = a->cover_changed = true;
                    Heard();
                });
                coming_.push_back(std::move(app));
            }
            watch_retry_.Answered();
            watch_failed_ = 0;
        } catch (const winrt::hresult_error&) {  // one closed meanwhile, or the service is gone
            coming_.clear();
            adopt_by_ = 0;
            watch_    = false;  // not before the retry
            watch_retry_.Failed(now);
            if (++watch_failed_ < 3) return;
            watch_failed_ = 0;
            manager_      = nullptr;
            asked_once_   = false;
            apps_changed_ = heard_ = true;
        }
    }

    // Asks for the app's words when they changed. True when an answer, or none, came of it.
    bool ReadWords(App& app, bool settled, uint64_t now) {
        Words      words{nullptr};
        const auto state = app.asked.Look(now, words);
        bool       ok    = false;
        if (state == Question<Words>::State::kAnswered) {
            try {
                if (words) {
                    std::string title  = mini_player::OneLine(winrt::to_string(words.Title()));
                    std::string artist = mini_player::OneLine(winrt::to_string(words.Artist()));
                    app.silent         = title.empty() && artist.empty();
                    if (!app.silent) {
                        if (app.answered && (title != app.title || artist != app.artist)) app.cover_changed = true;
                        app.picture = words.Thumbnail();
                        app.title   = std::move(title);
                        app.artist  = std::move(artist);
                    }
                    app.answered = ok = true;
                }
            } catch (const winrt::hresult_error&) {
            }
        }
        const bool told = state == Question<Words>::State::kAnswered || state == Question<Words>::State::kFailed;
        if (told && ok) app.retry.Answered();
        if (told && !ok) app.retry.Failed(now);  // what it said last stays
        if (app.retry.Due(now)) app.words_changed = settled = true;
        if (settled) app.settled = app.words_changed;
        if (app.settled && !app.asked.Asked()) {
            app.settled = app.words_changed = false;
            try {
                app.asked.Ask(app.media.TryGetMediaPropertiesAsync(), now);
            } catch (const winrt::hresult_error&) {
                app.retry.Failed(now);
                return true;
            }
        }
        return told;
    }

    // The new list in place of the old, each session with what is known of it. False while it waits for one to answer.
    bool Adopt(uint64_t time) {
        if (!adopt_by_ || (time < adopt_by_ && std::any_of(coming_.begin(), coming_.end(), [](const auto& a) { return a->asked.Asked(); }))) return false;
        adopt_by_ = 0;
        const auto known = [](const std::vector<std::shared_ptr<App>>& apps) {
            std::vector<mini_player::Known> out;
            for (const auto& a : apps) out.push_back({a->name, a->title, a->artist, a->session.id});
            return out;
        };
        std::vector<mini_player::Known> now = known(coming_);
        mini_player::Name(known(apps_), now, last_id_);
        for (size_t i = 0; i < coming_.size(); ++i) {
            App& app       = *coming_[i];
            app.session.id = now[i].id;
            for (const auto& old : apps_) {
                if (old->session.id != app.session.id) continue;
                if (app.silent) app.title = old->title, app.artist = old->artist, app.picture = old->picture;
                if (!app.answered) app.silent = old->silent, app.answered = old->answered;
                if (app.title != old->title || app.artist != old->artist || old->cover_changed) app.cover_changed = true;
                app.session = old->session, app.listed = old->listed, app.gap = old->gap;
                app.can_toggle = old->can_toggle, app.can_next = old->can_next, app.can_previous = old->can_previous;
                if (shown_ == old) shown_ = coming_[i];
                break;
            }
        }
        followed_ = nullptr;
        apps_     = std::exchange(coming_, {});
        return true;
    }

    // Which of them have something to play, and what they allow.
    void List(uint64_t now) {
        using Status = GlobalSystemMediaTransportControlsSessionPlaybackStatus;
        recheck_ = 0;
        for (const auto& app : apps_) {
            bool has = false;
            try {
                const auto   info   = app->media.GetPlaybackInfo();
                const Status status = info ? info.PlaybackStatus() : Status::Closed;
                has = (status == Status::Playing || status == Status::Paused || status == Status::Changing) && !app->silent;
                if (has) {
                    if (status != Status::Changing) app->session.playing = status == Status::Playing;  // else between two songs
                    const auto controls = info.Controls();
                    app->can_toggle     = controls && ((app->session.playing ? controls.IsPauseEnabled() : controls.IsPlayEnabled()) ||
                                                   controls.IsPlayPauseToggleEnabled());
                    app->can_next       = controls && controls.IsNextEnabled();
                    app->can_previous   = controls && controls.IsPreviousEnabled();
                }
            } catch (const winrt::hresult_error&) {  // another app's trouble is no reason to end
                has = false;
                Lost(now);
            }
            if (has) {
                app->listed = true, app->gap = 0;
            } else if (app->listed) {
                if (!app->gap) app->gap = now;
                if (now - app->gap >= kGapMs) app->listed = app->session.playing = false, app->gap = 0;
                else recheck_ = recheck_ ? (std::min)(recheck_, app->gap + kGapMs) : app->gap + kGapMs;
            }
        }
    }

    std::vector<std::shared_ptr<App>> Listed() const {
        std::vector<std::shared_ptr<App>> out;
        for (const auto& app : apps_)
            if (app->listed) out.push_back(app);
        return out;
    }

    std::vector<mini_player::Session> Sessions() const {
        std::vector<mini_player::Session> out;
        for (const auto& app : Listed()) out.push_back(app->session);
        return out;
    }

    // The panel is about this one of the listed now; -1: about none.
    void Follow(int pick, uint64_t now) {
        const auto listed = Listed();
        followed_         = pick < 0 ? nullptr : listed[static_cast<size_t>(pick)];
        if (!followed_) {
            track_ = {};
            shown_ = nullptr;
            cover_asked_.Drop();
            cover_of_.clear();
            hold_ = 0;
            return Show();
        }
        App& app = *followed_;
        // Its picture comes with its words: not from the old ones while new ones are on their way.
        if (!app.asked.Asked() && !app.words_changed && (app.cover_changed.exchange(false) || cover_of_ != app.session.id)) {
            cover_of_ = app.session.id;
            cover_retry_.Answered();
            AskForCover(now);
        }
        if (hold_ && !SongShown()) return;  // until its cover is there; buttons still mean the one shown
        shown_              = followed_;
        track_              = {};
        track_.title        = app.title;
        track_.artist       = app.artist;
        track_.cover        = cover_of_ == app.session.id ? cover_ : std::string();
        track_.playing      = app.session.playing;
        track_.can_toggle   = app.can_toggle;
        track_.can_next     = app.can_next;
        track_.can_previous = app.can_previous;
        track_.others       = listed.size() > 1;
        Show();
    }

    // Whether the panel is about the followed one's song already.
    bool SongShown() const { return shown_ && shown_ == followed_ && track_.title == shown_->title && track_.artist == shown_->artist; }

    void AskForCover(uint64_t now) {
        cover_asked_.Drop();
        hold_ = 0;
        if (!followed_ || !followed_->picture) return TakeCover({});
        try {
            cover_asked_.Ask(ReadPicture(followed_->picture), now);
            hold_ = now + kCoverMs;
        } catch (const winrt::hresult_error&) {
            TakeCover({});
        }
    }

    // True when the panel should be looked at again.
    bool LookForCover(uint64_t now) {
        if (!followed_) return false;  // none, or a new list was just taken over: in a moment
        if (followed_->session.id == cover_of_ && cover_retry_.Due(now)) {
            AskForCover(now);
            hold_ = 0;  // the panel is up without it already
        }
        Streams::IBuffer file{nullptr};
        const auto       state = cover_asked_.Look(now, file);
        if (state == Question<Streams::IBuffer>::State::kAnswered) {
            cover_retry_.Answered();
            Microsoft::WRL::ComPtr<IStream> in;
            if (file && file.Length()) in.Attach(SHCreateMemStream(file.data(), file.Length()));
            TakeCover(in ? mini_player::SmallCover(in.Get()) : std::string());
        } else if (state == Question<Streams::IBuffer>::State::kFailed) {
            cover_retry_.Failed(now);
            if (!SongShown()) TakeCover({});
        } else if (hold_ && now >= hold_) {
            if (!SongShown()) cover_.clear();  // the last song's
        } else {
            return false;
        }
        hold_ = 0;
        return true;
    }

    // Hands the cover over to Ombra, unless it is the one it has.
    void TakeCover(std::string jpeg) {
        if (jpeg == cover_file_ && !cover_.empty()) return;
        cover_      = jpeg.empty() ? std::string() : ombra_.AddPicture(jpeg.data(), jpeg.size());
        cover_file_ = std::move(jpeg);
    }

    ombra::Connection& ombra_;
    winrt::handle      changed_;
    std::atomic<bool>  heard_{true}, apps_changed_{true};
    uint64_t           due_     = 0;  // when to read what changed
    uint64_t           recheck_ = 0;  // when a gap ends

    Manager            manager_{nullptr};
    Question<Manager>  opening_;
    mini_player::Retry open_retry_;
    bool               asked_once_ = false, told_ = false;

    std::vector<std::shared_ptr<App>> apps_, coming_;  // in use, and the next list while they answer
    uint64_t                          adopt_by_ = 0;  // when it takes over at the latest; 0: there is none
    bool                              watch_ = false;  // the list is to be asked for
    Question<Medias>                  sessions_asked_;
    mini_player::Retry                watch_retry_;
    int                               watch_failed_ = 0;
    uint64_t                          last_id_      = 0;
    std::shared_ptr<App>              followed_, shown_;  // the one meant, and the one the panel is about until its song is ready
    mini_player::Follower             follower_;
    mini_player::Track                track_;

    Question<Streams::IBuffer> cover_asked_;
    mini_player::Retry         cover_retry_;
    std::string                cover_, cover_file_;  // its name at Ombra, and what was handed over
    std::string                cover_of_;            // the session it is from
    uint64_t                   hold_ = 0;            // until when the panel waits for it
    std::string                sent_;                // the layout that is up, empty for none

    Manager::SessionsChanged_revoker on_apps_;
};

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    winrt::init_apartment();
    ombra::Connection ombra;
    ombra::Run        run;
    if (!ombra.Open() || !ombra.Hello(&run)) return 1;
    Player player(ombra);

    bool        shown = true;  // until Ombra says otherwise: with no panel up it says nothing
    ombra::Json event;
    for (;;) {
        while (ombra.PollEvent(event)) {
            const std::string& name = event["event"].String();
            if (name == "stopping") return 0;
            if (name == "panel_button") player.Press(event["button"].String());
            if (name == "settings") player.Show();
            if (name == "panels" && player.Up()) shown = event["shown"].Bool();
        }
        if (!ombra.ErrorCode().empty()) return 0;  // Ombra closed
        if (!shown) {  // a change waits until the panel can be seen
            Sleep(kHiddenLookMs);
            continue;
        }
        WaitForSingleObject(player.Changed(), player.Tick());
    }
}
