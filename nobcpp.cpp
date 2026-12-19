// Build script for FeX, see https://github.com/FelixKimmerle/nobcpp
//
//     c++ -std=c++20 -o nobcpp nobcpp.cpp   # once, rebuilds itself afterwards
//     ./nobcpp release                      # build/release/fex
//     ./nobcpp run tests                    # unit + Vulkan validation tests
//     ./nobcpp --no-vulkan run tests        # core-only tests
#include "nobcpp.hpp"

#include "fex_build.hpp"

int main(int argc, char** argv)
{
    nob::rebuild_self(__FILE__, argc, argv, {"nobcpp.hpp", "fex_build.hpp"});

    nob::Build b(argc, argv);
    b.flags.std = 20;
    b.flags.warnings = nob::Warnings::Extra;

    auto fex = add_fex(b.scope("."));

    auto cli = b.executable("fex", "src/cli");
    cli->link(fex.core);
    if (fex.vulkan)
    {
        cli->link(fex.vulkan);
    }

    auto tests = b.executable("tests", "tests");
    tests->add_source("src/cli/term_preview.cpp");
    tests->include_dir("src/cli", /*is_public=*/false);
    tests->link(fex.core);
    if (fex.vulkan)
    {
        tests->link(fex.vulkan);
    }

    return b.run();
}
