#include "init_sequence.h"

#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <doctest/doctest.h>

namespace netbell {
namespace {

struct Command {
    std::vector<int> bytes;
    int wait_ms = 0;
    bool operator==(const Command &) const = default;
};

std::vector<Command> documented_sequence() {
    std::ifstream file(DOCS_DIR "/display.md");
    std::string line;
    while (std::getline(file, line) && line != "```text") {}

    std::vector<Command> commands;
    const std::string wait = "# wait ";
    while (std::getline(file, line) && line != "```") {
        if (line.starts_with(wait)) {
            commands.back().wait_ms = std::stoi(line.substr(wait.size()));
            continue;
        }
        Command command;
        std::istringstream bytes(line.substr(0, line.find('#')));
        for (std::string byte; bytes >> byte;) command.bytes.push_back(std::stoi(byte, nullptr, 16));
        commands.push_back(command);
    }
    return commands;
}

std::vector<Command> sequence_in_code() {
    std::vector<Command> commands;
    for (const LcdCommand &command : kInitSequence) {
        Command &copy = commands.emplace_back(Command{{command.code}, command.wait_ms});
        copy.bytes.insert(copy.bytes.end(), command.parameters, command.parameters + command.parameter_count);
    }
    return commands;
}

TEST_CASE("the LCD gets exactly the init sequence of docs/display.md") {
    const auto documented = documented_sequence();
    REQUIRE(documented.size() == 39);
    CHECK(sequence_in_code() == documented);
}

}  // namespace
}  // namespace netbell
