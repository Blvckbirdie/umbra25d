#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <vector>

namespace umbra::profiler {

struct ProfileEvent {
    static constexpr std::size_t kMaxNameLen = 64u;
    std::array<char, kMaxNameLen> name{};
    std::uint64_t start_us = 0u;
    std::uint64_t duration_us = 0u;
    std::uint32_t thread_id = 0u;
};

class Profiler {
public:
    static constexpr std::size_t kDefaultCapacity = 131072u;

    [[nodiscard]] static Profiler& instance() noexcept;
    [[nodiscard]] static std::uint32_t current_thread_id() noexcept;

    Profiler(const Profiler&) = delete;
    Profiler& operator=(const Profiler&) = delete;
    Profiler(Profiler&&) = delete;
    Profiler& operator=(Profiler&&) = delete;

    void set_enabled(bool enabled) noexcept;
    [[nodiscard]] bool enabled() const noexcept;

    void reset() noexcept;

    [[nodiscard]] std::uint64_t now_us() const noexcept;
    void record(
        const char* name,
        std::uint64_t start_us,
        std::uint64_t duration_us,
        std::uint32_t thread_id) noexcept;
    void record(
        std::string_view name,
        std::uint64_t start_us,
        std::uint64_t duration_us,
        std::uint32_t thread_id) noexcept;

    [[nodiscard]] std::size_t event_count() const noexcept;
    [[nodiscard]] std::size_t capacity() const noexcept;

    [[nodiscard]] bool export_chrome_trace(const std::string& path) const;

private:
    explicit Profiler(std::size_t capacity_events);

    std::atomic<std::int64_t> origin_ns_{0};
    std::vector<ProfileEvent> events_;
    std::atomic<std::size_t> write_index_{0u};
    std::atomic<bool> enabled_{true};
    mutable std::shared_mutex state_mutex_;
    mutable std::mutex io_mutex_;
};

class ScopedZone {
public:
    explicit ScopedZone(const char* name) noexcept
        : name_(name),
          active_(Profiler::instance().enabled()) {
        if (active_) {
            start_us_ = Profiler::instance().now_us();
        }
    }

    ~ScopedZone() noexcept {
        if (active_) {
            Profiler& prof = Profiler::instance();
            const std::uint64_t end_us = prof.now_us();
            const std::uint64_t dur = end_us >= start_us_ ? (end_us - start_us_) : 0u;
            prof.record(name_, start_us_, dur, Profiler::current_thread_id());
        }
    }

    ScopedZone(const ScopedZone&) = delete;
    ScopedZone& operator=(const ScopedZone&) = delete;
    ScopedZone(ScopedZone&&) = delete;
    ScopedZone& operator=(ScopedZone&&) = delete;

private:
    const char* name_;
    std::uint64_t start_us_ = 0u;
    bool active_ = false;
};

class FrameStats {
public:
    static constexpr std::size_t kMaxSamples = 1000u;

    void record_ms(double ms) noexcept;
    void reset() noexcept;

    [[nodiscard]] std::size_t sample_count() const noexcept;
    [[nodiscard]] double percentile(double p) const noexcept;
    [[nodiscard]] double p50() const noexcept;
    [[nodiscard]] double p95() const noexcept;
    [[nodiscard]] double p99() const noexcept;
    [[nodiscard]] double max_ms() const noexcept;
    [[nodiscard]] double avg_ms() const noexcept;

private:
    std::array<double, kMaxSamples> samples_{};
    std::size_t head_ = 0u;
    std::size_t count_ = 0u;
};

} // namespace umbra::profiler

#define UMBRA_PROFILE_CONCAT_IMPL(a, b) a##b
#define UMBRA_PROFILE_CONCAT(a, b) UMBRA_PROFILE_CONCAT_IMPL(a, b)
#define UMBRA_PROFILE_SCOPE(name) \
    const ::umbra::profiler::ScopedZone UMBRA_PROFILE_CONCAT(umbra_profile_zone_, __LINE__)(name)
