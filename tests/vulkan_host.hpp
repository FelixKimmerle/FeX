// A minimal host application for tests: owns a validated Vulkan device and submits frames, like a GUI would.
#pragma once

#include "vk_functions.hpp"
#include "vk_memory.hpp"
#include "vk_renderer.hpp"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

class VulkanHost
{
  public:
    static constexpr uint32_t kFramesInFlight = 2;

    bool init(std::string& err)
    {
        using fex::vk_detail::vk_init;
        if (!vk.load_global(nullptr, &err))
        {
            return false;
        }
        uint32_t layer_count = 0;
        vk.EnumerateInstanceLayerProperties(&layer_count, nullptr);
        std::vector<VkLayerProperties> layers(layer_count);
        vk.EnumerateInstanceLayerProperties(&layer_count, layers.data());
        const char* const layer = "VK_LAYER_KHRONOS_validation";
        const char* const extension = VK_EXT_DEBUG_UTILS_EXTENSION_NAME;
        bool validate = false;
        for (const auto& l : layers)
        {
            validate = validate || std::strcmp(l.layerName, layer) == 0;
        }

        auto app = vk_init<VkApplicationInfo>(VK_STRUCTURE_TYPE_APPLICATION_INFO);
        app.apiVersion = VK_API_VERSION_1_3;
        auto messenger_info =
            vk_init<VkDebugUtilsMessengerCreateInfoEXT>(VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT);
        messenger_info.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
        messenger_info.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT;
        messenger_info.pfnUserCallback = on_message;
        messenger_info.pUserData = &validation_errors;
        auto ici = vk_init<VkInstanceCreateInfo>(VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO);
        ici.pApplicationInfo = &app;
        if (validate)
        {
            ici.pNext = &messenger_info; // covers creation and destruction
            ici.enabledLayerCount = 1;
            ici.ppEnabledLayerNames = &layer;
            ici.enabledExtensionCount = 1;
            ici.ppEnabledExtensionNames = &extension;
        }
        if (vk.CreateInstance(&ici, nullptr, &instance) != VK_SUCCESS || !vk.load_instance(instance, &err))
        {
            return false;
        }
        if (validate)
        {
            const auto create = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
                vk.GetInstanceProcAddr(instance, "vkCreateDebugUtilsMessengerEXT"));
            create(instance, &messenger_info, nullptr, &messenger);
        }

        uint32_t count = 1;
        vk.EnumeratePhysicalDevices(instance, &count, &physical_device);
        if (count == 0)
        {
            err = "no Vulkan device";
            return false;
        }

        // Queue family 0 supports graphics on all desktop drivers.
        const float priority = 1.0f;
        auto qci = vk_init<VkDeviceQueueCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO);
        qci.queueCount = 1;
        qci.pQueuePriorities = &priority;
        auto features =
            vk_init<VkPhysicalDeviceVulkan13Features>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES);
        features.dynamicRendering = VK_TRUE;
        features.synchronization2 = VK_TRUE;
        auto dci = vk_init<VkDeviceCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO);
        dci.pNext = &features;
        dci.queueCreateInfoCount = 1;
        dci.pQueueCreateInfos = &qci;
        if (vk.CreateDevice(physical_device, &dci, nullptr, &device) != VK_SUCCESS || !vk.load_device(device, &err))
        {
            err = "device creation failed: " + err;
            return false;
        }
        vk.GetDeviceQueue(device, 0, 0, &queue);

        auto cpci = vk_init<VkCommandPoolCreateInfo>(VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO);
        cpci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        vk.CreateCommandPool(device, &cpci, nullptr, &command_pool);
        auto cbai = vk_init<VkCommandBufferAllocateInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO);
        cbai.commandPool = command_pool;
        cbai.commandBufferCount = kFramesInFlight;
        vk.AllocateCommandBuffers(device, &cbai, command_buffers);
        auto fci = vk_init<VkFenceCreateInfo>(VK_STRUCTURE_TYPE_FENCE_CREATE_INFO);
        fci.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        for (VkFence& fence : fences)
        {
            vk.CreateFence(device, &fci, nullptr, &fence);
        }
        return true;
    }

    ~VulkanHost()
    {
        if (device)
        {
            vk.DeviceWaitIdle(device);
            for (VkFence fence : fences)
            {
                vk.DestroyFence(device, fence, nullptr);
            }
            vk.DestroyCommandPool(device, command_pool, nullptr);
            vk.DestroyDevice(device, nullptr);
        }
        if (instance)
        {
            if (messenger)
            {
                const auto destroy = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
                    vk.GetInstanceProcAddr(instance, "vkDestroyDebugUtilsMessengerEXT"));
                destroy(instance, messenger, nullptr);
            }
            vk.DestroyInstance(instance, nullptr);
        }
    }

    fex::ExternalVulkanDevice handles() const
    {
        return {instance, physical_device, device, queue, 0, vk.GetInstanceProcAddr};
    }

    // One frame of a GUI application, without anything to draw but the equations.
    void frame(fex::VulkanRenderer& renderer)
    {
        const uint32_t i = frame_index++ % kFramesInFlight;
        vk.WaitForFences(device, 1, &fences[i], VK_TRUE, UINT64_MAX);
        vk.ResetFences(device, 1, &fences[i]);
        const VkCommandBuffer cmd = command_buffers[i];
        const auto begin =
            fex::vk_detail::vk_init<VkCommandBufferBeginInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO);
        vk.BeginCommandBuffer(cmd, &begin);
        renderer.record(cmd);
        vk.EndCommandBuffer(cmd);
        auto submit = fex::vk_detail::vk_init<VkSubmitInfo>(VK_STRUCTURE_TYPE_SUBMIT_INFO);
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &cmd;
        vk.QueueSubmit(queue, 1, &submit, fences[i]);
    }

    uint32_t validation_errors = 0;

  private:
    static VKAPI_ATTR VkBool32 VKAPI_CALL on_message(VkDebugUtilsMessageSeverityFlagBitsEXT,
                                                     VkDebugUtilsMessageTypeFlagsEXT,
                                                     const VkDebugUtilsMessengerCallbackDataEXT* data, void* counter)
    {
        std::fprintf(stderr, "[validation] %s\n", data->pMessage);
        ++*static_cast<uint32_t*>(counter);
        return VK_FALSE;
    }

    fex::vk_detail::VulkanFunctions vk;
    VkInstance instance = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT messenger = VK_NULL_HANDLE;
    VkPhysicalDevice physical_device = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkQueue queue = VK_NULL_HANDLE;
    VkCommandPool command_pool = VK_NULL_HANDLE;
    VkCommandBuffer command_buffers[kFramesInFlight]{};
    VkFence fences[kFramesInFlight]{};
    uint32_t frame_index = 0;
};
