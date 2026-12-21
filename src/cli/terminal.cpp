#include "terminal.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <deque>
#else
#include <poll.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

#include <cerrno>
#endif

#include <cstdlib>

namespace term
{

// Each platform provides read_byte() and the functions up to write(). Both deliver keys as the byte
// sequences of a VT terminal, which read_key() decodes.

#ifdef _WIN32

namespace
{

DWORD g_saved_input_mode = 0;
std::deque<unsigned char> g_input; // UTF-8 bytes of keys already taken from the console
wchar_t g_high_surrogate = 0;

HANDLE console_in()
{
    return GetStdHandle(STD_INPUT_HANDLE);
}

HANDLE console_out()
{
    return GetStdHandle(STD_OUTPUT_HANDLE);
}

void queue_utf16(wchar_t unit)
{
    wchar_t units[2] = {unit, 0};
    int count = 1;
    if (IS_HIGH_SURROGATE(unit))
    {
        g_high_surrogate = unit;
        return;
    }
    if (IS_LOW_SURROGATE(unit))
    {
        units[0] = g_high_surrogate;
        units[1] = unit;
        count = 2;
    }
    char utf8[4];
    const int bytes = WideCharToMultiByte(CP_UTF8, 0, units, count, utf8, sizeof(utf8), nullptr, nullptr);
    g_input.insert(g_input.end(), utf8, utf8 + bytes);
}

// Consoles without ENABLE_VIRTUAL_TERMINAL_INPUT (older Windows, Wine) report special keys only by code.
void queue_special_key(const KEY_EVENT_RECORD& key)
{
    if (key.wVirtualKeyCode == VK_ESCAPE)
    {
        g_input.push_back(27);
        return;
    }
    struct SpecialKey
    {
        WORD code;
        const char* parameter; // before the modifier
        char final;
    };
    static constexpr SpecialKey kKeys[] = {
        {VK_UP, "1", 'A'},  {VK_DOWN, "1", 'B'},   {VK_RIGHT, "1", 'C'}, {VK_LEFT, "1", 'D'}, {VK_HOME, "1", 'H'},
        {VK_END, "1", 'F'}, {VK_DELETE, "3", '~'}, {VK_PRIOR, "5", '~'}, {VK_NEXT, "6", '~'},
    };
    for (const auto& k : kKeys)
    {
        if (k.code == key.wVirtualKeyCode)
        {
            const bool ctrl = (key.dwControlKeyState & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) != 0;
            const bool alt = (key.dwControlKeyState & (LEFT_ALT_PRESSED | RIGHT_ALT_PRESSED)) != 0;
            std::string sequence = std::string("\x1b[") + (ctrl || alt || k.final == '~' ? k.parameter : "");
            sequence += ctrl ? ";5" : alt ? ";3" : "";
            sequence += k.final;
            g_input.insert(g_input.end(), sequence.begin(), sequence.end());
        }
    }
}

bool read_byte(unsigned char& c, int timeout_ms)
{
    const ULONGLONG start = GetTickCount64();
    while (g_input.empty())
    {
        if (timeout_ms >= 0)
        {
            const ULONGLONG elapsed = GetTickCount64() - start;
            const DWORD left = elapsed < ULONGLONG(timeout_ms) ? DWORD(ULONGLONG(timeout_ms) - elapsed) : 0;
            if (WaitForSingleObject(console_in(), left) != WAIT_OBJECT_0)
            {
                return false;
            }
        }
        // Mouse, focus and resize events arrive here too; only pressed keys that produce text matter.
        INPUT_RECORD record{};
        DWORD count = 0;
        if (!ReadConsoleInputW(console_in(), &record, 1, &count) || count == 0)
        {
            return false;
        }
        const KEY_EVENT_RECORD& key = record.Event.KeyEvent;
        // A character typed as Alt + digits arrives when Alt is released.
        const bool pressed = key.bKeyDown || key.wVirtualKeyCode == VK_MENU;
        if (record.EventType == KEY_EVENT && pressed && key.uChar.UnicodeChar != 0)
        {
            // Alt + key is ESC, key. AltGr types a character and reports itself as right Alt.
            const bool alt = key.bKeyDown && (key.dwControlKeyState & LEFT_ALT_PRESSED) != 0;
            for (WORD i = 0; i < key.wRepeatCount; ++i)
            {
                if (alt)
                {
                    g_input.push_back(27);
                }
                queue_utf16(key.uChar.UnicodeChar);
            }
        }
        else if (record.EventType == KEY_EVENT && key.bKeyDown)
        {
            queue_special_key(key);
        }
    }
    c = g_input.front();
    g_input.pop_front();
    return true;
}

bool window_size(int& columns, int& rows)
{
    CONSOLE_SCREEN_BUFFER_INFO info{};
    if (!GetConsoleScreenBufferInfo(console_out(), &info))
    {
        return false;
    }
    columns = info.srWindow.Right - info.srWindow.Left + 1;
    rows = info.srWindow.Bottom - info.srWindow.Top + 1;
    return columns > 0 && rows > 0;
}

} // namespace

bool is_tty_in()
{
    DWORD mode = 0;
    return GetConsoleMode(console_in(), &mode) != 0;
}

bool is_tty_out()
{
    DWORD mode = 0;
    return GetConsoleMode(console_out(), &mode) != 0;
}

OutputMode::OutputMode()
{
    saved_code_page_ = GetConsoleOutputCP();
    SetConsoleOutputCP(CP_UTF8);
    DWORD mode = 0;
    if (GetConsoleMode(console_out(), &mode))
    {
        saved_mode_ = mode;
        SetConsoleMode(console_out(), mode | ENABLE_PROCESSED_OUTPUT | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
    }
}

OutputMode::~OutputMode()
{
    if (saved_mode_ != 0)
    {
        SetConsoleMode(console_out(), saved_mode_);
    }
    SetConsoleOutputCP(saved_code_page_);
}

RawMode::RawMode()
{
    if (!GetConsoleMode(console_in(), &g_saved_input_mode))
    {
        return;
    }
    // No line editing, echo, Ctrl-C handling or mouse selection; arrow keys and the like as escape sequences.
    ok_ = SetConsoleMode(console_in(), ENABLE_EXTENDED_FLAGS | ENABLE_VIRTUAL_TERMINAL_INPUT) != 0;
    if (ok_)
    {
        write("\x1b[?2004h"); // bracketed paste
    }
}

RawMode::~RawMode()
{
    if (ok_)
    {
        write("\x1b[?2004l");
        SetConsoleMode(console_in(), g_saved_input_mode);
    }
}

void write(const std::string& s)
{
    std::size_t off = 0;
    while (off < s.size())
    {
        DWORD written = 0;
        if (!WriteFile(console_out(), s.data() + off, static_cast<DWORD>(s.size() - off), &written, nullptr))
        {
            return;
        }
        off += written;
    }
}

#else

namespace
{

termios g_saved;

bool read_byte(unsigned char& c, int timeout_ms)
{
    if (timeout_ms >= 0)
    {
        pollfd p{STDIN_FILENO, POLLIN, 0};
        int r = poll(&p, 1, timeout_ms);
        if (r <= 0)
        {
            return false;
        }
    }
    while (true)
    {
        ssize_t n = ::read(STDIN_FILENO, &c, 1);
        if (n == 1)
        {
            return true;
        }
        if (n < 0 && errno == EINTR)
        {
            continue;
        }
        return false;
    }
}

bool window_size(int& columns, int& rows)
{
    winsize ws{};
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) != 0 || ws.ws_col == 0 || ws.ws_row == 0)
    {
        return false;
    }
    columns = ws.ws_col;
    rows = ws.ws_row;
    return true;
}

} // namespace

