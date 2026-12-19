#pragma once

#include "nobcpp.hpp"

#include <memory>
#include <string>
#include <vector>

struct FexTargets
{
    std::shared_ptr<nob::Target> core;
    std::shared_ptr<nob::Target> vulkan; // null when built with --no-vulkan or without vulkan pkg-config
};

inline FexTargets add_fex(nob::Scope s)
{
    nob::Build& b = s.build();
    const auto gen_dir = b.output_dir() / "generated";

    auto stb_src = b.fetch("stb", {.git = "https://github.com/nothings/stb"});
    auto stb = b.header_lib("stb", stb_src->dir(), /*system=*/true);

    auto core = s.static_lib("fex_core", "src/core");
    core->include_dir("src/core", /*is_public=*/true);
    core->link(stb);
    if (!nob::target_windows)
    {
        core->link_lib("m");
    }

    const bool want_embed_font =
        b.flag("embed-font", true, "fetch and embed DejaVuMathTeXGyre.ttf as default math font");
    if (want_embed_font)
    {
        auto font_src = b.fetch("dejavu-fonts", {.url = "https://github.com/dejavu-fonts/dejavu-fonts/releases/"
                                                        "download/version_2_37/dejavu-fonts-ttf-2.37.zip"});

        const auto staged_ttf = gen_dir / "DejaVuMathTeXGyre.ttf";
        const auto font_inc = gen_dir / "fex_default_font.inc";
        auto font_stage = b.custom("fex_font_stage");
        font_stage->add_copy(font_src->dir() / "ttf/DejaVuMathTeXGyre.ttf", staged_ttf);

        const auto bin2inc_src = s.path("tools/bin2inc.cpp");
        const auto bin2inc_exe = gen_dir / (nob::target_windows ? "fex_bin2inc.exe" : "fex_bin2inc");
        const auto& tc = b.toolchain();
        std::vector<std::string> build_tool_cmd = tc.cxx;
        build_tool_cmd.insert(build_tool_cmd.end(), tc.extra_flags.begin(), tc.extra_flags.end());
        if (tc.msvc_like())
        {
            const auto tool_obj = gen_dir / "fex_bin2inc.obj";
            build_tool_cmd.insert(build_tool_cmd.end(), {"/nologo", "/EHsc", "/std:c++20", "/O2", bin2inc_src.string(),
                                                         "/Fo" + tool_obj.string(), "/Fe" + bin2inc_exe.string()});
        }
        else
        {
            build_tool_cmd.insert(build_tool_cmd.end(),
                                  {"-std=c++20", "-O2", bin2inc_src.string(), "-o", bin2inc_exe.string()});
        }

        auto font_embed = b.custom("fex_font_embed");
        font_embed->link(font_stage);
        font_embed->add_command(std::move(build_tool_cmd), {bin2inc_src}, {bin2inc_exe});
        font_embed->add_command({bin2inc_exe.string(), staged_ttf.string(), font_inc.string()},
                                {bin2inc_exe, staged_ttf}, {font_inc});

        core->link(font_embed);
        core->add_include_dir(gen_dir, /*is_public=*/false, /*system=*/false);
        core->define("FEX_EMBED_FONT=1", /*is_public=*/true);
    }

    FexTargets out{core, nullptr};

    const bool want_vulkan = b.flag("vulkan", true, "build Vulkan 1.3 offscreen renderer");
    if (want_vulkan && b.has_pkg_config("vulkan"))
    {
        auto vk_pkg = b.pkg_config("vulkan");
        auto vulkan = s.static_lib("fex_vulkan", "src/vulkan");
        vulkan->include_dir("src/vulkan", /*is_public=*/true);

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

        vulkan->add_include_dir(gen_dir, /*is_public=*/false, /*system=*/false);
        vulkan->link(core);
        vulkan->link(vk_pkg);
        vulkan->define("FEX_WITH_VULKAN=1", /*is_public=*/true);
        out.vulkan = vulkan;
    }

    return out;
}
