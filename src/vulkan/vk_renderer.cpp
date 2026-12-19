#include "vk_renderer.hpp"

#include "vk_atlas.hpp"
#include "vk_memory.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace fex
{
namespace
{

// clang-format off
const uint32_t kGlyphVertSpv[] =
#include "shaders/glyph.vert.spv.inc"
    ;
const uint32_t kGlyphFragSpv[] =
#include "shaders/glyph.frag.spv.inc"
    ;
const uint32_t kRuleVertSpv[] =
#include "shaders/rule.vert.spv.inc"
    ;
const uint32_t kRuleFragSpv[] =
#include "shaders/rule.frag.spv.inc"
    ;
// clang-format on

struct GlyphGpuInstance
{
    float pos_x = 0.0f, pos_y = 0.0f;
    float size_x = 0.0f, size_y = 0.0f;
    float u0 = 0.0f, v0 = 0.0f;
    float u1 = 0.0f, v1 = 0.0f;
    uint32_t color_rgba = 0;
    uint32_t pad0 = 0, pad1 = 0, pad2 = 0;
};
static_assert(sizeof(GlyphGpuInstance) == 48, "GlyphGpuInstance std430 size mismatch");

struct RuleGpuInstance
{
    float pos_x = 0.0f, pos_y = 0.0f;
    float size_x = 0.0f, size_y = 0.0f;
    uint32_t color_rgba = 0;
    uint32_t pad0 = 0;
};
static_assert(sizeof(RuleGpuInstance) == 24, "RuleGpuInstance std430 size mismatch");

struct PushConstants
{
    float inv_w = 0.0f;
    float inv_h = 0.0f;
    float offset_x = 0.0f;
    float offset_y = 0.0f;
};

struct TextureRecord
{
    VkImage image = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    vk_detail::MemoryAllocation mem{};
    uint32_t width = 0;
    uint32_t height = 0;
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

VkShaderModule create_shader_module(VkDevice device, const uint32_t* code, size_t byte_size)
{
    auto ci = vk_detail::vk_init<VkShaderModuleCreateInfo>(VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO);
    ci.codeSize = byte_size;
    ci.pCode = code;
    VkShaderModule mod = VK_NULL_HANDLE;
    if (vkCreateShaderModule(device, &ci, nullptr, &mod) != VK_SUCCESS)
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
    bool validation_enabled = false;
    std::atomic<uint32_t> validation_errors{0};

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

    // Persistently mapped instance SSBOs
    VkBuffer glyph_ssbo = VK_NULL_HANDLE;
    vk_detail::MemoryAllocation glyph_ssbo_mem{};
    GlyphGpuInstance* glyph_ssbo_ptr = nullptr;
    uint32_t glyph_ssbo_cap = 0;
    uint32_t glyph_cursor = 0;

    VkBuffer rule_ssbo = VK_NULL_HANDLE;
    vk_detail::MemoryAllocation rule_ssbo_mem{};
    RuleGpuInstance* rule_ssbo_ptr = nullptr;
    uint32_t rule_ssbo_cap = 0;
    uint32_t rule_cursor = 0;

    uint64_t next_tex_handle = 1;
    std::unordered_map<uint64_t, TextureRecord> textures;

    bool create_standalone_device(const VulkanConfig& cfg, std::string* err)
    {
        bool want_val = cfg.enable_validation;
        if (const char* env = std::getenv("FEX_VK_VALIDATION"))
        {
            if (std::strcmp(env, "1") == 0)
            {
                want_val = true;
            }
        }

        uint32_t layer_count = 0;
        vkEnumerateInstanceLayerProperties(&layer_count, nullptr);
        std::vector<VkLayerProperties> avail_layers(layer_count);
        vkEnumerateInstanceLayerProperties(&layer_count, avail_layers.data());
        bool has_val_layer = false;
        for (const auto& lp : avail_layers)
        {
            if (std::strcmp(lp.layerName, "VK_LAYER_KHRONOS_validation") == 0)
            {
                has_val_layer = true;
                break;
            }
        }

        uint32_t ext_count = 0;
        vkEnumerateInstanceExtensionProperties(nullptr, &ext_count, nullptr);
        std::vector<VkExtensionProperties> avail_exts(ext_count);
        vkEnumerateInstanceExtensionProperties(nullptr, &ext_count, avail_exts.data());
        bool has_debug_utils = false;
        for (const auto& ep : avail_exts)
        {
            if (std::strcmp(ep.extensionName, VK_EXT_DEBUG_UTILS_EXTENSION_NAME) == 0)
            {
                has_debug_utils = true;
                break;
            }
        }

        std::vector<const char*> layers;
        std::vector<const char*> exts;
        validation_enabled = want_val && has_val_layer && has_debug_utils;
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

        if (vkCreateInstance(&ici, nullptr, &instance) != VK_SUCCESS)
        {
            if (err)
            {
                *err = "vkCreateInstance failed";
            }
            return false;
        }

        if (validation_enabled)
        {
            auto fn = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
                vkGetInstanceProcAddr(instance, "vkCreateDebugUtilsMessengerEXT"));
            if (fn)
            {
                fn(instance, &dbg, nullptr, &debug_messenger);
            }
        }

        uint32_t gpu_count = 0;
        vkEnumeratePhysicalDevices(instance, &gpu_count, nullptr);
        if (gpu_count == 0)
        {
            if (err)
            {
                *err = "no Vulkan physical devices found";
            }
            return false;
        }
        std::vector<VkPhysicalDevice> gpus(gpu_count);
        vkEnumeratePhysicalDevices(instance, &gpu_count, gpus.data());

        int best_score = -1;
        for (VkPhysicalDevice candidate : gpus)
        {
            VkPhysicalDeviceProperties props{};
            vkGetPhysicalDeviceProperties(candidate, &props);
            if (props.apiVersion < VK_API_VERSION_1_3)
            {
                continue;
            }
            auto f13 = vk_detail::vk_init<VkPhysicalDeviceVulkan13Features>(
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES);
            auto f2 = vk_detail::vk_init<VkPhysicalDeviceFeatures2>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2);
            f2.pNext = &f13;
            vkGetPhysicalDeviceFeatures2(candidate, &f2);
            if (!f13.dynamicRendering || !f13.synchronization2)
            {
                continue;
            }
            uint32_t qf_count = 0;
            vkGetPhysicalDeviceQueueFamilyProperties(candidate, &qf_count, nullptr);
            std::vector<VkQueueFamilyProperties> qfs(qf_count);
            vkGetPhysicalDeviceQueueFamilyProperties(candidate, &qf_count, qfs.data());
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
            if (cfg.prefer_cpu_device && props.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU)
            {
                score = 100;
            }
            else if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU)
            {
                score = 50;
            }
            else if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU)
            {
                score = 30;
            }
            else if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU)
            {
                score = 15;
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

        if (vkCreateDevice(phys, &dci, nullptr, &device) != VK_SUCCESS)
        {
            if (err)
            {
                *err = "vkCreateDevice failed";
            }
            return false;
        }
        vkGetDeviceQueue(device, queue_family, 0, &queue);
        owns_device = true;
        return true;
    }

    bool create_ssbos()
    {
        glyph_ssbo_cap = 16384u;
        rule_ssbo_cap = 4096u;

        auto make_ssbo = [&](VkDeviceSize bytes, VkBuffer& buf, vk_detail::MemoryAllocation& mem, void** mapped)
        {
            auto bci = vk_detail::vk_init<VkBufferCreateInfo>(VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO);
            bci.size = bytes;
            bci.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
            if (vkCreateBuffer(device, &bci, nullptr, &buf) != VK_SUCCESS)
            {
                return false;
            }
            VkMemoryRequirements reqs{};
            vkGetBufferMemoryRequirements(device, buf, &reqs);
            if (!mem_pool.allocate(reqs, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                                   mem,
                                   /*force_dedicated=*/true))
            {
                return false;
            }
            vkBindBufferMemory(device, buf, mem.memory, mem.offset);
            return vkMapMemory(device, mem.memory, mem.offset, bytes, 0, mapped) == VK_SUCCESS;
        };

        void* gm = nullptr;
        void* rm = nullptr;
        if (!make_ssbo(VkDeviceSize(glyph_ssbo_cap) * sizeof(GlyphGpuInstance), glyph_ssbo, glyph_ssbo_mem, &gm))
        {
            return false;
        }
        if (!make_ssbo(VkDeviceSize(rule_ssbo_cap) * sizeof(RuleGpuInstance), rule_ssbo, rule_ssbo_mem, &rm))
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
        if (vkCreateDescriptorSetLayout(device, &dslci, nullptr, &desc_layout) != VK_SUCCESS)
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
        if (vkCreateDescriptorPool(device, &dpci, nullptr, &desc_pool) != VK_SUCCESS)
        {
            return false;
        }

        auto dsai = vk_detail::vk_init<VkDescriptorSetAllocateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO);
        dsai.descriptorPool = desc_pool;
        dsai.descriptorSetCount = 1;
        dsai.pSetLayouts = &desc_layout;
        if (vkAllocateDescriptorSets(device, &dsai, &desc_set) != VK_SUCCESS)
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
        vkUpdateDescriptorSets(device, 3, writes, 0, nullptr);

        VkPushConstantRange pcr{};
        pcr.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
        pcr.offset = 0;
        pcr.size = sizeof(PushConstants);

        auto plci = vk_detail::vk_init<VkPipelineLayoutCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO);
        plci.setLayoutCount = 1;
        plci.pSetLayouts = &desc_layout;
        plci.pushConstantRangeCount = 1;
        plci.pPushConstantRanges = &pcr;
        if (vkCreatePipelineLayout(device, &plci, nullptr, &pipe_layout) != VK_SUCCESS)
        {
            return false;
        }

        auto make_pipeline =
            [&](const uint32_t* vs, size_t vs_sz, const uint32_t* fs, size_t fs_sz, VkPipeline& out_pipe)
        {
            VkShaderModule vmod = create_shader_module(device, vs, vs_sz);
            VkShaderModule fmod = create_shader_module(device, fs, fs_sz);
            if (vmod == VK_NULL_HANDLE || fmod == VK_NULL_HANDLE)
            {
                if (vmod)
                {
                    vkDestroyShaderModule(device, vmod, nullptr);
                }
                if (fmod)
                {
                    vkDestroyShaderModule(device, fmod, nullptr);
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
                vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &gpci, nullptr, &out_pipe) == VK_SUCCESS;
            vkDestroyShaderModule(device, vmod, nullptr);
            vkDestroyShaderModule(device, fmod, nullptr);
            return ok;
        };

        return make_pipeline(kGlyphVertSpv, sizeof(kGlyphVertSpv), kGlyphFragSpv, sizeof(kGlyphFragSpv),
                             glyph_pipeline) &&
               make_pipeline(kRuleVertSpv, sizeof(kRuleVertSpv), kRuleFragSpv, sizeof(kRuleFragSpv), rule_pipeline);
    }

    EquationTexture alloc_texture_resource(uint32_t w, uint32_t h, float baseline_y_px, float font_size_px)
    {
        EquationTexture tex{};
        auto ici = vk_detail::vk_init<VkImageCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO);
        ici.imageType = VK_IMAGE_TYPE_2D;
        ici.format = VK_FORMAT_R8G8B8A8_UNORM;
        ici.extent = {w, h, 1};
        ici.mipLevels = 1;
        ici.arrayLayers = 1;
        ici.samples = VK_SAMPLE_COUNT_1_BIT;
        ici.tiling = VK_IMAGE_TILING_OPTIMAL;
        ici.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        if (vkCreateImage(device, &ici, nullptr, &tex.image) != VK_SUCCESS)
        {
            return {};
        }
        VkMemoryRequirements reqs{};
        vkGetImageMemoryRequirements(device, tex.image, &reqs);
        vk_detail::MemoryAllocation mem{};
        if (!mem_pool.allocate(reqs, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, mem))
        {
            vkDestroyImage(device, tex.image, nullptr);
            return {};
        }
        vkBindImageMemory(device, tex.image, mem.memory, mem.offset);

        auto vci = vk_detail::vk_init<VkImageViewCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO);
        vci.image = tex.image;
        vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vci.format = VK_FORMAT_R8G8B8A8_UNORM;
        vci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        if (vkCreateImageView(device, &vci, nullptr, &tex.view) != VK_SUCCESS)
        {
            vkDestroyImage(device, tex.image, nullptr);
            mem_pool.free(mem);
            return {};
        }

        const uint64_t handle = next_tex_handle++;
        textures[handle] = TextureRecord{tex.image, tex.view, mem, w, h};
        tex.width = w;
        tex.height = h;
        tex.baseline_y_px = baseline_y_px;
        tex.font_size_px = font_size_px;
        tex.internal_handle = handle;
        return tex;
    }

    void record_draw_internal(VkCommandBuffer cmd, const DrawList& dl, const DirectDrawTarget& target)
    {
        const float font_px = std::max(1.0f, target.options.font_size_px);
        const float pad = std::max(0.0f, target.options.padding_px);
        const uint32_t fg_packed = target.options.fg.pack();

        const uint32_t glyph_first = glyph_cursor;
        uint32_t glyph_count = 0;
        for (const auto& g : dl.glyphs)
        {
            if (glyph_cursor >= glyph_ssbo_cap)
            {
                break;
            }
            const float px = font_px * g.scale;
            const auto* e = atlas.find(g.glyph_id, px);
            if (!e || e->empty)
            {
                continue;
            }
            const float ox = pad + g.x * font_px;
            const float oy = pad + (dl.ascent - g.y) * font_px;
            GlyphGpuInstance& inst = glyph_ssbo_ptr[glyph_cursor++];
            inst.pos_x = std::round(ox) + static_cast<float>(e->ix0);
            inst.pos_y = std::round(oy) + static_cast<float>(e->iy0);
            inst.size_x = static_cast<float>(e->width);
            inst.size_y = static_cast<float>(e->height);
            inst.u0 = e->u0;
            inst.v0 = e->v0;
            inst.u1 = e->u1;
            inst.v1 = e->v1;
            inst.color_rgba = fg_packed;
            inst.pad0 = inst.pad1 = inst.pad2 = 0;
            ++glyph_count;
        }

        const uint32_t rule_first = rule_cursor;
        uint32_t rule_count = 0;
        for (const auto& r : dl.rules)
        {
            if (rule_cursor >= rule_ssbo_cap)
            {
                break;
            }
            RuleGpuInstance& inst = rule_ssbo_ptr[rule_cursor++];
            inst.pos_x = pad + r.x * font_px;
            inst.pos_y = pad + (dl.ascent - (r.y + r.h)) * font_px;
            inst.size_x = r.w * font_px;
            inst.size_y = std::max(1.0f, r.h * font_px);
            inst.color_rgba = fg_packed;
            inst.pad0 = 0;
            ++rule_count;
        }

        if (target.begin_end_rendering)
        {
            auto att = vk_detail::vk_init<VkRenderingAttachmentInfo>(VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO);
            att.imageView = target.color_view;
            att.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            att.loadOp = target.clear_target ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
            att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            const ColorRGBA bg = target.options.bg;
            const float ba = static_cast<float>(bg.a) / 255.0f;
            att.clearValue.color.float32[0] = (static_cast<float>(bg.r) / 255.0f) * ba;
            att.clearValue.color.float32[1] = (static_cast<float>(bg.g) / 255.0f) * ba;
            att.clearValue.color.float32[2] = (static_cast<float>(bg.b) / 255.0f) * ba;
            att.clearValue.color.float32[3] = ba;

            auto ri = vk_detail::vk_init<VkRenderingInfo>(VK_STRUCTURE_TYPE_RENDERING_INFO);
            ri.renderArea = {{0, 0}, {target.target_width, target.target_height}};
            ri.layerCount = 1;
            ri.colorAttachmentCount = 1;
            ri.pColorAttachments = &att;
            vkCmdBeginRendering(cmd, &ri);
        }

        VkViewport vp{};
        vp.x = 0.0f;
        vp.y = 0.0f;
        vp.width = static_cast<float>(target.target_width);
        vp.height = static_cast<float>(target.target_height);
        vp.minDepth = 0.0f;
        vp.maxDepth = 1.0f;
        vkCmdSetViewport(cmd, 0, 1, &vp);

        VkRect2D sc{{0, 0}, {target.target_width, target.target_height}};
        vkCmdSetScissor(cmd, 0, 1, &sc);

        PushConstants pc{};
        pc.inv_w = 1.0f / std::max(1.0f, static_cast<float>(target.target_width));
        pc.inv_h = 1.0f / std::max(1.0f, static_cast<float>(target.target_height));
        pc.offset_x = target.offset_x_px;
        pc.offset_y = target.offset_y_px;

        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe_layout, 0, 1, &desc_set, 0, nullptr);
        vkCmdPushConstants(cmd, pipe_layout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(pc), &pc);

        if (glyph_count > 0)
        {
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, glyph_pipeline);
            vkCmdDraw(cmd, 6, glyph_count, 0, glyph_first);
        }
        if (rule_count > 0)
        {
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, rule_pipeline);
            vkCmdDraw(cmd, 6, rule_count, 0, rule_first);
        }

        if (target.begin_end_rendering)
        {
            vkCmdEndRendering(cmd);
        }
    }

    void submit_and_wait()
    {
        vkResetFences(device, 1, &fence);
        auto si = vk_detail::vk_init<VkSubmitInfo>(VK_STRUCTURE_TYPE_SUBMIT_INFO);
        si.commandBufferCount = 1;
        si.pCommandBuffers = &cmd_buf;
        vkQueueSubmit(queue, 1, &si, fence);
        vkWaitForFences(device, 1, &fence, VK_TRUE, UINT64_MAX);
        glyph_cursor = 0;
        rule_cursor = 0;
        atlas.reset_staging_cursor();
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
    if (!impl_)
    {
        impl_ = std::make_unique<Impl>();
    }

    if (cfg.external.device != VK_NULL_HANDLE)
    {
        impl_->phys = cfg.external.physical_device;
        impl_->device = cfg.external.device;
        impl_->queue = cfg.external.graphics_queue;
        impl_->queue_family = cfg.external.graphics_queue_family;
        impl_->owns_device = false;
        if (impl_->phys != VK_NULL_HANDLE)
        {
            VkPhysicalDeviceProperties props{};
            vkGetPhysicalDeviceProperties(impl_->phys, &props);
            impl_->device_name = props.deviceName;
        }
    }
    else
    {
        if (!impl_->create_standalone_device(cfg, err))
        {
            shutdown();
            return false;
        }
    }

    const VkDeviceSize block_bytes =
        static_cast<VkDeviceSize>(std::max<uint32_t>(4u, cfg.memory_block_mb)) * 1024ull * 1024ull;
    impl_->mem_pool.init(impl_->phys, impl_->device, block_bytes);

    auto cpci = vk_detail::vk_init<VkCommandPoolCreateInfo>(VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO);
    cpci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    cpci.queueFamilyIndex = impl_->queue_family;
    if (vkCreateCommandPool(impl_->device, &cpci, nullptr, &impl_->cmd_pool) != VK_SUCCESS)
    {
        if (err)
        {
            *err = "vkCreateCommandPool failed";
        }
        shutdown();
        return false;
    }

    auto cbai = vk_detail::vk_init<VkCommandBufferAllocateInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO);
    cbai.commandPool = impl_->cmd_pool;
    cbai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cbai.commandBufferCount = 1;
    if (vkAllocateCommandBuffers(impl_->device, &cbai, &impl_->cmd_buf) != VK_SUCCESS)
    {
        if (err)
        {
            *err = "vkAllocateCommandBuffers failed";
        }
        shutdown();
        return false;
    }

    auto fci = vk_detail::vk_init<VkFenceCreateInfo>(VK_STRUCTURE_TYPE_FENCE_CREATE_INFO);
    if (vkCreateFence(impl_->device, &fci, nullptr, &impl_->fence) != VK_SUCCESS)
    {
        if (err)
        {
            *err = "vkCreateFence failed";
        }
        shutdown();
        return false;
    }

    if (!impl_->atlas.init(impl_->device, impl_->mem_pool, &font, cfg.glyph_atlas_size))
    {
        if (err)
        {
            *err = "glyph atlas initialization failed";
        }
        shutdown();
        return false;
    }

    if (!impl_->create_ssbos())
    {
        if (err)
        {
            *err = "instance SSBO initialization failed";
        }
        shutdown();
        return false;
    }

    if (!impl_->create_pipelines())
    {
        if (err)
        {
            *err = "Vulkan graphics pipeline creation failed";
        }
        shutdown();
        return false;
    }

    impl_->initialized = true;
    return true;
}

