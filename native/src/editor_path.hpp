#pragma once
#include <SDL3/SDL_filesystem.h>
#include <filesystem>
#include <memory>
#include <string_view>

namespace shipyard {
inline std::filesystem::path editorPath(const char* folder) {
    std::unique_ptr<char,decltype(&SDL_free)> base(SDL_GetPrefPath("CayoPerdido","SeaTrial"),SDL_free);
    if (!base) return {};
    std::string_view path(base.get());
    return std::filesystem::path(std::u8string(path.begin(),path.end()))/folder;
}
} // namespace shipyard
