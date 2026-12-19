// Interactive Helix-style REPL for live equation previewing and export.
#pragma once

#include "font.hpp"
#include "render.hpp"

#include <string>

namespace fex::cli
{

struct ReplOptions
{
    std::string font_path;
    std::string backend;
    bool latex = false;
    bool inline_style = false;
    bool validate = false;
    RenderOptions render{};
};

// Launches the Helix-style interactive CLI REPL with live status and Braille preview.
int run_repl(MathFont& font, ReplOptions opt);

} // namespace fex::cli
