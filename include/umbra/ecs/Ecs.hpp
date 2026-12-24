#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <memory>
#include <new>
#include <span>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace umbra::ecs {

using Entity = std::uint32_t;

inline constexpr std::uint32_t kEntityIdBits = 20u;
inline constexpr std::uint32_t kEntityGenBits = 12u;
inline constexpr std::uint32_t kEntityIdMask = (1u << kEntityIdBits) - 1u;
inline constexpr std::uint32_t kEntityGenMask = (1u << kEntityGenBits) - 1u;
inline constexpr Entity kNullEntity = std::numeric_limits<Entity>::max();

[[nodiscard]] constexpr std::uint32_t entity_id(Entity entity) noexcept {
    return entity & kEntityIdMask;
}

[[nodiscard]] constexpr std::uint32_t entity_gen(Entity entity) noexcept {
    return (entity >> kEntityIdBits) & kEntityGenMask;
}

[[nodiscard]] constexpr Entity make_entity(std::uint32_t id, std::uint32_t gen) noexcept {
    return (id & kEntityIdMask) | ((gen & kEntityGenMask) << kEntityIdBits);
}

namespace detail {

inline std::atomic<std::size_t> g_next_component_type_id{0u};

template <typename T>
[[nodiscard]] std::size_t component_type_id() noexcept {
    using CleanT = std::remove_cv_t<T>;
    if constexpr (!std::is_same_v<T, CleanT>) {
        return component_type_id<CleanT>();
    } else {
        static const std::size_t id = g_next_component_type_id.fetch_add(1u, std::memory_order_relaxed);
        return id;
    }
}

template <typename T, std::size_t Alignment = 64u>
class AlignedAllocator {
public:
    using value_type = T;
    static constexpr std::size_t kAlign = Alignment > alignof(T) ? Alignment : alignof(T);

    constexpr AlignedAllocator() noexcept = default;

    template <typename U>
    constexpr AlignedAllocator(const AlignedAllocator<U, Alignment>&) noexcept {}

    [[nodiscard]] T* allocate(std::size_t count) {
        if (count == 0u) {
            return nullptr;
        }
        if (count > std::numeric_limits<std::size_t>::max() / sizeof(T)) {
            throw std::bad_array_new_length();
        }
        return static_cast<T*>(::operator new(count * sizeof(T), std::align_val_t{kAlign}));
    }

    void deallocate(T* ptr, std::size_t /*count*/) noexcept {
        ::operator delete(ptr, std::align_val_t{kAlign});
    }

    template <typename U>
    struct rebind {
        using other = AlignedAllocator<U, Alignment>;
    };

    template <typename U>
    [[nodiscard]] constexpr bool operator==(const AlignedAllocator<U, Alignment>&) const noexcept {
        return true;
    }
};

} // namespace detail

class ISparseSet {
public:
    virtual ~ISparseSet() = default;
    virtual void remove(Entity entity) noexcept = 0;
    [[nodiscard]] virtual bool contains(Entity entity) const noexcept = 0;
    [[nodiscard]] virtual std::size_t size() const noexcept = 0;
    [[nodiscard]] virtual std::span<const Entity> entities() const noexcept = 0;
    virtual void clear() noexcept = 0;
};

template <typename T>
class SparseSet final : public ISparseSet {
public:
    static constexpr std::uint32_t kPageShift = 12u;
    static constexpr std::size_t kPageSize = std::size_t{1u} << kPageShift;
    static constexpr std::uint32_t kPageMask = static_cast<std::uint32_t>(kPageSize - 1u);
    static constexpr std::size_t kMaxPages = (static_cast<std::size_t>(kEntityIdMask) >> kPageShift) + 1u;
    static constexpr std::uint32_t kInvalidDense = std::numeric_limits<std::uint32_t>::max();

