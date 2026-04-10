#pragma once

#include <string>

namespace client {

class Output {
public:
    virtual ~Output() = default;
    virtual void write_line(const std::string& line) = 0;
};

class StdoutOutput : public Output {
public:
    void write_line(const std::string& line) override;
};

}  // namespace client
