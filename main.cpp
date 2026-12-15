#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <thread>
#include "fetch/fetch.hpp"
#include "parse/parse_json.hpp"
#include "cli/help.hpp"
#include "cli/render.hpp"
#include "cli/term.hpp"
#include "cli/update.hpp"

#ifdef _WIN32
#define popen _popen
#define pclose _pclose
// no default pager: `more` garbles colors and box drawing, and the terminal has scrollback
const char* DEFAULT_PAGER = nullptr;
#else
#include <sys/wait.h>
const char* DEFAULT_PAGER = "less";
#endif

// Width of the card image, in terminal columns
const int IMAGE_COLS = 30;
const int MAX_BOX_WIDTH = 70;
// Searches with more results than this are paged as text, without images
const size_t MAX_SEARCH_IMAGES = 10;


void print_version() {
    std::cout << "Etali v" << VERSION << std::endl;
}

// Shows long output through $PAGER (or less). Prints directly when stdout is
// not a terminal, when there's no pager (Windows without $PAGER), or when the
// pager can't be started.
void show_paged(const std::string &data) {
    const char* env_pager = std::getenv("PAGER");
    const char* pager = (env_pager && *env_pager) ? env_pager : DEFAULT_PAGER;

    if (!stdout_is_tty() || !pager) {
        std::cout << data;
        return;
    }

#ifndef _WIN32
    // like git: -F exit if it fits on one screen, -R keep colors, -X don't clear the screen
    setenv("LESS", "FRX", 0);
#endif

    FILE* p = popen(pager, "w");
    if (!p) {
        std::cout << data;
        return;
    }

    fputs(data.c_str(), p);
    int status = pclose(p);

#ifndef _WIN32
    // 127: the shell couldn't find the pager command
    if (WIFEXITED(status) && WEXITSTATUS(status) == 127) {
        std::cout << data;
    }
#else
    (void)status;
#endif
}

bool is_fetch_error(const Response &response) {
    if (!response.error.empty()) {
        std::cerr << "error: network request failed: " << response.error << std::endl;
        return true;
    }
    return false;
}

int box_width(int available) {
    return std::max(30, std::min(MAX_BOX_WIDTH, available));
}

// Image URL of the card (front face for double-faced cards), or "" if unavailable
std::string image_url(const ScryfallCard &card, const std::string &size) {
    const auto *uris = &card.image_uris;
    if (uris->empty() && !card.card_faces.empty()) uris = &card.card_faces[0].image_uris;
    auto url = uris->find(size);
    return url == uris->end() ? "" : url->second;
}

// Downloads and decodes the images of all cards in parallel. Cards whose image
// couldn't be loaded get an empty Image.
std::vector<Image> load_images(const std::vector<ScryfallCard> &cards) {
    // JPEGs are ~10x smaller than Scryfall's PNGs. "normal" is 488px wide,
    // use "large" (672px) when the image covers more pixels than that.
    int width = term_size().cell_w * IMAGE_COLS;
    std::string size = width > 488 ? "large" : "normal";

    std::vector<std::string> urls;
    for (const auto &card : cards) urls.push_back(image_url(card, size));
    // decode each image as soon as it arrives, while the others download
    std::vector<Image> images(cards.size());
    fetch_images(urls, [&](size_t i, const std::string &data) { decode_image(data, images[i], width); });
    return images;
}

// Prints the card box, with the card image to its left (or above it, when
// the terminal is too narrow). Text only if `image` is empty.
void print_card(const ScryfallCard &card, const Image &image) {
    TermSize term = term_size();
    int img_w = image.width, img_h = image.height;

    if (img_w == 0) {
        for (const auto &line : render_card(card, box_width(term.cols), use_color())) {
            std::cout << line << '\n';
        }
        return;
    }

    // rows needed to keep the image's aspect ratio (assume 1:2 cells if unknown)
    int cell_w = term.cell_w > 0 ? term.cell_w : 1;
    int cell_h = term.cell_h > 0 ? term.cell_h : 2;
    long long rows = (long long)IMAGE_COLS * cell_w * img_h / ((long long)img_w * cell_h) + 1;
    // don't let images with an extreme aspect ratio take thousands of rows
    int img_rows = (int)std::min(rows, 4LL * IMAGE_COLS);

    int available = term.cols - IMAGE_COLS - 2;
    bool side_by_side = available >= 40;
    std::vector<std::string> lines = render_card(card, box_width(side_by_side ? available : term.cols), use_color());

    // reserve the rows first so scrolling doesn't happen while the image is drawn
    int height = side_by_side ? std::max(img_rows, (int)lines.size()) : img_rows;
    std::cout << std::string(height, '\n') << "\x1b[" << height << "A";
    kitty_print_image(image, IMAGE_COLS, img_rows);

    if (side_by_side) {
        for (const auto &line : lines) {
            std::cout << "\x1b[" << IMAGE_COLS + 2 << "C" << line << '\n';
        }
        std::cout << std::string(height - lines.size(), '\n');
    } else {
        std::cout << std::string(height, '\n');
        for (const auto &line : lines) std::cout << line << '\n';
    }
    std::cout << std::flush;
}

