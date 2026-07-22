#pragma once
#include <string>
#include <cstdint>
#include <stdexcept>

namespace sys_mon::cli {

enum class Mode { Snapshot, Json, Watch, Gui };
enum class Category { All, Hardware, System, Glm, Kimi };

struct Args {
    Mode     mode       = Mode::Snapshot;
    Category category   = Category::All;
    int      top_n      = 10;
    int      interval   = 1;
    bool     list_ports = false;
    bool     help       = false;
};

struct ParseError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

Args parseArgs(int argc, char* argv[]);

} // namespace sys_mon::cli
