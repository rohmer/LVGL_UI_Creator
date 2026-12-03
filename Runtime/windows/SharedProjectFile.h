#pragma once
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <algorithm>
#include <filesystem>
#include <limits>
#include <stdexcept>
#include <vector>

namespace lvgl_display_detail {
// Permit delete access from other processes, and retain the handle only while
// buffering a complete snapshot. Legacy MoveFileEx replacement still requires
// closed target handles even when they share delete access.
class SharedProjectFile {
    HANDLE handle = INVALID_HANDLE_VALUE;
public:
    explicit SharedProjectFile(const std::filesystem::path& path)
    {
        handle = CreateFileW(path.c_str(), GENERIC_READ,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        if (handle == INVALID_HANDLE_VALUE) throw std::runtime_error("Cannot open project file");
    }
    ~SharedProjectFile() { if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle); }
    SharedProjectFile(const SharedProjectFile&) = delete;
    SharedProjectFile& operator=(const SharedProjectFile&) = delete;

    std::vector<char> Read(size_t limit) const
    {
        LARGE_INTEGER length{};
        if (!GetFileSizeEx(handle, &length)) throw std::runtime_error("Cannot determine project file size");
        if (length.QuadPart <= 0 || static_cast<unsigned long long>(length.QuadPart) > limit)
            throw std::runtime_error("project file must contain 1 byte to 16 MiB");
        std::vector<char> bytes(static_cast<size_t>(length.QuadPart));
        size_t offset = 0;
        while (offset < bytes.size()) {
            const auto count = static_cast<DWORD>((std::min)(bytes.size() - offset,
                static_cast<size_t>((std::numeric_limits<DWORD>::max)())));
            DWORD received = 0;
            if (!ReadFile(handle, bytes.data() + offset, count, &received, nullptr) || !received)
                throw std::runtime_error("Cannot read complete project file");
            offset += received;
        }
        return bytes;
    }
};
inline std::vector<char> ReadSharedProjectFile(const std::filesystem::path& path, size_t limit)
{
    SharedProjectFile input(path);
    return input.Read(limit); // The handle closes before parsing or callbacks.
}
}
#endif
