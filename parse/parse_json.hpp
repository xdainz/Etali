#ifndef PARSE_JSON_H 
#define PARSE_JSON_H 


#include <string>
#include <vector>
#include "../model/card.h"

ScryfallCard parse_json(const std::string &raw);
// Cards of a search results page. next_page is set to the URL of the
// following page, or "" if this is the last one (or on errors).
std::vector<ScryfallCard> parse_multiple(const std::string &raw, std::string &next_page);

#endif