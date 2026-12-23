#pragma once

#include "zerodroid/userspace_engine/engine_types.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace zerodroid::userspace {

// Implementations must resolve paths only inside the Guest VFS root, apply
// Guest symlink semantics without exposing Host paths, and enforce maximum_bytes.
// A missing path must return EngineErrorCode::FileNotFound; all other failures
// (including permission and I/O errors) must retain their distinct error codes.
class GuestFileReader {
public:
    virtual ~GuestFileReader() = default;

    [[nodiscard]] virtual EngineResult<std::vector<std::uint8_t>> read_file(
        const std::string& absolute_guest_path,
        std::size_t maximum_bytes) const = 0;
};

}  // namespace zerodroid::userspace
