#include "lineedit.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <utility>

namespace edit
{

namespace
{

bool is_cont(unsigned char c)
{
    return (c & 0xC0) == 0x80;
}

// 0 whitespace, 1 word, 2 punctuation
int category(const std::string& s, std::size_t p, bool big)
{
    if (p >= s.size())
    {
        return 0;
    }
    auto c = static_cast<unsigned char>(s[p]);
    if (std::isspace(c))
    {
        return 0;
    }
    if (big)
    {
        return 1;
    }
    if (std::isalnum(c) || c == '_' || c == '\'' || c == '.' || c >= 0x80)
    {
        return 1;
    }
    return 2;
}

std::size_t visible_width(const std::string& s)
{
    std::size_t w = 0;
    bool esc = false;
    for (unsigned char c : s)
    {
        if (esc)
        {
            if (c >= 0x40 && c <= 0x7e && c != '[')
            {
                esc = false;
            }
            continue;
        }
        if (c == 27)
        {
            esc = true;
            continue;
        }
        if (!is_cont(c))
        {
            ++w;
        }
    }
    return w;
}

bool is_open(char c)
{
    return c == '(' || c == '[' || c == '{';
}

bool is_close(char c)
{
    return c == ')' || c == ']' || c == '}';
}

char partner(char c)
{
    switch (c)
    {
    case '(':
        return ')';
    case ')':
        return '(';
    case '[':
        return ']';
    case ']':
        return '[';
    case '{':
        return '}';
    case '}':
        return '{';
    default:
        return c;
    }
}

// a bracket key in m-commands may be given as any of its two characters
bool pair_for(const std::string& key, char& open, char& close)
{
    if (key.size() != 1)
    {
        return false;
    }
    char c = key[0];
    if (is_open(c))
    {
        open = c;
        close = partner(c);
        return true;
    }
    if (is_close(c))
    {
        open = partner(c);
        close = c;
        return true;
    }
    if (c == '"' || c == '|')
    {
        open = close = c;
        return true;
    }
    return false;
}

// Pasted text with several lines becomes one line: every line trimmed, joined by one space.
std::string join_lines(const std::string& text)
{
    std::string out;
    std::size_t start = 0;
    while (start <= text.size())
    {
        std::size_t end = text.find('\n', start);
        if (end == std::string::npos)
        {
            end = text.size();
        }
        std::string line = text.substr(start, end - start);
        for (char& c : line)
        {
            if (c == '\t' || c == '\r')
            {
                c = ' ';
            }
        }
        std::size_t b = line.find_first_not_of(' ');
        std::size_t e = line.find_last_not_of(' ');
        if (b != std::string::npos)
        {
            out += (out.empty() ? "" : " ") + line.substr(b, e - b + 1);
        }
        start = end + 1;
    }
    return out;
}

} // namespace

LineEditor::LineEditor(Callbacks cb) : cb_(std::move(cb))
{
}

void LineEditor::load_history(const std::string& path)
{
    std::ifstream in(path);
    std::string line;
    while (std::getline(in, line))
    {
        if (!line.empty())
        {
            history_.push_back(line);
        }
    }
    if (history_.size() > 2000)
    {
        history_.erase(history_.begin(), history_.end() - 2000);
    }
}

void LineEditor::save_history_line(const std::string& path, const std::string& line)
{
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(path).parent_path(), ec);
    std::ofstream out(path, std::ios::app);
    out << line << "\n";
}

void LineEditor::add_history(const std::string& line)
{
    if (line.empty() || (!history_.empty() && history_.back() == line))
    {
        return;
    }
    history_.push_back(line);
}

std::size_t LineEditor::next_char(std::size_t p) const
{
    if (p >= text_.size())
    {
        return text_.size();
    }
    ++p;
    while (p < text_.size() && is_cont(static_cast<unsigned char>(text_[p])))
    {
        ++p;
    }
    return p;
}

std::size_t LineEditor::prev_char(std::size_t p) const
{
    if (p == 0)
    {
        return 0;
    }
    --p;
    while (p > 0 && is_cont(static_cast<unsigned char>(text_[p])))
    {
        --p;
    }
    return p;
}

std::size_t LineEditor::char_count(std::size_t from, std::size_t to) const
{
    std::size_t n = 0;
    for (std::size_t i = from; i < to && i < text_.size(); ++i)
    {
        if (!is_cont(static_cast<unsigned char>(text_[i])))
        {
            ++n;
        }
    }
    return n;
}

std::size_t LineEditor::sel_begin() const
{
    return std::min(head_, anchor_);
}

std::size_t LineEditor::sel_end() const
{
    if (mode_ == Mode::Insert)
    {
        return std::max(head_, anchor_);
    }
    return next_char(std::max(head_, anchor_));
}

void LineEditor::collapse()
{
    anchor_ = head_;
}

void LineEditor::set_head(std::size_t p, bool extend)
{
    head_ = p;
    if (mode_ != Mode::Insert && !text_.empty() && head_ >= text_.size())
    {
        head_ = prev_char(text_.size());
    }
    if (!extend)
    {
        anchor_ = head_;
    }
}

