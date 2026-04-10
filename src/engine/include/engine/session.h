#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "engine/disasm.h"
#include "engine/dwarf.h"
#include "engine/eh_frame.h"
#include "engine/binary_loader.h"
#include "engine/function_boundaries.h"
#include "engine/function_discovery.h"
#include "engine/llir.h"
#include "engine/llir_ssa.h"
#include "engine/rtti.h"
#include "engine/symbols.h"
#include "engine/strings.h"
#include "engine/xrefs.h"

namespace engine {

class Session {
public:
    bool open(const std::string& path, std::string& error);
    void close();

    bool loaded() const;
    const std::string& path() const;
    const BinaryInfo& binary_info() const;
    const std::vector<BinarySegment>& segments() const;
    const std::vector<BinarySection>& sections() const;
    const std::vector<BinarySymbol>& symbols() const;
    const std::vector<BinaryRelocation>& relocations() const;
    const symbols::SymbolTable& symbol_table() const;
    const rtti::RttiCatalog& rtti_catalog() const;
    const dwarf::DwarfCatalog& dwarf_catalog() const;
    const ehframe::EhFrameCatalog& eh_frame_catalog() const;
    const strings::StringCatalog& string_catalog() const;
    bool find_xrefs_to_address(std::uint64_t target,
                               std::size_t max_results,
                               std::vector<xrefs::XrefEntry>& out) const;
    const LoadedImage& image() const;

    std::uint64_t cursor() const;
    void set_cursor(std::uint64_t addr);

    bool disasm_arm64(std::uint64_t start,
                      std::size_t max_bytes,
                      std::size_t max_instructions,
                      std::vector<DisasmLine>& out,
                      std::string& error) const;

    bool build_llir_cfg_arm64(std::uint64_t entry,
                              std::size_t max_instructions,
                              llir::Function& function,
                              std::string& error) const;

    bool build_llir_ssa_arm64(std::uint64_t entry,
                              std::size_t max_instructions,
                              llir::Function& function,
                              std::string& error) const;

    bool discover_llir_functions_arm64(std::uint64_t entry,
                                       std::size_t max_instructions_per_function,
                                       const analysis::FunctionDiscoveryOptions& options,
                                       std::vector<llir::Function>& functions,
                                       std::string& error) const;

    bool discover_function_ranges_arm64(std::uint64_t entry,
                                        std::size_t max_instructions_per_function,
                                        const analysis::FunctionDiscoveryOptions& options,
                                        std::vector<analysis::FunctionRange>& ranges,
                                        std::string& error) const;

private:
    void apply_relocations();

    bool loaded_ = false;
    std::string path_;
    BinaryInfo binary_info_;
    std::vector<BinarySegment> segments_;
    std::vector<BinarySection> sections_;
    std::vector<BinarySymbol> symbols_;
    std::vector<BinaryRelocation> relocations_;
    symbols::SymbolTable symbol_table_;
    rtti::RttiCatalog rtti_catalog_;
    dwarf::DwarfCatalog dwarf_catalog_;
    ehframe::EhFrameCatalog eh_frame_catalog_;
    strings::StringCatalog string_catalog_;
    LoadedImage image_;
    std::uint64_t cursor_ = 0;
};

}  // namespace engine
