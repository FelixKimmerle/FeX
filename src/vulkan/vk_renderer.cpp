#include "vk_renderer.hpp"

#include "vk_atlas.hpp"
#include "vk_functions.hpp"
#include "vk_memory.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fex
{
namespace
{

// clang-format off
const uint32_t kGlyphVertSpv[] =
{
#include "shaders/glyph.vert.spv.inc"
};
const uint32_t kGlyphFragSpv[] =
{
#include "shaders/glyph.frag.spv.inc"
};
const uint32_t kRuleVertSpv[] =
{
#include "shaders/rule.vert.spv.inc"
};
const uint32_t kRuleFragSpv[] =
{
#include "shaders/rule.frag.spv.inc"
};
// clang-format on

struct GlyphGpuInstance
{
    float pos_x = 0.0f, pos_y = 0.0f;
    float size_x = 0.0f, size_y = 0.0f;
    float u0 = 0.0f, v0 = 0.0f;
    float u1 = 0.0f, v1 = 0.0f;
};
static_assert(sizeof(GlyphGpuInstance) == 32, "GlyphGpuInstance std430 size mismatch");

struct RuleGpuInstance
{
    float pos_x = 0.0f, pos_y = 0.0f;
    float size_x = 0.0f, size_y = 0.0f;
};
static_assert(sizeof(RuleGpuInstance) == 16, "RuleGpuInstance std430 size mismatch");

struct PushConstants
{
    std::array<float, 4> color{}; // premultiplied alpha
    float inv_w = 0.0f;
    float inv_h = 0.0f;
};

constexpr VkShaderStageFlags kPushStages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

std::array<float, 4> premultiplied(ColorRGBA c)
{
    const float a = static_cast<float>(c.a) / 255.0f;
    return {static_cast<float>(c.r) / 255.0f * a, static_cast<float>(c.g) / 255.0f * a,
            static_cast<float>(c.b) / 255.0f * a, a};
}

struct TextureRecord
{
    EquationTexture tex;
    vk_detail::MemoryAllocation mem{};
};

struct EquationDraw
{
    const DrawList* dl = nullptr;
    RenderOptions options{};
    EquationTexture target{};
};

struct QueuedEquation
{
    DrawList dl;
    RenderOptions options{};
    EquationTexture target{};
};

VKAPI_ATTR VkBool32 VKAPI_CALL debug_callback(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
                                              VkDebugUtilsMessageTypeFlagsEXT /*type*/,
                                              const VkDebugUtilsMessengerCallbackDataEXT* data, void* user_data)
{
    if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT)
    {
        if (data && data->pMessage)
        {
            std::fprintf(stderr, "[fex-vk-validation] %s\n", data->pMessage);
        }
        if (user_data)
        {
            auto* counter = static_cast<std::atomic<uint32_t>*>(user_data);
            counter->fetch_add(1u, std::memory_order_relaxed);
        }
    }
    return VK_FALSE;
}

VkShaderModule create_shader_module(const vk_detail::VulkanFunctions& vk, VkDevice device, const uint32_t* code,
                                    size_t byte_size)
{
    auto ci = vk_detail::vk_init<VkShaderModuleCreateInfo>(VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO);
    ci.codeSize = byte_size;
    ci.pCode = code;
    VkShaderModule mod = VK_NULL_HANDLE;
    if (vk.CreateShaderModule(device, &ci, nullptr, &mod) != VK_SUCCESS)
    {
        return VK_NULL_HANDLE;
    }
    return mod;
}

} // namespace

struct VulkanRenderer::Impl
{
    bool initialized = false;
    bool owns_device = false;
    std::atomic<uint32_t> validation_errors{0};

    vk_detail::VulkanFunctions vk;
    VkInstance instance = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT debug_messenger = VK_NULL_HANDLE;
    VkPhysicalDevice phys = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkQueue queue = VK_NULL_HANDLE;
    uint32_t queue_family = 0;
    std::string device_name;

    VkCommandPool cmd_pool = VK_NULL_HANDLE;
    VkCommandBuffer cmd_buf = VK_NULL_HANDLE;
    VkFence fence = VK_NULL_HANDLE;

    vk_detail::DeviceMemoryPool mem_pool;
    vk_detail::GlyphAtlas atlas;

    VkDescriptorSetLayout desc_layout = VK_NULL_HANDLE;
    VkDescriptorPool desc_pool = VK_NULL_HANDLE;
    VkDescriptorSet desc_set = VK_NULL_HANDLE;
    VkPipelineLayout pipe_layout = VK_NULL_HANDLE;
    VkPipeline glyph_pipeline = VK_NULL_HANDLE;
    VkPipeline rule_pipeline = VK_NULL_HANDLE;

    // Persistently mapped instance SSBOs, one region of kGlyphCap / kRuleCap entries per frame in flight.
    static constexpr uint32_t kGlyphCap = 16384;
    static constexpr uint32_t kRuleCap = 4096;
    VkBuffer glyph_ssbo = VK_NULL_HANDLE;
    vk_detail::MemoryAllocation glyph_ssbo_mem{};
    GlyphGpuInstance* glyph_ssbo_ptr = nullptr;
    VkBuffer rule_ssbo = VK_NULL_HANDLE;
    vk_detail::MemoryAllocation rule_ssbo_mem{};
    RuleGpuInstance* rule_ssbo_ptr = nullptr;

