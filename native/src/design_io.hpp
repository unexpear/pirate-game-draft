// Files shared by the design library and the desktop import/export dialogs.
#pragma once
#include "paint.hpp"
#include <filesystem>
#include <string>
#include <string_view>

namespace shipyard::design_io {
inline constexpr std::size_t maxBytes=sea::maxPlanSize+32;

// Both readers reject empty or oversized files and preserve bytes on error.
bool read(const std::filesystem::path& path,std::string& bytes,std::size_t limit=maxBytes);
bool readPrefix(const std::filesystem::path& path,std::string& bytes,std::size_t length,
                std::size_t limit=maxBytes);
// A failed directory sync can report failure after a complete file was installed.
bool write(const std::filesystem::path& path,std::string_view bytes,bool replace=false,
           std::size_t limit=maxBytes,bool durable=false);
} // namespace shipyard::design_io
