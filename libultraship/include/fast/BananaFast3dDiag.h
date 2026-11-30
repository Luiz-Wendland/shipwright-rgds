#pragma once

// Opt-in Fast3D/GLES diagnostics for the BananaOS RG DS Plus port.
//
// Enabled only with SOH_BANANA_PROFILE=2 (the existing Fast3D detail gate).
// When disabled, every recorder is a single cached-bool branch: no clock reads,
// no hashes, no extra GL calls. Phase timings are sampled 1/N (cheap integer
// counters still run on every call); see SOH_BANANA_DIAG_PHASE_SAMPLE and
// SOH_BANANA_DIAG_GPU_SAMPLE. Async GPU timing uses timer queries only; there
// is deliberately no glFinish/glReadPixels synchronization.

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <spdlog/spdlog.h>

namespace Fast {
namespace BananaFast3dDiag {

using Clock = std::chrono::steady_clock;
using Milli = std::chrono::duration<double, std::milli>;

// Fast3dWindow disables the old frame profiler when SOH_BANANA_DIAG=1, while
// Interpreter's detail report only checks SOH_BANANA_PROFILE=2. Accept either
// gate so backend instrumentation works in both captures. Both reporters are
// independent: this header owns ONE 3 s window and never re-measures the whole
// DrawTriangles call already timed in Interpreter::Flush.
inline bool Enabled() {
    static const bool enabled = [] {
        const char* diag = std::getenv("SOH_BANANA_DIAG");
        if (diag != nullptr && std::strcmp(diag, "1") == 0) return true;
        const char* profile = std::getenv("SOH_BANANA_PROFILE");
        return profile != nullptr && std::strcmp(profile, "2") == 0;
    }();
    return enabled;
}

inline unsigned ReadSampleEvery(const char* name, unsigned fallback) {
    const char* value = std::getenv(name);
    if (value == nullptr) return fallback;
    long parsed = std::strtol(value, nullptr, 10);
    if (parsed < 1) parsed = 1;
    if (parsed > 256) parsed = 256;
    return static_cast<unsigned>(parsed);
}

inline unsigned PhaseSampleEvery() {
    static const unsigned every = ReadSampleEvery("SOH_BANANA_DIAG_PHASE_SAMPLE", 8);
    return every;
}

inline unsigned GpuSampleEvery() {
    static const unsigned every = ReadSampleEvery("SOH_BANANA_DIAG_GPU_SAMPLE", 16);
    return every;
}

// Transform-clock cadence for GfxSpVertex; the clock is read only on sampled
// batches and only for the transform loop itself.
inline unsigned VtxSampleEvery() {
    static const unsigned every = ReadSampleEvery("SOH_BANANA_DIAG_VTX_SAMPLE", 8);
    return every;
}

inline constexpr uint64_t kFnvBasis = 1469598103934665603ULL;
inline constexpr uint64_t kFnvPrime = 1099511628211ULL;
inline constexpr int kSubframeSlots = 8;
inline constexpr int kMaxBatchSlots = 64;

// Opt-in probe for the raw-vertex residency experiment. "probe" only counts
// byte-exact reuse candidates; no GPU path is implemented here.
enum class RawVtxMode { Off, Probe };
inline RawVtxMode RawVtxGate() {
    static const RawVtxMode mode = [] {
        const char* value = std::getenv("SOH_BANANA_RAW_VTX");
        if (value != nullptr && (std::strcmp(value, "probe") == 0 || std::strcmp(value, "1") == 0)) {
            return RawVtxMode::Probe;
        }
        return RawVtxMode::Off;
    }();
    return mode;
}

inline uint64_t Mix(uint64_t hash, uint64_t value) {
    return (hash ^ value) * kFnvPrime;
}

struct PhaseTotals {
    double depthMs = 0.0;
    double uniformsMs = 0.0;
    double vertexPrepMs = 0.0;
    double uploadMs = 0.0;
    double attribMs = 0.0;
    double drawMs = 0.0;
    uint64_t bytes = 0;
    uint64_t triangles = 0;
    uint64_t sampledCalls = 0;
};

struct SubframeStats {
    uint64_t runs = 0;
    uint64_t commands = 0;
    uint64_t draws = 0;
    uint64_t bytes = 0;
    uint64_t triangles = 0;
    uint64_t fingerprint = kFnvBasis; // accumulated over the reporting window