void LineEditor::push_undo()
{
    if (!undo_.empty() && undo_.back().text == text_)
    {
        return;
    }
    undo_.push_back({text_, head_, anchor_});
    if (undo_.size() > 200)
    {
        undo_.erase(undo_.begin());
    }
    redo_.clear();
}

void LineEditor::undo()
{
    while (!undo_.empty() && undo_.back().text == text_)
    {
        undo_.pop_back();
    }
    if (undo_.empty())
    {
        message_ = "already at the oldest change";
        return;
    }
    redo_.push_back({text_, head_, anchor_});
    Snapshot s = undo_.back();
    undo_.pop_back();
    text_ = s.text;
    head_ = std::min(s.head, text_.empty() ? 0 : prev_char(text_.size()));
    anchor_ = std::min(s.anchor, head_);
}

void LineEditor::redo()
{
    if (redo_.empty())
    {
        message_ = "already at the newest change";
        return;
    }
    undo_.push_back({text_, head_, anchor_});
    Snapshot s = redo_.back();
    redo_.pop_back();
    text_ = s.text;
    head_ = std::min(s.head, text_.empty() ? 0 : prev_char(text_.size()));
    anchor_ = head_;
}

void LineEditor::insert_text(const std::string& s)
{
    text_.insert(head_, s);
    head_ += s.size();
    anchor_ = head_;
}

void LineEditor::erase(std::size_t b, std::size_t e)
{
    if (e > text_.size())
    {
        e = text_.size();
    }
    if (b >= e)
    {
        return;
    }
    text_.erase(b, e - b);
    head_ = b;
    anchor_ = b;
}

void LineEditor::enter_insert(std::size_t at)
{
    push_undo();
    mode_ = Mode::Insert;
    head_ = std::min(at, text_.size());
    anchor_ = head_;
}

void LineEditor::enter_normal()
{
    mode_ = Mode::Normal;
    // like helix: the cursor ends up on the character before the insert position
    if (head_ > 0 && head_ >= text_.size())
    {
        head_ = prev_char(text_.size());
    }
    anchor_ = head_;
    count_ = 0;
    pending_.clear();
}

std::size_t LineEditor::word_end(std::size_t p, bool big) const
{
    // skip whitespace, then to the last char of the word / punctuation run
    while (p < text_.size() && category(text_, p, big) == 0)
    {
        p = next_char(p);
    }
    if (p >= text_.size())
    {
        return text_.empty() ? 0 : prev_char(text_.size());
    }
    int c = category(text_, p, big);
    std::size_t q = p;
    while (true)
    {
        std::size_t n = next_char(q);
        if (n >= text_.size() || category(text_, n, big) != c)
        {
            return q;
        }
        q = n;
    }
}

std::size_t LineEditor::next_word_start(std::size_t p, bool big) const
{
    if (p >= text_.size())
    {
        return text_.size();
    }
    int c = category(text_, p, big);
    while (p < text_.size() && category(text_, p, big) == c && c != 0)
    {
        p = next_char(p);
    }
    while (p < text_.size() && category(text_, p, big) == 0)
    {
        p = next_char(p);
    }
    return p;
}

std::size_t LineEditor::prev_word_start(std::size_t p, bool big) const
{
    while (p > 0 && category(text_, prev_char(p), big) == 0)
    {
        p = prev_char(p);
    }
    if (p == 0)
    {
        return 0;
    }
    p = prev_char(p);
    int c = category(text_, p, big);
    while (p > 0 && category(text_, prev_char(p), big) == c)
    {
        p = prev_char(p);
    }
    return p;
}

bool LineEditor::find_pair(std::size_t pos, char open, char close, std::size_t& b, std::size_t& e) const
{
    if (open == close)
    {
        // quotes: nearest one to the left and to the right
        std::size_t l = text_.rfind(open, pos);
        if (l == std::string::npos)
        {
            return false;
        }
        std::size_t r = text_.find(close, std::max(pos, l + 1));
        if (r == std::string::npos || r == l)
        {
            return false;
        }
        b = l;
        e = r;
        return true;
    }
    // walk left to the unmatched opening bracket
    int depth = 0;
    std::size_t i = std::min(pos, text_.size() == 0 ? 0 : text_.size() - 1);
    if (text_.empty())
    {
        return false;
    }
    if (text_[i] == close)
    {
        depth = 1;
        if (i == 0)
        {
            return false;
        }
        --i;
    }
    while (true)
    {
        char c = text_[i];
        if (c == close)
        {
            ++depth;
        }
        else if (c == open)
        {
            if (depth == 0)
            {
                break;
            }
            --depth;
        }
        if (i == 0)
        {
            return false;
        }
        --i;
    }
    b = i;
    depth = 0;
    for (std::size_t j = i + 1; j < text_.size(); ++j)
    {
        if (text_[j] == open)
        {
            ++depth;
        }
        else if (text_[j] == close)
        {
            if (depth == 0)
            {
                e = j;
                return true;
            }
            --depth;
        }
    }
    return false;
}