bool is_tty_in()
{
    return isatty(STDIN_FILENO) != 0;
}

bool is_tty_out()
{
    return isatty(STDOUT_FILENO) != 0;
}

OutputMode::OutputMode() = default;

OutputMode::~OutputMode() = default;

RawMode::RawMode()
{
    if (tcgetattr(STDIN_FILENO, &g_saved) != 0)
    {
        return;
    }
    termios raw = g_saved;
    raw.c_iflag &= static_cast<tcflag_t>(~(BRKINT | ICRNL | INPCK | ISTRIP | IXON));
    raw.c_oflag &= static_cast<tcflag_t>(~OPOST);
    raw.c_cflag |= CS8;
    raw.c_lflag &= static_cast<tcflag_t>(~(ECHO | ICANON | IEXTEN | ISIG));
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    ok_ = tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw) == 0;
    if (ok_)
    {
        write("\x1b[?2004h"); // bracketed paste
    }
}

RawMode::~RawMode()
{
    if (ok_)
    {
        write("\x1b[?2004l");
        tcsetattr(STDIN_FILENO, TCSAFLUSH, &g_saved);
    }
}

void write(const std::string& s)
{
    std::size_t off = 0;
    while (off < s.size())
    {
        ssize_t n = ::write(STDOUT_FILENO, s.data() + off, s.size() - off);
        if (n < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            return;
        }
        off += static_cast<std::size_t>(n);
    }
}

