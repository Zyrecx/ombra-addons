// Motion blur's plan: how many source frames each output frame blends, with which weights, and
// which output frame is due after each source frame. No GPU here, so tests.cpp covers all of it.
//
// The window size and the weighting functions follow Blur (github.com/f0e/blur, GPL-3.0,
// src/vapoursynth/blur.py and blur/weighting.py): window = int(source fps / output fps) * amount,
// bumped to odd, centred on the output frame, with the clip's first and last frames repeated
// past its ends.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <vector>

namespace motion_blur {

constexpr int kMaxWindow = 16;  // the blend shader's limit

enum class Weighting { kEqual, kPyramid, kGaussianSym };

struct Plan {
    double             source_fps = 0;
    int                out_fps    = 0;
    int                window     = 0;  // odd
    std::vector<float> weights;         // `window` of them, summing to 1
};

inline std::vector<float> Normalize(std::vector<double> w) {
    double total = 0;
    for (double x : w) total += x;
    std::vector<float> out;
    for (double x : w) out.push_back(static_cast<float>(x / total));
    return out;
}

inline std::vector<float> Weights(int n, Weighting kind) {
    std::vector<double> w(static_cast<size_t>(n), 1.0);
    const double        half = (n - 1) / 2.0;
    for (int i = 0; i < n; ++i) {
        if (kind == Weighting::kPyramid) w[i] = half - std::abs(i - half) + 1;
        // Blur's gaussian_sym defaults: standard deviation 1 over x in [-2, 2].
        if (kind == Weighting::kGaussianSym) {
            const double x = n > 1 ? -2.0 + 4.0 * i / (n - 1) : 0.0;
            w[i]           = std::exp(-x * x / 2.0);
        }
    }
    return Normalize(std::move(w));
}

// False, with a reason for the user, when the clip is too slow to blur at `out_fps`: below two
// source frames per output frame the window is one frame and nothing would blur.
inline bool MakePlan(double source_fps, int out_fps, double amount, Weighting kind, Plan& plan, std::string& why) {
    const int gap    = static_cast<int>(source_fps / out_fps + 1e-6);
    // A low amount may leave one frame per output frame: the clip at out_fps, unblurred.
    int       window = std::max(1, static_cast<int>(gap * amount + 1e-6));
    if (gap < 2) {
        why = "This clip runs at " + std::to_string(static_cast<int>(std::lround(source_fps))) +
              " fps. Motion blur needs " + std::to_string(2 * out_fps) +
              " fps or more: record at 120 fps or higher, or use Blur, which can interpolate.";
        return false;
    }
    if (window % 2 == 0) ++window;
    window      = std::min(window, kMaxWindow - 1);
    plan        = Plan{source_fps, out_fps, window, Weights(window, kind)};
    return true;
}

// True when source frame `i` is the first one at or past an output frame's time.
inline bool IsTick(int64_t i, double source_fps, int out_fps) {
    const double r = out_fps / source_fps;
    return std::ceil(i * r - 1e-9) < std::ceil((i + 1) * r - 1e-9);
}

// One output frame: the source frames to blend, one per weight, oldest first.
struct Blend {
    int64_t              center = 0;
    std::vector<int64_t> frames;
};

// Feeds source frames in order and says which output frame is due after each.
//
// Each output frame centres its window on a tick frame, so it can be drawn only once the window's
// last frame has arrived, `radius` frames later. Output frames are timed by count from the first
// one handed back, so that first one goes back with frame 0 itself (frame 0 repeated across its
// window, as at the clip's start anyway): handing it back `radius` frames late would put the
// video that far behind the audio.
class Scheduler {
public:
    explicit Scheduler(const Plan& plan) : plan_(plan), radius_((plan.window - 1) / 2) {}

    // After source frame `i` (0, 1, 2, ...) has been stored.
    std::optional<Blend> OnFrame(int64_t i) {
        last_ = i;
        if (IsTick(i, plan_.source_fps, plan_.out_fps)) pending_.push_back(i);
        if (pending_.empty()) return std::nullopt;
        const int64_t c = pending_.front();
        if (c != 0 && c + radius_ > i) return std::nullopt;
        pending_.pop_front();
        return Make(c, i);
    }

    // After the last frame, once per call, until it returns nothing.
    std::optional<Blend> OnFlush() {
        if (pending_.empty() || last_ < 0) return std::nullopt;
        const int64_t c = pending_.front();
        pending_.pop_front();
        return Make(c, last_);
    }

    // Source frames a blend may still read: the store must keep this many, newest first.
    int Depth() const { return plan_.window; }

private:
    Blend Make(int64_t center, int64_t newest) const {
        Blend b{center, {}};
        for (int k = -radius_; k <= radius_; ++k) b.frames.push_back(std::clamp<int64_t>(center + k, 0, newest));
        return b;
    }

    Plan                plan_;
    int                 radius_;
    int64_t             last_ = -1;
    std::deque<int64_t> pending_;
};

}  // namespace motion_blur