void VulkanRenderer::shutdown()
{
    if (!impl_)
    {
        return;
    }
    VkDevice dev = impl_->device;
    if (dev != VK_NULL_HANDLE)
    {
        vkDeviceWaitIdle(dev);

        for (auto& [handle, rec] : impl_->textures)
        {
            if (rec.view != VK_NULL_HANDLE)
            {
                vkDestroyImageView(dev, rec.view, nullptr);
            }
            if (rec.image != VK_NULL_HANDLE)
            {
                vkDestroyImage(dev, rec.image, nullptr);
            }
            impl_->mem_pool.free(rec.mem);
        }
        impl_->textures.clear();

        if (impl_->glyph_pipeline != VK_NULL_HANDLE)
        {
            vkDestroyPipeline(dev, impl_->glyph_pipeline, nullptr);
        }
        if (impl_->rule_pipeline != VK_NULL_HANDLE)
        {
            vkDestroyPipeline(dev, impl_->rule_pipeline, nullptr);
        }
        if (impl_->pipe_layout != VK_NULL_HANDLE)
        {
            vkDestroyPipelineLayout(dev, impl_->pipe_layout, nullptr);
        }
        if (impl_->desc_pool != VK_NULL_HANDLE)
        {
            vkDestroyDescriptorPool(dev, impl_->desc_pool, nullptr);
        }
        if (impl_->desc_layout != VK_NULL_HANDLE)
        {
            vkDestroyDescriptorSetLayout(dev, impl_->desc_layout, nullptr);
        }

        if (impl_->glyph_ssbo_ptr)
        {
            vkUnmapMemory(dev, impl_->glyph_ssbo_mem.memory);
        }
        if (impl_->glyph_ssbo != VK_NULL_HANDLE)
        {
            vkDestroyBuffer(dev, impl_->glyph_ssbo, nullptr);
        }
        impl_->mem_pool.free(impl_->glyph_ssbo_mem);

        if (impl_->rule_ssbo_ptr)
        {
            vkUnmapMemory(dev, impl_->rule_ssbo_mem.memory);
        }
        if (impl_->rule_ssbo != VK_NULL_HANDLE)
        {
            vkDestroyBuffer(dev, impl_->rule_ssbo, nullptr);
        }
        impl_->mem_pool.free(impl_->rule_ssbo_mem);

        impl_->atlas.shutdown(dev, impl_->mem_pool);

        if (impl_->fence != VK_NULL_HANDLE)
        {
            vkDestroyFence(dev, impl_->fence, nullptr);
        }
        if (impl_->cmd_pool != VK_NULL_HANDLE)
        {
            vkDestroyCommandPool(dev, impl_->cmd_pool, nullptr);
        }

        impl_->mem_pool.shutdown();

        if (impl_->owns_device)
        {
            vkDestroyDevice(dev, nullptr);
        }
    }
    if (impl_->debug_messenger != VK_NULL_HANDLE && impl_->instance != VK_NULL_HANDLE)
    {
        auto fn = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
            vkGetInstanceProcAddr(impl_->instance, "vkDestroyDebugUtilsMessengerEXT"));
        if (fn)
        {
            fn(impl_->instance, impl_->debug_messenger, nullptr);
        }
    }
    if (impl_->instance != VK_NULL_HANDLE)
    {
        vkDestroyInstance(impl_->instance, nullptr);
    }

    const uint32_t saved_errors = impl_->validation_errors.load(std::memory_order_relaxed);
    impl_ = std::make_unique<Impl>();
    impl_->validation_errors.store(saved_errors, std::memory_order_relaxed);
}