void LineEditor::increment_number(long long delta)
{
    // number under or after the cursor
    std::size_t p = head_;
    while (p < text_.size() && !std::isdigit(static_cast<unsigned char>(text_[p])))
    {
        ++p;
    }
    if (p >= text_.size())
    {
        message_ = "no number under or after the cursor";
        return;
    }
    std::size_t b = p;
    while (b > 0 && std::isdigit(static_cast<unsigned char>(text_[b - 1])))
    {
        --b;
    }
    std::size_t e = p;
    while (e < text_.size() && std::isdigit(static_cast<unsigned char>(text_[e])))
    {
        ++e;
    }
    bool negative = b > 0 && text_[b - 1] == '-' && (b < 2 || !std::isalnum(static_cast<unsigned char>(text_[b - 2])));
    if (negative)
    {
        --b;
    }
    if (e - b > 18)
    {
        message_ = "number too long";
        return;
    }
    long long v = std::stoll(text_.substr(b, e - b));
    v += delta;
    push_undo();
    std::string s = std::to_string(v);
    text_.replace(b, e - b, s);
    head_ = b + s.size() - 1;
    anchor_ = head_;
}

void LineEditor::history_move(int dir, int prefix_search)
{
    if (history_.empty())
    {
        return;
    }
    if (hist_pos_ >= history_.size())
    {
        hist_saved_ = text_;
        bool use_prefix = prefix_search < 0 ? mode_ == Mode::Insert : prefix_search > 0;
        // the text before the cursor; in normal mode the cursor character belongs to it
        std::size_t end = mode_ == Mode::Insert ? head_ : next_char(head_);
        hist_prefix_ = use_prefix ? text_.substr(0, std::min(end, text_.size())) : std::string();
        hist_pos_ = history_.size();
    }
    std::size_t p = hist_pos_;
    while (true)
    {
        if (dir < 0)
        {
            if (p == 0)
            {
                return;
            }
            --p;
        }
        else
        {
            ++p;
            if (p >= history_.size())
            {
                hist_pos_ = history_.size();
                text_ = hist_saved_;
                head_ = mode_ == Mode::Insert ? text_.size() : (text_.empty() ? 0 : prev_char(text_.size()));
                anchor_ = head_;
                return;
            }
        }
        if (history_[p].rfind(hist_prefix_, 0) == 0 && history_[p] != text_)
        {
            break;
        }
    }
    hist_pos_ = p;
    text_ = history_[p];
    head_ = mode_ == Mode::Insert ? text_.size() : (text_.empty() ? 0 : prev_char(text_.size()));
    anchor_ = head_;
}

void LineEditor::complete()
{
    // ':' command lines: command names, file names or names without '('
    std::size_t first = text_.find_first_not_of(' ');
    if (first != std::string::npos && text_[first] == ':' && head_ > first)
    {
        std::size_t word = text_.rfind(' ', head_ - 1);
        word = word == std::string::npos || word < first ? first + 1 : word + 1;
        std::string prefix = text_.substr(word, head_ - word);
        if (word == first + 1)
        {
            std::vector<std::string> c;
            for (const auto& n : cb_.commands)
            {
                if (n.rfind(prefix, 0) == 0)
                {
                    c.push_back(n);
                }
            }
            apply_completion(prefix, c, false);
            return;
        }
        std::size_t cmd_end = text_.find(' ', first);
        std::string cmd = text_.substr(first + 1, cmd_end - first - 1);
        if (std::find(cb_.file_commands.begin(), cb_.file_commands.end(), cmd) != cb_.file_commands.end())
        {
            // file names: directory part + entries starting with the rest
            std::size_t slash = prefix.rfind('/');
            std::string dir = slash == std::string::npos ? "" : prefix.substr(0, slash + 1);
            std::string base = slash == std::string::npos ? prefix : prefix.substr(slash + 1);
            std::vector<std::string> c;
            std::error_code ec;
            std::string scan = dir.empty() ? "." : dir;
            if (!dir.empty() && dir[0] == '~')
            {
                const char* home = std::getenv("HOME");
                if (!home)
                {
                    home = std::getenv("USERPROFILE"); // Windows
                }
                if (home)
                {
                    scan = home + dir.substr(1);
                }
            }
            for (const auto& entry : std::filesystem::directory_iterator(scan, ec))
            {
                std::string name = entry.path().filename().string();
                if (name.rfind(base, 0) != 0 || (name[0] == '.' && (base.empty() || base[0] != '.')))
                {
                    continue;
                }
                c.push_back(dir + name + (entry.is_directory(ec) ? "/" : ""));
            }
            std::sort(c.begin(), c.end());
            apply_completion(prefix, c, false);
            return;
        }
        // :help name and the like: names, without '('
    }
    if (!cb_.complete)
    {
        return;
    }
    std::size_t b = head_;
    while (b > 0)
    {
        unsigned char c = static_cast<unsigned char>(text_[b - 1]);
        if (std::isalnum(c) || c == '_')
        {
            --b;
        }
        else
        {
            break;
        }
    }
    std::string prefix = text_.substr(b, head_ - b);
    if (prefix.empty() || std::isdigit(static_cast<unsigned char>(prefix[0])))
    {
        return;
    }
    bool command_line = first != std::string::npos && text_[first] == ':';
    apply_completion(prefix, cb_.complete(prefix), !command_line);
}

