#define VOLK_IMPLEMENTATION
#include "vulkan_window.hpp"

#include <SDL3/SDL_vulkan.h>

#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_vulkan.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace
{

constexpr const char* kValidationLayer = "VK_LAYER_KHRONOS_validation";

template <typename T> T vk_struct(VkStructureType type)
{
    T out{};
    out.sType = type;
    return out;
}

VKAPI_ATTR VkBool32 VKAPI_CALL on_validation_message(VkDebugUtilsMessageSeverityFlagBitsEXT,
                                                     VkDebugUtilsMessageTypeFlagsEXT,
                                                     const VkDebugUtilsMessengerCallbackDataEXT* data, void* counter)
{
    std::fprintf(stderr, "[validation] %s\n", data->pMessage);
    ++*static_cast<uint32_t*>(counter);
    return VK_FALSE;
}

bool has_validation_layer()
{
    uint32_t count = 0;
    vkEnumerateInstanceLayerProperties(&count, nullptr);
    std::vector<VkLayerProperties> layers(count);
    vkEnumerateInstanceLayerProperties(&count, layers.data());
    return std::any_of(layers.begin(), layers.end(),
                       [](const VkLayerProperties& l)
                       {
                           return std::strcmp(l.layerName, kValidationLayer) == 0;
                       });
}

} // namespace

bool VulkanWindow::init(const Config& cfg, std::string& err)
{
    offscreen_ = cfg.offscreen;
    if (offscreen_)
    {
        SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
    }
    if (!SDL_Init(SDL_INIT_VIDEO))
    {
        err = std::string("SDL: ") + SDL_GetError();
        return false;
    }
    const SDL_WindowFlags flags =
        offscreen_ ? SDL_WINDOW_HIDDEN : SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    window_ = SDL_CreateWindow(cfg.title, cfg.width, cfg.height, flags);
    if (!window_)
    {
        err = std::string("SDL: ") + SDL_GetError();
        return false;
    }
    if (volkInitialize() != VK_SUCCESS)
    {
        err = "no Vulkan loader found";
        return false;
    }
    if (!create_instance(cfg.validate, err))
    {
        return false;
    }
    if (!offscreen_ && !SDL_Vulkan_CreateSurface(window_, instance_, nullptr, &surface_))
    {
        err = std::string("SDL: ") + SDL_GetError();
        return false;
    }
    if (!create_device(err))
    {
        return false;
    }
    if (offscreen_ ? !create_offscreen_image() : !create_swapchain())
    {
        err = "no images to render to";
        return false;
    }
    return init_imgui_backends(err);
}

bool VulkanWindow::create_instance(bool validate, std::string& err)
{
    std::vector<const char*> extensions;
    if (!offscreen_)
    {
        uint32_t count = 0;
        const char* const* required = SDL_Vulkan_GetInstanceExtensions(&count);
        extensions.assign(required, required + count);
    }

    auto app = vk_struct<VkApplicationInfo>(VK_STRUCTURE_TYPE_APPLICATION_INFO);
    app.apiVersion = VK_API_VERSION_1_3;
    auto messenger =
        vk_struct<VkDebugUtilsMessengerCreateInfoEXT>(VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT);
    messenger.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
    messenger.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT;
    messenger.pfnUserCallback = on_validation_message;
    messenger.pUserData = &validation_errors_;
    auto info = vk_struct<VkInstanceCreateInfo>(VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO);
    info.pApplicationInfo = &app;
    validate = validate && has_validation_layer();
    if (validate)
    {
        extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
        info.pNext = &messenger; // covers creation and destruction of the instance
        info.enabledLayerCount = 1;
        info.ppEnabledLayerNames = &kValidationLayer;
    }
    info.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
    info.ppEnabledExtensionNames = extensions.data();
    if (vkCreateInstance(&info, nullptr, &instance_) != VK_SUCCESS)
    {
        err = "cannot create a Vulkan instance";
        return false;
    }
    volkLoadInstance(instance_);
    if (validate)
    {
        vkCreateDebugUtilsMessengerEXT(instance_, &messenger, nullptr, &messenger_);
    }
    return true;
}

