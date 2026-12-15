#include "update.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <vector>
#include <json/json.h>
#include "help.hpp"
#include "../fetch/fetch.hpp"

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#define popen _popen
#define pclose _pclose
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

namespace fs = std::filesystem;

// Release asset for this platform, as named in .github/workflows/release.yml
#if defined(_WIN32) && (defined(_M_X64) || defined(__x86_64__))
static const char *ASSET = "etali-windows-x86_64.exe";
#elif defined(__APPLE__) && defined(__aarch64__)
static const char *ASSET = "etali-macos-arm64";
#elif defined(__linux__) && defined(__x86_64__)
static const char *ASSET = "etali-linux-x86_64";
#else
static const char *ASSET = nullptr;
#endif

// "1.10.2" -> {1, 10, 2}
static std::vector<int> parse_version(const std::string &version) {
    std::vector<int> parts;
    std::istringstream ss(version);
    std::string part;
    while (std::getline(ss, part, '.')) parts.push_back(std::atoi(part.c_str()));
    return parts;
}

// Absolute path of the running binary, with symlinks resolved
static fs::path executable_path() {
    std::error_code ec;
#ifdef _WIN32
    std::wstring buf(MAX_PATH, L'\0');
    DWORD n;
    while ((n = GetModuleFileNameW(nullptr, &buf[0], (DWORD)buf.size())) == buf.size()) {
        buf.resize(buf.size() * 2);
    }
    buf.resize(n);
    fs::path path = buf;
#elif defined(__APPLE__)
    uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::string buf(size, '\0');
    if (_NSGetExecutablePath(&buf[0], &size) != 0) return {};
    fs::path path = buf.c_str();
#else
    fs::path path = fs::read_symlink("/proc/self/exe", ec);
    if (ec) return {};
#endif
    fs::path resolved = fs::canonical(path, ec);
    return ec ? fs::path() : resolved;
}

// Output of `<binary> --version`
static std::string version_output(const fs::path &binary) {
#ifdef _WIN32
    std::string command = "\"" + binary.string() + "\" --version";
#else
    std::string escaped;
    for (char c : binary.string()) escaped += c == '\'' ? std::string("'\\''") : std::string(1, c);
    std::string command = "'" + escaped + "' --version 2>&1";
#endif
    FILE *p = popen(command.c_str(), "r");
    if (!p) return "";
    std::string output;
    char buf[256];
    while (fgets(buf, sizeof buf, p)) output += buf;
    pclose(p);
    return output;
}

#ifdef _WIN32
static const char *PERMISSION_HINT = "try running it as administrator";
#else
static const char *PERMISSION_HINT = "try: sudo etali --update";
#endif

int self_update() {
    std::string response = fetch_latest_release();
    if (response.rfind("ERROR:", 0) == 0) {
        std::cerr << "error: could not check for updates:" << response.substr(6) << std::endl;
        return 1;
    }

    Json::Value release;
    Json::CharReaderBuilder builder;
    std::string errs;
    std::istringstream stream(response);
    if (!Json::parseFromStream(builder, stream, &release, &errs) || !release.isObject()) {
        std::cerr << "error: unexpected response from GitHub" << std::endl;
        return 1;
    }
    if (!release["tag_name"].isString()) {
        std::string message = release["message"].asString();
        if (message == "Not Found") {
            std::cerr << "error: no etali release has been published yet" << std::endl;
        } else {
            // e.g. GitHub's rate limit for unauthenticated requests
            std::cerr << "error: could not get the latest release from GitHub: " << message << std::endl;
        }
        return 1;
    }

    std::string latest = release["tag_name"].asString();
    if (!latest.empty() && latest[0] == 'v') latest.erase(0, 1);

    if (parse_version(latest) <= parse_version(VERSION)) {
        std::cout << "etali is up to date (v" << VERSION << ")" << std::endl;
        return 0;
    }

    if (!ASSET) {
        std::cerr << "error: there is no prebuilt etali for this platform" << std::endl
                  << "  build v" << latest << " from source: https://github.com/xdainz/Etali" << std::endl;
        return 1;
    }

    std::string url;
    for (const auto &asset : release["assets"]) {
        if (asset["name"].asString() == ASSET) url = asset["browser_download_url"].asString();
    }
    if (url.empty()) {
        std::cerr << "error: release v" << latest << " has no " << ASSET << " binary" << std::endl;
        return 1;
    }

    fs::path exe = executable_path();
    if (exe.empty()) {
        std::cerr << "error: could not find where etali is installed" << std::endl;
        return 1;
    }

#ifdef __linux__
    // /usr/bin belongs to the package manager (e.g. the AUR package)
    std::string dir = exe.parent_path().string();
    if (dir == "/usr/bin" || dir == "/bin") {
        std::cerr << "error: etali was installed by your package manager (" << exe.string() << ")" << std::endl
                  << "  update it with your package manager instead, e.g.: yay -Syu etali" << std::endl;
        return 1;
    }
#endif

    std::cout << "Updating etali v" << VERSION << " -> v" << latest << "..." << std::endl;

    std::string binary;
    if (!download(url, binary)) {
        std::cerr << "error: could not download " << url << std::endl;
        return 1;
    }

    // written next to the current binary, so the final rename stays on one filesystem
    fs::path tmp = exe.parent_path() / (exe.stem().string() + ".new" + exe.extension().string());
    std::error_code ec;
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out.write(binary.data(), (std::streamsize)binary.size())) {
            out.close();
            fs::remove(tmp, ec);
            std::cerr << "error: can't write to " << exe.parent_path().string() << std::endl
                      << "  " << PERMISSION_HINT << std::endl;
            return 1;
        }
    }
    fs::permissions(tmp, fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec |
                             fs::perms::others_read | fs::perms::others_exec, ec);

    // make sure the new binary runs on this system before replacing anything
    if (version_output(tmp).find("v" + latest) == std::string::npos) {
        fs::remove(tmp, ec);
        std::cerr << "error: the downloaded binary doesn't run on this system, etali was not changed" << std::endl;
        return 1;
    }

#ifdef _WIN32
    // a running .exe can't be overwritten, but it can be renamed out of the way
    fs::path old = exe;
    old += ".old";
    fs::remove(old, ec);
    fs::rename(exe, old, ec);
    if (!ec) {
        fs::rename(tmp, exe, ec);
        if (ec) {
            std::error_code restore_ec;
            fs::rename(old, exe, restore_ec);
        }
    }
#else
    fs::rename(tmp, exe, ec);
#endif
    if (ec) {
        std::error_code remove_ec;
        fs::remove(tmp, remove_ec);
        std::cerr << "error: could not replace " << exe.string() << ": " << ec.message() << std::endl
                  << "  " << PERMISSION_HINT << std::endl;
        return 1;
    }

    std::cout << "Updated etali to v" << latest << std::endl;
    return 0;
}

void remove_old_binary() {
#ifdef _WIN32
    fs::path exe = executable_path();
    if (exe.empty()) return;
    fs::path old = exe;
    old += ".old";
    std::error_code ec;
    fs::remove(old, ec);
#endif
}