bool VulkanRenderer::is_initialized() const
{
    return impl_ && impl_->initialized;
}

void VulkanRenderer::prepare_glyphs(VkCommandBuffer cmd, const DrawList& dl, float font_size_px)
{
    if (!is_initialized())
    {
        return;
    }
    impl_->atlas.prepare_glyphs(cmd, dl, font_size_px);
}

void VulkanRenderer::record_draw(VkCommandBuffer cmd, const DrawList& dl, const DirectDrawTarget& target)
{
    if (!is_initialized())
    {
        return;
    }
    impl_->record_draw_internal(cmd, dl, target);
}

EquationTexture VulkanRenderer::render_to_texture(const DrawList& dl, const RenderOptions& opt)
{
    const float sz = opt.font_size_px;
    auto list = render_size_levels(dl, std::span<const float>(&sz, 1), opt);
    return list.empty() ? EquationTexture{} : list[0];
}

std::vector<EquationTexture> VulkanRenderer::render_size_levels(const DrawList& dl,
                                                                std::span<const float> font_sizes_px,
                                                                const RenderOptions& base_opt)
{
    std::vector<EquationTexture> out;
    if (!is_initialized() || font_sizes_px.empty())
    {
        return out;
    }

    out.reserve(font_sizes_px.size());
    for (float sz : font_sizes_px)
    {
        RenderOptions o = base_opt;
        o.font_size_px = sz;
        const TargetMetricsPx m = compute_target_metrics(dl, o);
        EquationTexture tex = impl_->alloc_texture_resource(m.width, m.height, m.baseline_y_px, sz);
        if (tex.image == VK_NULL_HANDLE)
        {
            for (auto& created : out)
            {
                destroy_texture(created);
            }
            return {};
        }
        out.push_back(tex);
    }

    vkResetCommandBuffer(impl_->cmd_buf, 0);
    auto cbbi = vk_detail::vk_init<VkCommandBufferBeginInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO);
    cbbi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(impl_->cmd_buf, &cbbi);

    // Prepare all glyphs for every requested size level BEFORE entering dynamic rendering.
    for (float sz : font_sizes_px)
    {
        impl_->atlas.prepare_glyphs(impl_->cmd_buf, dl, sz);
    }

    std::vector<VkImage> images;
    images.reserve(out.size());
    for (const auto& tex : out)
    {
        images.push_back(tex.image);
    }

    vk_detail::cmd_transition_images(impl_->cmd_buf, images, VK_IMAGE_LAYOUT_UNDEFINED,
                                     VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_NONE,
                                     VK_ACCESS_2_NONE, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                                     VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);

    for (size_t i = 0; i < out.size(); ++i)
    {
        DirectDrawTarget dt{};
        dt.color_view = out[i].view;
        dt.target_width = out[i].width;
        dt.target_height = out[i].height;
        dt.begin_end_rendering = true;
        dt.clear_target = true;
        dt.options = base_opt;
        dt.options.font_size_px = font_sizes_px[i];
        impl_->record_draw_internal(impl_->cmd_buf, dl, dt);
    }

    vk_detail::cmd_transition_images(
        impl_->cmd_buf, images, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
        VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);

    vkEndCommandBuffer(impl_->cmd_buf);
    impl_->submit_and_wait();
    return out;
}