    uint32_t slot_count = 1;
    uint32_t slot = 0;
    bool atlas_was_cleared = false; // by the previous record_queued()
    uint32_t glyph_cursor = 0;      // relative to the slot's region
    uint32_t rule_cursor = 0;

    uint32_t max_texture_size = 4096;
    uint64_t next_tex_handle = 1;
    std::unordered_map<uint64_t, TextureRecord> textures;
    std::vector<QueuedEquation> queued;

    bool create_standalone_device(const VulkanConfig& cfg, std::string* err)
    {
        if (!vk.load_global(nullptr, err))
        {
            return false;
        }
        bool want_val = cfg.enable_validation;
        if (const char* env = std::getenv("FEX_VK_VALIDATION"))
        {
            if (std::strcmp(env, "1") == 0)
            {
                want_val = true;
            }
        }

        uint32_t layer_count = 0;
        vk.EnumerateInstanceLayerProperties(&layer_count, nullptr);
        std::vector<VkLayerProperties> avail_layers(layer_count);
        vk.EnumerateInstanceLayerProperties(&layer_count, avail_layers.data());
        const bool has_val_layer = std::any_of(avail_layers.begin(), avail_layers.end(),
                                               [](const VkLayerProperties& lp)
                                               {
                                                   return std::strcmp(lp.layerName, "VK_LAYER_KHRONOS_validation") == 0;
                                               });

        uint32_t ext_count = 0;
        vk.EnumerateInstanceExtensionProperties(nullptr, &ext_count, nullptr);
        std::vector<VkExtensionProperties> avail_exts(ext_count);
        vk.EnumerateInstanceExtensionProperties(nullptr, &ext_count, avail_exts.data());
        const bool has_debug_utils =
            std::any_of(avail_exts.begin(), avail_exts.end(),
                        [](const VkExtensionProperties& ep)
                        {
                            return std::strcmp(ep.extensionName, VK_EXT_DEBUG_UTILS_EXTENSION_NAME) == 0;
                        });

        std::vector<const char*> layers;
        std::vector<const char*> exts;
        const bool validation_enabled = want_val && has_val_layer && has_debug_utils;
        if (validation_enabled)
        {
            layers.push_back("VK_LAYER_KHRONOS_validation");
            exts.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
        }

        auto app = vk_detail::vk_init<VkApplicationInfo>(VK_STRUCTURE_TYPE_APPLICATION_INFO);
        app.pApplicationName = "FeX";
        app.applicationVersion = VK_MAKE_VERSION(0, 1, 0);
        app.pEngineName = "FeX";
        app.engineVersion = VK_MAKE_VERSION(0, 1, 0);
        app.apiVersion = VK_API_VERSION_1_3;

        auto dbg = vk_detail::vk_init<VkDebugUtilsMessengerCreateInfoEXT>(
            VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT);
        dbg.messageSeverity =
            VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT;
        dbg.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                          VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
        dbg.pfnUserCallback = debug_callback;
        dbg.pUserData = &validation_errors;

        auto ici = vk_detail::vk_init<VkInstanceCreateInfo>(VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO);
        ici.pApplicationInfo = &app;
        ici.enabledLayerCount = static_cast<uint32_t>(layers.size());
        ici.ppEnabledLayerNames = layers.data();
        ici.enabledExtensionCount = static_cast<uint32_t>(exts.size());
        ici.ppEnabledExtensionNames = exts.data();
        if (validation_enabled)
        {
            ici.pNext = &dbg;
        }

        if (vk.CreateInstance(&ici, nullptr, &instance) != VK_SUCCESS)
        {
            if (err)
            {
                *err = "vkCreateInstance failed";
            }
            return false;
        }
        if (!vk.load_instance(instance, err))
        {
            return false;
        }

        if (validation_enabled)
        {
            const auto fn = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
                vk.GetInstanceProcAddr(instance, "vkCreateDebugUtilsMessengerEXT"));
            if (fn)
            {
                fn(instance, &dbg, nullptr, &debug_messenger);
            }
        }

        uint32_t gpu_count = 0;
        vk.EnumeratePhysicalDevices(instance, &gpu_count, nullptr);
        if (gpu_count == 0)
        {
            if (err)
            {
                *err = "no Vulkan physical devices found";
            }
            return false;
        }
        std::vector<VkPhysicalDevice> gpus(gpu_count);
        vk.EnumeratePhysicalDevices(instance, &gpu_count, gpus.data());

        int best_score = -1;
        for (VkPhysicalDevice candidate : gpus)
        {
            VkPhysicalDeviceProperties props{};
            vk.GetPhysicalDeviceProperties(candidate, &props);
            if (props.apiVersion < VK_API_VERSION_1_3)
            {
                continue;
            }
            auto f13 = vk_detail::vk_init<VkPhysicalDeviceVulkan13Features>(
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES);
            auto f2 = vk_detail::vk_init<VkPhysicalDeviceFeatures2>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2);
            f2.pNext = &f13;
            vk.GetPhysicalDeviceFeatures2(candidate, &f2);
            if (!f13.dynamicRendering || !f13.synchronization2)
            {
                continue;
            }
            uint32_t qf_count = 0;
            vk.GetPhysicalDeviceQueueFamilyProperties(candidate, &qf_count, nullptr);
            std::vector<VkQueueFamilyProperties> qfs(qf_count);
            vk.GetPhysicalDeviceQueueFamilyProperties(candidate, &qf_count, qfs.data());
            int qf = -1;
            for (uint32_t i = 0; i < qf_count; ++i)
            {
                if ((qfs[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0)
                {
                    qf = static_cast<int>(i);
                    break;
                }
            }
            if (qf < 0)
            {
                continue;
            }

            int score = 10;
            switch (props.deviceType)
            {
            case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU:
                score = 50;
                break;
            case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU:
                score = 30;
                break;
            case VK_PHYSICAL_DEVICE_TYPE_CPU:
                score = cfg.prefer_cpu_device ? 100 : 15;
                break;
            default:
                break;
            }
            if (score > best_score)
            {
                best_score = score;
                phys = candidate;
                queue_family = static_cast<uint32_t>(qf);
                device_name = props.deviceName;
            }
        }

        if (phys == VK_NULL_HANDLE)
        {
            if (err)
            {
                *err = "no Vulkan 1.3 device supporting dynamicRendering + synchronization2 found";
            }
            return false;
        }

        float prio = 1.0f;
        auto qci = vk_detail::vk_init<VkDeviceQueueCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO);
        qci.queueFamilyIndex = queue_family;
        qci.queueCount = 1;
        qci.pQueuePriorities = &prio;

