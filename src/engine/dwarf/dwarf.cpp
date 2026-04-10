#include "engine/dwarf.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <unordered_map>

namespace {

constexpr std::uint32_t kDwTagSubprogram = 0x2e;
constexpr std::uint32_t kDwTagVariable = 0x34;
constexpr std::uint32_t kDwTagFormalParameter = 0x05;
constexpr std::uint32_t kDwTagCompileUnit = 0x11;

constexpr std::uint32_t kDwAtName = 0x03;
constexpr std::uint32_t kDwAtLocation = 0x02;
constexpr std::uint32_t kDwAtLowPc = 0x11;
constexpr std::uint32_t kDwAtHighPc = 0x12;
constexpr std::uint32_t kDwAtType = 0x49;
constexpr std::uint32_t kDwAtLinkageName = 0x6e;
constexpr std::uint32_t kDwAtMipsLinkageName = 0x2007;
constexpr std::uint32_t kDwAtDeclFile = 0x3a;
constexpr std::uint32_t kDwAtDeclLine = 0x3b;
constexpr std::uint32_t kDwAtStmtList = 0x10;
constexpr std::uint32_t kDwAtRanges = 0x55;
constexpr std::uint32_t kDwAtStrOffsetsBase = 0x72;
constexpr std::uint32_t kDwAtAddrBase = 0x73;
constexpr std::uint32_t kDwAtRnglistsBase = 0x74;

constexpr std::uint32_t kDwFormAddr = 0x01;
constexpr std::uint32_t kDwFormBlock2 = 0x03;
constexpr std::uint32_t kDwFormBlock4 = 0x04;
constexpr std::uint32_t kDwFormData2 = 0x05;
constexpr std::uint32_t kDwFormData4 = 0x06;
constexpr std::uint32_t kDwFormData8 = 0x07;
constexpr std::uint32_t kDwFormString = 0x08;
constexpr std::uint32_t kDwFormBlock = 0x09;
constexpr std::uint32_t kDwFormBlock1 = 0x0a;
constexpr std::uint32_t kDwFormData1 = 0x0b;
constexpr std::uint32_t kDwFormFlag = 0x0c;
constexpr std::uint32_t kDwFormSdata = 0x0d;
constexpr std::uint32_t kDwFormStrp = 0x0e;
constexpr std::uint32_t kDwFormUdata = 0x0f;
constexpr std::uint32_t kDwFormRefAddr = 0x10;
constexpr std::uint32_t kDwFormRef4 = 0x13;
constexpr std::uint32_t kDwFormRef8 = 0x14;
constexpr std::uint32_t kDwFormRefUdata = 0x15;
constexpr std::uint32_t kDwFormIndirect = 0x16;
constexpr std::uint32_t kDwFormSecOffset = 0x17;
constexpr std::uint32_t kDwFormExprloc = 0x18;
constexpr std::uint32_t kDwFormFlagPresent = 0x19;
constexpr std::uint32_t kDwFormRefSig8 = 0x20;
constexpr std::uint32_t kDwFormLineStrp = 0x1f;
constexpr std::uint32_t kDwFormStrx = 0x1a;
constexpr std::uint32_t kDwFormStrx1 = 0x25;
constexpr std::uint32_t kDwFormStrx2 = 0x26;
constexpr std::uint32_t kDwFormStrx3 = 0x27;
constexpr std::uint32_t kDwFormStrx4 = 0x28;

constexpr std::uint32_t kDwLnctPath = 0x01;
constexpr std::uint32_t kDwLnctDirectoryIndex = 0x02;

constexpr std::uint8_t kDwLnsCopy = 0x01;
constexpr std::uint8_t kDwLnsAdvancePc = 0x02;
constexpr std::uint8_t kDwLnsAdvanceLine = 0x03;
constexpr std::uint8_t kDwLnsSetFile = 0x04;
constexpr std::uint8_t kDwLnsSetColumn = 0x05;
constexpr std::uint8_t kDwLnsNegateStmt = 0x06;
constexpr std::uint8_t kDwLnsSetBasicBlock = 0x07;
constexpr std::uint8_t kDwLnsConstAddPc = 0x08;
constexpr std::uint8_t kDwLnsFixedAdvancePc = 0x09;

constexpr std::uint8_t kDwLneEndSequence = 0x01;
constexpr std::uint8_t kDwLneSetAddress = 0x02;
constexpr std::uint8_t kDwLneDefineFile = 0x03;
constexpr std::uint8_t kDwLneSetDiscriminator = 0x04;

constexpr std::uint8_t kDwRleEndOfList = 0x00;
constexpr std::uint8_t kDwRleBaseAddressx = 0x01;
constexpr std::uint8_t kDwRleStartxEndx = 0x02;
constexpr std::uint8_t kDwRleStartxLength = 0x03;
constexpr std::uint8_t kDwRleOffsetPair = 0x04;
constexpr std::uint8_t kDwRleBaseAddress = 0x05;
constexpr std::uint8_t kDwRleStartEnd = 0x06;
constexpr std::uint8_t kDwRleStartLength = 0x07;

bool read_section(const engine::LoadedImage& image,
                  const engine::BinarySection& section,
                  std::vector<std::uint8_t>& buffer) {
    buffer.clear();
    if (section.size == 0 || section.addr == 0) {
        return false;
    }
    return image.read_bytes(section.addr, static_cast<std::size_t>(section.size), buffer);
}

bool is_dwarf_section(const std::string& name) {
    return name.rfind(".debug", 0) == 0;
}

struct Cursor {
    const std::vector<std::uint8_t>* data = nullptr;
    std::size_t offset = 0;
};

bool read_u8(Cursor& cur, std::uint8_t& out) {
    if (!cur.data || cur.offset + 1 > cur.data->size()) {
        return false;
    }
    out = (*cur.data)[cur.offset++];
    return true;
}

bool read_u16(Cursor& cur, std::uint16_t& out) {
    if (!cur.data || cur.offset + 2 > cur.data->size()) {
        return false;
    }
    out = static_cast<std::uint16_t>((*cur.data)[cur.offset]) |
          static_cast<std::uint16_t>((*cur.data)[cur.offset + 1] << 8);
    cur.offset += 2;
    return true;
}

bool read_u32(Cursor& cur, std::uint32_t& out) {
    if (!cur.data || cur.offset + 4 > cur.data->size()) {
        return false;
    }
    out = static_cast<std::uint32_t>((*cur.data)[cur.offset]) |
          (static_cast<std::uint32_t>((*cur.data)[cur.offset + 1]) << 8) |
          (static_cast<std::uint32_t>((*cur.data)[cur.offset + 2]) << 16) |
          (static_cast<std::uint32_t>((*cur.data)[cur.offset + 3]) << 24);
    cur.offset += 4;
    return true;
}

bool read_u64(Cursor& cur, std::uint64_t& out) {
    if (!cur.data || cur.offset + 8 > cur.data->size()) {
        return false;
    }
    out = 0;
    for (std::size_t i = 0; i < 8; ++i) {
        out |= static_cast<std::uint64_t>((*cur.data)[cur.offset + i]) << (i * 8);
    }
    cur.offset += 8;
    return true;
}

bool read_u24(Cursor& cur, std::uint32_t& out) {
    if (!cur.data || cur.offset + 3 > cur.data->size()) {
        return false;
    }
    out = static_cast<std::uint32_t>((*cur.data)[cur.offset]) |
          (static_cast<std::uint32_t>((*cur.data)[cur.offset + 1]) << 8) |
          (static_cast<std::uint32_t>((*cur.data)[cur.offset + 2]) << 16);
    cur.offset += 3;
    return true;
}

bool read_uleb128(Cursor& cur, std::uint64_t& out) {
    out = 0;
    std::uint32_t shift = 0;
    while (cur.data && cur.offset < cur.data->size()) {
        std::uint8_t byte = (*cur.data)[cur.offset++];
        out |= static_cast<std::uint64_t>(byte & 0x7f) << shift;
        if ((byte & 0x80) == 0) {
            return true;
        }
        shift += 7;
        if (shift >= 64) {
            return false;
        }
    }
    return false;
}

bool read_sleb128(Cursor& cur, std::int64_t& out) {
    out = 0;
    std::uint32_t shift = 0;
    std::uint8_t byte = 0;
    while (cur.data && cur.offset < cur.data->size()) {
        byte = (*cur.data)[cur.offset++];
        out |= static_cast<std::int64_t>(byte & 0x7f) << shift;
        shift += 7;
        if ((byte & 0x80) == 0) {
            break;
        }
        if (shift >= 64) {
            return false;
        }
    }
    if ((shift < 64) && (byte & 0x40)) {
        out |= -((static_cast<std::int64_t>(1)) << shift);
    }
    return true;
}

bool read_address(Cursor& cur, std::uint8_t address_size, std::uint64_t& out) {
    if (address_size == 8) {
        return read_u64(cur, out);
    }
    std::uint32_t value = 0;
    if (!read_u32(cur, value)) {
        return false;
    }
    out = value;
    return true;
}

bool read_cstring(Cursor& cur, std::string& out) {
    if (!cur.data) {
        return false;
    }
    out.clear();
    while (cur.offset < cur.data->size()) {
        char ch = static_cast<char>((*cur.data)[cur.offset++]);
        if (ch == '\0') {
            return true;
        }
        out.push_back(ch);
    }
    return false;
}

bool read_string_at(const std::vector<std::uint8_t>* data, std::uint64_t offset, std::string& out) {
    if (!data || offset >= data->size()) {
        return false;
    }
    std::size_t pos = static_cast<std::size_t>(offset);
    out.clear();
    while (pos < data->size()) {
        char ch = static_cast<char>((*data)[pos++]);
        if (ch == '\0') {
            return true;
        }
        out.push_back(ch);
    }
    return false;
}

bool read_offset_at(const std::vector<std::uint8_t>* data,
                    std::uint64_t offset,
                    std::size_t size,
                    std::uint64_t& out) {
    if (!data || offset + size > data->size()) {
        return false;
    }
    out = 0;
    for (std::size_t i = 0; i < size; ++i) {
        out |= static_cast<std::uint64_t>((*data)[static_cast<std::size_t>(offset) + i]) << (i * 8);
    }
    return true;
}

bool resolve_strx(const std::vector<std::uint8_t>* debug_str_offsets,
                  const std::vector<std::uint8_t>* debug_str,
                  std::uint64_t str_offsets_base,
                  std::uint64_t index,
                  std::size_t offset_size,
                  std::string& out) {
    if (!debug_str_offsets || !debug_str || offset_size == 0) {
        return false;
    }
    std::uint64_t str_offset = 0;
    const std::uint64_t entry_offset = str_offsets_base + (index * offset_size);
    if (!read_offset_at(debug_str_offsets, entry_offset, offset_size, str_offset)) {
        return false;
    }
    return read_string_at(debug_str, str_offset, out);
}

struct AddrTable {
    const std::vector<std::uint8_t>* data = nullptr;
    std::uint64_t base_offset = 0;
    std::uint64_t table_start = 0;
    std::uint64_t table_end = 0;
    std::uint8_t address_size = 0;
    bool valid = false;
};

bool read_addr_table(const std::vector<std::uint8_t>* debug_addr,
                     std::uint64_t base_offset,
                     AddrTable& out) {
    out = {};
    if (!debug_addr || base_offset >= debug_addr->size()) {
        return false;
    }
    Cursor cur{debug_addr, static_cast<std::size_t>(base_offset)};
    std::uint32_t unit_length32 = 0;
    if (!read_u32(cur, unit_length32) || unit_length32 == 0) {
        return false;
    }
    std::uint64_t unit_length = unit_length32;
    if (unit_length32 == 0xffffffffu) {
        if (!read_u64(cur, unit_length)) {
            return false;
        }
    }
    const std::size_t header_start = cur.offset;
    const std::size_t unit_end = header_start + static_cast<std::size_t>(unit_length);
    if (unit_end > debug_addr->size()) {
        return false;
    }
    std::uint16_t version = 0;
    if (!read_u16(cur, version)) {
        return false;
    }
    (void)version;
    std::uint8_t address_size = 0;
    if (!read_u8(cur, address_size)) {
        return false;
    }
    std::uint8_t segment_selector_size = 0;
    if (!read_u8(cur, segment_selector_size)) {
        return false;
    }
    (void)segment_selector_size;
    out.data = debug_addr;
    out.base_offset = base_offset;
    out.table_start = cur.offset;
    out.table_end = unit_end;
    out.address_size = address_size;
    out.valid = (address_size == 4 || address_size == 8);
    return out.valid;
}

bool resolve_addr_index(const AddrTable* table, std::uint64_t index, std::uint64_t& out) {
    if (!table || !table->valid || !table->data) {
        return false;
    }
    const std::uint64_t offset = table->table_start + (index * table->address_size);
    if (offset + table->address_size > table->table_end) {
        return false;
    }
    Cursor cur{table->data, static_cast<std::size_t>(offset)};
    if (table->address_size == 8) {
        return read_u64(cur, out);
    }
    std::uint32_t value = 0;
    if (!read_u32(cur, value)) {
        return false;
    }
    out = value;
    return true;
}

std::string join_path(const std::string& dir, const std::string& name) {
    if (dir.empty()) {
        return name;
    }
    if (dir.back() == '/' || dir.back() == '\\') {
        return dir + name;
    }
    return dir + "/" + name;
}

struct AbbrevAttr {
    std::uint64_t name = 0;
    std::uint64_t form = 0;
};

struct AbbrevEntry {
    std::uint64_t code = 0;
    std::uint64_t tag = 0;
    bool has_children = false;
    std::vector<AbbrevAttr> attrs;
};

using AbbrevTable = std::unordered_map<std::uint64_t, AbbrevEntry>;

bool parse_abbrev_table(const std::vector<std::uint8_t>* data,
                        std::size_t offset,
                        AbbrevTable& out) {
    out.clear();
    if (!data || offset >= data->size()) {
        return false;
    }
    Cursor cur{data, offset};
    while (cur.offset < data->size()) {
        std::uint64_t code = 0;
        if (!read_uleb128(cur, code)) {
            return false;
        }
        if (code == 0) {
            break;
        }
        std::uint64_t tag = 0;
        if (!read_uleb128(cur, tag)) {
            return false;
        }
        std::uint8_t children = 0;
        if (!read_u8(cur, children)) {
            return false;
        }
        AbbrevEntry entry;
        entry.code = code;
        entry.tag = tag;
        entry.has_children = (children != 0);
        while (cur.offset < data->size()) {
            std::uint64_t name = 0;
            std::uint64_t form = 0;
            if (!read_uleb128(cur, name)) {
                return false;
            }
            if (!read_uleb128(cur, form)) {
                return false;
            }
            if (name == 0 && form == 0) {
                break;
            }
            entry.attrs.push_back({name, form});
        }
        out.emplace(entry.code, std::move(entry));
    }
    return true;
}

bool read_block(Cursor& cur, std::size_t size, std::vector<std::uint8_t>& out) {
    if (!cur.data || cur.offset + size > cur.data->size()) {
        return false;
    }
    out.assign(cur.data->begin() + static_cast<std::ptrdiff_t>(cur.offset),
               cur.data->begin() + static_cast<std::ptrdiff_t>(cur.offset + size));
    cur.offset += size;
    return true;
}

bool read_form_value(Cursor& cur,
                     std::uint64_t form,
                     std::uint8_t address_size,
                     std::size_t offset_size,
                     const std::vector<std::uint8_t>* debug_str,
                     const std::vector<std::uint8_t>* debug_str_offsets,
                     const std::vector<std::uint8_t>* debug_line_str,
                     std::uint64_t str_offsets_base,
                     std::uint64_t& out_u,
                     std::int64_t& out_s,
                     std::string& out_str,
                     std::vector<std::uint8_t>& out_block,
                     bool& is_signed,
                     bool& is_string,
                     bool& is_block) {
    out_u = 0;
    out_s = 0;
    out_str.clear();
    out_block.clear();
    is_signed = false;
    is_string = false;
    is_block = false;

    auto read_data = [&](std::size_t size) -> bool {
        if (size == 1) {
            std::uint8_t v = 0;
            if (!read_u8(cur, v)) {
                return false;
            }
            out_u = v;
            return true;
        }
        if (size == 2) {
            std::uint16_t v = 0;
            if (!read_u16(cur, v)) {
                return false;
            }
            out_u = v;
            return true;
        }
        if (size == 4) {
            std::uint32_t v = 0;
            if (!read_u32(cur, v)) {
                return false;
            }
            out_u = v;
            return true;
        }
        if (size == 8) {
            std::uint64_t v = 0;
            if (!read_u64(cur, v)) {
                return false;
            }
            out_u = v;
            return true;
        }
        return false;
    };

    if (form == kDwFormIndirect) {
        std::uint64_t actual_form = 0;
        if (!read_uleb128(cur, actual_form)) {
            return false;
        }
        form = actual_form;
    }

    switch (form) {
        case kDwFormAddr:
            return read_address(cur, address_size, out_u);
        case kDwFormData1:
            return read_data(1);
        case kDwFormData2:
            return read_data(2);
        case kDwFormData4:
            return read_data(4);
        case kDwFormData8:
            return read_data(8);
        case kDwFormUdata:
            return read_uleb128(cur, out_u);
        case kDwFormSdata:
            is_signed = true;
            return read_sleb128(cur, out_s);
        case kDwFormString:
            is_string = true;
            return read_cstring(cur, out_str);
        case kDwFormStrp:
        case kDwFormLineStrp: {
            std::uint64_t offset = 0;
            if (!read_data(offset_size)) {
                return false;
            }
            is_string = true;
            const auto* pool = (form == kDwFormLineStrp && debug_line_str) ? debug_line_str : debug_str;
            if (!pool) {
                out_str.clear();
                return true;
            }
            return read_string_at(pool, offset, out_str);
        }
        case kDwFormSecOffset:
        case kDwFormRefAddr:
        case kDwFormRef4:
        case kDwFormRef8:
        case kDwFormRefUdata:
        case kDwFormRefSig8:
            return read_data(offset_size);
        case kDwFormBlock1: {
            std::uint8_t size = 0;
            if (!read_u8(cur, size)) {
                return false;
            }
            is_block = true;
            return read_block(cur, size, out_block);
        }
        case kDwFormBlock2: {
            std::uint16_t size = 0;
            if (!read_u16(cur, size)) {
                return false;
            }
            is_block = true;
            return read_block(cur, size, out_block);
        }
        case kDwFormBlock4: {
            std::uint32_t size = 0;
            if (!read_u32(cur, size)) {
                return false;
            }
            is_block = true;
            return read_block(cur, size, out_block);
        }
        case kDwFormBlock: {
            std::uint64_t size = 0;
            if (!read_uleb128(cur, size)) {
                return false;
            }
            is_block = true;
            return read_block(cur, static_cast<std::size_t>(size), out_block);
        }
        case kDwFormExprloc: {
            std::uint64_t size = 0;
            if (!read_uleb128(cur, size)) {
                return false;
            }
            is_block = true;
            return read_block(cur, static_cast<std::size_t>(size), out_block);
        }
        case kDwFormFlag: {
            std::uint8_t v = 0;
            if (!read_u8(cur, v)) {
                return false;
            }
            out_u = v;
            return true;
        }
        case kDwFormFlagPresent:
            out_u = 1;
            return true;
        case kDwFormStrx:
        case kDwFormStrx1:
        case kDwFormStrx2:
        case kDwFormStrx3:
        case kDwFormStrx4: {
            std::uint64_t index = 0;
            if (form == kDwFormStrx) {
                if (!read_uleb128(cur, index)) {
                    return false;
                }
            } else if (form == kDwFormStrx1) {
                std::uint8_t v = 0;
                if (!read_u8(cur, v)) {
                    return false;
                }
                index = v;
            } else if (form == kDwFormStrx2) {
                std::uint16_t v = 0;
                if (!read_u16(cur, v)) {
                    return false;
                }
                index = v;
            } else if (form == kDwFormStrx3) {
                std::uint32_t v = 0;
                if (!read_u24(cur, v)) {
                    return false;
                }
                index = v;
            } else {
                std::uint32_t v = 0;
                if (!read_u32(cur, v)) {
                    return false;
                }
                index = v;
            }
            out_u = index;
            if (resolve_strx(debug_str_offsets, debug_str, str_offsets_base, index, offset_size, out_str)) {
                is_string = true;
            }
            return true;
        }
        default:
            return false;
    }
}

struct LineFileEntry {
    std::string name;
    std::uint64_t dir_index = 0;
};

bool parse_line_table(const std::vector<std::uint8_t>* debug_line,
                      const std::vector<std::uint8_t>* debug_str,
                      const std::vector<std::uint8_t>* debug_str_offsets,
                      const std::vector<std::uint8_t>* debug_line_str,
                      std::uint64_t offset,
                      std::uint64_t cu_offset,
                      std::uint8_t cu_address_size,
                      std::size_t offset_size,
                      std::uint64_t str_offsets_base,
                      std::vector<engine::dwarf::DwarfLineRow>& out) {
    (void)offset_size;
    if (!debug_line || offset >= debug_line->size()) {
        return false;
    }
    Cursor cur{debug_line, static_cast<std::size_t>(offset)};

    std::uint32_t unit_length32 = 0;
    if (!read_u32(cur, unit_length32)) {
        return false;
    }
    if (unit_length32 == 0) {
        return false;
    }
    bool is_64 = false;
    std::uint64_t unit_length = unit_length32;
    if (unit_length32 == 0xffffffffu) {
        if (!read_u64(cur, unit_length)) {
            return false;
        }
        is_64 = true;
    }
    const std::size_t line_offset_size = is_64 ? 8U : 4U;
    const std::size_t header_start = cur.offset;
    const std::size_t unit_end = header_start + static_cast<std::size_t>(unit_length);
    if (unit_end > debug_line->size()) {
        return false;
    }

    std::uint16_t version = 0;
    if (!read_u16(cur, version)) {
        return false;
    }

    std::uint8_t address_size = cu_address_size;
    std::uint8_t segment_selector_size = 0;
    if (version >= 5) {
        if (!read_u8(cur, address_size)) {
            return false;
        }
        if (!read_u8(cur, segment_selector_size)) {
            return false;
        }
    }
    (void)segment_selector_size;

    auto read_offset = [&](std::uint64_t& out_val) -> bool {
        if (is_64) {
            return read_u64(cur, out_val);
        }
        std::uint32_t v = 0;
        if (!read_u32(cur, v)) {
            return false;
        }
        out_val = v;
        return true;
    };

    std::uint64_t header_length = 0;
    if (!read_offset(header_length)) {
        return false;
    }
    const std::size_t prologue_end = cur.offset + static_cast<std::size_t>(header_length);
    if (prologue_end > unit_end) {
        return false;
    }

    std::uint8_t min_inst_length = 1;
    if (!read_u8(cur, min_inst_length)) {
        return false;
    }
    std::uint8_t max_ops_per_insn = 1;
    if (version >= 4) {
        if (!read_u8(cur, max_ops_per_insn)) {
            return false;
        }
    }
    (void)max_ops_per_insn;
    std::uint8_t default_is_stmt = 0;
    if (!read_u8(cur, default_is_stmt)) {
        return false;
    }
    std::uint8_t line_base_u = 0;
    if (!read_u8(cur, line_base_u)) {
        return false;
    }
    const std::int8_t line_base = static_cast<std::int8_t>(line_base_u);
    std::uint8_t line_range = 0;
    if (!read_u8(cur, line_range)) {
        return false;
    }
    std::uint8_t opcode_base = 0;
    if (!read_u8(cur, opcode_base)) {
        return false;
    }
    for (std::uint8_t i = 1; i < opcode_base; ++i) {
        std::uint8_t tmp = 0;
        if (!read_u8(cur, tmp)) {
            return false;
        }
    }

    std::vector<std::string> directories;
    std::vector<LineFileEntry> files;

    if (version < 5) {
        while (cur.offset < prologue_end) {
            std::string dir;
            if (!read_cstring(cur, dir)) {
                return false;
            }
            if (dir.empty()) {
                break;
            }
            directories.push_back(dir);
        }

        while (cur.offset < prologue_end) {
            std::string name;
            if (!read_cstring(cur, name)) {
                return false;
            }
            if (name.empty()) {
                break;
            }
            std::uint64_t dir_index = 0;
            std::uint64_t time = 0;
            std::uint64_t size = 0;
            if (!read_uleb128(cur, dir_index) || !read_uleb128(cur, time) || !read_uleb128(cur, size)) {
                return false;
            }
            (void)time;
            (void)size;
            files.push_back({name, dir_index});
        }
    } else {
        std::uint64_t dir_fmt_count = 0;
        if (!read_uleb128(cur, dir_fmt_count)) {
            return false;
        }
        struct LineFormat {
            std::uint64_t content = 0;
            std::uint64_t form = 0;
        };
        std::vector<LineFormat> dir_formats;
        for (std::uint64_t i = 0; i < dir_fmt_count; ++i) {
            LineFormat fmt;
            if (!read_uleb128(cur, fmt.content) || !read_uleb128(cur, fmt.form)) {
                return false;
            }
            dir_formats.push_back(fmt);
        }
        std::uint64_t dir_count = 0;
        if (!read_uleb128(cur, dir_count)) {
            return false;
        }
        for (std::uint64_t i = 0; i < dir_count; ++i) {
            std::string path;
            for (const auto& fmt : dir_formats) {
                std::uint64_t uval = 0;
                std::int64_t sval = 0;
                std::string sval_str;
                std::vector<std::uint8_t> block;
                bool is_signed = false;
                bool is_string = false;
                bool is_block = false;
                if (!read_form_value(cur,
                                     fmt.form,
                                     address_size,
                                     line_offset_size,
                                     debug_str,
                                     debug_str_offsets,
                                     debug_line_str,
                                     str_offsets_base,
                                     uval,
                                     sval,
                                     sval_str,
                                     block,
                                     is_signed,
                                     is_string,
                                     is_block)) {
                    return false;
                }
                if (fmt.content == kDwLnctPath && is_string) {
                    path = sval_str;
                }
            }
            if (!path.empty()) {
                directories.push_back(path);
            }
        }

        std::uint64_t file_fmt_count = 0;
        if (!read_uleb128(cur, file_fmt_count)) {
            return false;
        }
        std::vector<LineFormat> file_formats;
        for (std::uint64_t i = 0; i < file_fmt_count; ++i) {
            LineFormat fmt;
            if (!read_uleb128(cur, fmt.content) || !read_uleb128(cur, fmt.form)) {
                return false;
            }
            file_formats.push_back(fmt);
        }
        std::uint64_t file_count = 0;
        if (!read_uleb128(cur, file_count)) {
            return false;
        }
        for (std::uint64_t i = 0; i < file_count; ++i) {
            std::string path;
            std::uint64_t dir_index = 0;
            for (const auto& fmt : file_formats) {
                std::uint64_t uval = 0;
                std::int64_t sval = 0;
                std::string sval_str;
                std::vector<std::uint8_t> block;
                bool is_signed = false;
                bool is_string = false;
                bool is_block = false;
                if (!read_form_value(cur,
                                     fmt.form,
                                     address_size,
                                     line_offset_size,
                                     debug_str,
                                     debug_str_offsets,
                                     debug_line_str,
                                     str_offsets_base,
                                     uval,
                                     sval,
                                     sval_str,
                                     block,
                                     is_signed,
                                     is_string,
                                     is_block)) {
                    return false;
                }
                const std::uint64_t value = is_signed ? static_cast<std::uint64_t>(sval) : uval;
                if (fmt.content == kDwLnctPath && is_string) {
                    path = sval_str;
                } else if (fmt.content == kDwLnctDirectoryIndex) {
                    dir_index = value;
                }
            }
            if (!path.empty()) {
                files.push_back({path, dir_index});
            }
        }
    }

    if (cur.offset < prologue_end) {
        cur.offset = prologue_end;
    }

    auto resolve_file = [&](std::uint64_t index) -> std::string {
        if (index == 0 || index > files.size()) {
            return {};
        }
        const auto& entry = files[index - 1];
        if (entry.dir_index == 0 || entry.dir_index > directories.size()) {
            return entry.name;
        }
        return join_path(directories[entry.dir_index - 1], entry.name);
    };

    std::uint64_t address = 0;
    std::uint64_t file_index = 1;
    std::uint32_t line = 1;
    bool is_stmt = (default_is_stmt != 0);
    (void)is_stmt;
    while (cur.offset < unit_end) {
        std::uint8_t opcode = 0;
        if (!read_u8(cur, opcode)) {
            break;
        }
        if (opcode == 0) {
            std::uint64_t ext_len = 0;
            if (!read_uleb128(cur, ext_len)) {
                break;
            }
            const std::size_t ext_end = cur.offset + static_cast<std::size_t>(ext_len);
            if (ext_end > unit_end) {
                break;
            }
            std::uint8_t ext_op = 0;
            if (!read_u8(cur, ext_op)) {
                break;
            }
            switch (ext_op) {
                case kDwLneEndSequence: {
                    engine::dwarf::DwarfLineRow row;
                    row.address = address;
                    row.line = line;
                    row.file = resolve_file(file_index);
                    row.cu_offset = cu_offset;
                    out.push_back(std::move(row));
                    address = 0;
                    file_index = 1;
                    line = 1;
                    is_stmt = (default_is_stmt != 0);
                    break;
                }
                case kDwLneSetAddress: {
                    std::uint64_t new_addr = 0;
                    if (!read_address(cur, address_size, new_addr)) {
                        break;
                    }
                    address = new_addr;
                    break;
                }
                case kDwLneDefineFile: {
                    std::string name;
                    if (!read_cstring(cur, name)) {
                        break;
                    }
                    std::uint64_t dir_index = 0;
                    std::uint64_t time = 0;
                    std::uint64_t size = 0;
                    read_uleb128(cur, dir_index);
                    read_uleb128(cur, time);
                    read_uleb128(cur, size);
                    (void)time;
                    (void)size;
                    if (!name.empty()) {
                        files.push_back({name, dir_index});
                    }
                    break;
                }
                case kDwLneSetDiscriminator: {
                    std::uint64_t discr = 0;
                    read_uleb128(cur, discr);
                    (void)discr;
                    break;
                }
                default:
                    break;
            }
            cur.offset = ext_end;
            continue;
        }
        if (opcode < opcode_base) {
            switch (opcode) {
                case kDwLnsCopy: {
                    engine::dwarf::DwarfLineRow row;
                    row.address = address;
                    row.line = line;
                    row.file = resolve_file(file_index);
                    row.cu_offset = cu_offset;
                    out.push_back(std::move(row));
                    break;
                }
                case kDwLnsAdvancePc: {
                    std::uint64_t advance = 0;
                    if (!read_uleb128(cur, advance)) {
                        break;
                    }
                    address += advance * min_inst_length;
                    break;
                }
                case kDwLnsAdvanceLine: {
                    std::int64_t delta = 0;
                    if (!read_sleb128(cur, delta)) {
                        break;
                    }
                    line = static_cast<std::uint32_t>(static_cast<std::int64_t>(line) + delta);
                    break;
                }
                case kDwLnsSetFile: {
                    std::uint64_t idx = 0;
                    if (!read_uleb128(cur, idx)) {
                        break;
                    }
                    file_index = idx;
                    break;
                }
                case kDwLnsSetColumn: {
                    std::uint64_t col = 0;
                    read_uleb128(cur, col);
                    (void)col;
                    break;
                }
                case kDwLnsNegateStmt:
                    is_stmt = !is_stmt;
                    break;
                case kDwLnsSetBasicBlock:
                    break;
                case kDwLnsConstAddPc: {
                    const std::uint8_t adjusted = 255 - opcode_base;
                    const std::uint64_t advance = (adjusted / line_range) * min_inst_length;
                    address += advance;
                    break;
                }
                case kDwLnsFixedAdvancePc: {
                    std::uint16_t advance = 0;
                    if (!read_u16(cur, advance)) {
                        break;
                    }
                    address += advance;
                    break;
                }
                default:
                    for (std::uint8_t i = 0; i < opcode - 1; ++i) {
                        std::uint64_t unused = 0;
                        if (!read_uleb128(cur, unused)) {
                            break;
                        }
                    }
                    break;
            }
        } else {
            const std::uint8_t adjusted = opcode - opcode_base;
            const std::uint64_t advance = (adjusted / line_range) * min_inst_length;
            const std::int64_t line_delta = line_base + static_cast<std::int64_t>(adjusted % line_range);
            address += advance;
            line = static_cast<std::uint32_t>(static_cast<std::int64_t>(line) + line_delta);
            engine::dwarf::DwarfLineRow row;
            row.address = address;
            row.line = line;
            row.file = resolve_file(file_index);
            row.cu_offset = cu_offset;
            out.push_back(std::move(row));
        }
    }

    return true;
}

bool parse_ranges_v4(const std::vector<std::uint8_t>* debug_ranges,
                     std::uint64_t offset,
                     std::uint8_t address_size,
                     std::uint64_t base_addr,
                     std::vector<engine::dwarf::DwarfRange>& out) {
    if (!debug_ranges || offset >= debug_ranges->size()) {
        return false;
    }
    Cursor cur{debug_ranges, static_cast<std::size_t>(offset)};
    const std::uint64_t max_addr =
        (address_size >= 8) ? ~static_cast<std::uint64_t>(0)
                            : ((static_cast<std::uint64_t>(1) << (address_size * 8)) - 1);
    while (cur.offset < debug_ranges->size()) {
        std::uint64_t start = 0;
        std::uint64_t end = 0;
        if (!read_address(cur, address_size, start) || !read_address(cur, address_size, end)) {
            return false;
        }
        if (start == 0 && end == 0) {
            break;
        }
        if (start == max_addr) {
            base_addr = end;
            continue;
        }
        engine::dwarf::DwarfRange range;
        range.start = base_addr + start;
        range.end = base_addr + end;
        if (range.end > range.start) {
            out.push_back(range);
        }
    }
    return true;
}

bool parse_rnglists_v5(const std::vector<std::uint8_t>* debug_rnglists,
                       std::uint64_t offset,
                       std::uint8_t address_size,
                       std::uint64_t base_addr,
                       const AddrTable* addr_table,
                       std::vector<engine::dwarf::DwarfRange>& out) {
    if (!debug_rnglists || offset >= debug_rnglists->size()) {
        return false;
    }
    Cursor cur{debug_rnglists, static_cast<std::size_t>(offset)};
    while (cur.offset < debug_rnglists->size()) {
        std::uint8_t opcode = 0;
        if (!read_u8(cur, opcode)) {
            return false;
        }
        switch (opcode) {
            case kDwRleEndOfList:
                return true;
            case kDwRleBaseAddressx: {
                std::uint64_t index = 0;
                if (!read_uleb128(cur, index)) {
                    return false;
                }
                std::uint64_t addr = 0;
                if (!resolve_addr_index(addr_table, index, addr)) {
                    return false;
                }
                base_addr = addr;
                break;
            }
            case kDwRleStartxEndx: {
                std::uint64_t start_idx = 0;
                std::uint64_t end_idx = 0;
                if (!read_uleb128(cur, start_idx) || !read_uleb128(cur, end_idx)) {
                    return false;
                }
                std::uint64_t start = 0;
                std::uint64_t end = 0;
                if (!resolve_addr_index(addr_table, start_idx, start) ||
                    !resolve_addr_index(addr_table, end_idx, end)) {
                    return false;
                }
                engine::dwarf::DwarfRange range;
                range.start = start;
                range.end = end;
                if (range.end > range.start) {
                    out.push_back(range);
                }
                break;
            }
            case kDwRleStartxLength: {
                std::uint64_t start_idx = 0;
                std::uint64_t length = 0;
                if (!read_uleb128(cur, start_idx) || !read_uleb128(cur, length)) {
                    return false;
                }
                std::uint64_t start = 0;
                if (!resolve_addr_index(addr_table, start_idx, start)) {
                    return false;
                }
                engine::dwarf::DwarfRange range;
                range.start = start;
                range.end = start + length;
                if (range.end > range.start) {
                    out.push_back(range);
                }
                break;
            }
            case kDwRleOffsetPair: {
                std::uint64_t start = 0;
                std::uint64_t end = 0;
                if (!read_uleb128(cur, start) || !read_uleb128(cur, end)) {
                    return false;
                }
                engine::dwarf::DwarfRange range;
                range.start = base_addr + start;
                range.end = base_addr + end;
                if (range.end > range.start) {
                    out.push_back(range);
                }
                break;
            }
            case kDwRleBaseAddress: {
                std::uint64_t addr = 0;
                if (!read_address(cur, address_size, addr)) {
                    return false;
                }
                base_addr = addr;
                break;
            }
            case kDwRleStartEnd: {
                std::uint64_t start = 0;
                std::uint64_t end = 0;
                if (!read_address(cur, address_size, start) || !read_address(cur, address_size, end)) {
                    return false;
                }
                engine::dwarf::DwarfRange range;
                range.start = start;
                range.end = end;
                if (range.end > range.start) {
                    out.push_back(range);
                }
                break;
            }
            case kDwRleStartLength: {
                std::uint64_t start = 0;
                std::uint64_t length = 0;
                if (!read_address(cur, address_size, start) || !read_uleb128(cur, length)) {
                    return false;
                }
                engine::dwarf::DwarfRange range;
                range.start = start;
                range.end = start + length;
                if (range.end > range.start) {
                    out.push_back(range);
                }
                break;
            }
            default:
                return false;
        }
    }
    return true;
}

const std::vector<std::uint8_t>* find_section(const std::vector<engine::dwarf::SectionData>& sections,
                                              const std::string& name) {
    for (const auto& section : sections) {
        if (section.name == name) {
            return &section.data;
        }
    }
    return nullptr;
}

}  // namespace

