#include "gfx/renderer.h"

#include "sprite_frag.h"
#include "sprite_vert.h"

#include "paf/log.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <volk.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <format>
#include <stdexcept>
#include <vector>

namespace gfx {
namespace {

constexpr std::uint32_t kFramesInFlight = 2;
constexpr std::uint32_t kMaxDraws = 1024;  // per frame

Renderer* g_current = nullptr;

void Check(VkResult result, const char* what) {
    if (result != VK_SUCCESS) {
        throw std::runtime_error(std::format("{} failed ({})", what, static_cast<int>(result)));
    }
}

VKAPI_ATTR VkBool32 VKAPI_CALL OnMessage(VkDebugUtilsMessageSeverityFlagBitsEXT,
                                         VkDebugUtilsMessageTypeFlagsEXT,
                                         const VkDebugUtilsMessengerCallbackDataEXT* data, void*) {
    paf::Log("vulkan: {}", data->pMessage);
    return VK_FALSE;
}

}  // namespace

struct Renderer::Impl {
    struct Frame {
        VkCommandPool pool = VK_NULL_HANDLE;
        VkCommandBuffer commands = VK_NULL_HANDLE;
        VkSemaphore acquired = VK_NULL_HANDLE;
        VkFence done = VK_NULL_HANDLE;
        VkBuffer constants = VK_NULL_HANDLE;
        VkDeviceMemory constants_memory = VK_NULL_HANDLE;
        std::byte* mapped = nullptr;
        VkDescriptorPool descriptors = VK_NULL_HANDLE;
    };
    struct Texture {
        VkImage image = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
    };

    platform::Window& window;
    VkInstance instance = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT messenger = VK_NULL_HANDLE;
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    VkPhysicalDevice gpu = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    std::uint32_t family = 0;
    VkQueue queue = VK_NULL_HANDLE;
    VkSwapchainKHR swapchain = VK_NULL_HANDLE;
    VkExtent2D extent{};
    std::vector<VkImage> images;
    std::vector<VkImageView> views;
    std::vector<VkSemaphore> rendered;  // one per image, since present holds it
    std::array<Frame, kFramesInFlight> frames;
    std::uint32_t frame_index = 0;
    VkSurfaceFormatKHR format{};
    VkDeviceSize constants_stride = 0;
    VkSampler sampler = VK_NULL_HANDLE;
    VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
    VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
    std::vector<Texture> textures;
    std::vector<VkPipeline> pipelines;
    PipelineId sprite{};
    bool stale = true;

    explicit Impl(platform::Window& w) : window(w) {}

    ~Impl() {
        if (device) {
            vkDeviceWaitIdle(device);
            DestroyImages();
            if (swapchain) vkDestroySwapchainKHR(device, swapchain, nullptr);
            for (const VkPipeline pipeline : pipelines) {
                vkDestroyPipeline(device, pipeline, nullptr);
            }
            for (const Texture& texture : textures) DestroyTexture(texture);
            vkDestroyPipelineLayout(device, pipeline_layout, nullptr);
            vkDestroyDescriptorSetLayout(device, set_layout, nullptr);
            vkDestroySampler(device, sampler, nullptr);
            for (const Frame& frame : frames) {
                vkDestroyDescriptorPool(device, frame.descriptors, nullptr);
                vkDestroyBuffer(device, frame.constants, nullptr);
                vkFreeMemory(device, frame.constants_memory, nullptr);
                vkDestroyFence(device, frame.done, nullptr);
                vkDestroySemaphore(device, frame.acquired, nullptr);
                vkDestroyCommandPool(device, frame.pool, nullptr);
            }
            vkDestroyDevice(device, nullptr);
        }
        if (surface) vkDestroySurfaceKHR(instance, surface, nullptr);
        if (messenger) vkDestroyDebugUtilsMessengerEXT(instance, messenger, nullptr);
        if (instance) vkDestroyInstance(instance, nullptr);
    }

    void Initialise() {
        Check(volkInitialize(), "loading Vulkan");
        CreateInstance();
        VkWin32SurfaceCreateInfoKHR info{VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};
        info.hinstance = GetModuleHandleW(nullptr);
        info.hwnd = static_cast<HWND>(window.native_handle());
        Check(vkCreateWin32SurfaceKHR(instance, &info, nullptr, &surface), "creating the surface");
        PickGpu();
        CreateDevice();
        PickFormat();
        CreateLayouts();
        for (Frame& frame : frames) CreateFrame(frame);
    }

