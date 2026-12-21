// Minimal terminal handling: raw mode, size, key decoding (POSIX terminals and the Windows console).
#pragma once

#include <string>

namespace term
{

bool is_tty_in();
bool is_tty_out();
int width();
int height();

// Lets the terminal show UTF-8 text and escape sequences printed with printf or write() until it is
// destroyed. POSIX terminals do so anyway; the Windows console has to be told.
class OutputMode
{
  public:
    OutputMode();
    ~OutputMode();
    OutputMode(const OutputMode&) = delete;
    OutputMode& operator=(const OutputMode&) = delete;

  private:
    [[maybe_unused]] unsigned long saved_mode_ = 0;
    [[maybe_unused]] unsigned int saved_code_page_ = 0;
};

class RawMode
{
  public:
    RawMode();
    ~RawMode();
    RawMode(const RawMode&) = delete;
    RawMode& operator=(const RawMode&) = delete;
    bool ok() const
    {
        return ok_;
    }

  private:
    bool ok_ = false;
};

enum class KeyType
{
    Char, // text holds one UTF-8 character
    Enter,
    Tab,
    BackTab,
    Backspace,
    Delete,
    Escape,
    Left,
    Right,
    Up,
    Down,
    Home,
    End,
    PageUp,
    PageDown,
    Paste, // text holds the pasted text
    Eof,
    None
};

struct Key
{
    KeyType type = KeyType::None;
    std::string text;
    bool ctrl = false; // Ctrl+letter: text holds the lower case letter
    bool alt = false;
};

// Blocks until a key is available (raw mode must be active).
Key read_key();

void write(const std::string& s);

} // namespace term
