#ifndef FETCH_H
#define FETCH_H

#include <functional>
#include <string>
#include <vector>
#include <curl/curl.h>

struct Response {
    std::string body;
    std::string error; // network error message, empty on success
};

Response fetch_random_commander();
Response fetch_search(const std::string &search_terms);
// A URL under https://api.scryfall.com/, e.g. a search's next_page. Other URLs are refused.
Response fetch_scryfall(const std::string &url);
void fetch_images(const std::vector<std::string> &urls,
                  const std::function<void(size_t, const std::string&)> &done);
// GitHub API response for Etali's latest release
Response fetch_latest_release();
// Downloads a file, following redirects. False on network errors or non-200 responses.
bool download(const std::string &url, std::string &body);

#endif