    // F3DVtx (pre-transform) accounting, accumulated per subframe index.
    uint64_t verticesLoaded = 0;
    uint64_t verticesDrawn = 0;
    uint64_t vtxRawBytes = 0;
    uint64_t vtxFinalBytes = 0;
    uint64_t vtxRawHash = kFnvBasis;
    uint64_t vtxMatrixHash = kFnvBasis;
    uint64_t vtxLightHash = kFnvBasis;

    // Byte-exact per-batch comparison against subframe 0 of the same tick.
    uint64_t batchExactVertices = 0;
    uint64_t batchComparableVertices = 0;
    uint64_t batchExactBytes = 0;
};

// All fields are written on the render thread only; no atomics needed.
struct State {
    PhaseTotals sampled{};
    uint64_t totalDraws = 0;
    uint64_t mappedDraws = 0;
    uint64_t bufferDataCalls = 0;
    uint64_t reallocDraws = 0;
    uint64_t attribCalls = 0;
    uint64_t shaderUniformCalls = 0;
    uint64_t sampledAttribCalls = 0;
    uint64_t sampledShaderUniformCalls = 0;
    double shaderUniformMs = 0.0;
    uint64_t clockReads = 0;
    uint64_t gpuSamples = 0;
    uint64_t gpuDisjoint = 0;
    uint64_t gpuUnavailable = 0;
    double gpuNsTotal = 0.0;
    uint64_t commandSamples = 0;

    // VBO streaming A/B (SOH_BANANA_VBO_MODE). Plain render-thread counters,
    // no clock reads when the diag gate itself is off.
    uint64_t streamDraws = 0;
    uint64_t streamBytes = 0;
    uint64_t streamMaps = 0;
    uint64_t streamSubDataCalls = 0;
    uint64_t streamFallbacks = 0;
    uint64_t streamWraps = 0;
    uint64_t streamRetires = 0;
    uint64_t streamDeletes = 0;
    uint64_t fenceCreates = 0;
    uint64_t fencePolls = 0;
    uint64_t fenceSignaled = 0;
    uint64_t peakRunBytes = 0;

    // F3DVtx transform instrumentation (opt-in, sampled clock only). Hash time
    // is measured separately and excluded from vtxTransformMs.
    uint64_t vtxSpCalls = 0;
    uint64_t vtxTransformSamples = 0;
    double vtxTransformMs = 0.0;
    double vtxHashMs = 0.0;

    // Bounded per-batch raw keys for byte-exact comparison. Slot alignment is
    // against subframe 0 of the current tick; HUD-only batches are conservative
    // mismatches rather than false positives.
    uint64_t vtxBatchHashes[kSubframeSlots][kMaxBatchSlots] = {};
    uint64_t vtxBatchVertices[kSubframeSlots][kMaxBatchSlots] = {};
    uint64_t vtxBatchMatrixHashes[kSubframeSlots][kMaxBatchSlots] = {};
    uint64_t vtxBatchLightHashes[kSubframeSlots][kMaxBatchSlots] = {};
    uint16_t vtxBatchCounts[kSubframeSlots] = {};
    uint64_t vtxBatchOverflow = 0;
    uint64_t lastBatchExactVertices[kSubframeSlots] = {};
    uint64_t lastBatchComparableVertices[kSubframeSlots] = {};
    uint64_t lastBatchExactBytes[kSubframeSlots] = {};

    // SOH_BANANA_RAW_VTX=probe: residency candidates only, no GPU path.
    uint64_t rawVtxProbeBatches = 0;
    uint64_t rawVtxProbeVertices = 0;
    uint64_t rawVtxProbeBytes = 0;

    SubframeStats subframes[kSubframeSlots];
    uint64_t subframeOverflow = 0;

