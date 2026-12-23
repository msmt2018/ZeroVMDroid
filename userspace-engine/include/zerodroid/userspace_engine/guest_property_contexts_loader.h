#pragma once

#include "zerodroid/userspace_engine/guest_file_reader.h"
#include "zerodroid/userspace_engine/guest_property_contexts.h"

#include <cstddef>

namespace zerodroid::userspace {

struct GuestPropertyContextsLoaderOptions final {
    GuestPropertyContextParserOptions parser_options{};
    std::size_t maximum_partition_file_bytes{1024U * 1024U};
};

// Loads property_contexts from the Guest filesystem namespace. The platform
// file is required; APEX and other partition files are optional when absent.
// Every read is bounded and all non-FileNotFound errors are propagated.
class GuestPropertyContextsLoader final {
public:
    [[nodiscard]] static EngineResult<GuestPropertyContexts> load(
        const GuestFileReader& reader,
        GuestPropertyContextsLoaderOptions options = {});
};

}  // namespace zerodroid::userspace
