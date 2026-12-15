#ifndef FETCH_H
#define FETCH_H

#include <functional>
#include <string>
#include <vector>
#include <curl/curl.h>

std::string fetch_random_commander();
std::string fetch_search(const std::string &search_terms);
void fetch_images(const std::vector<std::string> &urls,
                  const std::function<void(size_t, const std::string&)> &done);
// GitHub API response for Etali's latest release
std::string fetch_latest_release();
// Downloads a file, following redirects. False on network errors or non-200 responses.
bool download(const std::string &url, std::string &body);

#endif