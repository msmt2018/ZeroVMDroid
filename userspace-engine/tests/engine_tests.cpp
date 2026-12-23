#include "zerodroid/userspace_engine/guest_arm64_abi.h"
#include "zerodroid/userspace_engine/guest_elf_loader.h"
#include "zerodroid/userspace_engine/guest_fd_table.h"
#include "zerodroid/userspace_engine/guest_initial_stack.h"
#include "zerodroid/userspace_engine/guest_linker.h"
#include "zerodroid/userspace_engine/guest_linker_config.h"
#include "zerodroid/userspace_engine/guest_object_graph.h"
#include "zerodroid/userspace_engine/guest_memory.h"
#include "zerodroid/userspace_engine/guest_process.h"
#include "zerodroid/userspace_engine/guest_property_reader.h"
#include "zerodroid/userspace_engine/runtime_instance.h"
#include "zerodroid/userspace_engine/syscall_dispatcher.h"

#include <cassert>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <elf.h>
#include <limits>
#include <map>
#include <string>
#include <utility>
#include <unistd.h>
#include <vector>

using namespace zerodroid::userspace;

namespace {

std::uint32_t elf_version_hash(const std::string& value) {
    std::uint32_t hash = 0U;
    for (const char raw_character : value) {
        const auto character = static_cast<unsigned char>(raw_character);
        hash = (hash << 4U) + character;
        const std::uint32_t high = hash & 0xF0000000U;
        if (high != 0U) {
            hash ^= high >> 24U;
        }
        hash &= ~high;
    }
    return hash;
}

std::vector<std::uint8_t> make_minimal_aarch64_elf() {
    std::vector<std::uint8_t> image(sizeof(Elf64_Ehdr) + sizeof(Elf64_Phdr), 0U);
    Elf64_Ehdr header{};
    header.e_ident[EI_MAG0] = ELFMAG0;
    header.e_ident[EI_MAG1] = ELFMAG1;
    header.e_ident[EI_MAG2] = ELFMAG2;
    header.e_ident[EI_MAG3] = ELFMAG3;
    header.e_ident[EI_CLASS] = ELFCLASS64;
    header.e_ident[EI_DATA] = ELFDATA2LSB;
    header.e_ident[EI_VERSION] = EV_CURRENT;
    header.e_type = ET_DYN;
    header.e_machine = EM_AARCH64;
    header.e_version = EV_CURRENT;
    header.e_entry = 0x100U;
    header.e_phoff = sizeof(Elf64_Ehdr);
    header.e_ehsize = sizeof(Elf64_Ehdr);
    header.e_phentsize = sizeof(Elf64_Phdr);
    header.e_phnum = 1U;

    Elf64_Phdr program{};
    program.p_type = PT_LOAD;
    program.p_flags = PF_R | PF_X;
    program.p_offset = 0U;
    program.p_vaddr = 0U;
    program.p_filesz = image.size();
    program.p_memsz = 8192U;
    program.p_align = 4096U;

    std::memcpy(image.data(), &header, sizeof(header));
    std::memcpy(image.data() + sizeof(header), &program, sizeof(program));
    return image;
}

std::vector<std::uint8_t> make_interpreted_aarch64_elf(
    const std::string& interpreter_path) {
    std::vector<std::uint8_t> image = make_minimal_aarch64_elf();
    image.resize(512U, 0U);

    Elf64_Ehdr header{};
    std::memcpy(&header, image.data(), sizeof(header));
    header.e_phnum = 2U;

    Elf64_Phdr load{};
    std::memcpy(&load, image.data() + sizeof(Elf64_Ehdr), sizeof(load));
    load.p_filesz = image.size();

    Elf64_Phdr interpreter{};
    interpreter.p_type = PT_INTERP;
    interpreter.p_flags = PF_R;
    interpreter.p_offset = 256U;
    interpreter.p_vaddr = 0x200U;
    interpreter.p_filesz = interpreter_path.size() + 1U;
    interpreter.p_memsz = interpreter.p_filesz;
    interpreter.p_align = 1U;

    std::memcpy(image.data(), &header, sizeof(header));
    std::memcpy(image.data() + sizeof(Elf64_Ehdr), &load, sizeof(load));
    std::memcpy(image.data() + sizeof(Elf64_Ehdr) + sizeof(load),
                &interpreter, sizeof(interpreter));
    std::memcpy(image.data() + 256U, interpreter_path.c_str(),
                interpreter_path.size() + 1U);
    return image;
}

std::vector<std::uint8_t> make_relocatable_aarch64_elf();

std::vector<std::uint8_t> make_gnu_hash_aarch64_elf(
    std::uint8_t binding = STB_GLOBAL) {
    std::vector<std::uint8_t> image = make_relocatable_aarch64_elf();
    Elf64_Phdr dynamic{};
    const std::size_t dynamic_header_offset =
        sizeof(Elf64_Ehdr) + 2U * sizeof(Elf64_Phdr);
    std::memcpy(&dynamic, image.data() + dynamic_header_offset, sizeof(dynamic));
    dynamic.p_filesz = 6U * sizeof(Elf64_Dyn);
    dynamic.p_memsz = dynamic.p_filesz;
    std::memcpy(image.data() + dynamic_header_offset, &dynamic, sizeof(dynamic));

    Elf64_Dyn entries[6]{};
    entries[0].d_tag = DT_STRTAB;
    entries[0].d_un.d_ptr = 0x1600U;
    entries[1].d_tag = DT_STRSZ;
    entries[1].d_un.d_val = 5U;
    entries[2].d_tag = DT_SYMTAB;
    entries[2].d_un.d_ptr = 0x1500U;
    entries[3].d_tag = DT_SYMENT;
    entries[3].d_un.d_val = sizeof(Elf64_Sym);
    entries[4].d_tag = DT_GNU_HASH;
    entries[4].d_un.d_ptr = 0x1400U;
    entries[5].d_tag = DT_NULL;
    std::memcpy(image.data() + 0x200U, entries, sizeof(entries));

    const std::uint32_t hash_header[4] = {1U, 1U, 1U, 5U};
    const Elf64_Xword bloom = std::numeric_limits<Elf64_Xword>::max();
    const std::uint32_t bucket = 1U;
    const std::uint32_t chain = 0x0B887389U;
    std::memcpy(image.data() + 0x1400U, hash_header, sizeof(hash_header));
    std::memcpy(image.data() + 0x1410U, &bloom, sizeof(bloom));
    std::memcpy(image.data() + 0x1418U, &bucket, sizeof(bucket));
    std::memcpy(image.data() + 0x141CU, &chain, sizeof(chain));

    Elf64_Sym symbols[2]{};
    symbols[1].st_name = 1U;
    symbols[1].st_info = ELF64_ST_INFO(binding, STT_FUNC);
    symbols[1].st_shndx = 1U;
    symbols[1].st_value = 0x100U;
    std::memcpy(image.data() + 0x1500U, symbols, sizeof(symbols));
    const char strings[5] = {'\0', 'f', 'o', 'o', '\0'};
    std::memcpy(image.data() + 0x1600U, strings, sizeof(strings));
    return image;
}

std::vector<std::uint8_t> make_versioned_gnu_hash_aarch64_elf(
    const std::string& version_name,
    std::uint8_t binding = STB_GLOBAL) {
    std::vector<std::uint8_t> image = make_gnu_hash_aarch64_elf(binding);
    Elf64_Phdr dynamic{};
    const std::size_t dynamic_header_offset =
        sizeof(Elf64_Ehdr) + 2U * sizeof(Elf64_Phdr);
    std::memcpy(&dynamic, image.data() + dynamic_header_offset, sizeof(dynamic));
    dynamic.p_filesz = 9U * sizeof(Elf64_Dyn);
    dynamic.p_memsz = dynamic.p_filesz;
    std::memcpy(image.data() + dynamic_header_offset, &dynamic, sizeof(dynamic));

    Elf64_Dyn entries[9]{};
    std::memcpy(entries, image.data() + 0x200U, 5U * sizeof(Elf64_Dyn));
    entries[1].d_un.d_val = 5U + version_name.size() + 1U;
    entries[5].d_tag = DT_VERSYM;
    entries[5].d_un.d_ptr = 0x1700U;
    entries[6].d_tag = DT_VERDEF;
    entries[6].d_un.d_ptr = 0x1720U;
    entries[7].d_tag = DT_VERDEFNUM;
    entries[7].d_un.d_val = 1U;
    entries[8].d_tag = DT_NULL;
    std::memcpy(image.data() + 0x200U, entries, sizeof(entries));

    const Elf64_Half versions[2] = {1U, 2U};
    std::memcpy(image.data() + 0x1700U, versions, sizeof(versions));

    Elf64_Verdef definition{};
    definition.vd_version = VER_DEF_CURRENT;
    definition.vd_ndx = 2U;
    definition.vd_cnt = 1U;
    definition.vd_hash = elf_version_hash(version_name);
    definition.vd_aux = sizeof(Elf64_Verdef);
    std::memcpy(image.data() + 0x1720U, &definition, sizeof(definition));

    Elf64_Verdaux auxiliary{};
    auxiliary.vda_name = 5U;
    std::memcpy(
        image.data() + 0x1720U + sizeof(Elf64_Verdef),
        &auxiliary,
        sizeof(auxiliary));
    std::memcpy(
        image.data() + 0x1605U,
        version_name.c_str(),
        version_name.size() + 1U);
    return image;
}

std::vector<std::uint8_t> make_versioned_provider_with_invalid_relocation() {
    std::vector<std::uint8_t> image =
        make_versioned_gnu_hash_aarch64_elf("VER_1");
    Elf64_Phdr dynamic{};
    const std::size_t dynamic_header_offset =
        sizeof(Elf64_Ehdr) + 2U * sizeof(Elf64_Phdr);
    std::memcpy(&dynamic, image.data() + dynamic_header_offset, sizeof(dynamic));
    dynamic.p_filesz = 12U * sizeof(Elf64_Dyn);
    dynamic.p_memsz = dynamic.p_filesz;
    std::memcpy(image.data() + dynamic_header_offset, &dynamic, sizeof(dynamic));

    Elf64_Dyn entries[12]{};
    std::memcpy(entries, image.data() + 0x200U, 8U * sizeof(Elf64_Dyn));
    entries[8].d_tag = DT_RELA;
    entries[8].d_un.d_ptr = 0x1800U;
    entries[9].d_tag = DT_RELASZ;
    entries[9].d_un.d_val = sizeof(Elf64_Rela);
    entries[10].d_tag = DT_RELAENT;
    entries[10].d_un.d_val = sizeof(Elf64_Rela);
    entries[11].d_tag = DT_NULL;
    std::memcpy(image.data() + 0x200U, entries, sizeof(entries));

    Elf64_Rela invalid_relocation{};
    invalid_relocation.r_offset = 0x3000U;
    invalid_relocation.r_info = ELF64_R_INFO(0U, R_AARCH64_RELATIVE);
    invalid_relocation.r_addend = 0x100U;
    std::memcpy(image.data() + 0x1800U, &invalid_relocation,
                sizeof(invalid_relocation));
    return image;
}

std::vector<std::uint8_t> make_dependency_aarch64_elf(
    const std::string& dependency_name) {
    std::vector<std::uint8_t> image = make_relocatable_aarch64_elf();
    Elf64_Phdr dynamic{};
    const std::size_t dynamic_header_offset =
        sizeof(Elf64_Ehdr) + 2U * sizeof(Elf64_Phdr);
    std::memcpy(&dynamic, image.data() + dynamic_header_offset, sizeof(dynamic));
    dynamic.p_filesz = 4U * sizeof(Elf64_Dyn);
    dynamic.p_memsz = dynamic.p_filesz;
    std::memcpy(image.data() + dynamic_header_offset, &dynamic, sizeof(dynamic));

    Elf64_Dyn entries[4]{};
    entries[0].d_tag = DT_STRTAB;
    entries[0].d_un.d_ptr = 0x1300U;
    entries[1].d_tag = DT_STRSZ;
    entries[1].d_un.d_val = dependency_name.size() + 1U;
    entries[2].d_tag = DT_NEEDED;
    entries[2].d_un.d_val = 0U;
    entries[3].d_tag = DT_NULL;
    std::memcpy(image.data() + 0x200U, entries, sizeof(entries));
    std::memcpy(image.data() + 0x1300U, dependency_name.c_str(),
                dependency_name.size() + 1U);
    return image;
}

std::vector<std::uint8_t> make_dynamic_path_metadata_aarch64_elf() {
    std::vector<std::uint8_t> image = make_relocatable_aarch64_elf();
    const std::string strings =
        std::string("\0", 1U) + "libmetadata.so" + std::string("\0", 1U) +
        "$ORIGIN/../lib" + std::string("\0", 1U) +
        "$ORIGIN/vendor" + std::string("\0", 1U);
    const std::uint64_t soname_offset = 1U;
    const std::uint64_t rpath_offset = soname_offset + 1U + 14U;
    const std::uint64_t runpath_offset = rpath_offset + 1U + 14U;

    Elf64_Phdr dynamic{};
    const std::size_t dynamic_header_offset =
        sizeof(Elf64_Ehdr) + 2U * sizeof(Elf64_Phdr);
    std::memcpy(&dynamic, image.data() + dynamic_header_offset, sizeof(dynamic));
    dynamic.p_filesz = 7U * sizeof(Elf64_Dyn);
    dynamic.p_memsz = dynamic.p_filesz;
    std::memcpy(image.data() + dynamic_header_offset, &dynamic, sizeof(dynamic));

    Elf64_Dyn entries[7]{};
    entries[0].d_tag = DT_STRTAB;
    entries[0].d_un.d_ptr = 0x1300U;
    entries[1].d_tag = DT_STRSZ;
    entries[1].d_un.d_val = strings.size();
    entries[2].d_tag = DT_SONAME;
    entries[2].d_un.d_val = soname_offset;
    entries[3].d_tag = DT_RPATH;
    entries[3].d_un.d_val = rpath_offset;
    entries[4].d_tag = DT_RUNPATH;
    entries[4].d_un.d_val = runpath_offset;
    entries[5].d_tag = DT_NEEDED;
    entries[5].d_un.d_val = soname_offset;
    entries[6].d_tag = DT_NULL;
    std::memcpy(image.data() + 0x200U, entries, sizeof(entries));
    std::memcpy(image.data() + 0x1300U, strings.data(), strings.size());
    return image;
}

std::vector<std::uint8_t> make_soname_graph_aarch64_elf(
    const std::string& soname,
    const std::vector<std::string>& needed,
    const std::string& rpath = {},
    const std::string& runpath = {}) {
    std::vector<std::uint8_t> image = make_relocatable_aarch64_elf();
    std::string strings(1U, '\0');
    std::uint64_t soname_offset = 0U;
    if (!soname.empty()) {
        soname_offset = strings.size();
        strings.append(soname);
        strings.push_back('\0');
    }
    std::uint64_t rpath_offset = 0U;
    if (!rpath.empty()) {
        rpath_offset = strings.size();
        strings.append(rpath);
        strings.push_back('\0');
    }
    std::uint64_t runpath_offset = 0U;
    if (!runpath.empty()) {
        runpath_offset = strings.size();
        strings.append(runpath);
        strings.push_back('\0');
    }
    std::vector<std::uint64_t> needed_offsets;
    needed_offsets.reserve(needed.size());
    for (const std::string& name : needed) {
        needed_offsets.push_back(strings.size());
        strings.append(name);
        strings.push_back('\0');
    }

    const std::size_t soname_entry_count = soname.empty() ? 0U : 1U;
    const std::size_t path_entry_count = (rpath.empty() ? 0U : 1U) +
        (runpath.empty() ? 0U : 1U);
    const std::size_t entry_count =
        3U + soname_entry_count + path_entry_count + needed.size() + 1U;
    Elf64_Phdr dynamic{};
    const std::size_t dynamic_header_offset =
        sizeof(Elf64_Ehdr) + 2U * sizeof(Elf64_Phdr);
    std::memcpy(&dynamic, image.data() + dynamic_header_offset, sizeof(dynamic));
    dynamic.p_filesz = entry_count * sizeof(Elf64_Dyn);
    dynamic.p_memsz = dynamic.p_filesz;
    std::memcpy(image.data() + dynamic_header_offset, &dynamic, sizeof(dynamic));

    std::vector<Elf64_Dyn> entries(entry_count);
    std::size_t index = 0U;
    entries[index].d_tag = DT_STRTAB;
    entries[index++].d_un.d_ptr = 0x1300U;
    entries[index].d_tag = DT_STRSZ;
    entries[index++].d_un.d_val = strings.size();
    if (!soname.empty()) {
        entries[index].d_tag = DT_SONAME;
        entries[index++].d_un.d_val = soname_offset;
    }
    if (!rpath.empty()) {
        entries[index].d_tag = DT_RPATH;
        entries[index++].d_un.d_val = rpath_offset;
    }
    if (!runpath.empty()) {
        entries[index].d_tag = DT_RUNPATH;
        entries[index++].d_un.d_val = runpath_offset;
    }
    for (const std::uint64_t offset : needed_offsets) {
        entries[index].d_tag = DT_NEEDED;
        entries[index++].d_un.d_val = offset;
    }
    entries[index].d_tag = DT_NULL;
    std::memcpy(image.data() + 0x200U, entries.data(),
                entries.size() * sizeof(Elf64_Dyn));
    std::memcpy(image.data() + 0x1300U, strings.data(), strings.size());
    return image;
}

std::vector<std::uint8_t> make_symbol_relocation_root_aarch64_elf() {
    std::vector<std::uint8_t> image = make_relocatable_aarch64_elf();
    Elf64_Phdr dynamic{};
    const std::size_t dynamic_header_offset =
        sizeof(Elf64_Ehdr) + 2U * sizeof(Elf64_Phdr);
    std::memcpy(&dynamic, image.data() + dynamic_header_offset, sizeof(dynamic));
    dynamic.p_filesz = 10U * sizeof(Elf64_Dyn);
    dynamic.p_memsz = dynamic.p_filesz;
    std::memcpy(image.data() + dynamic_header_offset, &dynamic, sizeof(dynamic));

    Elf64_Dyn entries[10]{};
    entries[0].d_tag = DT_STRTAB;
    entries[0].d_un.d_ptr = 0x1300U;
    entries[1].d_tag = DT_STRSZ;
    entries[1].d_un.d_val = 15U;
    entries[2].d_tag = DT_SYMTAB;
    entries[2].d_un.d_ptr = 0x1500U;
    entries[3].d_tag = DT_SYMENT;
    entries[3].d_un.d_val = sizeof(Elf64_Sym);
    entries[4].d_tag = DT_HASH;
    entries[4].d_un.d_ptr = 0x1400U;
    entries[5].d_tag = DT_RELA;
    entries[5].d_un.d_ptr = 0x1100U;
    entries[6].d_tag = DT_RELASZ;
    entries[6].d_un.d_val = sizeof(Elf64_Rela);
    entries[7].d_tag = DT_RELAENT;
    entries[7].d_un.d_val = sizeof(Elf64_Rela);
    entries[8].d_tag = DT_NEEDED;
    entries[8].d_un.d_val = 5U;
    entries[9].d_tag = DT_NULL;
    std::memcpy(image.data() + 0x200U, entries, sizeof(entries));

    const std::uint32_t hash_table[5] = {1U, 2U, 1U, 0U, 0U};
    std::memcpy(image.data() + 0x1400U, hash_table, sizeof(hash_table));

    Elf64_Sym symbols[2]{};
    symbols[1].st_name = 1U;
    symbols[1].st_info = ELF64_ST_INFO(STB_GLOBAL, STT_FUNC);
    symbols[1].st_shndx = SHN_UNDEF;
    std::memcpy(image.data() + 0x1500U, symbols, sizeof(symbols));

    const char strings[15] = {'\0', 'f', 'o', 'o', '\0',
        'l', 'i', 'b', 'd', 'e', 'p', '.', 's', 'o', '\0'};
    std::memcpy(image.data() + 0x1300U, strings, sizeof(strings));

    Elf64_Rela relocation{};
    relocation.r_offset = 0x1200U;
    relocation.r_info = ELF64_R_INFO(1U, R_AARCH64_GLOB_DAT);
    relocation.r_addend = 0;
    std::memcpy(image.data() + 0x1100U, &relocation, sizeof(relocation));
    return image;
}

std::vector<std::uint8_t> make_versioned_symbol_relocation_root_aarch64_elf() {
    std::vector<std::uint8_t> image = make_symbol_relocation_root_aarch64_elf();
    Elf64_Phdr dynamic{};
    const std::size_t dynamic_header_offset =
        sizeof(Elf64_Ehdr) + 2U * sizeof(Elf64_Phdr);
    std::memcpy(&dynamic, image.data() + dynamic_header_offset, sizeof(dynamic));
    dynamic.p_filesz = 13U * sizeof(Elf64_Dyn);
    dynamic.p_memsz = dynamic.p_filesz;
    std::memcpy(image.data() + dynamic_header_offset, &dynamic, sizeof(dynamic));

    Elf64_Dyn entries[13]{};
    std::memcpy(entries, image.data() + 0x200U, 9U * sizeof(Elf64_Dyn));
    entries[1].d_un.d_val = 21U;
    entries[9].d_tag = DT_VERSYM;
    entries[9].d_un.d_ptr = 0x1700U;
    entries[10].d_tag = DT_VERNEED;
    entries[10].d_un.d_ptr = 0x1720U;
    entries[11].d_tag = DT_VERNEEDNUM;
    entries[11].d_un.d_val = 1U;
    entries[12].d_tag = DT_NULL;
    std::memcpy(image.data() + 0x200U, entries, sizeof(entries));

    const Elf64_Half versions[2] = {1U, 2U};
    std::memcpy(image.data() + 0x1700U, versions, sizeof(versions));

    Elf64_Verneed requirement{};
    requirement.vn_version = VER_NEED_CURRENT;
    requirement.vn_cnt = 1U;
    requirement.vn_file = 5U;
    requirement.vn_aux = sizeof(Elf64_Verneed);
    std::memcpy(image.data() + 0x1720U, &requirement, sizeof(requirement));

    Elf64_Vernaux auxiliary{};
    auxiliary.vna_hash = elf_version_hash("VER_1");
    auxiliary.vna_other = 2U;
    auxiliary.vna_name = 15U;
    std::memcpy(
        image.data() + 0x1720U + sizeof(Elf64_Verneed),
        &auxiliary,
        sizeof(auxiliary));
    const char version_name[] = "VER_1";
    std::memcpy(image.data() + 0x1300U + 15U, version_name, sizeof(version_name));
    return image;
}

class MapGuestFileReader final : public GuestFileReader {
public:
    explicit MapGuestFileReader(
        std::map<std::string, std::vector<std::uint8_t>> files)
        : files_(std::move(files)) {}

