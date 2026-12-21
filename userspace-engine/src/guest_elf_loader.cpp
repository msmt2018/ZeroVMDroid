#include "zerodroid/userspace_engine/guest_elf_loader.h"

#include <algorithm>
#include <cstring>
#include <elf.h>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace zerodroid::userspace {
namespace {

template <typename T>
bool read_object(
    const std::vector<std::uint8_t>& bytes,
    std::uint64_t offset,
    T& output) {
    if (offset > bytes.size() ||
        sizeof(T) > bytes.size() - static_cast<std::size_t>(offset)) {
        return false;
    }
    std::memcpy(&output, bytes.data() + static_cast<std::size_t>(offset), sizeof(T));
    return true;
}

bool add_overflow(std::uint64_t left, std::uint64_t right, std::uint64_t& result) {
    if (right > std::numeric_limits<std::uint64_t>::max() - left) {
        return true;
    }
    result = left + right;
    return false;
}

bool is_power_of_two(std::uint64_t value) {
    return value != 0U && (value & (value - 1U)) == 0U;
}

GuestMemoryProtection segment_protection(std::uint32_t flags) {
    GuestMemoryProtection result = GuestMemoryProtection::None;
    if ((flags & PF_R) != 0U) {
        result = result | GuestMemoryProtection::Read;
    }
    if ((flags & PF_W) != 0U) {
        result = result | GuestMemoryProtection::Write;
    }
    if ((flags & PF_X) != 0U) {
        result = result | GuestMemoryProtection::Execute;
    }
    return result;
}

}  // namespace

GuestElfLoader::GuestElfLoader(GuestElfLoadOptions options)
    : options_(std::move(options)) {}

