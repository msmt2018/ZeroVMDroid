#include "zerodroid/userspace_engine/guest_linker.h"
#include "zerodroid/userspace_engine/guest_object_graph.h"

#include <algorithm>
#include <elf.h>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace zerodroid::userspace {
namespace {

bool add_overflow(std::uint64_t left, std::uint64_t right, std::uint64_t& output) noexcept {
    if (right > std::numeric_limits<std::uint64_t>::max() - left) {
        return true;
    }
    output = left + right;
    return false;
}

bool multiply_overflow(
    std::uint64_t left,
    std::uint64_t right,
    std::uint64_t& output) noexcept {
    if (left != 0U && right > std::numeric_limits<std::uint64_t>::max() / left) {
        return true;
    }
    output = left * right;
    return false;
}

std::uint32_t sysv_elf_hash(const std::string& name) noexcept {
    std::uint32_t hash = 0U;
    for (const unsigned char character : name) {
        hash = (hash << 4U) + static_cast<std::uint32_t>(character);
        const std::uint32_t high = hash & 0xf0000000U;
        if (high != 0U) {
            hash ^= high >> 24U;
        }
        hash &= ~high;
    }
    return hash;
}

bool add_signed(
    std::uint64_t base,
    std::int64_t addend,
    std::uint64_t& output) noexcept {
    if (addend >= 0) {
        return !add_overflow(base, static_cast<std::uint64_t>(addend), output);
    }
    const std::uint64_t magnitude =
        static_cast<std::uint64_t>(-(addend + 1)) + 1U;
    if (magnitude > base) {
        return false;
    }
    output = base - magnitude;
    return true;
}

bool mapped_range(
    const LoadedGuestElf& image,
    std::uint64_t address,
    std::uint64_t size) noexcept {
    const std::uint64_t begin = image.memory.guest_base();
    std::uint64_t end = 0U;
    if (!image.memory.valid() ||
        add_overflow(begin, image.memory.size(), end) ||
        address < begin || address > end) {
        return false;
    }
    return size <= end - address;
}

bool runtime_address(
    const LoadedGuestElf& image,
    std::uint64_t virtual_address,
    std::uint64_t& output) noexcept {
    return !add_overflow(
        static_cast<std::uint64_t>(image.load_bias), virtual_address, output);
}

bool readable_range(
    const LoadedGuestElf& image,
    std::uint64_t address,
    std::uint64_t size) noexcept {
    if (address < image.load_bias) {
        return false;
    }
    const std::uint64_t virtual_address = address - image.load_bias;
    for (const GuestElfLoadSegment& segment : image.load_segments) {
        if (segment.type != PT_LOAD ||
            !has_protection(segment.protection, GuestMemoryProtection::Read)) {
            continue;
        }
        std::uint64_t segment_end = 0U;
        if (add_overflow(segment.virtual_address, segment.memory_size, segment_end)) {
            return false;
        }
        if (virtual_address >= segment.virtual_address &&
            virtual_address <= segment_end &&
            size <= segment_end - virtual_address) {
            return true;
        }
    }
    return false;
}

bool writable_range(
    const LoadedGuestElf& image,
    std::uint64_t address,
    std::uint64_t size) noexcept {
    const std::uint64_t bias = image.load_bias;
    if (address < bias) {
        return false;
    }
    const std::uint64_t virtual_address = address - bias;
    for (const GuestElfLoadSegment& segment : image.load_segments) {
        if (segment.type != PT_LOAD ||
            !has_protection(segment.protection, GuestMemoryProtection::Write)) {
            continue;
        }
        std::uint64_t segment_end = 0U;
        if (add_overflow(segment.virtual_address, segment.memory_size, segment_end)) {
            return false;
        }
        if (virtual_address >= segment.virtual_address &&
            virtual_address <= segment_end &&
            size <= segment_end - virtual_address) {
            return true;
        }
    }
    return false;
}

bool load_segment_range(
    const LoadedGuestElf& image,
    std::uint64_t address,
    std::uint64_t size) noexcept {
    if (address < image.load_bias) {
        return false;
    }
    const std::uint64_t virtual_address = address - image.load_bias;
    for (const GuestElfLoadSegment& segment : image.load_segments) {
        if (segment.type != PT_LOAD) {
            continue;
        }
        std::uint64_t segment_end = 0U;
        if (add_overflow(segment.virtual_address, segment.memory_size, segment_end)) {
            return false;
        }
        if (virtual_address >= segment.virtual_address &&
            virtual_address < segment_end &&
            size <= segment_end - virtual_address) {
            return true;
        }
    }
    return false;
}

EngineError read_guest(
    const LoadedGuestElf& image,
    std::uint64_t address,
    void* destination,
    std::size_t size) {
    if (!mapped_range(image, address, size) ||
        !readable_range(image, address, size)) {
        return {EngineErrorCode::InvalidArgument,
                "dynamic ELF address is outside readable PT_LOAD memory"};
    }
    const std::uint64_t offset = address - image.memory.guest_base();
    if (offset > std::numeric_limits<std::size_t>::max()) {
        return {EngineErrorCode::InvalidArgument, "dynamic ELF offset exceeds host size"};
    }
    return image.memory.read(static_cast<std::size_t>(offset), destination, size);
}

EngineResult<std::string> read_string(
    const LoadedGuestElf& image,
    std::uint64_t table,
    std::uint64_t table_size,
    std::uint64_t index) {
    if (index >= table_size || !mapped_range(image, table, table_size)) {
        return EngineResult<std::string>::failure(
            EngineErrorCode::InvalidArgument,
            "dynamic string-table index or range is out of bounds");
    }
    std::uint64_t string_address = 0U;
    if (add_overflow(table, index, string_address)) {
        return EngineResult<std::string>::failure(
            EngineErrorCode::InvalidArgument, "dynamic string address overflows");
    }

    std::string value;
    const std::uint64_t maximum = table_size - index;
    for (std::uint64_t offset = 0U; offset < maximum; ++offset) {
        std::uint64_t address = 0U;
        if (add_overflow(string_address, offset, address)) {
            return EngineResult<std::string>::failure(
                EngineErrorCode::InvalidArgument, "dynamic string address overflows");
        }
        char character = '\0';
        const EngineError error = read_guest(image, address, &character, 1U);
        if (!error.ok()) {
            return EngineResult<std::string>::failure(error.code, error.message);
        }
        if (character == '\0') {
            return EngineResult<std::string>::success(std::move(value));
        }
        value.push_back(character);
    }
    return EngineResult<std::string>::failure(
        EngineErrorCode::InvalidArgument, "unterminated dynamic string");
}

struct PendingRelocation final {
    std::size_t offset{0U};
    std::uint64_t value{0U};
};

}  // namespace

GuestLinker::GuestLinker(GuestLinkerOptions options)
    : options_(options) {}

