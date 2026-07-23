#pragma once
#include <cstdint>
#include <stdexcept>
#include <string>

namespace sys_mon::cli {

enum class Mode { Snapshot, Json, Watch, Gui };
enum class Category { All, Hardware, System, Glm, Kimi, Layout };
enum class LayoutAction { Show, Columns, Move, Height, Card, Reset };

struct Args {
    Mode     mode       = Mode::Snapshot;
    Category category   = Category::All;
    int      top_n      = 10;
    int      interval   = 1;
    bool     list_ports = false;
    bool     help       = false;
    LayoutAction layout_action = LayoutAction::Show;
    int      layout_columns = 0;
    std::string layout_card;
    int      layout_column = 0;
    int      layout_index = 0;
    int      layout_height = 0;
    bool     layout_visible = true;
};

struct ParseError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

Args parseArgs(int argc, char* argv[]);

} // namespace sys_mon::cli
