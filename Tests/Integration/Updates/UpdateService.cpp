#include "../../../UICreator/Updates/UpdateService.h"
#include "../../../UICreator/Imports/FigmaHttp.h"
#include "../../../3rdParty/JSON/json.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

#define CHECK(value) do { if (!(value)) throw std::runtime_error(std::string("Line ") + std::to_string(__LINE__) + ": " #value); } while (0)

namespace {
namespace fs = std::filesystem;
namespace Updates = UpdateService;
using json = nlohmann::json;
constexpr const char* Repository = "https://github.com/rohmer/PanelForge-Studio";
constexpr const char* Latest = "https://api.github.com/repos/rohmer/PanelForge-Studio/releases/latest";
constexpr const char* ABC = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
const Updates::Target Windows32{Updates::Platform::Windows, Updates::Architecture::X86};
const Updates::Target Windows64{Updates::Platform::Windows, Updates::Architecture::X64};
const Updates::Target Linux64{Updates::Platform::Linux, Updates::Architecture::X64};
const Updates::Target LinuxArm{Updates::Platform::Linux, Updates::Architecture::Arm64};
const Updates::Target Mac64{Updates::Platform::MacOS, Updates::Architecture::X64};
const Updates::Target MacArm{Updates::Platform::MacOS, Updates::Architecture::Arm64};

template<class Action> std::string Rejected(Action action) {
    try { action(); }
    catch (const std::exception& error) { return error.what(); }
    throw std::runtime_error("Expected invalid release or transfer to be rejected");
}

std::string Read(const fs::path& path) {
    std::ifstream input(path, std::ios::binary); CHECK(input);
    return {std::istreambuf_iterator<char>(input), {}};
}
void Write(const fs::path& path, const std::string& bytes) {
    std::ofstream output(path, std::ios::binary); CHECK(output);
    output.write(bytes.data(), static_cast<std::streamsize>(bytes.size())); CHECK(output);
}
std::vector<std::string> Entries(const fs::path& path) {
    std::vector<std::string> entries;
    for (const auto& item : fs::directory_iterator(path)) entries.push_back(item.path().filename().u8string());
    std::sort(entries.begin(), entries.end()); return entries;
}
json Asset(const std::string& name, const std::string& tag = "0.9.5", const std::string& sha = ABC, uint64_t size = 3) {
    return {{"name", name}, {"size", size}, {"browser_download_url", std::string(Repository) + "/releases/download/" + tag + "/" + name},
            {"digest", sha.empty() ? json(nullptr) : json("sha256:" + sha)}};
}
std::string WindowsName(const std::string& version = "0.9.5", const std::string& architecture = "x64") {
    return "PanelForge-Studio-" + version + "-windows-" + architecture + "-setup.exe";
}
json Release(const std::string& version = "0.9.5", const std::string& tag = {}) {
    const auto releaseTag = tag.empty() ? version : tag;
    const auto prefix = "PanelForge-Studio-" + version;
    return {{"tag_name", releaseTag}, {"name", "PanelForge Studio " + version},
        {"html_url", std::string(Repository) + "/releases/tag/" + releaseTag},
        {"body", "New advanced widgets.\n\nRelease notes are preserved."}, {"draft", false}, {"prerelease", false},
        {"assets", json::array({
            // Deliberately place incompatible products, sidecars and archives first.
            Asset("AdvancedKeyboard-CorpusTools-" + version + "-windows-x64.zip", releaseTag),
            Asset("LVGLProtobufDisplay-windows.zip", releaseTag),
            Asset(WindowsName(version) + ".sha256", releaseTag),
            Asset(prefix + "-win64.zip", releaseTag),
            Asset(WindowsName(version, "x86"), releaseTag), Asset(WindowsName(version), releaseTag),
            Asset(prefix + "-Linux-x86_64.tar.gz", releaseTag), Asset(prefix + "-Linux-arm64.tar.gz", releaseTag),
            Asset(prefix + "-Linux-x86_64.deb", releaseTag), Asset(prefix + "-Linux-arm64.deb", releaseTag),
            Asset(prefix + "-macOS-x86_64.zip", releaseTag), Asset(prefix + "-macOS-arm64.zip", releaseTag),
            Asset(prefix + "-macOS-x86_64.pkg", releaseTag), Asset(prefix + "-macOS-arm64.pkg", releaseTag),
            Asset(prefix + "-macOS-x86_64.tar.gz", releaseTag), Asset(prefix + "-macOS-arm64.tar.gz", releaseTag)})}};
}
json SingleRelease(const std::string& sha = ABC, uint64_t size = 3) {
    auto release = Release(); release["assets"] = json::array({Asset(WindowsName(), "0.9.5", sha, size)}); return release;
}
Updates::Release Parsed(const json& release) {
    auto result = Updates::ParseLatest(release.dump(), "0.9.4", Windows64);
    CHECK(result.status == Updates::CheckStatus::Available); CHECK(result.release.hasAsset); return result.release;
}

struct FakeServer {
    std::map<std::string, FigmaOnline::HttpResponse> responses;
    std::vector<FigmaOnline::HttpRequest> gets, streams;
    std::string payload = "abc";
    int streamStatus = 200;
    size_t chunkSize = 1;
    size_t throwAfter = static_cast<size_t>(-1);
    std::function<void(size_t)> afterChunk;
    std::function<void(const FigmaOnline::HttpRequest&)> inspectStream;
    FigmaOnline::HttpResponse Get(const FigmaOnline::HttpRequest& request, const std::atomic<bool>* cancel) {
        gets.push_back(request); CHECK(request.token.empty());
        if (cancel && cancel->load()) throw std::runtime_error("Fixture transfer cancelled");
        const auto found = responses.find(request.url); CHECK(found != responses.end()); return found->second;
    }
    FigmaOnline::HttpResponse Stream(const FigmaOnline::HttpRequest& request, const FigmaOnline::BodySink& sink,
                                     const std::atomic<bool>* cancel) {
        streams.push_back(request); CHECK(request.token.empty()); CHECK(request.maxBytes > 0);
        if (inspectStream) inspectStream(request);
        if (cancel && cancel->load()) throw std::runtime_error("Fixture transfer cancelled");
        if (streamStatus != 200) return {streamStatus, {}, {}};
        size_t received = 0;
        while (received < payload.size()) {
            if (received >= throwAfter) throw std::runtime_error("Fixture network disconnected");
            if (cancel && cancel->load()) throw std::runtime_error("Fixture transfer cancelled");
            const auto length = (std::min)(chunkSize, payload.size() - received);
            sink(payload.data() + received, length); received += length;
            if (afterChunk) afterChunk(received);
        }
        return {streamStatus, {}, {}};
    }
};
FakeServer* activeServer = nullptr;
struct ScopedServer {
    explicit ScopedServer(FakeServer& server) { CHECK(!activeServer); activeServer = &server; }
    ~ScopedServer() { activeServer = nullptr; }
};
FigmaOnline::HttpResponse Response(int status, std::string body, std::map<std::string, std::string> headers = {}) {
    return {status, std::move(headers), std::move(body)};
}

void Versions() {
    for (const auto& pair : std::vector<std::pair<std::string, std::string>>{
        {"0.9.5", "0.9.4"}, {"0.10.0", "0.9.99"}, {"1.0.0", "0.99.999"}, {"v1.2.3", "1.2.2"},
        {"0.9.6.1", "0.9.6"}, {"0.9.6.10", "0.9.6.2"}, {"0.9.7", "0.9.6.999"},
        {"v0.9.6.1", "0.9.6.0"}, {"0.9.6.1", "0.9.6.1-rc.9"}, {"0.9.6.1-rc.10", "0.9.6.1-rc.2"},
        {"1.2.3", "1.2.3-rc.9"}, {"1.2.3-rc.10", "1.2.3-rc.2"}, {"1.2.3-beta.2", "1.2.3-beta.1"},
        {"1.2.3-rc.1", "1.2.3-beta.11"}, {"1.2.3-beta", "1.2.3-alpha.99"}, {"1.2.3-alpha.beta", "1.2.3-alpha.1"}}) {
        CHECK(Updates::IsNewerVersion(pair.first, pair.second)); CHECK(!Updates::IsNewerVersion(pair.second, pair.first));
    }
    for (const auto& pair : std::vector<std::pair<std::string, std::string>>{
        {"0.9.4", "0.9.4"}, {"v0.9.4", "0.9.4"}, {"1.2.3+build.99", "1.2.3+other.1"}, {"1.2.3-beta.2", "1.2.3-beta.2"}}) {
        CHECK(!Updates::IsNewerVersion(pair.first, pair.second)); CHECK(!Updates::IsNewerVersion(pair.second, pair.first));
    }
    for(const auto& pair : std::vector<std::pair<std::string, std::string>>{
        {"0.9.6", "0.9.6.0"}, {"0.9.6.1+build.2", "0.9.6.1+other.3"}, {"1.2.3-beta.2", "1.2.3.0-beta.2"}}) {
        CHECK(!Updates::IsNewerVersion(pair.first, pair.second)); CHECK(!Updates::IsNewerVersion(pair.second, pair.first));
    }
    for (const auto* version : {"", "1", "1.2", "1.2.3.4.5", "1.2.3.04", "1.2.3.", "01.2.3", "1.02.3", "1.2.03", "1.2.-3", "1.2.3-",
        "1.2.3+", "1.2.3-alpha..beta", "1.2.3-01", "1.2.3+build..1", "release-1.2.3", "1.2.3\n", "1.2.3/evil"}) {
        CHECK(!Rejected([&] { Updates::IsNewerVersion(version, "0.9.4"); }).empty());
        CHECK(!Rejected([&] { Updates::IsNewerVersion("1.2.3", version); }).empty());
    }
    const auto current = Updates::CurrentTarget(); CHECK(!Updates::TargetLabel(current).empty());
#if defined(_WIN32)
    CHECK(current.platform == Updates::Platform::Windows);
#if defined(_M_ARM64) || defined(__aarch64__)
    CHECK(current.architecture == Updates::Architecture::Arm64);
#elif defined(_WIN64)
    CHECK(current.architecture == Updates::Architecture::X64);
#else
    // A 32-bit Creator running under WOW64 must still download x86.
    CHECK(current.architecture == Updates::Architecture::X86);
#endif
#elif defined(__APPLE__)
    CHECK(current.platform == Updates::Platform::MacOS);
#elif defined(__linux__)
    CHECK(current.platform == Updates::Platform::Linux);
#endif
    std::cout << "Numeric semantic-version ordering, build metadata, prereleases and malformed tags passed\n";
}

void Releases() {
    const auto source = Release();
    const std::vector<std::pair<Updates::Target, std::string>> selected{
        {Windows32, WindowsName("0.9.5", "x86")}, {Windows64, WindowsName()},
        {Linux64, "PanelForge-Studio-0.9.5-Linux-x86_64.deb"}, {LinuxArm, "PanelForge-Studio-0.9.5-Linux-arm64.deb"},
        {Mac64, "PanelForge-Studio-0.9.5-macOS-x86_64.pkg"}, {MacArm, "PanelForge-Studio-0.9.5-macOS-arm64.pkg"}};
    for (const auto& item : selected) {
        const auto result = Updates::ParseLatest(source.dump(), "0.9.4", item.first);
        CHECK(result.status == Updates::CheckStatus::Available); CHECK(result.release.hasAsset);
        CHECK(result.release.asset.name == item.second); CHECK(result.release.asset.size == 3); CHECK(result.release.asset.sha256 == ABC);
        CHECK(result.release.url == std::string(Repository) + "/releases/tag/0.9.5");
        CHECK(result.release.notes == source.at("body").get<std::string>()); CHECK(!Updates::TargetLabel(item.first).empty());
    }
    CHECK(Updates::ParseLatest(source.dump(), "0.9.5", Windows64).status == Updates::CheckStatus::UpToDate);
    for (const auto& item : std::vector<std::pair<Updates::Target, std::string>>{
        {Linux64, "PanelForge-Studio-0.9.5-Linux-x86_64.tar.gz"},
        {LinuxArm, "PanelForge-Studio-0.9.5-Linux-arm64.tar.gz"},
        {Mac64, "PanelForge-Studio-0.9.5-macOS-x86_64.zip"},
        {MacArm, "PanelForge-Studio-0.9.5-macOS-arm64.zip"}}) {
        auto legacy = source; legacy["assets"] = json::array({Asset(item.second)});
        const auto fallback = Updates::ParseLatest(legacy.dump(), "0.9.4", item.first);
        CHECK(fallback.release.hasAsset && fallback.release.asset.name == item.second);
    }
    CHECK(Updates::ParseLatest(source.dump(), "0.10.0", Windows64).status == Updates::CheckStatus::UpToDate);
    auto prefixed = Release("0.9.5", "v0.9.5");
    CHECK(Parsed(prefixed).tag == "v0.9.5"); CHECK(Parsed(prefixed).version == "0.9.5");
    auto revision = Release("0.9.6.1");
    const auto revisionUpdate = Updates::ParseLatest(revision.dump(), "0.9.6", Windows64);
    CHECK(revisionUpdate.status == Updates::CheckStatus::Available && revisionUpdate.release.hasAsset);
    CHECK(revisionUpdate.release.asset.name == WindowsName("0.9.6.1"));
    CHECK(Updates::ParseLatest(revision.dump(), "0.9.6.1", Windows64).status == Updates::CheckStatus::UpToDate);
    // Historical packages retain their original filenames after the repository
    // rename. Prefer installers even when a current-brand archive appears first.
    for (const auto& item:selected) {
        auto legacy=source;
        auto oldName=item.second;
        oldName.replace(0,std::string("PanelForge-Studio-").size(),"LVGL-UI-Creator-");
        legacy["assets"]=json::array({Asset(oldName)});
        auto result=Updates::ParseLatest(legacy.dump(),"0.9.4",item.first);
        CHECK(result.release.hasAsset&&result.release.asset.name==oldName);
        const std::string oldRepo="https://github.com/rohmer/LVGL_UI_Creator";
        legacy["html_url"]=oldRepo+"/releases/tag/0.9.5";
        legacy["assets"][0]["browser_download_url"]=oldRepo+"/releases/download/0.9.5/"+oldName;
        result=Updates::ParseLatest(legacy.dump(),"0.9.4",item.first);
        CHECK(result.release.hasAsset&&result.release.asset.name==oldName);
    }
    auto mixed=source;
    mixed["assets"]=json::array({Asset("PanelForge-Studio-0.9.5-macOS-arm64.zip"),
                                Asset("LVGL-UI-Creator-0.9.5-macOS-arm64.pkg")});
    CHECK(Updates::ParseLatest(mixed.dump(),"0.9.4",MacArm).release.asset.name=="LVGL-UI-Creator-0.9.5-macOS-arm64.pkg");
    auto missing = source; missing["assets"] = json::array({Asset(WindowsName("0.9.5", "x86"))});
    const auto unavailable = Updates::ParseLatest(missing.dump(), "0.9.4", Windows64);
    CHECK(unavailable.status == Updates::CheckStatus::Available); CHECK(!unavailable.release.hasAsset);
    auto oldAsset = source; oldAsset["assets"] = json::array({Asset(WindowsName("0.9.4"))});
    CHECK(!Updates::ParseLatest(oldAsset.dump(), "0.9.4", Windows64).release.hasAsset);
    for (const auto* flag : {"draft", "prerelease"}) {
        auto hidden = source; hidden[flag] = true;
        CHECK(Updates::ParseLatest(hidden.dump(), "0.9.4", Windows64).status != Updates::CheckStatus::Available);
    }
    auto preview = Release("0.9.5-rc.1");
    CHECK(Updates::ParseLatest(preview.dump(), "0.9.4", Windows64).status != Updates::CheckStatus::Available);
    std::cout << "Exact OS/build-architecture asset selection, release filtering, notes and unavailable assets passed\n";
}

void MalformedReleases() {
    for (const auto* data : {"", "{", "null", "[]", "{}", "{\"tag_name\":12}"})
        CHECK(!Rejected([&] { Updates::ParseLatest(data, "0.9.4", Windows64); }).empty());
    for (const auto* field : {"tag_name", "assets"}) {
        auto source = SingleRelease(); source[field] = json::object();
        CHECK(!Rejected([&] { Updates::ParseLatest(source.dump(), "0.9.4", Windows64); }).empty());
    }
    for (const auto* bad : {"http://github.com/rohmer/PanelForge-Studio/releases/download/0.9.5/file.exe",
        "https://github.com.evil.example/rohmer/PanelForge-Studio/releases/download/0.9.5/file.exe",
        "https://github.com@evil.example/rohmer/PanelForge-Studio/releases/download/0.9.5/file.exe",
        "https://github.com/another/repo/releases/download/0.9.5/file.exe",
        "https://github.com/rohmer/PanelForge-Studio/releases/download/0.9.4/file.exe",
        "file:///tmp/installer.exe", "https://github.com/rohmer/PanelForge-Studio/releases/download/0.9.5/../file.exe"}) {
        auto source = SingleRelease(); source["assets"][0]["browser_download_url"] = bad;
        CHECK(!Rejected([&] { Parsed(source); }).empty());
    }
    for (const auto* hash : {"sha256:abc", "md5:ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
                            "sha256:zz7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"}) {
        auto source = SingleRelease(); source["assets"][0]["digest"] = hash;
        CHECK(!Rejected([&] { Parsed(source); }).empty());
    }
    for (const auto& size : std::vector<json>{json(-1), json(0), json(3.5), json("3"), json(uint64_t(3) * 1024 * 1024 * 1024),
                                             json((std::numeric_limits<uint64_t>::max)())}) {
        auto source = SingleRelease(); source["assets"][0]["size"] = size;
        CHECK(!Rejected([&] { Parsed(source); }).empty());
    }
    std::cout << "Malformed metadata, incompatible URLs, invalid digests and oversized assets rejected\n";
}

void CheckWorkflow() {
    FakeServer server; ScopedServer scoped(server);
    server.responses[Latest] = Response(200, Release().dump());
    const auto result = Updates::Check("0.9.4", Windows32);
    CHECK(result.status == Updates::CheckStatus::Available); CHECK(result.release.asset.name == WindowsName("0.9.5", "x86"));
    CHECK(server.gets.size() == 1); CHECK(server.gets[0].url == Latest); CHECK(server.gets[0].maxBytes <= 8u * 1024u * 1024u);
    server.responses[Latest] = Response(404, "{\"message\":\"Not Found\"}");
    CHECK(Updates::Check("0.9.4", Windows64).status == Updates::CheckStatus::NoReleases);
    for (int status : {403, 429, 500, 503}) {
        server.responses[Latest] = Response(status, "RAW_RESPONSE_SECRET", {{"x-ratelimit-remaining", "0"}, {"retry-after", "60"}});
        const auto message = Rejected([&] { Updates::Check("0.9.4", Windows64); });
        CHECK(!message.empty()); CHECK(message.find("RAW_RESPONSE_SECRET") == std::string::npos);
    }
    server.responses[Latest] = Response(200, "malformed");
    CHECK(!Rejected([&] { Updates::Check("0.9.4", Windows64); }).empty());
    std::atomic<bool> cancelled{true}; const auto before = server.gets.size();
    CHECK(!Rejected([&] { Updates::Check("0.9.4", Windows64, &cancelled); }).empty()); CHECK(server.gets.size() == before);
    std::cout << "GitHub latest request, no-release response, rate limits, server failures and pre-cancellation passed\n";
}

void Downloads(const fs::path& root) {
    fs::create_directories(root);
    const auto release = Parsed(SingleRelease());
    {
        // Installer-only patch releases have no uploaded checksum sidecars.
        // GitHub's digest is sufficient and must not cause another HTTP GET.
        auto metadata = Release("0.9.6.1");
        metadata["assets"] = json::array({Asset(WindowsName("0.9.6.1"), "0.9.6.1", ABC, 3)});
        const auto result = Updates::ParseLatest(metadata.dump(), "0.9.6", Windows64);
        CHECK(result.status == Updates::CheckStatus::Available && result.release.hasAsset);
        CHECK(result.release.asset.sha256 == ABC && result.release.checksumUrl.empty());
        const auto directory = root / "revision-digest-only"; fs::create_directories(directory);
        FakeServer server; ScopedServer scoped(server);
        const auto saved = Updates::Download(result.release, directory);
        CHECK(saved.filename().u8string() == WindowsName("0.9.6.1") && Read(saved) == "abc");
        CHECK(server.gets.empty() && server.streams.size() == 1);
    }
    {
        const auto directory = root / "success"; fs::create_directories(directory);
        FakeServer server; ScopedServer scoped(server);
        server.inspectStream = [&](const FigmaOnline::HttpRequest& request) {
            CHECK(request.url == release.asset.url); CHECK(request.allowRedirect);
            CHECK(request.allowRedirect("https://release-assets.githubusercontent.com/github-production-release-asset/file?token=signed"));
            CHECK(!request.allowRedirect("http://release-assets.githubusercontent.com/file"));
            CHECK(!request.allowRedirect("https://release-assets.githubusercontent.com.evil.example/file"));
            CHECK(!request.allowRedirect("https://evil.example/file"));
            CHECK(!request.allowRedirect("https://person@release-assets.githubusercontent.com/file"));
        };
        std::vector<std::pair<uint64_t, uint64_t>> progress;
        const auto saved = Updates::Download(release, directory, nullptr, [&](uint64_t received, uint64_t total) { progress.emplace_back(received, total); });
        CHECK(saved.parent_path() == directory); CHECK(saved.filename().u8string() == release.asset.name); CHECK(Read(saved) == "abc");
        CHECK(server.streams.size() == 1); CHECK(server.gets.empty()); CHECK(Entries(directory).size() == 1); CHECK(!progress.empty());
        uint64_t last = 0; for (const auto& item : progress) { CHECK(item.first >= last && item.first <= 3); CHECK(item.second == 3); last = item.first; } CHECK(last == 3);
        // A later download preserves the user's existing installer and chooses another basename.
        Write(saved, "preserved existing installer");
        const auto second = Updates::Download(release, directory);
        CHECK(second != saved); CHECK(Read(saved) == "preserved existing installer"); CHECK(Read(second) == "abc"); CHECK(Entries(directory).size() == 2);
    }
    {
        const std::vector<std::tuple<size_t, char, std::string>> vectors{
            {56, 'a', "b35439a4ac6f0948b6d6f9e3c6af0f5f590ce20f1bde7090ef7970686ec6738a"},
            {64, 'a', "ffe054fe7ae0cb6dc65c3af9b61d5209f439851db43d0ba5997337df154668eb"},
            {65, 'a', "635361c48bb9eab14198e76ea8ab7f1a41685d6ad62aa9146d301d4f17eb0ae0"}};
        for (const auto& item : vectors) {
            const auto directory = root / ("sha-boundary-" + std::to_string(std::get<0>(item))); fs::create_directories(directory);
            FakeServer server; ScopedServer scoped(server); server.payload.assign(std::get<0>(item), std::get<1>(item)); server.chunkSize = 31;
            const auto selected = Parsed(SingleRelease(std::get<2>(item), server.payload.size()));
            CHECK(Read(Updates::Download(selected, directory)) == server.payload);
        }
    }
    {
        const auto directory = root / "binary-multichunk"; fs::create_directories(directory);
        FakeServer server; ScopedServer scoped(server); server.payload.resize(256 * 513); server.chunkSize = 65537;
        for (size_t index = 0; index < server.payload.size(); ++index) server.payload[index] = static_cast<char>(index & 255);
        const auto selected = Parsed(SingleRelease("91f86bc16210e6eab1715b5e77465cc1a906243e758bcecb884060dbe9a26fe3", server.payload.size()));
        CHECK(Read(Updates::Download(selected, directory)) == server.payload); CHECK(Entries(directory).size() == 1);
    }
    {
        const auto directory = root / "fallback"; fs::create_directories(directory);
        auto metadata = SingleRelease(""); metadata["assets"].push_back(Asset("SHA256SUMS", "0.9.5", "", 200));
        const auto fallback = Parsed(metadata); CHECK(fallback.asset.sha256.empty()); CHECK(!fallback.checksumUrl.empty());
        FakeServer server; ScopedServer scoped(server);
        server.responses[fallback.checksumUrl] = Response(200, std::string(64, '0') + "  unrelated.zip\n" + ABC + "  " + fallback.asset.name + "\n");
        const auto saved = Updates::Download(fallback, directory); CHECK(Read(saved) == "abc"); CHECK(server.gets.size() == 1);
    }
    {
        const auto directory=root/"legacy-repository";fs::create_directories(directory);
        const std::string oldName="LVGL-UI-Creator-0.9.5-windows-x64-setup.exe";
        const std::string oldRepo="https://github.com/rohmer/LVGL_UI_Creator";
        auto metadata=SingleRelease();metadata["html_url"]=oldRepo+"/releases/tag/0.9.5";
        metadata["assets"]=json::array({Asset(oldName)});
        metadata["assets"][0]["browser_download_url"]=oldRepo+"/releases/download/0.9.5/"+oldName;
        FakeServer server;ScopedServer scoped(server);
        const auto selected=Parsed(metadata);
        const auto saved=Updates::Download(selected,directory);
        CHECK(saved.filename().u8string()==oldName&&Read(saved)=="abc");
        CHECK(server.streams.size()==1&&server.streams[0].url==selected.asset.url);
    }
    std::cout << "Streamed download, allowlisted CDN redirects, SHA256, progress, file preservation and checksum fallback passed\n";
}

void FailedDownloads(const fs::path& root) {
    const auto release = Parsed(SingleRelease());
    auto fail = [&](const std::string& label, const Updates::Release& selected, const std::function<void(FakeServer&)>& setup,
                    std::atomic<bool>* cancelled = nullptr) {
        const auto directory = root / label; fs::create_directories(directory); Write(directory / "keep.txt", "keep user data");
        FakeServer server; ScopedServer scoped(server); setup(server);
        const auto before = Entries(directory);
        CHECK(!Rejected([&] { Updates::Download(selected, directory, cancelled); }).empty());
        CHECK(Entries(directory) == before); CHECK(Read(directory / "keep.txt") == "keep user data");
    };
    fail("digest", release, [](FakeServer& server) { server.payload = "abd"; });
    fail("short", release, [](FakeServer& server) { server.payload = "ab"; });
    fail("long", release, [](FakeServer& server) { server.payload = "abcd"; });
    fail("network", release, [](FakeServer& server) { server.throwAfter = 1; });
    fail("http", release, [](FakeServer& server) { server.streamStatus = 404; });
    std::atomic<bool> cancelled{true}; fail("cancelled-before", release, [](FakeServer& server) { server.payload.clear(); }, &cancelled);
    cancelled = false;
    fail("cancelled-during", release, [&](FakeServer& server) { server.afterChunk = [&](size_t received) { if (received == 1) cancelled = true; }; }, &cancelled);
    cancelled = false;
    fail("cancelled-at-end", release, [&](FakeServer& server) { server.afterChunk = [&](size_t received) { if (received == 3) cancelled = true; }; }, &cancelled);
    auto fallbackMetadata = SingleRelease(""); fallbackMetadata["assets"].push_back(Asset("SHA256SUMS", "0.9.5", "", 200));
    const auto fallback = Parsed(fallbackMetadata);
    fail("missing-checksum", fallback, [&](FakeServer& server) { server.responses[fallback.checksumUrl] = Response(200, std::string(ABC) + "  another-installer.exe\n"); });
    fail("bad-checksum", fallback, [&](FakeServer& server) { server.responses[fallback.checksumUrl] = Response(200, "not-a-sha256  " + fallback.asset.name + "\n"); });
    fail("checksum-http", fallback, [&](FakeServer& server) { server.responses[fallback.checksumUrl] = Response(503, "unavailable"); });
    for (const auto* name : {"../installer.exe", "..\\installer.exe", "/installer.exe", "C:\\installer.exe", "installer.exe:stream"}) {
        auto unsafe = release; unsafe.asset.name = name;
        fail("unsafe-" + std::to_string(std::string(name).size()), unsafe, [](FakeServer&) {});
    }
    std::cout << "Wrong SHA/length, disconnection, HTTP failures, cancellation, unsafe names and temporary-file cleanup passed\n";
}
}

