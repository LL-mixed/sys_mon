#include <catch2/catch_test_macros.hpp>
#include "cli/args.hpp"

using namespace sys_mon::cli;

TEST_CASE("No args defaults to snapshot all", "[cli_args]") {
    char prog[] = "sys_mon";
    char* argv[] = {prog, nullptr};
    auto args = parseArgs(1, argv);
    REQUIRE(args.mode == Mode::Snapshot);
    REQUIRE(args.category == Category::All);
}

TEST_CASE("json flag sets json mode", "[cli_args]") {
    char prog[] = "sys_mon";
    char flag[] = "--json";
    char* argv[] = {prog, flag, nullptr};
    auto args = parseArgs(2, argv);
    REQUIRE(args.mode == Mode::Json);
}

TEST_CASE("watch flag sets watch mode", "[cli_args]") {
    char prog[] = "sys_mon";
    char flag[] = "--watch";
    char* argv[] = {prog, flag, nullptr};
    auto args = parseArgs(2, argv);
    REQUIRE(args.mode == Mode::Watch);
}

TEST_CASE("watch with interval 2", "[cli_args]") {
    char prog[] = "sys_mon";
    char f1[] = "--watch";
    char f2[] = "--interval";
    char f3[] = "2";
    char* argv[] = {prog, f1, f2, f3, nullptr};
    auto args = parseArgs(4, argv);
    REQUIRE(args.mode == Mode::Watch);
    REQUIRE(args.interval == 2);
}

TEST_CASE("hardware subcommand", "[cli_args]") {
    char prog[] = "sys_mon";
    char sub[] = "hardware";
    char* argv[] = {prog, sub, nullptr};
    auto args = parseArgs(2, argv);
    REQUIRE(args.category == Category::Hardware);
}

TEST_CASE("system subcommand", "[cli_args]") {
    char prog[] = "sys_mon";
    char sub[] = "system";
    char* argv[] = {prog, sub, nullptr};
    auto args = parseArgs(2, argv);
    REQUIRE(args.category == Category::System);
}

TEST_CASE("glm subcommand", "[cli_args][glm]") {
    char prog[] = "sys_mon";
    char sub[] = "glm";
    char flag[] = "--json";
    char* argv[] = {prog, sub, flag, nullptr};
    auto args = parseArgs(3, argv);
    REQUIRE(args.category == Category::Glm);
    REQUIRE(args.mode == Mode::Json);
}

TEST_CASE("kimi subcommand", "[cli_args][kimi]") {
    char prog[] = "sys_mon";
    char sub[] = "kimi";
    char flag[] = "--json";
    char* argv[] = {prog, sub, flag, nullptr};
    auto args = parseArgs(3, argv);
    REQUIRE(args.category == Category::Kimi);
    REQUIRE(args.mode == Mode::Json);
}

TEST_CASE("top flag sets top_n", "[cli_args]") {
    char prog[] = "sys_mon";
    char f1[] = "--top";
    char f2[] = "5";
    char* argv[] = {prog, f1, f2, nullptr};
    auto args = parseArgs(3, argv);
    REQUIRE(args.top_n == 5);
}

TEST_CASE("list-ports flag", "[cli_args]") {
    char prog[] = "sys_mon";
    char flag[] = "--list-ports";
    char* argv[] = {prog, flag, nullptr};
    auto args = parseArgs(2, argv);
    REQUIRE(args.list_ports == true);
}

TEST_CASE("unknown flag throws", "[cli_args]") {
    char prog[] = "sys_mon";
    char flag[] = "--unknown";
    char* argv[] = {prog, flag, nullptr};
    REQUIRE_THROWS_AS(parseArgs(2, argv), ParseError);
}

TEST_CASE("hardware --json combination", "[cli_args]") {
    char prog[] = "sys_mon";
    char sub[] = "hardware";
    char flag[] = "--json";
    char* argv[] = {prog, sub, flag, nullptr};
    auto args = parseArgs(3, argv);
    REQUIRE(args.category == Category::Hardware);
    REQUIRE(args.mode == Mode::Json);
}

TEST_CASE("-h sets help flag", "[cli_args]") {
    char prog[] = "sys_mon";
    char flag[] = "-h";
    char* argv[] = {prog, flag, nullptr};
    auto args = parseArgs(2, argv);
    REQUIRE(args.help == true);
}

TEST_CASE("--help sets help flag", "[cli_args]") {
    char prog[] = "sys_mon";
    char flag[] = "--help";
    char* argv[] = {prog, flag, nullptr};
    auto args = parseArgs(2, argv);
    REQUIRE(args.help == true);
}

