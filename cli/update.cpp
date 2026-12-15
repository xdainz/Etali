#include "update.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <vector>
#include <json/json.h>
#include "help.hpp"
#include "signature.hpp"
#include "../fetch/fetch.hpp"

#ifdef _WIN32
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

namespace fs = std::filesystem;

// Only binaries published on the project's GitHub releases are installed.
// Overridable at build time for testing the updater against a local server.
#ifndef ETALI_DOWNLOAD_PREFIX
#define ETALI_DOWNLOAD_PREFIX "https://github.com/xdainz/Etali/releases/download/"
#endif

// minisign key that release binaries are signed with (minisign.pub). Only
// binaries with a valid <asset>.minisig signature from it are installed.
#ifndef ETALI_PUBLIC_KEY
#define ETALI_PUBLIC_KEY "RWSxOeW8+qSen2qjsMZ0NXdG0tIvzPWy5BsNyoY14RyJBY/T86fAa+n2"
#endif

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

// "1.10.2": dot-separated numbers of at most 9 digits each
static bool valid_version(const std::string &version) {
    std::istringstream ss(version);
    std::string part;
    int parts = 0;
    while (std::getline(ss, part, '.')) {
        if (part.empty() || part.size() > 9 ||
            part.find_first_not_of("0123456789") != std::string::npos) return false;
        parts++;
    }
    return parts > 0 && version.back() != '.';
}

// Server-provided text without control characters, safe to print to a terminal
static std::string printable(std::string text) {
    text.erase(std::remove_if(text.begin(), text.end(),
                              [](unsigned char c) { return c < 0x20 || c == 0x7F; }),
               text.end());
    return text;
}