// Deliberately omit FigmaHttp.cpp from this test executable. The real update
// implementation writes and hashes every chunk; only its network edge is fake.
namespace FigmaOnline {
HttpResponse Get(const HttpRequest& request, const std::atomic<bool>* cancel) {
    CHECK(activeServer); return activeServer->Get(request, cancel);
}
HttpResponse Stream(const HttpRequest& request, const BodySink& sink, const std::atomic<bool>* cancel) {
    CHECK(activeServer); return activeServer->Stream(request, sink, cancel);
}
}

int main(int argc, char** argv) {
    try {
        const std::string test = argc > 1 ? argv[1] : "all";
        const auto base = fs::absolute(argc > 2 ? fs::u8path(argv[2]) : fs::path("update-service-tests"));
        const auto work = base / ("run-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        CHECK(test == "all" || test == "versions" || test == "releases" || test == "malformed" || test == "check" || test == "downloads" || test == "failures");
        if (test == "all" || test == "versions") Versions();
        if (test == "all" || test == "releases") Releases();
        if (test == "all" || test == "malformed") MalformedReleases();
        if (test == "all" || test == "check") CheckWorkflow();
        if (test == "all" || test == "downloads") Downloads(work / "downloads");
        if (test == "all" || test == "failures") FailedDownloads(work / "failures");
        std::cout << "Update service " << test << " checks passed\n"; return 0;
    }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
