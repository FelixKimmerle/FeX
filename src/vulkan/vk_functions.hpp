// Vulkan entry points loaded at run time: no link dependency on the Vulkan loader, and no clash with
// a host application that defines the global vk* names itself (volk).
#pragma once

#include <vulkan/vulkan.h>

#include <string>

namespace fex::vk_detail
{

// clang-format off
#define FEX_VK_GLOBAL_FUNCTIONS(X) \
    X(CreateInstance) \
    X(EnumerateInstanceExtensionProperties) \
    X(EnumerateInstanceLayerProperties)

#define FEX_VK_INSTANCE_FUNCTIONS(X) \
    X(CreateDevice) \
    X(DestroyInstance) \
    X(EnumeratePhysicalDevices) \
    X(GetDeviceProcAddr) \
    X(GetPhysicalDeviceFeatures2) \
    X(GetPhysicalDeviceMemoryProperties) \
    X(GetPhysicalDeviceProperties) \
    X(GetPhysicalDeviceQueueFamilyProperties)

#define FEX_VK_DEVICE_FUNCTIONS(X) \
    X(AllocateCommandBuffers) \
    X(AllocateDescriptorSets) \
    X(AllocateMemory) \
    X(BeginCommandBuffer) \
    X(BindBufferMemory) \
    X(BindImageMemory) \
    X(CmdBeginRendering) \
    X(CmdBindDescriptorSets) \
    X(CmdBindPipeline) \
    X(CmdCopyBufferToImage) \
    X(CmdCopyImageToBuffer) \
    X(CmdDraw) \
    X(CmdEndRendering) \
    X(CmdPipelineBarrier2) \
    X(CmdPushConstants) \
    X(CmdSetScissor) \
    X(CmdSetViewport) \
    X(CreateBuffer) \
    X(CreateCommandPool) \
    X(CreateDescriptorPool) \
    X(CreateDescriptorSetLayout) \
    X(CreateFence) \
    X(CreateGraphicsPipelines) \
    X(CreateImage) \
    X(CreateImageView) \
    X(CreatePipelineLayout) \
    X(CreateSampler) \
    X(CreateShaderModule) \
    X(DestroyBuffer) \
    X(DestroyCommandPool) \
    X(DestroyDescriptorPool) \
    X(DestroyDescriptorSetLayout) \
    X(DestroyDevice) \
    X(DestroyFence) \
    X(DestroyImage) \
    X(DestroyImageView) \
    X(DestroyPipeline) \
    X(DestroyPipelineLayout) \
    X(DestroySampler) \
    X(DestroyShaderModule) \
    X(DeviceWaitIdle) \
    X(EndCommandBuffer) \
    X(FreeMemory) \
    X(GetBufferMemoryRequirements) \
    X(GetDeviceQueue) \
    X(GetImageMemoryRequirements) \
    X(MapMemory) \
    X(QueueSubmit) \
    X(ResetCommandBuffer) \
    X(ResetFences) \
    X(UnmapMemory) \
    X(UpdateDescriptorSets) \
    X(WaitForFences)
// clang-format on

// One table per renderer, so renderers on different devices do not interfere. vkCreateImage(...) is
// vk.CreateImage(...). The load_* functions return false and name the function that is missing.
struct VulkanFunctions
{
#define FEX_VK_DECLARE(name) PFN_vk##name name = nullptr;
    FEX_VK_GLOBAL_FUNCTIONS(FEX_VK_DECLARE)
    FEX_VK_INSTANCE_FUNCTIONS(FEX_VK_DECLARE)
    FEX_VK_DEVICE_FUNCTIONS(FEX_VK_DECLARE)
#undef FEX_VK_DECLARE
    PFN_vkGetInstanceProcAddr GetInstanceProcAddr = nullptr;

    // `get_proc` may be null: then the system's Vulkan loader is opened.
    bool load_global(PFN_vkGetInstanceProcAddr get_proc, std::string* err);
    bool load_instance(VkInstance instance, std::string* err);
    bool load_device(VkDevice device, std::string* err);
};

} // namespace fex::vk_detail
