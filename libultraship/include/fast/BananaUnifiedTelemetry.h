#pragma once

#include <chrono>
#include <cstdlib>
#include <cstring>
#include <mutex>

#include <spdlog/spdlog.h>

namespace Fast {
namespace BananaUnifiedTelemetry {

using Clock = std::chrono::steady_clock;

inline bool Enabled() {
    static const bool enabled = [] {
        const char* value = std::getenv("SOH_BANANA_DIAG");
        return value != nullptr && std::strcmp(value, "1") == 0;
    }();
    return enabled;
}

// Cross-TU aggregate; only called by already-instrumented frame/swap paths.
struct Window {
    std::mutex mutex;
    Clock::time_point start{};
    unsigned drawCalls = 0;
    double renderMs = 0, compositeMs = 0, endFrameMs = 0;
    unsigned swapCalls = 0, sleepCalls = 0;
    double limiterMs = 0, sleepMs = 0, sdlSwapMs = 0;
    bool drm = false;
};

inline Window& Get() {
    static Window window;
    return window;
}

// `frameStart` seeds the epoch window; `renderStart` is captured immediately
// before Interpreter::Run and `rendered` immediately after it. Keeping the two
// scopes separate aligns `render` with the Fast3D Run emitter instead of
// including gui->StartDraw/StartFrame (the old ~+0.43 ms bias). No constant is
// subtracted from the measurement.
inline void Draw(Clock::time_point frameStart, Clock::time_point renderStart, Clock::time_point rendered,
                 Clock::time_point composited, Clock::time_point ended) {
    if (!Enabled()) return;
    auto& w = Get();
    std::lock_guard<std::mutex> lock(w.mutex);
    if (w.start == Clock::time_point{}) w.start = frameStart;
    using Ms = std::chrono::duration<double, std::milli>;
    ++w.drawCalls;
    w.renderMs += Ms(rendered - renderStart).count();
    w.compositeMs += Ms(composited - rendered).count();
    w.endFrameMs += Ms(ended - composited).count();
}

inline void Swap(Clock::time_point start, Clock::time_point paced, Clock::time_point swapped, bool drm,
                 double sleepMs) {
    if (!Enabled()) return;
    auto& w = Get();
    std::lock_guard<std::mutex> lock(w.mutex);
    if (w.start == Clock::time_point{}) w.start = start;
    using Ms = std::chrono::duration<double, std::milli>;
    ++w.swapCalls;
    w.drm = drm;
    w.limiterMs += Ms(paced - start).count();
    w.sleepCalls += sleepMs > 0;
    w.sleepMs += sleepMs;
    w.sdlSwapMs += Ms(swapped - paced).count();
    const double elapsed = Ms(swapped - w.start).count();
    if (elapsed < 3000.0) return;
    SPDLOG_INFO("Banana unified epoch={} interval_ms={:.1f} draw_calls={} render={:.2f}ms composite={:.2f}ms "
                "EndFrame_call={:.2f}ms swap_calls={} (not confirmed flips) pacing={} limiter={:.2f}ms "
                "SDL_sleep_calls={} sleep={:.2f}ms SDL_GL_SwapWindow={:.2f}ms",
                std::chrono::duration_cast<std::chrono::milliseconds>(w.start.time_since_epoch()).count(), elapsed,
                w.drawCalls, w.drawCalls ? w.renderMs / w.drawCalls : 0.0,
                w.drawCalls ? w.compositeMs / w.drawCalls : 0.0,
                w.drawCalls ? w.endFrameMs / w.drawCalls : 0.0, w.swapCalls,
                w.drm ? "DRM" : "software", w.swapCalls ? w.limiterMs / w.swapCalls : 0.0, w.sleepCalls,
                w.swapCalls ? w.sleepMs / w.swapCalls : 0.0,
                w.swapCalls ? w.sdlSwapMs / w.swapCalls : 0.0);
    w.start = swapped;
    w.drawCalls = w.swapCalls = w.sleepCalls = 0;
    w.renderMs = w.compositeMs = w.endFrameMs = 0;
    w.limiterMs = w.sleepMs = w.sdlSwapMs = 0;
}

} // namespace BananaUnifiedTelemetry
} // namespace Fast