EngineResult<GuestElfDynamicInfo> GuestLinker::inspect(
    const LoadedGuestElf& image) const {
    if (!image.memory.valid() ||
        image.image_begin != image.memory.guest_base() ||
        image.image_end < image.image_begin ||
        image.image_end - image.image_begin != image.memory.size()) {
        return EngineResult<GuestElfDynamicInfo>::failure(
            EngineErrorCode::InvalidArgument, "invalid loaded ELF mapping");
    }

    std::uint64_t dynamic_address = 0U;
    std::uint64_t dynamic_size = 0U;
    for (const GuestElfLoadSegment& segment : image.load_segments) {
        if (segment.type != PT_DYNAMIC) {
            continue;
        }
        if (!runtime_address(image, segment.virtual_address, dynamic_address)) {
            return EngineResult<GuestElfDynamicInfo>::failure(
                EngineErrorCode::InvalidArgument, "PT_DYNAMIC address overflows");
        }
        dynamic_size = segment.memory_size;
        break;
    }
    if (dynamic_size == 0U) {
        return EngineResult<GuestElfDynamicInfo>::success({});
    }
    if (dynamic_size % sizeof(Elf64_Dyn) != 0U ||
        !mapped_range(image, dynamic_address, dynamic_size)) {
        return EngineResult<GuestElfDynamicInfo>::failure(
            EngineErrorCode::InvalidArgument, "PT_DYNAMIC range is invalid");
    }

    GuestElfDynamicInfo info{};
#ifdef PT_GNU_RELRO
    bool relro_found = false;
    for (const GuestElfLoadSegment& segment : image.load_segments) {
        if (segment.type != PT_GNU_RELRO) {
            continue;
        }
        if (relro_found || segment.memory_size == 0U ||
            !runtime_address(image, segment.virtual_address, info.relro_address) ||
            !load_segment_range(image, info.relro_address, segment.memory_size) ||
            !readable_range(image, info.relro_address, segment.memory_size)) {
            return EngineResult<GuestElfDynamicInfo>::failure(
                EngineErrorCode::InvalidArgument,
                "PT_GNU_RELRO is duplicated or outside readable PT_LOAD memory");
        }
        info.relro_size = segment.memory_size;
        relro_found = true;
    }
#endif
    std::vector<std::uint64_t> needed_offsets;
    std::optional<std::uint64_t> soname_offset;
    std::optional<std::uint64_t> rpath_offset;
    std::optional<std::uint64_t> runpath_offset;
    bool terminated = false;
    bool has_rel = false;
    bool has_rel_size = false;
    bool has_rel_entry = false;
    bool has_relr = false;
    bool has_android_rel = false;
    bool has_android_rela = false;
    bool has_versym = false;
    bool has_verdef = false;
    bool has_verdefnum = false;
    bool has_verneed = false;
    bool has_verneednum = false;
    const std::size_t count = static_cast<std::size_t>(
        dynamic_size / sizeof(Elf64_Dyn));
    if (count > options_.maximum_dynamic_entries) {
        return EngineResult<GuestElfDynamicInfo>::failure(
            EngineErrorCode::ResourceExhausted, "PT_DYNAMIC exceeds entry limit");
    }

    for (std::size_t index = 0U; index < count; ++index) {
        std::uint64_t entry_address = 0U;
        std::uint64_t entry_offset = 0U;
        if (multiply_overflow(index, sizeof(Elf64_Dyn), entry_offset) ||
            add_overflow(dynamic_address, entry_offset, entry_address)) {
            return EngineResult<GuestElfDynamicInfo>::failure(
                EngineErrorCode::InvalidArgument, "PT_DYNAMIC entry address overflows");
        }
        Elf64_Dyn entry{};
        const EngineError error = read_guest(
            image, entry_address, &entry, sizeof(entry));
        if (!error.ok()) {
            return EngineResult<GuestElfDynamicInfo>::failure(error.code, error.message);
        }
        if (entry.d_tag == DT_NULL) {
            terminated = true;
            break;
        }
        switch (entry.d_tag) {
            case DT_NEEDED:
                if (needed_offsets.size() >= options_.maximum_dependencies) {
                    return EngineResult<GuestElfDynamicInfo>::failure(
                        EngineErrorCode::ResourceExhausted,
                        "DT_NEEDED count exceeds limit");
                }
                needed_offsets.push_back(entry.d_un.d_val);
                break;
            case DT_SONAME:
                if (soname_offset.has_value()) {
                    return EngineResult<GuestElfDynamicInfo>::failure(
                        EngineErrorCode::InvalidArgument, "duplicate DT_SONAME entry");
                }
                soname_offset = entry.d_un.d_val;
                break;
            case DT_RPATH:
                if (rpath_offset.has_value()) {
                    return EngineResult<GuestElfDynamicInfo>::failure(
                        EngineErrorCode::InvalidArgument, "duplicate DT_RPATH entry");
                }
                rpath_offset = entry.d_un.d_val;
                break;
            case DT_RUNPATH:
                if (runpath_offset.has_value()) {
                    return EngineResult<GuestElfDynamicInfo>::failure(
                        EngineErrorCode::InvalidArgument, "duplicate DT_RUNPATH entry");
                }
                runpath_offset = entry.d_un.d_val;
                break;
            case DT_STRTAB: info.string_table = entry.d_un.d_ptr; break;
            case DT_STRSZ: info.string_table_size = entry.d_un.d_val; break;
            case DT_SYMTAB: info.symbol_table = entry.d_un.d_ptr; break;
            case DT_SYMENT: info.symbol_entry_size = entry.d_un.d_val; break;
#ifdef DT_VERSYM
            case DT_VERSYM:
                info.symbol_version_table = entry.d_un.d_ptr;
                has_versym = true;
                break;
#endif
#ifdef DT_VERDEF
            case DT_VERDEF:
                info.version_definition_table = entry.d_un.d_ptr;
                has_verdef = true;
                break;
#endif
#ifdef DT_VERDEFNUM
            case DT_VERDEFNUM:
                info.version_definition_count = entry.d_un.d_val;
                has_verdefnum = true;
                break;
#endif
#ifdef DT_VERNEED
            case DT_VERNEED:
                info.version_requirement_table = entry.d_un.d_ptr;
                has_verneed = true;
                break;
#endif
#ifdef DT_VERNEEDNUM
            case DT_VERNEEDNUM:
                info.version_requirement_count = entry.d_un.d_val;
                has_verneednum = true;
                break;
#endif
            case DT_HASH: info.sysv_hash = entry.d_un.d_ptr; break;
#ifdef DT_GNU_HASH
            case DT_GNU_HASH: info.gnu_hash = entry.d_un.d_ptr; break;
#endif
            case DT_RELA: info.rela_table = entry.d_un.d_ptr; break;
            case DT_RELASZ: info.rela_size = entry.d_un.d_val; break;
            case DT_RELAENT: info.rela_entry_size = entry.d_un.d_val; break;
            case DT_JMPREL: info.jump_relocation_table = entry.d_un.d_ptr; break;
            case DT_PLTRELSZ: info.jump_relocation_size = entry.d_un.d_val; break;
            case DT_PLTREL: info.jump_relocation_kind = entry.d_un.d_val; break;
            case DT_REL: has_rel = true; break;
            case DT_RELSZ: has_rel_size = true; break;
            case DT_RELENT: has_rel_entry = true; break;
#ifdef DT_RELR
            case DT_RELR: has_relr = true; break;
#endif
#ifdef DT_RELRSZ
            case DT_RELRSZ: has_relr = true; break;
#endif
#ifdef DT_RELRENT
            case DT_RELRENT: has_relr = true; break;
#endif
            default:
                if (static_cast<std::uint64_t>(entry.d_tag) == 0x6000000fULL ||
                    static_cast<std::uint64_t>(entry.d_tag) == 0x60000010ULL) {
                    has_android_rel = true;
                }
                if (static_cast<std::uint64_t>(entry.d_tag) == 0x60000011ULL ||
                    static_cast<std::uint64_t>(entry.d_tag) == 0x60000012ULL) {
                    has_android_rela = true;
                }
                break;
        }
    }
    if (!terminated) {
        return EngineResult<GuestElfDynamicInfo>::failure(
            EngineErrorCode::InvalidArgument, "PT_DYNAMIC has no DT_NULL terminator");
    }
    if (has_rel || has_rel_size || has_rel_entry || has_relr ||
        has_android_rel || has_android_rela) {
        return EngineResult<GuestElfDynamicInfo>::failure(
            EngineErrorCode::InvalidArgument,
            "DT_REL, DT_RELR and Android packed relocations are not supported");
    }

    if (!needed_offsets.empty() || soname_offset.has_value() ||
        rpath_offset.has_value() || runpath_offset.has_value()) {
        if (info.string_table == 0U || info.string_table_size == 0U) {
            return EngineResult<GuestElfDynamicInfo>::failure(
                EngineErrorCode::InvalidArgument,
                "dynamic string references require a valid DT_STRTAB");
        }
        std::uint64_t string_address = 0U;
        if (!runtime_address(image, info.string_table, string_address) ||
            !mapped_range(image, string_address, info.string_table_size) ||
            !readable_range(image, string_address, info.string_table_size)) {
            return EngineResult<GuestElfDynamicInfo>::failure(
                EngineErrorCode::InvalidArgument, "DT_STRTAB range is invalid");
        }
        for (const std::uint64_t offset : needed_offsets) {
            auto name = read_string(
                image, string_address, info.string_table_size, offset);
            if (!name.ok() || name.value.empty()) {
                return EngineResult<GuestElfDynamicInfo>::failure(
                    EngineErrorCode::InvalidArgument, "invalid DT_NEEDED library name");
            }
            info.dependencies.push_back({std::move(name.value)});
        }
        if (soname_offset.has_value()) {
            auto value = read_string(
                image, string_address, info.string_table_size, *soname_offset);
            if (!value.ok() || value.value.empty() ||
                value.value.find('/') != std::string::npos) {
                return EngineResult<GuestElfDynamicInfo>::failure(
                    EngineErrorCode::InvalidArgument, "invalid DT_SONAME value");
            }
            info.soname = std::move(value.value);
        }
        if (rpath_offset.has_value()) {
            auto value = read_string(
                image, string_address, info.string_table_size, *rpath_offset);
            if (!value.ok()) {
                return EngineResult<GuestElfDynamicInfo>::failure(
                    value.error.code, value.error.message);
            }
            info.rpath = std::move(value.value);
        }
        if (runpath_offset.has_value()) {
            auto value = read_string(
                image, string_address, info.string_table_size, *runpath_offset);
            if (!value.ok()) {
                return EngineResult<GuestElfDynamicInfo>::failure(
                    value.error.code, value.error.message);
            }
            info.runpath = std::move(value.value);
        }
    }

    if (info.sysv_hash != 0U) {
        std::uint64_t hash_address = 0U;
        std::uint32_t hash_header[2] = {0U, 0U};
        if (!runtime_address(image, info.sysv_hash, hash_address)) {
            return EngineResult<GuestElfDynamicInfo>::failure(
                EngineErrorCode::InvalidArgument, "DT_HASH address overflows");
        }
        const EngineError hash_read = read_guest(
            image, hash_address, hash_header, sizeof(hash_header));
        if (!hash_read.ok()) {
            return EngineResult<GuestElfDynamicInfo>::failure(
                hash_read.code, hash_read.message);
        }
        std::uint64_t words = 0U;
        std::uint64_t bytes = 0U;
        if (hash_header[0] == 0U || hash_header[1] == 0U ||
            add_overflow(hash_header[0], hash_header[1], words) ||
            multiply_overflow(words, sizeof(std::uint32_t), bytes) ||
            add_overflow(bytes, sizeof(hash_header), bytes) ||
            !readable_range(image, hash_address, bytes)) {
            return EngineResult<GuestElfDynamicInfo>::failure(
                EngineErrorCode::InvalidArgument, "DT_HASH table is invalid or out of bounds");
        }
        info.symbol_count = hash_header[1];
    }

#ifdef DT_GNU_HASH
    if (info.gnu_hash != 0U) {
        std::uint64_t hash_address = 0U;
        if (!runtime_address(image, info.gnu_hash, hash_address)) {
            return EngineResult<GuestElfDynamicInfo>::failure(
                EngineErrorCode::InvalidArgument, "DT_GNU_HASH address overflows");
        }
        std::uint32_t header[4] = {0U, 0U, 0U, 0U};
        EngineError hash_read = read_guest(image, hash_address, header, sizeof(header));
        if (!hash_read.ok()) {
            return EngineResult<GuestElfDynamicInfo>::failure(
                hash_read.code, hash_read.message);
        }
        const std::uint32_t bucket_count = header[0];
        const std::uint32_t symbol_offset = header[1];
        const std::uint32_t bloom_count = header[2];
        if (bucket_count == 0U || bloom_count == 0U ||
            bloom_count > options_.maximum_symbols) {
            return EngineResult<GuestElfDynamicInfo>::failure(
                EngineErrorCode::InvalidArgument, "DT_GNU_HASH header is invalid");
        }
        std::uint64_t bloom_bytes = 0U;
        std::uint64_t bucket_bytes = 0U;
        std::uint64_t buckets_address = 0U;
        std::uint64_t chains_address = 0U;
        if (multiply_overflow(bloom_count, sizeof(Elf64_Xword), bloom_bytes) ||
            multiply_overflow(bucket_count, sizeof(std::uint32_t), bucket_bytes) ||
            add_overflow(hash_address, sizeof(header), buckets_address) ||
            add_overflow(buckets_address, bloom_bytes, buckets_address) ||
            add_overflow(buckets_address, bucket_bytes, chains_address) ||
            !readable_range(image, hash_address,
                sizeof(header) + bloom_bytes + bucket_bytes)) {
            return EngineResult<GuestElfDynamicInfo>::failure(
                EngineErrorCode::InvalidArgument, "DT_GNU_HASH fixed tables are out of bounds");
        }
        std::uint64_t maximum_chain_bytes = 0U;
        bool chain_range_found = false;
        for (const GuestElfLoadSegment& segment : image.load_segments) {
            if (segment.type != PT_LOAD ||
                !has_protection(segment.protection, GuestMemoryProtection::Read)) {
                continue;
            }
            std::uint64_t segment_end = 0U;
            std::uint64_t runtime_begin = 0U;
            std::uint64_t runtime_end = 0U;
            if (add_overflow(segment.virtual_address, segment.memory_size, segment_end) ||
                !runtime_address(image, segment.virtual_address, runtime_begin) ||
                !runtime_address(image, segment_end, runtime_end)) {
                continue;
            }
            if (chains_address >= runtime_begin && chains_address <= runtime_end) {
                maximum_chain_bytes = runtime_end - chains_address;
                chain_range_found = true;
                break;
            }
        }
        if (!chain_range_found || maximum_chain_bytes < sizeof(std::uint32_t)) {
            return EngineResult<GuestElfDynamicInfo>::failure(
                EngineErrorCode::InvalidArgument, "DT_GNU_HASH chains are outside readable PT_LOAD");
        }
        std::uint64_t maximum_chain_count = maximum_chain_bytes / sizeof(std::uint32_t);
        if (maximum_chain_count > options_.maximum_symbols) {
            maximum_chain_count = options_.maximum_symbols;
        }
        std::uint64_t derived_count = symbol_offset;
        for (std::uint32_t bucket_index = 0U; bucket_index < bucket_count; ++bucket_index) {
            std::uint64_t bucket_offset = 0U;
            std::uint64_t bucket_address = 0U;
            if (multiply_overflow(bucket_index, sizeof(std::uint32_t), bucket_offset) ||
                add_overflow(buckets_address, bucket_offset, bucket_address)) {
                return EngineResult<GuestElfDynamicInfo>::failure(
                    EngineErrorCode::InvalidArgument, "DT_GNU_HASH bucket address overflows");
            }
            std::uint32_t symbol_index = 0U;
            hash_read = read_guest(image, bucket_address, &symbol_index, sizeof(symbol_index));
            if (!hash_read.ok()) {
                return EngineResult<GuestElfDynamicInfo>::failure(
                    hash_read.code, hash_read.message);
            }
            if (symbol_index == 0U) {
                continue;
            }
            if (symbol_index < symbol_offset) {
                return EngineResult<GuestElfDynamicInfo>::failure(
                    EngineErrorCode::InvalidArgument, "DT_GNU_HASH bucket precedes symbol offset");
            }
            std::uint64_t chain_index = static_cast<std::uint64_t>(symbol_index) - symbol_offset;
            bool terminated_chain = false;
            while (chain_index < maximum_chain_count) {
                std::uint64_t chain_offset = 0U;
                std::uint64_t chain_address = 0U;
                if (multiply_overflow(chain_index, sizeof(std::uint32_t), chain_offset) ||
                    add_overflow(chains_address, chain_offset, chain_address)) {
                    return EngineResult<GuestElfDynamicInfo>::failure(
                        EngineErrorCode::InvalidArgument, "DT_GNU_HASH chain address overflows");
                }
                std::uint32_t chain_value = 0U;
                hash_read = read_guest(image, chain_address, &chain_value, sizeof(chain_value));
                if (!hash_read.ok()) {
                    return EngineResult<GuestElfDynamicInfo>::failure(
                        hash_read.code, hash_read.message);
                }
                const std::uint64_t current_symbol =
                    static_cast<std::uint64_t>(symbol_offset) + chain_index;
                if (current_symbol >= options_.maximum_symbols) {
                    return EngineResult<GuestElfDynamicInfo>::failure(
                        EngineErrorCode::ResourceExhausted, "GNU hash symbol count exceeds limit");
                }
                derived_count = std::max(derived_count, current_symbol + 1U);
                if ((chain_value & 1U) != 0U) {
                    terminated_chain = true;
                    break;
                }
                ++chain_index;
            }
            if (!terminated_chain) {
                return EngineResult<GuestElfDynamicInfo>::failure(
                    EngineErrorCode::InvalidArgument, "DT_GNU_HASH chain is unterminated");
            }
        }
        info.symbol_count = std::max(info.symbol_count, derived_count);
    }
#endif

    if (info.symbol_count > options_.maximum_symbols) {
        return EngineResult<GuestElfDynamicInfo>::failure(
            EngineErrorCode::ResourceExhausted, "dynamic symbol count exceeds configured limit");
    }
    if (info.symbol_count != 0U) {
        if (info.symbol_table == 0U || info.symbol_entry_size != sizeof(Elf64_Sym) ||
            info.string_table == 0U || info.string_table_size == 0U) {
            return EngineResult<GuestElfDynamicInfo>::failure(
                EngineErrorCode::InvalidArgument, "dynamic symbol metadata is incomplete");
        }
        std::uint64_t symbol_bytes = 0U;
        std::uint64_t symbol_address = 0U;
        if (multiply_overflow(info.symbol_count, sizeof(Elf64_Sym), symbol_bytes) ||
            !runtime_address(image, info.symbol_table, symbol_address) ||
            !readable_range(image, symbol_address, symbol_bytes)) {
            return EngineResult<GuestElfDynamicInfo>::failure(
                EngineErrorCode::InvalidArgument, "dynamic symbol table is out of bounds");
        }
    }

    std::uint64_t version_string_address = 0U;
    if ((has_verdef || has_verneed) &&
        (info.string_table == 0U ||
         info.string_table_size == 0U ||
         !runtime_address(image, info.string_table, version_string_address) ||
         !readable_range(image, version_string_address, info.string_table_size))) {
        return EngineResult<GuestElfDynamicInfo>::failure(
            EngineErrorCode::InvalidArgument,
            "ELF version metadata requires a valid readable DT_STRTAB");
    }

    if (has_verdef != has_verdefnum || has_verneed != has_verneednum) {
        return EngineResult<GuestElfDynamicInfo>::failure(
            EngineErrorCode::InvalidArgument,
            "ELF version definition/requirement address and count tags are incomplete");
    }
    if ((has_versym && info.symbol_version_table == 0U) ||
        (has_verdef && info.version_definition_table == 0U) ||
        (has_verneed && info.version_requirement_table == 0U) ||
        (has_verdef && info.version_definition_count == 0U) ||
        (has_verneed && info.version_requirement_count == 0U) ||
        info.version_definition_count > options_.maximum_dynamic_entries ||
        info.version_requirement_count > options_.maximum_dynamic_entries) {
        return EngineResult<GuestElfDynamicInfo>::failure(
            EngineErrorCode::ResourceExhausted,
            "ELF version definition or requirement count is invalid or exceeds limit");
    }
    if ((has_versym || has_verdef || has_verneed) && info.symbol_count == 0U) {
        return EngineResult<GuestElfDynamicInfo>::failure(
            EngineErrorCode::InvalidArgument,
            "ELF symbol version metadata requires a validated dynamic symbol table");
    }

    if (has_versym) {
        std::uint64_t versym_address = 0U;
        std::uint64_t versym_bytes = 0U;
        if (multiply_overflow(info.symbol_count, sizeof(Elf64_Half), versym_bytes) ||
            !runtime_address(image, info.symbol_version_table, versym_address) ||
            !readable_range(image, versym_address, versym_bytes)) {
            return EngineResult<GuestElfDynamicInfo>::failure(
                EngineErrorCode::InvalidArgument,
                "DT_VERSYM table is outside readable PT_LOAD memory");
        }
        info.symbol_version_indices.resize(
            static_cast<std::size_t>(info.symbol_count));
        const EngineError version_read = read_guest(
            image,
            versym_address,
            info.symbol_version_indices.data(),
            static_cast<std::size_t>(versym_bytes));
        if (!version_read.ok()) {
            return EngineResult<GuestElfDynamicInfo>::failure(
                version_read.code, version_read.message);
        }
    }

    if (has_verdef) {
        std::uint64_t current_address = 0U;
        if (!runtime_address(image, info.version_definition_table, current_address)) {
            return EngineResult<GuestElfDynamicInfo>::failure(
                EngineErrorCode::InvalidArgument, "DT_VERDEF address overflows");
        }
        for (std::uint64_t index = 0U;
             index < info.version_definition_count;
             ++index) {
            Elf64_Verdef definition{};
            const EngineError definition_read = read_guest(
                image, current_address, &definition, sizeof(definition));
            if (!definition_read.ok()) {
                return EngineResult<GuestElfDynamicInfo>::failure(
                    definition_read.code, definition_read.message);
            }
            if (definition.vd_version != VER_DEF_CURRENT ||
                definition.vd_cnt == 0U ||
                definition.vd_aux < sizeof(Elf64_Verdef) ||
                (definition.vd_ndx & 0x7fffU) <= 1U) {
                return EngineResult<GuestElfDynamicInfo>::failure(
                    EngineErrorCode::InvalidArgument, "DT_VERDEF record is malformed");
            }
            std::uint64_t auxiliary_address = 0U;
            if (add_overflow(current_address, definition.vd_aux, auxiliary_address)) {
                return EngineResult<GuestElfDynamicInfo>::failure(
                    EngineErrorCode::InvalidArgument, "DT_VERDEF auxiliary address overflows");
            }
            std::string primary_name;
            for (std::uint16_t auxiliary_index = 0U;
                 auxiliary_index < definition.vd_cnt;
                 ++auxiliary_index) {
                Elf64_Verdaux auxiliary{};
                const EngineError auxiliary_read = read_guest(
                    image, auxiliary_address, &auxiliary, sizeof(auxiliary));
                if (!auxiliary_read.ok()) {
                    return EngineResult<GuestElfDynamicInfo>::failure(
                        auxiliary_read.code, auxiliary_read.message);
                }
                auto version_name = read_string(
                    image,
                    version_string_address,
                    info.string_table_size,
                    auxiliary.vda_name);
                if (!version_name.ok() || version_name.value.empty()) {
                    return EngineResult<GuestElfDynamicInfo>::failure(
                        EngineErrorCode::InvalidArgument,
                        "DT_VERDEF contains an invalid version name");
                }
                if (auxiliary_index == 0U) {
                    primary_name = std::move(version_name.value);
                }
                if (auxiliary_index + 1U < definition.vd_cnt) {
                    if (auxiliary.vda_next < sizeof(Elf64_Verdaux) ||
                        add_overflow(
                            auxiliary_address, auxiliary.vda_next, auxiliary_address)) {
                        return EngineResult<GuestElfDynamicInfo>::failure(
                            EngineErrorCode::InvalidArgument,
                            "DT_VERDEF auxiliary chain is malformed");
                    }
                } else if (auxiliary.vda_next != 0U) {
                    return EngineResult<GuestElfDynamicInfo>::failure(
                        EngineErrorCode::InvalidArgument,
                        "DT_VERDEF auxiliary chain exceeds vd_cnt");
                }
            }
            const std::uint16_t definition_index =
                static_cast<std::uint16_t>(definition.vd_ndx & 0x7fffU);
            if (std::any_of(
                    info.version_definitions.begin(),
                    info.version_definitions.end(),
                    [definition_index](const GuestElfVersionDefinition& existing) {
                        return existing.index == definition_index;
                    })) {
                return EngineResult<GuestElfDynamicInfo>::failure(
                    EngineErrorCode::InvalidArgument,
                    "DT_VERDEF contains a duplicate version index");
            }
            info.version_definitions.push_back(GuestElfVersionDefinition{
                definition_index,
                definition.vd_flags,
                definition.vd_hash,
                std::move(primary_name)
            });
            if (index + 1U < info.version_definition_count) {
                if (definition.vd_next < sizeof(Elf64_Verdef) ||
                    add_overflow(current_address, definition.vd_next, current_address)) {
                    return EngineResult<GuestElfDynamicInfo>::failure(
                        EngineErrorCode::InvalidArgument,
                        "DT_VERDEF record chain is malformed");
                }
            } else if (definition.vd_next != 0U) {
                return EngineResult<GuestElfDynamicInfo>::failure(
                    EngineErrorCode::InvalidArgument,
                    "DT_VERDEF has records beyond DT_VERDEFNUM");
            }
        }
    }

    if (has_verneed) {
        std::uint64_t current_address = 0U;
        if (!runtime_address(image, info.version_requirement_table, current_address)) {
            return EngineResult<GuestElfDynamicInfo>::failure(
                EngineErrorCode::InvalidArgument, "DT_VERNEED address overflows");
        }
        for (std::uint64_t index = 0U;
             index < info.version_requirement_count;
             ++index) {
            Elf64_Verneed requirement{};
            const EngineError requirement_read = read_guest(
                image, current_address, &requirement, sizeof(requirement));
            if (!requirement_read.ok()) {
                return EngineResult<GuestElfDynamicInfo>::failure(
                    requirement_read.code, requirement_read.message);
            }
            if (requirement.vn_version != VER_NEED_CURRENT ||
                requirement.vn_cnt == 0U ||
                requirement.vn_aux < sizeof(Elf64_Verneed)) {
                return EngineResult<GuestElfDynamicInfo>::failure(
                    EngineErrorCode::InvalidArgument, "DT_VERNEED record is malformed");
            }
            auto dependency_name = read_string(
                image,
                version_string_address,
                info.string_table_size,
                requirement.vn_file);
            if (!dependency_name.ok() || dependency_name.value.empty()) {
                return EngineResult<GuestElfDynamicInfo>::failure(
                    EngineErrorCode::InvalidArgument,
                    "DT_VERNEED contains an invalid dependency name");
            }
            std::uint64_t auxiliary_address = 0U;
            if (add_overflow(current_address, requirement.vn_aux, auxiliary_address)) {
                return EngineResult<GuestElfDynamicInfo>::failure(
                    EngineErrorCode::InvalidArgument,
                    "DT_VERNEED auxiliary address overflows");
            }
            for (std::uint16_t auxiliary_index = 0U;
                 auxiliary_index < requirement.vn_cnt;
                 ++auxiliary_index) {
                Elf64_Vernaux auxiliary{};
                const EngineError auxiliary_read = read_guest(
                    image, auxiliary_address, &auxiliary, sizeof(auxiliary));
                if (!auxiliary_read.ok()) {
                    return EngineResult<GuestElfDynamicInfo>::failure(
                        auxiliary_read.code, auxiliary_read.message);
                }
                const std::uint16_t version_index =
                    static_cast<std::uint16_t>(auxiliary.vna_other & 0x7fffU);
                auto version_name = read_string(
                    image,
                    version_string_address,
                    info.string_table_size,
                    auxiliary.vna_name);
                if (version_index <= 1U ||
                    !version_name.ok() ||
                    version_name.value.empty()) {
                    return EngineResult<GuestElfDynamicInfo>::failure(
                        EngineErrorCode::InvalidArgument,
                        "DT_VERNEED contains an invalid version index or name");
                }
                const bool duplicate_requirement_index = std::any_of(
                    info.version_requirements.begin(),
                    info.version_requirements.end(),
                    [version_index](
                        const GuestElfVersionRequirement& existing) {
                        return existing.index == version_index;
                    });
                if (duplicate_requirement_index) {
                    return EngineResult<GuestElfDynamicInfo>::failure(
                        EngineErrorCode::InvalidArgument,
                        "DT_VERNEED contains a duplicate version index for one dependency");
                }
                info.version_requirements.push_back(GuestElfVersionRequirement{
                    version_index,
                    auxiliary.vna_flags,
                    auxiliary.vna_hash,
                    dependency_name.value,
                    std::move(version_name.value)
                });
                if (auxiliary_index + 1U < requirement.vn_cnt) {
                    if (auxiliary.vna_next < sizeof(Elf64_Vernaux) ||
                        add_overflow(
                            auxiliary_address, auxiliary.vna_next, auxiliary_address)) {
                        return EngineResult<GuestElfDynamicInfo>::failure(
                            EngineErrorCode::InvalidArgument,
                            "DT_VERNEED auxiliary chain is malformed");
                    }
                } else if (auxiliary.vna_next != 0U) {
                    return EngineResult<GuestElfDynamicInfo>::failure(
                        EngineErrorCode::InvalidArgument,
                        "DT_VERNEED auxiliary chain exceeds vn_cnt");
                }
            }
            if (index + 1U < info.version_requirement_count) {
                if (requirement.vn_next < sizeof(Elf64_Verneed) ||
                    add_overflow(current_address, requirement.vn_next, current_address)) {
                    return EngineResult<GuestElfDynamicInfo>::failure(
                        EngineErrorCode::InvalidArgument,
                        "DT_VERNEED record chain is malformed");
                }
            } else if (requirement.vn_next != 0U) {
                return EngineResult<GuestElfDynamicInfo>::failure(
                    EngineErrorCode::InvalidArgument,
                    "DT_VERNEED has records beyond DT_VERNEEDNUM");
            }
        }
    }

    if (has_versym) {
        for (const std::uint16_t raw_index : info.symbol_version_indices) {
            const std::uint16_t version_index =
                static_cast<std::uint16_t>(raw_index & 0x7fffU);
            if (version_index <= 1U) {
                continue;
            }
            const bool defined = std::any_of(
                info.version_definitions.begin(),
                info.version_definitions.end(),
                [version_index](const GuestElfVersionDefinition& definition) {
                    return definition.index == version_index;
                });
            const bool required = std::any_of(
                info.version_requirements.begin(),
                info.version_requirements.end(),
                [version_index](const GuestElfVersionRequirement& requirement) {
                    return requirement.index == version_index;
                });
            if (!defined && !required) {
                return EngineResult<GuestElfDynamicInfo>::failure(
                    EngineErrorCode::InvalidArgument,
                    "DT_VERSYM references an unknown version index");
            }
        }
    }

    if ((info.rela_size == 0U) != (info.rela_table == 0U) ||
        (info.rela_size != 0U &&
         (info.rela_entry_size != sizeof(Elf64_Rela) ||
          info.rela_size % sizeof(Elf64_Rela) != 0U))) {
        return EngineResult<GuestElfDynamicInfo>::failure(
            EngineErrorCode::InvalidArgument, "invalid or incomplete DT_RELA metadata");
    }
    if ((info.jump_relocation_size == 0U) !=
            (info.jump_relocation_table == 0U) ||
        (info.jump_relocation_size != 0U &&
         (info.jump_relocation_kind != DT_RELA ||
          info.jump_relocation_size % sizeof(Elf64_Rela) != 0U))) {
        return EngineResult<GuestElfDynamicInfo>::failure(
            EngineErrorCode::InvalidArgument,
            "invalid or incomplete PLT relocation metadata");
    }

    std::uint64_t relocation_count = 0U;
    if (add_overflow(
            info.rela_size / sizeof(Elf64_Rela),
            info.jump_relocation_size / sizeof(Elf64_Rela),
            relocation_count) ||
        relocation_count > options_.maximum_relocations) {
        return EngineResult<GuestElfDynamicInfo>::failure(
            EngineErrorCode::ResourceExhausted, "ELF relocation count exceeds limit");
    }
    return EngineResult<GuestElfDynamicInfo>::success(std::move(info));
}

