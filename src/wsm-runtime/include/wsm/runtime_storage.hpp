#pragma once
#include <cstdint>
#include <filesystem>
#include <string>

namespace wsm::runtime {
// Free space the selected drive must have (the "about 59.7 GB" in the error message).
inline constexpr std::uintmax_t kRuntimeStorageMinFreeBytes = 59700000000ull;
// Select storage before any VM or download exists. Existing data is never moved or deleted.
// min_free_bytes exists so tests do not depend on the build drive's real free space.
bool select_runtime_storage(const std::filesystem::path& root,
                            const std::filesystem::path& destination, std::string& error,
                            std::uintmax_t min_free_bytes = kRuntimeStorageMinFreeBytes);
std::filesystem::path runtime_storage_path(const std::filesystem::path& root);
// p, or its nearest parent that exists (free space of a folder not made yet, L-118).
std::filesystem::path existing_ancestor(std::filesystem::path p);
// Makes the existing empty folder link a junction (mount point) to target.
bool make_junction(const std::filesystem::path& link, const std::filesystem::path& target);
}