bool VulkanWindow::create_device(std::string& err)
{
    uint32_t count = 0;
    vkEnumeratePhysicalDevices(instance_, &count, nullptr);
    std::vector<VkPhysicalDevice> devices(count);
    vkEnumeratePhysicalDevices(instance_, &count, devices.data());

    // The first Vulkan 1.3 device that can draw to the window, preferably a dedicated GPU.
    for (const VkPhysicalDevice candidate : devices)
    {
        VkPhysicalDeviceProperties props;
        vkGetPhysicalDeviceProperties(candidate, &props);
        const bool discrete = props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU;
        if (props.apiVersion < VK_API_VERSION_1_3 || (physical_device_ && !discrete))
        {
            continue;
        }
        uint32_t family_count = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(candidate, &family_count, nullptr);
        std::vector<VkQueueFamilyProperties> families(family_count);
        vkGetPhysicalDeviceQueueFamilyProperties(candidate, &family_count, families.data());
        for (uint32_t i = 0; i < family_count; ++i)
        {
            VkBool32 can_present = offscreen_ ? VK_TRUE : VK_FALSE;
            if (!offscreen_)
            {
                vkGetPhysicalDeviceSurfaceSupportKHR(candidate, i, surface_, &can_present);
            }
            if ((families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && can_present)
            {
                physical_device_ = candidate;
                queue_family_ = i;
                device_name_ = props.deviceName;
                break;
            }
        }
        if (physical_device_ == candidate && discrete)
        {
            break;
        }
    }
    if (!physical_device_)
    {
        err = "no Vulkan 1.3 device found";
        return false;
    }

    const float priority = 1.0f;
    auto queue_info = vk_struct<VkDeviceQueueCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO);
    queue_info.queueFamilyIndex = queue_family_;
    queue_info.queueCount = 1;
    queue_info.pQueuePriorities = &priority;
    // FeX needs these two features. Every Vulkan 1.3 device has them, but they must be enabled.
    auto features = vk_struct<VkPhysicalDeviceVulkan13Features>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES);
    features.dynamicRendering = VK_TRUE;
    features.synchronization2 = VK_TRUE;
    const char* const swapchain_extension = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
    auto info = vk_struct<VkDeviceCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO);
    info.pNext = &features;
    info.queueCreateInfoCount = 1;
    info.pQueueCreateInfos = &queue_info;
    info.enabledExtensionCount = offscreen_ ? 0 : 1;
    info.ppEnabledExtensionNames = &swapchain_extension;
    if (vkCreateDevice(physical_device_, &info, nullptr, &device_) != VK_SUCCESS)
    {
        err = "cannot create a Vulkan device";
        return false;
    }
    volkLoadDevice(device_);
    vkGetDeviceQueue(device_, queue_family_, 0, &queue_);

    for (Frame& frame : frames_)
    {
        auto pool_info = vk_struct<VkCommandPoolCreateInfo>(VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO);
        pool_info.queueFamilyIndex = queue_family_;
        vkCreateCommandPool(device_, &pool_info, nullptr, &frame.pool);
        auto cmd_info = vk_struct<VkCommandBufferAllocateInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO);
        cmd_info.commandPool = frame.pool;
        cmd_info.commandBufferCount = 1;
        vkAllocateCommandBuffers(device_, &cmd_info, &frame.cmd);
        auto fence_info = vk_struct<VkFenceCreateInfo>(VK_STRUCTURE_TYPE_FENCE_CREATE_INFO);
        fence_info.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        vkCreateFence(device_, &fence_info, nullptr, &frame.done);
        const auto semaphore_info = vk_struct<VkSemaphoreCreateInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO);
        vkCreateSemaphore(device_, &semaphore_info, nullptr, &frame.image_acquired);
    }
    return true;
}

bool VulkanWindow::add_target(VkImage image)
{
    Target target;
    target.image = image;
    auto view = vk_struct<VkImageViewCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO);
    view.image = image;
    view.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view.format = format_;
    view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    const auto semaphore = vk_struct<VkSemaphoreCreateInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO);
    const bool ok = vkCreateImageView(device_, &view, nullptr, &target.view) == VK_SUCCESS &&
                    vkCreateSemaphore(device_, &semaphore, nullptr, &target.rendered) == VK_SUCCESS;
    targets_.push_back(target);
    return ok;
}

