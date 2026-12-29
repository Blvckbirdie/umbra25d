#pragma once

#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

namespace umbra::core {

/// Typed event channel with explicit unsubscribe tokens and RAII ScopedSubscription
/// to prevent dangling listeners when subscribers are destroyed before publishers,
/// plus clear() for clean scene/campaign resets (avoiding lingering global state).
template <typename... Args>
class EventChannel {
public:
    using Handler = std::function<void(Args...)>;
    using Token = uint64_t;

    class ScopedSubscription {
    public:
        ScopedSubscription() noexcept = default;
        ScopedSubscription(EventChannel* channel, Token token) noexcept
            : channel_(channel), token_(token) {}
        ~ScopedSubscription() { reset(); }

        ScopedSubscription(const ScopedSubscription&) = delete;
        ScopedSubscription& operator=(const ScopedSubscription&) = delete;

        ScopedSubscription(ScopedSubscription&& other) noexcept
            : channel_(std::exchange(other.channel_, nullptr)),
              token_(std::exchange(other.token_, 0u)) {}

        ScopedSubscription& operator=(ScopedSubscription&& other) noexcept {
            if (this != &other) {
                reset();
                channel_ = std::exchange(other.channel_, nullptr);
                token_ = std::exchange(other.token_, 0u);
            }
            return *this;
        }

        void reset() noexcept {
            if (channel_ != nullptr && token_ != 0u) {
                channel_->unsubscribe(token_);
                channel_ = nullptr;
                token_ = 0u;
            }
        }

        [[nodiscard]] bool active() const noexcept { return channel_ != nullptr && token_ != 0u; }
        [[nodiscard]] Token token() const noexcept { return token_; }

    private:
        EventChannel* channel_ = nullptr;
        Token token_ = 0u;
    };

    Token subscribe(Handler fn) {
        if (!fn) return 0u;
        const Token tok = next_token_++;
        slots_.push_back(Slot{tok, std::move(fn), true});
        return tok;
    }

    [[nodiscard]] ScopedSubscription subscribe_scoped(Handler fn) {
        const Token tok = subscribe(std::move(fn));
        return ScopedSubscription(tok != 0u ? this : nullptr, tok);
    }

    bool unsubscribe(Token token) noexcept {
        if (token == 0u) return false;
        for (auto& s : slots_) {
            if (s.token == token && s.alive) {
                s.alive = false;
                s.fn = {};
                if (dispatch_depth_ == 0u) {
                    compact();
                } else {
                    needs_compact_ = true;
                }
                return true;
            }
        }
        return false;
    }

    void emit(Args... args) {
        ++dispatch_depth_;
        const std::size_t count = slots_.size();
        for (std::size_t i = 0u; i < count; ++i) {
            if (slots_[i].alive && slots_[i].fn) {
                slots_[i].fn(args...);
            }
        }
        --dispatch_depth_;
        if (dispatch_depth_ == 0u && needs_compact_) {
            compact();
        }
    }

    void clear() noexcept {
        for (auto& s : slots_) {
            s.alive = false;
            s.fn = {};
        }
        if (dispatch_depth_ == 0u) {
            slots_.clear();
            needs_compact_ = false;
        } else {
            needs_compact_ = true;
        }
    }

    [[nodiscard]] std::size_t subscriber_count() const noexcept {
        std::size_t n = 0u;
        for (const auto& s : slots_) {
            if (s.alive) ++n;
        }
        return n;
    }

private:
    struct Slot {
        Token token = 0u;
        Handler fn{};
        bool alive = false;
    };

    void compact() noexcept {
        std::erase_if(slots_, [](const Slot& s) { return !s.alive; });
        needs_compact_ = false;
    }

    std::vector<Slot> slots_{};
    Token next_token_ = 1u;
    uint32_t dispatch_depth_ = 0u;
    bool needs_compact_ = false;
};

} // namespace umbra::core
