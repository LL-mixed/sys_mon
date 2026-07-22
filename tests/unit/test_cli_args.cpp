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
