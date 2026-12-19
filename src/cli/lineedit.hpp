// Single line editor with an insert mode and a Helix-like normal mode.
#pragma once

#include "terminal.hpp"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace edit
{

enum class Mode
{
    Insert,
    Normal,
    Select
};

struct Callbacks
{
    // Colors a line: returns one ANSI color code (e.g. "33") per byte, "" for default.
    std::function<std::vector<std::string>(const std::string&)> highlight;
    // Text shown dimmed below the line while typing (live result), nullopt for none.
    std::function<std::optional<std::string>(const std::string&)> preview;
    // Completion candidates for an identifier prefix.
    std::function<std::vector<std::string>(const std::string&)> complete;
    // Whether a completed name is a function (an opening parenthesis is added).
    std::function<bool(const std::string&)> is_function;
    // names of the ':' commands, and those whose argument is a file name
    std::vector<std::string> commands;
    std::vector<std::string> file_commands;
};

class LineEditor
{
  public:
    explicit LineEditor(Callbacks cb);

    // Reads one line. nullopt on Ctrl-D / end of input.
    std::optional<std::string> read(const std::string& prompt_insert, const std::string& prompt_normal);

    void add_history(const std::string& line);
    const std::vector<std::string>& history() const
    {
        return history_;
    }
    void load_history(const std::string& path);
    void save_history_line(const std::string& path, const std::string& line);
    bool color = true;
    bool start_in_normal = false;

  private:
    struct Snapshot
    {
        std::string text;
        std::size_t head;
        std::size_t anchor;
    };

    void render();
    void finish_render();
    bool handle_insert(const term::Key& k);
    bool handle_normal(const term::Key& k);

    // positions are byte offsets at UTF-8 character boundaries
    std::size_t next_char(std::size_t p) const;
    std::size_t prev_char(std::size_t p) const;
    std::size_t char_count(std::size_t from, std::size_t to) const;
    std::size_t sel_begin() const;
    std::size_t sel_end() const; // exclusive
    void collapse();
    void set_head(std::size_t p, bool extend);
    void insert_text(const std::string& s);
    void erase(std::size_t b, std::size_t e);
    void push_undo();
    void undo();
    void redo();
    // prefix_search: only entries starting with the text before the cursor (default: in
    // insert mode yes, in normal mode no)
    void history_move(int dir, int prefix_search = -1);
    void complete();
    // inserts the completion of `prefix` (the text before the cursor) from candidates
    void apply_completion(const std::string& prefix, std::vector<std::string> candidates, bool add_paren);
    void enter_insert(std::size_t at);
    void enter_normal();
    bool find_pair(std::size_t pos, char open, char close, std::size_t& b, std::size_t& e) const;
    void increment_number(long long delta);

    // word motions (helix style: w selects to the next word start)
    std::size_t word_end(std::size_t p, bool big) const;
    std::size_t next_word_start(std::size_t p, bool big) const;
    std::size_t prev_word_start(std::size_t p, bool big) const;

    Callbacks cb_;
    std::string text_;
    std::size_t head_ = 0;
    std::size_t anchor_ = 0;
    Mode mode_ = Mode::Insert;
    std::string prompt_insert_;
    std::string prompt_normal_;
    std::string message_; // shown instead of the preview once (completion lists)
    std::string yank_;
    std::vector<Snapshot> undo_;
    std::vector<Snapshot> redo_;
    std::vector<std::string> history_;
    std::size_t hist_pos_ = 0;
    std::string hist_prefix_;
    std::string hist_saved_;
    std::size_t scroll_ = 0; // first visible character
    int count_ = 0;          // numeric prefix in normal mode
    std::string pending_;    // multi key commands: g, m, mi, ma, ms, f, t, r, ...
    bool rendered_preview_ = false;
    bool eof_ = false;
    bool select_extend() const
    {
        return mode_ == Mode::Select;
    }
};

} // namespace edit