    EngineResult<std::vector<std::uint8_t>> read_file(
        const std::string& absolute_guest_path,
        std::size_t maximum_bytes) const override {
        const auto found = files_.find(absolute_guest_path);
        if (found == files_.end()) {
            return EngineResult<std::vector<std::uint8_t>>::failure(
                EngineErrorCode::FileNotFound, "Guest file does not exist");
        }
        if (found->second.size() > maximum_bytes) {
            return EngineResult<std::vector<std::uint8_t>>::failure(
                EngineErrorCode::ResourceExhausted, "Guest file exceeds requested limit");
        }
        return EngineResult<std::vector<std::uint8_t>>::success(found->second);
    }

private:
    std::map<std::string, std::vector<std::uint8_t>> files_;
};

class MapGuestPropertyReader final : public GuestPropertyReader {
public:
    explicit MapGuestPropertyReader(
        std::map<std::string, std::string> properties,
        EngineErrorCode failure_code = EngineErrorCode::None)
        : properties_(std::move(properties)), failure_code_(failure_code) {}

    EngineResult<std::string> read_property(
        const std::string& name,
        std::size_t maximum_value_bytes) const override {
        if (failure_code_ != EngineErrorCode::None) {
            return EngineResult<std::string>::failure(
                failure_code_, "Guest property service read failed");
        }
        const auto found = properties_.find(name);
        if (found == properties_.end()) {
            return EngineResult<std::string>::failure(
                EngineErrorCode::FileNotFound, "Guest property does not exist");
        }
        if (found->second.size() > maximum_value_bytes) {
            return EngineResult<std::string>::failure(
                EngineErrorCode::ResourceExhausted, "Guest property exceeds requested limit");
        }
        return EngineResult<std::string>::success(found->second);
    }

private:
    std::map<std::string, std::string> properties_;
    EngineErrorCode failure_code_;
};

class StaticGuestFileReader final : public GuestFileReader {
public:
    explicit StaticGuestFileReader(std::vector<std::uint8_t> image)
        : image_(std::move(image)) {}

    EngineResult<std::vector<std::uint8_t>> read_file(
        const std::string& absolute_guest_path,
        std::size_t maximum_bytes) const override {
        last_path_ = absolute_guest_path;
        if (image_.empty() || image_.size() > maximum_bytes) {
            return EngineResult<std::vector<std::uint8_t>>::failure(
                EngineErrorCode::ResourceExhausted,
                "test Guest file exceeds requested size limit");
        }
        return EngineResult<std::vector<std::uint8_t>>::success(image_);
    }

