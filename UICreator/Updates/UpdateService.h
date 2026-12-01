#pragma once
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

namespace UpdateService {
enum class Platform { Windows, Linux, MacOS };
enum class Architecture { X86, X64, Arm64 };
struct Target {
    Platform platform = Platform::Windows;
    Architecture architecture = Architecture::X64;
};
struct Asset {
    std::string name, url, sha256;
    uint64_t size = 0;
};
struct Release {
    std::string tag, version, name, url, notes;
    Target target;
    Asset asset;
    bool hasAsset = false;
    std::string checksumUrl;
};
enum class CheckStatus { UpToDate, Available, NoReleases };
struct CheckResult {
    CheckStatus status = CheckStatus::NoReleases;
    Release release;
    std::string message;
};
Target CurrentTarget();
std::string TargetLabel(Target target);
// Three-part semantic versions or four-part numeric revisions, with optional
// v prefix/build metadata and prerelease ordering. A missing revision is zero.
// Malformed versions throw instead of triggering updates.
bool IsNewerVersion(const std::string& candidate, const std::string& current);
// Pure release validation and exact platform/architecture asset selection.
CheckResult ParseLatest(const std::string& response, const std::string& currentVersion, Target target);
// Synchronous and safe to call on a worker; these functions never touch LVGL.
CheckResult Check(const std::string& currentVersion, Target target, const std::atomic<bool>* cancel = nullptr);
using Progress = std::function<void(uint64_t received, uint64_t total)>;
// Downloads with bounded memory, validates SHA256/size, then publishes the file.
// Existing files are preserved; the returned basename may contain a numeric suffix.
// Cancellation/failure removes only this invocation's temporary download.
std::filesystem::path Download(const Release& release, const std::filesystem::path& directory,
    const std::atomic<bool>* cancel = nullptr,
    Progress progress = {});
}
