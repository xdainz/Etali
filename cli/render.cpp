#include "render.hpp"

#include <algorithm>
#include <sstream>

namespace {

struct Section {
    std::string name, mana_cost, type_line, oracle_text, flavor_text, stats;
};

std::string make_stats(const std::string &power, const std::string &toughness, const std::string &loyalty) {
    if (!power.empty() || !toughness.empty()) return power + "/" + toughness;
    if (!loyalty.empty()) return "Loyalty: " + loyalty;
    return "";
}

// Column width of a UTF-8 string (card text has no wide characters)
int display_width(const std::string &s) {
    int width = 0;
    for (unsigned char c : s) {
        if ((c & 0xC0) != 0x80) ++width;
    }
    return width;
}

// Byte offset where column `cols` of a UTF-8 string starts (s.size() if it's shorter)
size_t byte_offset(const std::string &s, int cols) {
    for (size_t i = 0; i < s.size(); ++i) {
        if ((static_cast<unsigned char>(s[i]) & 0xC0) != 0x80 && cols-- == 0) return i;
    }
    return s.size();
}

std::string repeat(const std::string &s, int n) {
    std::string out;
    for (int i = 0; i < n; ++i) out += s;
    return out;
}

// 256-color palette code for a mana color letter
int mana_color(char c) {
    switch (c) {
        case 'W': return 229;
        case 'U': return 39;
        case 'B': return 141;
        case 'R': return 203;
        case 'G': return 71;
        default:  return 250;
    }
}

std::vector<std::string> wrap(const std::string &text, int width) {
    std::vector<std::string> lines;
    std::istringstream paragraphs(text);
    std::string paragraph;

    while (std::getline(paragraphs, paragraph)) {
        std::istringstream words(paragraph);
        std::string word, line;
        while (words >> word) {
            if (!line.empty() && display_width(line) + 1 + display_width(word) > width) {
                lines.push_back(line);
                line.clear();
            }
            // a word wider than the line is split into line-sized pieces
            while (width > 0 && display_width(word) > width) {
                size_t cut = byte_offset(word, width);
                lines.push_back(word.substr(0, cut));
                word.erase(0, cut);
            }
            line += (line.empty() ? "" : " ") + word;
        }
        lines.push_back(line);
    }
    return lines;
}

class Box {
public:
    Box(int box_width, bool use_color, int border_color)
        : width(box_width), color(use_color), border_sgr("38;5;" + std::to_string(border_color)) {}

    std::vector<std::string> lines;

    std::string paint(const std::string &s, const std::string &sgr) const {
        return color ? "\x1b[" + sgr + "m" + s + "\x1b[0m" : s;
    }

    std::string symbols(const std::string &text) const {
        std::string out;
        size_t i = 0;
        while (i < text.size()) {
            size_t end = text[i] == '{' ? text.find('}', i) : std::string::npos;
            if (end != std::string::npos) {
                out += paint(text.substr(i, end - i + 1), "1;38;5;" + std::to_string(mana_color(text[i + 1])));
                i = end + 1;
            } else {
                out += text[i++];
            }
        }
        return out;
    }

    // ╭─ Name ──────── {2}{R} ─╮
    void title(const std::string &left, const std::string &right, const std::string &name, const std::string &cost) {
        int cost_width = cost.empty() ? 0 : display_width(cost) + 2;
        // names too long for the box are cut with "…", keeping at least one ─ of fill
        int max_name = std::max(1, width - 7 - cost_width);
        std::string shown = display_width(name) > max_name
                                ? name.substr(0, byte_offset(name, max_name - 1)) + "…"
                                : name;
        int fill = std::max(1, width - 6 - display_width(shown) - cost_width);
        std::string line = paint(left + "─ ", border_sgr) + paint(shown, "1") +
                           paint(" " + repeat("─", fill), border_sgr);
        if (!cost.empty()) line += " " + symbols(cost) + " ";
        lines.push_back(line + paint("─" + right, border_sgr));
    }

    void rule(const std::string &left, const std::string &right) {
        lines.push_back(paint(left + repeat("─", width - 2) + right, border_sgr));
    }

    // `styled` is `plain` with escape codes added
    void row(const std::string &plain, const std::string &styled, bool align_right = false) {
        int pad = std::max(0, width - 4 - display_width(plain));
        std::string content = align_right ? std::string(pad, ' ') + styled : styled + std::string(pad, ' ');
        lines.push_back(paint("│", border_sgr) + " " + content + " " + paint("│", border_sgr));
    }

    void text(const std::string &text, const std::string &sgr = "") {
        for (const auto &line : wrap(text, width - 4)) {
            row(line, sgr.empty() ? symbols(line) : paint(line, sgr));
        }
    }

private:
    int width;
    bool color;
    std::string border_sgr;
};

} // namespace

std::vector<std::string> render_card(const ScryfallCard &card, int width, bool color) {
    std::vector<Section> sections;
    if (card.card_faces.empty()) {
        sections.push_back({card.name, card.mana_cost, card.type_line, card.oracle_text, card.flavor_text,
                            make_stats(card.power, card.toughness, card.loyalty)});
    } else {
        for (const auto &face : card.card_faces) {
            sections.push_back({face.name, face.mana_cost, face.type_line, face.oracle_text, face.flavor_text,
                                make_stats(face.power, face.toughness, face.loyalty)});
        }
    }

    // border: mono-colored cards get their color, multicolor gold, colorless gray
    int border = card.color_identity.empty()      ? 244
                 : card.color_identity.size() > 1 ? 178
                                                  : mana_color(card.color_identity[0][0]);
    Box box(width, color, border);

    for (size_t i = 0; i < sections.size(); ++i) {
        const Section &s = sections[i];
        if (i == 0) {
            box.title("╭", "╮", s.name, s.mana_cost);
        } else {
            box.title("├", "┤", s.name, s.mana_cost);
        }
        if (!s.type_line.empty()) box.text(s.type_line);
        if (!s.oracle_text.empty() || !s.flavor_text.empty() || !s.stats.empty()) {
            box.rule("├", "┤");
        }
        if (!s.oracle_text.empty()) box.text(s.oracle_text);
        if (!s.oracle_text.empty() && !s.flavor_text.empty()) box.row("", "");
        if (!s.flavor_text.empty()) box.text(s.flavor_text, "3;2");
        if (!s.stats.empty()) box.row(s.stats, box.paint(s.stats, "1"), true);
    }

    std::string set_code = card.set;
    std::transform(set_code.begin(), set_code.end(), set_code.begin(), ::toupper);
    std::string set_info = card.set_name + " (" + set_code + ") #" + card.collector_number;
    box.rule("├", "┤");
    box.row(set_info, box.paint(set_info, "2"));
    box.rule("╰", "╯");

    return box.lines;
}