void LineEditor::apply_completion(const std::string& prefix, std::vector<std::string> c, bool add_paren)
{
    if (c.empty())
    {
        message_ = "no completion for '" + prefix + "'";
        return;
    }
    // common prefix
    std::string common = c[0];
    for (const auto& s : c)
    {
        std::size_t i = 0;
        while (i < common.size() && i < s.size() && common[i] == s[i])
        {
            ++i;
        }
        common.resize(i);
    }
    if (c.size() == 1)
    {
        std::string add = c[0].substr(prefix.size());
        bool fn = add_paren && cb_.is_function && cb_.is_function(c[0]);
        if (fn && (head_ >= text_.size() || text_[head_] != '('))
        {
            add += "(";
        }
        insert_text(add);
        return;
    }
    if (common.size() > prefix.size())
    {
        insert_text(common.substr(prefix.size()));
        return;
    }
    std::string list;
    for (const auto& s : c)
    {
        list += (list.empty() ? "" : "  ") + s;
    }
    message_ = list;
}

// =========================================================================================
// rendering
// =========================================================================================

void LineEditor::render()
{
    int width = term::width();
    const std::string& prompt = mode_ == Mode::Insert ? prompt_insert_ : prompt_normal_;
    std::size_t pw = visible_width(prompt);
    std::size_t avail = width > static_cast<int>(pw) + 4 ? static_cast<std::size_t>(width) - pw - 1 : 10;
    // character starts
    std::vector<std::size_t> starts;
    for (std::size_t i = 0; i < text_.size(); i = next_char(i))
    {
        starts.push_back(i);
    }
    std::size_t nchars = starts.size();
    std::size_t ci = char_count(0, head_);
    if (ci < scroll_)
    {
        scroll_ = ci;
    }
    if (ci >= scroll_ + avail)
    {
        scroll_ = ci - avail + 1;
    }
    if (nchars < avail)
    {
        scroll_ = 0;
    }
    std::vector<std::string> colors;
    if (color && cb_.highlight)
    {
        colors = cb_.highlight(text_);
    }
    // matching bracket of the one at (or just before) the cursor
    std::size_t m1 = std::string::npos;
    std::size_t m2 = std::string::npos;
    {
        std::size_t p = head_;
        if (mode_ == Mode::Insert && p > 0 && (p >= text_.size() || (!is_open(text_[p]) && !is_close(text_[p]))))
        {
            p = p - 1;
        }
        if (p < text_.size() && (is_open(text_[p]) || is_close(text_[p])))
        {
            char c = text_[p];
            int depth = 0;
            if (is_open(c))
            {
                for (std::size_t j = p; j < text_.size(); ++j)
                {
                    depth += text_[j] == c ? 1 : (text_[j] == partner(c) ? -1 : 0);
                    if (depth == 0)
                    {
                        m1 = p;
                        m2 = j;
                        break;
                    }
                }
            }
            else
            {
                for (std::size_t j = p + 1; j-- > 0;)
                {
                    depth += text_[j] == c ? 1 : (text_[j] == partner(c) ? -1 : 0);
                    if (depth == 0)
                    {
                        m1 = j;
                        m2 = p;
                        break;
                    }
                }
            }
        }
    }
    std::string out = "\r";
    out += mode_ == Mode::Insert ? "\x1b[6 q" : "\x1b[2 q";
    out += prompt;
    std::size_t sb = sel_begin();
    std::size_t se = sel_end();
    bool show_sel = mode_ != Mode::Insert && se > sb + (next_char(sb) - sb) - 0 && !text_.empty();
    // a one character selection is just the cursor (block), only highlight longer ones
    show_sel = mode_ != Mode::Insert && char_count(sb, se) > 1;
    std::string current;
    for (std::size_t k = scroll_; k < nchars && k < scroll_ + avail; ++k)
    {
        std::size_t b = starts[k];
        std::size_t e = k + 1 < nchars ? starts[k + 1] : text_.size();
        std::string code;
        if (color)
        {
            if (b < colors.size() && !colors[b].empty())
            {
                code = colors[b];
            }
            if (b == m1 || b == m2)
            {
                code += std::string(code.empty() ? "" : ";") + "1;4";
            }
            if (show_sel && b >= sb && b < se)
            {
                code += std::string(code.empty() ? "" : ";") + "7";
            }
        }
        if (code != current)
        {
            out += "\x1b[0m";
            if (!code.empty())
            {
                out += "\x1b[" + code + "m";
            }
            current = code;
        }
        out += text_.substr(b, e - b);
    }
    out += "\x1b[0m\x1b[K";
    // second line: message or live preview
    std::string below;
    bool below_is_message = false;
    if (!message_.empty())
    {
        below = message_;
        below_is_message = true;
    }
    else if (hist_pos_ < history_.size())
    {
        below = "history " + std::to_string(hist_pos_ + 1) + "/" + std::to_string(history_.size()) +
                (mode_ == Mode::Insert ? "  ·  ↓ or Ctrl-j back to your line" : "  ·  j / Ctrl-j back to your line");
        if (!hist_prefix_.empty())
        {
            below += "  ·  matching \"" + hist_prefix_ + "\"";
        }
        below_is_message = true;
    }
    else if (cb_.preview && !text_.empty() && text_[0] != ':')
    {
        auto p = cb_.preview(text_);
        if (p)
        {
            below = "= " + *p;
        }
    }
    out += "\x1b[J";
    if (!below.empty())
    {
        // truncate to the terminal width
        std::size_t maxw = static_cast<std::size_t>(std::max(width - 3, 10));
        std::string t;
        std::size_t w = 0;
        for (std::size_t i = 0; i < below.size(); ++i)
        {
            unsigned char c = static_cast<unsigned char>(below[i]);
            if (!is_cont(c))
            {
                if (w >= maxw)
                {
                    t += "…";
                    break;
                }
                ++w;
            }
            t += below[i];
        }
        out += "\r\n  ";
        out += color ? (below_is_message ? "\x1b[33m" : "\x1b[2m") : "";
        out += t;
        out += color ? "\x1b[0m" : "";
        out += "\x1b[1A";
        rendered_preview_ = true;
    }
    std::size_t col = pw + (ci - scroll_);
    out += "\r";
    if (col > 0)
    {
        out += "\x1b[" + std::to_string(col) + "C";
    }
    term::write(out);
}