bool VulkanWindow::create_swapchain()
{
    VkSurfaceCapabilitiesKHR caps;
    if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical_device_, surface_, &caps) != VK_SUCCESS)
    {
        return false;
    }
    extent_ = caps.currentExtent;
    if (extent_.width == UINT32_MAX) // Wayland: the swapchain decides
    {
        int w = 0;
        int h = 0;
        SDL_GetWindowSizeInPixels(window_, &w, &h);
        extent_.width = std::clamp(static_cast<uint32_t>(w), caps.minImageExtent.width, caps.maxImageExtent.width);
        extent_.height = std::clamp(static_cast<uint32_t>(h), caps.minImageExtent.height, caps.maxImageExtent.height);
    }
    if (extent_.width == 0 || extent_.height == 0)
    {
        return false;
    }

    uint32_t count = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(physical_device_, surface_, &count, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(count);
    vkGetPhysicalDeviceSurfaceFormatsKHR(physical_device_, surface_, &count, formats.data());
    if (formats.empty())
    {
        return false;
    }
    // Dear ImGui's colors are meant for a format without sRGB conversion.
    const auto unorm =
        std::find_if(formats.begin(), formats.end(),
                     [](const VkSurfaceFormatKHR& f)
                     {
                         return f.format == VK_FORMAT_B8G8R8A8_UNORM || f.format == VK_FORMAT_R8G8B8A8_UNORM;
                     });
    const VkSurfaceFormatKHR format = unorm != formats.end() ? *unorm : formats.front();
    format_ = format.format;

    const VkSwapchainKHR old = swapchain_;
    auto info = vk_struct<VkSwapchainCreateInfoKHR>(VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR);
    info.surface = surface_;
    info.minImageCount = std::max(caps.minImageCount, 3u);
    if (caps.maxImageCount != 0)
    {
        info.minImageCount = std::min(info.minImageCount, caps.maxImageCount);
    }
    info.imageFormat = format.format;
    info.imageColorSpace = format.colorSpace;
    info.imageExtent = extent_;
    info.imageArrayLayers = 1;
    info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    info.preTransform = caps.currentTransform;
    info.compositeAlpha = (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR)
                              ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR
                              : VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
    info.presentMode = VK_PRESENT_MODE_FIFO_KHR; // vsync, always supported
    info.clipped = VK_TRUE;
    info.oldSwapchain = old;
    VkSwapchainKHR created = VK_NULL_HANDLE;
    const VkResult result = vkCreateSwapchainKHR(device_, &info, nullptr, &created);
    destroy_swapchain(); // the old one
    swapchain_ = created;
    if (result != VK_SUCCESS)
    {
        return false;
    }

    vkGetSwapchainImagesKHR(device_, swapchain_, &count, nullptr);
    std::vector<VkImage> images(count);
    vkGetSwapchainImagesKHR(device_, swapchain_, &count, images.data());
    swapchain_outdated_ = false;
    return std::all_of(images.begin(), images.end(),
                       [&](VkImage image)
                       {
                           return add_target(image);
                       });
}

void VulkanWindow::destroy_swapchain()
{
    for (const Target& target : targets_)
    {
        vkDestroyImageView(device_, target.view, nullptr);
        vkDestroySemaphore(device_, target.rendered, nullptr);
        if (offscreen_)
        {
            vkDestroyImage(device_, target.image, nullptr);
        }
    }
    targets_.clear();
    if (swapchain_)
    {
        vkDestroySwapchainKHR(device_, swapchain_, nullptr);
        swapchain_ = VK_NULL_HANDLE;
    }
}

uint32_t VulkanWindow::find_memory(uint32_t type_bits, VkMemoryPropertyFlags flags) const
{
    VkPhysicalDeviceMemoryProperties props;
    vkGetPhysicalDeviceMemoryProperties(physical_device_, &props);
    for (uint32_t i = 0; i < props.memoryTypeCount; ++i)
    {
        if ((type_bits & (1u << i)) && (props.memoryTypes[i].propertyFlags & flags) == flags)
        {
            return i;
        }
    }
    return 0;
}

bool VulkanWindow::create_offscreen_image()
{
    int w = 0;
    int h = 0;
    SDL_GetWindowSizeInPixels(window_, &w, &h);
    extent_ = {static_cast<uint32_t>(w), static_cast<uint32_t>(h)};
    format_ = VK_FORMAT_R8G8B8A8_UNORM;

    auto info = vk_struct<VkImageCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO);
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = format_;
    info.extent = {extent_.width, extent_.height, 1};
    info.mipLevels = 1;
    info.arrayLayers = 1;
    info.samples = VK_SAMPLE_COUNT_1_BIT;
    info.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    VkImage image = VK_NULL_HANDLE;
    if (vkCreateImage(device_, &info, nullptr, &image) != VK_SUCCESS)
    {
        return false;
    }
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(device_, image, &req);
    auto alloc = vk_struct<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
    alloc.allocationSize = req.size;
    alloc.memoryTypeIndex = find_memory(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    return vkAllocateMemory(device_, &alloc, nullptr, &offscreen_memory_) == VK_SUCCESS &&
           vkBindImageMemory(device_, image, offscreen_memory_, 0) == VK_SUCCESS && add_target(image);
}

