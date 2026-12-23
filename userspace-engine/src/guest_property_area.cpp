#include "zerodroid/userspace_engine/guest_property_area.h"

#include <limits>
#include <new>
#include <mutex>
#include <set>
#include <stdexcept>
#include <utility>

namespace zerodroid::userspace {
namespace {

std::size_t property_storage_bytes(
    const std::string& name,
    const std::string& value) noexcept {
    return name.size() + 1U + value.size() + 1U;
}

bool is_property_name_character(const unsigned char character) noexcept {
    return (character >= static_cast<unsigned char>('a') &&
            character <= static_cast<unsigned char>('z')) ||
        (character >= static_cast<unsigned char>('A') &&
         character <= static_cast<unsigned char>('Z')) ||
        (character >= static_cast<unsigned char>('0') &&
         character <= static_cast<unsigned char>('9')) ||
        character == static_cast<unsigned char>('_') ||
        character == static_cast<unsigned char>('.') ||
        character == static_cast<unsigned char>('-');
}

}  // namespace

GuestPropertyArea::GuestPropertyArea(GuestPropertyAreaOptions options)
    : options_(options) {
    if (options_.maximum_properties == 0U ||
        options_.maximum_total_bytes == 0U ||
        options_.maximum_name_bytes == 0U ||
        options_.maximum_value_bytes == 0U) {
        throw std::invalid_argument("Guest property area limits must be non-zero");
    }
}

bool GuestPropertyArea::valid_name(const std::string& name) const noexcept {
    if (name.empty() || name.size() > options_.maximum_name_bytes ||
        name.front() == '.' || name.back() == '.' ||
        name.find("..") != std::string::npos) {
        return false;
    }
    for (const char raw_character : name) {
        if (!is_property_name_character(
                static_cast<unsigned char>(raw_character))) {
            return false;
        }
    }
    return true;
}

bool GuestPropertyArea::valid_value(const std::string& value) const noexcept {
    return value.size() <= options_.maximum_value_bytes &&
        value.find('\0') == std::string::npos;
}

EngineResult<std::string> GuestPropertyArea::read_property(
    const std::string& name,
    const std::size_t maximum_value_bytes) const {
    if (!valid_name(name)) {
        return EngineResult<std::string>::failure(
            EngineErrorCode::InvalidArgument,
            "invalid Guest property name");
    }
    std::shared_lock<std::shared_mutex> lock(mutex_);
    const auto found = properties_.find(name);
    if (found == properties_.end()) {
        return EngineResult<std::string>::failure(
            EngineErrorCode::FileNotFound,
            "Guest property does not exist: " + name);
    }
    if (found->second.size() > maximum_value_bytes) {
        return EngineResult<std::string>::failure(
            EngineErrorCode::ResourceExhausted,
            "Guest property value exceeds caller byte limit");
    }
    return EngineResult<std::string>::success(found->second);
}

EngineResult<std::uint64_t> GuestPropertyArea::set_property(
    std::string name,
    std::string value) {
    std::vector<GuestPropertyUpdate> updates;
    updates.push_back(GuestPropertyUpdate{
        std::move(name), std::move(value)});
    return set_properties(updates);
}

EngineResult<std::uint64_t> GuestPropertyArea::set_properties(
    const std::vector<GuestPropertyUpdate>& updates) {
    if (updates.empty()) {
        return EngineResult<std::uint64_t>::failure(
            EngineErrorCode::InvalidArgument,
            "Guest property update batch must not be empty");
    }

    if (updates.size() > options_.maximum_properties) {
        return EngineResult<std::uint64_t>::failure(
            EngineErrorCode::ResourceExhausted,
            "Guest property update batch exceeds property count limit");
    }

    std::set<std::string> update_names;
    for (const GuestPropertyUpdate& update : updates) {
        if (!valid_name(update.name) || !valid_value(update.value)) {
            return EngineResult<std::uint64_t>::failure(
                EngineErrorCode::InvalidArgument,
                "Guest property update contains an invalid name or value");
        }
        if (!update_names.insert(update.name).second) {
            return EngineResult<std::uint64_t>::failure(
                EngineErrorCode::InvalidArgument,
                "Guest property update batch contains duplicate names");
        }
    }

    std::unique_lock<std::shared_mutex> lock(mutex_);
    if (serial_ == std::numeric_limits<std::uint64_t>::max()) {
        return EngineResult<std::uint64_t>::failure(
            EngineErrorCode::ResourceExhausted,
            "Guest property serial is exhausted");
    }

    try {
        std::map<std::string, std::string> candidate = properties_;
        std::size_t candidate_bytes = used_bytes_;
        for (const GuestPropertyUpdate& update : updates) {
            const auto existing = candidate.find(update.name);
            if (existing != candidate.end()) {
                if (update.name.compare(0U, 3U, "ro.") == 0) {
                    return EngineResult<std::uint64_t>::failure(
                        EngineErrorCode::InvalidState,
                        "read-only Guest property cannot be set more than once: " +
                            update.name);
                }
                candidate_bytes -= property_storage_bytes(
                    existing->first, existing->second);
            } else if (candidate.size() >= options_.maximum_properties) {
                return EngineResult<std::uint64_t>::failure(
                    EngineErrorCode::ResourceExhausted,
                    "Guest property count limit exceeded");
            }

            const std::size_t new_bytes =
                property_storage_bytes(update.name, update.value);
            if (new_bytes > options_.maximum_total_bytes ||
                candidate_bytes > options_.maximum_total_bytes - new_bytes) {
                return EngineResult<std::uint64_t>::failure(
                    EngineErrorCode::ResourceExhausted,
                    "Guest property area byte limit exceeded");
            }
            candidate_bytes += new_bytes;
            candidate.insert_or_assign(update.name, update.value);
        }

        properties_.swap(candidate);
        used_bytes_ = candidate_bytes;
        ++serial_;
        return EngineResult<std::uint64_t>::success(serial_);
    } catch (const std::bad_alloc&) {
        return EngineResult<std::uint64_t>::failure(
            EngineErrorCode::ResourceExhausted,
            "allocation failed while updating Guest property area");
    }
}

GuestPropertySnapshot GuestPropertyArea::snapshot() const {
    std::shared_lock<std::shared_mutex> lock(mutex_);
    GuestPropertySnapshot result;
    result.serial = serial_;
    result.properties.reserve(properties_.size());
    for (const auto& property : properties_) {
        result.properties.push_back(
            GuestPropertyRecord{property.first, property.second});
    }
    return result;
}

std::uint64_t GuestPropertyArea::serial() const {
    std::shared_lock<std::shared_mutex> lock(mutex_);
    return serial_;
}

std::size_t GuestPropertyArea::property_count() const {
    std::shared_lock<std::shared_mutex> lock(mutex_);
    return properties_.size();
}

std::size_t GuestPropertyArea::used_bytes() const {
    std::shared_lock<std::shared_mutex> lock(mutex_);
    return used_bytes_;
}

}  // namespace zerodroid::userspace
