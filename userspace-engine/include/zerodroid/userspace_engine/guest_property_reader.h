#pragma once

#include "zerodroid/userspace_engine/engine_types.h"

#include <cstddef>
#include <string>

namespace zerodroid::userspace {

// Reads properties from one Guest instance's property service.
// Implementations must never consult the Host Android property service.
// A missing property returns FileNotFound; permission, transport and
// initialization failures retain their distinct error codes.
class GuestPropertyReader {
public:
    virtual ~GuestPropertyReader() = default;

    [[nodiscard]] virtual EngineResult<std::string> read_property(
        const std::string& name,
        std::size_t maximum_value_bytes) const = 0;
};

}  // namespace zerodroid::userspace