        auto f13 =
            vk_detail::vk_init<VkPhysicalDeviceVulkan13Features>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES);
        f13.dynamicRendering = VK_TRUE;
        f13.synchronization2 = VK_TRUE;

        auto dci = vk_detail::vk_init<VkDeviceCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO);
        dci.pNext = &f13;
        dci.queueCreateInfoCount = 1;
        dci.pQueueCreateInfos = &qci;

        if (vk.CreateDevice(phys, &dci, nullptr, &device) != VK_SUCCESS)
        {
            if (err)
            {
                *err = "vkCreateDevice failed";
            }
            return false;
        }
        owns_device = true;
        if (!vk.load_device(device, err))
        {
            return false;
        }
        vk.GetDeviceQueue(device, queue_family, 0, &queue);
        return true;
    }

    bool use_external_device(const ExternalVulkanDevice& ext, std::string* err)
    {
        // Set first: shutdown() must not destroy anything of the host if loading fails.
        owns_device = false;
        if (!vk.load_global(ext.get_instance_proc_addr, err) || !vk.load_instance(ext.instance, err))
        {
            return false;
        }
        VkPhysicalDeviceProperties props{};
        vk.GetPhysicalDeviceProperties(ext.physical_device, &props);
        if (props.apiVersion < VK_API_VERSION_1_3)
        {
            if (err)
            {
                *err = std::string(props.deviceName) + " does not support Vulkan 1.3";
            }
            return false;
        }
        if (!vk.load_device(ext.device, err))
        {
            return false;
        }
        phys = ext.physical_device;
        device = ext.device;
        queue = ext.graphics_queue;
        queue_family = ext.graphics_queue_family;
        device_name = props.deviceName;
        return true;
    }

    bool create_ssbos()
    {
        constexpr VkMemoryPropertyFlags kHostFlags =
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        void* gm = nullptr;
        void* rm = nullptr;
        if (!vk_detail::create_buffer(mem_pool, VkDeviceSize(kGlyphCap) * slot_count * sizeof(GlyphGpuInstance),
                                      VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, kHostFlags, glyph_ssbo, glyph_ssbo_mem, &gm,
                                      /*force_dedicated=*/true) ||
            !vk_detail::create_buffer(mem_pool, VkDeviceSize(kRuleCap) * slot_count * sizeof(RuleGpuInstance),
                                      VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, kHostFlags, rule_ssbo, rule_ssbo_mem, &rm,
                                      /*force_dedicated=*/true))
        {
            return false;
        }
        glyph_ssbo_ptr = static_cast<GlyphGpuInstance*>(gm);
        rule_ssbo_ptr = static_cast<RuleGpuInstance*>(rm);
        return true;
    }

    bool create_pipelines()
    {
        VkDescriptorSetLayoutBinding bindings[3]{};
        bindings[0].binding = 0;
        bindings[0].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        bindings[0].descriptorCount = 1;
        bindings[0].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

        bindings[1].binding = 1;
        bindings[1].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        bindings[1].descriptorCount = 1;
        bindings[1].stageFlags = VK_SHADER_STAGE_VERTEX_BIT;

        bindings[2].binding = 2;
        bindings[2].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        bindings[2].descriptorCount = 1;
        bindings[2].stageFlags = VK_SHADER_STAGE_VERTEX_BIT;

        auto dslci =
            vk_detail::vk_init<VkDescriptorSetLayoutCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO);
        dslci.bindingCount = 3;
        dslci.pBindings = bindings;
        if (vk.CreateDescriptorSetLayout(device, &dslci, nullptr, &desc_layout) != VK_SUCCESS)
        {
            return false;
        }

        VkDescriptorPoolSize pool_sizes[2]{};
        pool_sizes[0] = {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1};
        pool_sizes[1] = {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 2};
        auto dpci = vk_detail::vk_init<VkDescriptorPoolCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO);
        dpci.maxSets = 1;
        dpci.poolSizeCount = 2;
        dpci.pPoolSizes = pool_sizes;
        if (vk.CreateDescriptorPool(device, &dpci, nullptr, &desc_pool) != VK_SUCCESS)
        {
            return false;
        }

        auto dsai = vk_detail::vk_init<VkDescriptorSetAllocateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO);
        dsai.descriptorPool = desc_pool;
        dsai.descriptorSetCount = 1;
        dsai.pSetLayouts = &desc_layout;
        if (vk.AllocateDescriptorSets(device, &dsai, &desc_set) != VK_SUCCESS)
        {
            return false;
        }

        VkDescriptorImageInfo img_info{};
        img_info.sampler = atlas.sampler();
        img_info.imageView = atlas.view();
        img_info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

        VkDescriptorBufferInfo g_info{glyph_ssbo, 0, VK_WHOLE_SIZE};
        VkDescriptorBufferInfo r_info{rule_ssbo, 0, VK_WHOLE_SIZE};

        VkWriteDescriptorSet writes[3]{};
        for (uint32_t i = 0; i < 3; ++i)
        {
            writes[i] = vk_detail::vk_init<VkWriteDescriptorSet>(VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET);
            writes[i].dstSet = desc_set;
            writes[i].dstBinding = i;
            writes[i].descriptorCount = 1;
        }
        writes[0].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[0].pImageInfo = &img_info;
        writes[1].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        writes[1].pBufferInfo = &g_info;
        writes[2].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        writes[2].pBufferInfo = &r_info;
        vk.UpdateDescriptorSets(device, 3, writes, 0, nullptr);

        VkPushConstantRange pcr{};
        pcr.stageFlags = kPushStages;
        pcr.offset = 0;
        pcr.size = sizeof(PushConstants);

        auto plci = vk_detail::vk_init<VkPipelineLayoutCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO);
        plci.setLayoutCount = 1;
        plci.pSetLayouts = &desc_layout;
        plci.pushConstantRangeCount = 1;
        plci.pPushConstantRanges = &pcr;
        if (vk.CreatePipelineLayout(device, &plci, nullptr, &pipe_layout) != VK_SUCCESS)
        {
            return false;
        }

        auto make_pipeline =
            [&](const uint32_t* vs, size_t vs_sz, const uint32_t* fs, size_t fs_sz, VkPipeline& out_pipe)
        {
            VkShaderModule vmod = create_shader_module(vk, device, vs, vs_sz);
            VkShaderModule fmod = create_shader_module(vk, device, fs, fs_sz);
            if (vmod == VK_NULL_HANDLE || fmod == VK_NULL_HANDLE)
            {
                if (vmod)
                {
                    vk.DestroyShaderModule(device, vmod, nullptr);
                }
                if (fmod)
                {
                    vk.DestroyShaderModule(device, fmod, nullptr);
                }
                return false;
            }
            VkPipelineShaderStageCreateInfo stages[2]{};
            stages[0] = vk_detail::vk_init<VkPipelineShaderStageCreateInfo>(
                VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO);
            stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
            stages[0].module = vmod;
            stages[0].pName = "main";
            stages[1] = vk_detail::vk_init<VkPipelineShaderStageCreateInfo>(
                VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO);
            stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
            stages[1].module = fmod;
            stages[1].pName = "main";

            auto vi = vk_detail::vk_init<VkPipelineVertexInputStateCreateInfo>(
                VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO);
            auto ia = vk_detail::vk_init<VkPipelineInputAssemblyStateCreateInfo>(
                VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO);
            ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

            auto vp = vk_detail::vk_init<VkPipelineViewportStateCreateInfo>(
                VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO);
            vp.viewportCount = 1;
            vp.scissorCount = 1;

            auto rs = vk_detail::vk_init<VkPipelineRasterizationStateCreateInfo>(
                VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO);
            rs.polygonMode = VK_POLYGON_MODE_FILL;
            rs.cullMode = VK_CULL_MODE_NONE;
            rs.frontFace = VK_FRONT_FACE_CLOCKWISE;
            rs.lineWidth = 1.0f;

            auto ms = vk_detail::vk_init<VkPipelineMultisampleStateCreateInfo>(
                VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO);
            ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

            // Premultiplied alpha blending (src_over)
            VkPipelineColorBlendAttachmentState att{};
            att.blendEnable = VK_TRUE;
            att.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
            att.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            att.colorBlendOp = VK_BLEND_OP_ADD;
            att.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
            att.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            att.alphaBlendOp = VK_BLEND_OP_ADD;
            att.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT |
                                 VK_COLOR_COMPONENT_A_BIT;

            auto cb = vk_detail::vk_init<VkPipelineColorBlendStateCreateInfo>(
                VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO);
            cb.attachmentCount = 1;
            cb.pAttachments = &att;

            const VkDynamicState dyn_states[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
            auto dyn = vk_detail::vk_init<VkPipelineDynamicStateCreateInfo>(
                VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO);
            dyn.dynamicStateCount = 2;
            dyn.pDynamicStates = dyn_states;

            VkFormat color_fmt = VK_FORMAT_R8G8B8A8_UNORM;
            auto rend =
                vk_detail::vk_init<VkPipelineRenderingCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO);
            rend.colorAttachmentCount = 1;
            rend.pColorAttachmentFormats = &color_fmt;

            auto gpci =
                vk_detail::vk_init<VkGraphicsPipelineCreateInfo>(VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO);
            gpci.pNext = &rend;
            gpci.stageCount = 2;
            gpci.pStages = stages;
            gpci.pVertexInputState = &vi;
            gpci.pInputAssemblyState = &ia;
            gpci.pViewportState = &vp;
            gpci.pRasterizationState = &rs;
            gpci.pMultisampleState = &ms;
            gpci.pColorBlendState = &cb;
            gpci.pDynamicState = &dyn;
            gpci.layout = pipe_layout;

            const bool ok =
                vk.CreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &gpci, nullptr, &out_pipe) == VK_SUCCESS;
            vk.DestroyShaderModule(device, vmod, nullptr);
            vk.DestroyShaderModule(device, fmod, nullptr);
            return ok;
        };

        return make_pipeline(kGlyphVertSpv, sizeof(kGlyphVertSpv), kGlyphFragSpv, sizeof(kGlyphFragSpv),
                             glyph_pipeline) &&
               make_pipeline(kRuleVertSpv, sizeof(kRuleVertSpv), kRuleFragSpv, sizeof(kRuleFragSpv), rule_pipeline);
    }

    // Allocates the texture for `dl`; empty if it exceeds the device's limits.
    EquationTexture create_texture(const DrawList& dl, const RenderOptions& opt)
    {
        const TargetMetricsPx m = compute_target_metrics(dl, opt);
        if (m.width > max_texture_size || m.height > max_texture_size)
        {
            return {};
        }
        TextureRecord rec{};
        EquationTexture& tex = rec.tex;
        // Never used as a storage image: the flag keeps AMD's Windows driver (seen with 23.19 on Vega graphics)
        // from compressing the texture, which otherwise reads back as if it had only been cleared.
        if (!vk_detail::create_image_2d(mem_pool, m.width, m.height, VK_FORMAT_R8G8B8A8_UNORM,
                                        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                                            VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_STORAGE_BIT,
                                        tex.image, tex.view, rec.mem))
        {
            return {};
        }

        auto vci = vk_detail::vk_init<VkImageViewCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO);
        vci.image = tex.image;
        vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vci.format = VK_FORMAT_R8G8B8A8_UNORM;
        vci.components = {VK_COMPONENT_SWIZZLE_ONE, VK_COMPONENT_SWIZZLE_ONE, VK_COMPONENT_SWIZZLE_ONE,
                          VK_COMPONENT_SWIZZLE_A};
        vci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        if (vk.CreateImageView(device, &vci, nullptr, &tex.mask_view) != VK_SUCCESS)
        {
            destroy_record(rec);
            return {};
        }

        tex.width = m.width;
        tex.height = m.height;
        tex.baseline_y_px = m.baseline_y_px;
        tex.font_size_px = opt.font_size_px;
        tex.internal_handle = next_tex_handle++;
        textures[tex.internal_handle] = rec;
        return tex;
    }

    void destroy_record(const TextureRecord& rec)
    {
        vk.DestroyImageView(device, rec.tex.mask_view, nullptr);
        vk.DestroyImageView(device, rec.tex.view, nullptr);
        vk.DestroyImage(device, rec.tex.image, nullptr);
        mem_pool.free(rec.mem);
    }

    bool destroy_texture(uint64_t handle)
    {
        const auto it = textures.find(handle);
        if (it == textures.end())
        {
            return false;
        }
        std::erase_if(queued,
                      [&](const QueuedEquation& q)
                      {
                          return q.target.internal_handle == handle;
                      });
        destroy_record(it->second);
        textures.erase(it);
        return true;
    }

    // Uploads the equation's glyphs. False when a buffer of this frame or the atlas has no room for it.
    bool prepare(VkCommandBuffer cmd, const EquationDraw& draw, uint32_t glyphs_before, uint32_t rules_before)
    {
        return glyph_cursor + glyphs_before + draw.dl->glyphs.size() <= kGlyphCap &&
               rule_cursor + rules_before + draw.dl->rules.size() <= kRuleCap &&
               atlas.prepare_glyphs(vk, cmd, *draw.dl, draw.options.font_size_px);
    }

    // Renders as many of `draws` as fit, in order, and returns their number. The other textures are
    // cleared, so that every texture can be sampled afterwards.
    size_t record_batch(VkCommandBuffer cmd, std::span<const EquationDraw> draws)
    {
        size_t ready = 0;
        uint32_t glyphs = 0;
        uint32_t rules = 0;
        while (ready < draws.size() && prepare(cmd, draws[ready], glyphs, rules))
        {
            glyphs += static_cast<uint32_t>(draws[ready].dl->glyphs.size());
            rules += static_cast<uint32_t>(draws[ready].dl->rules.size());
            ++ready;
        }

        std::vector<VkImage> images;
        images.reserve(draws.size());
        for (const auto& d : draws)
        {
            images.push_back(d.target.image);
        }

        // From UNDEFINED: a texture that did not fit into the previous frame is rendered a second time.
        vk_detail::cmd_transition_images(
            vk, cmd, images, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_NONE, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
            VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
        for (size_t i = 0; i < draws.size(); ++i)
        {
            record_equation(cmd, draws[i], /*clear_only=*/i >= ready);
        }
        vk_detail::cmd_transition_images(
            vk, cmd, images, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
            VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        return ready;
    }

    void record_equation(VkCommandBuffer cmd, const EquationDraw& draw, bool clear_only)
    {
        const RenderOptions& opt = draw.options;
        const EquationTexture& target = draw.target;

        auto att = vk_detail::vk_init<VkRenderingAttachmentInfo>(VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO);
        att.imageView = target.view;
        att.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        att.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        const auto bg = premultiplied(opt.bg);
        std::copy(bg.begin(), bg.end(), att.clearValue.color.float32);

        const VkRect2D area{{0, 0}, {target.width, target.height}};
        auto ri = vk_detail::vk_init<VkRenderingInfo>(VK_STRUCTURE_TYPE_RENDERING_INFO);
        ri.renderArea = area;
        ri.layerCount = 1;
        ri.colorAttachmentCount = 1;
        ri.pColorAttachments = &att;
        vk.CmdBeginRendering(cmd, &ri);
        if (!clear_only)
        {
            const VkViewport vp{0.0f, 0.0f, static_cast<float>(target.width), static_cast<float>(target.height),
                                0.0f, 1.0f};
            vk.CmdSetViewport(cmd, 0, 1, &vp);
            vk.CmdSetScissor(cmd, 0, 1, &area);

            const PushConstants pc{premultiplied(opt.fg), 1.0f / vp.width, 1.0f / vp.height};
            vk.CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe_layout, 0, 1, &desc_set, 0, nullptr);
            vk.CmdPushConstants(cmd, pipe_layout, kPushStages, 0, sizeof(pc), &pc);
            draw_glyphs(cmd, *draw.dl, opt);
            draw_rules(cmd, *draw.dl, opt);
        }
        vk.CmdEndRendering(cmd);
    }

    void draw_glyphs(VkCommandBuffer cmd, const DrawList& dl, const RenderOptions& opt)
    {
        const float font_px = std::max(1.0f, opt.font_size_px);
        const float pad = std::max(0.0f, opt.padding_px);
        const uint32_t first = slot * kGlyphCap + glyph_cursor;
        uint32_t count = 0;
        for (const auto& g : dl.glyphs)
        {
            const auto* e = atlas.find(g.glyph_id, font_px * g.scale);
            if (!e || e->empty)
            {
                continue;
            }
            const float ox = pad + g.x * font_px;
            const float oy = pad + (dl.ascent - g.y) * font_px;
            GlyphGpuInstance& inst = glyph_ssbo_ptr[first + count++];
            inst.pos_x = std::round(ox) + static_cast<float>(e->ix0);
            inst.pos_y = std::round(oy) + static_cast<float>(e->iy0);
            inst.size_x = static_cast<float>(e->width);
            inst.size_y = static_cast<float>(e->height);
            inst.u0 = e->u0;
            inst.v0 = e->v0;
            inst.u1 = e->u1;
            inst.v1 = e->v1;
        }
        glyph_cursor += count;
        if (count > 0)
        {
            vk.CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, glyph_pipeline);
            vk.CmdDraw(cmd, 6, count, 0, first);
        }
    }

    void draw_rules(VkCommandBuffer cmd, const DrawList& dl, const RenderOptions& opt)
    {
        const float font_px = std::max(1.0f, opt.font_size_px);
        const float pad = std::max(0.0f, opt.padding_px);
        const uint32_t first = slot * kRuleCap + rule_cursor;
        uint32_t count = 0;
        for (const auto& r : dl.rules)
        {
            RuleGpuInstance& inst = rule_ssbo_ptr[first + count++];
            inst.pos_x = pad + r.x * font_px;
            inst.pos_y = pad + (dl.ascent - (r.y + r.h)) * font_px;
            inst.size_x = r.w * font_px;
            inst.size_y = std::max(1.0f, r.h * font_px);
        }
        rule_cursor += count;
        if (count > 0)
        {
            vk.CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, rule_pipeline);
            vk.CmdDraw(cmd, 6, count, 0, first);
        }
    }

    void begin_commands()
    {
        vk.ResetCommandBuffer(cmd_buf, 0);
        auto cbbi = vk_detail::vk_init<VkCommandBufferBeginInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO);
        cbbi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        vk.BeginCommandBuffer(cmd_buf, &cbbi);
    }

    void submit_and_wait()
    {
        vk.EndCommandBuffer(cmd_buf);
        vk.ResetFences(device, 1, &fence);
        auto si = vk_detail::vk_init<VkSubmitInfo>(VK_STRUCTURE_TYPE_SUBMIT_INFO);
        si.commandBufferCount = 1;
        si.pCommandBuffers = &cmd_buf;
        vk.QueueSubmit(queue, 1, &si, fence);
        vk.WaitForFences(device, 1, &fence, VK_TRUE, UINT64_MAX);
    }

    // Renders everything now, in several submissions if necessary. False if an equation does not even
    // fit into an empty atlas.
    bool render_now(std::span<const EquationDraw> draws)
    {
        // The current slot may hold data of a frame in flight: only its free part is used, and handed back.
        const uint32_t glyphs_before = glyph_cursor;
        const uint32_t rules_before = rule_cursor;
        const VkDeviceSize staging_before = atlas.staging_cursor();
        bool atlas_is_fresh = false;
        while (!draws.empty())
        {
            begin_commands();
            const size_t done = record_batch(cmd_buf, draws);
            submit_and_wait();
            glyph_cursor = glyphs_before;
            rule_cursor = rules_before;
            atlas.rewind_staging(staging_before);

            draws = draws.subspan(done);
            if (!draws.empty())
            {
                if (done == 0 && atlas_is_fresh)
                {
                    return false;
                }
                atlas.clear();
                atlas_is_fresh = true;
            }
        }
        return true;
    }

    void record_queued(VkCommandBuffer cmd)
    {
        slot = (slot + 1) % slot_count;
        glyph_cursor = 0;
        rule_cursor = 0;
        atlas.select_slot(slot);
        if (queued.empty())
        {
            return;
        }

        std::vector<EquationDraw> draws;
        draws.reserve(queued.size());
        for (const auto& q : queued)
        {
            draws.push_back({&q.dl, q.options, q.target});
        }
        size_t done = record_batch(cmd, draws);
        if (done < draws.size())
        {
            // The rest gets an empty atlas in the next frame. An equation that failed with one is given up.
            done += (done == 0 && atlas_was_cleared) ? 1 : 0;
            atlas.clear();
            atlas_was_cleared = true;
        }
        else
        {
            atlas_was_cleared = false;
        }
        queued.erase(queued.begin(), queued.begin() + static_cast<std::ptrdiff_t>(done));
    }
};

