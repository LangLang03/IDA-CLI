#include "client/output.h"

#include <iostream>

namespace client {

void StdoutOutput::write_line(const std::string& line) {
    std::cout << line << "\n";
}

}  // namespace client