namespace engine::dwarf {

void DwarfCatalog::reset() {
    sections_.clear();
    functions_.clear();
    variables_.clear();
    line_rows_.clear();
}

void DwarfCatalog::discover(const std::vector<BinarySection>& sections,
                            const LoadedImage& image,
                            const BinaryInfo& binary_info) {
    reset();
    std::vector<std::uint8_t> buffer;

    for (const auto& section : sections) {
        if (!is_dwarf_section(section.name)) {
            continue;
        }
        if (!read_section(image, section, buffer)) {
            continue;
        }
        SectionData data;
        data.name = section.name;
        data.address = section.addr;
        data.data = buffer;
        sections_.push_back(std::move(data));
    }

    const auto* debug_info = find_section(sections_, ".debug_info");
    const auto* debug_abbrev = find_section(sections_, ".debug_abbrev");
    const auto* debug_str = find_section(sections_, ".debug_str");
    const auto* debug_str_offsets = find_section(sections_, ".debug_str_offsets");
    const auto* debug_line_str = find_section(sections_, ".debug_line_str");
    const auto* debug_line = find_section(sections_, ".debug_line");
    const auto* debug_ranges = find_section(sections_, ".debug_ranges");
    const auto* debug_rnglists = find_section(sections_, ".debug_rnglists");
    const auto* debug_addr = find_section(sections_, ".debug_addr");
    if (!debug_info || !debug_abbrev) {
        return;
    }

    std::unordered_map<std::size_t, AbbrevTable> abbrev_cache;
    Cursor cur{debug_info, 0};
    while (cur.offset + 4 <= debug_info->size()) {
        const std::size_t cu_offset = cur.offset;
        std::uint32_t unit_length32 = 0;
        if (!read_u32(cur, unit_length32)) {
            break;
        }
        if (unit_length32 == 0) {
            break;
        }
        bool is_64 = false;
        std::uint64_t unit_length = unit_length32;
        if (unit_length32 == 0xffffffffu) {
            if (!read_u64(cur, unit_length)) {
                break;
            }
            is_64 = true;
        }
        const std::size_t header_start = cur.offset;
        const std::size_t unit_end = header_start + static_cast<std::size_t>(unit_length);
        if (unit_end > debug_info->size()) {
            break;
        }
        std::uint16_t version = 0;
        if (!read_u16(cur, version)) {
            break;
        }
        std::uint64_t abbrev_offset = 0;
        std::uint8_t address_size = 0;
        if (version >= 5) {
            std::uint8_t unit_type = 0;
            if (!read_u8(cur, unit_type)) {
                break;
            }
            if (!read_u8(cur, address_size)) {
                break;
            }
            if (is_64) {
                if (!read_u64(cur, abbrev_offset)) {
                    break;
                }
            } else {
                std::uint32_t off = 0;
                if (!read_u32(cur, off)) {
                    break;
                }
                abbrev_offset = off;
            }
            (void)unit_type;
        } else {
            if (is_64) {
                if (!read_u64(cur, abbrev_offset)) {
                    break;
                }
            } else {
                std::uint32_t off = 0;
                if (!read_u32(cur, off)) {
                    break;
                }
                abbrev_offset = off;
            }
            if (!read_u8(cur, address_size)) {
                break;
            }
        }

        if (address_size == 0) {
            address_size = binary_info.is_64 ? 8 : 4;
        }

        AbbrevTable* table = nullptr;
        auto cache_it = abbrev_cache.find(static_cast<std::size_t>(abbrev_offset));
        if (cache_it == abbrev_cache.end()) {
            AbbrevTable parsed;
            if (!parse_abbrev_table(debug_abbrev, static_cast<std::size_t>(abbrev_offset), parsed)) {
                cur.offset = unit_end;
                continue;
            }
            auto inserted = abbrev_cache.emplace(static_cast<std::size_t>(abbrev_offset), std::move(parsed));
            table = &inserted.first->second;
        } else {
            table = &cache_it->second;
        }
        if (!table) {
            cur.offset = unit_end;
            continue;
        }

        std::vector<bool> child_stack;
        std::uint64_t str_offsets_base = 0;
        std::uint64_t rnglists_base = 0;
        std::uint64_t addr_base = 0;
        AddrTable addr_table;
        std::uint64_t cu_base = 0;
        while (cur.offset < unit_end) {
            std::uint64_t abbrev_code = 0;
            if (!read_uleb128(cur, abbrev_code)) {
                break;
            }
            if (abbrev_code == 0) {
                if (!child_stack.empty()) {
                    child_stack.pop_back();
                }
                continue;
            }
            auto it = table->find(abbrev_code);
            if (it == table->end()) {
                break;
            }
            const AbbrevEntry& abbrev = it->second;

            bool is_subprogram = (abbrev.tag == kDwTagSubprogram);
            bool is_variable = (abbrev.tag == kDwTagVariable || abbrev.tag == kDwTagFormalParameter);
            bool is_compile_unit = (abbrev.tag == kDwTagCompileUnit);
            DwarfFunction func;
            DwarfVariable var;
            func.cu_offset = cu_offset;
            var.cu_offset = cu_offset;
            bool has_low_pc = false;
            bool high_pc_is_addr = false;
            std::uint64_t high_pc_value = 0;
            bool has_ranges = false;
            std::uint64_t ranges_offset = 0;
            bool has_stmt_list = false;
            std::uint64_t stmt_list_offset = 0;

            for (const auto& attr : abbrev.attrs) {
                std::uint64_t uval = 0;
                std::int64_t sval = 0;
                std::string sval_str;
                std::vector<std::uint8_t> block;
                bool is_signed = false;
                bool is_string = false;
                bool is_block = false;
                if (!read_form_value(cur,
                                     attr.form,
                                     address_size,
                                     is_64 ? 8 : 4,
                                     debug_str,
                                     debug_str_offsets,
                                     debug_line_str,
                                     str_offsets_base,
                                     uval,
                                     sval,
                                     sval_str,
                                     block,
                                     is_signed,
                                     is_string,
                                     is_block)) {
                    cur.offset = unit_end;
                    break;
                }

                const std::uint64_t value = is_signed ? static_cast<std::uint64_t>(sval) : uval;
                switch (attr.name) {
                    case kDwAtName:
                        if (is_string) {
                            func.name = sval_str;
                            var.name = sval_str;
                        }
                        break;
                    case kDwAtLinkageName:
                    case kDwAtMipsLinkageName:
                        if (is_string) {
                            func.linkage_name = sval_str;
                            var.linkage_name = sval_str;
                        }
                        break;
                    case kDwAtLowPc:
                        func.low_pc = value;
                        has_low_pc = true;
                        break;
                    case kDwAtHighPc:
                        high_pc_value = value;
                        high_pc_is_addr = (attr.form == kDwFormAddr);
                        break;
                    case kDwAtType:
                        func.type_offset = value;
                        var.type_offset = value;
                        break;
                    case kDwAtLocation:
                        if (is_block) {
                            var.location_expr = std::move(block);
                        }
                        break;
                    case kDwAtDeclFile:
                        func.decl_file = static_cast<std::uint16_t>(value);
                        break;
                    case kDwAtDeclLine:
                        func.decl_line = static_cast<std::uint32_t>(value);
                        break;
                    case kDwAtStmtList:
                        has_stmt_list = true;
                        stmt_list_offset = value;
                        break;
                    case kDwAtRanges:
                        has_ranges = true;
                        ranges_offset = value;
                        break;
                    case kDwAtStrOffsetsBase:
                        str_offsets_base = value;
                        break;
                    case kDwAtAddrBase:
                        if (is_compile_unit) {
                            addr_base = value;
                            if (debug_addr) {
                                read_addr_table(debug_addr, addr_base, addr_table);
                            }
                        }
                        break;
                    case kDwAtRnglistsBase:
                        rnglists_base = value;
                        break;
                    default:
                        break;
                }
            }

            if (is_compile_unit && debug_line && has_stmt_list) {
                parse_line_table(debug_line,
                                 debug_str,
                                 debug_str_offsets,
                                 debug_line_str,
                                 stmt_list_offset,
                                 cu_offset,
                                 address_size,
                                 is_64 ? 8U : 4U,
                                 str_offsets_base,
                                 line_rows_);
            }
            if (is_compile_unit && has_low_pc) {
                cu_base = func.low_pc;
            }

            if (is_subprogram && has_low_pc) {
                func.high_pc = high_pc_is_addr ? high_pc_value : (func.low_pc + high_pc_value);
                if (has_ranges) {
                    if (version >= 5 && debug_rnglists) {
                        parse_rnglists_v5(debug_rnglists,
                                          rnglists_base + ranges_offset,
                                          address_size,
                                          cu_base,
                                          addr_table.valid ? &addr_table : nullptr,
                                          func.ranges);
                    } else {
                        parse_ranges_v4(debug_ranges, ranges_offset, address_size, cu_base, func.ranges);
                    }
                }
                functions_.push_back(std::move(func));
            } else if (is_variable) {
                if (!var.name.empty() || !var.linkage_name.empty()) {
                    variables_.push_back(std::move(var));
                }
            } else if (is_subprogram && has_ranges) {
                if (version >= 5 && debug_rnglists) {
                    parse_rnglists_v5(debug_rnglists,
                                      rnglists_base + ranges_offset,
                                      address_size,
                                      cu_base,
                                      addr_table.valid ? &addr_table : nullptr,
                                      func.ranges);
                } else {
                    parse_ranges_v4(debug_ranges, ranges_offset, address_size, cu_base, func.ranges);
                }
                if (!func.ranges.empty()) {
                    std::uint64_t min_pc = func.ranges.front().start;
                    std::uint64_t max_pc = func.ranges.front().end;
                    for (const auto& range : func.ranges) {
                        if (range.start < min_pc) {
                            min_pc = range.start;
                        }
                        if (range.end > max_pc) {
                            max_pc = range.end;
                        }
                    }
                    func.low_pc = min_pc;
                    func.high_pc = max_pc;
                    functions_.push_back(std::move(func));
                }
            } else if (is_compile_unit) {
                // str_offsets_base handled during attribute parsing
            }

            if (abbrev.has_children) {
                child_stack.push_back(true);
            }
        }

        cur.offset = unit_end;
    }

    if (!line_rows_.empty()) {
        std::sort(line_rows_.begin(), line_rows_.end(), [](const DwarfLineRow& lhs, const DwarfLineRow& rhs) {
            if (lhs.address != rhs.address) {
                return lhs.address < rhs.address;
            }
            if (lhs.cu_offset != rhs.cu_offset) {
                return lhs.cu_offset < rhs.cu_offset;
            }
            return lhs.line < rhs.line;
        });
    }
}

const std::vector<SectionData>& DwarfCatalog::sections() const {
    return sections_;
}

const std::vector<DwarfFunction>& DwarfCatalog::functions() const {
    return functions_;
}

const std::vector<DwarfVariable>& DwarfCatalog::variables() const {
    return variables_;
}

const std::vector<DwarfLineRow>& DwarfCatalog::line_rows() const {
    return line_rows_;
}

const DwarfFunction* DwarfCatalog::find_function_by_address(std::uint64_t addr) const {
    for (const auto& func : functions_) {
        if (func.low_pc != 0 && func.high_pc > func.low_pc) {
            if (addr >= func.low_pc && addr < func.high_pc) {
                return &func;
            }
        }
        for (const auto& range : func.ranges) {
            if (addr >= range.start && addr < range.end) {
                return &func;
            }
        }
    }
    return nullptr;
}

const DwarfLineRow* DwarfCatalog::find_line_for_address(std::uint64_t addr) const {
    if (line_rows_.empty()) {
        return nullptr;
    }
    auto it = std::upper_bound(line_rows_.begin(),
                               line_rows_.end(),
                               addr,
                               [](std::uint64_t value, const DwarfLineRow& row) { return value < row.address; });
    if (it == line_rows_.begin()) {
        return nullptr;
    }
    --it;
    return &(*it);
}

}  // namespace engine::dwarf
