#ifndef FETCH_H
#define FETCH_H

#include <string>
#include <vector>
#include <curl/curl.h>
#include "../cli/help.hpp"

std::string fetch_random_commander();
std::string fetch_search(const std::string &search_terms);
std::vector<std::string> fetch_images(const std::vector<std::string> &urls);
// GitHub API response for Etali's latest release
std::string fetch_latest_release();
// Downloads a file, following redirects. False on network errors or non-200 responses.
bool download(const std::string &url, std::string &body);

#endif