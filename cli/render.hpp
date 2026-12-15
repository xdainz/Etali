#ifndef RENDER_H
#define RENDER_H

#include <string>
#include <vector>
#include "../model/card.h"

// Renders a card as a box `width` columns wide, one string per line.
// With `color`, mana symbols and borders use ANSI colors.
std::vector<std::string> render_card(const ScryfallCard &card, int width, bool color);

#endif
