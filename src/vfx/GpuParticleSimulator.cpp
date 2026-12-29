#include "umbra/vfx/GpuParticleSimulator.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

#if defined(UMBRA_HAS_VULKAN) && UMBRA_HAS_VULKAN
#include <vulkan/vulkan.h>
#endif

namespace umbra::vfx {
namespace {

#if defined(UMBRA_HAS_VULKAN) && UMBRA_HAS_VULKAN
[[nodiscard]] std::string resolve_particles_spv(const std::string& requested) {
    if (!requested.empty() && std::filesystem::exists(requested)) {
        return requested;
    }
    if (const char* env_dir = std::getenv("UMBRA_SHADER_SPV_DIR"); env_dir != nullptr && env_dir[0] != '\0') {
        const auto p = std::filesystem::path(env_dir) / "vk_particles.comp.spv";
        if (std::filesystem::exists(p)) return p.string();
    }
#if defined(UMBRA_SHADER_SPV_DIR)
    {
        const auto p = std::filesystem::path(UMBRA_SHADER_SPV_DIR) / "vk_particles.comp.spv";
        if (std::filesystem::exists(p)) return p.string();
    }
#endif
    return requested;
}

[[nodiscard]] bool read_binary(const std::string& path, std::vector<uint8_t>& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    out.assign((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return !out.empty() && (out.size() % 4u) == 0u;
}

struct VkComputeState {
    bool owns_device = true;
    VkInstance instance = VK_NULL_HANDLE;
    VkPhysicalDevice phys = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkQueue queue = VK_NULL_HANDLE;
    uint32_t queue_family = 0u;

    VkCommandPool cmd_pool = VK_NULL_HANDLE;
    VkCommandBuffer cmd_buf = VK_NULL_HANDLE;
    VkFence fence = VK_NULL_HANDLE;

    VkBuffer ssbo = VK_NULL_HANDLE;
    VkDeviceMemory ssbo_mem = VK_NULL_HANDLE;
    void* mapped = nullptr;
    VkDeviceSize buffer_bytes = 0u;

    VkDescriptorSetLayout dsl = VK_NULL_HANDLE;
    VkDescriptorPool dp = VK_NULL_HANDLE;
    VkDescriptorSet ds = VK_NULL_HANDLE;
    VkPipelineLayout pipe_layout = VK_NULL_HANDLE;
    VkShaderModule shader = VK_NULL_HANDLE;
    VkPipeline pipeline = VK_NULL_HANDLE;

    void destroy() noexcept {
        if (device != VK_NULL_HANDLE) {
            vkDeviceWaitIdle(device);
            if (pipeline != VK_NULL_HANDLE) vkDestroyPipeline(device, pipeline, nullptr);
            if (shader != VK_NULL_HANDLE) vkDestroyShaderModule(device, shader, nullptr);
            if (pipe_layout != VK_NULL_HANDLE) vkDestroyPipelineLayout(device, pipe_layout, nullptr);
            if (dp != VK_NULL_HANDLE) vkDestroyDescriptorPool(device, dp, nullptr);
            if (dsl != VK_NULL_HANDLE) vkDestroyDescriptorSetLayout(device, dsl, nullptr);
            if (mapped != nullptr && ssbo_mem != VK_NULL_HANDLE) {
                vkUnmapMemory(device, ssbo_mem);
                mapped = nullptr;
            }
            if (ssbo != VK_NULL_HANDLE) vkDestroyBuffer(device, ssbo, nullptr);
            if (ssbo_mem != VK_NULL_HANDLE) vkFreeMemory(device, ssbo_mem, nullptr);
            if (fence != VK_NULL_HANDLE) vkDestroyFence(device, fence, nullptr);
            if (cmd_pool != VK_NULL_HANDLE) vkDestroyCommandPool(device, cmd_pool, nullptr);
            if (owns_device) {
                vkDestroyDevice(device, nullptr);
            }
            device = VK_NULL_HANDLE;
        }
        if (owns_device && instance != VK_NULL_HANDLE) {
            vkDestroyInstance(instance, nullptr);
            instance = VK_NULL_HANDLE;
        }
    }
};

[[nodiscard]] bool find_mem_type(
    VkPhysicalDevice phys,
    uint32_t bits,
    VkMemoryPropertyFlags req,
    uint32_t& out_idx) noexcept {
    VkPhysicalDeviceMemoryProperties props{};
    vkGetPhysicalDeviceMemoryProperties(phys, &props);
    for (uint32_t i = 0u; i < props.memoryTypeCount; ++i) {
        if ((bits & (1u << i)) != 0u && (props.memoryTypes[i].propertyFlags & req) == req) {
            out_idx = i;
            return true;
        }
    }
    return false;
}
#endif

} // namespace

GpuParticleSimulator::GpuParticleSimulator(uint32_t max_particles)
    : capacity_(std::max(1u, max_particles)) {}

GpuParticleSimulator::~GpuParticleSimulator() {
    shutdown();
}

void GpuParticleSimulator::shutdown() noexcept {
#if defined(UMBRA_HAS_VULKAN) && UMBRA_HAS_VULKAN
    if (state_ != nullptr) {
        auto* st = static_cast<VkComputeState*>(state_);
        st->destroy();
        delete st;
        state_ = nullptr;
    }
#endif
    ready_ = false;
}

std::expected<void, std::string> GpuParticleSimulator::initialize(const std::string& spv_path) {
    shutdown();
#if defined(UMBRA_HAS_VULKAN) && UMBRA_HAS_VULKAN
    const std::string resolved = resolve_particles_spv(spv_path);
    std::vector<uint8_t> spv_bytes;
    if (!read_binary(resolved, spv_bytes)) {
        return std::unexpected("vk_particles.comp.spv not found or invalid: " + resolved);
    }

    auto* st = new VkComputeState();

    VkApplicationInfo app{};
    app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.pApplicationName = "Umbra25D_GpuParticles";
    app.apiVersion = VK_API_VERSION_1_3;

    VkInstanceCreateInfo ici{};
    ici.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    ici.pApplicationInfo = &app;
    if (vkCreateInstance(&ici, nullptr, &st->instance) != VK_SUCCESS) {
        st->destroy(); delete st;
        return std::unexpected(std::string{"vkCreateInstance failed"});
    }

    uint32_t dev_count = 0u;
    vkEnumeratePhysicalDevices(st->instance, &dev_count, nullptr);
    if (dev_count == 0u) {
        st->destroy(); delete st;
        return std::unexpected(std::string{"no Vulkan physical devices found"});
    }
    std::vector<VkPhysicalDevice> devs(dev_count);
    vkEnumeratePhysicalDevices(st->instance, &dev_count, devs.data());

    bool found = false;
    for (VkPhysicalDevice pd : devs) {
        uint32_t qcount = 0u;
        vkGetPhysicalDeviceQueueFamilyProperties(pd, &qcount, nullptr);
        std::vector<VkQueueFamilyProperties> qprops(qcount);
        vkGetPhysicalDeviceQueueFamilyProperties(pd, &qcount, qprops.data());
        for (uint32_t i = 0u; i < qcount; ++i) {
            if ((qprops[i].queueFlags & VK_QUEUE_COMPUTE_BIT) != 0u) {
                st->phys = pd;
                st->queue_family = i;
                VkPhysicalDeviceProperties dp{};
                vkGetPhysicalDeviceProperties(pd, &dp);
                device_name_ = dp.deviceName;
                found = true;
                break;
            }
        }
        if (found) break;
    }
    if (!found) {
        st->destroy(); delete st;
        return std::unexpected(std::string{"no Vulkan compute queue family found"});
    }

    const float qprio = 1.0f;
    VkDeviceQueueCreateInfo qci{};
    qci.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    qci.queueFamilyIndex = st->queue_family;
    qci.queueCount = 1u;
    qci.pQueuePriorities = &qprio;

    VkDeviceCreateInfo dci{};
    dci.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    dci.queueCreateInfoCount = 1u;
    dci.pQueueCreateInfos = &qci;
    if (vkCreateDevice(st->phys, &dci, nullptr, &st->device) != VK_SUCCESS) {
        st->destroy(); delete st;
        return std::unexpected(std::string{"vkCreateDevice failed"});
    }
    vkGetDeviceQueue(st->device, st->queue_family, 0u, &st->queue);

    // Storage buffer (host visible + coherent for deterministic readback)
    st->buffer_bytes = static_cast<VkDeviceSize>(capacity_) * sizeof(GpuParticleLayout);
    VkBufferCreateInfo bci{};
    bci.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bci.size = st->buffer_bytes;
    bci.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(st->device, &bci, nullptr, &st->ssbo) != VK_SUCCESS) {
        st->destroy(); delete st;
        return std::unexpected(std::string{"vkCreateBuffer failed"});
    }

    VkMemoryRequirements mem_req{};
    vkGetBufferMemoryRequirements(st->device, st->ssbo, &mem_req);
    uint32_t mem_idx = 0u;
    if (!find_mem_type(st->phys, mem_req.memoryTypeBits,
                       VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, mem_idx)) {
        st->destroy(); delete st;
        return std::unexpected(std::string{"no host-visible coherent memory for particle SSBO"});
    }
    VkMemoryAllocateInfo mai{};
    mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    mai.allocationSize = mem_req.size;
    mai.memoryTypeIndex = mem_idx;
    if (vkAllocateMemory(st->device, &mai, nullptr, &st->ssbo_mem) != VK_SUCCESS ||
        vkBindBufferMemory(st->device, st->ssbo, st->ssbo_mem, 0u) != VK_SUCCESS ||
        vkMapMemory(st->device, st->ssbo_mem, 0u, st->buffer_bytes, 0u, &st->mapped) != VK_SUCCESS) {
        st->destroy(); delete st;
        return std::unexpected(std::string{"failed to allocate/bind/map particle SSBO"});
    }

    // Descriptor set layout & pool (binding 0: storage buffer)
    VkDescriptorSetLayoutBinding bind{};
    bind.binding = 0u;
    bind.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    bind.descriptorCount = 1u;
    bind.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;

    VkDescriptorSetLayoutCreateInfo dsl_ci{};
    dsl_ci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    dsl_ci.bindingCount = 1u;
    dsl_ci.pBindings = &bind;
    if (vkCreateDescriptorSetLayout(st->device, &dsl_ci, nullptr, &st->dsl) != VK_SUCCESS) {
        st->destroy(); delete st;
        return std::unexpected(std::string{"vkCreateDescriptorSetLayout failed"});
    }

    VkDescriptorPoolSize dps{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1u};
    VkDescriptorPoolCreateInfo dp_ci{};
    dp_ci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    dp_ci.maxSets = 1u;
    dp_ci.poolSizeCount = 1u;
    dp_ci.pPoolSizes = &dps;
    if (vkCreateDescriptorPool(st->device, &dp_ci, nullptr, &st->dp) != VK_SUCCESS) {
        st->destroy(); delete st;
        return std::unexpected(std::string{"vkCreateDescriptorPool failed"});
    }

    VkDescriptorSetAllocateInfo dsai{};
    dsai.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    dsai.descriptorPool = st->dp;
    dsai.descriptorSetCount = 1u;
    dsai.pSetLayouts = &st->dsl;
    if (vkAllocateDescriptorSets(st->device, &dsai, &st->ds) != VK_SUCCESS) {
        st->destroy(); delete st;
        return std::unexpected(std::string{"vkAllocateDescriptorSets failed"});
    }

    VkDescriptorBufferInfo dbi{st->ssbo, 0u, st->buffer_bytes};
    VkWriteDescriptorSet wds{};
    wds.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    wds.dstSet = st->ds;
    wds.dstBinding = 0u;
    wds.descriptorCount = 1u;
    wds.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    wds.pBufferInfo = &dbi;
    vkUpdateDescriptorSets(st->device, 1u, &wds, 0u, nullptr);

    // Pipeline layout (32-byte push constants matching vk_particles.comp)
    VkPushConstantRange pcr{VK_SHADER_STAGE_COMPUTE_BIT, 0u, sizeof(GpuSimPushConstants)};
    VkPipelineLayoutCreateInfo plci{};
    plci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    plci.setLayoutCount = 1u;
    plci.pSetLayouts = &st->dsl;
    plci.pushConstantRangeCount = 1u;
    plci.pPushConstantRanges = &pcr;
    if (vkCreatePipelineLayout(st->device, &plci, nullptr, &st->pipe_layout) != VK_SUCCESS) {
        st->destroy(); delete st;
        return std::unexpected(std::string{"vkCreatePipelineLayout failed"});
    }

    // Shader module & compute pipeline
    VkShaderModuleCreateInfo smci{};
    smci.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    smci.codeSize = spv_bytes.size();
    smci.pCode = reinterpret_cast<const uint32_t*>(spv_bytes.data());
    if (vkCreateShaderModule(st->device, &smci, nullptr, &st->shader) != VK_SUCCESS) {
        st->destroy(); delete st;
        return std::unexpected(std::string{"vkCreateShaderModule failed"});
    }

    VkComputePipelineCreateInfo cpci{};
    cpci.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
    cpci.layout = st->pipe_layout;
    cpci.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    cpci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    cpci.stage.module = st->shader;
    cpci.stage.pName = "main";
    if (vkCreateComputePipelines(st->device, VK_NULL_HANDLE, 1u, &cpci, nullptr, &st->pipeline) != VK_SUCCESS) {
        st->destroy(); delete st;
        return std::unexpected(std::string{"vkCreateComputePipelines failed"});
    }

    // Command pool, buffer & fence
    VkCommandPoolCreateInfo cp_ci{};
    cp_ci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    cp_ci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    cp_ci.queueFamilyIndex = st->queue_family;
    if (vkCreateCommandPool(st->device, &cp_ci, nullptr, &st->cmd_pool) != VK_SUCCESS) {
        st->destroy(); delete st;
        return std::unexpected(std::string{"vkCreateCommandPool failed"});
    }

    VkCommandBufferAllocateInfo cbai{};
    cbai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    cbai.commandPool = st->cmd_pool;
    cbai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cbai.commandBufferCount = 1u;
    if (vkAllocateCommandBuffers(st->device, &cbai, &st->cmd_buf) != VK_SUCCESS) {
        st->destroy(); delete st;
        return std::unexpected(std::string{"vkAllocateCommandBuffers failed"});
    }

    VkFenceCreateInfo fci{};
    fci.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    if (vkCreateFence(st->device, &fci, nullptr, &st->fence) != VK_SUCCESS) {
        st->destroy(); delete st;
        return std::unexpected(std::string{"vkCreateFence failed"});
    }

    state_ = st;
    ready_ = true;
    return {};
#else
    (void)spv_path;
    return std::unexpected(std::string{"Vulkan backend disabled (UMBRA_HAS_VULKAN=0)"});
#endif
}

std::expected<void, std::string> GpuParticleSimulator::initialize_shared(
    void* vk_physical_device,
    void* vk_device,
    void* vk_compute_queue,
    uint32_t queue_family_index,
    const std::string& spv_path) {
    shutdown();
#if defined(UMBRA_HAS_VULKAN) && UMBRA_HAS_VULKAN
    if (vk_physical_device == nullptr || vk_device == nullptr || vk_compute_queue == nullptr) {
        return std::unexpected(std::string{"invalid shared Vulkan handles"});
    }
    const std::string resolved = resolve_particles_spv(spv_path);
    std::vector<uint8_t> spv_bytes;
    if (!read_binary(resolved, spv_bytes)) {
        return std::unexpected("vk_particles.comp.spv not found or invalid: " + resolved);
    }
    auto* st = new VkComputeState();
    st->owns_device = false;
    st->phys = reinterpret_cast<VkPhysicalDevice>(vk_physical_device);
    st->device = reinterpret_cast<VkDevice>(vk_device);
    st->queue = reinterpret_cast<VkQueue>(vk_compute_queue);
    st->queue_family = queue_family_index;

    VkPhysicalDeviceProperties dp{};
    vkGetPhysicalDeviceProperties(st->phys, &dp);
    device_name_ = std::string(dp.deviceName) + " (shared)";

    st->buffer_bytes = static_cast<VkDeviceSize>(capacity_) * sizeof(GpuParticleLayout);
    VkBufferCreateInfo bci{};
    bci.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bci.size = st->buffer_bytes;
    bci.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(st->device, &bci, nullptr, &st->ssbo) != VK_SUCCESS) {
        st->destroy(); delete st; return std::unexpected(std::string{"vkCreateBuffer failed (shared)"});
    }
    VkMemoryRequirements mem_req{};
    vkGetBufferMemoryRequirements(st->device, st->ssbo, &mem_req);
    uint32_t mem_idx = 0u;
    if (!find_mem_type(st->phys, mem_req.memoryTypeBits,
                       VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, mem_idx)) {
        st->destroy(); delete st; return std::unexpected(std::string{"no coherent memory (shared)"});
    }
    VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, mem_req.size, mem_idx};
    if (vkAllocateMemory(st->device, &mai, nullptr, &st->ssbo_mem) != VK_SUCCESS ||
        vkBindBufferMemory(st->device, st->ssbo, st->ssbo_mem, 0u) != VK_SUCCESS ||
        vkMapMemory(st->device, st->ssbo_mem, 0u, st->buffer_bytes, 0u, &st->mapped) != VK_SUCCESS) {
        st->destroy(); delete st; return std::unexpected(std::string{"SSBO map failed (shared)"});
    }

