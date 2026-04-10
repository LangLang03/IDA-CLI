#include "engine/pe_loader.h"

#include <algorithm>
#include <fstream>
#include <string_view>

namespace engine {

namespace {

constexpr std::uint16_t kDosMagic = 0x5a4d;
constexpr std::uint32_t kPeSignature = 0x00004550;
constexpr std::uint16_t kPeMagic32 = 0x10b;
constexpr std::uint16_t kPeMagic64 = 0x20b;

constexpr std::uint32_t kImageScnMemExecute = 0x20000000;
constexpr std::uint32_t kImageScnMemRead = 0x40000000;
constexpr std::uint32_t kImageScnMemWrite = 0x80000000;

constexpr std::uint32_t kPfExec = 0x1;
constexpr std::uint32_t kPfWrite = 0x2;
constexpr std::uint32_t kPfRead = 0x4;

constexpr std::uint64_t kShfAlloc = 0x2;
constexpr std::uint64_t kShfExecInstr = 0x4;

#pragma pack(push, 1)
struct DosHeader {
    std::uint16_t e_magic;
    std::uint8_t unused[58];
    std::uint32_t e_lfanew;
};

struct FileHeader {
    std::uint16_t machine;
    std::uint16_t number_of_sections;
    std::uint32_t time_date_stamp;
    std::uint32_t pointer_to_symbol_table;
    std::uint32_t number_of_symbols;
    std::uint16_t size_of_optional_header;
    std::uint16_t characteristics;
};

struct SectionHeader {
    char name[8];
    std::uint32_t virtual_size;
    std::uint32_t virtual_address;
    std::uint32_t size_of_raw_data;
    std::uint32_t pointer_to_raw_data;
    std::uint32_t pointer_to_relocations;
    std::uint32_t pointer_to_linenumbers;
    std::uint16_t number_of_relocations;
    std::uint16_t number_of_linenumbers;
    std::uint32_t characteristics;
};
#pragma pack(pop)

bool read_exact(std::ifstream& stream, void* out, std::size_t size) {
    stream.read(static_cast<char*>(out), static_cast<std::streamsize>(size));
    return stream.good();
}

bool read_u16(const std::vector<std::uint8_t>& data, std::size_t offset, std::uint16_t& value) {
    if (offset + 2 > data.size()) {
        return false;
    }
    value = static_cast<std::uint16_t>(data[offset]) |
            (static_cast<std::uint16_t>(data[offset + 1]) << 8);
    return true;
}

bool read_u32(const std::vector<std::uint8_t>& data, std::size_t offset, std::uint32_t& value) {
    if (offset + 4 > data.size()) {
        return false;
    }
    value = static_cast<std::uint32_t>(data[offset]) |
            (static_cast<std::uint32_t>(data[offset + 1]) << 8) |
            (static_cast<std::uint32_t>(data[offset + 2]) << 16) |
            (static_cast<std::uint32_t>(data[offset + 3]) << 24);
    return true;
}

bool read_u64(const std::vector<std::uint8_t>& data, std::size_t offset, std::uint64_t& value) {
    if (offset + 8 > data.size()) {
        return false;
    }
    value = 0;
    for (std::size_t i = 0; i < 8; ++i) {
        value |= static_cast<std::uint64_t>(data[offset + i]) << (i * 8);
    }
    return true;
}

std::uint32_t map_segment_flags(std::uint32_t characteristics) {
    std::uint32_t flags = 0;
    if ((characteristics & kImageScnMemExecute) != 0) {
        flags |= kPfExec;
    }
    if ((characteristics & kImageScnMemWrite) != 0) {
        flags |= kPfWrite;
    }
    if ((characteristics & kImageScnMemRead) != 0) {
        flags |= kPfRead;
    }
    return flags;
}

std::uint64_t map_section_flags(std::uint32_t characteristics) {
    std::uint64_t flags = 0;
    if ((characteristics & (kImageScnMemExecute | kImageScnMemRead | kImageScnMemWrite)) != 0) {
        flags |= kShfAlloc;
    }
    if ((characteristics & kImageScnMemExecute) != 0) {
        flags |= kShfExecInstr;
    }
    return flags;
}

std::string section_name(const char name[8]) {
    std::string out;
    out.reserve(8);
    for (char c : std::string_view(name, 8)) {
        if (c == '\0') {
            break;
        }
        out.push_back(c);
    }
    return out;
}

}  // namespace

bool load_pe(const std::string& path,
             BinaryInfo& info,
             std::vector<BinarySegment>& segments,
             std::string& error) {
    std::vector<BinarySection> sections;
    std::vector<BinarySymbol> symbols;
    std::vector<BinaryRelocation> relocations;
    LoadedImage image;
    return load_pe_image_with_symbols_and_relocations(path,
                                                      info,
                                                      segments,
                                                      sections,
                                                      symbols,
                                                      relocations,
                                                      image,
                                                      error);
}

bool load_pe_image_with_symbols(const std::string& path,
                                BinaryInfo& info,
                                std::vector<BinarySegment>& segments,
                                std::vector<BinarySection>& sections,
                                std::vector<BinarySymbol>& symbols,
                                LoadedImage& image,
                                std::string& error) {
    std::vector<BinaryRelocation> relocations;
    return load_pe_image_with_symbols_and_relocations(path,
                                                      info,
                                                      segments,
                                                      sections,
                                                      symbols,
                                                      relocations,
                                                      image,
                                                      error);
}

bool load_pe_image(const std::string& path,
                   BinaryInfo& info,
                   std::vector<BinarySegment>& segments,
                   std::vector<BinarySection>& sections,
                   LoadedImage& image,
                   std::string& error) {
    std::vector<BinarySymbol> symbols;
    std::vector<BinaryRelocation> relocations;
    return load_pe_image_with_symbols_and_relocations(path,
                                                      info,
                                                      segments,
                                                      sections,
                                                      symbols,
                                                      relocations,
                                                      image,
                                                      error);
}

bool load_pe_image_with_symbols_and_relocations(const std::string& path,
                                                BinaryInfo& info,
                                                std::vector<BinarySegment>& segments,
                                                std::vector<BinarySection>& sections,
                                                std::vector<BinarySymbol>& symbols,
                                                std::vector<BinaryRelocation>& relocations,
                                                LoadedImage& image,
                                                std::string& error) {
    info = {};
    segments.clear();
    sections.clear();
    symbols.clear();
    relocations.clear();
    image.segments.clear();
    error.clear();

    std::ifstream file(path, std::ios::binary);
    if (!file) {
        error = "failed to open file";
        return false;
    }

    file.seekg(0, std::ios::end);
    const std::streamoff file_size = file.tellg();
    if (file_size < static_cast<std::streamoff>(sizeof(DosHeader))) {
        error = "file too small for PE";
        return false;
    }
    file.seekg(0, std::ios::beg);

    DosHeader dos = {};
    if (!read_exact(file, &dos, sizeof(dos))) {
        error = "failed to read DOS header";
        return false;
    }
    if (dos.e_magic != kDosMagic) {
        error = "not a PE file";
        return false;
    }
    if (dos.e_lfanew == 0 || dos.e_lfanew > static_cast<std::uint32_t>(file_size - 4)) {
        error = "invalid PE header offset";
        return false;
    }

    file.seekg(static_cast<std::streamoff>(dos.e_lfanew), std::ios::beg);
    std::uint32_t signature = 0;
    if (!read_exact(file, &signature, sizeof(signature))) {
        error = "failed to read PE signature";
        return false;
    }
    if (signature != kPeSignature) {
        error = "invalid PE signature";
        return false;
    }

    FileHeader file_header = {};
    if (!read_exact(file, &file_header, sizeof(file_header))) {
        error = "failed to read PE file header";
        return false;
    }
    if (file_header.number_of_sections == 0) {
        error = "PE has no sections";
        return false;
    }

    std::vector<std::uint8_t> optional_header;
    optional_header.resize(file_header.size_of_optional_header);
    if (!optional_header.empty()) {
        if (!read_exact(file, optional_header.data(), optional_header.size())) {
            error = "failed to read optional header";
            return false;
        }
    }

    std::uint16_t magic = 0;
    if (!read_u16(optional_header, 0, magic)) {
        error = "invalid optional header";
        return false;
    }
    const bool is_64 = (magic == kPeMagic64);
    if (magic != kPeMagic32 && magic != kPeMagic64) {
        error = "unsupported PE optional header magic";
        return false;
    }

    std::uint32_t entry_rva = 0;
    if (!read_u32(optional_header, 16, entry_rva)) {
        error = "invalid PE entry point";
        return false;
    }

    std::uint64_t image_base = 0;
    if (is_64) {
        if (!read_u64(optional_header, 24, image_base)) {
            error = "invalid PE image base";
            return false;
        }
    } else {
        std::uint32_t base32 = 0;
        if (!read_u32(optional_header, 28, base32)) {
            error = "invalid PE image base";
            return false;
        }
        image_base = base32;
    }

    std::uint32_t size_of_headers = 0;
    if (!read_u32(optional_header, is_64 ? 60 : 60, size_of_headers)) {
        error = "invalid PE header size";
        return false;
    }

    info.format = BinaryFormat::kPe;
    info.is_64 = is_64;
    info.little_endian = true;
    info.entry = image_base + entry_rva;

    if (size_of_headers > 0) {
        const std::size_t header_size = static_cast<std::size_t>(size_of_headers);
        LoadedSegment loaded = {};
        loaded.vaddr = image_base;
        loaded.memsz = header_size;
        loaded.data.resize(header_size, 0);

        file.seekg(0, std::ios::beg);
        const std::size_t to_read =
            static_cast<std::size_t>(std::min<std::streamoff>(file_size, size_of_headers));
        if (to_read > 0) {
            if (!read_exact(file, loaded.data.data(), to_read)) {
                error = "failed to read PE headers";
                return false;
            }
        }

        BinarySegment seg = {};
        seg.type = 0;
        seg.flags = kPfRead;
        seg.offset = 0;
        seg.vaddr = image_base;
        seg.filesz = size_of_headers;
        seg.memsz = size_of_headers;
        segments.push_back(seg);
        image.segments.push_back(std::move(loaded));
    }

    const std::streamoff section_headers_offset =
        static_cast<std::streamoff>(dos.e_lfanew) + 4 + sizeof(FileHeader) +
        static_cast<std::streamoff>(file_header.size_of_optional_header);
    if (section_headers_offset < 0 || section_headers_offset > file_size) {
        error = "invalid section header offset";
        return false;
    }
    file.seekg(section_headers_offset, std::ios::beg);

    for (std::uint16_t i = 0; i < file_header.number_of_sections; ++i) {
        SectionHeader sh = {};
        if (!read_exact(file, &sh, sizeof(sh))) {
            error = "failed to read section header";
            return false;
        }

        const std::uint32_t mem_flags = map_segment_flags(sh.characteristics);
        const std::uint64_t sec_flags = map_section_flags(sh.characteristics);
        const std::uint32_t raw_size = sh.size_of_raw_data;
        const std::uint32_t virtual_size = sh.virtual_size;
        std::uint64_t mem_size = virtual_size != 0 ? virtual_size : raw_size;
        if (mem_size == 0) {
            continue;
        }
        if (sh.pointer_to_raw_data > static_cast<std::uint32_t>(file_size)) {
            error = "section raw data offset out of range";
            return false;
        }
        if (raw_size > 0 && sh.pointer_to_raw_data + raw_size > static_cast<std::uint32_t>(file_size)) {
            error = "section raw data out of range";
            return false;
        }

        BinarySection section = {};
        section.name = section_name(sh.name);
        section.type = sh.characteristics;
        section.flags = sec_flags;
        section.addr = image_base + sh.virtual_address;
        section.offset = sh.pointer_to_raw_data;
        section.size = mem_size;
        sections.push_back(section);

        BinarySegment segment = {};
        segment.type = 0;
        segment.flags = mem_flags;
        segment.offset = sh.pointer_to_raw_data;
        segment.vaddr = image_base + sh.virtual_address;
        segment.filesz = raw_size;
        segment.memsz = mem_size;
        segments.push_back(segment);

        LoadedSegment loaded = {};
        loaded.vaddr = segment.vaddr;
        loaded.memsz = mem_size;
        loaded.data.resize(static_cast<std::size_t>(mem_size), 0);
        if (raw_size > 0) {
            file.seekg(static_cast<std::streamoff>(sh.pointer_to_raw_data), std::ios::beg);
            if (!file.good()) {
                error = "failed to seek section data";
                return false;
            }
            if (!read_exact(file, loaded.data.data(), raw_size)) {
                error = "failed to read section data";
                return false;
            }
        }
        image.segments.push_back(std::move(loaded));
    }

    info.ph_num = static_cast<std::uint16_t>(segments.size());
    info.sh_num = static_cast<std::uint16_t>(sections.size());
    return true;
}

}  // namespace engine
