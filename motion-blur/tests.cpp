// Tests for blur_plan.h. Prints each failure; exits 1 if any.

#include "blur_plan.h"

#include <cmath>
#include <cstdio>
#include <set>

namespace {

int g_failures = 0;

#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            std::printf("%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #cond); \
            ++g_failures;                                               \
        }                                                               \
    } while (0)

using namespace motion_blur;

Plan PlanFor(double fps, double amount = 1.0, Weighting kind = Weighting::kEqual) {
    Plan        plan;
    std::string why;
    CHECK(MakePlan(fps, 60, amount, kind, plan, why));
    return plan;
}

void WindowSizes() {
    CHECK(PlanFor(120).window == 3);  // 2, bumped to odd
    CHECK(PlanFor(144).window == 3);
    CHECK(PlanFor(180).window == 3);
    CHECK(PlanFor(240).window == 5);
    CHECK(PlanFor(360).window == 7);
    CHECK(PlanFor(240, 0.5).window == 3);
    CHECK(PlanFor(120, 0.25).window == 1);  // too little to blend two frames: none
    CHECK(PlanFor(120, 0.25).weights == std::vector<float>{1});
    CHECK(PlanFor(960, 4).window == kMaxWindow - 1);
    for (double fps : {30.0, 60.0, 90.0, 119.0}) {
        Plan        plan;
        std::string why;
        CHECK(!MakePlan(fps, 60, 1.0, Weighting::kEqual, plan, why));
        CHECK(why.find("120 fps") != std::string::npos);
    }
}

void WeightsSumToOne() {
    for (Weighting kind : {Weighting::kEqual, Weighting::kPyramid, Weighting::kGaussianSym}) {
        for (int n : {3, 5, 7, 15}) {
            const std::vector<float> w = Weights(n, kind);
            double                   sum = 0;
            for (float x : w) sum += x;
            CHECK(static_cast<int>(w.size()) == n);
            CHECK(std::abs(sum - 1) < 1e-5);
            CHECK(std::abs(w[0] - w[n - 1]) < 1e-6);  // all three are symmetric
        }
    }
    const std::vector<float> p = Weights(3, Weighting::kPyramid);  // 1 2 1
    CHECK(std::abs(p[1] - 0.5f) < 1e-6 && std::abs(p[0] - 0.25f) < 1e-6);
}

// Runs a whole clip of `frames` source frames through the scheduler.
struct Outcome {
    std::vector<Blend>   blends;
    std::vector<int64_t> handed_at;  // the call each was handed back in; frames + k for flush call k
    int                  most_per_call = 0;
};

Outcome RunClip(const Plan& plan, int64_t frames) {
    Scheduler s(plan);
    Outcome   o;
    for (int64_t i = 0; i < frames; ++i) {
        if (auto b = s.OnFrame(i)) {
            o.blends.push_back(*b);
            o.handed_at.push_back(i);
        }
    }
    for (int64_t k = 0; auto b = s.OnFlush(); ++k) {
        o.blends.push_back(*b);
        o.handed_at.push_back(frames + k);
    }
    return o;
}

void OneOutputPerTick() {
    for (double fps : {120.0, 144.0, 165.0, 240.0, 360.0}) {
        const Plan    plan   = PlanFor(fps);
        const int64_t frames = static_cast<int64_t>(fps * 10) + 7;  // 10 s and a bit
        const Outcome o      = RunClip(plan, frames);

        int64_t ticks = 0;
        for (int64_t i = 0; i < frames; ++i) ticks += IsTick(i, fps, 60);
        CHECK(static_cast<int64_t>(o.blends.size()) == ticks);
        CHECK(std::abs(ticks - (frames * 60.0 / fps)) < 1.0);

        const int radius = (plan.window - 1) / 2;
        for (size_t k = 0; k < o.blends.size(); ++k) {
            const Blend& b = o.blends[k];
            CHECK(static_cast<int>(b.frames.size()) == plan.window);
            // In tick order, each tick once, centred on it.
            if (k > 0) CHECK(b.center > o.blends[k - 1].center);
            CHECK(IsTick(b.center, fps, 60));
            // Output k shows the source near k / 60 s: its tick is the first frame at or past it.
            CHECK(std::abs(b.center / fps - k / 60.0) < 1.0 / fps + 1e-9);
            // Never more than one hand-back per call, never a frame not yet seen, and every
            // frame it reads still in the store.
            if (k > 0) CHECK(o.handed_at[k] > o.handed_at[k - 1]);
            const int64_t newest = std::min(o.handed_at[k], frames - 1);
            for (int64_t f : b.frames) {
                CHECK(f >= 0 && f <= newest);
                CHECK(newest - f < plan.window);
            }
            // A full window wherever the clip has one.
            if (b.center >= radius && b.center + radius < frames && k > 0)
                CHECK(b.frames.front() == b.center - radius && b.frames.back() == b.center + radius);
        }
        // The first output goes back with frame 0, so the video starts at the audio's time.
        CHECK(o.handed_at[0] == 0 && o.blends[0].center == 0);
        // The flush stays inside Ombra's limit.
        CHECK(o.handed_at.back() - frames < static_cast<int64_t>(fps));
    }
}

}  // namespace

int main() {
    WindowSizes();
    WeightsSumToOne();
    OneOutputPerTick();
    if (g_failures) std::printf("%d failed\n", g_failures);
    return g_failures ? 1 : 0;
}
