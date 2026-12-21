// SDL3 window with a Vulkan 1.3 swapchain and the Dear ImGui backends. Nothing in here is specific to FeX.
#pragma once

#include <volk.h>

#include <SDL3/SDL.h>

#include <cstdint>
#include <string>
#include <vector>

struct ScreenPixels
{
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<uint8_t> rgba;
};

class VulkanWindow
{
  public:
    static constexpr uint32_t kFramesInFlight = 2;

    struct Config
    {
        const char* title = "";
        int width = 1280;
        int height = 800;
        bool offscreen = false; // no window on the screen, for screenshots without a display
        bool validate = false;  // use the Vulkan validation layer if it is installed
    };

    bool init(const Config& cfg, std::string& err); // needs an ImGui context
    void shutdown_imgui_backends();                 // waits for the GPU
    void shutdown();

    // begin_frame() waits for a free frame and returns the command buffer to record into, or null if there is
    // nothing to draw to (minimized). begin_rendering() starts the render pass for the ImGui draw data.
    VkCommandBuffer begin_frame();
    void begin_rendering();
    void end_frame();

    ScreenPixels read_last_frame(); // offscreen only

    SDL_Window* sdl_window() const
    {
        return window_;
    }
    VkInstance instance() const
    {
        return instance_;
    }
    VkPhysicalDevice physical_device() const
    {
        return physical_device_;
    }
    VkDevice device() const
    {
        return device_;
    }
    VkQueue queue() const
    {
        return queue_;
    }
    uint32_t queue_family() const
    {
        return queue_family_;
    }
    const std::string& device_name() const
    {
        return device_name_;
    }
    uint32_t validation_errors() const
    {
        return validation_errors_;
    }

  private:
    struct Frame
    {
        VkCommandPool pool = VK_NULL_HANDLE;
        VkCommandBuffer cmd = VK_NULL_HANDLE;
        VkFence done = VK_NULL_HANDLE;
        VkSemaphore image_acquired = VK_NULL_HANDLE;
    };

    struct Target
    {
        VkImage image = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
        VkSemaphore rendered = VK_NULL_HANDLE;
    };

    bool create_instance(bool validate, std::string& err);
    bool create_device(std::string& err);
    bool create_swapchain();
    void destroy_swapchain();
    bool create_offscreen_image();
    bool add_target(VkImage image);
    bool init_imgui_backends(std::string& err);
    uint32_t find_memory(uint32_t type_bits, VkMemoryPropertyFlags flags) const;
    void transition(VkImageLayout from, VkImageLayout to, VkAccessFlags2 src_access, VkAccessFlags2 dst_access) const;

    SDL_Window* window_ = nullptr;
    bool offscreen_ = false;
    bool imgui_ready_ = false;
    VkInstance instance_ = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT messenger_ = VK_NULL_HANDLE;
    VkSurfaceKHR surface_ = VK_NULL_HANDLE;
    VkPhysicalDevice physical_device_ = VK_NULL_HANDLE;
    VkDevice device_ = VK_NULL_HANDLE;
    VkQueue queue_ = VK_NULL_HANDLE;
    uint32_t queue_family_ = 0;
    std::string device_name_;
    uint32_t validation_errors_ = 0;

    VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
    VkDeviceMemory offscreen_memory_ = VK_NULL_HANDLE;
    VkFormat format_ = VK_FORMAT_UNDEFINED;
    VkExtent2D extent_{};
    std::vector<Target> targets_;
    uint32_t target_index_ = 0;
    bool swapchain_outdated_ = false;

    Frame frames_[kFramesInFlight];
    uint32_t frame_index_ = 0;
};