void LineEditor::finish_render()
{
    message_.clear();
    auto saved = cb_.preview;
    cb_.preview = nullptr;
    Mode m = mode_;
    mode_ = Mode::Insert; // no selection highlight in the scrollback
    head_ = text_.size();
    render();
    mode_ = m;
    cb_.preview = saved;
    term::write("\x1b[J\r\n");
}

// =========================================================================================
// key handling
// =========================================================================================

bool LineEditor::handle_insert(const term::Key& k)
{
    using term::KeyType;
    switch (k.type)
    {
    case KeyType::Enter:
        return true;
    case KeyType::Escape:
        enter_normal();
        return false;
    case KeyType::Left:
        if (k.ctrl)
        {
            head_ = prev_word_start(head_, false);
        }
        else
        {
            head_ = prev_char(head_);
        }
        anchor_ = head_;
        return false;
    case KeyType::Right:
        if (k.ctrl)
        {
            head_ = std::min(next_word_start(head_, false), text_.size());
        }
        else
        {
            head_ = next_char(head_);
        }
        anchor_ = head_;
        return false;
    case KeyType::Home:
        head_ = anchor_ = 0;
        return false;
    case KeyType::End:
        head_ = anchor_ = text_.size();
        return false;
    case KeyType::Up:
        history_move(-1);
        return false;
    case KeyType::Down:
        history_move(1);
        return false;
    case KeyType::Backspace:
        if (k.alt)
        {
            erase(prev_word_start(head_, false), head_);
        }
        else if (head_ > 0)
        {
            erase(prev_char(head_), head_);
        }
        return false;
    case KeyType::Delete:
        erase(head_, next_char(head_));
        return false;
    case KeyType::Tab:
        complete();
        return false;
    case KeyType::Paste: {
        insert_text(join_lines(k.text));
        return false;
    }
    case KeyType::Char:
        break;
    default:
        return false;
    }
    if (k.ctrl)
    {
        char c = k.text.empty() ? 0 : k.text[0];
        switch (c)
        {
        case 'a':
            head_ = anchor_ = 0;
            break;
        case 'e':
            head_ = anchor_ = text_.size();
            break;
        case 'b':
            head_ = anchor_ = prev_char(head_);
            break;
        case 'f':
            head_ = anchor_ = next_char(head_);
            break;
        case 'w':
            erase(prev_word_start(head_, false), head_);
            break;
        case 'u':
            erase(0, head_);
            break;
        case 'k':
        case 'j':
            // prefix search in the history, on the home row
            history_move(c == 'k' ? -1 : 1, 1);
            break;
        case 'h':
            if (head_ > 0)
            {
                erase(prev_char(head_), head_);
            }
            break;
        case 'd':
            if (text_.empty())
            {
                eof_ = true;
                return true;
            }
            erase(head_, next_char(head_));
            break;
        case 'c':
            if (text_.empty())
            {
                message_ = "press Ctrl-D or type :q to quit";
            }
            push_undo();
            text_.clear();
            head_ = anchor_ = 0;
            break;
        case 'l':
            term::write("\x1b[H\x1b[2J");
            break;
        case 'p':
            history_move(-1);
            break;
        case 'n':
            history_move(1);
            break;
        case 'x':
            complete();
            break;
        default:
            break;
        }
        return false;
    }
    if (k.alt)
    {
        char c = k.text.empty() ? 0 : k.text[0];
        if (c == 'k' || c == 'j')
        {
            // prefix search on the home row (Ctrl-j is Enter in terminals)
            history_move(c == 'k' ? -1 : 1, 1);
            return false;
        }
        if (c == 'b')
        {
            head_ = anchor_ = prev_word_start(head_, false);
        }
        else if (c == 'f')
        {
            head_ = anchor_ = std::min(next_word_start(head_, false), text_.size());
        }
        else if (c == 'd')
        {
            erase(head_, std::min(next_word_start(head_, false), text_.size()));
        }
        return false;
    }
    insert_text(k.text);
    return false;
}

