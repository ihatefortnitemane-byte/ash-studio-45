#pragma once
// ASH45 realtime engine foundation (C++17)
// Audio-thread rules: no mutexes, allocations, waits, file I/O or UI calls.
#include <array>
#include <atomic>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace ash::rt {
constexpr std::size_t kMaxTracks = 32;
constexpr std::size_t kMaxBlock = 4096;
constexpr double kPi = 3.14159265358979323846;

// Single-producer (UI/control thread), single-consumer (audio thread) queue.
// T must be trivially copyable; capacity is N-1 to distinguish full from empty.
template <typename T, std::size_t N>
class SpscQueue final {
    static_assert(N >= 2, "SPSC queue requires at least two slots");
    static_assert(std::is_trivially_copyable<T>::value, "Queue messages must be trivially copyable");
public:
    bool push(const T& value) noexcept {
        const auto w = write_.load(std::memory_order_relaxed);
        const auto next = increment(w);
        if (next == read_.load(std::memory_order_acquire)) return false;
        data_[w] = value;
        write_.store(next, std::memory_order_release);
        return true;
    }
    bool pop(T& value) noexcept {
        const auto r = read_.load(std::memory_order_relaxed);
        if (r == write_.load(std::memory_order_acquire)) return false;
        value = data_[r];
        read_.store(increment(r), std::memory_order_release);
        return true;
    }
    bool empty() const noexcept {
        return read_.load(std::memory_order_acquire) == write_.load(std::memory_order_acquire);
    }
private:
    static constexpr std::size_t increment(std::size_t i) noexcept { return (i + 1) % N; }
    alignas(64) std::array<T, N> data_{};
    alignas(64) std::atomic<std::size_t> write_{0};
    alignas(64) std::atomic<std::size_t> read_{0};
};

enum class CommandType : std::uint8_t { SetGainDb, SetPan, SetMute, SetSolo, SetMasterDb };
struct Command final {
    CommandType type{};
    std::uint8_t track{};
    double value{};
};
static_assert(std::is_trivially_copyable<Command>::value, "Command must remain trivially copyable");

struct TrackParams final {
    std::atomic<float> gainTarget{1.0f};
    std::atomic<float> panTarget{0.0f}; // -1 left, 0 centre, +1 right
    std::atomic<bool> mute{false};
    std::atomic<bool> solo{false};
};

// Input buffers are prepared by the upstream voice/clip renderer.
// The mixer sums them into output buffers and applies track/master controls.
struct TrackBuffer final { const float* left{}; const float* right{}; };

class RealtimeEngine final {
public:
    RealtimeEngine() noexcept = default;
    RealtimeEngine(const RealtimeEngine&) = delete;
    RealtimeEngine& operator=(const RealtimeEngine&) = delete;

    // Control-thread API. Commands are drained by audio thread at block start.
    bool enqueue(const Command& command) noexcept { const bool ok = commands_.push(command); if (!ok) dropped_.fetch_add(1, std::memory_order_relaxed); return ok; }
    void setGainDb(std::size_t track, double db) noexcept {
        if (track < kMaxTracks) enqueue({CommandType::SetGainDb, static_cast<std::uint8_t>(track), db});
    }
    void setPan(std::size_t track, double pan) noexcept {
        if (track < kMaxTracks) enqueue({CommandType::SetPan, static_cast<std::uint8_t>(track), pan});
    }
    void setMute(std::size_t track, bool value) noexcept {
        if (track < kMaxTracks) enqueue({CommandType::SetMute, static_cast<std::uint8_t>(track), value ? 1.0 : 0.0});
    }
    void setSolo(std::size_t track, bool value) noexcept {
        if (track < kMaxTracks) enqueue({CommandType::SetSolo, static_cast<std::uint8_t>(track), value ? 1.0 : 0.0});
    }
    void setMasterDb(double db) noexcept { enqueue({CommandType::SetMasterDb, 0, db}); }

    // Must be called off the audio thread before starting the device.
    void prepare(double sampleRate) noexcept {
        sampleRate_ = std::max(8000.0, sampleRate);
        const double seconds = 0.012; // 12 ms dezipper smoothing
        smoothingCoeff_ = static_cast<float>(1.0 - std::exp(-1.0 / (sampleRate_ * seconds)));
        for (auto& s : smoothedGain_) s = 1.0f;
        for (auto& s : smoothedPan_) s = 0.0f;
        smoothedMaster_ = 1.0f;
    }

