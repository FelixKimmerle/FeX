// Shared CLI helpers for font loading, output sizing/saving, and benchmarking.
#pragma once

#include "font.hpp"
#include "layout.hpp"
#include "render.hpp"

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fex
{
#ifdef FEX_WITH_VULKAN
class VulkanRenderer;
#endif
} // namespace fex

namespace fex::cli
{

// "32,64,128"; empty if anything in it is not a positive number.
std::vector<float> parse_sizes_list(std::string_view sv);
std::string make_sized_path(const std::string& base_path, float sz);
bool ends_with_ci(std::string_view s, std::string_view suffix);
// An image or document format that FeX cannot write.
bool has_unsupported_extension(std::string_view path);

// Resolves `font_path` (auto-detecting if empty) and loads the font into `font`.
bool load_font_or_default(std::string& font_path, MathFont& font, std::string* err);

struct SaveResult
{
    bool ok = false;
    std::vector<std::string> written_files;
    std::string error;
};

#ifdef FEX_WITH_VULKAN
SaveResult save_equation_outputs(const DrawList& dl, const MathFont& font, const std::string& backend,
                                 const std::string& output_path, std::span<const float> sizes, const RenderOptions& opt,
                                 VulkanRenderer* vk_opt = nullptr, bool validate = false);

void run_equation_benchmark(std::string_view expr, bool use_latex, const MathFont& font, const LayoutOptions& lopt,
                            const RenderOptions& ropt, const DrawList& dl, int iterations,
                            VulkanRenderer* vk_opt = nullptr, bool validate = false);
#else
SaveResult save_equation_outputs(const DrawList& dl, const MathFont& font, const std::string& backend,
                                 const std::string& output_path, std::span<const float> sizes,
                                 const RenderOptions& opt);

void run_equation_benchmark(std::string_view expr, bool use_latex, const MathFont& font, const LayoutOptions& lopt,
                            const RenderOptions& ropt, const DrawList& dl, int iterations);
#endif

} // namespace fex::cli