EngineError GuestLinker::relocate(
    LoadedGuestElf& image,
    const GuestSymbolResolver& resolver) const {
    auto dynamic = inspect(image);
    if (!dynamic.ok()) {
        return dynamic.error;
    }
    const GuestElfDynamicInfo& info = dynamic.value;
    if (image.relro_applied) {
        return {EngineErrorCode::InvalidState,
                "Guest ELF relocations cannot be applied after GNU RELRO protection"};
    }
    if (info.rela_size == 0U &&
        info.jump_relocation_size == 0U &&
        info.relro_size == 0U) {
        return EngineError::success();
    }

    std::uint64_t symbol_count = info.symbol_count;
    if (info.sysv_hash != 0U && symbol_count == 0U) {
        std::uint64_t hash_address = 0U;
        if (!runtime_address(image, info.sysv_hash, hash_address)) {
            return {EngineErrorCode::InvalidArgument, "DT_HASH address overflows"};
        }
        std::uint32_t hash_header[2] = {0U, 0U};
        EngineError error = read_guest(
            image, hash_address, hash_header, sizeof(hash_header));
        if (!error.ok()) {
            return error;
        }
        std::uint64_t word_count = 0U;
        std::uint64_t hash_words_bytes = 0U;
        std::uint64_t hash_bytes = 0U;
        if (add_overflow(hash_header[0], hash_header[1], word_count) ||
            multiply_overflow(word_count, sizeof(std::uint32_t), hash_words_bytes) ||
            add_overflow(2U * sizeof(std::uint32_t), hash_words_bytes, hash_bytes) ||
            !mapped_range(image, hash_address, hash_bytes)) {
            return {EngineErrorCode::InvalidArgument, "DT_HASH table is out of bounds"};
        }
        symbol_count = hash_header[1];
    }

    std::vector<PendingRelocation> pending;
    const auto collect_table = [&](std::uint64_t table, std::uint64_t bytes) -> EngineError {
        if (bytes == 0U) {
            return EngineError::success();
        }
        std::uint64_t address = 0U;
        if (!runtime_address(image, table, address) ||
            !mapped_range(image, address, bytes)) {
            return {EngineErrorCode::InvalidArgument, "RELA table is outside loaded image"};
        }

        const std::size_t count = static_cast<std::size_t>(bytes / sizeof(Elf64_Rela));
        for (std::size_t index = 0U; index < count; ++index) {
            std::uint64_t entry_offset = 0U;
            std::uint64_t entry_address = 0U;
            if (multiply_overflow(index, sizeof(Elf64_Rela), entry_offset) ||
                add_overflow(address, entry_offset, entry_address)) {
                return {EngineErrorCode::InvalidArgument, "RELA entry address overflows"};
            }
            Elf64_Rela relocation{};
            EngineError error = read_guest(
                image, entry_address, &relocation, sizeof(relocation));
            if (!error.ok()) {
                return error;
            }

            const std::uint32_t type = ELF64_R_TYPE(relocation.r_info);
            const std::uint64_t symbol_index = ELF64_R_SYM(relocation.r_info);
            std::uint64_t target = 0U;
            if (!runtime_address(image, relocation.r_offset, target) ||
                !writable_range(image, target, sizeof(std::uint64_t)) ||
                !mapped_range(image, target, sizeof(std::uint64_t))) {
                return {EngineErrorCode::InvalidArgument,
                        "relocation target is not in a writable PT_LOAD segment"};
            }

            std::uint64_t value = 0U;
            if (type == R_AARCH64_RELATIVE) {
                if (symbol_index != 0U) {
                    return {EngineErrorCode::InvalidArgument,
                            "R_AARCH64_RELATIVE must have symbol index zero"};
                }
                if (!add_signed(
                        static_cast<std::uint64_t>(image.load_bias),
                        relocation.r_addend, value)) {
                    return {EngineErrorCode::InvalidArgument,
                            "R_AARCH64_RELATIVE result overflows address space"};
                }
            } else if (type == R_AARCH64_ABS64 ||
                       type == R_AARCH64_GLOB_DAT ||
                       type == R_AARCH64_JUMP_SLOT) {
                if (!resolver || info.symbol_table == 0U ||
                    info.symbol_entry_size != sizeof(Elf64_Sym) ||
                    info.string_table == 0U || info.string_table_size == 0U ||
                    info.symbol_count == 0U || symbol_index >= info.symbol_count) {
                    return {EngineErrorCode::InvalidArgument,
                            "symbol relocation lacks valid SYMTAB/STRTAB/DT_HASH bounds"};
                }

                std::uint64_t symbol_offset = 0U;
                std::uint64_t symbol_virtual_address = 0U;
                std::uint64_t symbol_address = 0U;
                if (multiply_overflow(
                        symbol_index, sizeof(Elf64_Sym), symbol_offset) ||
                    add_overflow(info.symbol_table, symbol_offset, symbol_virtual_address) ||
                    !runtime_address(image, symbol_virtual_address, symbol_address) ||
                    !mapped_range(image, symbol_address, sizeof(Elf64_Sym))) {
                    return {EngineErrorCode::InvalidArgument,
                            "dynamic symbol entry is outside loaded image"};
                }

                Elf64_Sym symbol{};
                error = read_guest(image, symbol_address, &symbol, sizeof(symbol));
                if (!error.ok()) {
                    return error;
                }
                std::uint64_t string_address = 0U;
                if (!runtime_address(image, info.string_table, string_address)) {
                    return {EngineErrorCode::InvalidArgument,
                            "DT_STRTAB address overflows"};
                }
                auto name = read_string(
                    image, string_address, info.string_table_size, symbol.st_name);
                if (!name.ok()) {
                    return name.error;
                }

                const std::uint8_t symbol_binding = ELF64_ST_BIND(symbol.st_info);
                const std::uint8_t symbol_visibility =
                    ELF64_ST_VISIBILITY(symbol.st_other);
                const bool bind_to_self =
                    symbol.st_shndx != SHN_UNDEF &&
                    (symbol_binding == STB_LOCAL ||
                     symbol_visibility == STV_HIDDEN ||
                     symbol_visibility == STV_INTERNAL ||
                     symbol_visibility == STV_PROTECTED);
                if (bind_to_self) {
                    std::uint64_t symbol_value = symbol.st_value;
                    if (symbol.st_shndx != SHN_ABS &&
                        add_overflow(
                            static_cast<std::uint64_t>(image.load_bias),
                            symbol.st_value,
                            symbol_value)) {
                        return {EngineErrorCode::InvalidArgument,
                                "local symbol address overflows"};
                    }
                    if (!add_signed(symbol_value, relocation.r_addend, value)) {
                        return {EngineErrorCode::InvalidArgument,
                                "local symbol relocation result overflows"};
                    }
                } else {
                    std::string required_version;
                    std::uint32_t required_version_hash = 0U;
                    bool weak_version_requirement = false;
                    if (!info.symbol_version_indices.empty()) {
                        const std::uint16_t raw_version =
                            info.symbol_version_indices[static_cast<std::size_t>(symbol_index)];
                        const std::uint16_t version_index =
                            static_cast<std::uint16_t>(raw_version & 0x7fffU);
                        if (version_index > 1U) {
                            const auto requirement = std::find_if(
                                info.version_requirements.begin(),
                                info.version_requirements.end(),
                                [version_index](
                                    const GuestElfVersionRequirement& candidate_version) {
                                    return candidate_version.index == version_index;
                                });
                            if (requirement == info.version_requirements.end()) {
                                return {EngineErrorCode::InvalidArgument,
                                        "relocation references an unresolved ELF symbol version"};
                            }
                            required_version = requirement->name;
                            required_version_hash = requirement->hash;
                            weak_version_requirement =
                                (requirement->flags & VER_FLG_WEAK) != 0U;
                        }
                    }
                    auto resolved = resolver(
                        name.value,
                        symbol_binding,
                        ELF64_ST_TYPE(symbol.st_info),
                        required_version,
                        required_version_hash,
                        weak_version_requirement);
                    if (!resolved.ok()) {
                        if (resolved.error.code != EngineErrorCode::InvalidState ||
                            (symbol_binding != STB_WEAK && !weak_version_requirement)) {
                            return resolved.error;
                        }
                        if (!add_signed(0U, relocation.r_addend, value)) {
                            return {EngineErrorCode::InvalidArgument,
                                    "weak symbol relocation addend is invalid"};
                        }
                    } else if (!add_signed(
                                   static_cast<std::uint64_t>(resolved.value.address),
                                   relocation.r_addend,
                                   value)) {
                        return {EngineErrorCode::InvalidArgument,
                                "resolved symbol relocation result overflows"};
                    }
                }
            } else {
                return {EngineErrorCode::InvalidArgument,
                        "unsupported AArch64 relocation type " + std::to_string(type)};
            }

            const std::uint64_t target_offset = target - image.memory.guest_base();
            if (target_offset > std::numeric_limits<std::size_t>::max()) {
                return {EngineErrorCode::InvalidArgument,
                        "relocation target offset exceeds host size"};
            }
            pending.push_back(PendingRelocation{
                static_cast<std::size_t>(target_offset), value});
        }
        return EngineError::success();
    };

    EngineError result = collect_table(info.rela_table, info.rela_size);
    if (!result.ok()) {
        return result;
    }
    result = collect_table(info.jump_relocation_table, info.jump_relocation_size);
    if (!result.ok()) {
        return result;
    }

    std::sort(
        pending.begin(),
        pending.end(),
        [](const PendingRelocation& left, const PendingRelocation& right) {
            return left.offset < right.offset;
        });
    for (std::size_t index = 1U; index < pending.size(); ++index) {
        const std::uint64_t previous_end =
            static_cast<std::uint64_t>(pending[index - 1U].offset) +
            sizeof(std::uint64_t);
        if (static_cast<std::uint64_t>(pending[index].offset) < previous_end) {
            return {EngineErrorCode::InvalidArgument,
                    "overlapping relocation targets are rejected"};
        }
    }

    for (const PendingRelocation& relocation : pending) {
        const EngineError error = image.memory.write(
            relocation.offset, &relocation.value, sizeof(relocation.value));
        if (!error.ok()) {
            return error;
        }
    }

    if (info.relro_size != 0U) {
        const std::uint64_t page_size =
            static_cast<std::uint64_t>(GuestAddressSpace::page_size());
        std::uint64_t relro_end = 0U;
        if (page_size == 0U ||
            add_overflow(info.relro_address, info.relro_size, relro_end)) {
            return {EngineErrorCode::InvalidArgument,
                    "GNU RELRO address range overflows"};
        }
        const std::uint64_t page_begin =
            info.relro_address - (info.relro_address % page_size);
        const std::uint64_t remainder = relro_end % page_size;
        std::uint64_t page_end = relro_end;
        if (remainder != 0U &&
            add_overflow(relro_end, page_size - remainder, page_end)) {
            return {EngineErrorCode::InvalidArgument,
                    "GNU RELRO page range overflows"};
        }
        const std::uint64_t mapping_begin = image.memory.guest_base();
        std::uint64_t mapping_end = 0U;
        if (add_overflow(mapping_begin, image.memory.size(), mapping_end) ||
            page_begin < mapping_begin ||
            page_end > mapping_end ||
            page_end <= page_begin) {
            return {EngineErrorCode::InvalidArgument,
                    "GNU RELRO page range is outside the Guest mapping"};
        }
        const std::uint64_t offset = page_begin - mapping_begin;
        const std::uint64_t length = page_end - page_begin;
        if (offset > std::numeric_limits<std::size_t>::max() ||
            length > std::numeric_limits<std::size_t>::max()) {
            return {EngineErrorCode::InvalidArgument,
                    "GNU RELRO protection range exceeds host size"};
        }
        const EngineError protection = image.memory.protect(
            static_cast<std::size_t>(offset),
            static_cast<std::size_t>(length),
            GuestMemoryProtection::Read);
        if (!protection.ok()) {
            return protection;
        }
        image.relro_applied = true;
    }
    return EngineError::success();
}


