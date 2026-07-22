#include "cli/args.hpp"

namespace sys_mon::cli {

Args parseArgs(int argc, char* argv[]) {
    Args args;
    for (int i = 1; i < argc; ++i) {
        std::string token(argv[i]);

        if (token == "-h" || token == "--help" || token == "help") {
            args.help = true;
            return args;
        } else if (token == "--json") {
            args.mode = Mode::Json;
        } else if (token == "--watch") {
            args.mode = Mode::Watch;
        } else if (token == "--gui") {
            args.mode = Mode::Gui;
        } else if (token == "--interval") {
            if (i + 1 >= argc) {
                throw ParseError("--interval requires a value");
            }
            args.interval = std::stoi(argv[++i]);
        } else if (token == "--top") {
            if (i + 1 >= argc) {
                throw ParseError("--top requires a value");
            }
            args.top_n = std::stoi(argv[++i]);
        } else if (token == "--list-ports") {
            args.list_ports = true;
        } else if (token == "hardware") {
            args.category = Category::Hardware;
        } else if (token == "system") {
            args.category = Category::System;
        } else if (token == "glm") {
            args.category = Category::Glm;
        } else if (token == "kimi") {
            args.category = Category::Kimi;
        } else if (token.rfind("--", 0) == 0) {
            throw ParseError("unknown flag: " + token);
        } else {
            throw ParseError("unexpected argument: " + token);
        }
    }
    return args;
}

} // namespace sys_mon::cli