TEST_CASE("help subcommand sets help flag", "[cli_args]") {
    char prog[] = "sys_mon";
    char sub[] = "help";
    char* argv[] = {prog, sub, nullptr};
    auto args = parseArgs(2, argv);
    REQUIRE(args.help == true);
}

TEST_CASE("gui flag sets gui mode", "[cli_args]") {
    char prog[] = "sys_mon";
    char flag[] = "--gui";
    char* argv[] = {prog, flag, nullptr};
    auto args = parseArgs(2, argv);
    REQUIRE(args.mode == Mode::Gui);
}

TEST_CASE("layout defaults to show", "[cli_args][layout]") {
    char prog[] = "sys_mon";
    char layout[] = "layout";
    char* argv[] = {prog, layout, nullptr};
    const auto args = parseArgs(2, argv);
    REQUIRE(args.category == Category::Layout);
    REQUIRE(args.layout_action == LayoutAction::Show);
}

TEST_CASE("layout columns accepts two or three", "[cli_args][layout]") {
    char prog[] = "sys_mon";
    char layout[] = "layout";
    char columns[] = "columns";
    char count[] = "3";
    char* argv[] = {prog, layout, columns, count, nullptr};
    const auto args = parseArgs(4, argv);
    REQUIRE(args.layout_action == LayoutAction::Columns);
    REQUIRE(args.layout_columns == 3);
}

TEST_CASE("layout move parses one-based destination", "[cli_args][layout]") {
    char prog[] = "sys_mon";
    char layout[] = "layout";
    char move[] = "move";
    char card[] = "kimi";
    char column[] = "--column";
    char column_value[] = "2";
    char index[] = "--index";
    char index_value[] = "1";
    char json[] = "--json";
    char* argv[] = {prog, layout, move, card, column, column_value,
                    index, index_value, json, nullptr};
    const auto args = parseArgs(9, argv);
    REQUIRE(args.layout_action == LayoutAction::Move);
    REQUIRE(args.layout_card == "kimi");
    REQUIRE(args.layout_column == 2);
    REQUIRE(args.layout_index == 1);
    REQUIRE(args.mode == Mode::Json);
}

TEST_CASE("layout height accepts pixels and automatic sizing",
          "[cli_args][layout]") {
    char prog[] = "sys_mon";
    char layout[] = "layout";
    char height[] = "height";
    char card[] = "kimi";
    char pixels[] = "320";
    char* pixel_argv[] = {prog, layout, height, card, pixels, nullptr};
    const auto sized = parseArgs(5, pixel_argv);
    REQUIRE(sized.layout_action == LayoutAction::Height);
    REQUIRE(sized.layout_card == "kimi");
    REQUIRE(sized.layout_height == 320);

    char automatic[] = "auto";
    char json[] = "--json";
    char* auto_argv[] = {prog, layout, height, card, automatic, json, nullptr};
    const auto cleared = parseArgs(6, auto_argv);
    REQUIRE(cleared.layout_action == LayoutAction::Height);
    REQUIRE(cleared.layout_height == 0);
    REQUIRE(cleared.mode == Mode::Json);
}

TEST_CASE("layout height rejects unsafe values", "[cli_args][layout]") {
    char prog[] = "sys_mon";
    char layout[] = "layout";
    char height[] = "height";
    char card[] = "kimi";
    char pixels[] = "20";
    char* argv[] = {prog, layout, height, card, pixels, nullptr};
    REQUIRE_THROWS_AS(parseArgs(5, argv), ParseError);
}

TEST_CASE("layout card accepts show and hide", "[cli_args][layout]") {
    char prog[] = "sys_mon";
    char layout[] = "layout";
    char card[] = "card";
    char temperature[] = "temperature";
    char hide[] = "hide";
    char* hide_argv[] = {prog, layout, card, temperature, hide, nullptr};
    const auto hidden = parseArgs(5, hide_argv);
    REQUIRE(hidden.layout_action == LayoutAction::Card);
    REQUIRE(hidden.layout_card == "temperature");
    REQUIRE_FALSE(hidden.layout_visible);

    char show[] = "show";
    char* show_argv[] = {prog, layout, card, temperature, show, nullptr};
    const auto visible = parseArgs(5, show_argv);
    REQUIRE(visible.layout_visible);

    char invalid[] = "toggle";
    char* invalid_argv[] = {prog, layout, card, temperature, invalid, nullptr};
    REQUIRE_THROWS_AS(parseArgs(5, invalid_argv), ParseError);
}

TEST_CASE("layout rejects invalid column count", "[cli_args][layout]") {
    char prog[] = "sys_mon";
    char layout[] = "layout";
    char columns[] = "columns";
    char count[] = "4";
    char* argv[] = {prog, layout, columns, count, nullptr};
    REQUIRE_THROWS_AS(parseArgs(4, argv), ParseError);
}