VulkanRenderer::VulkanRenderer() : impl_(std::make_unique<Impl>())
{
}

VulkanRenderer::~VulkanRenderer()
{
    shutdown();
}

bool VulkanRenderer::init(const MathFont& font, const VulkanConfig& cfg, std::string* err)
{
    shutdown();
    Impl& d = *impl_;

    auto fail = [&](const char* msg) -> bool
    {
        if (err && msg)
        {
            *err = msg;
        }
        shutdown();
        return false;
    };

    const bool external = cfg.external.device != VK_NULL_HANDLE;
    if (external ? !d.use_external_device(cfg.external, err) : !d.create_standalone_device(cfg, err))
    {
        return fail(nullptr);
    }

    VkPhysicalDeviceProperties props{};
    d.vk.GetPhysicalDeviceProperties(d.phys, &props);
    d.max_texture_size = props.limits.maxImageDimension2D;
    d.slot_count = std::max(1u, cfg.frames_in_flight);

    const VkDeviceSize block_bytes = VkDeviceSize(std::max(4u, cfg.memory_block_mb)) * 1024 * 1024;
    d.mem_pool.init(d.vk, d.phys, d.device, block_bytes);

    auto cpci = vk_detail::vk_init<VkCommandPoolCreateInfo>(VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO);
    cpci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    cpci.queueFamilyIndex = d.queue_family;
    if (d.vk.CreateCommandPool(d.device, &cpci, nullptr, &d.cmd_pool) != VK_SUCCESS)
    {
        return fail("vkCreateCommandPool failed");
    }

    auto cbai = vk_detail::vk_init<VkCommandBufferAllocateInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO);
    cbai.commandPool = d.cmd_pool;
    cbai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cbai.commandBufferCount = 1;
    if (d.vk.AllocateCommandBuffers(d.device, &cbai, &d.cmd_buf) != VK_SUCCESS)
    {
        return fail("vkAllocateCommandBuffers failed");
    }

    auto fci = vk_detail::vk_init<VkFenceCreateInfo>(VK_STRUCTURE_TYPE_FENCE_CREATE_INFO);
    if (d.vk.CreateFence(d.device, &fci, nullptr, &d.fence) != VK_SUCCESS)
    {
        return fail("vkCreateFence failed");
    }

    if (!d.atlas.init(d.mem_pool, &font, cfg.glyph_atlas_size, d.slot_count))
    {
        return fail("glyph atlas initialization failed");
    }
    if (!d.create_ssbos())
    {
        return fail("instance SSBO initialization failed");
    }
    if (!d.create_pipelines())
    {
        return fail("Vulkan graphics pipeline creation failed");
    }

    d.initialized = true;
    return true;
}