    template <typename... Args>
    T& emplace(Entity entity, Args&&... args) {
        assert(entity != kNullEntity && "Cannot emplace component on kNullEntity");
        const std::uint32_t id = entity_id(entity);

        if (const std::uint32_t existing = sparse_lookup(id);
            existing != kInvalidDense &&
            existing < dense_entities_.size() &&
            existing < dense_data_.size() &&
            dense_entities_[existing] == entity) {
            if constexpr (std::is_assignable_v<T&, T>) {
                dense_data_[existing] = T(std::forward<Args>(args)...);
            } else {
                std::destroy_at(&dense_data_[existing]);
                std::construct_at(&dense_data_[existing], std::forward<Args>(args)...);
            }
            return dense_data_[existing];
        }

        const std::size_t next_dense = dense_entities_.size();
        assert(next_dense < static_cast<std::size_t>(kInvalidDense) && "SparseSet dense capacity overflow");
        if (next_dense >= static_cast<std::size_t>(kInvalidDense)) {
            throw std::bad_alloc();
        }
        const auto dense_idx = static_cast<std::uint32_t>(next_dense);

        // Prepare sparse slot and entity vector capacity before constructing T so any exception leaves state intact.
        std::uint32_t& sparse_slot = sparse_ensure_slot(id);
        dense_entities_.reserve(next_dense + 1u);
        T& inserted = dense_data_.emplace_back(std::forward<Args>(args)...);
        dense_entities_.push_back(entity);
        sparse_slot = dense_idx;
        return inserted;
    }

    void remove(Entity entity) noexcept override {
        if (entity == kNullEntity) {
            return;
        }
        const std::uint32_t id = entity_id(entity);
        const std::uint32_t dense_idx = sparse_lookup(id);
        if (dense_idx == kInvalidDense ||
            dense_idx >= dense_entities_.size() ||
            dense_idx >= dense_data_.size() ||
            dense_entities_[dense_idx] != entity) {
            return;
        }

        const auto last_idx = static_cast<std::uint32_t>(dense_entities_.size() - 1u);
        if (dense_idx != last_idx) {
            const Entity last_entity = dense_entities_[last_idx];
            dense_entities_[dense_idx] = last_entity;
            dense_data_[dense_idx] = std::move(dense_data_[last_idx]);
            sparse_assign(entity_id(last_entity), dense_idx);
        }

        dense_entities_.pop_back();
        dense_data_.pop_back();
        sparse_clear_entry(id);
    }

    [[nodiscard]] bool contains(Entity entity) const noexcept override {
        if (entity == kNullEntity) {
            return false;
        }
        const std::uint32_t dense_idx = sparse_lookup(entity_id(entity));
        return dense_idx != kInvalidDense &&
               dense_idx < dense_entities_.size() &&
               dense_idx < dense_data_.size() &&
               dense_entities_[dense_idx] == entity;
    }

    [[nodiscard]] T& get(Entity entity) noexcept {
        const std::uint32_t dense_idx = (entity != kNullEntity) ? sparse_lookup(entity_id(entity)) : kInvalidDense;
        const bool valid = dense_idx != kInvalidDense &&
                           dense_idx < dense_entities_.size() &&
                           dense_idx < dense_data_.size() &&
                           dense_entities_[dense_idx] == entity;
        assert(valid && "Entity does not have requested component");
        if (!valid) {
            std::abort();
        }
        return dense_data_[dense_idx];
    }

    [[nodiscard]] const T& get(Entity entity) const noexcept {
        const std::uint32_t dense_idx = (entity != kNullEntity) ? sparse_lookup(entity_id(entity)) : kInvalidDense;
        const bool valid = dense_idx != kInvalidDense &&
                           dense_idx < dense_entities_.size() &&
                           dense_idx < dense_data_.size() &&
                           dense_entities_[dense_idx] == entity;
        assert(valid && "Entity does not have requested component");
        if (!valid) {
            std::abort();
        }
        return dense_data_[dense_idx];
    }

    [[nodiscard]] T* try_get(Entity entity) noexcept {
        if (entity == kNullEntity) {
            return nullptr;
        }
        const std::uint32_t dense_idx = sparse_lookup(entity_id(entity));
        if (dense_idx == kInvalidDense ||
            dense_idx >= dense_entities_.size() ||
            dense_idx >= dense_data_.size() ||
            dense_entities_[dense_idx] != entity) {
            return nullptr;
        }
        return &dense_data_[dense_idx];
    }

    [[nodiscard]] const T* try_get(Entity entity) const noexcept {
        if (entity == kNullEntity) {
            return nullptr;
        }
        const std::uint32_t dense_idx = sparse_lookup(entity_id(entity));
        if (dense_idx == kInvalidDense ||
            dense_idx >= dense_entities_.size() ||
            dense_idx >= dense_data_.size() ||
            dense_entities_[dense_idx] != entity) {
            return nullptr;
        }
        return &dense_data_[dense_idx];
    }

