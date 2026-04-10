#include <iostream>
#include <string>

#include "client/command.h"
#include "client/output.h"
#include "client/session.h"
#include "engine/api.h"
#include "replxx.hxx"

int main() {
    auto info = engine::get_engine_info();
    std::cout << info.name << " " << info.version << "\n";
    std::cout << "Type 'help' for commands.\n";

    client::Session session;
    client::StdoutOutput output;
    auto registry = client::make_default_registry();
    auto command_names = registry.command_names();

    replxx::Replxx rx;
    const std::string history_path = ".uranayzle_history";
    rx.set_max_history_size(200);
    rx.history_load(history_path);
    rx.set_completion_callback([&command_names](std::string const& input, int& context_len) {
        replxx::Replxx::completions_t completions;
        context_len = static_cast<int>(input.size());
        for (const auto& cmd : command_names) {
            if (cmd.rfind(input, 0) == 0) {
                completions.push_back(cmd);
            }
        }
        return completions;
    });

    while (true) {
        char const* input = rx.input("uranayzle> ");
        if (!input) {
            break;
        }
        std::string line = input;
        if (!line.empty()) {
            rx.history_add(line);
            rx.history_save(history_path);
        }

        if (!registry.execute_line(line, session, output)) {
            break;
        }
    }

    return 0;
}
