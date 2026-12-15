#include "parse_json.hpp"

#include <iostream>
#include <memory>
#include <json/json.h>

// Drops terminal control characters (C0 except newline, DEL, C1) so API
// text can't inject escape sequences. Tabs become spaces.
static std::string sanitize(const std::string &s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        unsigned char c = s[i];
        unsigned char next = i + 1 < s.size() ? s[i + 1] : 0;
        if (c == '\t') {
            out += ' ';
        } else if (c == 0xC2 && next >= 0x80 && next <= 0x9F) {
            ++i;
        } else if ((c >= 0x20 && c != 0x7F) || c == '\n') {
            out += s[i];
        }
    }
    return out;
}

// Sanitized string member of v, or "" if missing or not a string
static std::string str(const Json::Value &v, const char *key) {
    const Json::Value &m = v[key];
    return m.isString() ? sanitize(m.asString()) : "";
}

// String members of the object v[key]; other members are skipped
static std::map<std::string, std::string> str_map(const Json::Value &v, const char *key) {
    std::map<std::string, std::string> out;
    const Json::Value &m = v[key];
    if (!m.isObject()) return out;
    for (const auto &name : m.getMemberNames()) {
        out[name] = str(m, name.c_str());
    }
    return out;
}

static CardFace parse_card_face(const Json::Value &f){
    CardFace face;
    if(!f.isObject()) return face;
    face.name = str(f, "name");
    face.mana_cost = str(f, "mana_cost");
    face.type_line = str(f, "type_line");
    face.oracle_text = str(f, "oracle_text");
    face.flavor_text = str(f, "flavor_text");
    face.power = str(f, "power");
    face.toughness = str(f, "toughness");
    face.loyalty = str(f, "loyalty");
    face.image_uris = str_map(f, "image_uris");
    return face;
}

static ScryfallCard parse_card(const Json::Value &v){
    ScryfallCard c;
    if(!v.isObject()) return c;
    c.name = str(v, "name");
    c.type_line = str(v, "type_line");
    c.oracle_text = str(v, "oracle_text");
    c.mana_cost = str(v, "mana_cost");
    c.flavor_text = str(v, "flavor_text");
    c.power = str(v, "power");
    c.toughness = str(v, "toughness");
    c.loyalty = str(v, "loyalty");
    c.set = str(v, "set");
    c.set_name = str(v, "set_name");
    c.collector_number = str(v, "collector_number");

    if(v["color_identity"].isArray()){
        for(const auto &ci : v["color_identity"]) if(ci.isString()) c.color_identity.push_back(ci.asString());
    }

    c.image_uris = str_map(v, "image_uris");

    if(v["card_faces"].isArray()){
        for(const auto &face : v["card_faces"]){
            c.card_faces.push_back(parse_card_face(face));
        }
    }

    return c;
}

// Parses raw JSON into root. Prints an error and returns false if the
// response is not valid JSON or is a Scryfall error object.
static bool parse_root(const std::string &raw, Json::Value &root) {
    Json::CharReaderBuilder b;
    std::string errs;
    std::unique_ptr<Json::CharReader> reader(b.newCharReader());
    bool ok =
        reader->parse(raw.c_str(), raw.c_str() + raw.size(), &root, &errs);

    if (!ok) {
        std::cerr << "error: unexpected response from Scryfall: " << errs << std::endl;
        return false;
    }

    if (root.isObject() && str(root, "object") == "error") {
        std::cerr << "error: " << str(root, "details") << std::endl;
        return false;
    }

    return true;
}

ScryfallCard parse_json(const std::string &raw) {
    Json::Value root;
    if (!parse_root(raw, root)) {
        return {};
    }

    if (root.isObject() && str(root, "object") == "card") {
        return parse_card(root);
    }

    std::cerr << "error: unexpected response from Scryfall" << std::endl;
    return {};
}

std::vector<ScryfallCard> parse_multiple(const std::string &raw, std::string &next_page) {
    next_page.clear();
    Json::Value root;
    if (!parse_root(raw, root)) {
        return {};
    }

    if (root.isObject() && str(root, "object") == "list" && root["data"].isArray()) {

        std::vector<ScryfallCard> card_list;
        const Json::Value &data = root["data"];

        for (const auto &cardJson : data) {
            card_list.push_back(parse_card(cardJson));
        }

        if (root["has_more"].isBool() && root["has_more"].asBool()) {
            next_page = str(root, "next_page");
        }

        return card_list;
    }

    std::cerr << "error: unexpected response from Scryfall" << std::endl;
    return {};
}