    [[nodiscard]] std::size_t size() const noexcept override {
        return dense_data_.size();
    }

    [[nodiscard]] bool empty() const noexcept {
        return dense_data_.empty();
    }

    [[nodiscard]] std::span<const Entity> entities() const noexcept override {
        return dense_entities_;
    }

    [[nodiscard]] std::span<T> data() noexcept {
        return dense_data_;
    }

    [[nodiscard]] std::span<const T> data() const noexcept {
        return dense_data_;
    }

    void reserve(std::size_t count) {
        dense_entities_.reserve(count);
        dense_data_.reserve(count);
    }

    void clear() noexcept override {
        for (Entity e : dense_entities_) {
            sparse_clear_entry(entity_id(e));
        }
        dense_entities_.clear();
        dense_data_.clear();
    }

private:
    using Page = std::array<std::uint32_t, kPageSize>;

    [[nodiscard]] std::uint32_t sparse_lookup(std::uint32_t id) const noexcept {
        const std::size_t page_idx = static_cast<std::size_t>(id >> kPageShift);
        if (page_idx >= sparse_pages_.size() || !sparse_pages_[page_idx]) {
            return kInvalidDense;
        }
        return (*sparse_pages_[page_idx])[id & kPageMask];
    }

    [[nodiscard]] std::uint32_t& sparse_ensure_slot(std::uint32_t id) {
        const std::size_t page_idx = static_cast<std::size_t>(id >> kPageShift);
        assert(page_idx < kMaxPages && "SparseSet page index exceeds entity ID bounds");
        if (page_idx >= kMaxPages) {
            throw std::bad_alloc();
        }
        if (page_idx >= sparse_pages_.size()) {
            sparse_pages_.resize(page_idx + 1u);
        }
        if (!sparse_pages_[page_idx]) {
            auto page = std::make_unique<Page>();
            page->fill(kInvalidDense);
            sparse_pages_[page_idx] = std::move(page);
        }
        return (*sparse_pages_[page_idx])[id & kPageMask];
    }

    void sparse_assign(std::uint32_t id, std::uint32_t dense_idx) noexcept {
        const std::size_t page_idx = static_cast<std::size_t>(id >> kPageShift);
        if (page_idx < sparse_pages_.size() && sparse_pages_[page_idx]) {
            (*sparse_pages_[page_idx])[id & kPageMask] = dense_idx;
        }
    }

    void sparse_clear_entry(std::uint32_t id) noexcept {
        const std::size_t page_idx = static_cast<std::size_t>(id >> kPageShift);
        if (page_idx < sparse_pages_.size() && sparse_pages_[page_idx]) {
            (*sparse_pages_[page_idx])[id & kPageMask] = kInvalidDense;
        }
    }

    std::vector<std::unique_ptr<Page>> sparse_pages_;
    std::vector<Entity, detail::AlignedAllocator<Entity, 64u>> dense_entities_;
    std::vector<T, detail::AlignedAllocator<T, 64u>> dense_data_;
};

class Registry {
public:
    Registry() = default;
    ~Registry() = default;

    Registry(const Registry&) = delete;
    Registry& operator=(const Registry&) = delete;
    Registry(Registry&&) noexcept = default;
    Registry& operator=(Registry&&) noexcept = default;

    [[nodiscard]] Entity create() {
        std::uint32_t id = 0u;
        if (!free_ids_.empty()) {
            id = free_ids_.back();
            free_ids_.pop_back();
        } else {
            assert(generations_.size() < static_cast<std::size_t>(kEntityIdMask) &&
                   "Maximum active entity IDs reached");
            if (generations_.size() >= static_cast<std::size_t>(kEntityIdMask)) {
                return kNullEntity;
            }
            id = static_cast<std::uint32_t>(generations_.size());
            generations_.push_back(0u);
            alive_.push_back(0u);
        }
        alive_[id] = 1u;
        ++alive_count_;
        return make_entity(id, static_cast<std::uint32_t>(generations_[id]));
    }

    void destroy(Entity entity) {
        if (!alive(entity)) {
            return;
        }
        for (ISparseSet* pool : active_pools_) {
            pool->remove(entity);
        }
        const std::uint32_t id = entity_id(entity);
        alive_[id] = 0u;
        generations_[id] = static_cast<std::uint16_t>((static_cast<std::uint32_t>(generations_[id]) + 1u) & kEntityGenMask);
        free_ids_.push_back(id);
        --alive_count_;
    }

