#include "engine/rtti.h"

#include <cstring>
#include <limits>

namespace {

constexpr std::size_t kPointerSize = sizeof(std::uint64_t);
constexpr std::size_t kMaxTypeName = 256;
constexpr std::size_t kMaxVtableEntries = 128;

bool read_pointer(const engine::LoadedImage& image, std::uint64_t addr, std::uint64_t& out) {
    std::vector<std::uint8_t> buffer;
    if (!image.read_bytes(addr, kPointerSize, buffer)) {
        return false;
    }
    if (buffer.size() != kPointerSize) {
        return false;
    }
    out = 0;
    for (std::size_t i = 0; i < kPointerSize; ++i) {
        out |= static_cast<std::uint64_t>(buffer[i]) << (i * 8);
    }
    return true;
}

bool read_cstring(const engine::LoadedImage& image,
                  std::uint64_t addr,
                  std::string& out,
                  std::size_t max_len = kMaxTypeName) {
    out.clear();
    std::uint64_t current = addr;
    while (out.size() < max_len) {
        const std::size_t chunk = std::min<std::size_t>(32, max_len - out.size());
        std::vector<std::uint8_t> buffer;
        if (!image.read_bytes(current, chunk, buffer) || buffer.empty()) {
            return false;
        }
        for (std::size_t i = 0; i < buffer.size(); ++i) {
            const char c = static_cast<char>(buffer[i]);
            if (c == '\0') {
                return true;
            }
            out.push_back(c);
        }
        current += buffer.size();
        if (buffer.size() < chunk) {
            return false;
        }
    }
    return false;
}

bool contains_typeinfo_section(const std::string& name) {
    return name.find("typeinfo") != std::string::npos || name.find("RTTI") != std::string::npos;
}

bool address_in_executable_segment(const std::vector<engine::BinarySegment>& segments, std::uint64_t addr) {
    constexpr std::uint32_t kPfX = 0x1;
    for (const auto& segment : segments) {
        if (addr >= segment.vaddr && addr < (segment.vaddr + segment.memsz)) {
            return (segment.flags & kPfX) != 0;
        }
    }
    return false;
}

void scan_typeinfo_sections(const std::vector<engine::BinarySection>& sections,
                            const engine::LoadedImage& image,
                            std::vector<engine::rtti::TypeInfo>& types,
                            std::unordered_map<std::uint64_t, std::size_t>& index) {
    for (const auto& section : sections) {
        if (!contains_typeinfo_section(section.name) || section.size < 2 * kPointerSize) {
            continue;
        }
        for (std::size_t offset = 0; offset + 2 * kPointerSize <= section.size;
             offset += kPointerSize) {
            const std::uint64_t address = section.addr + offset;
            std::uint64_t vtable_ptr = 0;
            std::uint64_t name_ptr = 0;
            if (!read_pointer(image, address, vtable_ptr)) {
                continue;
            }
            if (!read_pointer(image, address + kPointerSize, name_ptr)) {
                continue;
            }
            std::string name;
            if (!read_cstring(image, name_ptr, name)) {
                continue;
            }
            engine::rtti::TypeInfo info;
            info.name = std::move(name);
            info.address = address;
            info.name_address = name_ptr;
            info.vtable_address = vtable_ptr;
            index[address] = types.size();
            types.push_back(std::move(info));
        }
    }
}

void scan_vtables(const std::vector<engine::BinarySection>& sections,
                  const std::vector<engine::BinarySegment>& segments,
                  const engine::LoadedImage& image,
                  const std::vector<engine::rtti::TypeInfo>& types,
                  const std::unordered_map<std::uint64_t, std::size_t>& typeinfo_index,
                  std::vector<engine::rtti::VtableInfo>& out,
                  std::unordered_map<std::uint64_t, std::size_t>& vtable_index) {
    std::unordered_set<std::uint64_t> seen;
    for (const auto& section : sections) {
        if (section.size < 3 * kPointerSize) {
            continue;
        }
        for (std::size_t offset = 0; offset + 3 * kPointerSize <= section.size;
             offset += kPointerSize) {
            const std::uint64_t entry_addr = section.addr + offset;
            if (seen.find(entry_addr) != seen.end()) {
                continue;
            }
            std::uint64_t typeinfo_ptr = 0;
            if (!read_pointer(image, entry_addr, typeinfo_ptr)) {
                continue;
            }
            const auto it = typeinfo_index.find(typeinfo_ptr);
            if (it == typeinfo_index.end()) {
                continue;
            }
            const std::uint64_t functions_base = entry_addr + 2 * kPointerSize;
            std::vector<std::uint64_t> functions;
            std::uint64_t func_addr = functions_base;
            for (std::size_t i = 0; i < kMaxVtableEntries; ++i) {
                std::uint64_t candidate = 0;
                if (!read_pointer(image, func_addr, candidate)) {
                    break;
                }
                if (candidate == 0) {
                    break;
                }
                if (!address_in_executable_segment(segments, candidate)) {
                    break;
                }
                functions.push_back(candidate);
                func_addr += kPointerSize;
            }
            if (functions.empty()) {
                continue;
            }
            seen.insert(entry_addr);
            engine::rtti::VtableInfo info;
            info.address = entry_addr;
            info.type_name = types[it->second].name;
            info.entries = std::move(functions);
            vtable_index[entry_addr] = out.size();
            out.push_back(std::move(info));
        }
    }
}

}  // namespace

namespace engine::rtti {

void RttiCatalog::reset() {
    types_.clear();
    typeinfo_index_.clear();
    vtables_.clear();
    vtable_index_.clear();
}

void RttiCatalog::discover(const std::vector<BinarySection>& sections,
                           const std::vector<BinarySegment>& segments,
                           const LoadedImage& image) {
    reset();
    scan_typeinfo_sections(sections, image, types_, typeinfo_index_);
    scan_vtables(sections, segments, image, types_, typeinfo_index_, vtables_, vtable_index_);
}

const std::vector<TypeInfo>& RttiCatalog::types() const {
    return types_;
}

const std::vector<VtableInfo>& RttiCatalog::vtables() const {
    return vtables_;
}

const TypeInfo* RttiCatalog::find_typeinfo(std::uint64_t address) const {
    const auto it = typeinfo_index_.find(address);
    if (it == typeinfo_index_.end()) {
        return nullptr;
    }
    return &types_[it->second];
}

const VtableInfo* RttiCatalog::find_vtable(std::uint64_t address) const {
    const auto it = vtable_index_.find(address);
    if (it == vtable_index_.end()) {
        return nullptr;
    }
    return &vtables_[it->second];
}

}  // namespace engine::rtti
