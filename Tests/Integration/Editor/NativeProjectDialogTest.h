#pragma once
#include "../../../UICreator/Utils/NativeFileDialog.h"
#include <deque>
#include <stdexcept>
#include <utility>

namespace NativeProjectDialogTest {
// Every project picker in a headless editor test must have an explicit result.
// Unexpected requests fail through the UI error route and never reach the OS.
class Picker {
    NativeFileDialog::ShowOverride previous;
    std::deque<NativeFileDialog::Result> results;
    size_t unexpected = 0;
public:
    std::vector<NativeFileDialog::Options> calls;
    Picker() {
        previous = NativeFileDialog::SetShowOverrideForTesting([this](const NativeFileDialog::Options& options) {
            calls.push_back(options);
            if (results.empty()) {
                ++unexpected;
                return NativeFileDialog::Result{NativeFileDialog::Status::Failed, {}, "Unplanned native project picker request"};
            }
            auto result = std::move(results.front()); results.pop_front(); return result;
        });
    }
    ~Picker() { NativeFileDialog::SetShowOverrideForTesting(std::move(previous)); }
    Picker(const Picker&) = delete;
    Picker& operator=(const Picker&) = delete;
    void Select(const std::filesystem::path& path, std::optional<size_t> filter = std::nullopt) {
        results.push_back({NativeFileDialog::Status::Selected, {path}, {}, filter});
    }
    void Cancel() { results.push_back({NativeFileDialog::Status::Cancelled, {}, {}}); }
    void Fail(const std::string& error, NativeFileDialog::Status status = NativeFileDialog::Status::Failed) {
        results.push_back({status, {}, error});
    }
    void Check() const {
        if (unexpected || !results.empty()) throw std::runtime_error("Native project picker requests did not match the queued test results");
    }
};
}