    [[nodiscard]] const std::string& last_path() const noexcept {
        return last_path_;
    }

private:
    std::vector<std::uint8_t> image_;
    mutable std::string last_path_;
};

std::vector<std::uint8_t> make_relocatable_aarch64_elf() {
    constexpr std::size_t image_size = 0x2000U;
    std::vector<std::uint8_t> image(image_size, 0U);
    Elf64_Ehdr header{};
    header.e_ident[EI_MAG0] = ELFMAG0;
    header.e_ident[EI_MAG1] = ELFMAG1;
    header.e_ident[EI_MAG2] = ELFMAG2;
    header.e_ident[EI_MAG3] = ELFMAG3;
    header.e_ident[EI_CLASS] = ELFCLASS64;
    header.e_ident[EI_DATA] = ELFDATA2LSB;
    header.e_ident[EI_VERSION] = EV_CURRENT;
    header.e_type = ET_DYN;
    header.e_machine = EM_AARCH64;
    header.e_version = EV_CURRENT;
    header.e_entry = 0x100U;
    header.e_phoff = sizeof(Elf64_Ehdr);
    header.e_ehsize = sizeof(Elf64_Ehdr);
    header.e_phentsize = sizeof(Elf64_Phdr);
    header.e_phnum = 3U;

    Elf64_Phdr executable{};
    executable.p_type = PT_LOAD;
    executable.p_flags = PF_R | PF_X;
    executable.p_offset = 0U;
    executable.p_vaddr = 0U;
    executable.p_filesz = 0x1000U;
    executable.p_memsz = 0x1000U;
    executable.p_align = 4096U;

    Elf64_Phdr writable{};
    writable.p_type = PT_LOAD;
    writable.p_flags = PF_R | PF_W;
    writable.p_offset = 0x1000U;
    writable.p_vaddr = 0x1000U;
    writable.p_filesz = 0x1000U;
    writable.p_memsz = 0x1000U;
    writable.p_align = 4096U;

    Elf64_Phdr dynamic{};
    dynamic.p_type = PT_DYNAMIC;
    dynamic.p_flags = PF_R;
    dynamic.p_offset = 0x200U;
    dynamic.p_vaddr = 0x200U;
    dynamic.p_filesz = 4U * sizeof(Elf64_Dyn);
    dynamic.p_memsz = dynamic.p_filesz;
    dynamic.p_align = 8U;

    Elf64_Dyn entries[4]{};
    entries[0].d_tag = DT_RELA;
    entries[0].d_un.d_ptr = 0x1100U;
    entries[1].d_tag = DT_RELASZ;
    entries[1].d_un.d_val = sizeof(Elf64_Rela);
    entries[2].d_tag = DT_RELAENT;
    entries[2].d_un.d_val = sizeof(Elf64_Rela);
    entries[3].d_tag = DT_NULL;
    entries[3].d_un.d_val = 0U;

    Elf64_Rela relocation{};
    relocation.r_offset = 0x1200U;
    relocation.r_info = ELF64_R_INFO(0U, R_AARCH64_RELATIVE);
    relocation.r_addend = 0x1234;

    std::memcpy(image.data(), &header, sizeof(header));
    std::memcpy(image.data() + sizeof(header), &executable, sizeof(executable));
    std::memcpy(image.data() + sizeof(header) + sizeof(executable), &writable, sizeof(writable));
    std::memcpy(image.data() + sizeof(header) + 2U * sizeof(executable), &dynamic, sizeof(dynamic));
    std::memcpy(image.data() + 0x200U, entries, sizeof(entries));
    std::memcpy(image.data() + 0x1100U, &relocation, sizeof(relocation));
    return image;
}

std::vector<std::uint8_t> make_relro_relocatable_aarch64_elf() {
    std::vector<std::uint8_t> image = make_relocatable_aarch64_elf();
    Elf64_Ehdr header{};
    std::memcpy(&header, image.data(), sizeof(header));
    header.e_phnum = 4U;
    std::memcpy(image.data(), &header, sizeof(header));

    Elf64_Phdr relro{};
    relro.p_type = PT_GNU_RELRO;
    relro.p_flags = PF_R;
    relro.p_offset = 0x1000U;
    relro.p_vaddr = 0x1000U;
    relro.p_filesz = 0x1000U;
    relro.p_memsz = 0x1000U;
    relro.p_align = 4096U;
    const std::size_t relro_header_offset =
        sizeof(Elf64_Ehdr) + 3U * sizeof(Elf64_Phdr);
    std::memcpy(
        image.data() + relro_header_offset,
        &relro,
        sizeof(relro));
    return image;
}

}  // namespace