    [[nodiscard]] bool alive(Entity entity) const noexcept {
        if (entity == kNullEntity) {
            return false;
        }
        const std::uint32_t id = entity_id(entity);
        if (id >= generations_.size() || alive_[id] == 0u) {
            return false;
        }
        return static_cast<std::uint32_t>(generations_[id]) == entity_gen(entity);
    }

    [[nodiscard]] std::size_t alive_count() const noexcept {
        return alive_count_;
    }

    template <typename T>
    [[nodiscard]] SparseSet<std::remove_cv_t<T>>& storage() {
        using CleanT = std::remove_cv_t<T>;
        const std::size_t type_id = detail::component_type_id<CleanT>();
        if (type_id >= pools_.size()) {
            pools_.resize(type_id + 1u);
        }
        if (!pools_[type_id]) {
            auto pool = std::make_unique<SparseSet<CleanT>>();
            active_pools_.push_back(pool.get());
            pools_[type_id] = std::move(pool);
        }
        return *static_cast<SparseSet<CleanT>*>(pools_[type_id].get());
    }

    template <typename T>
    [[nodiscard]] const SparseSet<std::remove_cv_t<T>>& storage() const noexcept {
        using CleanT = std::remove_cv_t<T>;
        const std::size_t type_id = detail::component_type_id<CleanT>();
        if (type_id < pools_.size() && pools_[type_id]) {
            return *static_cast<const SparseSet<CleanT>*>(pools_[type_id].get());
        }
        static const SparseSet<CleanT> kEmpty{};
        return kEmpty;
    }

    template <typename T, typename... Args>
    T& emplace(Entity entity, Args&&... args) {
        assert(alive(entity) && "Cannot emplace component on dead entity");
        return storage<T>().emplace(entity, std::forward<Args>(args)...);
    }

    template <typename T>
    void remove(Entity entity) noexcept {
        if (!alive(entity)) {
            return;
        }
        if (auto* pool = try_storage_mut<std::remove_cv_t<T>>()) {
            pool->remove(entity);
        }
    }

    template <typename T>
    [[nodiscard]] bool has(Entity entity) const noexcept {
        if (!alive(entity)) {
            return false;
        }
        const auto* pool = try_storage<std::remove_cv_t<T>>();
        return pool != nullptr && pool->contains(entity);
    }

    template <typename T>
    [[nodiscard]] T* try_get(Entity entity) noexcept {
        if (!alive(entity)) {
            return nullptr;
        }
        auto* pool = try_storage_mut<std::remove_cv_t<T>>();
        return pool != nullptr ? pool->try_get(entity) : nullptr;
    }

    template <typename T>
    [[nodiscard]] const T* try_get(Entity entity) const noexcept {
        if (!alive(entity)) {
            return nullptr;
        }
        const auto* pool = try_storage<std::remove_cv_t<T>>();
        return pool != nullptr ? pool->try_get(entity) : nullptr;
    }

    template <typename T>
    [[nodiscard]] T& get(Entity entity) {
        assert(alive(entity) && "Cannot get component on dead entity");
        if (!alive(entity)) {
            std::abort();
        }
        return storage<T>().get(entity);
    }

    template <typename T>
    [[nodiscard]] const T& get(Entity entity) const {
        assert(alive(entity) && "Cannot get component on dead entity");
        if (!alive(entity)) {
            std::abort();
        }
        return storage<T>().get(entity);
    }