void VulkanRenderer::shutdown()
{
    Impl& d = *impl_;
    if (d.device != VK_NULL_HANDLE && d.vk.DeviceWaitIdle)
    {
        d.vk.DeviceWaitIdle(d.device);
        if (d.mem_pool.device() != VK_NULL_HANDLE)
        {
            for (const auto& [handle, rec] : d.textures)
            {
                d.destroy_record(rec);
            }
            d.vk.DestroyPipeline(d.device, d.glyph_pipeline, nullptr);
            d.vk.DestroyPipeline(d.device, d.rule_pipeline, nullptr);
            d.vk.DestroyPipelineLayout(d.device, d.pipe_layout, nullptr);
            d.vk.DestroyDescriptorPool(d.device, d.desc_pool, nullptr);
            d.vk.DestroyDescriptorSetLayout(d.device, d.desc_layout, nullptr);
            d.vk.DestroyBuffer(d.device, d.glyph_ssbo, nullptr);
            d.vk.DestroyBuffer(d.device, d.rule_ssbo, nullptr);
            d.mem_pool.free(d.glyph_ssbo_mem); // also unmaps it
            d.mem_pool.free(d.rule_ssbo_mem);
            d.atlas.shutdown(d.mem_pool);
            d.vk.DestroyFence(d.device, d.fence, nullptr);
            d.vk.DestroyCommandPool(d.device, d.cmd_pool, nullptr);
            d.mem_pool.shutdown();
        }
        if (d.owns_device)
        {
            d.vk.DestroyDevice(d.device, nullptr);
        }
    }
    if (d.instance != VK_NULL_HANDLE)
    {
        const auto destroy_messenger = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
            d.vk.GetInstanceProcAddr(d.instance, "vkDestroyDebugUtilsMessengerEXT"));
        if (destroy_messenger && d.debug_messenger != VK_NULL_HANDLE)
        {
            destroy_messenger(d.instance, d.debug_messenger, nullptr);
        }
        if (d.vk.DestroyInstance)
        {
            d.vk.DestroyInstance(d.instance, nullptr);
        }
    }

    const uint32_t saved_errors = d.validation_errors.load(std::memory_order_relaxed);
    impl_ = std::make_unique<Impl>();
    impl_->validation_errors.store(saved_errors, std::memory_order_relaxed);
}

