#pragma once

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace umbra::jobs {

struct alignas(64) JobCounter {
    std::atomic<std::int32_t> value{0};

    [[nodiscard]] std::int32_t load(std::memory_order order = std::memory_order_acquire) const noexcept {
        return value.load(order);
    }

    void reset(std::int32_t initial = 0) noexcept {
        value.store(initial, std::memory_order_release);
    }
};

class JobSystem {
public:
    using JobFn = std::function<void()>;

    explicit JobSystem(std::uint32_t worker_count = 0u);
    ~JobSystem();

    JobSystem(const JobSystem&) = delete;
    JobSystem& operator=(const JobSystem&) = delete;
    JobSystem(JobSystem&&) = delete;
    JobSystem& operator=(JobSystem&&) = delete;

    [[nodiscard]] std::uint32_t worker_count() const noexcept;

    void dispatch(JobFn fn, JobCounter* counter = nullptr);

    template <typename Fn>
    void parallel_for(std::uint32_t count, std::uint32_t chunk_size, Fn&& fn) {
        if (count == 0u) {
            return;
        }
        const std::uint32_t eff_chunk = chunk_size == 0u ? 1u : chunk_size;
        if (count <= eff_chunk || workers_.empty()) {
            fn(0u, count);
            return;
        }

        JobCounter counter{};
        struct WaitGuard {
            JobSystem* self;
            JobCounter* ctr;
            ~WaitGuard() noexcept {
                self->wait(*ctr);
            }
        } guard{this, &counter};

        for (std::uint32_t begin = 0u; begin < count;) {
            const std::uint32_t remaining = count - begin;
            const std::uint32_t step = remaining < eff_chunk ? remaining : eff_chunk;
            const std::uint32_t end = begin + step;
            dispatch([&fn, begin, end]() { fn(begin, end); }, &counter);
            begin = end;
        }
    }

    void wait(JobCounter& counter);

private:
    struct Job {
        JobFn fn;
        JobCounter* counter = nullptr;
    };

    struct alignas(64) WorkerQueue {
        std::mutex mutex;
        std::deque<Job> jobs;
    };

    void worker_loop(std::uint32_t worker_index);
    bool try_execute_one(std::uint32_t preferred_queue);
    bool pop_job(std::uint32_t preferred_queue, Job& out_job);

    std::vector<std::unique_ptr<WorkerQueue>> queues_;
    std::vector<std::thread> workers_;
    std::atomic<std::uint32_t> next_queue_{0u};
    std::atomic<std::int64_t> pending_jobs_{0};
    std::mutex wake_mutex_;
    std::condition_variable wake_cv_;
    bool stop_ = false;
};

} // namespace umbra::jobs
