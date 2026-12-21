#pragma once

#include "nobcpp.hpp"

#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

struct FexTargets
{
    std::shared_ptr<nob::Target> core;
    std::shared_ptr<nob::Target> vulkan;         // null with --no-vulkan or without a shader compiler
    std::shared_ptr<nob::Target> vulkan_headers; // the pinned Vulkan-Headers, null like `vulkan`
};

// Command that compiles GLSL to a list of SPIR-V words, without input and output; empty if there is no compiler.
inline std::vector<std::string> fex_shader_compiler()
{
    std::vector<std::string> glslc = {"glslc"};
    const char* sdk = std::getenv("VULKAN_SDK");
    if (nob::target_windows && sdk && *sdk)
    {
        glslc.push_back((std::filesystem::path(sdk) / "Bin" / "glslc.exe").string());
    }
    for (const auto& exe : glslc)
    {
        if (nob::run_capture({exe, "--version"}).exit_code == 0)
        {
            return {exe, "-mfmt=num"};
        }
    }
    if (nob::run_capture({"glslangValidator", "--version"}).exit_code == 0)
    {
        return {"glslangValidator", "-V", "-x"};
    }
    return {};
}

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
    else
    {
        core->define("NOMINMAX", /*is_public=*/true);
        core->define("_CRT_SECURE_NO_WARNINGS", /*is_public=*/true);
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

    FexTargets out{core, nullptr, nullptr};

    const bool want_vulkan = b.flag("vulkan", true, "build Vulkan 1.3 offscreen renderer");
    if (want_vulkan)
    {
        const std::vector<std::string> shader_compiler = fex_shader_compiler();
        if (shader_compiler.empty())
        {
            nob::console().warning("FeX: neither glslc nor glslangValidator found, building without Vulkan");
            return out;
        }

        // Headers only: the Vulkan loader is opened at run time (src/vulkan/vk_functions.cpp).
        auto headers_src = b.fetch(
            "Vulkan-Headers", {.git = "https://github.com/KhronosGroup/Vulkan-Headers", .ref = "vulkan-sdk-1.4.363.0"});
        out.vulkan_headers = b.header_lib("vulkan_headers", headers_src->dir() / "include", /*system=*/true);

        auto vulkan = s.static_lib("fex_vulkan", "src/vulkan");
        vulkan->include_dir("src/vulkan", /*is_public=*/true);

        const auto shader_out_dir = gen_dir / "shaders";
        for (const char* name : {"glyph.vert", "glyph.frag", "rule.vert", "rule.frag"})
        {
            const auto shader_in = s.path(std::string("src/vulkan/shaders/") + name);
            const auto spv_inc = shader_out_dir / (std::string(name) + ".spv.inc");
            std::vector<std::string> cmd = shader_compiler;
            cmd.insert(cmd.end(), {shader_in.string(), "-o", spv_inc.string()});
            vulkan->add_command(std::move(cmd), {shader_in}, {spv_inc});
        }

        vulkan->add_include_dir(gen_dir, /*is_public=*/false, /*system=*/false);
        vulkan->link(core);
        vulkan->link(out.vulkan_headers);
        if (!nob::target_windows)
        {
            vulkan->link_lib("dl"); // dlopen (part of libc only since glibc 2.34)
        }
        vulkan->define("VK_NO_PROTOTYPES", /*is_public=*/false);
        vulkan->define("FEX_WITH_VULKAN=1", /*is_public=*/true);
        out.vulkan = vulkan;
    }

    return out;
}

// The Dear ImGui helper (src/imgui). `imgui` is the application's own Dear ImGui target (1.92 or newer).
// `vulkan_backend`: the application renders with imgui_impl_vulkan, whose header `imgui` must export;
// with any other backend the equations are drawn by the CPU rasterizer.
inline std::shared_ptr<nob::Target> add_fex_imgui(nob::Scope s, const FexTargets& fex,
                                                  std::shared_ptr<nob::Target> imgui, bool vulkan_backend = true)
{
    auto lib = s.static_lib("fex_imgui", "src/imgui");
    lib->include_dir("src/imgui", /*is_public=*/true);
    lib->link(fex.core);
    if (vulkan_backend && fex.vulkan)
    {
        lib->link(fex.vulkan);
        lib->define("FEX_IMGUI_VULKAN=1", /*is_public=*/true);
    }
    lib->link(imgui);
    return lib;
}