bool LineEditor::handle_normal(const term::Key& k)
{
    using term::KeyType;
    bool extend = select_extend();
    int count = std::max(count_, 1);
    auto reset = [&]()
    {
        count_ = 0;
        pending_.clear();
    };
    std::string ch = k.type == KeyType::Char && !k.ctrl && !k.alt ? k.text : "";
    // ---- multi key commands
    if (!pending_.empty())
    {
        std::string p = pending_;
        if (k.type == KeyType::Escape)
        {
            reset();
            return false;
        }
        if (ch.empty())
        {
            reset();
            return false;
        }
        reset();
        if (p == "g")
        {
            if (ch == "h")
            {
                set_head(0, extend);
            }
            else if (ch == "l")
            {
                set_head(text_.empty() ? 0 : prev_char(text_.size()), extend);
            }
            else if (ch == "s")
            {
                std::size_t q = 0;
                while (q < text_.size() && text_[q] == ' ')
                {
                    ++q;
                }
                set_head(q, extend);
            }
            else if (ch == "g")
            {
                for (int i = 0; i < 100000 && hist_pos_ > 0; ++i)
                {
                    history_move(-1);
                    if (hist_pos_ == 0)
                    {
                        break;
                    }
                }
            }
            else if (ch == "e")
            {
                while (hist_pos_ < history_.size())
                {
                    history_move(1);
                }
            }
            return false;
        }
        if (p == "f" || p == "t" || p == "F" || p == "T")
        {
            std::size_t from = head_;
            for (int i = 0; i < count; ++i)
            {
                std::size_t pos = std::string::npos;
                if (p == "f" || p == "t")
                {
                    pos = text_.find(ch, next_char(from) + (p == "t" && i > 0 ? 1 : 0));
                }
                else if (from > 0)
                {
                    pos = text_.rfind(ch, prev_char(from) - (p == "T" && i > 0 ? 1 : 0));
                }
                if (pos == std::string::npos)
                {
                    break;
                }
                from = pos;
            }
            if (from != head_)
            {
                std::size_t target = from;
                if (p == "t")
                {
                    target = prev_char(from);
                }
                else if (p == "T")
                {
                    target = next_char(from);
                }
                std::size_t a = head_;
                set_head(target, true);
                if (!extend)
                {
                    anchor_ = a;
                }
            }
            return false;
        }
        if (p == "r")
        {
            push_undo();
            std::size_t b = sel_begin();
            std::size_t e = sel_end();
            std::size_t n = char_count(b, e);
            std::string rep;
            for (std::size_t i = 0; i < n; ++i)
            {
                rep += ch;
            }
            text_.replace(b, e - b, rep);
            anchor_ = b;
            head_ = b + rep.size() - ch.size();
            return false;
        }
        if (p == "m")
        {
            if (ch == "m")
            {
                if (head_ < text_.size() && (is_open(text_[head_]) || is_close(text_[head_])))
                {
                    char c = text_[head_];
                    std::size_t b = 0, e = 0;
                    char open = is_open(c) ? c : partner(c);
                    if (find_pair(head_, open, partner(open), b, e))
                    {
                        set_head(head_ == b ? e : b, extend);
                    }
                }
                return false;
            }
            if (ch == "i" || ch == "a" || ch == "s" || ch == "d" || ch == "r")
            {
                pending_ = "m" + ch;
            }
            return false;
        }
        if (p == "mi" || p == "ma")
        {
            if (ch == "w")
            {
                // word under the cursor
                int c = category(text_, head_, false);
                std::size_t b = head_, e = head_;
                while (b > 0 && category(text_, prev_char(b), false) == c)
                {
                    b = prev_char(b);
                }
                while (next_char(e) < text_.size() && category(text_, next_char(e), false) == c)
                {
                    e = next_char(e);
                }
                anchor_ = b;
                head_ = e;
                return false;
            }
            char open = 0, close = 0;
            if (!pair_for(ch, open, close))
            {
                message_ = "unknown pair '" + ch + "'";
                return false;
            }
            std::size_t b = 0, e = 0;
            if (!find_pair(head_, open, close, b, e))
            {
                message_ = std::string("no surrounding ") + open + close;
                return false;
            }
            if (p == "mi")
            {
                if (e == b + 1)
                {
                    return false;
                }
                anchor_ = b + 1;
                head_ = prev_char(e);
            }
            else
            {
                anchor_ = b;
                head_ = e;
            }
            return false;
        }
        if (p == "ms")
        {
            char open = 0, close = 0;
            if (!pair_for(ch, open, close))
            {
                message_ = "unknown pair '" + ch + "'";
                return false;
            }
            push_undo();
            std::size_t b = sel_begin();
            std::size_t e = sel_end();
            text_.insert(e, 1, close);
            text_.insert(b, 1, open);
            anchor_ = b;
            head_ = e + 1;
            return false;
        }
        if (p == "md" || p == "mr")
        {
            char open = 0, close = 0;
            if (!pair_for(ch, open, close))
            {
                message_ = "unknown pair '" + ch + "'";
                return false;
            }
            std::size_t b = 0, e = 0;
            if (!find_pair(head_, open, close, b, e))
            {
                message_ = std::string("no surrounding ") + open + close;
                return false;
            }
            if (p == "mr")
            {
                pending_ = "mr" + std::to_string(b) + ":" + std::to_string(e);
                return false;
            }
            push_undo();
            text_.erase(e, 1);
            text_.erase(b, 1);
            head_ = anchor_ = std::min(b, text_.empty() ? 0 : prev_char(text_.size()));
            return false;
        }
        if (p.rfind("mr", 0) == 0 && p.size() > 2)
        {
            std::size_t colon = p.find(':');
            std::size_t b = std::stoul(p.substr(2, colon - 2));
            std::size_t e = std::stoul(p.substr(colon + 1));
            char open = 0, close = 0;
            if (!pair_for(ch, open, close))
            {
                return false;
            }
            push_undo();
            text_[b] = open;
            text_[e] = close;
            return false;
        }
        return false;
    }
    // ---- counts
    if (ch.size() == 1 && std::isdigit(static_cast<unsigned char>(ch[0])) && (ch != "0" || count_ > 0))
    {
        count_ = std::min(count_ * 10 + (ch[0] - '0'), 10000);
        return false;
    }
    if (k.type == KeyType::Enter)
    {
        reset();
        return true;
    }
    if (k.type == KeyType::Escape)
    {
        if (mode_ == Mode::Select)
        {
            mode_ = Mode::Normal;
        }
        collapse();
        reset();
        return false;
    }
    if (k.ctrl)
    {
        char c = k.text.empty() ? 0 : k.text[0];
        reset();
        switch (c)
        {
        case 'c':
            push_undo();
            text_.clear();
            head_ = anchor_ = 0;
            mode_ = Mode::Insert;
            break;
        case 'd':
            if (text_.empty())
            {
                eof_ = true;
                return true;
            }
            break;
        case 'a':
            increment_number(count);
            break;
        case 'x':
            increment_number(-count);
            break;
        case 'r':
            redo();
            break;
        case 'k':
        case 'j':
            for (int i = 0; i < count; ++i)
            {
                history_move(c == 'k' ? -1 : 1, 1);
            }
            break;
        case 'l':
            term::write("\x1b[H\x1b[2J");
            break;
        default:
            break;
        }
        return false;
    }
    if (k.alt)
    {
        reset();
        if (ch.empty() && k.type == KeyType::Char)
        {
            ch = k.text;
        }
        if (k.text == "k" || k.text == "j")
        {
            for (int i = 0; i < count; ++i)
            {
                history_move(k.text == "k" ? -1 : 1, 1);
            }
            return false;
        }
        if (k.text == ";")
        {
            std::swap(anchor_, head_);
        }
        else if (k.text == "`")
        {
            push_undo();
            for (std::size_t i = sel_begin(); i < sel_end(); ++i)
            {
                text_[i] = static_cast<char>(std::toupper(static_cast<unsigned char>(text_[i])));
            }
        }
        else if (k.text == "d")
        {
            push_undo();
            erase(sel_begin(), sel_end());
            set_head(head_, false);
        }
        else if (k.text == "c")
        {
            erase(sel_begin(), sel_end());
            enter_insert(head_);
        }
        return false;
    }
    // ---- keys without text
    switch (k.type)
    {
    case KeyType::Left:
    case KeyType::Backspace:
        ch = "h";
        break;
    case KeyType::Right:
        ch = "l";
        break;
    case KeyType::Up:
        ch = "k";
        break;
    case KeyType::Down:
        ch = "j";
        break;
    case KeyType::Home:
        set_head(0, extend);
        reset();
        return false;
    case KeyType::End:
        set_head(text_.empty() ? 0 : prev_char(text_.size()), extend);
        reset();
        return false;
    case KeyType::Delete:
        ch = "d";
        break;
    case KeyType::Paste: {
        push_undo();
        std::string t = join_lines(k.text);
        text_.insert(text_.empty() ? 0 : sel_end(), t);
        reset();
        return false;
    }
    default:
        break;
    }
    if (ch.empty())
    {
        reset();
        return false;
    }
    std::string motion_word;
    if (ch == "g" || ch == "f" || ch == "t" || ch == "F" || ch == "T" || ch == "r" || ch == "m")
    {
        pending_ = ch;
        return false;
    }
    reset();
    if (ch == "h")
    {
        std::size_t p = head_;
        for (int i = 0; i < count; ++i)
        {
            p = prev_char(p);
        }
        set_head(p, extend);
    }
    else if (ch == "l")
    {
        std::size_t p = head_;
        for (int i = 0; i < count; ++i)
        {
            if (next_char(p) < text_.size())
            {
                p = next_char(p);
            }
        }
        set_head(p, extend);
    }
    else if (ch == "w" || ch == "W" || ch == "e" || ch == "E" || ch == "b" || ch == "B")
    {
        bool big = ch == "W" || ch == "E" || ch == "B";
        if (text_.empty())
        {
            return false;
        }
        std::size_t a = head_;
        std::size_t h = head_;
        for (int i = 0; i < count; ++i)
        {
            if (ch == "w" || ch == "W" || ch == "e" || ch == "E")
            {
                // start after a word boundary
                std::size_t n = next_char(h);
                if (n < text_.size() && category(text_, n, big) != category(text_, h, big))
                {
                    h = n;
                }
                a = (i == 0 || extend) ? (extend ? anchor_ : h) : a;
                if (ch == "w" || ch == "W")
                {
                    std::size_t s = next_word_start(h, big);
                    h = s >= text_.size() ? prev_char(text_.size()) : prev_char(s);
                }
                else
                {
                    h = word_end(h, big);
                }
            }
            else
            {
                if (h > 0 && category(text_, prev_char(h), big) != category(text_, h, big))
                {
                    h = prev_char(h);
                }
                a = (i == 0 || extend) ? (extend ? anchor_ : h) : a;
                h = prev_word_start(next_char(h), big);
            }
        }
        head_ = h;
        anchor_ = extend ? anchor_ : a;
    }
    else if (ch == "x" || ch == "%")
    {
        if (!text_.empty())
        {
            anchor_ = 0;
            head_ = prev_char(text_.size());
        }
    }
    else if (ch == ";")
    {
        collapse();
    }
    else if (ch == "v")
    {
        mode_ = mode_ == Mode::Select ? Mode::Normal : Mode::Select;
    }
    else if (ch == "d" || ch == "c")
    {
        if (!text_.empty())
        {
            push_undo();
            yank_ = text_.substr(sel_begin(), sel_end() - sel_begin());
            erase(sel_begin(), sel_end());
        }
        if (ch == "c")
        {
            mode_ = Mode::Insert;
            enter_insert(head_);
        }
        else
        {
            if (mode_ == Mode::Select)
            {
                mode_ = Mode::Normal;
            }
            set_head(head_, false);
        }
    }
    else if (ch == "y")
    {
        yank_ = text_.substr(sel_begin(), sel_end() - sel_begin());
        message_ = "yanked " + std::to_string(char_count(sel_begin(), sel_end())) + " characters";
    }
    else if (ch == "p" || ch == "P")
    {
        if (!yank_.empty())
        {
            push_undo();
            std::size_t at = ch == "p" ? (text_.empty() ? 0 : sel_end()) : sel_begin();
            std::string t;
            for (int i = 0; i < count; ++i)
            {
                t += yank_;
            }
            text_.insert(at, t);
            anchor_ = at;
            head_ = prev_char(at + t.size());
        }
    }
    else if (ch == "R")
    {
        if (!yank_.empty() && !text_.empty())
        {
            push_undo();
            std::size_t b = sel_begin();
            text_.replace(b, sel_end() - b, yank_);
            anchor_ = b;
            head_ = prev_char(b + yank_.size());
        }
    }
    else if (ch == "i")
    {
        enter_insert(sel_begin());
    }
    else if (ch == "a")
    {
        enter_insert(text_.empty() ? 0 : sel_end());
    }
    else if (ch == "I")
    {
        enter_insert(0);
    }
    else if (ch == "A")
    {
        enter_insert(text_.size());
    }
    else if (ch == "u")
    {
        for (int i = 0; i < count; ++i)
        {
            undo();
        }
    }
    else if (ch == "U")
    {
        for (int i = 0; i < count; ++i)
        {
            redo();
        }
    }
    else if (ch == "~" || ch == "`")
    {
        push_undo();
        for (std::size_t i = sel_begin(); i < sel_end(); ++i)
        {
            auto c = static_cast<unsigned char>(text_[i]);
            if (ch == "`")
            {
                text_[i] = static_cast<char>(std::tolower(c));
            }
            else
            {
                text_[i] = static_cast<char>(std::isupper(c) ? std::tolower(c) : std::toupper(c));
            }
        }
    }
    else if (ch == "k")
    {
        for (int i = 0; i < count; ++i)
        {
            history_move(-1);
        }
    }
    else if (ch == "j")
    {
        for (int i = 0; i < count; ++i)
        {
            history_move(1);
        }
    }
    else if (ch == ":")
    {
        push_undo();
        text_ = ":";
        mode_ = Mode::Insert;
        head_ = anchor_ = text_.size();
    }
    else if (ch == "o" || ch == "O")
    {
        // single line: open = append at the end / beginning
        enter_insert(ch == "o" ? text_.size() : 0);
    }
    return false;
}

