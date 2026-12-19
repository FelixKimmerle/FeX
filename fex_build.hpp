#pragma once

#include "nobcpp.hpp"

#include <memory>
#include <string>

struct FexTargets
{
    std::shared_ptr<nob::Target> core;
    std::shared_ptr<nob::Target> vulkan; // null when built with --no-vulkan or without vulkan pkg-config
};

inline FexTargets add_fex(nob::Scope s)
{
    nob::Build& b = s.build();

    auto stb_src = b.fetch("stb", {.git = "https://github.com/nothings/stb"});
    auto stb = b.header_lib("stb", stb_src->dir(), /*system=*/true);

    auto core = s.static_lib("fex_core", "src/core");
    core->include_dir("src/core", /*is_public=*/true);
    core->link(stb);
    if (!nob::target_windows)
    {
        core->link_lib("m");
    }

    FexTargets out{core, nullptr};

    const bool want_vulkan = b.flag("vulkan", true, "build Vulkan 1.3 offscreen renderer");
    if (want_vulkan && b.has_pkg_config("vulkan"))
    {
        auto vk_pkg = b.pkg_config("vulkan");
        auto vulkan = s.static_lib("fex_vulkan", "src/vulkan");
        vulkan->include_dir("src/vulkan", /*is_public=*/true);

        const auto gen_dir = b.output_dir() / "generated";
        const auto shader_out_dir = gen_dir / "shaders";
        const char* const shaders[] = {
            "glyph.vert",
            "glyph.frag",
            "rule.vert",
            "rule.frag",
        };
        for (const char* name : shaders)
        {
            const auto shader_in = s.path(std::string("src/vulkan/shaders/") + name);
            const auto spv_inc = shader_out_dir / (std::string(name) + ".spv.inc");
            vulkan->add_command({"glslc", "-mfmt=c", shader_in.string(), "-o", spv_inc.string()}, {shader_in},
                                {spv_inc});
        }

        vulkan->include_dir(gen_dir, /*is_public=*/false);
        vulkan->link(core);
        vulkan->link(vk_pkg);
        vulkan->define("FEX_WITH_VULKAN=1", /*is_public=*/true);
        out.vulkan = vulkan;
    }

    return out;
}
