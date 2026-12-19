// Minimal terminal handling: raw mode, size, key decoding (POSIX only).
#pragma once

#include <string>

namespace term
{

bool is_tty_in();
bool is_tty_out();
int width();
int height();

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