    VkDescriptorSetLayoutBinding bind{0u, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1u, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo dsl_ci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0u, 1u, &bind};
    VkDescriptorPoolSize dps{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1u};
    VkDescriptorPoolCreateInfo dp_ci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0u, 1u, 1u, &dps};
    if (vkCreateDescriptorSetLayout(st->device, &dsl_ci, nullptr, &st->dsl) != VK_SUCCESS ||
        vkCreateDescriptorPool(st->device, &dp_ci, nullptr, &st->dp) != VK_SUCCESS) {
        st->destroy(); delete st; return std::unexpected(std::string{"descriptor setup failed (shared)"});
    }
    VkDescriptorSetAllocateInfo dsai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, st->dp, 1u, &st->dsl};
    if (vkAllocateDescriptorSets(st->device, &dsai, &st->ds) != VK_SUCCESS) {
        st->destroy(); delete st; return std::unexpected(std::string{"descriptor alloc failed (shared)"});
    }
    VkDescriptorBufferInfo dbi{st->ssbo, 0u, st->buffer_bytes};
    VkWriteDescriptorSet wds{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, st->ds, 0u, 0u, 1u,
                             VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &dbi, nullptr};
    vkUpdateDescriptorSets(st->device, 1u, &wds, 0u, nullptr);

    VkPushConstantRange pcr{VK_SHADER_STAGE_COMPUTE_BIT, 0u, sizeof(GpuSimPushConstants)};
    VkPipelineLayoutCreateInfo plci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0u, 1u, &st->dsl, 1u, &pcr};
    VkShaderModuleCreateInfo smci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0u,
                                  spv_bytes.size(), reinterpret_cast<const uint32_t*>(spv_bytes.data())};
    if (vkCreatePipelineLayout(st->device, &plci, nullptr, &st->pipe_layout) != VK_SUCCESS ||
        vkCreateShaderModule(st->device, &smci, nullptr, &st->shader) != VK_SUCCESS) {
        st->destroy(); delete st; return std::unexpected(std::string{"pipeline layout/shader failed (shared)"});
    }
    VkComputePipelineCreateInfo cpci{};
    cpci.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
    cpci.layout = st->pipe_layout;
    cpci.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0u,
                  VK_SHADER_STAGE_COMPUTE_BIT, st->shader, "main", nullptr};
    VkCommandPoolCreateInfo cp_ci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr,
                                  VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, st->queue_family};
    VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, nullptr, 0u};
    if (vkCreateComputePipelines(st->device, VK_NULL_HANDLE, 1u, &cpci, nullptr, &st->pipeline) != VK_SUCCESS ||
        vkCreateCommandPool(st->device, &cp_ci, nullptr, &st->cmd_pool) != VK_SUCCESS ||
        vkCreateFence(st->device, &fci, nullptr, &st->fence) != VK_SUCCESS) {
        st->destroy(); delete st; return std::unexpected(std::string{"compute pipeline/pool failed (shared)"});
    }
    VkCommandBufferAllocateInfo cbai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr,
                                     st->cmd_pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1u};
    if (vkAllocateCommandBuffers(st->device, &cbai, &st->cmd_buf) != VK_SUCCESS) {
        st->destroy(); delete st; return std::unexpected(std::string{"cmd buffer alloc failed (shared)"});
    }
    state_ = st;
    ready_ = true;
    return {};
