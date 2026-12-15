#include "term.hpp"

#include <algorithm>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <io.h>
#include <windows.h>
#else
#include <sys/ioctl.h>
#include <unistd.h>
#endif

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
// Scryfall's largest images are 745x1040; reject decompression bombs
#define STBI_MAX_DIMENSIONS 4096
#include "../third_party/stb_image.h"

static bool vt_enabled = true;

void term_init() {
#ifdef _WIN32
    // card text contains UTF-8 characters (em dashes, bullets)
    SetConsoleOutputCP(CP_UTF8);
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (GetConsoleMode(out, &mode)) {
        vt_enabled = SetConsoleMode(out, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
    }
#else
    // don't get killed if the user quits the pager before all output is written
    std::signal(SIGPIPE, SIG_IGN);
#endif
}

bool stdout_is_tty() {
#ifdef _WIN32
    return _isatty(_fileno(stdout));
#else
    return isatty(fileno(stdout));
#endif
}

bool use_color() {
    const char* no_color = std::getenv("NO_COLOR");
    return vt_enabled && stdout_is_tty() && !(no_color && *no_color);
}

TermSize term_size() {
    TermSize size;
#ifdef _WIN32
    CONSOLE_SCREEN_BUFFER_INFO info;
    if (GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &info)) {
        size.cols = info.srWindow.Right - info.srWindow.Left + 1;
        size.rows = info.srWindow.Bottom - info.srWindow.Top + 1;
    }
#else
    struct winsize ws;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0 && ws.ws_row > 0) {
        size.cols = ws.ws_col;
        size.rows = ws.ws_row;
        size.cell_w = ws.ws_xpixel / ws.ws_col;
        size.cell_h = ws.ws_ypixel / ws.ws_row;
        // the cell size is only useful when both dimensions are known
        if (size.cell_w == 0 || size.cell_h == 0) size.cell_w = size.cell_h = 0;
    }
#endif
    return size;
}

bool kitty_graphics_supported() {
    const char* term = std::getenv("TERM");
    const char* program = std::getenv("TERM_PROGRAM");

    // tmux/screen swallow the escape sequences (KITTY_WINDOW_ID leaks into them)
    if (std::getenv("TMUX") || std::getenv("STY")) return false;

    if (std::getenv("KITTY_WINDOW_ID")) return true;
    if (term && (std::strstr(term, "kitty") || std::strstr(term, "ghostty"))) return true;
    if (program && (std::strcmp(program, "ghostty") == 0 || std::strcmp(program, "WezTerm") == 0)) return true;
    return false;
}

// Makes the corners outside the card's rounded border transparent, with a
// 1px soft edge. The radius matches the transparent corners of Scryfall's PNGs.
static void round_corners(Image &image) {
    const double r = image.width * 0.0433;
    const int n = (int)std::ceil(r);

    for (int y = 0; y < n && y < image.height; ++y) {
        for (int x = 0; x < n && x < image.width; ++x) {
            double d = std::hypot(r - (x + 0.5), r - (y + 0.5));
            double coverage = std::min(1.0, std::max(0.0, r - d + 0.5));
            if (coverage >= 1.0) continue;
            // same offset in all four corners
            int xs[] = {x, image.width - 1 - x};
            int ys[] = {y, image.height - 1 - y};
            for (int px : xs) {
                for (int py : ys) {
                    unsigned char &alpha = (unsigned char &)image.rgba[((size_t)py * image.width + px) * 4 + 3];
                    alpha = (unsigned char)(alpha * coverage);
                }
            }
        }
    }
}

// Shrinks the image to `width` pixels (height proportional), averaging the
// source pixels that fall into each destination pixel.
static void downscale(Image &image, int width) {
    const int w = image.width, h = image.height;
    const int height = std::max(1, (int)((long long)h * width / w));
    std::string out((size_t)width * height * 4, '\0');
    const unsigned char* src = (const unsigned char*)image.rgba.data();

    // first source column of each destination column
    std::vector<int> xs(width + 1);
    for (int X = 0; X <= width; ++X) xs[X] = (int)((long long)X * w / width);

    for (int Y = 0; Y < height; ++Y) {
        int y0 = (int)((long long)Y * h / height), y1 = (int)((long long)(Y + 1) * h / height);
        for (int X = 0; X < width; ++X) {
            int x0 = xs[X], x1 = xs[X + 1];
            unsigned sum[4] = {0, 0, 0, 0};
            for (int y = y0; y < y1; ++y) {
                const unsigned char* p = src + ((size_t)y * w + x0) * 4;
                for (int x = x0; x < x1; ++x, p += 4) {
                    for (int k = 0; k < 4; ++k) sum[k] += p[k];
                }
            }
            unsigned count = (unsigned)((y1 - y0) * (x1 - x0));
            for (int k = 0; k < 4; ++k) out[((size_t)Y * width + X) * 4 + k] = (char)(sum[k] / count);
        }
    }

    image.width = width;
    image.height = height;
    image.rgba = std::move(out);
}

bool decode_image(const std::string &data, Image &image, int max_width) {
    if (data.empty()) return false;
    int channels;
    unsigned char* pixels = stbi_load_from_memory((const unsigned char*)data.data(), (int)data.size(),
                                                  &image.width, &image.height, &channels, 4);
    if (!pixels) return false;
    image.rgba.assign((const char*)pixels, (size_t)image.width * image.height * 4);
    stbi_image_free(pixels);
    if (max_width > 0 && image.width > max_width) downscale(image, max_width);
    round_corners(image);
    return true;
}

static std::string base64(const std::string &in) {
    static const char* table = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((in.size() + 2) / 3 * 4);
    size_t i = 0;
    for (; i + 2 < in.size(); i += 3) {
        unsigned n = (unsigned char)in[i] << 16 | (unsigned char)in[i + 1] << 8 | (unsigned char)in[i + 2];
        out += table[n >> 18 & 63];
        out += table[n >> 12 & 63];
        out += table[n >> 6 & 63];
        out += table[n & 63];
    }
    if (i < in.size()) {
        unsigned n = (unsigned char)in[i] << 16;
        if (i + 1 < in.size()) n |= (unsigned char)in[i + 1] << 8;
        out += table[n >> 18 & 63];
        out += table[n >> 12 & 63];
        out += (i + 1 < in.size()) ? table[n >> 6 & 63] : '=';
        out += '=';
    }
    return out;
}

void kitty_print_image(const Image &image, int cols, int rows) {
    const std::string data = base64(image.rgba);
    const size_t chunk = 4096;
    std::string out;
    out.reserve(data.size() + (data.size() / chunk + 1) * 16 + 128);

    for (size_t i = 0; i < data.size(); i += chunk) {
        bool more = i + chunk < data.size();
        out += "\x1b_G";
        if (i == 0) {
            // a=T transmit+display, f=32 RGBA of size s x v, q=2 no replies, C=1 keep cursor
            out += "a=T,f=32,s=" + std::to_string(image.width) + ",v=" + std::to_string(image.height) +
                   ",q=2,C=1,c=" + std::to_string(cols) + ",r=" + std::to_string(rows) + ",";
        }
        out += more ? "m=1;" : "m=0;";
        out.append(data, i, chunk);
        out += "\x1b\\";
    }

    std::cout << out << std::flush;
}