bool VulkanRenderer::is_initialized() const
{
    return impl_->initialized;
}

EquationTexture VulkanRenderer::render_to_texture(const DrawList& dl, const RenderOptions& opt)
{
    const auto list = render_size_levels(dl, std::span(&opt.font_size_px, 1), opt);
    return list.empty() ? EquationTexture{} : list[0];
}

std::vector<EquationTexture> VulkanRenderer::render_size_levels(const DrawList& dl,
                                                                std::span<const float> font_sizes_px,
                                                                const RenderOptions& base_opt)
{
    if (!is_initialized())
    {
        return {};
    }
    std::vector<EquationTexture> out;
    std::vector<EquationDraw> draws;
    bool ok = true;
    for (float size : font_sizes_px)
    {
        RenderOptions opt = base_opt;
        opt.font_size_px = size;
        const EquationTexture tex = impl_->create_texture(dl, opt);
        if (!tex)
        {
            ok = false;
            break;
        }
        out.push_back(tex);
        draws.push_back({&dl, opt, tex});
    }
    if (!ok || !impl_->render_now(draws))
    {
        for (auto& tex : out)
        {
            destroy_texture(tex);
        }
        out.clear();
    }
    return out;
}

EquationTexture VulkanRenderer::enqueue(DrawList dl, const RenderOptions& opt)
{
    const EquationTexture tex = is_initialized() ? impl_->create_texture(dl, opt) : EquationTexture{};
    if (tex)
    {
        impl_->queued.push_back({std::move(dl), opt, tex});
    }
    return tex;
}