    void CreateInstance() {
        std::vector<const char*> extensions{VK_KHR_SURFACE_EXTENSION_NAME,
                                            VK_KHR_WIN32_SURFACE_EXTENSION_NAME};
        std::vector<const char*> layers;
#ifndef NDEBUG
        std::uint32_t count = 0;
        vkEnumerateInstanceLayerProperties(&count, nullptr);
        std::vector<VkLayerProperties> available(count);
        vkEnumerateInstanceLayerProperties(&count, available.data());
        constexpr const char* validation = "VK_LAYER_KHRONOS_validation";
        if (std::ranges::any_of(available, [&](const VkLayerProperties& layer) {
                return std::strcmp(layer.layerName, validation) == 0;
            })) {
            layers.push_back(validation);
            extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
        } else {
            paf::Log("vulkan: validation layer not installed, running without it");
        }
#endif
        VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
        app.pApplicationName = "OpenVSH";
        app.apiVersion = VK_API_VERSION_1_3;
        VkInstanceCreateInfo info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
        info.pApplicationInfo = &app;
        info.enabledLayerCount = static_cast<std::uint32_t>(layers.size());
        info.ppEnabledLayerNames = layers.data();
        info.enabledExtensionCount = static_cast<std::uint32_t>(extensions.size());
        info.ppEnabledExtensionNames = extensions.data();
        Check(vkCreateInstance(&info, nullptr, &instance), "creating the Vulkan instance");
        volkLoadInstance(instance);

        if (!layers.empty()) {
            VkDebugUtilsMessengerCreateInfoEXT debug{
                VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
            debug.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
                                    VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
            debug.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                                VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
            debug.pfnUserCallback = OnMessage;
            Check(vkCreateDebugUtilsMessengerEXT(instance, &debug, nullptr, &messenger),
                  "creating the debug messenger");
        }
    }

    // Picks the first suitable GPU, preferring a discrete one.
    void PickGpu() {
        std::uint32_t count = 0;
        vkEnumeratePhysicalDevices(instance, &count, nullptr);
        std::vector<VkPhysicalDevice> gpus(count);
        vkEnumeratePhysicalDevices(instance, &count, gpus.data());
        std::string name;
        for (const VkPhysicalDevice candidate : gpus) {
            VkPhysicalDeviceProperties properties;
            vkGetPhysicalDeviceProperties(candidate, &properties);
            if (properties.apiVersion < VK_API_VERSION_1_3) continue;
            const auto queue_family = FindQueueFamily(candidate);
            if (queue_family == VK_QUEUE_FAMILY_IGNORED) continue;
            const bool discrete = properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU;
            if (gpu && !discrete) continue;
            gpu = candidate;
            family = queue_family;
            name = properties.deviceName;
            if (discrete) break;
        }
        if (!gpu) throw std::runtime_error("no GPU with Vulkan 1.3 can draw to this window");
        paf::Log("vulkan: using {}", name);
    }

    std::uint32_t FindQueueFamily(VkPhysicalDevice candidate) const {
        std::uint32_t count = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(candidate, &count, nullptr);
        std::vector<VkQueueFamilyProperties> families(count);
        vkGetPhysicalDeviceQueueFamilyProperties(candidate, &count, families.data());
        for (std::uint32_t i = 0; i < count; ++i) {
            VkBool32 presents = VK_FALSE;
            vkGetPhysicalDeviceSurfaceSupportKHR(candidate, i, surface, &presents);
            if (presents && families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) return i;
        }
        return VK_QUEUE_FAMILY_IGNORED;
    }

    void CreateDevice() {
        const float priority = 1.0f;
        VkDeviceQueueCreateInfo queue_info{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
        queue_info.queueFamilyIndex = family;
        queue_info.queueCount = 1;
        queue_info.pQueuePriorities = &priority;
        VkPhysicalDeviceVulkan13Features features{
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
        features.dynamicRendering = VK_TRUE;
        features.synchronization2 = VK_TRUE;
        const char* extension = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
        VkDeviceCreateInfo info{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
        info.pNext = &features;
        info.queueCreateInfoCount = 1;
        info.pQueueCreateInfos = &queue_info;
        info.enabledExtensionCount = 1;
        info.ppEnabledExtensionNames = &extension;
        Check(vkCreateDevice(gpu, &info, nullptr, &device), "creating the Vulkan device");
        volkLoadDevice(device);
        vkGetDeviceQueue(device, family, 0, &queue);
    }

    VkSemaphore CreateSemaphoreHandle() const {
        const VkSemaphoreCreateInfo info{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        VkSemaphore semaphore = VK_NULL_HANDLE;
        Check(vkCreateSemaphore(device, &info, nullptr, &semaphore), "creating a semaphore");
        return semaphore;
    }

    void CreateFrame(Frame& frame) {
        VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pool.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        pool.queueFamilyIndex = family;
        Check(vkCreateCommandPool(device, &pool, nullptr, &frame.pool), "creating a command pool");
        VkCommandBufferAllocateInfo allocate{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        allocate.commandPool = frame.pool;
        allocate.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocate.commandBufferCount = 1;
        Check(vkAllocateCommandBuffers(device, &allocate, &frame.commands),
              "allocating a command buffer");
        frame.acquired = CreateSemaphoreHandle();
        VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        Check(vkCreateFence(device, &fence, nullptr, &frame.done), "creating a fence");

        const VkDeviceSize size = constants_stride * kMaxDraws;
        CreateBuffer(size, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, frame.constants,
                     frame.constants_memory);
        void* mapped = nullptr;
        Check(vkMapMemory(device, frame.constants_memory, 0, size, 0, &mapped), "mapping memory");
        frame.mapped = static_cast<std::byte*>(mapped);
        const std::array<VkDescriptorPoolSize, 2> sizes{
            {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, kMaxDraws},
             {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
              kMaxDraws * static_cast<std::uint32_t>(kMaxTextures)}}};
        VkDescriptorPoolCreateInfo descriptors{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        descriptors.maxSets = kMaxDraws;
        descriptors.poolSizeCount = static_cast<std::uint32_t>(sizes.size());
        descriptors.pPoolSizes = sizes.data();
        Check(vkCreateDescriptorPool(device, &descriptors, nullptr, &frame.descriptors),
              "creating a descriptor pool");
    }

    std::uint32_t FindMemory(std::uint32_t allowed, VkMemoryPropertyFlags wanted) const {
        VkPhysicalDeviceMemoryProperties memory;
        vkGetPhysicalDeviceMemoryProperties(gpu, &memory);
        for (std::uint32_t i = 0; i < memory.memoryTypeCount; ++i) {
            if (allowed & 1u << i && (memory.memoryTypes[i].propertyFlags & wanted) == wanted) {
                return i;
            }
        }
        throw std::runtime_error("the GPU has no suitable memory");
    }

    VkDeviceMemory Allocate(const VkMemoryRequirements& needs, VkMemoryPropertyFlags wanted) const {
        VkMemoryAllocateInfo info{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        info.allocationSize = needs.size;
        info.memoryTypeIndex = FindMemory(needs.memoryTypeBits, wanted);
        VkDeviceMemory memory = VK_NULL_HANDLE;
        Check(vkAllocateMemory(device, &info, nullptr, &memory), "allocating GPU memory");
        return memory;
    }

    // Visible to the CPU, without needing flushes.
    void CreateBuffer(VkDeviceSize size, VkBufferUsageFlags usage, VkBuffer& buffer,
                      VkDeviceMemory& memory) const {
        VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        info.size = size;
        info.usage = usage;
        Check(vkCreateBuffer(device, &info, nullptr, &buffer), "creating a buffer");
        VkMemoryRequirements needs;
        vkGetBufferMemoryRequirements(device, buffer, &needs);
        memory = Allocate(needs, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                     VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        Check(vkBindBufferMemory(device, buffer, memory, 0), "binding a buffer");
    }

    // One layout serves every pipeline: constants, then the textures.
    void CreateLayouts() {
        VkPhysicalDeviceProperties properties;
        vkGetPhysicalDeviceProperties(gpu, &properties);
        const VkDeviceSize align =
            std::max<VkDeviceSize>(properties.limits.minUniformBufferOffsetAlignment, 1);
        constants_stride = (kMaxConstants + align - 1) / align * align;

        VkSamplerCreateInfo sampling{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        sampling.magFilter = VK_FILTER_LINEAR;
        sampling.minFilter = VK_FILTER_LINEAR;
        sampling.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        sampling.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sampling.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sampling.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sampling.maxLod = VK_LOD_CLAMP_NONE;
        Check(vkCreateSampler(device, &sampling, nullptr, &sampler), "creating a sampler");

        std::array<VkDescriptorSetLayoutBinding, 1 + kMaxTextures> bindings{};
        for (std::uint32_t i = 0; i < bindings.size(); ++i) {
            bindings[i].binding = i;
            bindings[i].descriptorType = i ? VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER
                                           : VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
            bindings[i].descriptorCount = 1;
            bindings[i].stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
        }
        VkDescriptorSetLayoutCreateInfo set{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        set.bindingCount = static_cast<std::uint32_t>(bindings.size());
        set.pBindings = bindings.data();
        Check(vkCreateDescriptorSetLayout(device, &set, nullptr, &set_layout),
              "creating a descriptor layout");
        VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        layout.setLayoutCount = 1;
        layout.pSetLayouts = &set_layout;
        Check(vkCreatePipelineLayout(device, &layout, nullptr, &pipeline_layout),
              "creating a pipeline layout");
    }

    void DestroyTexture(const Texture& texture) const {
        vkDestroyImageView(device, texture.view, nullptr);
        vkDestroyImage(device, texture.image, nullptr);
        vkFreeMemory(device, texture.memory, nullptr);
    }

    TextureId CreateTexture(std::uint32_t width, std::uint32_t height, std::uint32_t levels,
                            std::span<const std::uint8_t> pixels) {
        std::vector<VkBufferImageCopy> copies;
        VkDeviceSize offset = 0;
        for (std::uint32_t i = 0; i < levels; ++i) {
            VkBufferImageCopy copy{};
            copy.bufferOffset = offset;
            copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, i, 0, 1};
            copy.imageExtent = {std::max(width >> i, 1u), std::max(height >> i, 1u), 1};
            offset += VkDeviceSize{4} * copy.imageExtent.width * copy.imageExtent.height;
            copies.push_back(copy);
        }
        if (levels == 0 || offset != pixels.size()) {
            throw std::runtime_error("a texture has the wrong amount of data");
        }

        // Kept in `textures` from the start, so a failure below cannot leak it.
        Texture& texture = textures.emplace_back();
        VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        info.imageType = VK_IMAGE_TYPE_2D;
        info.format = VK_FORMAT_B8G8R8A8_UNORM;
        info.extent = {width, height, 1};
        info.mipLevels = levels;
        info.arrayLayers = 1;
        info.samples = VK_SAMPLE_COUNT_1_BIT;
        info.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        Check(vkCreateImage(device, &info, nullptr, &texture.image), "creating a texture");
        VkMemoryRequirements needs;
        vkGetImageMemoryRequirements(device, texture.image, &needs);
        texture.memory = Allocate(needs, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        Check(vkBindImageMemory(device, texture.image, texture.memory, 0), "binding a texture");
        VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        view.image = texture.image;
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = info.format;
        view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, levels, 0, 1};
        Check(vkCreateImageView(device, &view, nullptr, &texture.view), "creating a texture view");

        VkBuffer staging = VK_NULL_HANDLE;
        VkDeviceMemory staging_memory = VK_NULL_HANDLE;
        VkCommandPool pool = VK_NULL_HANDLE;
        const auto clean_up = [&] {
            vkDestroyCommandPool(device, pool, nullptr);
            vkDestroyBuffer(device, staging, nullptr);
            vkFreeMemory(device, staging_memory, nullptr);
        };
        try {
            CreateBuffer(offset, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, staging, staging_memory);
            void* mapped = nullptr;
            Check(vkMapMemory(device, staging_memory, 0, offset, 0, &mapped), "mapping memory");
            std::memcpy(mapped, pixels.data(), pixels.size());
            Upload(texture.image, levels, staging, copies, pool);
        } catch (...) {
            clean_up();
            throw;
        }
        clean_up();
        return static_cast<TextureId>(textures.size() - 1);
    }

    // Waits for the copy: textures are only made while loading.
    void Upload(VkImage image, std::uint32_t levels, VkBuffer from,
                std::span<const VkBufferImageCopy> copies, VkCommandPool& pool) const {
        VkCommandPoolCreateInfo pool_info{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pool_info.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        pool_info.queueFamilyIndex = family;
        Check(vkCreateCommandPool(device, &pool_info, nullptr, &pool), "creating a command pool");
        VkCommandBufferAllocateInfo allocate{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        allocate.commandPool = pool;
        allocate.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocate.commandBufferCount = 1;
        VkCommandBuffer commands = VK_NULL_HANDLE;
        Check(vkAllocateCommandBuffers(device, &allocate, &commands),
              "allocating a command buffer");
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        Check(vkBeginCommandBuffer(commands, &begin), "starting a command buffer");

        VkImageMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        barrier.dstStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
        barrier.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = image;
        barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, levels, 0, 1};
        VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dependency.imageMemoryBarrierCount = 1;
        dependency.pImageMemoryBarriers = &barrier;
        vkCmdPipelineBarrier2(commands, &dependency);
        vkCmdCopyBufferToImage(commands, from, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                               static_cast<std::uint32_t>(copies.size()), copies.data());
        barrier.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
        barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        barrier.dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
        barrier.dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
        barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        vkCmdPipelineBarrier2(commands, &dependency);
        Check(vkEndCommandBuffer(commands), "finishing a command buffer");

        VkCommandBufferSubmitInfo submitted{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
        submitted.commandBuffer = commands;
        VkSubmitInfo2 submit{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
        submit.commandBufferInfoCount = 1;
        submit.pCommandBufferInfos = &submitted;
        Check(vkQueueSubmit2(queue, 1, &submit, VK_NULL_HANDLE), "uploading a texture");
        Check(vkQueueWaitIdle(queue), "uploading a texture");
    }

    VkShaderModule CreateShader(std::span<const std::uint32_t> code) const {
        VkShaderModuleCreateInfo info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        info.codeSize = code.size_bytes();
        info.pCode = code.data();
        VkShaderModule shader = VK_NULL_HANDLE;
        Check(vkCreateShaderModule(device, &info, nullptr, &shader), "loading a shader");
        return shader;
    }

    PipelineId CreatePipeline(std::span<const std::uint32_t> vertex,
                              std::span<const std::uint32_t> fragment) {
        std::array<VkPipelineShaderStageCreateInfo, 2> stages{};
        for (auto& stage : stages) {
            stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
            stage.pName = "main";
        }
        stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;

        VkPipelineVertexInputStateCreateInfo input{
            VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        VkPipelineInputAssemblyStateCreateInfo assembly{
            VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
        VkPipelineViewportStateCreateInfo viewport{
            VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        viewport.viewportCount = 1;
        viewport.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo raster{
            VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        raster.lineWidth = 1.0f;
        VkPipelineMultisampleStateCreateInfo samples{
            VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        samples.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineColorBlendAttachmentState blend{};
        blend.blendEnable = VK_TRUE;
        blend.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
        blend.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        blend.srcAlphaBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
        blend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        blend.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                               VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        VkPipelineColorBlendStateCreateInfo blending{
            VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        blending.attachmentCount = 1;
        blending.pAttachments = &blend;
        const std::array<VkDynamicState, 2> dynamic_states{VK_DYNAMIC_STATE_VIEWPORT,
                                                           VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dynamic{
            VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dynamic.dynamicStateCount = static_cast<std::uint32_t>(dynamic_states.size());
        dynamic.pDynamicStates = dynamic_states.data();
        VkPipelineRenderingCreateInfo target{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
        target.colorAttachmentCount = 1;
        target.pColorAttachmentFormats = &format.format;

        VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        info.pNext = &target;
        info.stageCount = static_cast<std::uint32_t>(stages.size());
        info.pStages = stages.data();
        info.pVertexInputState = &input;
        info.pInputAssemblyState = &assembly;
        info.pViewportState = &viewport;
        info.pRasterizationState = &raster;
        info.pMultisampleState = &samples;
        info.pColorBlendState = &blending;
        info.pDynamicState = &dynamic;
        info.layout = pipeline_layout;

        VkPipeline pipeline = VK_NULL_HANDLE;
        VkResult result = VK_SUCCESS;
        try {
            stages[0].module = CreateShader(vertex);
            stages[1].module = CreateShader(fragment);
            result = vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &info, nullptr, &pipeline);
        } catch (...) {
            vkDestroyShaderModule(device, stages[0].module, nullptr);
            throw;
        }
        for (const auto& stage : stages) vkDestroyShaderModule(device, stage.module, nullptr);
        Check(result, "creating a pipeline");
        pipelines.push_back(pipeline);
        return static_cast<PipelineId>(pipelines.size() - 1);
    }

    void PickFormat() {
        std::uint32_t count = 0;
        vkGetPhysicalDeviceSurfaceFormatsKHR(gpu, surface, &count, nullptr);
        std::vector<VkSurfaceFormatKHR> formats(count);
        vkGetPhysicalDeviceSurfaceFormatsKHR(gpu, surface, &count, formats.data());
        if (formats.empty()) throw std::runtime_error("the surface offers no formats");
        // The console blends in display space, so avoid an sRGB target.
        format = formats.front();
        for (const VkSurfaceFormatKHR& candidate : formats) {
            if (candidate.format == VK_FORMAT_B8G8R8A8_UNORM ||
                candidate.format == VK_FORMAT_R8G8B8A8_UNORM) {
                format = candidate;
                break;
            }
        }
    }

    void DestroyImages() {
        for (const VkImageView view : views) vkDestroyImageView(device, view, nullptr);
        for (const VkSemaphore semaphore : rendered) vkDestroySemaphore(device, semaphore, nullptr);
        views.clear();
        rendered.clear();
    }

    // False while the window has no area.
    bool CreateSwapchain() {
        VkSurfaceCapabilitiesKHR caps;
        Check(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(gpu, surface, &caps),
              "reading the surface size");
        VkExtent2D size = caps.currentExtent;
        if (size.width == 0xFFFFFFFF) {
            const platform::Extent actual = window.size();
            size.width = std::clamp(actual.width, caps.minImageExtent.width,
                                    caps.maxImageExtent.width);
            size.height = std::clamp(actual.height, caps.minImageExtent.height,
                                     caps.maxImageExtent.height);
        }
        if (size.width == 0 || size.height == 0) return false;

        vkDeviceWaitIdle(device);
        const VkSwapchainKHR old = swapchain;
        VkSwapchainCreateInfoKHR info{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
        info.surface = surface;
        info.minImageCount = caps.minImageCount + 1;
        if (caps.maxImageCount) info.minImageCount = std::min(info.minImageCount, caps.maxImageCount);
        info.imageFormat = format.format;
        info.imageColorSpace = format.colorSpace;
        info.imageExtent = size;
        info.imageArrayLayers = 1;
        info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
        info.preTransform = caps.currentTransform;
        info.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
        info.presentMode = VK_PRESENT_MODE_FIFO_KHR;
        info.clipped = VK_TRUE;
        info.oldSwapchain = old;
        VkSwapchainKHR created = VK_NULL_HANDLE;
        Check(vkCreateSwapchainKHR(device, &info, nullptr, &created), "creating the swapchain");
        DestroyImages();
        if (old) vkDestroySwapchainKHR(device, old, nullptr);
        swapchain = created;
        extent = size;

        std::uint32_t count = 0;
        vkGetSwapchainImagesKHR(device, swapchain, &count, nullptr);
        images.resize(count);
        vkGetSwapchainImagesKHR(device, swapchain, &count, images.data());
        for (const VkImage image : images) {
            VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
            view.image = image;
            view.viewType = VK_IMAGE_VIEW_TYPE_2D;
            view.format = format.format;
            view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            views.push_back(VK_NULL_HANDLE);
            Check(vkCreateImageView(device, &view, nullptr, &views.back()),
                  "creating an image view");
            rendered.push_back(CreateSemaphoreHandle());
        }
        stale = false;
        return true;
    }

    static void Transition(VkCommandBuffer commands, VkImage image, VkImageLayout from,
                           VkImageLayout to) {
        const bool to_draw = to == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        VkImageMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        barrier.srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
        barrier.srcAccessMask = to_draw ? 0 : VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
        barrier.dstStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
        barrier.dstAccessMask = to_draw ? VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT : 0;
        barrier.oldLayout = from;
        barrier.newLayout = to;
        barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = image;
        barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dependency.imageMemoryBarrierCount = 1;
        dependency.pImageMemoryBarriers = &barrier;
        vkCmdPipelineBarrier2(commands, &dependency);
    }

    void DrawMarker(VkCommandBuffer commands, const Marker& marker) const {
        const float sx = static_cast<float>(extent.width) / 1920.0f;
        const float sy = static_cast<float>(extent.height) / 1080.0f;
        const auto pixel = [](float value, std::uint32_t limit) {
            return static_cast<std::int32_t>(std::clamp(value, 0.0f, static_cast<float>(limit)));
        };
        const std::int32_t left = pixel(marker.x * sx, extent.width);
        const std::int32_t top = pixel(marker.y * sy, extent.height);
        const std::int32_t right = pixel((marker.x + marker.width) * sx, extent.width);
        const std::int32_t bottom = pixel((marker.y + marker.height) * sy, extent.height);
        if (right <= left || bottom <= top) return;
        VkClearAttachment clear{};
        clear.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        clear.clearValue.color = {{marker.shade, marker.shade, marker.shade, 1.0f}};
        const VkClearRect rect{{{left, top},
                                {static_cast<std::uint32_t>(right - left),
                                 static_cast<std::uint32_t>(bottom - top)}}, 0, 1};
        vkCmdClearAttachments(commands, 1, &clear, 1, &rect);
    }

    void DrawAll(const Frame& frame, const DrawList& draws) const {
        if (draws.empty()) return;
        const VkCommandBuffer commands = frame.commands;
        const VkViewport viewport{0.0f, 0.0f, static_cast<float>(extent.width),
                                  static_cast<float>(extent.height), 0.0f, 1.0f};
        const VkRect2D scissor{{0, 0}, extent};
        vkCmdSetViewport(commands, 0, 1, &viewport);
        vkCmdSetScissor(commands, 0, 1, &scissor);
        if (draws.size() > kMaxDraws) throw std::runtime_error("too many draws in one frame");
        for (std::size_t i = 0; i < draws.size(); ++i) {
            const Draw& draw = draws[i];
            const VkDeviceSize offset = constants_stride * i;
            std::memcpy(frame.mapped + offset, draw.constants.data(), draw.constants.size());

            VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            allocate.descriptorPool = frame.descriptors;
            allocate.descriptorSetCount = 1;
            allocate.pSetLayouts = &set_layout;
            VkDescriptorSet set = VK_NULL_HANDLE;
            Check(vkAllocateDescriptorSets(device, &allocate, &set), "allocating descriptors");
            const VkDescriptorBufferInfo buffer{frame.constants, offset, kMaxConstants};
            std::array<VkDescriptorImageInfo, kMaxTextures> sampled{};
            std::array<VkWriteDescriptorSet, 1 + kMaxTextures> writes{};
            for (std::uint32_t w = 0; w < writes.size(); ++w) {
                writes[w].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                writes[w].dstSet = set;
                writes[w].dstBinding = w;
                writes[w].descriptorCount = 1;
                if (w == 0) {
                    writes[w].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
                    writes[w].pBufferInfo = &buffer;
                    continue;
                }
                const auto texture = static_cast<std::size_t>(draw.textures[w - 1]);
                sampled[w - 1] = {sampler, textures.at(texture).view,
                                  VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
                writes[w].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                writes[w].pImageInfo = &sampled[w - 1];
            }
            vkUpdateDescriptorSets(device, static_cast<std::uint32_t>(writes.size()),
                                   writes.data(), 0, nullptr);
            vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS,
                              pipelines.at(static_cast<std::size_t>(draw.pipeline)));
            vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_layout, 0,
                                    1, &set, 0, nullptr);
            vkCmdDraw(commands, 4, 1, 0, 0);
        }
    }

    void Record(const Frame& frame, std::uint32_t image, std::span<const Marker> markers,
                const DrawList& draws) const {
        const VkCommandBuffer commands = frame.commands;
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        Check(vkBeginCommandBuffer(commands, &begin), "starting a command buffer");
        Transition(commands, images[image], VK_IMAGE_LAYOUT_UNDEFINED,
                   VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        VkRenderingAttachmentInfo colour{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        colour.imageView = views[image];
        colour.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        colour.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        colour.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        colour.clearValue.color = {{0.0f, 0.0f, 0.0f, 1.0f}};
        VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
        rendering.renderArea.extent = extent;
        rendering.layerCount = 1;
        rendering.colorAttachmentCount = 1;
        rendering.pColorAttachments = &colour;
        vkCmdBeginRendering(commands, &rendering);
        for (const Marker& marker : markers) DrawMarker(commands, marker);
        DrawAll(frame, draws);
        vkCmdEndRendering(commands);
        Transition(commands, images[image], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                   VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
        Check(vkEndCommandBuffer(commands), "finishing a command buffer");
    }

    bool DrawFrame(std::span<const Marker> markers, const DrawList& draws) {
        const platform::Extent size = window.size();
        if (size.width == 0 || size.height == 0) return false;
        if ((stale || size.width != extent.width || size.height != extent.height) &&
            !CreateSwapchain()) {
            return false;
        }

        const Frame& frame = frames[frame_index];
        Check(vkWaitForFences(device, 1, &frame.done, VK_TRUE, UINT64_MAX), "waiting for a frame");
        std::uint32_t image = 0;
        const VkResult acquired = vkAcquireNextImageKHR(device, swapchain, UINT64_MAX,
                                                        frame.acquired, VK_NULL_HANDLE, &image);
        if (acquired == VK_ERROR_OUT_OF_DATE_KHR) {
            stale = true;
            return false;
        }
        if (acquired != VK_SUBOPTIMAL_KHR) Check(acquired, "acquiring an image");
        // Reset only once a submit is certain, or the next wait never returns.
        vkResetFences(device, 1, &frame.done);
        vkResetCommandPool(device, frame.pool, 0);
        vkResetDescriptorPool(device, frame.descriptors, 0);
        Record(frame, image, markers, draws);

        VkSemaphoreSubmitInfo wait{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
        wait.semaphore = frame.acquired;
        wait.stageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
        VkSemaphoreSubmitInfo signal = wait;
        signal.semaphore = rendered[image];
        VkCommandBufferSubmitInfo commands{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
        commands.commandBuffer = frame.commands;
        VkSubmitInfo2 submit{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
        submit.waitSemaphoreInfoCount = 1;
        submit.pWaitSemaphoreInfos = &wait;
        submit.commandBufferInfoCount = 1;
        submit.pCommandBufferInfos = &commands;
        submit.signalSemaphoreInfoCount = 1;
        submit.pSignalSemaphoreInfos = &signal;
        Check(vkQueueSubmit2(queue, 1, &submit, frame.done), "submitting a frame");

        VkPresentInfoKHR present{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
        present.waitSemaphoreCount = 1;
        present.pWaitSemaphores = &rendered[image];
        present.swapchainCount = 1;
        present.pSwapchains = &swapchain;
        present.pImageIndices = &image;
        const VkResult presented = vkQueuePresentKHR(queue, &present);
        if (presented == VK_ERROR_OUT_OF_DATE_KHR || presented == VK_SUBOPTIMAL_KHR) {
            stale = true;
        } else {
            Check(presented, "presenting a frame");
        }
        frame_index = (frame_index + 1) % kFramesInFlight;
        return true;
    }
};

Renderer::Renderer(platform::Window& window) : impl_(std::make_unique<Impl>(window)) {
    impl_->Initialise();
    impl_->sprite = impl_->CreatePipeline(sprite_vert, sprite_frag);
    g_current = this;
}
Renderer::~Renderer() { g_current = nullptr; }
Renderer* Renderer::Current() { return g_current; }

TextureId Renderer::CreateTexture(std::uint32_t width, std::uint32_t height, std::uint32_t levels,
                                  std::span<const std::uint8_t> pixels) {
    return impl_->CreateTexture(width, height, levels, pixels);
}

PipelineId Renderer::CreatePipeline(std::span<const std::uint32_t> vertex,
                                    std::span<const std::uint32_t> fragment) {
    return impl_->CreatePipeline(vertex, fragment);
}

PipelineId Renderer::SpritePipeline() const { return impl_->sprite; }

bool Renderer::Frame(std::span<const Marker> markers, const DrawList& draws) {
    return impl_->DrawFrame(markers, draws);
}

}  // namespace gfx
