#include "vk_functions.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace fex::vk_detail
{
namespace
{

// The library stays loaded until the process ends: drivers do not survive being unloaded reliably.
PFN_vkGetInstanceProcAddr open_system_loader()
{
#ifdef _WIN32
    const HMODULE lib = LoadLibraryA("vulkan-1.dll");
    return lib ? reinterpret_cast<PFN_vkGetInstanceProcAddr>(
                     reinterpret_cast<void*>(GetProcAddress(lib, "vkGetInstanceProcAddr")))
               : nullptr;
#else
#ifdef __APPLE__
    const char* const names[] = {"libvulkan.dylib", "libvulkan.1.dylib", "libMoltenVK.dylib"};
#else
    const char* const names[] = {"libvulkan.so.1", "libvulkan.so"};
#endif
    for (const char* name : names)
    {
        if (void* lib = dlopen(name, RTLD_NOW | RTLD_LOCAL))
        {
            return reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(lib, "vkGetInstanceProcAddr"));
        }
    }
    return nullptr;
#endif
}

bool missing(const char* name, std::string* err)
{
    if (err)
    {
        *err = std::string("Vulkan function ") + name + " not found (FeX needs Vulkan 1.3)";
    }
    return false;
}

} // namespace

#define FEX_VK_LOAD(name)                                                                                              \
    name = reinterpret_cast<PFN_vk##name>(FEX_VK_GET("vk" #name));                                                     \
    if (!name)                                                                                                         \
    {                                                                                                                  \
        return missing("vk" #name, err);                                                                               \
    }

bool VulkanFunctions::load_global(PFN_vkGetInstanceProcAddr get_proc, std::string* err)
{
    GetInstanceProcAddr = get_proc ? get_proc : open_system_loader();
    if (!GetInstanceProcAddr)
    {
        if (err)
        {
            *err = "Vulkan is not installed (loader library not found)";
        }
        return false;
    }
#define FEX_VK_GET(name) GetInstanceProcAddr(VK_NULL_HANDLE, name)
    FEX_VK_GLOBAL_FUNCTIONS(FEX_VK_LOAD)
#undef FEX_VK_GET
    return true;
}

bool VulkanFunctions::load_instance(VkInstance instance, std::string* err)
{
#define FEX_VK_GET(name) GetInstanceProcAddr(instance, name)
    FEX_VK_INSTANCE_FUNCTIONS(FEX_VK_LOAD)
#undef FEX_VK_GET
    return true;
}

bool VulkanFunctions::load_device(VkDevice device, std::string* err)
{
#define FEX_VK_GET(name) GetDeviceProcAddr(device, name)
    FEX_VK_DEVICE_FUNCTIONS(FEX_VK_LOAD)
#undef FEX_VK_GET
    return true;
}

} // namespace fex::vk_detail