EngineResult<LoadedGuestElf> GuestElfLoader::load(
    const std::vector<std::uint8_t>& image,
    const GuestAddressSpace& address_space) const {
    if (image.size() < sizeof(Elf64_Ehdr) || image.size() > options_.maximum_image_size) {
        return EngineResult<LoadedGuestElf>::failure(
            EngineErrorCode::InvalidArgument, "ELF image size is invalid");
    }

    Elf64_Ehdr header{};
    if (!read_object(image, 0U, header)) {
        return EngineResult<LoadedGuestElf>::failure(
            EngineErrorCode::InvalidArgument, "ELF header is truncated");
    }

    if (header.e_ident[EI_MAG0] != ELFMAG0 ||
        header.e_ident[EI_MAG1] != ELFMAG1 ||
        header.e_ident[EI_MAG2] != ELFMAG2 ||
        header.e_ident[EI_MAG3] != ELFMAG3 ||
        header.e_ident[EI_CLASS] != ELFCLASS64 ||
        header.e_ident[EI_DATA] != ELFDATA2LSB ||
        header.e_ident[EI_VERSION] != EV_CURRENT ||
        header.e_version != EV_CURRENT ||
        header.e_ehsize != sizeof(Elf64_Ehdr)) {
        return EngineResult<LoadedGuestElf>::failure(
            EngineErrorCode::InvalidArgument, "unsupported or malformed ELF64 header");
    }

    if (options_.require_aarch64 && header.e_machine != EM_AARCH64) {
        return EngineResult<LoadedGuestElf>::failure(
            EngineErrorCode::InvalidArgument, "ELF machine is not AArch64");
    }
    if (header.e_type != ET_DYN) {
        return EngineResult<LoadedGuestElf>::failure(
            EngineErrorCode::InvalidArgument,
            "only position-independent ET_DYN images are supported by this loader");
    }
    if (header.e_phentsize != sizeof(Elf64_Phdr) ||
        header.e_phnum == 0U ||
        header.e_phnum == PN_XNUM ||
        header.e_phnum > options_.maximum_program_headers) {
        return EngineResult<LoadedGuestElf>::failure(
            EngineErrorCode::InvalidArgument, "invalid ELF program-header table");
    }

    const std::uint64_t table_bytes =
        static_cast<std::uint64_t>(header.e_phnum) * sizeof(Elf64_Phdr);
    std::uint64_t table_end = 0U;
    if (add_overflow(header.e_phoff, table_bytes, table_end) || table_end > image.size()) {
        return EngineResult<LoadedGuestElf>::failure(
            EngineErrorCode::InvalidArgument, "ELF program-header table is out of bounds");
    }

    const std::size_t page_size = GuestAddressSpace::page_size();
    if (page_size == 0U) {
        return EngineResult<LoadedGuestElf>::failure(
            EngineErrorCode::InternalError, "unable to determine host page size");
    }
    const std::uint64_t page = static_cast<std::uint64_t>(page_size);

    std::vector<Elf64_Phdr> headers;
    std::vector<GuestElfLoadSegment> load_segments;
    headers.reserve(header.e_phnum);
    std::uint64_t minimum_page = std::numeric_limits<std::uint64_t>::max();
    std::uint64_t maximum_page = 0U;
    std::string interpreter;
    bool has_interpreter = false;
    bool entry_is_executable = false;

    for (std::uint16_t index = 0U; index < header.e_phnum; ++index) {
        Elf64_Phdr program{};
        const std::uint64_t offset =
            header.e_phoff + static_cast<std::uint64_t>(index) * sizeof(Elf64_Phdr);
        if (!read_object(image, offset, program)) {
            return EngineResult<LoadedGuestElf>::failure(
                EngineErrorCode::InvalidArgument, "truncated ELF program header");
        }
        headers.push_back(program);
        if (program.p_type == PT_LOAD || program.p_type == PT_DYNAMIC
#ifdef PT_GNU_RELRO
            || program.p_type == PT_GNU_RELRO
#endif
        ) {
            load_segments.push_back(GuestElfLoadSegment{
                program.p_type, program.p_vaddr, program.p_memsz,
                segment_protection(program.p_flags)});
        }

        if (program.p_type == PT_INTERP) {
            if (has_interpreter || program.p_filesz < 2U || program.p_filesz > 4096U ||
                program.p_offset > image.size() ||
                program.p_filesz > image.size() - static_cast<std::size_t>(program.p_offset)) {
                return EngineResult<LoadedGuestElf>::failure(
                    EngineErrorCode::InvalidArgument, "invalid or duplicate PT_INTERP range");
            }
            const auto* begin = reinterpret_cast<const char*>(
                image.data() + static_cast<std::size_t>(program.p_offset));
            const auto* terminator = static_cast<const char*>(
                std::memchr(begin, '\0', static_cast<std::size_t>(program.p_filesz)));
            if (terminator == nullptr || terminator == begin) {
                return EngineResult<LoadedGuestElf>::failure(
                    EngineErrorCode::InvalidArgument, "PT_INTERP is not NUL terminated");
            }
            interpreter.assign(begin, terminator);
            has_interpreter = true;
        }

        if (program.p_type != PT_LOAD) {
            continue;
        }
        if (program.p_memsz == 0U) {
            continue;
        }
        if (program.p_filesz > program.p_memsz ||
            program.p_offset > image.size() ||
            program.p_filesz > image.size() - static_cast<std::size_t>(program.p_offset)) {
            return EngineResult<LoadedGuestElf>::failure(
                EngineErrorCode::InvalidArgument, "invalid PT_LOAD file range");
        }
        std::uint64_t virtual_end = 0U;
        if (add_overflow(program.p_vaddr, program.p_memsz, virtual_end)) {
            return EngineResult<LoadedGuestElf>::failure(
                EngineErrorCode::InvalidArgument, "PT_LOAD virtual range overflows");
        }
        if (program.p_align > 1U &&
            (!is_power_of_two(program.p_align) ||
             (program.p_vaddr % program.p_align) != (program.p_offset % program.p_align))) {
            return EngineResult<LoadedGuestElf>::failure(
                EngineErrorCode::InvalidArgument, "invalid PT_LOAD alignment");
        }
        const std::uint64_t segment_begin = program.p_vaddr - (program.p_vaddr % page);
        const std::uint64_t segment_end =
            virtual_end > std::numeric_limits<std::uint64_t>::max() - (page - 1U)
                ? 0U
                : ((virtual_end + page - 1U) / page) * page;
        if (segment_end == 0U || segment_end <= segment_begin) {
            return EngineResult<LoadedGuestElf>::failure(
                EngineErrorCode::InvalidArgument, "invalid PT_LOAD memory extent");
        }
        minimum_page = std::min(minimum_page, segment_begin);
        maximum_page = std::max(maximum_page, segment_end);
        if ((program.p_flags & PF_X) != 0U &&
            header.e_entry >= program.p_vaddr && header.e_entry < virtual_end) {
            entry_is_executable = true;
        }
    }

    if (minimum_page == std::numeric_limits<std::uint64_t>::max() ||
        maximum_page <= minimum_page ||
        maximum_page - minimum_page > options_.maximum_image_size ||
        !entry_is_executable) {
        return EngineResult<LoadedGuestElf>::failure(
            EngineErrorCode::InvalidArgument,
            "ELF has no valid loadable image or executable entry point");
    }

    const std::uint64_t span64 = maximum_page - minimum_page;
    if (span64 > std::numeric_limits<std::size_t>::max()) {
        return EngineResult<LoadedGuestElf>::failure(
            EngineErrorCode::ResourceExhausted, "ELF image span exceeds host address space");
    }
    auto reservation = address_space.reserve(
        static_cast<std::size_t>(span64),
        GuestMemoryProtection::Read | GuestMemoryProtection::Write);
    if (!reservation.ok()) {
        return EngineResult<LoadedGuestElf>::failure(
            reservation.error.code, reservation.error.message);
    }

    GuestMemoryRegion memory = std::move(reservation.value);
    const std::size_t mapped_size = memory.size();
    const std::size_t page_count = mapped_size / page_size;
    std::vector<GuestMemoryProtection> page_protections(
        page_count, GuestMemoryProtection::None);
    std::vector<bool> page_is_loaded(page_count, false);

    for (const Elf64_Phdr& program : headers) {
        if (program.p_type != PT_LOAD || program.p_memsz == 0U) {
            continue;
        }
        const std::uint64_t relative = program.p_vaddr - minimum_page;
        const std::size_t destination_offset = static_cast<std::size_t>(relative);
        if (program.p_filesz != 0U) {
            const EngineError write_error = memory.write(
                destination_offset,
                image.data() + static_cast<std::size_t>(program.p_offset),
                static_cast<std::size_t>(program.p_filesz));
            if (!write_error.ok()) {
                return EngineResult<LoadedGuestElf>::failure(
                    write_error.code, write_error.message);
            }
        }

        const std::uint64_t virtual_end = program.p_vaddr + program.p_memsz;
        const std::uint64_t page_begin = program.p_vaddr - (program.p_vaddr % page);
        const std::uint64_t page_end = ((virtual_end + page - 1U) / page) * page;
        const std::size_t first_page = static_cast<std::size_t>(
            (page_begin - minimum_page) / page);
        const std::size_t last_page = static_cast<std::size_t>(
            (page_end - minimum_page) / page);
        const GuestMemoryProtection protection = segment_protection(program.p_flags);
        for (std::size_t page_index = first_page; page_index < last_page; ++page_index) {
            page_protections[page_index] =
                page_protections[page_index] | protection;
            page_is_loaded[page_index] = true;
        }
    }

    for (std::size_t page_index = 0U; page_index < page_count;) {
        const GuestMemoryProtection protection = page_is_loaded[page_index]
            ? page_protections[page_index]
            : GuestMemoryProtection::None;
        if (options_.reject_writable_executable_pages &&
            has_protection(protection, GuestMemoryProtection::Write) &&
            has_protection(protection, GuestMemoryProtection::Execute)) {
            return EngineResult<LoadedGuestElf>::failure(
                EngineErrorCode::InvalidArgument,
                "ELF requests a writable and executable memory page");
        }
        std::size_t run_end = page_index + 1U;
        while (run_end < page_count) {
            const GuestMemoryProtection next = page_is_loaded[run_end]
                ? page_protections[run_end]
                : GuestMemoryProtection::None;
            if (next != protection) {
                break;
            }
            ++run_end;
        }
        const EngineError protect_error = memory.protect(
            page_index * page_size,
            (run_end - page_index) * page_size,
            protection);
        if (!protect_error.ok()) {
            return EngineResult<LoadedGuestElf>::failure(
                protect_error.code, protect_error.message);
        }
        page_index = run_end;
    }

    const std::uintptr_t mapped_base = memory.guest_base();
    if (minimum_page > mapped_base) {
        return EngineResult<LoadedGuestElf>::failure(
            EngineErrorCode::ResourceExhausted, "ELF load-bias calculation underflows");
    }
    const std::uintptr_t load_bias =
        mapped_base - static_cast<std::uintptr_t>(minimum_page);

    std::uintptr_t program_header_address = 0U;
    for (const Elf64_Phdr& program : headers) {
        if (program.p_type == PT_PHDR) {
            program_header_address =
                load_bias + static_cast<std::uintptr_t>(program.p_vaddr);
            break;
        }
    }
    if (program_header_address == 0U) {
        for (const Elf64_Phdr& program : headers) {
            if (program.p_type == PT_LOAD &&
                header.e_phoff >= program.p_offset &&
                table_bytes <= program.p_filesz &&
                header.e_phoff - program.p_offset <= program.p_filesz - table_bytes) {
                program_header_address = load_bias +
                    static_cast<std::uintptr_t>(program.p_vaddr +
                                                (header.e_phoff - program.p_offset));
                break;
            }
        }
    }
    const std::uintptr_t mapped_end = mapped_base + mapped_size;
    if (program_header_address < mapped_base ||
        program_header_address > mapped_end ||
        table_bytes > mapped_end - program_header_address) {
        return EngineResult<LoadedGuestElf>::failure(
            EngineErrorCode::InvalidArgument,
            "ELF program-header table is not covered by the loaded image");
    }

    LoadedGuestElf loaded{};
    loaded.memory = std::move(memory);
    loaded.load_bias = load_bias;
    loaded.entry_point = load_bias + static_cast<std::uintptr_t>(header.e_entry);
    loaded.program_header_address = program_header_address;
    loaded.program_header_entry_size = header.e_phentsize;
    loaded.program_header_count = header.e_phnum;
    loaded.image_begin = mapped_base;
    loaded.image_end = mapped_end;
    loaded.interpreter = std::move(interpreter);
    loaded.load_segments = std::move(load_segments);
    return EngineResult<LoadedGuestElf>::success(std::move(loaded));
}

}  // namespace zerodroid::userspace