EngineResult<GuestResolvedSymbol> GuestLinker::resolve_symbol(
    const std::vector<GuestLoadedObject>& scope,
    const std::string& name,
    std::uint8_t requested_binding,
    std::uint8_t requested_type,
    const std::string& requested_version,
    std::uint32_t requested_version_hash) const {
    std::vector<const GuestLoadedObject*> references;
    references.reserve(scope.size());
    for (const GuestLoadedObject& object : scope) {
        references.push_back(&object);
    }
    return resolve_symbol(
        references, name, requested_binding, requested_type, requested_version,
        requested_version_hash);
}

EngineResult<GuestResolvedSymbol> GuestLinker::resolve_symbol(
    const std::vector<const GuestLoadedObject*>& scope,
    const std::string& name,
    std::uint8_t requested_binding,
    std::uint8_t requested_type,
    const std::string& requested_version,
    std::uint32_t requested_version_hash) const {
    static_cast<void>(requested_binding);
    if (name.empty() || name.find('\0') != std::string::npos) {
        return EngineResult<GuestResolvedSymbol>::failure(
            EngineErrorCode::InvalidArgument, "symbol lookup name is empty or contains NUL");
    }
    const auto gnu_hash = [](const std::string& value) {
        std::uint32_t hash = 5381U;
        for (const char raw_character : value) {
            const auto character = static_cast<unsigned char>(raw_character);
            hash = hash * 33U + character;
        }
        return hash;
    };

    std::optional<GuestResolvedSymbol> first_weak;
    for (const GuestLoadedObject* object_pointer : scope) {
        if (object_pointer == nullptr) {
            continue;
        }
        const GuestLoadedObject& object = *object_pointer;
        const LoadedGuestElf& image = object.image;
        const GuestElfDynamicInfo& info = object.dynamic_info;
        if (info.symbol_count == 0U || info.symbol_table == 0U ||
            info.string_table == 0U || info.string_table_size == 0U ||
            info.symbol_entry_size != sizeof(Elf64_Sym)) {
            continue;
        }
        const auto inspect_symbol = [&](std::uint64_t symbol_index)
            -> EngineResult<std::optional<GuestResolvedSymbol>> {
            if (symbol_index >= info.symbol_count) {
                return EngineResult<std::optional<GuestResolvedSymbol>>::failure(
                    EngineErrorCode::InvalidArgument, "dynamic symbol index exceeds validated count");
            }
            std::uint64_t symbol_offset = 0U;
            std::uint64_t symbol_virtual_address = 0U;
            std::uint64_t symbol_address = 0U;
            if (multiply_overflow(symbol_index, sizeof(Elf64_Sym), symbol_offset) ||
                add_overflow(info.symbol_table, symbol_offset, symbol_virtual_address) ||
                !runtime_address(image, symbol_virtual_address, symbol_address)) {
                return EngineResult<std::optional<GuestResolvedSymbol>>::failure(
                    EngineErrorCode::InvalidArgument, "dynamic symbol address overflows");
            }
            Elf64_Sym symbol{};
            const EngineError symbol_read =
                read_guest(image, symbol_address, &symbol, sizeof(symbol));
            if (!symbol_read.ok()) {
                return EngineResult<std::optional<GuestResolvedSymbol>>::failure(
                    symbol_read.code, symbol_read.message);
            }
            const std::uint8_t binding = ELF64_ST_BIND(symbol.st_info);
            const std::uint8_t type = ELF64_ST_TYPE(symbol.st_info);
            const std::uint8_t visibility = ELF64_ST_VISIBILITY(symbol.st_other);
            if (symbol.st_shndx == SHN_UNDEF ||
                (binding != STB_GLOBAL && binding != STB_WEAK) ||
                (visibility != STV_DEFAULT && visibility != STV_PROTECTED) ||
                type == STT_GNU_IFUNC ||
                (requested_type != STT_NOTYPE &&
                 type != STT_NOTYPE && type != requested_type)) {
                return EngineResult<std::optional<GuestResolvedSymbol>>::success(std::nullopt);
            }
            std::uint64_t string_address = 0U;
            if (!runtime_address(image, info.string_table, string_address)) {
                return EngineResult<std::optional<GuestResolvedSymbol>>::failure(
                    EngineErrorCode::InvalidArgument, "dynamic string table address overflows");
            }
            auto symbol_name = read_string(
                image, string_address, info.string_table_size, symbol.st_name);
            if (!symbol_name.ok()) {
                return EngineResult<std::optional<GuestResolvedSymbol>>::failure(
                    symbol_name.error.code, symbol_name.error.message);
            }
            if (symbol_name.value != name) {
                return EngineResult<std::optional<GuestResolvedSymbol>>::success(std::nullopt);
            }
            std::uint16_t raw_version = 1U;
            if (!info.symbol_version_indices.empty()) {
                raw_version = info.symbol_version_indices[
                    static_cast<std::size_t>(symbol_index)];
            }
            const std::uint16_t version_index =
                static_cast<std::uint16_t>(raw_version & 0x7fffU);
            if (!requested_version.empty()) {
                if (version_index <= 1U) {
                    return EngineResult<std::optional<GuestResolvedSymbol>>::success(
                        std::nullopt);
                }
                const auto definition = std::find_if(
                    info.version_definitions.begin(),
                    info.version_definitions.end(),
                    [version_index, &requested_version, requested_version_hash](
                        const GuestElfVersionDefinition& candidate_version) {
                        return candidate_version.index == version_index &&
                               candidate_version.name == requested_version &&
                               candidate_version.hash == requested_version_hash;
                    });
                if (definition == info.version_definitions.end()) {
                    return EngineResult<std::optional<GuestResolvedSymbol>>::success(
                        std::nullopt);
                }
            } else if (version_index > 1U && (raw_version & 0x8000U) != 0U) {
                return EngineResult<std::optional<GuestResolvedSymbol>>::success(
                    std::nullopt);
            } else if (version_index > 1U) {
                const auto definition = std::find_if(
                    info.version_definitions.begin(),
                    info.version_definitions.end(),
                    [version_index](
                        const GuestElfVersionDefinition& candidate_version) {
                        return candidate_version.index == version_index;
                    });
                if (definition == info.version_definitions.end()) {
                    return EngineResult<std::optional<GuestResolvedSymbol>>::failure(
                        EngineErrorCode::InvalidArgument,
                        "provider symbol references an unknown ELF version definition");
                }
            }
            if (type == STT_TLS || symbol.st_shndx == SHN_COMMON) {
                return EngineResult<std::optional<GuestResolvedSymbol>>::failure(
                    EngineErrorCode::InvalidArgument,
                    "TLS and common symbols are not supported by this Guest linker");
            }
            std::uint64_t resolved_address = symbol.st_value;
            if (symbol.st_shndx != SHN_ABS) {
                if (add_overflow(static_cast<std::uint64_t>(image.load_bias),
                                 symbol.st_value, resolved_address)) {
                    return EngineResult<std::optional<GuestResolvedSymbol>>::failure(
                        EngineErrorCode::InvalidArgument,
                        "resolved Guest symbol address overflows");
                }
                const std::uint64_t required_size =
                    symbol.st_size == 0U ? 1U : symbol.st_size;
                if (!load_segment_range(image, resolved_address, required_size)) {
                    return EngineResult<std::optional<GuestResolvedSymbol>>::failure(
                        EngineErrorCode::InvalidArgument,
                        "resolved Guest symbol is outside mapped PT_LOAD memory");
                }
            }
            return EngineResult<std::optional<GuestResolvedSymbol>>::success(
                GuestResolvedSymbol{
                    static_cast<std::uintptr_t>(resolved_address), binding == STB_WEAK});
        };

        const auto search_gnu = [&]() -> EngineResult<std::optional<GuestResolvedSymbol>> {
            if (info.gnu_hash == 0U) {
                return EngineResult<std::optional<GuestResolvedSymbol>>::success(std::nullopt);
            }
            std::uint64_t address = 0U;
            if (!runtime_address(image, info.gnu_hash, address)) {
                return EngineResult<std::optional<GuestResolvedSymbol>>::failure(
                    EngineErrorCode::InvalidArgument, "GNU hash address overflows");
            }
            std::uint32_t header[4] = {0U, 0U, 0U, 0U};
            EngineError error = read_guest(image, address, header, sizeof(header));
            if (!error.ok()) {
                return EngineResult<std::optional<GuestResolvedSymbol>>::failure(
                    error.code, error.message);
            }
            const std::uint32_t bucket_count = header[0];
            const std::uint32_t symbol_offset = header[1];
            const std::uint32_t bloom_count = header[2];
            const std::uint32_t bloom_shift = header[3];
            if (bucket_count == 0U || bloom_count == 0U || bloom_shift >= 32U) {
                return EngineResult<std::optional<GuestResolvedSymbol>>::failure(
                    EngineErrorCode::InvalidArgument, "GNU hash header is invalid");
            }
            std::uint64_t bloom_bytes = 0U;
            std::uint64_t bucket_bytes = 0U;
            std::uint64_t bloom_address = 0U;
            std::uint64_t buckets_address = 0U;
            std::uint64_t chains_address = 0U;
            if (multiply_overflow(bloom_count, sizeof(Elf64_Xword), bloom_bytes) ||
                multiply_overflow(bucket_count, sizeof(std::uint32_t), bucket_bytes) ||
                add_overflow(address, sizeof(header), bloom_address) ||
                add_overflow(bloom_address, bloom_bytes, buckets_address) ||
                add_overflow(buckets_address, bucket_bytes, chains_address)) {
                return EngineResult<std::optional<GuestResolvedSymbol>>::failure(
                    EngineErrorCode::InvalidArgument, "GNU hash table address overflows");
            }
            const std::uint32_t hash = gnu_hash(name);
            const std::uint64_t bloom_word_index = (hash / 64U) % bloom_count;
            std::uint64_t bloom_word_offset = 0U;
            std::uint64_t bloom_word_address = 0U;
            if (multiply_overflow(bloom_word_index, sizeof(Elf64_Xword), bloom_word_offset) ||
                add_overflow(bloom_address, bloom_word_offset, bloom_word_address)) {
                return EngineResult<std::optional<GuestResolvedSymbol>>::failure(
                    EngineErrorCode::InvalidArgument, "GNU hash bloom address overflows");
            }
            Elf64_Xword bloom_word = 0U;
            error = read_guest(image, bloom_word_address, &bloom_word, sizeof(bloom_word));
            if (!error.ok()) {
                return EngineResult<std::optional<GuestResolvedSymbol>>::failure(
                    error.code, error.message);
            }
            const Elf64_Xword bloom_mask =
                (static_cast<Elf64_Xword>(1U) << (hash % 64U)) |
                (static_cast<Elf64_Xword>(1U) << ((hash >> bloom_shift) % 64U));
            if ((bloom_word & bloom_mask) != bloom_mask) {
                return EngineResult<std::optional<GuestResolvedSymbol>>::success(std::nullopt);
            }
            std::uint64_t bucket_offset = 0U;
            std::uint64_t bucket_address = 0U;
            if (multiply_overflow(hash % bucket_count, sizeof(std::uint32_t), bucket_offset) ||
                add_overflow(buckets_address, bucket_offset, bucket_address)) {
                return EngineResult<std::optional<GuestResolvedSymbol>>::failure(
                    EngineErrorCode::InvalidArgument, "GNU hash bucket address overflows");
            }
            std::uint32_t symbol_index = 0U;
            error = read_guest(image, bucket_address, &symbol_index, sizeof(symbol_index));
            if (!error.ok()) {
                return EngineResult<std::optional<GuestResolvedSymbol>>::failure(
                    error.code, error.message);
            }
            if (symbol_index == 0U) {
                return EngineResult<std::optional<GuestResolvedSymbol>>::success(std::nullopt);
            }
            if (symbol_index < symbol_offset || symbol_index >= info.symbol_count) {
                return EngineResult<std::optional<GuestResolvedSymbol>>::failure(
                    EngineErrorCode::InvalidArgument, "GNU hash bucket symbol index is invalid");
            }
            std::uint64_t chain_index =
                static_cast<std::uint64_t>(symbol_index) - symbol_offset;
            while (symbol_index < info.symbol_count) {
                std::uint64_t chain_offset = 0U;
                std::uint64_t chain_address = 0U;
                if (multiply_overflow(chain_index, sizeof(std::uint32_t), chain_offset) ||
                    add_overflow(chains_address, chain_offset, chain_address)) {
                    return EngineResult<std::optional<GuestResolvedSymbol>>::failure(
                        EngineErrorCode::InvalidArgument, "GNU hash chain address overflows");
                }
                std::uint32_t chain_hash = 0U;
                error = read_guest(image, chain_address, &chain_hash, sizeof(chain_hash));
                if (!error.ok()) {
                    return EngineResult<std::optional<GuestResolvedSymbol>>::failure(
                        error.code, error.message);
                }
                if ((chain_hash | 1U) == (hash | 1U)) {
                    auto candidate = inspect_symbol(symbol_index);
                    if (!candidate.ok() || candidate.value.has_value()) {
                        return candidate;
                    }
                }
                if ((chain_hash & 1U) != 0U) {
                    break;
                }
                ++symbol_index;
                ++chain_index;
            }
            return EngineResult<std::optional<GuestResolvedSymbol>>::success(std::nullopt);
        };

        const auto search_sysv = [&]() -> EngineResult<std::optional<GuestResolvedSymbol>> {
            if (info.sysv_hash == 0U) {
                return EngineResult<std::optional<GuestResolvedSymbol>>::success(std::nullopt);
            }
            std::uint64_t address = 0U;
            if (!runtime_address(image, info.sysv_hash, address)) {
                return EngineResult<std::optional<GuestResolvedSymbol>>::failure(
                    EngineErrorCode::InvalidArgument, "SysV hash address overflows");
            }
            std::uint32_t header[2] = {0U, 0U};
            EngineError error = read_guest(image, address, header, sizeof(header));
            if (!error.ok()) {
                return EngineResult<std::optional<GuestResolvedSymbol>>::failure(
                    error.code, error.message);
            }
            if (header[0] == 0U || header[1] == 0U) {
                return EngineResult<std::optional<GuestResolvedSymbol>>::success(std::nullopt);
            }
            std::uint64_t bucket_bytes = 0U;
            std::uint64_t buckets_address = 0U;
            std::uint64_t chains_address = 0U;
            if (multiply_overflow(header[0], sizeof(std::uint32_t), bucket_bytes) ||
                add_overflow(address, sizeof(header), buckets_address) ||
                add_overflow(buckets_address, bucket_bytes, chains_address)) {
                return EngineResult<std::optional<GuestResolvedSymbol>>::failure(
                    EngineErrorCode::InvalidArgument, "SysV hash table address overflows");
            }
            const std::uint32_t hash = sysv_elf_hash(name);
            std::uint64_t bucket_offset = 0U;
            std::uint64_t bucket_address = 0U;
            if (multiply_overflow(hash % header[0], sizeof(std::uint32_t), bucket_offset) ||
                add_overflow(buckets_address, bucket_offset, bucket_address)) {
                return EngineResult<std::optional<GuestResolvedSymbol>>::failure(
                    EngineErrorCode::InvalidArgument, "SysV hash bucket address overflows");
            }
            std::uint32_t symbol_index = 0U;
            error = read_guest(image, bucket_address, &symbol_index, sizeof(symbol_index));
            if (!error.ok()) {
                return EngineResult<std::optional<GuestResolvedSymbol>>::failure(
                    error.code, error.message);
            }
            if (symbol_index != STN_UNDEF && symbol_index >= header[1]) {
                return EngineResult<std::optional<GuestResolvedSymbol>>::failure(
                    EngineErrorCode::InvalidArgument, "SysV hash bucket index exceeds nchain");
            }
            std::uint32_t traversed = 0U;
            while (symbol_index != STN_UNDEF && traversed < header[1]) {
                auto candidate = inspect_symbol(symbol_index);
                if (!candidate.ok() || candidate.value.has_value()) {
                    return candidate;
                }
                std::uint64_t chain_offset = 0U;
                std::uint64_t chain_address = 0U;
                if (multiply_overflow(symbol_index, sizeof(std::uint32_t), chain_offset) ||
                    add_overflow(chains_address, chain_offset, chain_address)) {
                    return EngineResult<std::optional<GuestResolvedSymbol>>::failure(
                        EngineErrorCode::InvalidArgument, "SysV hash chain address overflows");
                }
                error = read_guest(image, chain_address, &symbol_index, sizeof(symbol_index));
                if (!error.ok()) {
                    return EngineResult<std::optional<GuestResolvedSymbol>>::failure(
                        error.code, error.message);
                }
                if (symbol_index != STN_UNDEF && symbol_index >= header[1]) {
                    return EngineResult<std::optional<GuestResolvedSymbol>>::failure(
                        EngineErrorCode::InvalidArgument, "SysV hash chain index exceeds nchain");
                }
                ++traversed;
            }
            if (symbol_index != STN_UNDEF) {
                return EngineResult<std::optional<GuestResolvedSymbol>>::failure(
                    EngineErrorCode::InvalidArgument, "SysV hash chain is cyclic or out of bounds");
            }
            return EngineResult<std::optional<GuestResolvedSymbol>>::success(std::nullopt);
        };

        auto candidate = search_gnu();
        if (!candidate.ok()) {
            return EngineResult<GuestResolvedSymbol>::failure(
                candidate.error.code, candidate.error.message);
        }
        if (!candidate.value.has_value()) {
            candidate = search_sysv();
            if (!candidate.ok()) {
                return EngineResult<GuestResolvedSymbol>::failure(
                    candidate.error.code, candidate.error.message);
            }
        }
        if (candidate.value.has_value()) {
            if (!candidate.value->weak) {
                return EngineResult<GuestResolvedSymbol>::success(*candidate.value);
            }
            if (!first_weak.has_value()) {
                first_weak = *candidate.value;
            }
        }
    }
    if (first_weak.has_value()) {
        return EngineResult<GuestResolvedSymbol>::success(*first_weak);
    }
    return EngineResult<GuestResolvedSymbol>::failure(
        EngineErrorCode::InvalidState,
        "Guest symbol was not found in the configured object scope: " + name);
}

}  // namespace zerodroid::userspace