int print_random_commander(bool images) {
    Response response = fetch_random_commander();
    if (is_fetch_error(response)) return 1;

    ScryfallCard card_object = parse_json(response.body);
    if (card_object.name.empty()) return 1;

    print_card(card_object, images ? load_images({card_object})[0] : Image{});
    return 0;
}

// Scryfall pages have 175 cards: show at most 1750 results
const int MAX_SEARCH_PAGES = 10;

int print_search(std::string query, bool images) {
    Response response = fetch_search(query);
    if (is_fetch_error(response)) return 1;

    std::string next_page;
    std::vector<ScryfallCard> card_list = parse_multiple(response.body, next_page);
    if (card_list.empty()) return 1;

    for (int page = 1; !next_page.empty(); ++page) {
        if (page == MAX_SEARCH_PAGES) {
            std::cerr << "note: too many results, showing the first " << card_list.size() << std::endl;
            break;
        }
        // Scryfall asks for 50-100 ms between requests
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        std::vector<ScryfallCard> more;
        response = fetch_scryfall(next_page);
        if (!is_fetch_error(response)) more = parse_multiple(response.body, next_page);
        if (more.empty()) {
            std::cerr << "warning: could not load all results, showing the first " << card_list.size() << std::endl;
            break;
        }
        card_list.insert(card_list.end(), more.begin(), more.end());
    }

    // a few results: print them with images
    if (images && card_list.size() <= MAX_SEARCH_IMAGES) {
        std::vector<Image> card_images = load_images(card_list);
        for (size_t i = 0; i < card_list.size(); ++i) {
            print_card(card_list[i], card_images[i]);
            std::cout << '\n';
        }
        return 0;
    }

    std::string output;
    int width = box_width(term_size().cols);
    for (const auto& card: card_list){
        for (const auto &line : render_card(card, width, use_color())) {
            output += line + "\n";
        }
        output += "\n";
    }

    show_paged(output);
    return 0;
}

std::string clean_search(const std::string &query){
    std::string cleaned_query;

    for (unsigned char c : query){
       if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~' || c == ':'){
        cleaned_query += c;
       } else {
        char hex[4];
        snprintf(hex, sizeof(hex), "%%%02X", c);
        cleaned_query += hex;
       } 
    }
    
    return cleaned_query;
}

int main(int argc, char* argv[]) {
    curl_global_init(CURL_GLOBAL_DEFAULT);
    term_init();
    remove_old_binary();

    bool images = true;
    std::vector<std::string> args;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--no-images") {
            images = false;
        } else {
            args.push_back(arg);
        }
    }
    images = images && stdout_is_tty() && kitty_graphics_supported();

    if (args.empty()){
        return print_random_commander(images);
    }
    
    std::string command = args[0];
    
    if (command == "-h" || command == "--help"){
        print_help();
        return 0;

    } else if (command == "-v" || command == "--version"){
        print_version();
        return 0;

    } else if (command == "-u" || command == "--update"){
        return self_update();

    } else if(command == "-s" || command == "--search"){
        if (args.size() < 2){
            std::cerr << "error: missing args" << std::endl << "  try: etali --help" << std::endl;
            return 1;
        } else if (args.size() > 2){
            std::cerr << "error: too many args" << std::endl << "  usage: use quotes when your query has many args" << std::endl;
            return 1;
        } else {
            return print_search(clean_search(args[1]), images);
        }

    } else {
        std::cerr << "error: invalid option '"<< command << "'" << std::endl;
        return 1;
    }
    
}