bool VulkanWindow::init_imgui_backends(std::string& err)
{
    ImGui_ImplVulkan_InitInfo info{};
    info.ApiVersion = VK_API_VERSION_1_3;
    info.Instance = instance_;
    info.PhysicalDevice = physical_device_;
    info.Device = device_;
    info.QueueFamily = queue_family_;
    info.Queue = queue_;
    info.DescriptorPoolSize = 1024; // one per texture on the screen: fonts and equations
    info.MinImageCount = 2;
    info.ImageCount = std::max(2u, static_cast<uint32_t>(targets_.size()));
    info.UseDynamicRendering = true;
    info.PipelineInfoMain.PipelineRenderingCreateInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    info.PipelineInfoMain.PipelineRenderingCreateInfo.colorAttachmentCount = 1;
    info.PipelineInfoMain.PipelineRenderingCreateInfo.pColorAttachmentFormats = &format_;
    if (!ImGui_ImplSDL3_InitForVulkan(window_) || !ImGui_ImplVulkan_Init(&info))
    {
        err = "cannot initialize Dear ImGui";
        return false;
    }
    imgui_ready_ = true;
    return true;
}

void VulkanWindow::shutdown_imgui_backends()
{
    if (device_)
    {
        vkDeviceWaitIdle(device_);
    }
    if (imgui_ready_)
    {
        ImGui_ImplVulkan_Shutdown();
        ImGui_ImplSDL3_Shutdown();
        imgui_ready_ = false;
    }
}

void VulkanWindow::shutdown()
{
    shutdown_imgui_backends();
    if (device_)
    {
        for (const Frame& frame : frames_)
        {
            vkDestroyCommandPool(device_, frame.pool, nullptr);
            vkDestroyFence(device_, frame.done, nullptr);
            vkDestroySemaphore(device_, frame.image_acquired, nullptr);
        }
        destroy_swapchain();
        vkFreeMemory(device_, offscreen_memory_, nullptr);
        vkDestroyDevice(device_, nullptr);
        device_ = VK_NULL_HANDLE;
    }
    if (instance_)
    {
        if (surface_)
        {
            SDL_Vulkan_DestroySurface(instance_, surface_, nullptr);
        }
        if (messenger_)
        {
            vkDestroyDebugUtilsMessengerEXT(instance_, messenger_, nullptr);
        }
        vkDestroyInstance(instance_, nullptr);
        instance_ = VK_NULL_HANDLE;
    }
    SDL_DestroyWindow(window_);
    window_ = nullptr;
    SDL_Quit();
}

void VulkanWindow::transition(VkImageLayout from, VkImageLayout to, VkAccessFlags2 src_access,
                              VkAccessFlags2 dst_access) const
{
    auto barrier = vk_struct<VkImageMemoryBarrier2>(VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2);
    barrier.srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    barrier.srcAccessMask = src_access;
    barrier.dstStageMask = dst_access == VK_ACCESS_2_TRANSFER_READ_BIT
                               ? VK_PIPELINE_STAGE_2_TRANSFER_BIT
                               : VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    barrier.dstAccessMask = dst_access;
    barrier.oldLayout = from;
    barrier.newLayout = to;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = targets_[target_index_].image;
    barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    auto dependency = vk_struct<VkDependencyInfo>(VK_STRUCTURE_TYPE_DEPENDENCY_INFO);
    dependency.imageMemoryBarrierCount = 1;
    dependency.pImageMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(frames_[frame_index_].cmd, &dependency);
}

VkCommandBuffer VulkanWindow::begin_frame()
{
    const Frame& frame = frames_[frame_index_];
    vkWaitForFences(device_, 1, &frame.done, VK_TRUE, UINT64_MAX);

    if (!offscreen_)
    {
        int w = 0;
        int h = 0;
        SDL_GetWindowSizeInPixels(window_, &w, &h);
        if (static_cast<uint32_t>(w) != extent_.width || static_cast<uint32_t>(h) != extent_.height ||
            swapchain_outdated_)
        {
            vkDeviceWaitIdle(device_);
            if (w == 0 || h == 0 || !create_swapchain())
            {
                swapchain_outdated_ = true;
                return VK_NULL_HANDLE;
            }
        }
        const VkResult result = vkAcquireNextImageKHR(device_, swapchain_, UINT64_MAX, frame.image_acquired,
                                                      VK_NULL_HANDLE, &target_index_);
        swapchain_outdated_ = result != VK_SUCCESS;
        if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR)
        {
            return VK_NULL_HANDLE;
        }
    }

    vkResetFences(device_, 1, &frame.done);
    vkResetCommandPool(device_, frame.pool, 0);
    auto begin = vk_struct<VkCommandBufferBeginInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO);
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(frame.cmd, &begin);
    return frame.cmd;
}

