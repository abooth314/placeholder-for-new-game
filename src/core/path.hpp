#pragma once
#include <filesystem>
#include <string>
namespace curved {
// SDL and Lua accept UTF-8 narrow paths; path::string() uses the Windows native
// narrow code page and can transliterate characters such as Greek Omega.
inline std::string utf8_path(const std::filesystem::path &path) {
    const auto text = path.u8string();
    return {reinterpret_cast<const char *>(text.data()), text.size()};
}

// The Windows CRT and filesystem calls otherwise fail beyond MAX_PATH even
// when the machine supports long paths. Keep this conversion at I/O boundaries
// so user-facing paths and relative-path comparisons retain their normal form.
inline std::filesystem::path filesystem_io_path(const std::filesystem::path &path) {
#ifdef _WIN32
    if (path.empty())
        return path;
    const auto original = path.native();
    if (original.starts_with(L"\\\\?\\") || original.starts_with(L"\\\\.\\"))
        return path;
    const auto absolute = std::filesystem::absolute(path).lexically_normal().native();
    if (absolute.starts_with(L"\\\\"))
        return std::filesystem::path(L"\\\\?\\UNC\\" + absolute.substr(2));
    return std::filesystem::path(L"\\\\?\\" + absolute);
#else
    return path;
#endif
}
} // namespace curved
