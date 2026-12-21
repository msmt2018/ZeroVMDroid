#include "zerodroid/userspace_engine/guest_arm64_abi.h"
#include "zerodroid/userspace_engine/guest_elf_loader.h"
#include "zerodroid/userspace_engine/guest_fd_table.h"
#include "zerodroid/userspace_engine/guest_memory.h"
#include "zerodroid/userspace_engine/runtime_instance.h"
#include "zerodroid/userspace_engine/syscall_dispatcher.h"

#include <cassert>
#include <cstdint>
#include <cstring>
#include <elf.h>
#include <unistd.h>
#include <vector>

using namespace zerodroid::userspace;

namespace {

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

    const EngineError arm64_gate = GuestArm64Abi::validate_entry(
        loaded_elf.value.entry_point, loaded_elf.value.image_end);
#if defined(__aarch64__)
    assert(arm64_gate.ok());
#else
    assert(!arm64_gate.ok());
#endif

    return 0;
}
