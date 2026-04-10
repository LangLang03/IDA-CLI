#include "client/command.h"

#include <iomanip>
#include <sstream>

#include "engine/disasm.h"

namespace client {

namespace {

std::uint64_t parse_u64(const std::string& text, bool& ok) {
    ok = false;
    if (text.empty()) {
        return 0;
    }
    std::string s = text;
    if (s.size() > 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        s = s.substr(2);
        if (s.empty()) {
            return 0;
        }
        std::uint64_t value = 0;
        std::istringstream iss(s);
        iss >> std::hex >> value;
        ok = !iss.fail();
        return value;
    }
    std::uint64_t value = 0;
    std::istringstream iss(s);
    iss >> value;
    ok = !iss.fail();
    return value;
}

bool require_loaded(const Session& session, Output& output) {
    if (!session.loaded()) {
        output.write_line("no file loaded, use: open <path>");
        return false;
    }
    return true;
}

}  // namespace

CommandRegistry make_default_registry() {
    CommandRegistry registry;

    registry.register_command(Command{
        "open",
        {},
        "open <path>   load binary file",
        [](Session& session, Output& output, const std::vector<std::string>& args) {
            if (args.size() < 2) {
                output.write_line("usage: open <path>");
                return true;
            }
            std::string error;
            if (!session.open(args[1], error)) {
                output.write_line("load error: " + error);
                return true;
            }
            std::ostringstream oss;
            oss << "loaded: " << session.path();
            output.write_line(oss.str());
            oss.str("");
            oss << "entry: 0x" << std::hex << session.binary_info().entry;
            output.write_line(oss.str());
            return true;
        }});

    registry.register_command(Command{
        "info",
        {},
        "info          show binary info",
        [](Session& session, Output& output, const std::vector<std::string>&) {
            if (!require_loaded(session, output)) {
                return true;
            }
            std::ostringstream oss;
            switch (session.binary_info().format) {
                case engine::BinaryFormat::kElf:
                    oss << "Format: ELF";
                    break;
                case engine::BinaryFormat::kPe:
                    oss << "Format: PE";
                    break;
                default:
                    oss << "Format: unknown";
                    break;
            }
            output.write_line(oss.str());
            oss.str("");
            oss << "64-bit: " << (session.binary_info().is_64 ? "yes" : "no");
            output.write_line(oss.str());
            oss.str("");
            oss << "Little endian: " << (session.binary_info().little_endian ? "yes" : "no");
            output.write_line(oss.str());
            oss.str("");
            oss << "Entry: 0x" << std::hex << session.binary_info().entry;
            output.write_line(oss.str());
            oss.str("");
            oss << "Program headers: " << std::dec << session.binary_info().ph_num;
            output.write_line(oss.str());
            oss.str("");
            oss << "Section headers: " << session.binary_info().sh_num;
            output.write_line(oss.str());
            return true;
        }});

    registry.register_command(Command{
        "ph",
        {},
        "ph            list program headers",
        [](Session& session, Output& output, const std::vector<std::string>&) {
            if (!require_loaded(session, output)) {
                return true;
            }
            for (std::size_t i = 0; i < session.segments().size(); ++i) {
                const auto& seg = session.segments()[i];
                std::ostringstream oss;
                oss << "PH[" << i << "] type=" << seg.type << " flags=0x" << std::hex << seg.flags << std::dec
                    << " off=0x" << std::hex << seg.offset << " vaddr=0x" << seg.vaddr << std::dec << " filesz=0x"
                    << std::hex << seg.filesz << " memsz=0x" << seg.memsz << std::dec;
                output.write_line(oss.str());
            }
            return true;
        }});

    registry.register_command(Command{
        "sh",
        {},
        "sh            list section headers",
        [](Session& session, Output& output, const std::vector<std::string>&) {
            if (!require_loaded(session, output)) {
                return true;
            }
            for (std::size_t i = 0; i < session.sections().size(); ++i) {
                const auto& sec = session.sections()[i];
                std::ostringstream oss;
                oss << "SH[" << i << "] name=" << (sec.name.empty() ? "<noname>" : sec.name) << " type=" << sec.type
                    << " flags=0x" << std::hex << sec.flags << std::dec << " addr=0x" << std::hex << sec.addr
                    << std::dec << " off=0x" << std::hex << sec.offset << " size=0x" << sec.size << std::dec;
                output.write_line(oss.str());
            }
            return true;
        }});

    registry.register_command(Command{
        "seek",
        {"s"},
        "seek <addr>   set current address",
        [](Session& session, Output& output, const std::vector<std::string>& args) {
            if (!require_loaded(session, output)) {
                return true;
            }
            if (args.size() < 2) {
                output.write_line("usage: seek <addr>");
                return true;
            }
            bool ok = false;
            std::uint64_t addr = parse_u64(args[1], ok);
            if (!ok) {
                output.write_line("invalid address: " + args[1]);
                return true;
            }
            session.set_cursor(addr);
            std::ostringstream oss;
            oss << "cursor = 0x" << std::hex << session.cursor();
            output.write_line(oss.str());
            return true;
        }});

    registry.register_command(Command{
        "pd",
        {},
        "pd [n]        disassemble n instructions (default 20)",
        [](Session& session, Output& output, const std::vector<std::string>& args) {
            if (!require_loaded(session, output)) {
                return true;
            }
            std::size_t count = 20;
            if (args.size() >= 2) {
                bool ok = false;
                auto parsed = parse_u64(args[1], ok);
                if (!ok) {
                    output.write_line("invalid count: " + args[1]);
                    return true;
                }
                count = static_cast<std::size_t>(parsed);
            }
            std::vector<engine::DisasmLine> disasm;
            std::string error;
            const std::size_t max_bytes = count * 4;
            if (session.disasm_arm64(session.cursor(), max_bytes, count, disasm, error)) {
                for (const auto& line : disasm) {
                    std::ostringstream oss;
                    oss << "  0x" << std::hex << line.address << std::dec << ": " << line.text;
                    output.write_line(oss.str());
                }
                if (!disasm.empty()) {
                    session.set_cursor(disasm.back().address + 4);
                }
            } else {
                output.write_line("disasm error: " + error);
            }
            return true;
        }});

    registry.register_command(Command{
        "help",
        {"h", "?"},
        "help          show commands",
        [](Session&, Output& output, const std::vector<std::string>&) {
            output.write_line("Commands:");
            output.write_line("  open   info   ph     sh");
            output.write_line("  seek   s      pd     help");
            output.write_line("  quit   q      exit");
            return true;
        }});

    registry.register_command(Command{
        "quit",
        {"q", "exit"},
        "quit          exit",
        [](Session&, Output&, const std::vector<std::string>&) { return false; }});

    return registry;
}

}  // namespace client
