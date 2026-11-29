#pragma once

// Opt-in counters only. A zero queue is NOT treated as proof of an underrun or
// of an audio bottleneck: the SDL backend may simply not have been polled at a
// bad moment. This header counts what is produced, queued, dropped by the
// existing full-buffer guard, and estimates consumption from queue deltas.

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace Ship {
namespace BananaAudioDiag {

inline bool Enabled() {
    static const bool enabled = [] {
        const char* profile = std::getenv("SOH_BANANA_PROFILE");
        if (profile != nullptr && (std::strcmp(profile, "1") == 0 || std::strcmp(profile, "2") == 0)) return true;
        const char* diag = std::getenv("SOH_BANANA_DIAG");
        return diag != nullptr && std::strcmp(diag, "1") == 0;
    }();
    return enabled;
}

struct Counters {
    std::atomic<uint64_t> producedFrames{0};
    std::atomic<uint64_t> queuedBytes{0};
    std::atomic<uint64_t> discardedBytes{0};
    std::atomic<uint64_t> discardedCalls{0};
    std::atomic<uint64_t> playCalls{0};
};

inline Counters& Store() {
    static Counters counters;
    return counters;
}

} // namespace BananaAudioDiag
} // namespace Ship
