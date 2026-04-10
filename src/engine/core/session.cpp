#include "engine/session.h"

#include "engine/arch/arm64/calling_convention.h"

#include <algorithm>

namespace engine {

namespace {

constexpr std::uint32_t kRelocAarch64Abs64 = 257;
constexpr std::uint32_t kRelocAarch64GlobDat = 1025;
constexpr std::uint32_t kRelocAarch64JumpSlot = 1026;
constexpr std::uint32_t kRelocAarch64Relative = 1027;
constexpr std::uint32_t kRelocAarch64TlsDtpMod64 = 1029;
constexpr std::uint32_t kRelocAarch64TlsDtpRel64 = 1030;
constexpr std::uint32_t kRelocAarch64TlsTpRel64 = 1031;
constexpr std::uint32_t kRelocAarch64IRelative = 1032;
constexpr std::uint32_t kElfPtTls = 7;

std::uint64_t image_base(const std::vector<BinarySegment>& segments) {
    if (segments.empty()) {
        return 0;
    }
    std::uint64_t base = segments.front().vaddr;
    for (const auto& seg : segments) {
        if (seg.vaddr < base) {
            base = seg.vaddr;
        }
    }
    return base;
}

std::uint64_t tls_base(const std::vector<BinarySegment>& segments, bool& has_tls) {
    has_tls = false;
    std::uint64_t base = 0;
    for (const auto& seg : segments) {
        if (seg.type != kElfPtTls) {
            continue;
        }
        if (!has_tls || seg.vaddr < base) {
            base = seg.vaddr;
        }
        has_tls = true;
    }
    return base;
}

std::vector<std::uint8_t> pack_u64(std::uint64_t value) {
    std::vector<std::uint8_t> out(8);
    for (std::size_t i = 0; i < out.size(); ++i) {
        out[i] = static_cast<std::uint8_t>((value >> (i * 8)) & 0xff);
    }
    return out;
}

}  // namespace

bool Session::open(const std::string& path, std::string& error) {
    close();
    if (!load_binary_image_with_symbols_and_relocations(path,
                                                        binary_info_,
                                                        segments_,
                                                        sections_,
                                                        symbols_,
                                                        relocations_,
                                                        image_,
                                                        error)) {
        return false;
    }
    apply_relocations();
    symbol_table_.populate(symbols_, sections_);
    rtti_catalog_.discover(sections_, segments_, image_);
    dwarf_catalog_.discover(sections_, image_, binary_info_);
    eh_frame_catalog_.discover(sections_, image_, binary_info_);
    string_catalog_.discover(sections_, image_);
    string_catalog_.attach_symbols(symbol_table_);
    loaded_ = true;
    path_ = path;
    cursor_ = binary_info_.entry;
    return true;
}

void Session::apply_relocations() {
    if (relocations_.empty()) {
        return;
    }
    const std::uint64_t base = image_base(segments_);
    bool has_tls = false;
    const std::uint64_t tls = tls_base(segments_, has_tls);
    for (const auto& reloc : relocations_) {
        bool apply = false;
        std::uint64_t value = 0;
        switch (reloc.type) {
            case kRelocAarch64Relative: {
                const std::int64_t signed_value = static_cast<std::int64_t>(base) + reloc.addend;
                value = static_cast<std::uint64_t>(signed_value);
                apply = true;
                break;
            }
            case kRelocAarch64Abs64:
            case kRelocAarch64GlobDat:
            case kRelocAarch64JumpSlot: {
                const std::int64_t signed_value =
                    static_cast<std::int64_t>(reloc.symbol_value) + reloc.addend;
                value = static_cast<std::uint64_t>(signed_value);
                apply = true;
                break;
            }
            case kRelocAarch64IRelative: {
                const std::int64_t signed_value = static_cast<std::int64_t>(base) + reloc.addend;
                value = static_cast<std::uint64_t>(signed_value);
                apply = true;
                break;
            }
            case kRelocAarch64TlsDtpMod64: {
                value = has_tls ? 1 : 0;
                apply = true;
                break;
            }
            case kRelocAarch64TlsDtpRel64:
            case kRelocAarch64TlsTpRel64: {
                const std::int64_t signed_value =
                    static_cast<std::int64_t>(reloc.symbol_value) + reloc.addend -
                    static_cast<std::int64_t>(has_tls ? tls : 0);
                value = static_cast<std::uint64_t>(signed_value);
                apply = true;
                break;
            }
            default:
                break;
        }
        if (apply) {
            image_.write_bytes(reloc.offset, pack_u64(value));
        }
    }
}

void Session::close() {
    loaded_ = false;
    path_.clear();
    binary_info_ = {};
    segments_.clear();
    sections_.clear();
    symbols_.clear();
    relocations_.clear();
    symbol_table_.reset();
    rtti_catalog_.reset();
    dwarf_catalog_.reset();
    eh_frame_catalog_.reset();
    string_catalog_.reset();
    image_.segments.clear();
    cursor_ = 0;
}

bool Session::loaded() const {
    return loaded_;
}

const std::string& Session::path() const {
    return path_;
}

const BinaryInfo& Session::binary_info() const {
    return binary_info_;
}

const std::vector<BinarySegment>& Session::segments() const {
    return segments_;
}

const std::vector<BinarySection>& Session::sections() const {
    return sections_;
}

const std::vector<BinarySymbol>& Session::symbols() const {
    return symbols_;
}

const std::vector<BinaryRelocation>& Session::relocations() const {
    return relocations_;
}

const symbols::SymbolTable& Session::symbol_table() const {
    return symbol_table_;
}

const rtti::RttiCatalog& Session::rtti_catalog() const {
    return rtti_catalog_;
}

const dwarf::DwarfCatalog& Session::dwarf_catalog() const {
    return dwarf_catalog_;
}

const ehframe::EhFrameCatalog& Session::eh_frame_catalog() const {
    return eh_frame_catalog_;
}

const strings::StringCatalog& Session::string_catalog() const {
    return string_catalog_;
}

bool Session::find_xrefs_to_address(std::uint64_t target,
                                    std::size_t max_results,
                                    std::vector<xrefs::XrefEntry>& out) const {
    return xrefs::find_xrefs_to_address(image_, relocations_, segments_, target, max_results, out);
}

const LoadedImage& Session::image() const {
    return image_;
}

std::uint64_t Session::cursor() const {
    return cursor_;
}

void Session::set_cursor(std::uint64_t addr) {
    cursor_ = addr;
}

bool Session::disasm_arm64(std::uint64_t start,
                           std::size_t max_bytes,
                           std::size_t max_instructions,
                           std::vector<DisasmLine>& out,
                           std::string& error) const {
    return engine::disasm_arm64(image_, start, max_bytes, max_instructions, out, error);
}

bool Session::build_llir_cfg_arm64(std::uint64_t entry,
                                   std::size_t max_instructions,
                                   llir::Function& function,
                                   std::string& error) const {
    return llir::build_cfg_arm64(image_, entry, max_instructions, function, error);
}

bool Session::build_llir_ssa_arm64(std::uint64_t entry,
                                   std::size_t max_instructions,
                                   llir::Function& function,
                                   std::string& error) const {
    if (!llir::build_cfg_arm64(image_, entry, max_instructions, function, error)) {
        return false;
    }
    return llir::build_ssa_with_call_clobbers(function, arch::arm64::call_clobbers(), error);
}

bool Session::discover_llir_functions_arm64(std::uint64_t entry,
                                            std::size_t max_instructions_per_function,
                                            const analysis::FunctionDiscoveryOptions& options,
                                            std::vector<llir::Function>& functions,
                                            std::string& error) const {
    analysis::FunctionDiscoveryOptions local_options = options;
    if (!local_options.symbols) {
        local_options.symbols = &symbols_;
    }
    if (!local_options.sections) {
        local_options.sections = &sections_;
    }
    if (!local_options.segments) {
        local_options.segments = &segments_;
    }
    if (!local_options.relocations) {
        local_options.relocations = &relocations_;
    }
    if (!local_options.binary_info) {
        local_options.binary_info = &binary_info_;
    }
    if (!local_options.eh_frame) {
        local_options.eh_frame = &eh_frame_catalog_;
    }
    if (!local_options.dwarf) {
        local_options.dwarf = &dwarf_catalog_;
    }
    return analysis::discover_functions_arm64(image_, entry, max_instructions_per_function, local_options, functions,
                                              error);
}

bool Session::discover_function_ranges_arm64(std::uint64_t entry,
                                             std::size_t max_instructions_per_function,
                                             const analysis::FunctionDiscoveryOptions& options,
                                             std::vector<analysis::FunctionRange>& ranges,
                                             std::string& error) const {
    analysis::FunctionDiscoveryOptions local_options = options;
    if (!local_options.symbols) {
        local_options.symbols = &symbols_;
    }
    if (!local_options.sections) {
        local_options.sections = &sections_;
    }
    if (!local_options.segments) {
        local_options.segments = &segments_;
    }
    if (!local_options.relocations) {
        local_options.relocations = &relocations_;
    }
    if (!local_options.binary_info) {
        local_options.binary_info = &binary_info_;
    }
    if (!local_options.eh_frame) {
        local_options.eh_frame = &eh_frame_catalog_;
    }
    if (!local_options.dwarf) {
        local_options.dwarf = &dwarf_catalog_;
    }

    return analysis::discover_function_ranges_arm64(image_,
                                                    entry,
                                                    max_instructions_per_function,
                                                    local_options,
                                                    ranges,
                                                    error);
}

}  // namespace engine
