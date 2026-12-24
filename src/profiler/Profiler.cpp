#include "umbra/profiler/Profiler.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>

namespace umbra::profiler {

namespace {

std::atomic<std::uint32_t> g_next_thread_id{1u};

[[nodiscard]] std::int64_t steady_now_ns() noexcept {
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<std::int64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(now).count());
}

void write_json_escaped(std::ostream& out, const char* text) {
    if (text == nullptr) {
        return;
    }
    for (const char* p = text; *p != '\0'; ++p) {
        switch (*p) {
            case '"':
                out << "\\\"";
                break;
            case '\\':
                out << "\\\\";
                break;
            case '\n':
                out << "\\n";
                break;
            case '\r':
                out << "\\r";
                break;
            case '\t':
                out << "\\t";
                break;
            default:
                out.put(*p);
                break;
        }
    }
}

} // namespace

Profiler::Profiler(std::size_t capacity_events)
    : origin_ns_(steady_now_ns()),
      events_(capacity_events) {}

Profiler& Profiler::instance() noexcept {
    static Profiler s_instance(kDefaultCapacity);
    return s_instance;
}

std::uint32_t Profiler::current_thread_id() noexcept {
    thread_local const std::uint32_t tid = g_next_thread_id.fetch_add(1u, std::memory_order_relaxed);
    return tid;
}

void Profiler::set_enabled(bool enabled_flag) noexcept {
    enabled_.store(enabled_flag, std::memory_order_release);
}

bool Profiler::enabled() const noexcept {
    return enabled_.load(std::memory_order_acquire);
}

void Profiler::reset() noexcept {
    std::unique_lock<std::shared_mutex> lock(state_mutex_);
    write_index_.store(0u, std::memory_order_release);
    origin_ns_.store(steady_now_ns(), std::memory_order_release);
}

std::uint64_t Profiler::now_us() const noexcept {
    const std::int64_t now_ns = steady_now_ns();
    const std::int64_t origin = origin_ns_.load(std::memory_order_acquire);
    const std::int64_t elapsed_ns = now_ns - origin;
    return elapsed_ns > 0 ? static_cast<std::uint64_t>(elapsed_ns / 1000) : 0u;
}

void Profiler::record(
    const char* name,
    std::uint64_t start_us,
    std::uint64_t duration_us,
    std::uint32_t thread_id) noexcept {
    record(name != nullptr ? std::string_view(name) : std::string_view{}, start_us, duration_us, thread_id);
}

void Profiler::record(
    std::string_view name,
    std::uint64_t start_us,
    std::uint64_t duration_us,
    std::uint32_t thread_id) noexcept {
    if (!enabled_.load(std::memory_order_acquire)) {
        return;
    }
    std::shared_lock<std::shared_mutex> lock(state_mutex_);
    const std::size_t idx = write_index_.fetch_add(1u, std::memory_order_relaxed);
    if (idx < events_.size()) {
        ProfileEvent ev{};
        const std::size_t copy_len = std::min(name.size(), ProfileEvent::kMaxNameLen - 1u);
        if (copy_len > 0u) {
            std::memcpy(ev.name.data(), name.data(), copy_len);
        }
        ev.name[copy_len] = '\0';
        ev.start_us = start_us;
        ev.duration_us = duration_us;
        ev.thread_id = thread_id;
        events_[idx] = ev;
    }
}

std::size_t Profiler::event_count() const noexcept {
    const std::size_t written = write_index_.load(std::memory_order_acquire);
    return written < events_.size() ? written : events_.size();
}

std::size_t Profiler::capacity() const noexcept {
    return events_.size();
}

bool Profiler::export_chrome_trace(const std::string& path) const {
    std::vector<ProfileEvent> snapshot;
    {
        std::unique_lock<std::shared_mutex> lock(state_mutex_);
        const std::size_t written = write_index_.load(std::memory_order_acquire);
        const std::size_t count = written < events_.size() ? written : events_.size();
        snapshot.assign(events_.begin(), events_.begin() + static_cast<std::ptrdiff_t>(count));
    }

    std::lock_guard<std::mutex> lock(io_mutex_);
    std::ofstream out(path, std::ios::out | std::ios::trunc);
    if (!out.is_open()) {
        return false;
    }

    const std::size_t count = snapshot.size();
    out << "{\"traceEvents\":[\n";
    for (std::size_t i = 0u; i < count; ++i) {
        const ProfileEvent& ev = snapshot[i];
        out << "  {\"name\":\"";
        write_json_escaped(out, ev.name.data());
        out << "\",\"cat\":\"umbra\",\"ph\":\"X\",\"ts\":" << ev.start_us
            << ",\"dur\":" << ev.duration_us
            << ",\"pid\":1,\"tid\":" << ev.thread_id << "}";
        if (i + 1u < count) {
            out << ',';
        }
        out << '\n';
    }
    out << "]}\n";
    return out.good();
}

void FrameStats::record_ms(double ms) noexcept {
    samples_[head_] = ms;
    head_ = (head_ + 1u) % kMaxSamples;
    if (count_ < kMaxSamples) {
        ++count_;
    }
}

void FrameStats::reset() noexcept {
    head_ = 0u;
    count_ = 0u;
}

std::size_t FrameStats::sample_count() const noexcept {
    return count_;
}

double FrameStats::percentile(double p) const noexcept {
    if (count_ == 0u) {
        return 0.0;
    }
    const double clamped = std::clamp(p, 0.0, 1.0);
    std::array<double, kMaxSamples> sorted{};
    std::copy_n(samples_.begin(), count_, sorted.begin());
    std::sort(sorted.begin(), sorted.begin() + static_cast<std::ptrdiff_t>(count_));

    const double rank = std::ceil(clamped * static_cast<double>(count_));
    const std::size_t idx = rank <= 1.0 ? 0u : static_cast<std::size_t>(rank - 1.0);
    return sorted[std::min(idx, count_ - 1u)];
}

double FrameStats::p50() const noexcept {
    return percentile(0.50);
}

double FrameStats::p95() const noexcept {
    return percentile(0.95);
}

double FrameStats::p99() const noexcept {
    return percentile(0.99);
}

double FrameStats::max_ms() const noexcept {
    if (count_ == 0u) {
        return 0.0;
    }
    double max_val = samples_[0u];
    for (std::size_t i = 1u; i < count_; ++i) {
        if (samples_[i] > max_val) {
            max_val = samples_[i];
        }
    }
    return max_val;
}

double FrameStats::avg_ms() const noexcept {
    if (count_ == 0u) {
        return 0.0;
    }
    double sum = 0.0;
    for (std::size_t i = 0u; i < count_; ++i) {
        sum += samples_[i];
    }
    return sum / static_cast<double>(count_);
}

} // namespace umbra::profiler