#else
    (void)vk_physical_device; (void)vk_device; (void)vk_compute_queue; (void)queue_family_index; (void)spv_path;
    return std::unexpected(std::string{"Vulkan backend disabled (UMBRA_HAS_VULKAN=0)"});
#endif
}

std::expected<void, std::string> GpuParticleSimulator::dispatch_step(
    std::span<GpuParticleLayout> particles,
    const GpuSimPushConstants& pc) {
#if defined(UMBRA_HAS_VULKAN) && UMBRA_HAS_VULKAN
    if (!ready_ || state_ == nullptr) {
        return std::unexpected(std::string{"GpuParticleSimulator not initialized"});
    }
    const uint32_t count = std::min<uint32_t>(pc.count, std::min<uint32_t>(capacity_, static_cast<uint32_t>(particles.size())));
    if (count == 0u) return {};

    auto* st = static_cast<VkComputeState*>(state_);
    const std::size_t bytes = static_cast<std::size_t>(count) * sizeof(GpuParticleLayout);
    std::memcpy(st->mapped, particles.data(), bytes);

    GpuSimPushConstants dispatch_pc = pc;
    dispatch_pc.count = count;

    vkResetCommandBuffer(st->cmd_buf, 0u);
    VkCommandBufferBeginInfo bi{};
    bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(st->cmd_buf, &bi);
    vkCmdBindPipeline(st->cmd_buf, VK_PIPELINE_BIND_POINT_COMPUTE, st->pipeline);
    vkCmdBindDescriptorSets(st->cmd_buf, VK_PIPELINE_BIND_POINT_COMPUTE, st->pipe_layout, 0u, 1u, &st->ds, 0u, nullptr);
    vkCmdPushConstants(st->cmd_buf, st->pipe_layout, VK_SHADER_STAGE_COMPUTE_BIT, 0u, sizeof(GpuSimPushConstants), &dispatch_pc);
    const uint32_t groups = (count + 63u) / 64u;
    vkCmdDispatch(st->cmd_buf, groups, 1u, 1u);

    VkMemoryBarrier mb{};
    mb.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
    mb.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
    mb.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(st->cmd_buf,
                         VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                         VK_PIPELINE_STAGE_HOST_BIT,
                         0u, 1u, &mb, 0u, nullptr, 0u, nullptr);
    vkEndCommandBuffer(st->cmd_buf);

    vkResetFences(st->device, 1u, &st->fence);
    VkSubmitInfo si{};
    si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    si.commandBufferCount = 1u;
    si.pCommandBuffers = &st->cmd_buf;
    if (vkQueueSubmit(st->queue, 1u, &si, st->fence) != VK_SUCCESS) {
        return std::unexpected(std::string{"vkQueueSubmit compute failed"});
    }
    if (vkWaitForFences(st->device, 1u, &st->fence, VK_TRUE, 5'000'000'000ULL) != VK_SUCCESS) {
        return std::unexpected(std::string{"vkWaitForFences compute timed out"});
    }

    std::memcpy(particles.data(), st->mapped, bytes);
    ++dispatch_count_;
    return {};
#else
    (void)particles; (void)pc;
    return std::unexpected(std::string{"Vulkan backend disabled (UMBRA_HAS_VULKAN=0)"});
#endif
}

} // namespace umbra::vfx