int main() {
    RuntimeInstance runtime(RuntimeInstanceConfig{
        1,
        "/guest/system",
        "/data/user/0/zerodroid/instances/1",
        35,
        "arm64-v8a"
    });

    assert(runtime.state() == RuntimeState::Created);
    assert(runtime.prepare().ok());
    assert(runtime.state() == RuntimeState::Prepared);
    assert(runtime.start().ok());
    assert(runtime.pause().ok());
    assert(runtime.resume().ok());
    assert(runtime.stop().ok());
    assert(runtime.state() == RuntimeState::Stopped);

    GuestFdTable descriptors;
    int pipe_fds[2] = {-1, -1};
    assert(::pipe(pipe_fds) == 0);

    const auto guest_fd = descriptors.install(pipe_fds[0], true);
    assert(guest_fd.ok());
    assert(descriptors.size() == 1);

    const auto duplicate_fd = descriptors.duplicate(guest_fd.value, false);
    assert(duplicate_fd.ok());
    assert(descriptors.size() == 2);
    assert(descriptors.lookup(duplicate_fd.value).ok());
    assert(descriptors.close(guest_fd.value).ok());
    assert(descriptors.size() == 1);
    assert(descriptors.close(duplicate_fd.value).ok());
    assert(descriptors.size() == 0);
    static_cast<void>(::close(pipe_fds[1]));

    SyscallDispatcher dispatcher;
    const EngineError registration = dispatcher.register_handler(
        64,
        [](const GuestSyscallRequest& request) {
            return GuestSyscallResult{
                static_cast<std::int64_t>(request.arguments[0]),
                0
            };
        }
    );
    assert(registration.ok());

    GuestSyscallRequest request{};
    request.number = 64;
    request.arguments[0] = 123;
    const auto response = dispatcher.dispatch(request);
    assert(response.ok());
    assert(response.value.value == 123);
    assert(dispatcher.contains(64));

    GuestSyscallRequest unknown{};
    unknown.number = 999999;
    assert(!dispatcher.dispatch(unknown).ok());

    GuestAddressSpace address_space;
    auto allocation = address_space.reserve(4096U);
    assert(allocation.ok());
    const std::uint32_t source = 0xA1B2C3D4U;
    assert(allocation.value.write(32U, &source, sizeof(source)).ok());
    std::uint32_t destination = 0U;
    assert(allocation.value.read(32U, &destination, sizeof(destination)).ok());
    assert(destination == source);
    assert(!allocation.value.write(4095U, &source, sizeof(source)).ok());
    assert(!allocation.value.protect(1U, 4096U, GuestMemoryProtection::Read).ok());

    GuestElfLoader elf_loader;
    const auto elf_image = make_minimal_aarch64_elf();
    auto loaded_elf = elf_loader.load(elf_image, address_space);
    assert(loaded_elf.ok());
    assert(loaded_elf.value.entry_point >= loaded_elf.value.image_begin);
    assert(loaded_elf.value.entry_point < loaded_elf.value.image_end);
    assert(loaded_elf.value.program_header_address >= loaded_elf.value.image_begin);
    assert(loaded_elf.value.program_header_count == 1U);
    assert(loaded_elf.value.interpreter.empty());

    std::uint8_t bss_byte = 1U;
    assert(loaded_elf.value.memory.read(512U, &bss_byte, sizeof(bss_byte)).ok());
    assert(bss_byte == 0U);

    std::vector<std::uint8_t> invalid_elf = elf_image;
    invalid_elf[EI_MAG0] = 0U;
    assert(!elf_loader.load(invalid_elf, address_space).ok());

    GuestProcess process(GuestProcessConfig{77U, {}, {}});
    assert(process.snapshot().state == GuestProcessState::New);
    const auto process_exec = process.exec(
        elf_image, address_space, {"/system/bin/test"}, {"ANDROID_ROOT=/system"});
    assert(process_exec.ok());
    const GuestProcessSnapshot ready_process = process.snapshot();
    assert(ready_process.state == GuestProcessState::Ready);
    assert(ready_process.entry_point != 0U);
    assert((ready_process.stack_pointer & 0xFU) == 0U);
    assert(!process.start().ok());
    assert(process.snapshot().state == GuestProcessState::Ready);
    assert(!process.mark_exited(0).ok());
    assert(process.snapshot().state == GuestProcessState::Ready);
    assert(!process.exec(
        invalid_elf, address_space, {"/system/bin/bad"}, {}).ok());
    const GuestProcessSnapshot rolled_back_process = process.snapshot();
    assert(rolled_back_process.state == GuestProcessState::Ready);
    assert(rolled_back_process.entry_point == ready_process.entry_point);
    assert(rolled_back_process.stack_pointer == ready_process.stack_pointer);

    StaticGuestFileReader guest_file_reader(make_minimal_aarch64_elf());
    GuestProcess interpreter_process(GuestProcessConfig{78U, {}, {}});
    const auto interpreter_exec = interpreter_process.exec(
        make_interpreted_aarch64_elf("/system/bin/linker64"),
        address_space,
        {"/system/bin/test"},
        {"ANDROID_ROOT=/system"},
        {},
        &guest_file_reader);
    assert(interpreter_exec.ok());
    assert(interpreter_process.snapshot().state == GuestProcessState::Ready);
    assert(interpreter_process.snapshot().entry_point != 0U);
    assert(guest_file_reader.last_path() == "/system/bin/linker64");

    GuestProcess missing_reader_process(GuestProcessConfig{79U, {}, {}});
    assert(!missing_reader_process.exec(
        make_interpreted_aarch64_elf("/system/bin/linker64"),
        address_space,
        {"/system/bin/test"},
        {}).ok());
    assert(missing_reader_process.snapshot().state == GuestProcessState::Failed);

    GuestProcess traversal_process(GuestProcessConfig{80U, {}, {}});
    assert(!traversal_process.exec(
        make_interpreted_aarch64_elf("/system/../linker64"),
        address_space,
        {"/system/bin/test"},
        {},
        {},
        &guest_file_reader).ok());
    assert(traversal_process.snapshot().state == GuestProcessState::Failed);


    GuestElfLoader relocation_loader;
    const auto relocation_image = make_relocatable_aarch64_elf();
    auto loaded_relocation_image = relocation_loader.load(relocation_image, address_space);
    assert(loaded_relocation_image.ok());
    GuestLinker linker;
    const auto dynamic_info = linker.inspect(loaded_relocation_image.value);
    assert(dynamic_info.ok());
    assert(dynamic_info.value.rela_size == sizeof(Elf64_Rela));
    assert(linker.relocate(loaded_relocation_image.value).ok());
    std::uint64_t relocated_value = 0U;
    assert(loaded_relocation_image.value.memory.read(
        0x1200U, &relocated_value, sizeof(relocated_value)).ok());
    assert(relocated_value ==
        static_cast<std::uint64_t>(loaded_relocation_image.value.load_bias) + 0x1234U);

    auto loaded_relro_image = relocation_loader.load(
        make_relro_relocatable_aarch64_elf(), address_space);
    assert(loaded_relro_image.ok());
    const auto relro_dynamic_info = linker.inspect(loaded_relro_image.value);
    assert(relro_dynamic_info.ok());
    assert(relro_dynamic_info.value.relro_size == 0x1000U);
    assert(linker.relocate(loaded_relro_image.value).ok());
    assert(loaded_relro_image.value.relro_applied);
    std::uint64_t relro_relocated_value = 0U;
    assert(loaded_relro_image.value.memory.read(
        0x1200U, &relro_relocated_value, sizeof(relro_relocated_value)).ok());
    assert(relro_relocated_value ==
        static_cast<std::uint64_t>(loaded_relro_image.value.load_bias) + 0x1234U);
    assert(!linker.relocate(loaded_relro_image.value).ok());

    auto invalid_relro_bytes = make_relro_relocatable_aarch64_elf();
    Elf64_Phdr invalid_relro{};
    const std::size_t relro_header_offset =
        sizeof(Elf64_Ehdr) + 3U * sizeof(Elf64_Phdr);
    std::memcpy(
        &invalid_relro,
        invalid_relro_bytes.data() + relro_header_offset,
        sizeof(invalid_relro));
    invalid_relro.p_vaddr = 0x3000U;
    std::memcpy(
        invalid_relro_bytes.data() + relro_header_offset,
        &invalid_relro,
        sizeof(invalid_relro));
    auto loaded_invalid_relro = relocation_loader.load(
        invalid_relro_bytes, address_space);
    assert(loaded_invalid_relro.ok());
    assert(!linker.inspect(loaded_invalid_relro.value).ok());

    std::vector<std::uint8_t> unsupported_rel_image = relocation_image;
    Elf64_Dyn unsupported_rel_tag{};
    std::memcpy(&unsupported_rel_tag, unsupported_rel_image.data() + 0x200U,
                sizeof(unsupported_rel_tag));
    unsupported_rel_tag.d_tag = DT_REL;
    std::memcpy(unsupported_rel_image.data() + 0x200U, &unsupported_rel_tag,
                sizeof(unsupported_rel_tag));
    auto loaded_unsupported_rel = relocation_loader.load(
        unsupported_rel_image, address_space);
    assert(loaded_unsupported_rel.ok());
    assert(!linker.inspect(loaded_unsupported_rel.value).ok());

    std::vector<std::uint8_t> transactional_relocation_image = relocation_image;
    Elf64_Dyn relocation_size_entry{};
    std::memcpy(&relocation_size_entry,
                transactional_relocation_image.data() + 0x200U + sizeof(Elf64_Dyn),
                sizeof(relocation_size_entry));
    relocation_size_entry.d_un.d_val = 2U * sizeof(Elf64_Rela);
    std::memcpy(transactional_relocation_image.data() + 0x200U + sizeof(Elf64_Dyn),
                &relocation_size_entry, sizeof(relocation_size_entry));
    Elf64_Rela unsupported_relocation{};
    unsupported_relocation.r_offset = 0x1208U;
    unsupported_relocation.r_info = ELF64_R_INFO(0U, 0xFFFFU);
    std::memcpy(transactional_relocation_image.data() + 0x1100U + sizeof(Elf64_Rela),
                &unsupported_relocation, sizeof(unsupported_relocation));
    auto loaded_transactional_relocation = relocation_loader.load(
        transactional_relocation_image, address_space);
    assert(loaded_transactional_relocation.ok());
    assert(!linker.relocate(loaded_transactional_relocation.value).ok());
    std::uint64_t untouched_relocation_target = 1U;
    assert(loaded_transactional_relocation.value.memory.read(
        0x1200U, &untouched_relocation_target,
        sizeof(untouched_relocation_target)).ok());
    assert(untouched_relocation_target == 0U);

    std::vector<std::uint8_t> overflowing_dynamic_image = relocation_image;
    Elf64_Phdr overflowing_dynamic_header{};
    const std::size_t dynamic_header_offset =
        sizeof(Elf64_Ehdr) + 2U * sizeof(Elf64_Phdr);
    std::memcpy(&overflowing_dynamic_header,
                overflowing_dynamic_image.data() + dynamic_header_offset,
                sizeof(overflowing_dynamic_header));
    overflowing_dynamic_header.p_vaddr =
        std::numeric_limits<std::uint64_t>::max();
    std::memcpy(overflowing_dynamic_image.data() + dynamic_header_offset,
                &overflowing_dynamic_header, sizeof(overflowing_dynamic_header));
    auto loaded_overflowing_dynamic = relocation_loader.load(
        overflowing_dynamic_image, address_space);
    assert(loaded_overflowing_dynamic.ok());
    assert(!linker.inspect(loaded_overflowing_dynamic.value).ok());

    const auto gnu_hash_image = make_gnu_hash_aarch64_elf();
    auto loaded_gnu_hash = relocation_loader.load(gnu_hash_image, address_space);
    assert(loaded_gnu_hash.ok());
    const auto gnu_hash_info = linker.inspect(loaded_gnu_hash.value);
    assert(gnu_hash_info.ok());
    assert(gnu_hash_info.value.gnu_hash == 0x1400U);
    assert(gnu_hash_info.value.symbol_count == 2U);

    auto dynamic_path_image = relocation_loader.load(
        make_dynamic_path_metadata_aarch64_elf(), address_space);
    assert(dynamic_path_image.ok());
    const auto dynamic_path_info = linker.inspect(dynamic_path_image.value);
    if (!dynamic_path_info.ok()) {
        std::fprintf(stderr, "dynamic path metadata inspect failed: %s\n",
                     dynamic_path_info.error.message.c_str());
    }
    assert(dynamic_path_info.ok());
    assert(dynamic_path_info.value.soname == "libmetadata.so");
    assert(dynamic_path_info.value.rpath == "$ORIGIN/../lib");
    assert(dynamic_path_info.value.runpath == "$ORIGIN/vendor");
    assert(dynamic_path_info.value.dependencies.size() == 1U);
    assert(dynamic_path_info.value.dependencies[0].name == "libmetadata.so");

    auto invalid_soname_image_bytes = make_dynamic_path_metadata_aarch64_elf();
    Elf64_Dyn invalid_soname_entry{};
    std::memcpy(
        &invalid_soname_entry,
        invalid_soname_image_bytes.data() + 0x200U + 2U * sizeof(Elf64_Dyn),
        sizeof(invalid_soname_entry));
    invalid_soname_entry.d_un.d_val = std::numeric_limits<std::uint64_t>::max();
    std::memcpy(
        invalid_soname_image_bytes.data() + 0x200U + 2U * sizeof(Elf64_Dyn),
        &invalid_soname_entry,
        sizeof(invalid_soname_entry));
    auto invalid_soname_image = relocation_loader.load(
        invalid_soname_image_bytes, address_space);
    assert(invalid_soname_image.ok());
    assert(!linker.inspect(invalid_soname_image.value).ok());
    std::vector<GuestLoadedObject> symbol_scope;
    symbol_scope.push_back(GuestLoadedObject{
        "/system/lib64/libsymbols.so",
        std::move(loaded_gnu_hash.value),
        gnu_hash_info.value,
        {}
    });
    const auto resolved_foo = linker.resolve_symbol(
        symbol_scope, "foo", STB_GLOBAL, STT_FUNC);
    assert(resolved_foo.ok());
    assert(!resolved_foo.value.weak);
    assert(resolved_foo.value.address ==
        symbol_scope[0].image.load_bias + 0x100U);
    assert(!linker.resolve_symbol(
        symbol_scope, "missing", STB_GLOBAL, STT_FUNC).ok());

    auto weak_image = relocation_loader.load(
        make_gnu_hash_aarch64_elf(STB_WEAK), address_space);
    auto strong_image = relocation_loader.load(
        make_gnu_hash_aarch64_elf(STB_GLOBAL), address_space);
    assert(weak_image.ok());
    assert(strong_image.ok());
    const auto weak_info = linker.inspect(weak_image.value);
    const auto strong_info = linker.inspect(strong_image.value);
    assert(weak_info.ok());
    assert(strong_info.ok());
    std::vector<GuestLoadedObject> weak_then_strong_scope;
    weak_then_strong_scope.push_back(GuestLoadedObject{
        "/system/lib64/libweak.so", std::move(weak_image.value), weak_info.value, {}});
    weak_then_strong_scope.push_back(GuestLoadedObject{
        "/system/lib64/libstrong.so", std::move(strong_image.value), strong_info.value, {}});
    const auto strong_override = linker.resolve_symbol(
        weak_then_strong_scope, "foo", STB_GLOBAL, STT_FUNC);
    assert(strong_override.ok());
    assert(!strong_override.value.weak);
    assert(strong_override.value.address ==
        weak_then_strong_scope[1].image.load_bias + 0x100U);

    auto weak_only_image = relocation_loader.load(
        make_gnu_hash_aarch64_elf(STB_WEAK), address_space);
    assert(weak_only_image.ok());
    const auto weak_only_info = linker.inspect(weak_only_image.value);
    assert(weak_only_info.ok());
    std::vector<GuestLoadedObject> weak_only_scope;
    weak_only_scope.push_back(GuestLoadedObject{
        "/system/lib64/libweak-only.so",
        std::move(weak_only_image.value),
        weak_only_info.value,
        {}
    });
    const auto weak_fallback = linker.resolve_symbol(
        weak_only_scope, "foo", STB_GLOBAL, STT_FUNC);
    assert(weak_fallback.ok());
    assert(weak_fallback.value.weak);
    assert(weak_fallback.value.address ==
        weak_only_scope[0].image.load_bias + 0x100U);

    auto versioned_provider_image = relocation_loader.load(
        make_versioned_gnu_hash_aarch64_elf("VER_1"), address_space);
    assert(versioned_provider_image.ok());
    const auto versioned_provider_info = linker.inspect(versioned_provider_image.value);
    assert(versioned_provider_info.ok());
    assert(versioned_provider_info.value.version_definitions.size() == 1U);
    assert(versioned_provider_info.value.version_definitions[0].index == 2U);
    assert(versioned_provider_info.value.version_definitions[0].name == "VER_1");
    std::vector<GuestLoadedObject> versioned_provider_scope;
    versioned_provider_scope.push_back(GuestLoadedObject{
        "/system/lib64/libversioned.so",
        std::move(versioned_provider_image.value),
        versioned_provider_info.value,
        {}
    });
    const auto version_match = linker.resolve_symbol(
        versioned_provider_scope,
        "foo",
        STB_GLOBAL,
        STT_FUNC,
        "VER_1",
        elf_version_hash("VER_1"));
    assert(version_match.ok());
    assert(!linker.resolve_symbol(
        versioned_provider_scope,
        "foo",
        STB_GLOBAL,
        STT_FUNC,
        "VER_1",
        elf_version_hash("VER_1") ^ 1U).ok());
    assert(!linker.resolve_symbol(
        versioned_provider_scope, "foo", STB_GLOBAL, STT_FUNC, "VER_2").ok());
    assert(linker.resolve_symbol(
        versioned_provider_scope, "foo", STB_GLOBAL, STT_FUNC).ok());

    auto malformed_version_image_bytes =
        make_versioned_gnu_hash_aarch64_elf("VER_1");
    Elf64_Verdef malformed_definition{};
    std::memcpy(
        &malformed_definition,
        malformed_version_image_bytes.data() + 0x1720U,
        sizeof(malformed_definition));
    malformed_definition.vd_next = sizeof(Elf64_Verdef);
    std::memcpy(
        malformed_version_image_bytes.data() + 0x1720U,
        &malformed_definition,
        sizeof(malformed_definition));
    auto malformed_version_image = relocation_loader.load(
        malformed_version_image_bytes, address_space);
    assert(malformed_version_image.ok());
    assert(!linker.inspect(malformed_version_image.value).ok());

    auto invalid_symbol_image_bytes = make_gnu_hash_aarch64_elf();
    Elf64_Sym invalid_symbol{};
    std::memcpy(
        &invalid_symbol,
        invalid_symbol_image_bytes.data() + 0x1500U + sizeof(Elf64_Sym),
        sizeof(invalid_symbol));
    invalid_symbol.st_value = 0x3000U;
    std::memcpy(
        invalid_symbol_image_bytes.data() + 0x1500U + sizeof(Elf64_Sym),
        &invalid_symbol,
        sizeof(invalid_symbol));
    auto invalid_symbol_image = relocation_loader.load(
        invalid_symbol_image_bytes, address_space);
    assert(invalid_symbol_image.ok());
    const auto invalid_symbol_info = linker.inspect(invalid_symbol_image.value);
    assert(invalid_symbol_info.ok());
    std::vector<GuestLoadedObject> invalid_symbol_scope;
    invalid_symbol_scope.push_back(GuestLoadedObject{
        "/system/lib64/libinvalid-symbol.so",
        std::move(invalid_symbol_image.value),
        invalid_symbol_info.value,
        {}
    });
    assert(!linker.resolve_symbol(
        invalid_symbol_scope, "foo", STB_GLOBAL, STT_FUNC).ok());

    auto tls_symbol_image_bytes = make_gnu_hash_aarch64_elf();
    Elf64_Sym tls_symbol{};
    std::memcpy(
        &tls_symbol,
        tls_symbol_image_bytes.data() + 0x1500U + sizeof(Elf64_Sym),
        sizeof(tls_symbol));
    tls_symbol.st_info = ELF64_ST_INFO(STB_GLOBAL, STT_TLS);
    std::memcpy(
        tls_symbol_image_bytes.data() + 0x1500U + sizeof(Elf64_Sym),
        &tls_symbol,
        sizeof(tls_symbol));
    auto tls_symbol_image = relocation_loader.load(
        tls_symbol_image_bytes, address_space);
    assert(tls_symbol_image.ok());
    const auto tls_symbol_info = linker.inspect(tls_symbol_image.value);
    assert(tls_symbol_info.ok());
    std::vector<GuestLoadedObject> tls_symbol_scope;
    tls_symbol_scope.push_back(GuestLoadedObject{
        "/system/lib64/libtls-symbol.so",
        std::move(tls_symbol_image.value),
        tls_symbol_info.value,
        {}
    });
    assert(!linker.resolve_symbol(
        tls_symbol_scope, "foo", STB_GLOBAL, STT_TLS).ok());

    const auto dependency_root = make_dependency_aarch64_elf("libdep.so");
    MapGuestFileReader graph_reader({
        {"/system/lib64/libdep.so", make_minimal_aarch64_elf()}
    });
    GuestObjectGraphLoader graph_loader;

    const auto soname_alias_root =
        make_soname_graph_aarch64_elf("", {"libdep.so", "libalias.so"});
    MapGuestFileReader soname_alias_reader({
        {"/system/lib64/libdep.so",
         make_soname_graph_aarch64_elf("libalias.so", {})}
    });
    const auto soname_alias_graph = graph_loader.load(
        "/system/bin/soname-alias-root",
        soname_alias_root,
        address_space,
        soname_alias_reader);
    assert(soname_alias_graph.ok());
    assert(soname_alias_graph.value.objects.size() == 2U);
    assert(soname_alias_graph.value.objects[0].dependencies.size() == 2U);
    assert(soname_alias_graph.value.objects[0].dependencies[0] == 1U);
    assert(soname_alias_graph.value.objects[0].dependencies[1] == 1U);
    assert(soname_alias_graph.value.objects[1].dynamic_info.soname == "libalias.so");

    const auto duplicate_soname_root =
        make_soname_graph_aarch64_elf("libduplicate.so", {"libdep.so"});
    MapGuestFileReader duplicate_soname_reader({
        {"/system/lib64/libdep.so",
         make_soname_graph_aarch64_elf("libduplicate.so", {})}
    });
    assert(!graph_loader.load(
        "/system/bin/duplicate-soname-root",
        duplicate_soname_root,
        address_space,
        duplicate_soname_reader).ok());

    MapGuestFileReader namespace_reader({
        {"/vendor/lib64/libdep.so", make_minimal_aarch64_elf()},
        {"/apex/com.android.runtime/lib64/libdep.so", make_minimal_aarch64_elf()}
    });
    GuestObjectGraphOptions isolated_namespace_options{};
    isolated_namespace_options.default_namespace = "system";
    isolated_namespace_options.namespaces = {
        {"system", {"/system/lib64"}, {}},
        {"vendor", {"/vendor/lib64"}, {}},
        {"apex", {"/apex/com.android.runtime/lib64"}, {}}
    };
    GuestObjectGraphLoader isolated_namespace_loader(isolated_namespace_options);
    assert(!isolated_namespace_loader.load(
        "/system/bin/namespace-root",
        dependency_root,
        address_space,
        namespace_reader).ok());

    GuestObjectGraphOptions linked_vendor_options = isolated_namespace_options;
    linked_vendor_options.namespaces[0].linked_namespaces = {"vendor"};
    linked_vendor_options.namespaces[0].linked_namespace_libraries = {
        {"vendor", {"libdep.so"}}
    };
    GuestObjectGraphLoader linked_vendor_loader(linked_vendor_options);
    auto linked_vendor_graph = linked_vendor_loader.load(
        "/system/bin/namespace-root",
        dependency_root,
        address_space,
        namespace_reader);
    assert(linked_vendor_graph.ok());
    assert(linked_vendor_graph.value.objects.size() == 2U);
    assert(linked_vendor_graph.value.objects[1].namespace_name == "vendor");
    assert(linked_vendor_graph.value.objects[0].visible_object_indices.size() == 2U);

    GuestObjectGraphOptions allowed_vendor_options = linked_vendor_options;
    allowed_vendor_options.namespaces[1].has_allowed_libraries = true;
    allowed_vendor_options.namespaces[1].allowed_libraries = {"libdep.so"};
    GuestObjectGraphLoader allowed_vendor_loader(allowed_vendor_options);
    assert(allowed_vendor_loader.load(
        "/system/bin/namespace-root", dependency_root, address_space, namespace_reader).ok());

    GuestObjectGraphOptions denied_vendor_options = linked_vendor_options;
    denied_vendor_options.namespaces[1].has_allowed_libraries = true;
    denied_vendor_options.namespaces[1].allowed_libraries = {"libvendor.so"};
    GuestObjectGraphLoader denied_vendor_loader(denied_vendor_options);
    assert(!denied_vendor_loader.load(
        "/system/bin/namespace-root", dependency_root, address_space, namespace_reader).ok());

    GuestObjectGraphOptions denied_system_options = isolated_namespace_options;
    denied_system_options.namespaces[0].has_allowed_libraries = true;
    denied_system_options.namespaces[0].allowed_libraries = {};
    GuestObjectGraphLoader denied_system_loader(denied_system_options);
    assert(!denied_system_loader.load(
        "/system/bin/namespace-root", dependency_root, address_space, namespace_reader).ok());

    GuestObjectGraphOptions apex_namespace_options = isolated_namespace_options;
    apex_namespace_options.namespaces[0].linked_namespaces = {"apex"};
    apex_namespace_options.namespaces[0].linked_namespace_libraries = {
        {"apex", {"libdep.so"}}
    };
    GuestObjectGraphLoader apex_namespace_loader(apex_namespace_options);
    auto apex_namespace_graph = apex_namespace_loader.load(
        "/system/bin/namespace-root",
        dependency_root,
        address_space,
        namespace_reader);
    assert(apex_namespace_graph.ok());
    assert(apex_namespace_graph.value.objects[1].namespace_name == "apex");

    GuestObjectGraphOptions invalid_namespace_options = isolated_namespace_options;
    invalid_namespace_options.namespaces[0].linked_namespaces = {"missing"};
    GuestObjectGraphLoader invalid_namespace_loader(invalid_namespace_options);
    assert(!invalid_namespace_loader.load(
        "/system/bin/namespace-root",
        dependency_root,
        address_space,
        namespace_reader).ok());

    GuestObjectGraphOptions noncanonical_namespace_path_options = isolated_namespace_options;
    noncanonical_namespace_path_options.namespaces[0].search_paths = {"/system//lib64"};
    GuestObjectGraphLoader noncanonical_namespace_path_loader(noncanonical_namespace_path_options);
    assert(!noncanonical_namespace_path_loader.load(
        "/system/bin/namespace-root",
        dependency_root,
        address_space,
        namespace_reader).ok());

    noncanonical_namespace_path_options.namespaces[0].search_paths = {"/system/lib64/"};
    GuestObjectGraphLoader trailing_separator_namespace_path_loader(
        noncanonical_namespace_path_options);
    assert(!trailing_separator_namespace_path_loader.load(
        "/system/bin/namespace-root",
        dependency_root,
        address_space,
        namespace_reader).ok());

    const auto cross_object_root = make_versioned_symbol_relocation_root_aarch64_elf();
    MapGuestFileReader cross_object_reader({
        {"/system/lib64/libdep.so", make_versioned_gnu_hash_aarch64_elf("VER_1")}
    });
    auto cross_object_graph = graph_loader.load(
        "/system/bin/cross-object-root",
        cross_object_root,
        address_space,
        cross_object_reader);
    assert(cross_object_graph.ok());
    assert(cross_object_graph.value.objects.size() == 2U);
    const GuestSymbolResolver cross_object_resolver =
        [&linker, &cross_object_graph](
            const std::string& symbol_name,
            std::uint8_t binding,
            std::uint8_t type,
            const std::string& version,
            std::uint32_t version_hash,
            bool weak_version) {
            static_cast<void>(weak_version);
            return linker.resolve_symbol(
                cross_object_graph.value.objects,
                symbol_name,
                binding,
                type,
                version,
                version_hash);
        };
    assert(linker.relocate(
        cross_object_graph.value.objects[0].image,
        cross_object_resolver).ok());
    std::uint64_t cross_object_relocation_value = 0U;
    assert(cross_object_graph.value.objects[0].image.memory.read(
        0x1200U,
        &cross_object_relocation_value,
        sizeof(cross_object_relocation_value)).ok());
    assert(cross_object_relocation_value ==
        cross_object_graph.value.objects[1].image.load_bias + 0x100U);

    auto mismatched_version_root =
        make_versioned_symbol_relocation_root_aarch64_elf();
    const char mismatched_version_name[] = "VER_2";
    std::memcpy(
        mismatched_version_root.data() + 0x1300U + 15U,
        mismatched_version_name,
        sizeof(mismatched_version_name));
    MapGuestFileReader mismatched_version_reader({
        {"/system/lib64/libdep.so", make_versioned_gnu_hash_aarch64_elf("VER_1")}
    });
    auto mismatched_version_graph = graph_loader.load(
        "/system/bin/version-mismatch-root",
        mismatched_version_root,
        address_space,
        mismatched_version_reader);
    assert(mismatched_version_graph.ok());
    const GuestSymbolResolver mismatched_version_resolver =
        [&linker, &mismatched_version_graph](
            const std::string& symbol_name,
            std::uint8_t binding,
            std::uint8_t type,
            const std::string& version,
            std::uint32_t version_hash,
            bool weak_version) {
            static_cast<void>(weak_version);
            return linker.resolve_symbol(
                mismatched_version_graph.value.objects,
                symbol_name,
                binding,
                type,
                version,
                version_hash);
        };
    assert(!linker.relocate(
        mismatched_version_graph.value.objects[0].image,
        mismatched_version_resolver).ok());

    auto weak_version_root = make_versioned_symbol_relocation_root_aarch64_elf();
    Elf64_Vernaux weak_version_requirement{};
    std::memcpy(
        &weak_version_requirement,
        weak_version_root.data() + 0x1720U + sizeof(Elf64_Verneed),
        sizeof(weak_version_requirement));
    weak_version_requirement.vna_flags = VER_FLG_WEAK;
    weak_version_requirement.vna_hash = elf_version_hash("VER_2");
    std::memcpy(
        weak_version_root.data() + 0x1720U + sizeof(Elf64_Verneed),
        &weak_version_requirement,
        sizeof(weak_version_requirement));
    const char weak_version_name[] = "VER_2";
    std::memcpy(
        weak_version_root.data() + 0x1300U + 15U,
        weak_version_name,
        sizeof(weak_version_name));
    MapGuestFileReader weak_version_reader({
        {"/system/lib64/libdep.so", make_versioned_gnu_hash_aarch64_elf("VER_1")}
    });
    auto weak_version_graph = graph_loader.load(
        "/system/bin/weak-version-root",
        weak_version_root,
        address_space,
        weak_version_reader);
    assert(weak_version_graph.ok());
    const GuestSymbolResolver weak_version_resolver =
        [&linker, &weak_version_graph](
            const std::string& symbol_name,
            std::uint8_t binding,
            std::uint8_t type,
            const std::string& version,
            std::uint32_t version_hash,
            bool weak_version) {
            static_cast<void>(weak_version);
            return linker.resolve_symbol(
                weak_version_graph.value.objects,
                symbol_name,
                binding,
                type,
                version,
                version_hash);
        };
    assert(linker.relocate(
        weak_version_graph.value.objects[0].image,
        weak_version_resolver).ok());

    auto malformed_requirement_bytes =
        make_versioned_symbol_relocation_root_aarch64_elf();
    Elf64_Vernaux malformed_requirement{};
    const std::size_t requirement_auxiliary_offset =
        0x1720U + sizeof(Elf64_Verneed);
    std::memcpy(
        &malformed_requirement,
        malformed_requirement_bytes.data() + requirement_auxiliary_offset,
        sizeof(malformed_requirement));
    malformed_requirement.vna_next = sizeof(Elf64_Vernaux);
    std::memcpy(
        malformed_requirement_bytes.data() + requirement_auxiliary_offset,
        &malformed_requirement,
        sizeof(malformed_requirement));
    auto malformed_requirement_image = relocation_loader.load(
        malformed_requirement_bytes, address_space);
    assert(malformed_requirement_image.ok());
    assert(!linker.inspect(malformed_requirement_image.value).ok());

    auto duplicate_requirement_bytes =
        make_versioned_symbol_relocation_root_aarch64_elf();
    Elf64_Verneed duplicate_requirement{};
    std::memcpy(
        &duplicate_requirement,
        duplicate_requirement_bytes.data() + 0x1720U,
        sizeof(duplicate_requirement));
    duplicate_requirement.vn_cnt = 2U;
    std::memcpy(
        duplicate_requirement_bytes.data() + 0x1720U,
        &duplicate_requirement,
        sizeof(duplicate_requirement));
    Elf64_Vernaux first_requirement_auxiliary{};
    std::memcpy(
        &first_requirement_auxiliary,
        duplicate_requirement_bytes.data() + requirement_auxiliary_offset,
        sizeof(first_requirement_auxiliary));
    first_requirement_auxiliary.vna_next = sizeof(Elf64_Vernaux);
    std::memcpy(
        duplicate_requirement_bytes.data() + requirement_auxiliary_offset,
        &first_requirement_auxiliary,
        sizeof(first_requirement_auxiliary));
    Elf64_Vernaux duplicate_requirement_auxiliary{};
    duplicate_requirement_auxiliary.vna_hash = first_requirement_auxiliary.vna_hash;
    duplicate_requirement_auxiliary.vna_other = first_requirement_auxiliary.vna_other;
    duplicate_requirement_auxiliary.vna_name = first_requirement_auxiliary.vna_name;
    std::memcpy(
        duplicate_requirement_bytes.data() + requirement_auxiliary_offset +
            sizeof(Elf64_Vernaux),
        &duplicate_requirement_auxiliary,
        sizeof(duplicate_requirement_auxiliary));
    auto duplicate_requirement_image = relocation_loader.load(
        duplicate_requirement_bytes, address_space);
    assert(duplicate_requirement_image.ok());
    assert(!linker.inspect(duplicate_requirement_image.value).ok());

    const auto object_graph = graph_loader.load(
        "/system/bin/graph-test", dependency_root, address_space, graph_reader);
    assert(object_graph.ok());
    assert(object_graph.value.objects.size() == 2U);
    assert(object_graph.value.root_index == 0U);
    assert(object_graph.value.objects[0].dependencies.size() == 1U);
    assert(object_graph.value.objects[1].path == "/system/lib64/libdep.so");

    GuestObjectGraphOptions rpath_options{};
    rpath_options.library_search_paths = {"/system/lib", "/system/lib64"};
    GuestObjectGraphLoader rpath_loader(rpath_options);
    const auto rpath_root = make_soname_graph_aarch64_elf(
        "app", {"libchild.so"}, "$ORIGIN/../lib");
    MapGuestFileReader rpath_reader({
        {"/system/lib/libchild.so", make_soname_graph_aarch64_elf("libchild.so", {})}
    });
    const auto rpath_graph = rpath_loader.load(
        "/system/bin/app", rpath_root, address_space, rpath_reader);
    assert(rpath_graph.ok());
    assert(rpath_graph.value.objects.size() == 2U);
    assert(rpath_graph.value.objects[1].path == "/system/lib/libchild.so");

    GuestObjectGraphOptions permitted_path_options{};
    permitted_path_options.default_namespace = "system";
    permitted_path_options.namespaces = {
        {"system", {"/system/lib64"}, {}, {}, {"/vendor/private"}, true}
    };
    GuestObjectGraphLoader permitted_path_loader(permitted_path_options);
    const auto permitted_path_root = make_soname_graph_aarch64_elf(
        "app", {"libprivate.so"}, "/vendor/private");
    MapGuestFileReader permitted_path_reader({
        {"/vendor/private/libprivate.so",
         make_soname_graph_aarch64_elf("libprivate.so", {})}
    });
    const auto permitted_path_graph = permitted_path_loader.load(
        "/system/bin/app", permitted_path_root,
        address_space, permitted_path_reader);
    assert(permitted_path_graph.ok());
    assert(permitted_path_graph.value.objects[1].path ==
           "/vendor/private/libprivate.so");

    assert(permitted_path_graph.value.objects[1].path ==
           "/vendor/private/libprivate.so");

    GuestObjectGraphOptions isolated_search_options{};
    isolated_search_options.default_namespace = "isolated";
    isolated_search_options.namespaces = {
        {"isolated", {"/system/lib"}, {}, {}, {}, true}
    };
    GuestObjectGraphLoader isolated_search_loader(isolated_search_options);
    MapGuestFileReader isolated_search_reader({
        {"/system/lib/libdirect.so",
         make_soname_graph_aarch64_elf("libdirect.so", {})},
        {"/system/lib/nested/libnested.so",
         make_soname_graph_aarch64_elf("libnested.so", {})}
    });
    const auto direct_search_root = make_soname_graph_aarch64_elf(
        "app", {"libdirect.so"});
    assert(isolated_search_loader.load(
        "/system/bin/app", direct_search_root,
        address_space, isolated_search_reader).ok());
    const auto nested_search_root = make_soname_graph_aarch64_elf(
        "app", {"libnested.so"}, "/system/lib/nested");
    assert(!isolated_search_loader.load(
        "/system/bin/app", nested_search_root,
        address_space, isolated_search_reader).ok());

    GuestObjectGraphOptions nonisolated_options{};
    nonisolated_options.default_namespace = "nonisolated";
    nonisolated_options.namespaces = {
        {"nonisolated", {"/system/lib"}, {}, {}, {}, false}
    };
    GuestObjectGraphLoader nonisolated_loader(nonisolated_options);
    const auto nonisolated_nested_graph = nonisolated_loader.load(
        "/system/bin/app", nested_search_root,
        address_space, isolated_search_reader);
    assert(nonisolated_nested_graph.ok());
    assert(nonisolated_nested_graph.value.objects[1].path ==
           "/system/lib/nested/libnested.so");
    const auto denied_permitted_path_root = make_soname_graph_aarch64_elf(
        "app", {"libprivate.so"}, "/data/local/tmp");
    assert(!permitted_path_loader.load(
        "/system/bin/app", denied_permitted_path_root,
        address_space, permitted_path_reader).ok());

    GuestObjectGraphOptions runpath_options{};
    runpath_options.library_search_paths = {"/system/old", "/system/new", "/system/lib64"};
    GuestObjectGraphLoader runpath_loader(runpath_options);
    const auto runpath_root = make_soname_graph_aarch64_elf(
        "app", {"libchoice.so"}, "/system/old", "/system/new");
    MapGuestFileReader runpath_reader({
        {"/system/old/libchoice.so", make_soname_graph_aarch64_elf("libchoice.so", {})},
        {"/system/new/libchoice.so", make_soname_graph_aarch64_elf("libchoice.so", {})}
    });
    const auto runpath_graph = runpath_loader.load(
        "/system/bin/app", runpath_root, address_space, runpath_reader);
    assert(runpath_graph.ok());
    assert(runpath_graph.value.objects[1].path == "/system/new/libchoice.so");

    const auto inherited_rpath_root = make_soname_graph_aarch64_elf(
        "app", {"libchild.so"}, "$ORIGIN/../lib");
    MapGuestFileReader inherited_rpath_reader({
        {"/system/lib/libchild.so",
         make_soname_graph_aarch64_elf("libchild.so", {"libgrandchild.so"})},
        {"/system/lib/libgrandchild.so",
         make_soname_graph_aarch64_elf("libgrandchild.so", {})}
    });
    const auto inherited_rpath_graph = rpath_loader.load(
        "/system/bin/app", inherited_rpath_root, address_space, inherited_rpath_reader);
    assert(inherited_rpath_graph.ok());
    assert(inherited_rpath_graph.value.objects.size() == 3U);
    assert(inherited_rpath_graph.value.objects[2].path ==
           "/system/lib/libgrandchild.so");

    const auto non_inherited_runpath_root = make_soname_graph_aarch64_elf(
        "app", {"libchild.so"}, {}, "/system/lib");
    MapGuestFileReader non_inherited_runpath_reader({
        {"/system/lib/libchild.so",
         make_soname_graph_aarch64_elf("libchild.so", {"libgrandchild.so"})},
        {"/system/lib/libgrandchild.so",
         make_soname_graph_aarch64_elf("libgrandchild.so", {})}
    });
    assert(!runpath_loader.load(
        "/system/bin/app", non_inherited_runpath_root,
        address_space, non_inherited_runpath_reader).ok());

    GuestObjectGraphOptions linked_rpath_options{};
    linked_rpath_options.default_namespace = "system";
    linked_rpath_options.namespaces = {
        {"system", {"/system/lib", "/system/lib64"}, {"vendor"}},
        {"vendor", {"/vendor/lib"}, {}}
    };
    GuestObjectGraphLoader linked_rpath_loader(linked_rpath_options);
    const auto linked_rpath_root = make_soname_graph_aarch64_elf(
        "app", {"libvendor-child.so"}, "/system/lib");
    MapGuestFileReader linked_rpath_reader({
        {"/vendor/lib/libvendor-child.so",
         make_soname_graph_aarch64_elf("libvendor-child.so", {"libsystem-grandchild.so"})},
        {"/system/lib/libsystem-grandchild.so",
         make_soname_graph_aarch64_elf("libsystem-grandchild.so", {})}
    });
    assert(!linked_rpath_loader.load(
        "/system/bin/app", linked_rpath_root,
        address_space, linked_rpath_reader).ok());

    GuestObjectGraphOptions exported_namespace_options{};
    exported_namespace_options.default_namespace = "system";
    exported_namespace_options.namespaces = {
        {"system", {"/system/lib"}, {"vendor"},
         {{"vendor", {"libvendor-api.so"}}}},
        {"vendor", {"/vendor/lib"}, {}}
    };
    GuestObjectGraphLoader exported_namespace_loader(exported_namespace_options);
    const auto exported_namespace_root = make_soname_graph_aarch64_elf(
        "app", {"libvendor-api.so"});
    MapGuestFileReader exported_namespace_reader({
        {"/vendor/lib/libvendor-api.so",
         make_soname_graph_aarch64_elf("libvendor-api.so", {})}
    });
    const auto exported_namespace_graph = exported_namespace_loader.load(
        "/system/bin/app", exported_namespace_root,
        address_space, exported_namespace_reader);
    assert(exported_namespace_graph.ok());
    assert(exported_namespace_graph.value.objects.size() == 2U);
    assert(std::find(
        exported_namespace_graph.value.objects[0].visible_object_indices.begin(),
        exported_namespace_graph.value.objects[0].visible_object_indices.end(),
        1U) != exported_namespace_graph.value.objects[0].visible_object_indices.end());

    GuestObjectGraphOptions exported_soname_options{};
    exported_soname_options.default_namespace = "system";
    exported_soname_options.namespaces = {
        {"system", {"/system/lib"}, {"vendor"},
         {{"vendor", {"libdep.so", "libvendor-api.so"}}}},
        {"vendor", {"/vendor/lib"}, {}}
    };
    GuestObjectGraphLoader exported_soname_loader(exported_soname_options);
    const auto exported_soname_root = make_soname_graph_aarch64_elf(
        "app", {"libdep.so", "libvendor-api.so"});
    MapGuestFileReader exported_soname_reader({
        {"/vendor/lib/libdep.so",
         make_soname_graph_aarch64_elf("libvendor-api.so", {})}
    });
    const auto exported_soname_graph = exported_soname_loader.load(
        "/system/bin/app", exported_soname_root,
        address_space, exported_soname_reader);
    assert(exported_soname_graph.ok());
    assert(exported_soname_graph.value.objects.size() == 2U);
    assert(exported_soname_graph.value.objects[0].dependencies.size() == 2U);
    assert(exported_soname_graph.value.objects[0].dependencies[0] == 1U);
    assert(exported_soname_graph.value.objects[0].dependencies[1] == 1U);

    GuestObjectGraphOptions denied_soname_options = exported_soname_options;
    denied_soname_options.namespaces[0].linked_namespace_libraries["vendor"] = {
        "libdep.so"
    };
    GuestObjectGraphLoader denied_soname_loader(denied_soname_options);
    assert(!denied_soname_loader.load(
        "/system/bin/app", exported_soname_root,
        address_space, exported_soname_reader).ok());

    GuestObjectGraphOptions allow_all_namespace_options{};
    allow_all_namespace_options.default_namespace = "system";
    allow_all_namespace_options.namespaces = {
        {"system", {"/system/lib"}, {"vendor"}, {}, {}, false, false, {}, false, {"vendor"}},
        {"vendor", {"/vendor/lib"}, {}}
    };
    GuestObjectGraphLoader allow_all_namespace_loader(allow_all_namespace_options);
    const auto allow_all_namespace_root = make_soname_graph_aarch64_elf(
        "app", {"libnot_predeclared.so"});
    MapGuestFileReader allow_all_namespace_reader({
        {"/vendor/lib/libnot_predeclared.so",
         make_soname_graph_aarch64_elf("libnot_predeclared.so", {})}
    });
    const auto allow_all_namespace_graph = allow_all_namespace_loader.load(
        "/system/bin/app", allow_all_namespace_root,
        address_space, allow_all_namespace_reader);
    assert(allow_all_namespace_graph.ok());
    assert(allow_all_namespace_graph.value.objects.size() == 2U);

    GuestObjectGraphOptions denied_namespace_options{};
    denied_namespace_options.default_namespace = "system";
    denied_namespace_options.namespaces = {
        {"system", {"/system/lib"}, {"vendor"}},
        {"vendor", {"/vendor/lib"}, {}}
    };
    GuestObjectGraphLoader denied_namespace_loader(denied_namespace_options);
    assert(!denied_namespace_loader.load(
        "/system/bin/app", exported_namespace_root,
        address_space, exported_namespace_reader).ok());

    const auto malformed_origin_token_root = make_soname_graph_aarch64_elf(
        "app", {"libchild.so"}, "$ORIGINsuffix");
    assert(!rpath_loader.load(
        "/system/bin/app", malformed_origin_token_root,
        address_space, rpath_reader).ok());

    const auto invalid_token_root = make_soname_graph_aarch64_elf(
        "app", {"libchild.so"}, "$LIB/private");
    assert(!rpath_loader.load(
        "/system/bin/app", invalid_token_root, address_space, rpath_reader).ok());
    const auto escaping_root = make_soname_graph_aarch64_elf(
        "app", {"libchild.so"}, "$ORIGIN/../../outside");
    assert(!rpath_loader.load(
        "/system/bin/app", escaping_root, address_space, rpath_reader).ok());

    MapGuestFileReader cyclic_graph_reader({
        {"/system/lib64/libdep.so", make_dependency_aarch64_elf("libdep.so")}
    });
    const auto cyclic_graph = graph_loader.load(
        "/system/bin/graph-test", dependency_root, address_space, cyclic_graph_reader);
    assert(cyclic_graph.ok());
    assert(cyclic_graph.value.objects.size() == 2U);
    assert(cyclic_graph.value.objects[1].dependencies.size() == 1U);
    assert(cyclic_graph.value.objects[1].dependencies[0] == 1U);

    MapGuestFileReader missing_dependency_reader({});
    GuestProcess graph_process(GuestProcessConfig{81U, {}, {}});
    const auto graph_process_exec = graph_process.exec(
        dependency_root,
        address_space,
        {"/system/bin/graph-test"},
        {},
        {},
        &graph_reader);
    assert(graph_process_exec.ok());
    assert(graph_process.snapshot().state == GuestProcessState::Ready);

    const GuestProcessSnapshot graph_process_before_failure = graph_process.snapshot();
    assert(!graph_process.exec(
        dependency_root,
        address_space,
        {"/system/bin/graph-test"},
        {},
        {},
        &missing_dependency_reader).ok());
    assert(graph_process.snapshot().state == GuestProcessState::Ready);
    assert(graph_process.snapshot().entry_point == graph_process_before_failure.entry_point);

    GuestProcess graph_relocation_rollback_process(GuestProcessConfig{82U, {}, {}});
    assert(graph_relocation_rollback_process.exec(
        make_minimal_aarch64_elf(),
        address_space,
        {"/system/bin/previous-image"},
        {}).ok());
    const GuestProcessSnapshot before_graph_relocation_failure =
        graph_relocation_rollback_process.snapshot();
    MapGuestFileReader failing_relocation_reader({
        {"/system/lib64/libdep.so",
         make_versioned_provider_with_invalid_relocation()}
    });
    assert(!graph_relocation_rollback_process.exec(
        make_versioned_symbol_relocation_root_aarch64_elf(),
        address_space,
        {"/system/bin/versioned-root"},
        {},
        {},
        &failing_relocation_reader).ok());
    const GuestProcessSnapshot after_graph_relocation_failure =
        graph_relocation_rollback_process.snapshot();
    assert(after_graph_relocation_failure.state == GuestProcessState::Ready);
    assert(after_graph_relocation_failure.entry_point ==
        before_graph_relocation_failure.entry_point);
    assert(after_graph_relocation_failure.stack_pointer ==
        before_graph_relocation_failure.stack_pointer);

    GuestObjectGraphOptions constrained_graph_options{};
    constrained_graph_options.maximum_objects = 1U;
    GuestObjectGraphLoader constrained_graph_loader(constrained_graph_options);
    assert(!constrained_graph_loader.load(
        "/system/bin/graph-test", dependency_root, address_space, graph_reader).ok());

    assert(!graph_loader.load(
        "/system/bin/graph-test", dependency_root,
        address_space, missing_dependency_reader).ok());

    GuestInitialStackBuilder stack_builder;
    const auto initial_stack = stack_builder.build(
        address_space,
        {"/system/bin/linker64", "--help"},
        {"ANDROID_ROOT=/system", "ANDROID_DATA=/data"},
        {{6U, 4096U}, {9U, static_cast<std::uint64_t>(loaded_elf.value.entry_point)}});
    assert(initial_stack.ok());
    assert((initial_stack.value.stack_pointer & 0xFU) == 0U);
    assert(initial_stack.value.argument_count == 2U);
    assert(initial_stack.value.environment_count == 2U);

    const std::size_t stack_offset = static_cast<std::size_t>(
        initial_stack.value.stack_pointer - initial_stack.value.memory.guest_base());
    std::uint64_t stack_argc = 0U;
    assert(initial_stack.value.memory.read(stack_offset, &stack_argc, sizeof(stack_argc)).ok());
    assert(stack_argc == 2U);

    std::uint64_t first_argument = 0U;
    assert(initial_stack.value.memory.read(
        stack_offset + sizeof(std::uint64_t),
        &first_argument,
        sizeof(first_argument)).ok());
    assert(first_argument != 0U);

    const std::size_t auxiliary_offset = static_cast<std::size_t>(
        initial_stack.value.auxiliary_vector - initial_stack.value.memory.guest_base());
    bool found_random = false;
    bool found_null = false;
    for (std::size_t index = 0U; index < 8U; ++index) {
        std::uint64_t pair[2] = {0U, 0U};
        assert(initial_stack.value.memory.read(
            auxiliary_offset + index * sizeof(pair),
            pair,
            sizeof(pair)).ok());
        if (pair[0] == 25U) {
            found_random = pair[1] == initial_stack.value.random_bytes;
        }
        if (pair[0] == 0U) {
            found_null = pair[1] == 0U;
            break;
        }
    }
    assert(found_random);
    assert(found_null);

    GuestInitialStackBuilder constrained_stack(
        GuestInitialStackOptions{4096U, 1U, 1U, 128U});
    assert(!constrained_stack.build(
        address_space, {"one", "two"}, {}, {}).ok());

    const EngineError arm64_gate = GuestArm64Abi::validate_entry(
        loaded_elf.value.entry_point, loaded_elf.value.image_end);
#if defined(__aarch64__)
    assert(arm64_gate.ok());
#else
    assert(!arm64_gate.ok());
#endif


    const std::string bionic_linker_config =
        "# generated by linkerconfig\n"
        "dir.system = /system/bin/\n"
        "[system]\n"
        "enable.target.sdk.version = true\n"
        "additional.namespaces = vendor\n"
        "additional.namespaces += apex\n"
        "additional.namespaces += framework\n"
        "namespace.default.isolated = true\n"
        "namespace.default.search.paths = /system/\u0024{LIB}\n"
        "namespace.default.permitted.paths = /system/\u0024{LIB}\n"
        "namespace.default.asan.search.paths = /data/asan/system/\u0024{LIB}:/system/\u0024{LIB}\n"
        "namespace.default.asan.permitted.paths = /data/asan/system/\u0024{LIB}\n"
        "namespace.default.hwasan.search.paths = /system/\u0024{LIB}/hwasan:/system/\u0024{LIB}\n"
        "namespace.default.hwasan.permitted.paths = /system/\u0024{LIB}/hwasan\n"
        "namespace.default.links = vendor\n"
        "namespace.default.links += apex\n"
        "namespace.default.links += framework\n"
        "namespace.default.link.vendor.shared_libs = libc.so\n"
        "namespace.default.link.vendor.shared_libs += libm.so:libdl.so\n"
        "namespace.default.link.apex.shared_libs = libart.so\n"
        "namespace.vendor.isolated = true\n"
        "namespace.vendor.search.paths = /vendor/\u0024{LIB}\n"
        "namespace.vendor.permitted.paths = /vendor/\u0024{LIB}\n"
        "namespace.vendor.allowed_libs = libvendor.so:libvendor_ext.so\n"
        "namespace.vendor.visible = true\n"
        "namespace.default.link.framework.allow_all_shared_libs = true\n"
        "namespace.apex.search.paths = /apex/com.android.runtime/lib64\n";
    GuestLinkerConfigParser linker_config_parser;
    GuestLinkerConfigOptions asan_linker_options;
    asan_linker_options.sanitizer_mode = GuestLinkerSanitizerMode::Address;
    GuestLinkerConfigParser asan_linker_config_parser(asan_linker_options);
    const auto parsed_asan_linker_config = asan_linker_config_parser.parse_for_executable(
        bionic_linker_config, "/system/bin/app_process64");
    assert(parsed_asan_linker_config.ok());
    assert(parsed_asan_linker_config.value.namespaces[0].search_paths.size() == 2U);
    assert(parsed_asan_linker_config.value.namespaces[0].search_paths[0] ==
        "/data/asan/system/lib64");
    assert(parsed_asan_linker_config.value.namespaces[0].search_paths[1] ==
        "/system/lib64");
    assert(parsed_asan_linker_config.value.namespaces[0].permitted_paths.size() == 1U);
    assert(parsed_asan_linker_config.value.namespaces[0].permitted_paths[0] ==
        "/data/asan/system/lib64");
    assert(parsed_asan_linker_config.value.namespaces[1].search_paths.empty());
    assert(parsed_asan_linker_config.value.namespaces[1].permitted_paths.empty());

    GuestLinkerConfigOptions hwasan_linker_options;
    hwasan_linker_options.sanitizer_mode = GuestLinkerSanitizerMode::HardwareAddress;
    GuestLinkerConfigParser hwasan_linker_config_parser(hwasan_linker_options);
    const auto parsed_hwasan_linker_config = hwasan_linker_config_parser.parse_for_executable(
        bionic_linker_config, "/system/bin/app_process64");
    assert(parsed_hwasan_linker_config.ok());
    assert(parsed_hwasan_linker_config.value.namespaces[0].search_paths.size() == 2U);
    assert(parsed_hwasan_linker_config.value.namespaces[0].search_paths[0] ==
        "/system/lib64/hwasan");
    assert(parsed_hwasan_linker_config.value.namespaces[0].search_paths[1] == "/system/lib64");
    assert(parsed_hwasan_linker_config.value.namespaces[0].permitted_paths.size() == 1U);
    assert(parsed_hwasan_linker_config.value.namespaces[0].permitted_paths[0] ==
        "/system/lib64/hwasan");

    const auto parsed_linker_config = linker_config_parser.parse_for_executable(
        bionic_linker_config, "/system/bin/app_process64");
    assert(parsed_linker_config.ok());
    assert(parsed_linker_config.value.section_name == "system");
    assert(parsed_linker_config.value.default_namespace == "default");
    assert(parsed_linker_config.value.enable_target_sdk_version);
    assert(parsed_linker_config.value.namespaces.size() == 4U);
    assert(parsed_linker_config.value.namespaces[0].isolated);
    assert(parsed_linker_config.value.namespaces[0].search_paths[0] == "/system/lib64");
    assert(parsed_linker_config.value.namespaces[0].linked_namespaces.size() == 3U);
    assert(parsed_linker_config.value.namespaces[0].linked_namespace_libraries.at("vendor").size() == 3U);
    assert(parsed_linker_config.value.namespaces[1].visible);
    assert(parsed_linker_config.value.namespaces[0].linked_namespaces_allow_all_shared_libraries.size() == 1U);
    assert(parsed_linker_config.value.namespaces[0].linked_namespaces_allow_all_shared_libraries[0] == "framework");
    assert(parsed_linker_config.value.namespaces[1].search_paths[0] == "/vendor/lib64");
    assert(parsed_linker_config.value.namespaces[1].has_allowed_libraries);
    assert(parsed_linker_config.value.namespaces[1].allowed_libraries.size() == 2U);
    const auto legacy_whitelist_config = linker_config_parser.parse_section(
        "[system]\nnamespace.default.whitelisted = libc.so:libm.so\n", "system");
    assert(legacy_whitelist_config.ok());
    assert(legacy_whitelist_config.value.namespaces[0].has_allowed_libraries);
    assert(legacy_whitelist_config.value.namespaces[0].allowed_libraries.size() == 2U);
    const auto conflicting_library_policy = linker_config_parser.parse_section(
        "[system]\nnamespace.default.allowed_libs = libc.so\n"
        "namespace.default.whitelisted = libm.so\n", "system");
    assert(!conflicting_library_policy.ok());
    const auto malformed_target_sdk_config = linker_config_parser.parse_section(
        "[system]\nenable.target.sdk.version = yes\n", "system");
    assert(!malformed_target_sdk_config.ok());
    const auto malformed_visible_config = linker_config_parser.parse_section(
        "[system]\nnamespace.default.visible = yes\n", "system");
    assert(!malformed_visible_config.ok());
    const auto conflicting_link_policy = linker_config_parser.parse_section(
        "[system]\nadditional.namespaces = vendor\n"
        "namespace.default.links = vendor\n"
        "namespace.default.link.vendor.shared_libs = libc.so\n"
        "namespace.default.link.vendor.allow_all_shared_libs = true\n", "system");
    assert(!conflicting_link_policy.ok());
    const auto missing_link_policy = linker_config_parser.parse_section(
        "[system]\nadditional.namespaces = vendor\n"
        "namespace.default.links = vendor\n", "system");
    assert(!missing_link_policy.ok());
    auto graph_options = make_guest_object_graph_options(parsed_linker_config.value);
    assert(graph_options.ok());
    assert(graph_options.value.default_namespace == "default");
    assert(graph_options.value.namespaces.size() == 4U);
    assert(graph_options.value.maximum_objects == 256U);
    const auto missing_linker_section = linker_config_parser.parse_section(
        bionic_linker_config, "missing");
    assert(!missing_linker_section.ok());
    const auto malformed_linker_config = linker_config_parser.parse_section(
        "[system]\nnamespace.default.isolated = maybe\n", "system");
    assert(!malformed_linker_config.ok());
    const auto unmapped_linker_executable = linker_config_parser.parse_for_executable(
        bionic_linker_config, "/vendor/bin/vendor_process");
    assert(!unmapped_linker_executable.ok());
    const std::vector<std::uint8_t> linker_config_bytes(
        bionic_linker_config.begin(), bionic_linker_config.end());
    MapGuestFileReader linker_config_reader({
        {"/linkerconfig/ld.config.txt", linker_config_bytes},
        {"/system/bin/.version", std::vector<std::uint8_t>{'3', '5', '\n'}}
    });
    const auto loaded_linker_config = load_guest_linker_config(
        linker_config_reader, "/system/bin/app_process64", linker_config_parser);
    assert(loaded_linker_config.ok());
    assert(loaded_linker_config.value.enable_target_sdk_version);
    assert(loaded_linker_config.value.target_sdk_version == 35U);
    const auto loaded_graph_options = load_guest_object_graph_options(
        linker_config_reader, "/system/bin/app_process64", linker_config_parser);
    assert(loaded_graph_options.ok());
    assert(loaded_graph_options.value.default_namespace == "default");
    assert(loaded_graph_options.value.namespaces.size() == 4U);
    const auto missing_guest_linker_config = load_guest_linker_config(
        missing_dependency_reader, "/system/bin/app_process64", linker_config_parser);
    assert(!missing_guest_linker_config.ok());
    const std::string sdk_linker_config =
        "dir.sdk = /system/bin\n"
        "[sdk]\n"
        "enable.target.sdk.version = true\n"
        "namespace.default.search.paths = /system/${SDK_VER}/lib64\n"
        "namespace.default.permitted.paths = /system/${SDK_VER}/lib64\n";
    const std::vector<std::uint8_t> sdk_linker_config_bytes(
        sdk_linker_config.begin(), sdk_linker_config.end());
    MapGuestFileReader sdk_version_reader({
        {"/linkerconfig/ld.config.txt", sdk_linker_config_bytes},
        {"/system/bin/.version", std::vector<std::uint8_t>{'3', '3', '\n'}}
    });
    const auto sdk_version_config = load_guest_linker_config(
        sdk_version_reader, "/system/bin/app", linker_config_parser);
    assert(sdk_version_config.ok());
    assert(sdk_version_config.value.target_sdk_version == 33U);
    assert(sdk_version_config.value.namespaces[0].search_paths[0] ==
        "/system/33/lib64");

    MapGuestFileReader signed_sdk_version_reader({
        {"/linkerconfig/ld.config.txt", sdk_linker_config_bytes},
        {"/system/bin/.version", std::vector<std::uint8_t>{'+', '3', '4', '\n'}}
    });
    const auto signed_sdk_version = load_guest_linker_config(
        signed_sdk_version_reader, "/system/bin/app", linker_config_parser);
    assert(signed_sdk_version.ok());
    assert(signed_sdk_version.value.target_sdk_version == 34U);
    assert(signed_sdk_version.value.namespaces[0].search_paths[0] ==
        "/system/34/lib64");

    const std::string sdk_opt_out_linker_config =
        "dir.sdk = /system/bin\n"
        "[sdk]\n"
        "namespace.default.search.paths = /system/lib64\n"
        "namespace.default.permitted.paths = /system/lib64\n";
    const std::vector<std::uint8_t> sdk_opt_out_config_bytes(
        sdk_opt_out_linker_config.begin(), sdk_opt_out_linker_config.end());
    MapGuestFileReader sdk_opt_out_reader({
        {"/linkerconfig/ld.config.txt", sdk_opt_out_config_bytes}
    });
    const auto sdk_opt_out = load_guest_linker_config(
        sdk_opt_out_reader, "/system/bin/app", linker_config_parser);
    assert(sdk_opt_out.ok());
    assert(!sdk_opt_out.value.enable_target_sdk_version);
    assert(sdk_opt_out.value.target_sdk_version == 0U);

    MapGuestFileReader sdk_version_fallback_reader({
        {"/linkerconfig/ld.config.txt", sdk_linker_config_bytes}
    });
    const auto sdk_version_fallback = load_guest_linker_config(
        sdk_version_fallback_reader, "/system/bin/app", linker_config_parser,
        1024U * 1024U, "/linkerconfig/ld.config.txt", 35U);
    assert(sdk_version_fallback.ok());
    assert(sdk_version_fallback.value.target_sdk_version == 35U);
    assert(sdk_version_fallback.value.namespaces[0].search_paths[0] ==
        "/system/35/lib64");
    const auto missing_sdk_fallback = load_guest_linker_config(
        sdk_version_fallback_reader, "/system/bin/app", linker_config_parser);
    assert(!missing_sdk_fallback.ok());

    MapGuestFileReader malformed_sdk_version_reader({
        {"/linkerconfig/ld.config.txt", sdk_linker_config_bytes},
        {"/system/bin/.version", std::vector<std::uint8_t>{'3', '3', 'x'}}
    });
    assert(!load_guest_linker_config(
        malformed_sdk_version_reader, "/system/bin/app", linker_config_parser).ok());
    MapGuestFileReader empty_sdk_version_reader({
        {"/linkerconfig/ld.config.txt", sdk_linker_config_bytes},
        {"/system/bin/.version", std::vector<std::uint8_t>{}}
    });
    assert(!load_guest_linker_config(
        empty_sdk_version_reader, "/system/bin/app", linker_config_parser).ok());
    MapGuestFileReader oversized_sdk_version_reader({
        {"/linkerconfig/ld.config.txt", sdk_linker_config_bytes},
        {"/system/bin/.version", std::vector<std::uint8_t>(65U, '1')}
    });
    const auto oversized_sdk_version = load_guest_linker_config(
        oversized_sdk_version_reader, "/system/bin/app", linker_config_parser);
    assert(!oversized_sdk_version.ok());
    assert(oversized_sdk_version.error.code == EngineErrorCode::ResourceExhausted);

    GuestLinkerConfigOptions vndk_linker_options;
    vndk_linker_options.vndk_version = "30";
    GuestLinkerConfigParser vndk_linker_parser(vndk_linker_options);
    const std::string vndk_linker_config =
        "[system]\n"
        "namespace.default.search.paths = /system/${LIB}/vndk${VNDK_VER}:/apex/com.android.vndk.${VNDK_APEX_VER}/lib64\n"
        "namespace.default.permitted.paths = /system/${LIB}/vndk${VNDK_VER}\n";
    const auto parsed_vndk_config = vndk_linker_parser.parse_section(
        vndk_linker_config, "system");
    assert(parsed_vndk_config.ok());
    assert(parsed_vndk_config.value.namespaces[0].search_paths.size() == 2U);
    assert(parsed_vndk_config.value.namespaces[0].search_paths[0] ==
        "/system/lib64/vndk-30");
    assert(parsed_vndk_config.value.namespaces[0].search_paths[1] ==
        "/apex/com.android.vndk.v30/lib64");
    assert(parsed_vndk_config.value.namespaces[0].permitted_paths[0] ==
        "/system/lib64/vndk-30");

    GuestLinkerConfigOptions current_vndk_options;
    current_vndk_options.vndk_version = "current";
    GuestLinkerConfigParser current_vndk_parser(current_vndk_options);
    const auto current_vndk_config = current_vndk_parser.parse_section(
        vndk_linker_config, "system");
    assert(current_vndk_config.ok());
    assert(current_vndk_config.value.namespaces[0].search_paths[0] ==
        "/system/lib64/vndk");
    assert(current_vndk_config.value.namespaces[0].search_paths[1] ==
        "/apex/com.android.vndk./lib64");

    const std::string guest_property_linker_config =
        "dir.system = /system/bin\n"
        "[system]\n"
        "namespace.default.search.paths = /system/${LIB}/vndk${VNDK_VER}:/apex/com.android.vndk.${VNDK_APEX_VER}/lib64\n"
        "namespace.default.permitted.paths = /system/${LIB}/vndk${VNDK_VER}\n";
    const std::vector<std::uint8_t> guest_property_linker_config_bytes(
        guest_property_linker_config.begin(), guest_property_linker_config.end());
    MapGuestFileReader guest_property_linker_reader({
        {"/linkerconfig/ld.config.txt", guest_property_linker_config_bytes}
    });
    MapGuestPropertyReader guest_vndk_property_reader({{"ro.vndk.version", "30"}});
    const auto guest_property_linker_result = load_guest_linker_config(
        guest_property_linker_reader, guest_vndk_property_reader,
        "/system/bin/app_process64", linker_config_parser);
    assert(guest_property_linker_result.ok());
    assert(guest_property_linker_result.value.namespaces[0].search_paths[0] ==
        "/system/lib64/vndk-30");
    assert(guest_property_linker_result.value.namespaces[0].search_paths[1] ==
        "/apex/com.android.vndk.v30/lib64");
    const auto guest_property_graph_options = load_guest_object_graph_options(
        guest_property_linker_reader, guest_vndk_property_reader,
        "/system/bin/app_process64", linker_config_parser);
    assert(guest_property_graph_options.ok());
    assert(guest_property_graph_options.value.namespaces[0].search_paths[0] ==
        "/system/lib64/vndk-30");

    MapGuestPropertyReader missing_guest_vndk_property_reader({});
    const auto missing_guest_vndk = load_guest_linker_config(
        guest_property_linker_reader, missing_guest_vndk_property_reader,
        "/system/bin/app_process64", linker_config_parser);
    assert(missing_guest_vndk.ok());
    assert(missing_guest_vndk.value.namespaces[0].search_paths[0] ==
        "/system/lib64/vndk");
    assert(missing_guest_vndk.value.namespaces[0].search_paths[1] ==
        "/apex/com.android.vndk./lib64");

    MapGuestPropertyReader invalid_guest_vndk_property_reader(
        {{"ro.vndk.version", "../30"}});
    const auto invalid_guest_vndk = load_guest_linker_config(
        guest_property_linker_reader, invalid_guest_vndk_property_reader,
        "/system/bin/app_process64", linker_config_parser);
    assert(!invalid_guest_vndk.ok());
    assert(invalid_guest_vndk.error.code == EngineErrorCode::InvalidArgument);

    MapGuestPropertyReader failed_guest_property_reader(
        {}, EngineErrorCode::InternalError);
    const auto failed_guest_vndk_read = load_guest_linker_config(
        guest_property_linker_reader, failed_guest_property_reader,
        "/system/bin/app_process64", linker_config_parser);
    assert(!failed_guest_vndk_read.ok());
    assert(failed_guest_vndk_read.error.code == EngineErrorCode::InternalError);

    MapGuestPropertyReader denied_guest_property_reader(
        {}, EngineErrorCode::PermissionDenied);
    const auto denied_guest_vndk_read = load_guest_linker_config(
        guest_property_linker_reader, denied_guest_property_reader,
        "/system/bin/app_process64", linker_config_parser);
    assert(!denied_guest_vndk_read.ok());
    assert(denied_guest_vndk_read.error.code == EngineErrorCode::PermissionDenied);

    MapGuestPropertyReader unavailable_guest_property_reader(
        {}, EngineErrorCode::ServiceUnavailable);
    const auto unavailable_guest_vndk_read = load_guest_linker_config(
        guest_property_linker_reader, unavailable_guest_property_reader,
        "/system/bin/app_process64", linker_config_parser);
    assert(!unavailable_guest_vndk_read.ok());
    assert(unavailable_guest_vndk_read.error.code == EngineErrorCode::ServiceUnavailable);

    MapGuestPropertyReader transport_guest_property_reader(
        {}, EngineErrorCode::TransportFailed);
    const auto transport_guest_vndk_read = load_guest_linker_config(
        guest_property_linker_reader, transport_guest_property_reader,
        "/system/bin/app_process64", linker_config_parser);
    assert(!transport_guest_vndk_read.ok());
    assert(transport_guest_vndk_read.error.code == EngineErrorCode::TransportFailed);

    MapGuestPropertyReader oversized_guest_vndk_property_reader(
        {{"ro.vndk.version", "12345678901234567"}});
    const auto oversized_guest_vndk = load_guest_linker_config(
        guest_property_linker_reader, oversized_guest_vndk_property_reader,
        "/system/bin/app_process64", linker_config_parser);
    assert(!oversized_guest_vndk.ok());
    assert(oversized_guest_vndk.error.code == EngineErrorCode::ResourceExhausted);

    GuestLinkerConfigOptions invalid_vndk_options;
    invalid_vndk_options.vndk_version = "../30";
    GuestLinkerConfigParser invalid_vndk_parser(invalid_vndk_options);
    assert(!invalid_vndk_parser.parse_section(vndk_linker_config, "system").ok());

    const auto oversized_guest_linker_config = load_guest_linker_config(
        linker_config_reader, "/system/bin/app_process64", linker_config_parser, 8U);
    assert(!oversized_guest_linker_config.ok());
    const auto invalid_guest_config_path = load_guest_linker_config(
        linker_config_reader, "/system/bin/app_process64", linker_config_parser,
        1024U * 1024U, "/linkerconfig/../outside.txt");
    assert(!invalid_guest_config_path.ok());


    return 0;
}
