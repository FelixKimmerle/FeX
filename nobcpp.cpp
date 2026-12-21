// Build script for FeX, see https://github.com/FelixKimmerle/nobcpp
//
//     c++ -std=c++20 -o nobcpp nobcpp.cpp      # once, rebuilds itself afterwards
//     ./nobcpp release                         # build/release/fex
//     ./nobcpp release --gui run fex_gui       # SDL3 + Dear ImGui example application
//     ./nobcpp run tests                       # unit + Vulkan validation tests
//     ./nobcpp --no-vulkan run tests           # core-only tests
//     ./nobcpp asan run tests                  # with AddressSanitizer + UBSan
//     CXX=clang++ ./nobcpp --fuzz --no-vulkan  # libFuzzer target, see tests/fuzz/fuzz_parsers.cpp
#include "nobcpp.hpp"

#include "fex_build.hpp"

namespace
{

// Windows: embeds the application manifest (UTF-8 arguments and paths, high DPI) into the executable.
void add_windows_manifest(nob::Build& b, const std::shared_ptr<nob::Target>& exe, const std::string& name)
{
    if (!nob::target_windows)
    {
        return;
    }
    const auto& tc = b.toolchain();
    const std::string dir = "packaging/windows";
    const std::string rc = dir + "/app.rc";
    const auto out = b.output_dir() / "generated" / (name + (tc.msvc_like() ? ".res" : "_res.o"));
    if (tc.msvc_like())
    {
        const char* compiler = tc.family == nob::Family::ClangCl ? "llvm-rc" : "rc";
        exe->add_command({compiler, "/nologo", "/i", dir, "/fo", out.string(), rc}, {rc, dir + "/utf8.manifest"},
                         {out});
    }
    else
    {
        exe->add_command({"windres", "--include-dir=" + dir, rc, "-O", "coff", "-o", out.string()},
                         {rc, dir + "/utf8.manifest"}, {out});
    }
    exe->add_object(out);
}

// SDL3, volk and Dear ImGui for the example application. Projects that use FeX bring their own.
std::shared_ptr<nob::Target> add_gui_dependencies(nob::Build& b, const FexTargets& fex)
{
    auto sdl = b.cmake(b.fetch("SDL3", {.git = "https://github.com/libsdl-org/SDL", .ref = "release-3.4.18"}),
                       {.targets = {"SDL3::SDL3-static"},
                        .options = {"SDL_SHARED=OFF", "SDL_STATIC=ON", "SDL_TEST_LIBRARY=OFF", "SDL_AUDIO=OFF"}});

    auto volk_src = b.fetch("volk", {.git = "https://github.com/zeux/volk", .ref = "vulkan-sdk-1.4.363.0"});
    auto volk = b.static_lib("volk");
    volk->add_source("examples/imgui/volk_impl.cpp").system_include_dir(volk_src->dir(), /*public=*/true);
    volk->define("VK_NO_PROTOTYPES", /*public=*/true);
    volk->flags.warnings = nob::Warnings::Off;
    volk->link(fex.vulkan_headers);
    if (!nob::target_windows)
    {
        volk->link_lib("dl");
    }

    auto imgui_src = b.fetch("imgui", {.git = "https://github.com/ocornut/imgui", .ref = "docking"});
    auto imgui = b.static_lib("imgui");
    imgui->add_sources(imgui_src->dir(), /*recursive=*/false)
        .add_source(*imgui_src / "backends/imgui_impl_sdl3.cpp")
        .add_source(*imgui_src / "backends/imgui_impl_vulkan.cpp")
        .add_source(*imgui_src / "misc/cpp/imgui_stdlib.cpp")
        .system_include_dir(imgui_src->dir())
        .system_include_dir(*imgui_src / "backends")
        .system_include_dir(*imgui_src / "misc/cpp");
    imgui->define("IMGUI_IMPL_VULKAN_USE_VOLK", /*public=*/true);
    imgui->flags.warnings = nob::Warnings::Off;
    imgui->flags.opt = nob::Opt::O2;
    imgui->link(sdl).link(volk);
    return imgui;
}

} // namespace

int main(int argc, char** argv)
{
    nob::rebuild_self(__FILE__, argc, argv, {"nobcpp.hpp", "fex_build.hpp"});

    nob::Build b(argc, argv);
    b.flags.std = 20;
    b.flags.warnings = nob::Warnings::Extra;

    if (b.flag("static-runtime", false, "statically link libstdc++ and libgcc on Linux for portable releases") &&
        !nob::target_windows && !nob::target_apple)
    {
        b.flags.link_flags.push_back("-static-libstdc++");
        b.flags.link_flags.push_back("-static-libgcc");
    }

    const bool fuzz = b.flag("fuzz", false, "build the libFuzzer target fuzz_parsers (needs clang)",
                             /*affects_build_dir=*/true);
    if (fuzz)
    {
        b.flags.sanitizers = {"address", "undefined"};
        b.flags.compile_flags.push_back("-fsanitize=fuzzer-no-link");
    }

    const nob::Scope root = b.scope(".");
    auto fex = add_fex(root);

    auto cli = b.executable("fex", "src/cli");
    cli->link(fex.vulkan ? fex.vulkan : fex.core);
    add_windows_manifest(b, cli, "fex");

    auto tests = b.executable("tests");
    tests->add_source("tests/main.cpp");
    tests->add_source("src/cli/term_preview.cpp");
    tests->include_dir("src/cli", /*is_public=*/false);
    tests->link(fex.vulkan ? fex.vulkan : fex.core);

    const bool want_gui = b.flag("gui", false, "build fex_gui, the SDL3 + Dear ImGui example (fetches both)");
    if (want_gui && fex.vulkan)
    {
        auto gui = b.executable("fex_gui", "examples/imgui");
        gui->link(add_fex_imgui(root, fex, add_gui_dependencies(b, fex)));
        add_windows_manifest(b, gui, "fex_gui");
        if (b.toolchain().msvc_like())
        {
            // A GUI program: no console window opens next to it (main() stays the entry point).
            gui->flags.link_flags.push_back("/SUBSYSTEM:WINDOWS");
            gui->flags.link_flags.push_back("/ENTRY:mainCRTStartup");
        }
        else if (nob::target_windows)
        {
            gui->flags.link_flags.push_back("-mwindows");
        }
    }

    if (fuzz)
    {
        auto fuzz_parsers = b.executable("fuzz_parsers", "tests/fuzz");
        fuzz_parsers->link(fex.core);
        fuzz_parsers->flags.link_flags.push_back("-fsanitize=fuzzer");
    }

    return b.run();
}
