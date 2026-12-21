#pragma once

#include "zerodroid/userspace_engine/engine_types.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace zerodroid::userspace {

class GuestFileReader {
public:
    virtual ~GuestFileReader() = default;

    [[nodiscard]] virtual EngineResult<std::vector<std::uint8_t>> read_file(
        const std::string& absolute_guest_path,
        std::size_t maximum_bytes) const = 0;
};

}  // namespace zerodroid::userspace
