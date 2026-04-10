#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "engine/image.h"
#include "engine/binary_format.h"

namespace engine::dwarf {

struct DwarfFunction;
struct DwarfVariable;
struct DwarfLineRow;
struct DwarfRange;

struct SectionData {
    std::string name;
    std::uint64_t address = 0;
    std::vector<std::uint8_t> data;
};

class DwarfCatalog {
public:
    void reset();
    void discover(const std::vector<BinarySection>& sections, const LoadedImage& image, const BinaryInfo& binary_info);

    const std::vector<SectionData>& sections() const;
    const std::vector<DwarfFunction>& functions() const;
    const std::vector<DwarfVariable>& variables() const;
    const std::vector<DwarfLineRow>& line_rows() const;
    const DwarfFunction* find_function_by_address(std::uint64_t addr) const;
    const DwarfLineRow* find_line_for_address(std::uint64_t addr) const;

private:
    std::vector<SectionData> sections_;
    std::vector<DwarfFunction> functions_;
    std::vector<DwarfVariable> variables_;
    std::vector<DwarfLineRow> line_rows_;
};

struct DwarfFunction {
    std::string name;
    std::string linkage_name;
    std::uint64_t low_pc = 0;
    std::uint64_t high_pc = 0;
    std::uint64_t type_offset = 0;
    std::uint64_t cu_offset = 0;
    std::uint16_t decl_file = 0;
    std::uint32_t decl_line = 0;
    std::vector<DwarfRange> ranges;
};

struct DwarfVariable {
    std::string name;
    std::string linkage_name;
    std::uint64_t type_offset = 0;
    std::uint64_t cu_offset = 0;
    std::vector<std::uint8_t> location_expr;
};

struct DwarfRange {
    std::uint64_t start = 0;
    std::uint64_t end = 0;
};

struct DwarfLineRow {
    std::uint64_t address = 0;
    std::uint32_t line = 0;
    std::string file;
    std::uint64_t cu_offset = 0;
};

}  // namespace engine::dwarf
