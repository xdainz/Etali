#ifndef TERM_H
#define TERM_H

#include <string>

struct TermSize {
    int cols = 80;
    int rows = 24;
    int cell_w = 0; // cell size in pixels, 0 if unknown
    int cell_h = 0;
};

// Sets up the console: UTF-8 + escape sequences on Windows, ignore SIGPIPE elsewhere.
void term_init();
bool stdout_is_tty();
bool use_color();
TermSize term_size();

struct Image {
    int width = 0;
    int height = 0;
    std::string rgba; // 4 bytes per pixel
};

bool kitty_graphics_supported();
// Decodes JPEG/PNG data into RGBA pixels, with the card's rounded corners transparent.
// Images wider than `max_width` pixels are downscaled to it (0: keep the size).
bool decode_image(const std::string &data, Image &image, int max_width = 0);
// Draws an image at the cursor using the kitty graphics protocol, scaled to
// cols x rows cells. The cursor does not move.
void kitty_print_image(const Image &image, int cols, int rows);

#endif