void VulkanRenderer::record(VkCommandBuffer cmd)
{
    if (is_initialized())
    {
        impl_->record_queued(cmd);
    }
}

void VulkanRenderer::destroy_texture(EquationTexture& tex)
{
    impl_->destroy_texture(tex.internal_handle);
    tex = EquationTexture{};
}

ImageRGBA VulkanRenderer::readback_rgba(const EquationTexture& tex)
{
    ImageRGBA img;
    Impl& d = *impl_;
    if (!is_initialized() || tex.image == VK_NULL_HANDLE || tex.width == 0 || tex.height == 0)
    {
        return img;
    }

    const VkDeviceSize byte_size = static_cast<VkDeviceSize>(tex.width) * static_cast<VkDeviceSize>(tex.height) * 4ull;
    VkBuffer read_buf = VK_NULL_HANDLE;
    vk_detail::MemoryAllocation mem{};
    if (!vk_detail::create_buffer(d.mem_pool, byte_size, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                                  VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, read_buf,
                                  mem, nullptr, /*force_dedicated=*/true))
    {
        return img;
    }

    d.begin_commands();
    vk_detail::cmd_transition_image(d.vk, d.cmd_buf, tex.image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                                    VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                                    VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, VK_PIPELINE_STAGE_2_TRANSFER_BIT,
                                    VK_ACCESS_2_TRANSFER_READ_BIT);

    VkBufferImageCopy region{};
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageExtent = {tex.width, tex.height, 1};
    d.vk.CmdCopyImageToBuffer(d.cmd_buf, tex.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, read_buf, 1, &region);

    vk_detail::cmd_transition_image(d.vk, d.cmd_buf, tex.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_TRANSFER_BIT,
                                    VK_ACCESS_2_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                                    VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);

    auto to_host = vk_detail::vk_init<VkMemoryBarrier2>(VK_STRUCTURE_TYPE_MEMORY_BARRIER_2);
    to_host.srcStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
    to_host.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    to_host.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
    to_host.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
    auto dependency = vk_detail::vk_init<VkDependencyInfo>(VK_STRUCTURE_TYPE_DEPENDENCY_INFO);
    dependency.memoryBarrierCount = 1;
    dependency.pMemoryBarriers = &to_host;
    d.vk.CmdPipelineBarrier2(d.cmd_buf, &dependency);

    d.submit_and_wait();

    void* mapped = nullptr;
    if (d.vk.MapMemory(d.device, mem.memory, mem.offset, byte_size, 0, &mapped) == VK_SUCCESS)
    {
        img.width = tex.width;
        img.height = tex.height;
        img.pixels.resize(static_cast<size_t>(byte_size));
        std::memcpy(img.pixels.data(), mapped, static_cast<size_t>(byte_size));
        d.vk.UnmapMemory(d.device, mem.memory);

        // Convert premultiplied RGBA8 back to straight RGBA8 for standard PNG/comparison consumers.
        for (size_t i = 0; i < img.pixels.size(); i += 4)
        {
            const uint8_t a = img.pixels[i + 3];
            if (a == 0)
            {
                img.pixels[i + 0] = img.pixels[i + 1] = img.pixels[i + 2] = 0;
            }
            else if (a < 255)
            {
                const float inv_a = 255.0f / static_cast<float>(a);
                img.pixels[i + 0] = static_cast<uint8_t>(std::clamp(std::lround(img.pixels[i + 0] * inv_a), 0L, 255L));
                img.pixels[i + 1] = static_cast<uint8_t>(std::clamp(std::lround(img.pixels[i + 1] * inv_a), 0L, 255L));
                img.pixels[i + 2] = static_cast<uint8_t>(std::clamp(std::lround(img.pixels[i + 2] * inv_a), 0L, 255L));
            }
        }
    }

    d.vk.DestroyBuffer(d.device, read_buf, nullptr);
    d.mem_pool.free(mem);
    return img;
}

std::string VulkanRenderer::device_name() const
{
    return impl_->device_name;
}

uint32_t VulkanRenderer::validation_error_count() const
{
    return impl_->validation_errors.load(std::memory_order_relaxed);
}

} // namespace fex
