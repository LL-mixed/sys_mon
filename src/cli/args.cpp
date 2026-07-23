#include "cli/args.hpp"

#include "sys_mon/dashboard_layout.hpp"

namespace sys_mon::cli {

namespace {

int parseInteger(const std::string& value, const std::string& option) {
    try {
        std::size_t consumed = 0;
        const int parsed = std::stoi(value, &consumed);
        if (consumed != value.size()) {
            throw ParseError(option + " requires an integer");
        }
        return parsed;
    } catch (const std::invalid_argument&) {
        throw ParseError(option + " requires an integer");
    } catch (const std::out_of_range&) {
        throw ParseError(option + " is out of range");
    }
}

Args parseLayoutArgs(int argc, char* argv[]) {
    Args args;
    args.category = Category::Layout;
    int i = 2;
    if (i < argc && std::string(argv[i]) == "--json") {
        args.mode = Mode::Json;
        ++i;
    }
    if (i >= argc || std::string(argv[i]) == "show") {
        args.layout_action = LayoutAction::Show;
        if (i < argc) ++i;
    } else if (std::string(argv[i]) == "columns") {
        args.layout_action = LayoutAction::Columns;
        if (++i >= argc) throw ParseError("layout columns requires 2 or 3");
        args.layout_columns = parseInteger(argv[i++], "layout columns");
        if (args.layout_columns != 2 && args.layout_columns != 3) {
            throw ParseError("layout columns must be 2 or 3");
        }
    } else if (std::string(argv[i]) == "move") {
        args.layout_action = LayoutAction::Move;
        if (++i >= argc) throw ParseError("layout move requires a card ID");
        args.layout_card = argv[i++];
        while (i < argc) {
            const std::string option(argv[i++]);
            if (option == "--column") {
                if (i >= argc) throw ParseError("--column requires a value");
                args.layout_column = parseInteger(argv[i++], "--column");
            } else if (option == "--index") {
                if (i >= argc) throw ParseError("--index requires a value");
                args.layout_index = parseInteger(argv[i++], "--index");
            } else if (option == "--json") {
                args.mode = Mode::Json;
            } else {
                throw ParseError("unknown layout option: " + option);
            }
        }
        if (args.layout_column < 1) {
            throw ParseError("layout move requires --column N");
        }
        if (args.layout_index < 1) {
            throw ParseError("layout move requires --index N");
        }
    } else if (std::string(argv[i]) == "height") {
        args.layout_action = LayoutAction::Height;
        if (++i >= argc) throw ParseError("layout height requires a card ID");
        args.layout_card = argv[i++];
        if (i >= argc) throw ParseError("layout height requires PX or auto");
        const std::string value(argv[i++]);
        if (value != "auto") {
            args.layout_height = parseInteger(value, "layout height");
            if (args.layout_height < kDashboardCardMinHeight ||
                args.layout_height > kDashboardCardMaxHeight) {
                throw ParseError("layout height must be auto or between " +
                                 std::to_string(kDashboardCardMinHeight) +
                                 " and " +
                                 std::to_string(kDashboardCardMaxHeight));
            }
        }
    } else if (std::string(argv[i]) == "card") {
        args.layout_action = LayoutAction::Card;
        if (++i >= argc) throw ParseError("layout card requires a card ID");
        args.layout_card = argv[i++];
        if (i >= argc) throw ParseError("layout card requires show or hide");
        const std::string visibility(argv[i++]);
        if (visibility == "show") {
            args.layout_visible = true;
        } else if (visibility == "hide") {
            args.layout_visible = false;
        } else {
            throw ParseError("layout card requires show or hide");
        }
    } else if (std::string(argv[i]) == "reset") {
        args.layout_action = LayoutAction::Reset;
        ++i;
    } else if (std::string(argv[i]) == "-h" ||
               std::string(argv[i]) == "--help") {
        args.help = true;
        return args;
    } else {
        throw ParseError("unknown layout action: " + std::string(argv[i]));
    }

    while (i < argc) {
        if (std::string(argv[i]) == "--json") {
            args.mode = Mode::Json;
            ++i;
        } else {
            throw ParseError("unexpected layout argument: " +
                             std::string(argv[i]));
        }
    }
    return args;
}

}  // namespace

Args parseArgs(int argc, char* argv[]) {
    if (argc > 1 && std::string(argv[1]) == "layout") {
        return parseLayoutArgs(argc, argv);
    }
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