#endif

int width()
{
    int columns = 0;
    int rows = 0;
    if (window_size(columns, rows))
    {
        return columns;
    }
    if (const char* c = std::getenv("COLUMNS"))
    {
        const int v = std::atoi(c);
        if (v > 0)
        {
            return v;
        }
    }
    return 80;
}

int height()
{
    int columns = 0;
    int rows = 0;
    return window_size(columns, rows) ? rows : 24;
}

Key read_key()
{
    Key k;
    unsigned char c = 0;
    if (!read_byte(c, -1))
    {
        k.type = KeyType::Eof;
        return k;
    }
    if (c == 27)
    {
        unsigned char n = 0;
        if (!read_byte(n, 30))
        {
            k.type = KeyType::Escape;
            return k;
        }
        if (n == '[' || n == 'O')
        {
            // CSI / SS3 sequence: parameters then a final byte
            std::string params;
            unsigned char f = 0;
            while (read_byte(f, 50))
            {
                if (f >= 0x40 && f <= 0x7e)
                {
                    break;
                }
                params.push_back(static_cast<char>(f));
            }
            bool ctrl = params.find(";5") != std::string::npos;
            bool alt = params.find(";3") != std::string::npos;
            k.ctrl = ctrl;
            k.alt = alt;
            switch (f)
            {
            case 'A':
                k.type = KeyType::Up;
                return k;
            case 'B':
                k.type = KeyType::Down;
                return k;
            case 'C':
                k.type = KeyType::Right;
                return k;
            case 'D':
                k.type = KeyType::Left;
                return k;
            case 'H':
                k.type = KeyType::Home;
                return k;
            case 'F':
                k.type = KeyType::End;
                return k;
            case 'Z':
                k.type = KeyType::BackTab;
                return k;
            case '~':
                if (params == "200")
                {
                    // bracketed paste until ESC [ 201 ~
                    std::string text;
                    unsigned char b = 0;
                    while (read_byte(b, 500))
                    {
                        text.push_back(static_cast<char>(b));
                        if (text.size() >= 6 && text.compare(text.size() - 6, 6, "\x1b[201~") == 0)
                        {
                            text.resize(text.size() - 6);
                            break;
                        }
                    }
                    k.type = KeyType::Paste;
                    k.text = text;
                    return k;
                }
                if (params == "3" || params.rfind("3;", 0) == 0)
                {
                    k.type = KeyType::Delete;
                    return k;
                }
                if (params == "1" || params == "7")
                {
                    k.type = KeyType::Home;
                    return k;
                }
                if (params == "4" || params == "8")
                {
                    k.type = KeyType::End;
                    return k;
                }
                if (params == "5")
                {
                    k.type = KeyType::PageUp;
                    return k;
                }
                if (params == "6")
                {
                    k.type = KeyType::PageDown;
                    return k;
                }
                break;
            default:
                break;
            }
            k.type = KeyType::None;
            return k;
        }
        // Alt + key
        Key inner;
        if (n == 127)
        {
            inner.type = KeyType::Backspace;
        }
        else
        {
            inner.type = KeyType::Char;
            inner.text = std::string(1, static_cast<char>(n));
        }
        inner.alt = true;
        return inner;
    }
    if (c == '\r')
    {
        k.type = KeyType::Enter;
        return k;
    }
    if (c == '\n')
    {
        // raw mode keeps CR and LF apart: Enter sends CR, Ctrl-J sends LF
        k.type = KeyType::Char;
        k.ctrl = true;
        k.text = "j";
        return k;
    }
    if (c == '\t')
    {
        k.type = KeyType::Tab;
        return k;
    }
    if (c == 127 || c == 8)
    {
        k.type = KeyType::Backspace;
        return k;
    }
    if (c < 32)
    {
        k.type = KeyType::Char;
        k.ctrl = true;
        k.text = std::string(1, static_cast<char>('a' + c - 1));
        return k;
    }
    k.type = KeyType::Char;
    k.text.push_back(static_cast<char>(c));
    // rest of a UTF-8 sequence
    int extra = (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : 0;
    for (int i = 0; i < extra; ++i)
    {
        unsigned char b = 0;
        if (!read_byte(b, 50))
        {
            break;
        }
        k.text.push_back(static_cast<char>(b));
    }
    return k;
}

} // namespace term
