#ifndef PARSE_JSON_H 
#define PARSE_JSON_H 


#include <string>
#include <vector>
#include "../model/card.h"

ScryfallCard parse_json(const std::string &raw);
std::vector<ScryfallCard> parse_multiple(const std::string &raw);

#endif