    // Real-time safe: fixed storage only, no lock, no allocation, no wait.
    // n must not exceed kMaxBlock. Invalid arguments produce silence safely.
    void process(const TrackBuffer* tracks, std::size_t trackCount,
                 float* outL, float* outR, std::size_t n) noexcept {
        if (!outL || !outR) return;
        if (n > kMaxBlock || !tracks) { std::fill_n(outL, n, 0.0f); std::fill_n(outR, n, 0.0f); return; }
        drainCommands();
        trackCount = std::min(trackCount, kMaxTracks);
        bool anySolo = false;
        for (std::size_t t = 0; t < trackCount; ++t) anySolo |= params_[t].solo.load(std::memory_order_relaxed);
        const float masterTarget = masterTarget_.load(std::memory_order_relaxed);
        for (std::size_t i = 0; i < n; ++i) { outL[i] = 0.0f; outR[i] = 0.0f; }
        for (std::size_t t = 0; t < trackCount; ++t) {
            const auto& input = tracks[t];
            if (!input.left || !input.right) continue;
            const bool muted = params_[t].mute.load(std::memory_order_relaxed);
            const bool solo = params_[t].solo.load(std::memory_order_relaxed);
            const float targetGain = (muted || (anySolo && !solo)) ? 0.0f : params_[t].gainTarget.load(std::memory_order_relaxed);
            const float targetPan = params_[t].panTarget.load(std::memory_order_relaxed);
            float g = smoothedGain_[t], p = smoothedPan_[t];
            for (std::size_t i = 0; i < n; ++i) {
                g += (targetGain - g) * smoothingCoeff_;
                p += (targetPan - p) * smoothingCoeff_;
                const float leftPan = p > 0.0f ? 1.0f - p : 1.0f;
                const float rightPan = p < 0.0f ? 1.0f + p : 1.0f;
                outL[i] += input.left[i] * g * leftPan;
                outR[i] += input.right[i] * g * rightPan;
            }
            smoothedGain_[t] = g;
            smoothedPan_[t] = p;
        }
        float mg = smoothedMaster_;
        for (std::size_t i = 0; i < n; ++i) {
            mg += (masterTarget - mg) * smoothingCoeff_;
            outL[i] *= mg;
            outR[i] *= mg;
        }
        smoothedMaster_ = mg;
    }

    const TrackParams& trackParams(std::size_t i) const noexcept { return params_[i < kMaxTracks ? i : 0]; }
    std::uint64_t droppedCommands() const noexcept { return dropped_.load(std::memory_order_relaxed); }
private:
    static float dbToGain(double db) noexcept {
        db = std::clamp(db, -120.0, 12.0);
        return static_cast<float>(std::pow(10.0, db / 20.0));
    }
    void drainCommands() noexcept {
        Command c{};
        while (commands_.pop(c)) {
            switch (c.type) {
                case CommandType::SetGainDb:
                    if (c.track < kMaxTracks) params_[c.track].gainTarget.store(dbToGain(c.value), std::memory_order_relaxed);
                    break;
                case CommandType::SetPan:
                    if (c.track < kMaxTracks) params_[c.track].panTarget.store(static_cast<float>(std::clamp(c.value, -1.0, 1.0)), std::memory_order_relaxed);
                    break;
                case CommandType::SetMute:
                    if (c.track < kMaxTracks) params_[c.track].mute.store(c.value >= 0.5, std::memory_order_relaxed);
                    break;
                case CommandType::SetSolo:
                    if (c.track < kMaxTracks) params_[c.track].solo.store(c.value >= 0.5, std::memory_order_relaxed);
                    break;
                case CommandType::SetMasterDb: masterTarget_.store(dbToGain(c.value), std::memory_order_relaxed); break;
            }
        }
    }
    SpscQueue<Command, 1024> commands_{};
    std::array<TrackParams, kMaxTracks> params_{};
    std::array<float, kMaxTracks> smoothedGain_{};
    std::array<float, kMaxTracks> smoothedPan_{};
    std::atomic<float> masterTarget_{1.0f};
    float smoothedMaster_{1.0f};
    float smoothingCoeff_{0.01f};
    double sampleRate_{44100.0};
    std::atomic<std::uint64_t> dropped_{0};
};
} // namespace ash::rt