    template <typename... Ts, typename Fn>
    void each(Fn&& fn) {
        static_assert(sizeof...(Ts) > 0u, "Registry::each requires at least one component type");
        if constexpr (sizeof...(Ts) == 1u) {
            using FirstT = std::tuple_element_t<0u, std::tuple<Ts...>>;
            using CleanT = std::remove_cv_t<FirstT>;
            auto* pool = try_storage_mut<CleanT>();
            if (pool == nullptr || pool->empty()) {
                return;
            }
            const auto ents = pool->entities();
            auto comps = pool->data();
            for (std::size_t i = 0u; i < ents.size(); ++i) {
                fn(ents[i], comps[i]);
            }
        } else {
            auto pool_tuple = std::make_tuple(try_storage_mut<std::remove_cv_t<Ts>>()...);
            const bool any_empty = std::apply(
                [](auto*... ps) noexcept { return ((ps == nullptr || ps->empty()) || ...); },
                pool_tuple);
            if (any_empty) {
                return;
            }

            const std::array<const ISparseSet*, sizeof...(Ts)> base_pools = std::apply(
                [](auto*... ps) noexcept {
                    return std::array<const ISparseSet*, sizeof...(Ts)>{static_cast<const ISparseSet*>(ps)...};
                },
                pool_tuple);

            const ISparseSet* smallest = base_pools[0u];
            for (std::size_t i = 1u; i < base_pools.size(); ++i) {
                if (base_pools[i]->size() < smallest->size()) {
                    smallest = base_pools[i];
                }
            }

            const auto ents = smallest->entities();
            for (Entity entity : ents) {
                const bool has_all = std::apply(
                    [entity](auto*... ps) noexcept { return (ps->contains(entity) && ...); },
                    pool_tuple);
                if (has_all) {
                    std::apply(
                        [&fn, entity](auto*... ps) { fn(entity, ps->get(entity)...); },
                        pool_tuple);
                }
            }
        }
    }

    template <typename... Ts, typename Fn>
    void each(Fn&& fn) const {
        static_assert(sizeof...(Ts) > 0u, "Registry::each requires at least one component type");
        if constexpr (sizeof...(Ts) == 1u) {
            using FirstT = std::tuple_element_t<0u, std::tuple<Ts...>>;
            using CleanT = std::remove_cv_t<FirstT>;
            const auto* pool = try_storage<CleanT>();
            if (pool == nullptr || pool->empty()) {
                return;
            }
            const auto ents = pool->entities();
            const auto comps = pool->data();
            for (std::size_t i = 0u; i < ents.size(); ++i) {
                fn(ents[i], comps[i]);
            }
        } else {
            auto pool_tuple = std::make_tuple(try_storage<std::remove_cv_t<Ts>>()...);
            const bool any_empty = std::apply(
                [](const auto*... ps) noexcept { return ((ps == nullptr || ps->empty()) || ...); },
                pool_tuple);
            if (any_empty) {
                return;
            }

            const std::array<const ISparseSet*, sizeof...(Ts)> base_pools = std::apply(
                [](const auto*... ps) noexcept {
                    return std::array<const ISparseSet*, sizeof...(Ts)>{static_cast<const ISparseSet*>(ps)...};
                },
                pool_tuple);

            const ISparseSet* smallest = base_pools[0u];
            for (std::size_t i = 1u; i < base_pools.size(); ++i) {
                if (base_pools[i]->size() < smallest->size()) {
                    smallest = base_pools[i];
                }
            }

            const auto ents = smallest->entities();
            for (Entity entity : ents) {
                const bool has_all = std::apply(
                    [entity](const auto*... ps) noexcept { return (ps->contains(entity) && ...); },
                    pool_tuple);
                if (has_all) {
                    std::apply(
                        [&fn, entity](const auto*... ps) { fn(entity, ps->get(entity)...); },
                        pool_tuple);
                }
            }
        }
    }

    void clear() noexcept {
        for (ISparseSet* pool : active_pools_) {
            pool->clear();
        }
        generations_.clear();
        alive_.clear();
        free_ids_.clear();
        alive_count_ = 0u;
    }

private:
    template <typename T>
    [[nodiscard]] SparseSet<T>* try_storage_mut() noexcept {
        const std::size_t type_id = detail::component_type_id<T>();
        if (type_id >= pools_.size() || !pools_[type_id]) {
            return nullptr;
        }
        return static_cast<SparseSet<T>*>(pools_[type_id].get());
    }

    template <typename T>
    [[nodiscard]] const SparseSet<T>* try_storage() const noexcept {
        const std::size_t type_id = detail::component_type_id<T>();
        if (type_id >= pools_.size() || !pools_[type_id]) {
            return nullptr;
        }
        return static_cast<const SparseSet<T>*>(pools_[type_id].get());
    }

    std::vector<std::uint16_t> generations_;
    std::vector<std::uint8_t> alive_;
    std::vector<std::uint32_t> free_ids_;
    std::size_t alive_count_ = 0u;
    std::vector<std::unique_ptr<ISparseSet>> pools_;
    std::vector<ISparseSet*> active_pools_;
};

} // namespace umbra::ecs
