#include "client/command.h"

#include <sstream>

namespace client {

namespace {

std::vector<std::string> split_words(const std::string& line) {
    std::istringstream iss(line);
    std::vector<std::string> out;
    std::string word;
    while (iss >> word) {
        out.push_back(word);
    }
    return out;
}

bool matches_command(const Command& cmd, const std::string& name) {
    if (cmd.name == name) {
        return true;
    }
    for (const auto& alias : cmd.aliases) {
        if (alias == name) {
            return true;
        }
    }
    return false;
}

}  // namespace

void CommandRegistry::register_command(Command cmd) {
    commands_.push_back(std::move(cmd));
}

bool CommandRegistry::execute_line(const std::string& line, Session& session, Output& output) {
    auto args = split_words(line);
    if (args.empty()) {
        return true;
    }

    const std::string& cmd_name = args[0];
    for (const auto& cmd : commands_) {
        if (matches_command(cmd, cmd_name)) {
            return cmd.handler(session, output, args);
        }
    }

    output.write_line("unknown command: " + cmd_name);
    return true;
}

std::vector<std::string> CommandRegistry::command_names() const {
    std::vector<std::string> out;
    out.reserve(commands_.size());
    for (const auto& cmd : commands_) {
        out.push_back(cmd.name);
        for (const auto& alias : cmd.aliases) {
            out.push_back(alias);
        }
    }
    return out;
}

}  // namespace client
