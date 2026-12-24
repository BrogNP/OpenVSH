#include "gfx/renderer.h"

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
    bool stale = true;

    explicit Impl(platform::Window& w) : window(w) {}

    ~Impl() {
        if (device) {
            vkDeviceWaitIdle(device);
            DestroyImages();
            if (swapchain) vkDestroySwapchainKHR(device, swapchain, nullptr);
            for (const Frame& frame : frames) {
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

        std::uint32_t count = 0;
        vkGetPhysicalDeviceSurfaceFormatsKHR(gpu, surface, &count, nullptr);
        std::vector<VkSurfaceFormatKHR> formats(count);
        vkGetPhysicalDeviceSurfaceFormatsKHR(gpu, surface, &count, formats.data());
        if (formats.empty()) throw std::runtime_error("the surface offers no formats");
        // The console blends in display space, so avoid an sRGB target.
        VkSurfaceFormatKHR format = formats.front();
        for (const VkSurfaceFormatKHR& candidate : formats) {
            if (candidate.format == VK_FORMAT_B8G8R8A8_UNORM ||
                candidate.format == VK_FORMAT_R8G8B8A8_UNORM) {
                format = candidate;
                break;
            }
        }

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

    // Clears need no pipeline or shaders, which do not exist yet.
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

    void Record(VkCommandBuffer commands, std::uint32_t image,
                std::span<const Marker> markers) const {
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
        vkCmdEndRendering(commands);
        Transition(commands, images[image], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                   VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
        Check(vkEndCommandBuffer(commands), "finishing a command buffer");
    }

    bool DrawFrame(std::span<const Marker> markers) {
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
        Record(frame.commands, image, markers);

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
}
Renderer::~Renderer() = default;
bool Renderer::Frame(std::span<const Marker> markers) { return impl_->DrawFrame(markers); }

}  // namespace gfx
