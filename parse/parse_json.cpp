#include "parse_json.hpp"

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

    if (root.isObject() && root["object"].asString() == "error") {
        std::cerr << "error: " << root["details"].asString() << std::endl;
        return false;
    }

    return true;
}

ScryfallCard parse_json(const std::string &raw) {
    Json::Value root;
    if (!parse_root(raw, root)) {
        return {};
    }

    if (root.isObject() && root["object"].asString() == "card") {
        return parse_card(root);
    }

    std::cerr << "error: unexpected response from Scryfall" << std::endl;
    return {};
}

std::vector<ScryfallCard> parse_multiple(const std::string &raw) {
    Json::Value root;
    if (!parse_root(raw, root)) {
        return {};
    }

    if (root.isObject() && root["object"].asString() == "list") {

        std::vector<ScryfallCard> card_list;
        const Json::Value &data = root["data"];

        for (const auto &cardJson : data) {
            card_list.push_back(parse_card(cardJson));
        }

        return card_list;
    }

    std::cerr << "error: unexpected response from Scryfall" << std::endl;
    return {};
}
