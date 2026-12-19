#include "terminal.hpp"

#include <poll.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>

namespace term
{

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

} // namespace

bool is_tty_in()
{
    return isatty(STDIN_FILENO) != 0;
}

bool is_tty_out()
{
    return isatty(STDOUT_FILENO) != 0;
}

int width()
{
    winsize ws{};
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0)
    {
        return ws.ws_col;
    }
    if (const char* c = std::getenv("COLUMNS"))
    {
        int v = std::atoi(c);
        if (v > 0)
        {
            return v;
        }
    }
    return 80;
}

int height()
{
    winsize ws{};
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_row > 0)
    {
        return ws.ws_row;
    }
    return 24;
}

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