void VulkanRenderer::destroy_texture(EquationTexture& tex)
{
    if (!impl_ || tex.internal_handle == 0)
    {
        return;
    }
    auto it = impl_->textures.find(tex.internal_handle);
    if (it != impl_->textures.end())
    {
        if (it->second.view != VK_NULL_HANDLE)
        {
            vkDestroyImageView(impl_->device, it->second.view, nullptr);
        }
        if (it->second.image != VK_NULL_HANDLE)
        {
            vkDestroyImage(impl_->device, it->second.image, nullptr);
        }
        impl_->mem_pool.free(it->second.mem);
        impl_->textures.erase(it);
    }
    tex = EquationTexture{};
}

ImageRGBA VulkanRenderer::readback_rgba(const EquationTexture& tex)
{
    ImageRGBA img;
    if (!is_initialized() || tex.image == VK_NULL_HANDLE || tex.width == 0 || tex.height == 0)
    {
        return img;
    }

    const VkDeviceSize byte_size = static_cast<VkDeviceSize>(tex.width) * static_cast<VkDeviceSize>(tex.height) * 4ull;
    auto bci = vk_detail::vk_init<VkBufferCreateInfo>(VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO);
    bci.size = byte_size;
    bci.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    VkBuffer read_buf = VK_NULL_HANDLE;
    if (vkCreateBuffer(impl_->device, &bci, nullptr, &read_buf) != VK_SUCCESS)
    {
        return img;
    }
    VkMemoryRequirements reqs{};
    vkGetBufferMemoryRequirements(impl_->device, read_buf, &reqs);
    vk_detail::MemoryAllocation mem{};
    if (!impl_->mem_pool.allocate(reqs, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, mem,
                                  /*force_dedicated=*/true))
    {
        vkDestroyBuffer(impl_->device, read_buf, nullptr);
        return img;
    }
    vkBindBufferMemory(impl_->device, read_buf, mem.memory, mem.offset);

    vkResetCommandBuffer(impl_->cmd_buf, 0);
    auto cbbi = vk_detail::vk_init<VkCommandBufferBeginInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO);
    cbbi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(impl_->cmd_buf, &cbbi);

    vk_detail::cmd_transition_image(impl_->cmd_buf, tex.image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                                    VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                                    VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, VK_PIPELINE_STAGE_2_TRANSFER_BIT,
                                    VK_ACCESS_2_TRANSFER_READ_BIT);

    VkBufferImageCopy region{};
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageExtent = {tex.width, tex.height, 1};
    vkCmdCopyImageToBuffer(impl_->cmd_buf, tex.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, read_buf, 1, &region);

    vk_detail::cmd_transition_image(impl_->cmd_buf, tex.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_TRANSFER_BIT,
                                    VK_ACCESS_2_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                                    VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);

    vkEndCommandBuffer(impl_->cmd_buf);
    impl_->submit_and_wait();

    void* mapped = nullptr;
    if (vkMapMemory(impl_->device, mem.memory, mem.offset, byte_size, 0, &mapped) == VK_SUCCESS)
    {
        img.width = tex.width;
        img.height = tex.height;
        img.pixels.resize(static_cast<size_t>(byte_size));
        std::memcpy(img.pixels.data(), mapped, static_cast<size_t>(byte_size));
        vkUnmapMemory(impl_->device, mem.memory);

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

    vkDestroyBuffer(impl_->device, read_buf, nullptr);
    impl_->mem_pool.free(mem);
    return img;
}

std::string VulkanRenderer::device_name() const
{
    return impl_ ? impl_->device_name : std::string{};
}

uint32_t VulkanRenderer::validation_error_count() const
{
    return impl_ ? impl_->validation_errors.load(std::memory_order_relaxed) : 0u;
}

} // namespace fex