std::optional<std::string> LineEditor::read(const std::string& prompt_insert, const std::string& prompt_normal)
{
    prompt_insert_ = prompt_insert;
    prompt_normal_ = prompt_normal;
    text_.clear();
    head_ = anchor_ = 0;
    scroll_ = 0;
    undo_.clear();
    redo_.clear();
    hist_pos_ = history_.size();
    mode_ = start_in_normal ? Mode::Normal : Mode::Insert;
    count_ = 0;
    pending_.clear();
    eof_ = false;
    term::RawMode raw;
    if (!raw.ok())
    {
        return std::nullopt;
    }
    render();
    while (true)
    {
        term::Key k = term::read_key();
        if (k.type == term::KeyType::Eof)
        {
            term::write("\r\n\x1b[0 q");
            return std::nullopt;
        }
        message_.clear();
        bool done = mode_ == Mode::Insert ? handle_insert(k) : handle_normal(k);
        if (done)
        {
            if (eof_)
            {
                message_.clear();
                text_.clear();
                finish_render();
                term::write("\x1b[0 q");
                return std::nullopt;
            }
            finish_render();
            term::write("\x1b[0 q");
            return text_;
        }
        if (mode_ != Mode::Insert && !text_.empty() && head_ >= text_.size())
        {
            head_ = prev_char(text_.size());
            anchor_ = std::min(anchor_, head_);
        }
        render();
    }
}

} // namespace edit
