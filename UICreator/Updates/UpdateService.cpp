#include "UpdateService.h"
#include "../Imports/FigmaHttp.h"
#include "../../3rdParty/JSON/json.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <cstdio>
#include <unistd.h>
#ifdef __linux__
#include <fcntl.h>
#include <sys/syscall.h>
#endif
#endif

namespace UpdateService {
namespace {
using json = nlohmann::json;
constexpr const char* Repository = "https://github.com/rohmer/PanelForge-Studio";
constexpr const char* LegacyRepository = "https://github.com/rohmer/LVGL_UI_Creator";
constexpr const char* Latest = "https://api.github.com/repos/rohmer/PanelForge-Studio/releases/latest";
constexpr uint64_t MaximumDownload = uint64_t(2) * 1024 * 1024 * 1024;
struct Version {
    // A missing revision is zero: 0.9.6 and 0.9.6.0 have equal precedence.
    std::array<std::string, 4> numbers{{"0", "0", "0", "0"}};
    std::vector<std::string> prerelease;
    std::string normalized;
};
bool Digits(const std::string& value) {
    return !value.empty() && std::all_of(value.begin(), value.end(), [](char c) { return c >= '0' && c <= '9'; });
}
std::vector<std::string> Split(const std::string& value, char delimiter) {
    std::vector<std::string> result;
    size_t start = 0;
    for(;;) {
        const auto end = value.find(delimiter, start);
        result.push_back(value.substr(start, end == std::string::npos ? end : end - start));
        if(end == std::string::npos) return result;
        start = end + 1;
    }
}
bool Identifier(const std::string& value) {
    return !value.empty() && std::all_of(value.begin(), value.end(), [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-';
    });
}
Version ParseVersion(const std::string& input) {
    auto value = input;
    if(!value.empty() && (value[0] == 'v' || value[0] == 'V')) value.erase(0, 1);
    if(value.empty() || value.size() > 200) throw std::runtime_error("The release has an invalid version number.");
    Version result;
    result.normalized = value;
    const auto plus = value.find('+');
    if(plus != std::string::npos) {
        for(const auto& part : Split(value.substr(plus + 1), '.'))
            if(!Identifier(part)) throw std::runtime_error("The release has an invalid version number.");
        value.resize(plus);
    }
    const auto dash = value.find('-');
    if(dash != std::string::npos) {
        result.prerelease = Split(value.substr(dash + 1), '.');
        for(const auto& part : result.prerelease)
            if(!Identifier(part) || (Digits(part) && part.size() > 1 && part[0] == '0'))
                throw std::runtime_error("The release has an invalid version number.");
        value.resize(dash);
    }
    const auto parts = Split(value, '.');
    if(parts.size() != 3 && parts.size() != 4) throw std::runtime_error("The release has an invalid version number.");
    for(size_t i = 0; i < parts.size(); ++i) {
        if(!Digits(parts[i]) || (parts[i].size() > 1 && parts[i][0] == '0'))
            throw std::runtime_error("The release has an invalid version number.");
        result.numbers[i] = parts[i];
    }
    return result;
}
int CompareNumber(const std::string& a, const std::string& b) {
    if(a.size() != b.size()) return a.size() > b.size() ? 1 : -1;
    return a == b ? 0 : a > b ? 1 : -1;
}
int Compare(const Version& a, const Version& b) {
    for(size_t i = 0; i < a.numbers.size(); ++i) if(const auto order = CompareNumber(a.numbers[i], b.numbers[i])) return order;
    if(a.prerelease.empty() != b.prerelease.empty()) return a.prerelease.empty() ? 1 : -1;
    for(size_t i = 0; i < std::min(a.prerelease.size(), b.prerelease.size()); ++i) {
        const auto& left = a.prerelease[i]; const auto& right = b.prerelease[i];
        const bool leftNumber = Digits(left), rightNumber = Digits(right);
        if(leftNumber != rightNumber) return leftNumber ? -1 : 1;
        const int order = leftNumber ? CompareNumber(left, right) : left == right ? 0 : left > right ? 1 : -1;
        if(order) return order;
    }
    return a.prerelease.size() == b.prerelease.size() ? 0 : a.prerelease.size() > b.prerelease.size() ? 1 : -1;
}
std::string Encode(const std::string& value) {
    constexpr char Hex[] = "0123456789ABCDEF";
    std::string result;
    for(const unsigned char c : value) {
        if((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') result += char(c);
        else { result += '%'; result += Hex[c >> 4]; result += Hex[c & 15]; }
    }
    return result;
}
std::string DownloadUrl(const std::string& tag, const std::string& name) { return std::string(Repository) + "/releases/download/" + Encode(tag) + "/" + Encode(name); }
std::string ReleaseUrl(const std::string& tag) { return std::string(Repository) + "/releases/tag/" + Encode(tag); }
bool ReleaseAddress(const std::string& url,const std::string& tag) {
    return url==ReleaseUrl(tag)||url==std::string(LegacyRepository)+"/releases/tag/"+Encode(tag);
}
bool DownloadAddress(const std::string& url,const std::string& tag,const std::string& name) {
    return url==DownloadUrl(tag,name)||url==std::string(LegacyRepository)+"/releases/download/"+Encode(tag)+"/"+Encode(name);
}
std::vector<std::string> PackageNames(const std::string& version, Target target) {
    const auto prefix = "PanelForge-Studio-" + version;
    const auto legacy = "LVGL-UI-Creator-" + version;
    if(target.platform == Platform::Windows) {
        if(target.architecture == Architecture::X64) return {prefix + "-windows-x64-setup.exe",legacy + "-windows-x64-setup.exe"};
        if(target.architecture == Architecture::X86) return {prefix + "-windows-x86-setup.exe",legacy + "-windows-x86-setup.exe"};
    } else if(target.platform == Platform::Linux && target.architecture != Architecture::X86) {
        const auto arch = target.architecture == Architecture::Arm64 ? "arm64" : "x86_64";
        return {prefix + "-Linux-" + arch + ".deb",legacy + "-Linux-" + arch + ".deb",
                prefix + "-Linux-" + arch + ".tar.gz",legacy + "-Linux-" + arch + ".tar.gz"};
    } else if(target.platform == Platform::MacOS && target.architecture != Architecture::X86) {
        const auto name = prefix + "-macOS-" + (target.architecture == Architecture::Arm64 ? "arm64" : "x86_64");
        const auto oldName=legacy+"-macOS-"+(target.architecture == Architecture::Arm64 ? "arm64" : "x86_64");
        return {name + ".pkg",oldName + ".pkg",name + ".zip",oldName + ".zip"};
    }
    return {};
}
bool HashValid(const std::string& value) {
    return value.size() == 64 && std::all_of(value.begin(), value.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); });
}
std::string Lower(std::string value) { for(auto& c : value) if(c >= 'A' && c <= 'Z') c += 'a' - 'A'; return value; }
void Cancelled(const std::atomic<bool>* cancel) { if(cancel && cancel->load()) throw std::runtime_error("Update cancelled."); }
bool RedirectAllowed(const std::string& url) {
    if(url.rfind("https://", 0) != 0) return false;
    const auto end = url.find_first_of("/?#", 8);
    const auto host = url.substr(8, end == std::string::npos ? end : end - 8);
    return host == "github.com" || host == "release-assets.githubusercontent.com" || host == "objects.githubusercontent.com" || host == "github-releases.githubusercontent.com";
}
FigmaOnline::HttpRequest Request(const std::string& url, size_t limit) {
    FigmaOnline::HttpRequest request;
    request.url = url; request.maxBytes = limit;
    request.headers = {{"Accept", "application/vnd.github+json"}, {"X-GitHub-Api-Version", "2026-03-10"}};
    request.allowRedirect = [](const std::string& target) { return target.rfind("https://api.github.com/", 0) == 0 || RedirectAllowed(target); };
    return request;
}
void RequireStatus(const FigmaOnline::HttpResponse& response, bool package = false) {
    if(response.status == 200) return;
    if(response.status == 403 || response.status == 429) {
        if(response.status == 429 || response.headers.count("retry-after") ||
            (response.headers.count("x-ratelimit-remaining") && response.headers.at("x-ratelimit-remaining") == "0"))
            throw std::runtime_error("GitHub's request limit has been reached. Please try again later.");
        throw std::runtime_error("GitHub denied the update request. Check your network access and try again.");
    }
    if(response.status == 404) throw std::runtime_error(package ? "This release download is no longer available. Check for updates again." : "No published release is available on GitHub.");
    throw std::runtime_error("GitHub could not complete the update request (HTTP " + std::to_string(response.status) + "). Please try again.");
}

// Incremental SHA-256: a 64-byte block and fixed state, independent of file size.
class Sha256 {
    std::array<uint32_t, 8> state{{0x6a09e667u,0xbb67ae85u,0x3c6ef372u,0xa54ff53au,0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u}};
    std::array<unsigned char, 64> block{};
    size_t used = 0;
    uint64_t length = 0;
    static uint32_t Rotate(uint32_t n, unsigned r) { return (n >> r) | (n << (32 - r)); }
    void Transform() {
        static constexpr uint32_t k[] = {
            0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
            0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
            0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
            0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
            0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
            0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
            0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
            0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u};
        std::array<uint32_t, 64> w{};
        for(unsigned i = 0; i < 16; ++i) w[i] = uint32_t(block[i*4]) << 24 | uint32_t(block[i*4+1]) << 16 | uint32_t(block[i*4+2]) << 8 | block[i*4+3];
        for(unsigned i = 16; i < 64; ++i) {
            const auto s0 = Rotate(w[i-15],7) ^ Rotate(w[i-15],18) ^ (w[i-15] >> 3);
            const auto s1 = Rotate(w[i-2],17) ^ Rotate(w[i-2],19) ^ (w[i-2] >> 10);
            w[i] = w[i-16] + s0 + w[i-7] + s1;
        }
        auto a=state[0], b=state[1], c=state[2], d=state[3], e=state[4], f=state[5], g=state[6], h=state[7];
        for(unsigned i=0;i<64;++i) {
            const auto s1=Rotate(e,6)^Rotate(e,11)^Rotate(e,25), ch=(e&f)^(~e&g);
            const auto t1=h+s1+ch+k[i]+w[i], s0=Rotate(a,2)^Rotate(a,13)^Rotate(a,22), maj=(a&b)^(a&c)^(b&c), t2=s0+maj;
            h=g;g=f;f=e;e=d+t1;d=c;c=b;b=a;a=t1+t2;
        }
        state[0]+=a;state[1]+=b;state[2]+=c;state[3]+=d;state[4]+=e;state[5]+=f;state[6]+=g;state[7]+=h;
    }
public:
    void Add(const char* data, size_t size) {
        length += size;
        while(size) {
            const auto count = std::min(size, block.size() - used);
            std::copy_n(reinterpret_cast<const unsigned char*>(data), count, block.data() + used);
            used += count; data += count; size -= count;
            if(used == block.size()) { Transform(); used = 0; }
        }
    }
    std::string Finish() {
        const auto bits = length * 8;
        block[used++] = 0x80;
        if(used > 56) { std::fill(block.begin() + used, block.end(), static_cast<unsigned char>(0)); Transform(); used = 0; }
        std::fill(block.begin() + used, block.begin() + 56, static_cast<unsigned char>(0));
        for(unsigned i=0;i<8;++i) block[63-i] = static_cast<unsigned char>(bits >> (i*8));
        Transform();
        constexpr char hex[] = "0123456789abcdef";
        std::string result;
        for(auto word:state) for(int i=28;i>=0;i-=4) result += hex[(word >> i)&15];
        return result;
    }
};
std::string Checksum(const std::string& text, const std::string& filename) {
    std::istringstream stream(text);
    std::string line, result;
    while(std::getline(stream,line)) {
        if(!line.empty() && line.back()=='\r') line.pop_back();
        if(line.size() < 67 || !HashValid(line.substr(0,64)) || line[64]!=' ' || (line[65]!=' ' && line[65]!='*')) continue;
        if(line.substr(66)!=filename) continue;
        const auto hash=Lower(line.substr(0,64));
        if(!result.empty()) throw std::runtime_error("The release checksum list contains duplicate entries.");
        result=hash;
    }
    if(result.empty()) throw std::runtime_error("The release checksum list does not contain this package.");
    return result;
}
struct Temporary {
    std::filesystem::path directory, file;
    ~Temporary() {
        std::error_code ignored;
        if(!file.empty()) std::filesystem::remove(file,ignored);
        if(!directory.empty()) std::filesystem::remove(directory,ignored);
    }
};
bool Publish(const std::filesystem::path& source, const std::filesystem::path& target) {
#ifdef _WIN32
    if(MoveFileExW(source.c_str(),target.c_str(),MOVEFILE_WRITE_THROUGH)) return true;
    const auto code=GetLastError();
    if(code==ERROR_FILE_EXISTS || code==ERROR_ALREADY_EXISTS) return false;
    throw std::system_error(static_cast<int>(code),std::system_category(),"Could not save the completed update");
#else
    int result;
#if defined(__linux__) && defined(SYS_renameat2)
    result=static_cast<int>(syscall(SYS_renameat2,AT_FDCWD,source.c_str(),AT_FDCWD,target.c_str(),1u /* RENAME_NOREPLACE */));
    if(result==0) return true;
    if(errno==EEXIST) return false;
    if(errno!=ENOSYS && errno!=EINVAL) throw std::system_error(errno,std::generic_category(),"Could not save the completed update");
#elif defined(__APPLE__)
    result=renamex_np(source.c_str(),target.c_str(),RENAME_EXCL);
    if(result==0) return true;
    if(errno==EEXIST) return false;
    if(errno!=ENOTSUP) throw std::system_error(errno,std::generic_category(),"Could not save the completed update");
#endif
    result=link(source.c_str(),target.c_str());
    if(result==0) return true;
    if(errno==EEXIST) return false;
    throw std::system_error(errno,std::generic_category(),"Could not save the completed update");
#endif
}
}

Target CurrentTarget() {
    Target target;
#if defined(_WIN32)
    target.platform=Platform::Windows;
#elif defined(__APPLE__)
    target.platform=Platform::MacOS;
#else
    target.platform=Platform::Linux;
#endif
#if defined(_M_ARM64) || defined(__aarch64__) || defined(__arm64__)
    target.architecture=Architecture::Arm64;
#elif defined(_M_IX86) || defined(__i386__)
    target.architecture=Architecture::X86;
#else
    target.architecture=Architecture::X64;
#endif
    return target;
}
std::string TargetLabel(Target target) {
    const char* platform=target.platform==Platform::Windows ? "Windows" : target.platform==Platform::MacOS ? "macOS" : "Linux";
    const char* architecture=target.architecture==Architecture::X86 ? "x86 (32-bit)" : target.architecture==Architecture::Arm64 ? "ARM64" : "x64 (64-bit)";
    return std::string(platform)+" "+architecture;
}
bool IsNewerVersion(const std::string& candidate,const std::string& current) { return Compare(ParseVersion(candidate),ParseVersion(current))>0; }
CheckResult ParseLatest(const std::string& response,const std::string& currentVersion,Target target) {
    ParseVersion(currentVersion);
    if(response.size()>4u*1024u*1024u) throw std::runtime_error("GitHub's release response is too large.");
    try {
        const auto data=json::parse(response);
        if(!data.is_object()) throw std::runtime_error("GitHub returned invalid release information.");
        if(data.value("draft",false) || data.value("prerelease",false)) return {CheckStatus::NoReleases,{},"No stable release is currently available."};
        Release release;
        release.tag=data.at("tag_name").get<std::string>();
        const auto version=ParseVersion(release.tag);
        if(!version.prerelease.empty()) return {CheckStatus::NoReleases,{},"No stable release is currently available."};
        release.version=version.normalized;
        release.target=target;
        release.url=data.at("html_url").get<std::string>();
        if(!ReleaseAddress(release.url,release.tag)) throw std::runtime_error("GitHub returned a release link for an unexpected repository.");
        release.name=data.value("name",release.version);
        release.notes=data.contains("body")&&!data.at("body").is_null() ? data.at("body").get<std::string>() : std::string{};
        if(!IsNewerVersion(release.version,currentVersion)) return {CheckStatus::UpToDate,std::move(release),"You are running the latest version."};
        const auto& assets=data.at("assets");
        if(!assets.is_array() || assets.size()>1000) throw std::runtime_error("GitHub returned invalid release assets.");
        for(const auto& name:PackageNames(release.version,target)) {
            for(const auto& item:assets) {
                if(item.value("name",std::string{})!=name) continue;
                if(release.hasAsset) throw std::runtime_error("GitHub returned duplicate release packages.");
                if(item.value("state",std::string("uploaded"))!="uploaded") continue;
                release.asset.name=name;
                release.asset.url=item.at("browser_download_url").get<std::string>();
                if(!DownloadAddress(release.asset.url,release.tag,name)) throw std::runtime_error("The release package has an unexpected download address.");
                if(!item.at("size").is_number_unsigned() && (!item.at("size").is_number_integer() || item.at("size").get<int64_t>()<=0)) throw std::runtime_error("The release package has an invalid size.");
                release.asset.size=item.at("size").get<uint64_t>();
                if(!release.asset.size || release.asset.size>MaximumDownload) throw std::runtime_error("The release package exceeds the supported download size.");
                if(item.contains("digest") && !item.at("digest").is_null()) {
                    const auto digest=item.at("digest").get<std::string>();
                    if(digest.rfind("sha256:",0)!=0 || !HashValid(digest.substr(7))) throw std::runtime_error("The release package has an invalid SHA256 digest.");
                    release.asset.sha256=Lower(digest.substr(7));
                }
                release.hasAsset=true;
            }
            if(release.hasAsset) break;
        }
        for(const auto& item:assets) if(item.value("name",std::string{})=="SHA256SUMS") {
            if(!release.checksumUrl.empty()) throw std::runtime_error("GitHub returned duplicate checksum lists.");
            release.checksumUrl=item.at("browser_download_url").get<std::string>();
            if(!DownloadAddress(release.checksumUrl,release.tag,"SHA256SUMS")) throw std::runtime_error("The release checksums have an unexpected download address.");
        }
        auto message="A newer version is available.";
        if(!release.hasAsset) message="A newer version is available, but it has no download for this platform and architecture.";
        else if(release.asset.sha256.empty() && release.checksumUrl.empty()) throw std::runtime_error("The release package does not have a SHA256 checksum.");
        return {CheckStatus::Available,std::move(release),message};
    } catch(const json::exception&) { throw std::runtime_error("GitHub returned invalid release information. Please try again later."); }
}
CheckResult Check(const std::string& currentVersion,Target target,const std::atomic<bool>* cancel) {
    Cancelled(cancel);
    const auto response=FigmaOnline::Get(Request(Latest,4u*1024u*1024u),cancel);
    Cancelled(cancel);
    if(response.status==404) return {CheckStatus::NoReleases,{},"No published release is available on GitHub."};
    RequireStatus(response);
    return ParseLatest(response.body,currentVersion,target);
}
std::filesystem::path Download(const Release& release,const std::filesystem::path& directory,const std::atomic<bool>* cancel,Progress progress) {
    Cancelled(cancel);
    const auto version=ParseVersion(release.tag);
    const auto names=PackageNames(version.normalized,release.target);
    if(!release.hasAsset || version.normalized!=release.version || !version.prerelease.empty() ||
        std::find(names.begin(),names.end(),release.asset.name)==names.end() || !DownloadAddress(release.asset.url,release.tag,release.asset.name) ||
        !ReleaseAddress(release.url,release.tag) || !release.asset.size || release.asset.size>MaximumDownload)
        throw std::runtime_error("This release package does not match the selected platform and architecture.");
    auto expected=Lower(release.asset.sha256);
    if(expected.empty()) {
        if(!DownloadAddress(release.checksumUrl,release.tag,"SHA256SUMS")) throw std::runtime_error("The release has no valid checksum list.");
        const auto response=FigmaOnline::Get(Request(release.checksumUrl,4u*1024u*1024u),cancel);
        RequireStatus(response,true);
        expected=Checksum(response.body,release.asset.name);
    }
    if(!HashValid(expected)) throw std::runtime_error("The release has an invalid SHA256 checksum.");
    Cancelled(cancel);
    if(directory.empty() || !std::filesystem::is_directory(directory)) throw std::runtime_error("Choose an existing download folder.");
    Temporary temporary;
    static std::atomic<uint64_t> sequence{0};
    const auto nonce=std::chrono::steady_clock::now().time_since_epoch().count();
    for(unsigned attempt=0;attempt<100;++attempt) {
        const auto candidate=directory/std::filesystem::u8path(".uicreator-update-"+std::to_string(nonce)+"-"+std::to_string(sequence.fetch_add(1)));
        std::error_code error;
        if(std::filesystem::create_directory(candidate,error)) {temporary.directory=candidate;break;}
        if(error && error!=std::errc::file_exists) throw std::system_error(error,"Could not create the update download");
    }
    if(temporary.directory.empty()) throw std::runtime_error("Could not create a temporary update download.");
    temporary.file=temporary.directory/"download.part";
    std::ofstream output(temporary.file,std::ios::binary|std::ios::trunc);
    if(!output) throw std::runtime_error("Could not write to the selected download folder.");
    uint64_t received=0;
    Sha256 hash;
    auto request=Request(release.asset.url,static_cast<size_t>(release.asset.size));
    request.timeoutSeconds=1800;
    request.headers.clear();
    request.allowRedirect=RedirectAllowed;
    if(progress) progress(0,release.asset.size);
    const auto response=FigmaOnline::Stream(request,[&](const char* bytes,size_t size) {
        Cancelled(cancel);
        if(size>release.asset.size-received) throw std::runtime_error("The downloaded package is larger than expected.");
        output.write(bytes,static_cast<std::streamsize>(size));
        if(!output) throw std::runtime_error("The update could not be saved. Check free disk space and folder permissions.");
        hash.Add(bytes,size);received+=size;
        if(progress) progress(received,release.asset.size);
    },cancel);
    RequireStatus(response,true);
    Cancelled(cancel);
    output.flush();
    if(!output) throw std::runtime_error("The update could not be saved. Check free disk space and folder permissions.");
    output.close();
    if(output.fail()) throw std::runtime_error("The completed update could not be saved.");
    if(received!=release.asset.size) throw std::runtime_error("The download is incomplete. Please try again.");
    if(hash.Finish()!=expected) throw std::runtime_error("The downloaded package failed its SHA256 checksum. Please download it again.");
    Cancelled(cancel);
    const auto filename=std::filesystem::u8path(release.asset.name);
    for(unsigned suffix=0;suffix<10000;++suffix) {
        const auto name=suffix ? filename.stem().u8string()+" ("+std::to_string(suffix)+")"+filename.extension().u8string() : release.asset.name;
        const auto destination=directory/std::filesystem::u8path(name);
        Cancelled(cancel);
        if(Publish(temporary.file,destination)) return destination;
    }
    throw std::runtime_error("Too many copies of this release exist in the download folder. Choose another folder.");
}
}