void VulkanWindow::begin_rendering()
{
    transition(VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
               VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    auto color = vk_struct<VkRenderingAttachmentInfo>(VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO);
    color.imageView = targets_[target_index_].view;
    color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    color.clearValue.color = {{0.0f, 0.0f, 0.0f, 1.0f}};
    auto info = vk_struct<VkRenderingInfo>(VK_STRUCTURE_TYPE_RENDERING_INFO);
    info.renderArea.extent = extent_;
    info.layerCount = 1;
    info.colorAttachmentCount = 1;
    info.pColorAttachments = &color;
    vkCmdBeginRendering(frames_[frame_index_].cmd, &info);
}

void VulkanWindow::end_frame()
{
    const Frame& frame = frames_[frame_index_];
    const Target& target = targets_[target_index_];
    vkCmdEndRendering(frame.cmd);
    transition(VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
               offscreen_ ? VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL : VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
               VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, offscreen_ ? VK_ACCESS_2_TRANSFER_READ_BIT : VK_ACCESS_2_NONE);
    vkEndCommandBuffer(frame.cmd);

    const VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    auto submit = vk_struct<VkSubmitInfo>(VK_STRUCTURE_TYPE_SUBMIT_INFO);
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &frame.cmd;
    if (!offscreen_)
    {
        submit.waitSemaphoreCount = 1;
        submit.pWaitSemaphores = &frame.image_acquired;
        submit.pWaitDstStageMask = &wait_stage;
        submit.signalSemaphoreCount = 1;
        submit.pSignalSemaphores = &target.rendered;
    }
    vkQueueSubmit(queue_, 1, &submit, frame.done);

    if (!offscreen_)
    {
        auto present = vk_struct<VkPresentInfoKHR>(VK_STRUCTURE_TYPE_PRESENT_INFO_KHR);
        present.waitSemaphoreCount = 1;
        present.pWaitSemaphores = &target.rendered;
        present.swapchainCount = 1;
        present.pSwapchains = &swapchain_;
        present.pImageIndices = &target_index_;
        swapchain_outdated_ = vkQueuePresentKHR(queue_, &present) != VK_SUCCESS || swapchain_outdated_;
    }
    frame_index_ = (frame_index_ + 1) % kFramesInFlight;
}

ScreenPixels VulkanWindow::read_last_frame()
{
    ScreenPixels out;
    vkDeviceWaitIdle(device_);
    const VkDeviceSize size = VkDeviceSize{extent_.width} * extent_.height * 4;
    auto info = vk_struct<VkBufferCreateInfo>(VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO);
    info.size = size;
    info.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    VkBuffer buffer = VK_NULL_HANDLE;
    vkCreateBuffer(device_, &info, nullptr, &buffer);
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(device_, buffer, &req);
    auto alloc = vk_struct<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
    alloc.allocationSize = req.size;
    alloc.memoryTypeIndex =
        find_memory(req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VkDeviceMemory memory = VK_NULL_HANDLE;
    void* mapped = nullptr;
    if (vkAllocateMemory(device_, &alloc, nullptr, &memory) == VK_SUCCESS &&
        vkBindBufferMemory(device_, buffer, memory, 0) == VK_SUCCESS &&
        vkMapMemory(device_, memory, 0, VK_WHOLE_SIZE, 0, &mapped) == VK_SUCCESS)
    {
        const Frame& frame = frames_[frame_index_];
        vkResetCommandPool(device_, frame.pool, 0);
        const auto begin = vk_struct<VkCommandBufferBeginInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO);
        vkBeginCommandBuffer(frame.cmd, &begin);
        VkBufferImageCopy region{};
        region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        region.imageExtent = {extent_.width, extent_.height, 1};
        vkCmdCopyImageToBuffer(frame.cmd, targets_[target_index_].image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer,
                               1, &region);
        vkEndCommandBuffer(frame.cmd);
        auto submit = vk_struct<VkSubmitInfo>(VK_STRUCTURE_TYPE_SUBMIT_INFO);
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &frame.cmd;
        vkQueueSubmit(queue_, 1, &submit, VK_NULL_HANDLE);
        vkQueueWaitIdle(queue_);
        const auto* bytes = static_cast<const uint8_t*>(mapped);
        out = {extent_.width, extent_.height, std::vector<uint8_t>(bytes, bytes + size)};
    }
    vkDestroyBuffer(device_, buffer, nullptr);
    vkFreeMemory(device_, memory, nullptr);
    return out;
}