    // Per-tick fingerprints, finalized when a new tick starts at index 0.
    int currentIndex = -1;
    int previousIndex = -1;
    uint64_t tickHashes[kSubframeSlots] = {};
    uint64_t lastTickHashes[kSubframeSlots] = {};
    // Per-tick raw-vertex hashes/counts, mirrored at the next tick boundary so
    // subframe reuse can be compared inside one tick (not across the 3 s window).
    uint64_t vtxTickRawHashes[kSubframeSlots] = {};
    uint64_t lastVtxTickRawHashes[kSubframeSlots] = {};
    uint64_t vtxTickVertices[kSubframeSlots] = {};
    uint64_t lastVtxTickVertices[kSubframeSlots] = {};
    int lastTickCount = 0;
    int tickCount = 0;
};

inline State& Store() {
    static State state;
    return state;
}

inline void AddClockReads(uint64_t count) {
    Store().clockReads += count;
}

// Streaming counters are incremented only from the OGL backend when a
// non-baseline SOH_BANANA_VBO_MODE is selected. They are reported in the same
// 3 s window as the existing phase report; there is no per-draw logging.
inline void RecordStreamDraw(uint64_t bytes, bool mapped) {
    State& s = Store();
    ++s.streamDraws;
    s.streamBytes += bytes;
    if (mapped) ++s.streamMaps;
}

inline void RecordStreamSubData() {
    ++Store().streamSubDataCalls;
}

inline void RecordStreamFallback() {
    ++Store().streamFallbacks;
}

inline void RecordStreamWrap() {
    ++Store().streamWraps;
}

inline void RecordStreamRetire() {
    ++Store().streamRetires;
}

inline void RecordStreamDelete() {
    ++Store().streamDeletes;
}

inline void RecordFenceCreate() {
    ++Store().fenceCreates;
}

inline void RecordFencePoll(bool signaled) {
    State& s = Store();
    ++s.fencePolls;
    if (signaled) ++s.fenceSignaled;
}

inline void RecordPeakRunBytes(uint64_t bytes) {
    State& s = Store();
    if (bytes > s.peakRunBytes) s.peakRunBytes = bytes;
}

// Called once per GfxSpVertex batch with a cheap hash of the *raw* F3DVtx
// bytes and of the effective matrix/light state. No large matrix is copied.
inline bool RecordVtxBatch(uint64_t vertices, uint64_t rawBytes, uint64_t rawHash, uint64_t matrixHash,
                           uint64_t lightHash) {
    State& s = Store();
    const int idx = s.currentIndex;
    if (idx < 0 || idx >= kSubframeSlots) {
        return false;
    }
    SubframeStats& sf = s.subframes[idx];
    sf.verticesLoaded += vertices;
    sf.vtxRawBytes += rawBytes;
    sf.vtxRawHash = Mix(Mix(sf.vtxRawHash, rawHash), vertices);
    sf.vtxMatrixHash = Mix(sf.vtxMatrixHash, matrixHash);
    sf.vtxLightHash = Mix(sf.vtxLightHash, lightHash);
    s.vtxTickRawHashes[idx] = Mix(Mix(s.vtxTickRawHashes[idx], rawHash), vertices);
    s.vtxTickVertices[idx] += vertices;

    const uint16_t slot = s.vtxBatchCounts[idx];
    if (slot >= kMaxBatchSlots) {
        ++s.vtxBatchOverflow;
        return false;
    }
    s.vtxBatchHashes[idx][slot] = rawHash;
    s.vtxBatchVertices[idx][slot] = vertices;
    s.vtxBatchMatrixHashes[idx][slot] = matrixHash;
    s.vtxBatchLightHashes[idx][slot] = lightHash;
    ++s.vtxBatchCounts[idx];

    // Subframe 0 finishes before later subframes run. Compare by slot; a
    // HUD-only batch in subframe 0 shifts alignment and stays a mismatch.
    bool exact = false;
    if (idx > 0 && slot < s.vtxBatchCounts[0]) {
        exact = vertices != 0 && vertices == s.vtxBatchVertices[0][slot] && rawHash == s.vtxBatchHashes[0][slot] &&
                matrixHash == s.vtxBatchMatrixHashes[0][slot] && lightHash == s.vtxBatchLightHashes[0][slot];
        sf.batchComparableVertices += vertices;
        if (exact) {
            sf.batchExactVertices += vertices;
            sf.batchExactBytes += rawBytes;
            if (RawVtxGate() != RawVtxMode::Off) {
                ++s.rawVtxProbeBatches;
                s.rawVtxProbeVertices += vertices;
                s.rawVtxProbeBytes += rawBytes;
            }
        }
    }
    return exact;
}

inline void RecordVtxDraw(uint64_t drawnVertices, uint64_t finalBytes) {
    State& s = Store();
    const int idx = s.currentIndex;
    if (idx >= 0 && idx < kSubframeSlots) {
        SubframeStats& sf = s.subframes[idx];
        sf.verticesDrawn += drawnVertices;
        sf.vtxFinalBytes += finalBytes;
    }
}

inline void RecordVtxTransform(double transformMs, double hashMs, bool sampled) {
    State& s = Store();
    ++s.vtxSpCalls;
    if (sampled) {
        s.vtxTransformMs += transformMs;
        s.vtxHashMs += hashMs;
        ++s.vtxTransformSamples;
    }
}

inline int ClampIndex(int index) {
    if (index < 0) return 0;
    if (index >= kSubframeSlots) return kSubframeSlots - 1;
    return index;
}

// Called at Interpreter::Run entry with mInterpolationIndex (reset to 0 by the
// port at each game tick, then incremented after each successful draw).
inline void SetCurrentIndex(int index) {
    State& s = Store();
    if (index == 0 && s.previousIndex > 0) {
        for (int i = 0; i < kSubframeSlots; ++i) {
            s.lastTickHashes[i] = s.tickHashes[i];
            s.tickHashes[i] = kFnvBasis;
            s.lastVtxTickRawHashes[i] = s.vtxTickRawHashes[i];
            s.vtxTickRawHashes[i] = kFnvBasis;
            s.lastVtxTickVertices[i] = s.vtxTickVertices[i];
            s.vtxTickVertices[i] = 0;
            s.lastBatchExactVertices[i] = s.subframes[i].batchExactVertices;
            s.lastBatchComparableVertices[i] = s.subframes[i].batchComparableVertices;
            s.lastBatchExactBytes[i] = s.subframes[i].batchExactBytes;
            s.subframes[i].batchExactVertices = 0;
            s.subframes[i].batchComparableVertices = 0;
            s.subframes[i].batchExactBytes = 0;
            s.vtxBatchCounts[i] = 0;
        }
        s.lastTickCount = s.previousIndex + 1 <= kSubframeSlots ? s.previousIndex + 1 : kSubframeSlots;
        s.tickCount = 0;
    }
    s.currentIndex = ClampIndex(index);
    s.previousIndex = index;
    if (index >= 0 && index < kSubframeSlots) {
        ++s.subframes[index].runs;
        if (index + 1 > s.tickCount) s.tickCount = index + 1;
    } else {
        ++s.subframeOverflow;
    }
}

// Called for every command in Interpreter::Run: the tick fingerprint covers
// the integral command stream, not a 1/4 sample.
inline void RecordCommand(uint32_t w0, uint32_t w1) {
    State& s = Store();
    const int idx = s.currentIndex;
    if (idx >= 0 && idx < kSubframeSlots) {
        s.tickHashes[idx] = Mix(Mix(s.tickHashes[idx], w0), w1);
        ++s.commandSamples;
    }
}

inline void RecordRun(uint64_t commands) {
    State& s = Store();
    const int idx = s.currentIndex;
    if (idx >= 0 && idx < kSubframeSlots) {
        s.subframes[idx].commands += commands;
        s.tickHashes[idx] = Mix(s.tickHashes[idx], commands);
    }
}

struct DrawPhases {
    double depthMs = 0.0;
    double uniformsMs = 0.0;
    double vertexPrepMs = 0.0;
    double uploadMs = 0.0;
    double drawMs = 0.0;
    uint64_t bytes = 0;
    uint64_t triangles = 0;
    uint64_t fingerprint = kFnvBasis;
    bool usedMap = false;
    unsigned bufferDataCalls = 0;
    unsigned reallocs = 0;
};

inline void RecordDraw(const DrawPhases& phases, bool sampled) {
    State& s = Store();
    ++s.totalDraws;
    s.mappedDraws += phases.usedMap ? 1u : 0u;
    s.bufferDataCalls += phases.bufferDataCalls;
    s.reallocDraws += phases.reallocs;
    const int idx = s.currentIndex;
    if (idx >= 0 && idx < kSubframeSlots) {
        SubframeStats& sf = s.subframes[idx];
        ++sf.draws;
        sf.bytes += phases.bytes;
        sf.triangles += phases.triangles;
        sf.fingerprint = Mix(sf.fingerprint, phases.fingerprint);
        s.tickHashes[idx] = Mix(s.tickHashes[idx], phases.fingerprint);
    }
    if (sampled) {
        PhaseTotals& totals = s.sampled;
        totals.depthMs += phases.depthMs;
        totals.uniformsMs += phases.uniformsMs;
        totals.vertexPrepMs += phases.vertexPrepMs;
        totals.uploadMs += phases.uploadMs;
        totals.drawMs += phases.drawMs;
        totals.bytes += phases.bytes;
        totals.triangles += phases.triangles;
        ++totals.sampledCalls;
    }
}

// Per-shader binding / uniform work happens in LoadShader/UnloadShader rather
// than inside DrawTriangles; record it in the same window for attribution.
inline void RecordAttribs(double ms, bool sampled) {
    State& s = Store();
    ++s.attribCalls;
    if (sampled) {
        s.sampled.attribMs += ms;
        ++s.sampledAttribCalls;
    }
}

inline void RecordShaderUniforms(double ms, bool sampled) {
    State& s = Store();
    ++s.shaderUniformCalls;
    if (sampled) {
        s.shaderUniformMs += ms;
        ++s.sampledShaderUniformCalls;
    }
}

inline void RecordGpu(uint64_t nanoseconds, bool disjoint) {
    State& s = Store();
    if (disjoint) {
        ++s.gpuDisjoint;
        return;
    }
    s.gpuNsTotal += static_cast<double>(nanoseconds);
    ++s.gpuSamples;
}

inline void RecordGpuUnavailable() {
    ++Store().gpuUnavailable;
}

// Copy accumulated counters out and reset only the accumulation fields.
// Index/tick fingerprint state survives report boundaries.
inline State Consume() {
    State out = Store();
    State& live = Store();
    live.sampled = PhaseTotals{};
    live.totalDraws = 0;
    live.mappedDraws = 0;
    live.bufferDataCalls = 0;
    live.reallocDraws = 0;
    live.attribCalls = 0;
    live.shaderUniformCalls = 0;
    live.sampledAttribCalls = 0;
    live.sampledShaderUniformCalls = 0;
    live.shaderUniformMs = 0.0;
    live.clockReads = 0;
    live.gpuSamples = 0;
    live.gpuDisjoint = 0;
    live.gpuUnavailable = 0;
    live.gpuNsTotal = 0.0;
    live.commandSamples = 0;
    live.streamDraws = 0;
    live.streamBytes = 0;
    live.streamMaps = 0;
    live.streamSubDataCalls = 0;
    live.streamFallbacks = 0;
    live.streamWraps = 0;
    live.streamRetires = 0;
    live.streamDeletes = 0;
    live.fenceCreates = 0;
    live.fencePolls = 0;
    live.fenceSignaled = 0;
    live.peakRunBytes = 0;
    live.vtxSpCalls = 0;
    live.vtxTransformSamples = 0;
    live.vtxTransformMs = 0.0;
    live.vtxHashMs = 0.0;
    live.vtxBatchOverflow = 0;
    live.rawVtxProbeBatches = 0;
    live.rawVtxProbeVertices = 0;
    live.rawVtxProbeBytes = 0;
    for (int i = 0; i < kSubframeSlots; ++i) {
        live.vtxBatchCounts[i] = 0;
        live.subframes[i] = SubframeStats{};
    }
    live.subframeOverflow = 0;
    return out;
}

// Called once per frame from the OGL backend. Own cadence: independent of the
// unified epoch and of the existing Fast3D detail report, so the three reports
// never share (or double-consume) the same counters.
inline void ReportIfDue() {
    if (!Enabled()) return;
    static auto nextReport = Clock::now() + std::chrono::milliseconds(3000);
    const auto now = Clock::now();
    if (now < nextReport) return;
    const double intervalMs = Milli(now - nextReport).count() + 3000.0;
    nextReport = now + std::chrono::milliseconds(3000);

    const State s = Consume();
    uint64_t runs = 0, draws = 0;
    for (int i = 0; i < kSubframeSlots; ++i) {
        runs += s.subframes[i].runs;
        draws += s.subframes[i].draws;
    }
    if (runs == 0) runs = 1;
    const uint64_t sampledCalls = s.sampled.sampledCalls ? s.sampled.sampledCalls : 1;
    const double perDraw = s.sampled.depthMs + s.sampled.uniformsMs + s.sampled.vertexPrepMs +
                           s.sampled.uploadMs + s.sampled.drawMs;
    const double perDrawMs = perDraw / static_cast<double>(sampledCalls);
    const double attribPerCallMs =
        s.sampledAttribCalls ? s.sampled.attribMs / static_cast<double>(s.sampledAttribCalls) : 0.0;
    const double shaderUniformPerCallMs =
        s.sampledShaderUniformCalls ? s.shaderUniformMs / static_cast<double>(s.sampledShaderUniformCalls) : 0.0;
    const double gpuMs = s.gpuSamples ? s.gpuNsTotal / static_cast<double>(s.gpuSamples) / 1.0e6 : 0.0;
    const double instrumentedPerRun =
        perDrawMs * static_cast<double>(draws) / static_cast<double>(runs) +
        (attribPerCallMs * static_cast<double>(s.attribCalls) +
         shaderUniformPerCallMs * static_cast<double>(s.shaderUniformCalls)) /
            static_cast<double>(runs);

    // Calibration: cost of the clock reads introduced by instrumentation.
    static volatile uint64_t calibrationSink = 0;
    uint64_t sink = 0;
    const int pairs = 256;
    const auto calStart = Clock::now();
    for (int i = 0; i < pairs; ++i) {
        const auto a = Clock::now();
        const auto b = Clock::now();
        sink += b > a ? 1u : 0u;
    }
    const auto calEnd = Clock::now();
    calibrationSink += sink;
    const double clockPairNs = Milli(calEnd - calStart).count() * 1.0e6 / static_cast<double>(pairs);

    SPDLOG_INFO("Banana DrawTriangles phases ({:.0f}ms window, nested in Run): sampled per call depth {:.3f}ms "
                "uniforms {:.3f}ms vertex-prep(map+copy) {:.3f}ms upload(buffer/unmap) {:.3f}ms drawArrays "
                "{:.3f}ms; attrib/bind {:.3f}ms/call ({} calls), shader-uniform {:.3f}ms/call ({} calls); "
                "{} sampled/{} total "
                "draws (1/{} phase, 1/{} GPU); {:.1f} KiB/draw, {} tris/draw; mapped {}, bufferData {}, realloc {}; "
                "GPU timer {} samples avg {:.3f}ms disjoint {} unavailable {}; clock reads {}, pair {:.0f}ns, "
                "instrumented ~{:.3f}ms/run (no glFinish)",
                intervalMs, s.sampled.depthMs / sampledCalls, s.sampled.uniformsMs / sampledCalls,
                s.sampled.vertexPrepMs / sampledCalls, s.sampled.uploadMs / sampledCalls,
                s.sampled.drawMs / sampledCalls, attribPerCallMs, s.attribCalls, shaderUniformPerCallMs,
                s.shaderUniformCalls, s.sampled.sampledCalls, s.totalDraws, PhaseSampleEvery(), GpuSampleEvery(),
                static_cast<double>(s.sampled.bytes) / 1024.0 / static_cast<double>(sampledCalls),
                s.sampled.triangles / sampledCalls, s.mappedDraws, s.bufferDataCalls, s.reallocDraws, s.gpuSamples,
                gpuMs, s.gpuDisjoint, s.gpuUnavailable, s.clockReads, clockPairNs, instrumentedPerRun);

    char subframes[2048];
    size_t used = 0;
    for (int i = 0; i < kSubframeSlots; ++i) {
        const SubframeStats& sf = s.subframes[i];
        if (sf.runs == 0) continue;
        const int written = std::snprintf(subframes + used, sizeof(subframes) - used,
                                          " %d:[%llu runs,%llu cmd,%llu draws,%.1f KiB,%llu tri,%016llx]", i,
                                          static_cast<unsigned long long>(sf.runs),
                                          static_cast<unsigned long long>(sf.commands),
                                          static_cast<unsigned long long>(sf.draws), sf.bytes / 1024.0,
                                          static_cast<unsigned long long>(sf.triangles),
                                          static_cast<unsigned long long>(sf.fingerprint));
        if (written < 0 || static_cast<size_t>(written) >= sizeof(subframes) - used) {
            used = sizeof(subframes);
            break;
        }
        used += static_cast<size_t>(written);
    }
    if (used >= sizeof(subframes)) subframes[sizeof(subframes) - 1] = '\0';

    bool identical = s.lastTickCount >= 2;
    for (int i = 1; i < s.lastTickCount && identical; ++i) {
        identical = s.lastTickHashes[i] == s.lastTickHashes[0];
    }
    char hashes[512];
    size_t hused = 0;
    for (int i = 0; i < s.lastTickCount; ++i) {
        const int written = std::snprintf(hashes + hused, sizeof(hashes) - hused, "%s%016llx", i == 0 ? "" : ",",
                                          static_cast<unsigned long long>(s.lastTickHashes[i]));
        if (written < 0 || static_cast<size_t>(written) >= sizeof(hashes) - hused) {
            hused = sizeof(hashes);
            break;
        }
        hused += static_cast<size_t>(written);
    }
    if (hused >= sizeof(hashes)) hashes[sizeof(hashes) - 1] = '\0';

    SPDLOG_INFO("Banana subframe repeat ({:.0f}ms window): per index [runs,cmd,draws,KiB,tri,fingerprint]{}; "
                "last tick {} subframes hashes=[{}] identical={} (integral command stream + compact draw "
                "fingerprint: length, 32 strided VBO words, textures, states, shader; NOT byte-exact - see "
                "F3DVtx equivalence); overflow {}",
                intervalMs, subframes, s.lastTickCount, hashes, identical ? 1 : 0, s.subframeOverflow);

    SPDLOG_INFO("Banana VBO stream ({:.0f}ms window): {} draws, {:.1f} KiB, {} maps, {} subData, {} fallbacks, "
                "{} wraps, {} retires/{} deletes, {} fences, {} polls ({} signaled), peak {:.1f} KiB/run "
                "(nonblocking fence polls, no glFinish)",
                intervalMs, s.streamDraws, static_cast<double>(s.streamBytes) / 1024.0, s.streamMaps,
                s.streamSubDataCalls, s.streamFallbacks, s.streamWraps, s.streamRetires, s.streamDeletes,
                s.fenceCreates, s.fencePolls, s.fenceSignaled, static_cast<double>(s.peakRunBytes) / 1024.0);

    uint64_t vtxLoaded = 0, vtxDrawn = 0, vtxRawBytes = 0, vtxFinalBytes = 0;
    char states[512];
    size_t statesUsed = 0;
    for (int i = 0; i < kSubframeSlots; ++i) {
        const SubframeStats& sf = s.subframes[i];
        vtxLoaded += sf.verticesLoaded;
        vtxDrawn += sf.verticesDrawn;
        vtxRawBytes += sf.vtxRawBytes;
        vtxFinalBytes += sf.vtxFinalBytes;
        if (sf.runs == 0) continue;
        const int written = std::snprintf(states + statesUsed, sizeof(states) - statesUsed,
                                          " %d:[m%016llx,l%016llx]", i,
                                          static_cast<unsigned long long>(sf.vtxMatrixHash),
                                          static_cast<unsigned long long>(sf.vtxLightHash));
        if (written < 0 || static_cast<size_t>(written) >= sizeof(states) - statesUsed) {
            statesUsed = sizeof(states);
            break;
        }
        statesUsed += static_cast<size_t>(written);
    }
    if (statesUsed >= sizeof(states)) states[sizeof(states) - 1] = '\0';
    const double rawPerVertex = vtxLoaded ? static_cast<double>(vtxRawBytes) / static_cast<double>(vtxLoaded) : 0.0;
    const double finalPerVertex = vtxDrawn ? static_cast<double>(vtxFinalBytes) / static_cast<double>(vtxDrawn) : 0.0;
    const double transformPerCall =
        s.vtxTransformSamples ? s.vtxTransformMs / static_cast<double>(s.vtxTransformSamples) : 0.0;
    const double hashPerCall = s.vtxTransformSamples ? s.vtxHashMs / static_cast<double>(s.vtxTransformSamples) : 0.0;
    SPDLOG_INFO("Banana F3DVtx transform ({:.0f}ms window): {} loaded vs {} drawn vertices, raw {:.1f} KiB "
                "({:.1f} B/vtx) -> VBO {:.1f} KiB ({:.1f} B/drawn vtx, expansion {:.2f}x); {} SpVertex batches, "
                "transform {:.3f} ms/batch (hash excluded) + diag hash {:.3f} ms/batch ({} sampled 1/{}); "
                "matrix/light states{}",
                intervalMs, vtxLoaded, vtxDrawn, vtxRawBytes / 1024.0, rawPerVertex, vtxFinalBytes / 1024.0,
                finalPerVertex, rawPerVertex > 0.0 ? finalPerVertex / rawPerVertex : 0.0, s.vtxSpCalls,
                transformPerCall, hashPerCall, s.vtxTransformSamples, VtxSampleEvery(), states);

    uint64_t reusedVertices = 0, comparableVertices = 0;
    char reuse[512];
    size_t reuseUsed = 0;
    for (int i = 1; i < s.lastTickCount && i < kSubframeSlots; ++i) {
        const uint64_t baseVertices = s.lastVtxTickVertices[0];
        const uint64_t otherVertices = s.lastVtxTickVertices[i];
        const bool same = baseVertices != 0 && otherVertices == baseVertices &&
                          s.lastVtxTickRawHashes[i] == s.lastVtxTickRawHashes[0];
        if (same) {
            reusedVertices += otherVertices;
            comparableVertices += otherVertices;
        } else if (otherVertices != 0) {
            comparableVertices += otherVertices;
        }
        const int written = std::snprintf(reuse + reuseUsed, sizeof(reuse) - reuseUsed,
                                          " %d:%s(%llu vtx)", i, same ? "same" : "diff",
                                          static_cast<unsigned long long>(otherVertices));
        if (written < 0 || static_cast<size_t>(written) >= sizeof(reuse) - reuseUsed) {
            reuseUsed = sizeof(reuse);
            break;
        }
        reuseUsed += static_cast<size_t>(written);
    }
    if (reuseUsed >= sizeof(reuse)) reuse[sizeof(reuse) - 1] = '\0';
    SPDLOG_INFO("Banana F3DVtx raw reuse (last tick): {:.1f}% of subframe vertices match index 0 "
                "({} of {}), per index{} (all-or-nothing aggregate: one differing vertex zeroes the subframe)",
                comparableVertices ? 100.0 * static_cast<double>(reusedVertices) /
                                         static_cast<double>(comparableVertices)
                                   : 0.0,
                reusedVertices, comparableVertices, reuse);

    uint64_t batchExact = 0, batchComparable = 0, batchExactBytes = 0;
    for (int i = 1; i < s.lastTickCount && i < kSubframeSlots; ++i) {
        batchExact += s.lastBatchExactVertices[i];
        batchComparable += s.lastBatchComparableVertices[i];
        batchExactBytes += s.lastBatchExactBytes[i];
    }
    const double batchExactPct =
        batchComparable ? 100.0 * static_cast<double>(batchExact) / static_cast<double>(batchComparable) : 0.0;
    const double subframeExactPct =
        comparableVertices
            ? 100.0 * static_cast<double>(reusedVertices) / static_cast<double>(comparableVertices)
            : 0.0;
    SPDLOG_INFO("Banana F3DVtx equivalence (last tick): byte-exact per-batch {}/{} vertices ({:.1f}%, {:.1f} KiB "
                "raw, {} slots overflow); whole-subframe exact {}/{} vertices ({:.1f}%); tick fingerprint "
                "identical={} (compact, not byte-exact); raw_vtx_probe={} ({} vertices, {:.1f} KiB, GPU path absent)",
                batchExact, batchComparable, batchExactPct, static_cast<double>(batchExactBytes) / 1024.0,
                s.vtxBatchOverflow, reusedVertices, comparableVertices, subframeExactPct, identical ? 1 : 0,
                RawVtxGate() == RawVtxMode::Probe ? 1 : 0, s.rawVtxProbeVertices,
                static_cast<double>(s.rawVtxProbeBytes) / 1024.0);
}

} // namespace BananaFast3dDiag
} // namespace Fast
