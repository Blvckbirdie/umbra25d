#include "umbra/jobs/JobSystem.hpp"

#include <algorithm>
#include <utility>

namespace umbra::jobs {

namespace {

thread_local std::uint32_t t_worker_index = 0u;

[[nodiscard]] std::uint32_t resolve_worker_count(std::uint32_t requested) noexcept {
    if (requested > 0u) {
        return requested;
    }
    const unsigned int hw = std::thread::hardware_concurrency();
    if (hw <= 1u) {
        return 1u;
    }
    return static_cast<std::uint32_t>(hw - 1u);
}

} // namespace

JobSystem::JobSystem(std::uint32_t worker_count_req) {
    const std::uint32_t count = resolve_worker_count(worker_count_req);
    queues_.reserve(count);
    for (std::uint32_t i = 0u; i < count; ++i) {
        queues_.push_back(std::make_unique<WorkerQueue>());
    }
    workers_.reserve(count);
    for (std::uint32_t i = 0u; i < count; ++i) {
        workers_.emplace_back(&JobSystem::worker_loop, this, i);
    }
}

JobSystem::~JobSystem() {
    {
        std::lock_guard<std::mutex> lock(wake_mutex_);
        stop_ = true;
    }
    wake_cv_.notify_all();
    for (std::thread& worker : workers_) {
        if (worker.joinable()) {
            worker.join();
        }
    }
}

std::uint32_t JobSystem::worker_count() const noexcept {
    return static_cast<std::uint32_t>(workers_.size());
}

void JobSystem::dispatch(JobFn fn, JobCounter* counter) {
    if (!fn) {
        return;
    }
    if (counter != nullptr) {
        counter->value.fetch_add(1, std::memory_order_relaxed);
    }

    const std::size_t q_count = queues_.size();
    const std::size_t target = static_cast<std::size_t>(
        next_queue_.fetch_add(1u, std::memory_order_relaxed) % static_cast<std::uint32_t>(q_count));

    // Increment pending_jobs_ BEFORE enqueuing so consumers can never underflow pending_jobs_ < 0.
    pending_jobs_.fetch_add(1, std::memory_order_release);
    try {
        std::lock_guard<std::mutex> lock(queues_[target]->mutex);
        queues_[target]->jobs.push_back(Job{std::move(fn), counter});
    } catch (...) {
        pending_jobs_.fetch_sub(1, std::memory_order_acq_rel);
        if (counter != nullptr) {
            counter->value.fetch_sub(1, std::memory_order_release);
        }
        throw;
    }

    {
        std::lock_guard<std::mutex> lock(wake_mutex_);
    }
    wake_cv_.notify_one();
}

void JobSystem::wait(JobCounter& counter) {
    const std::uint32_t preferred = t_worker_index;
    while (counter.value.load(std::memory_order_acquire) > 0) {
        if (!try_execute_one(preferred)) {
            std::this_thread::yield();
        }
    }
}

void JobSystem::worker_loop(std::uint32_t worker_index) {
    t_worker_index = worker_index;
    for (;;) {
        if (try_execute_one(worker_index)) {
            continue;
        }
        std::unique_lock<std::mutex> lock(wake_mutex_);
        wake_cv_.wait(lock, [this]() {
            return stop_ || pending_jobs_.load(std::memory_order_acquire) > 0;
        });
        if (stop_ && pending_jobs_.load(std::memory_order_acquire) <= 0) {
            return;
        }
    }
}

bool JobSystem::try_execute_one(std::uint32_t preferred_queue) {
    Job job{};
    if (!pop_job(preferred_queue, job)) {
        return false;
    }
    struct CounterGuard {
        JobCounter* counter;
        ~CounterGuard() noexcept {
            if (counter != nullptr) {
                counter->value.fetch_sub(1, std::memory_order_release);
            }
        }
    } guard{job.counter};

    if (job.fn) {
        try {
            job.fn();
        } catch (...) {
            // Keep worker threads alive and ensure CounterGuard always releases waiters.
        }
    }
    return true;
}

bool JobSystem::pop_job(std::uint32_t preferred_queue, Job& out_job) {
    if (pending_jobs_.load(std::memory_order_acquire) <= 0) {
        return false;
    }

    const std::size_t q_count = queues_.size();
    const std::size_t start = static_cast<std::size_t>(preferred_queue) % q_count;

    // Pass 1: non-blocking try_lock (own queue LIFO for locality, steal FIFO from others).
    for (std::size_t offset = 0u; offset < q_count; ++offset) {
        const std::size_t idx = (start + offset) % q_count;
        std::unique_lock<std::mutex> lock(queues_[idx]->mutex, std::try_to_lock);
        if (!lock.owns_lock() || queues_[idx]->jobs.empty()) {
            continue;
        }
        if (offset == 0u) {
            out_job = std::move(queues_[idx]->jobs.back());
            queues_[idx]->jobs.pop_back();
        } else {
            out_job = std::move(queues_[idx]->jobs.front());
            queues_[idx]->jobs.pop_front();
        }
        pending_jobs_.fetch_sub(1, std::memory_order_acq_rel);
        return true;
    }

    // Pass 2: blocking fallback if work is still pending to avoid missing contended queues.
    if (pending_jobs_.load(std::memory_order_acquire) > 0) {
        for (std::size_t offset = 0u; offset < q_count; ++offset) {
            const std::size_t idx = (start + offset) % q_count;
            std::lock_guard<std::mutex> lock(queues_[idx]->mutex);
            if (queues_[idx]->jobs.empty()) {
                continue;
            }
            out_job = std::move(queues_[idx]->jobs.front());
            queues_[idx]->jobs.pop_front();
            pending_jobs_.fetch_sub(1, std::memory_order_acq_rel);
            return true;
        }
    }

    return false;
}

} // namespace umbra::jobs