// Only URLs under ETALI_DOWNLOAD_PREFIX, with no "..", query string or escapes after it
static bool valid_download_url(const std::string &url) {
    const std::string prefix = ETALI_DOWNLOAD_PREFIX;
    return url.rfind(prefix, 0) == 0 && url.find("..") == std::string::npos &&
           url.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-/",
                                 prefix.size()) == std::string::npos;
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
    // run it directly rather than through cmd.exe, which mangles paths containing & ^ % ...
    SECURITY_ATTRIBUTES sa = {sizeof sa, nullptr, TRUE};
    HANDLE read_end, write_end;
    if (!CreatePipe(&read_end, &write_end, &sa, 0)) return "";
    SetHandleInformation(read_end, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si = {};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = write_end;
    si.hStdError = GetStdHandle(STD_ERROR_HANDLE); // only stdout is compared
    PROCESS_INFORMATION pi = {};
    // Windows paths can't contain '"', so quoting is enough for CommandLineToArgvW
    std::wstring command = L"\"" + binary.wstring() + L"\" --version";
    BOOL started = CreateProcessW(binary.c_str(), &command[0], nullptr, nullptr, TRUE,
                                  CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    CloseHandle(write_end);
    if (!started) {
        CloseHandle(read_end);
        return "";
    }
    std::string output;
    char buf[256];
    DWORD n;
    while (ReadFile(read_end, buf, sizeof buf, &n, nullptr) && n > 0) output.append(buf, n);
    CloseHandle(read_end);
    WaitForSingleObject(pi.hProcess, INFINITE);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return output;
#else
    std::string escaped;
    for (char c : binary.string()) escaped += c == '\'' ? std::string("'\\''") : std::string(1, c);
    std::string command = "'" + escaped + "' --version"; // stderr goes to the terminal, only stdout is compared
    FILE *p = popen(command.c_str(), "r");
    if (!p) return "";
    std::string output;
    char buf[256];
    while (fgets(buf, sizeof buf, p)) output += buf;
    pclose(p);
    return output;
#endif
}

#ifndef _WIN32
static bool write_all(int fd, const std::string &data) {
    size_t done = 0;
    while (done < data.size()) {
        ssize_t n = write(fd, data.data() + done, data.size() - done);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        done += (size_t)n;
    }
    return true;
}
#endif

#ifdef _WIN32
static const char *PERMISSION_HINT = "try running it as administrator";
#else
static const char *PERMISSION_HINT = "try: sudo etali --update";
#endif

int self_update() {
    Response response = fetch_latest_release();
    if (!response.error.empty()) {
        std::cerr << "error: could not check for updates: " << response.error << std::endl;
        return 1;
    }

    Json::Value release;
    Json::CharReaderBuilder builder;
    std::string errs;
    std::istringstream stream(response.body);
    if (!Json::parseFromStream(builder, stream, &release, &errs) || !release.isObject()) {
        std::cerr << "error: unexpected response from GitHub" << std::endl;
        return 1;
    }
    if (!release["tag_name"].isString()) {
        std::string message = release["message"].isString() ? printable(release["message"].asString()) : "";
        if (message.empty()) message = "unexpected response";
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
    if (!valid_version(latest)) {
        std::cerr << "error: unexpected release version from GitHub: " << printable(latest) << std::endl;
        return 1;
    }

    if (parse_version(latest) <= parse_version(VERSION)) {
        std::cout << "etali is up to date (v" << VERSION << ")" << std::endl;
        return 0;
    }

    if (!ASSET) {
        std::cerr << "error: there is no prebuilt etali for this platform" << std::endl
                  << "  build v" << latest << " from source: https://github.com/xdainz/Etali" << std::endl;
        return 1;
    }

    const std::string sig_asset = std::string(ASSET) + ".minisig";
    std::string url, sig_url;
    const Json::Value &assets = release["assets"];
    if (assets.isArray()) {
        for (const auto &asset : assets) {
            if (!asset.isObject() || !asset["name"].isString() || !asset["browser_download_url"].isString()) continue;
            if (asset["name"].asString() == ASSET) url = asset["browser_download_url"].asString();
            if (asset["name"].asString() == sig_asset) sig_url = asset["browser_download_url"].asString();
        }
    }
    if (url.empty()) {
        std::cerr << "error: release v" << latest << " has no " << ASSET << " binary" << std::endl;
        return 1;
    }
    if (sig_url.empty()) {
        std::cerr << "error: release v" << latest << " has no signature (" << sig_asset << "), etali was not changed"
                  << std::endl;
        return 1;
    }
    for (const std::string &u : {url, sig_url}) {
        if (!valid_download_url(u)) {
            std::cerr << "error: release v" << latest << " has an unexpected download URL: " << printable(u) << std::endl;
            return 1;
        }
    }

    fs::path exe = executable_path();
    if (exe.empty()) {
        std::cerr << "error: could not find where etali is installed" << std::endl;
        return 1;
    }

#if defined(__linux__) || defined(__APPLE__)
    // these locations belong to a package manager (Homebrew/Linuxbrew keep binaries in a Cellar)
    std::string path = exe.string();
    bool managed = path.find("/Cellar/") != std::string::npos;
#ifdef __linux__
    if (path.rfind("/usr/", 0) == 0 && path.rfind("/usr/local/", 0) != 0) managed = true;
    for (const char *dir : {"/bin/", "/sbin/", "/nix/", "/snap/"}) {
        if (path.rfind(dir, 0) == 0) managed = true;
    }
#endif
    if (managed) {
        std::cerr << "error: etali was installed by your package manager (" << path << ")" << std::endl
                  << "  update it with your package manager instead" << std::endl;
        return 1;
    }
#endif

    std::cout << "Updating etali v" << VERSION << " -> v" << latest << "..." << std::endl;

    std::string binary, signature;
    if (!download(url, binary) || !download(sig_url, signature)) {
        std::cerr << "error: could not download v" << latest << " from GitHub" << std::endl;
        return 1;
    }
    // checked before the binary is written to disk or run
    if (!verify_minisign(binary, signature, ETALI_PUBLIC_KEY)) {
        std::cerr << "error: the signature of the downloaded binary is not valid, etali was not changed" << std::endl;
        return 1;
    }

    // written next to the current binary, so the final rename stays on one filesystem
    fs::path tmp = exe;
    tmp.replace_extension();
    tmp += ".new";
    tmp += exe.extension();
    std::error_code ec;
#ifdef _WIN32
    bool written;
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        written = (bool)out.write(binary.data(), (std::streamsize)binary.size());
    }
    if (written) {
        fs::permissions(tmp, fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec |
                                 fs::perms::others_read | fs::perms::others_exec, ec);
    } else {
        fs::remove(tmp, ec);
    }
#else
    // never follow a symlink or reuse a file someone else created at this path
    const int flags = O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC;
    int fd = open(tmp.c_str(), flags, 0755);
    if (fd < 0 && errno == EEXIST) {
        // leftover from an interrupted update
        fs::remove(tmp, ec);
        fd = open(tmp.c_str(), flags, 0755);
    }
    bool written = fd >= 0;
    if (written) {
        written = write_all(fd, binary) && fchmod(fd, 0755) == 0;
        written = close(fd) == 0 && written;
        if (!written) fs::remove(tmp, ec);
    }
#endif
    if (!written) {
        std::cerr << "error: can't write to " << exe.parent_path().u8string() << std::endl
                  << "  " << PERMISSION_HINT << std::endl;
        return 1;
    }

    // make sure the new binary runs on this system before replacing anything
    std::string output = version_output(tmp);
    while (!output.empty() && (output.back() == '\n' || output.back() == '\r')) output.pop_back();
    if (output != "Etali v" + latest) {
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
        std::cerr << "error: could not replace " << exe.u8string() << ": " << ec.message() << std::endl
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
