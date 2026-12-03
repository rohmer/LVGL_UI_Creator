#include "../../../Runtime/windows/SharedProjectFile.h"
#include "lvgl_pb_display.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>

namespace {
void Check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
void Write(const std::filesystem::path& path, const std::string& text)
{
    std::ofstream output(path, std::ios::binary); output.write(text.data(), static_cast<std::streamsize>(text.size()));
    output.close(); Check(bool(output), "Cannot write the test snapshot");
}
std::string Read(const std::filesystem::path& path)
{
    const auto bytes = lvgl_display_detail::ReadSharedProjectFile(path, 16 * 1024 * 1024);
    return {bytes.begin(), bytes.end()};
}
}
int main(int argc, char** argv)
{
    try {
        Check(argc == 3, "Expected protobuf fixture and owned output directory");
        const auto directory = std::filesystem::u8path(argv[2]); std::filesystem::create_directories(directory);
        const auto snapshot = directory / std::filesystem::u8path(u8"snapshot-\u00e9\u4e2d.pb");
        const auto replacement = directory / "replacement.tmp";
        const std::string oldBytes(4 * 1024 * 1024, 'o'), newBytes(4 * 1024 * 1024, 'n');
        Write(snapshot, oldBytes); Write(replacement, newBytes);
        {
            lvgl_display_detail::SharedProjectFile input(snapshot);
            const auto deleting = CreateFileW(snapshot.c_str(), DELETE,
                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (deleting == INVALID_HANDLE_VALUE)
                throw std::runtime_error("The snapshot reader denied shared delete access (Win32 error " +
                    std::to_string(GetLastError()) + ")");
            CloseHandle(deleting);
        }
        const auto buffered = Read(snapshot);
        if (!MoveFileExW(replacement.c_str(), snapshot.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            const auto error = GetLastError();
            throw std::runtime_error("A buffered snapshot retained an open handle and blocked atomic replacement (Win32 error " +
                std::to_string(error) + ")");
        }
        Check(buffered == oldBytes, "Atomic replacement changed the buffered complete snapshot");
        Check(Read(snapshot) == newBytes, "A new reader did not receive the replaced complete snapshot");
        bool limited = false;
        try { lvgl_display_detail::ReadSharedProjectFile(snapshot, 2); }
        catch (const std::exception&) { limited = true; }
        Check(limited, "The Windows snapshot reader ignored its input bound");

        std::ifstream fixture(std::filesystem::u8path(argv[1]), std::ios::binary);
        const std::string bytes((std::istreambuf_iterator<char>(fixture)), {});
        Check(!bytes.empty(), "Cannot read the protobuf fixture"); fixture.close(); Write(snapshot, bytes);
        char error[512]{};
        auto* window = lvgl_pb_window_create(320, 240, "Snapshot sharing test", error, sizeof error);
        Check(window != nullptr, error);
        const bool loaded = lvgl_pb_window_load_file(window, snapshot.u8string().c_str());
        const std::string loadError = lvgl_pb_window_error(window); lvgl_pb_window_destroy(window);
        Check(loaded, loadError.c_str());
        std::filesystem::remove(snapshot);
        std::cout << "Windows snapshot reads close before parsing, preserve buffered bytes during atomic replacement, honor bounds and load UTF-8 paths\n";
        return 0;
    }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
