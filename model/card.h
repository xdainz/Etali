#ifndef CARD_H
#define CARD_H

#include <string>
#include <vector>
#include <map>

struct CardFace {
    std::string name;
    std::string mana_cost;
    std::string type_line;
    std::string oracle_text;
    std::string flavor_text;
    std::string power;
    std::string toughness;
    std::string loyalty;
    std::map<std::string, std::string> image_uris;
};

struct ScryfallCard {
    std::string name;
    
    // Core Data
    std::string type_line;
    std::string oracle_text;
    std::string mana_cost;
    std::string flavor_text;
    std::string power;
    std::string toughness;
    std::string loyalty;
    std::vector<std::string> color_identity;
    
    // Imagery
    std::map<std::string, std::string> image_uris; // e.g., small, normal, png
    
    // Sets
    std::string set;
    std::string set_name;
    std::string collector_number;
    
    // Multi-faced cards
    std::vector<CardFace> card_faces;
};

#endif