#pragma once
#include <cstddef>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace NativeFileDialog {
enum class Mode { Open, Save, Folder };
enum class Status { Selected, Cancelled, Unavailable, Failed };
struct Filter {std::string name;std::vector<std::string> patterns;};
struct Options {
    Mode mode=Mode::Open;
    std::string title;
    std::filesystem::path initial;
    std::vector<Filter> filters;
    bool multiple=false;
    void* owner=nullptr; // HWND on Windows; ignored by other backends.
    std::string defaultExtension; // Save mode, without a leading dot.
    std::size_t initialFilter=0; // Zero-based index into filters, when supported.
};
struct Result {
    Status status=Status::Cancelled;
    std::vector<std::filesystem::path> paths;
    std::string error;
    std::optional<std::size_t> selectedFilter; // Unknown on backends without a filter chooser.
};
// Native desktop dialogs. Linux launches the desktop backend with literal argv.
Result Show(const Options&);
// UI-thread-local interception for headless integration tests. Returns the
// previous override so callers can restore it with a scoped test fixture.
using ShowOverride=std::function<Result(const Options&)>;
ShowOverride SetShowOverrideForTesting(ShowOverride);
// Existing desktop dialogs use NUL-separated Windows label/pattern pairs.
Options FromWindows(bool save,bool folder,const wchar_t* title,const wchar_t* filter=nullptr,
                    const std::filesystem::path& initial={},bool multiple=false);
}
