#include "fetch.hpp"

#include <cstdio>

const std::string BASE_URL = "https://api.scryfall.com/cards/";
const std::string USER_AGENT = "Etali/"+ VERSION;

// Overridable at build time for testing the updater against a local server
#ifndef ETALI_RELEASES_API
#define ETALI_RELEASES_API "https://api.github.com/repos/xdainz/Etali/releases/latest"
#endif

static size_t write_callback(void *contents, size_t size, size_t nmemb, void *userp){
    size_t real_size = size * nmemb;
    std::string *buf = static_cast<std::string*>(userp);
    buf->append(static_cast<char*>(contents), real_size);
    return real_size;
}

// Options shared by every request
static void set_common_options(CURL *curl){
    curl_easy_setopt(curl, CURLOPT_USERAGENT, USER_AGENT.c_str());
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
#ifndef _WIN32
    // Release binaries bundle their own OpenSSL, which doesn't know where this
    // system keeps its CA certificates: use the first bundle that exists.
    static const char *ca_bundle = [](){
        const char *paths[] = {
            "/etc/ssl/certs/ca-certificates.crt",                // Debian, Ubuntu, Arch, Fedora
            "/etc/pki/tls/certs/ca-bundle.crt",                  // older Fedora/RHEL
            "/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem", // RHEL/CentOS
            "/etc/ssl/ca-bundle.pem",                            // openSUSE
            "/etc/ssl/cert.pem",                                 // macOS, Alpine
        };
        for(const char *path : paths){
            if(FILE *f = fopen(path, "r")){
                fclose(f);
                return path;
            }
        }
        return (const char*)nullptr;
    }();
    if(ca_bundle) curl_easy_setopt(curl, CURLOPT_CAINFO, ca_bundle);
#endif
}

// Performs a GET request. Scryfall error responses (404, 429, ...) are JSON
// bodies and are returned as-is; only network failures become "ERROR:" strings.
static std::string fetch(const std::string &url){
    CURL* curl = curl_easy_init();
    if(!curl){
        return "ERROR: could not initialize curl";
    }

    struct curl_slist *headers = NULL;
    headers = curl_slist_append(headers, "Accept: application/json");

    std::string response_body;
    set_common_options(curl);
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_callback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response_body);

    CURLcode res = curl_easy_perform(curl);

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if(res != CURLE_OK){
        return std::string("ERROR: ") + curl_easy_strerror(res);
    }

    return response_body;
}

std::string fetch_search(const std::string &query){
    return fetch(BASE_URL + "search?q=" + query);
}

std::string fetch_random_commander(){
    return fetch(BASE_URL + "random?q=is%3Acommander");
}

std::string fetch_latest_release(){
    return fetch(ETALI_RELEASES_API);
}

bool download(const std::string &url, std::string &body){
    CURL *curl = curl_easy_init();
    if(!curl) return false;

    set_common_options(curl);
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_callback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &body);
    // no total timeout for big files, but give up if it stalls for 30s
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1L);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 30L);

    CURLcode res = curl_easy_perform(curl);
    long status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    curl_easy_cleanup(curl);

    return res == CURLE_OK && status == 200;
}

// Downloads all images in parallel (multiplexed over one HTTP/2 connection).
// Failed downloads are returned as empty strings.
std::vector<std::string> fetch_images(const std::vector<std::string> &urls){
    std::vector<std::string> bodies(urls.size());
    std::vector<CURL*> handles;
    CURLM *multi = curl_multi_init();
    if(!multi) return bodies;

    for(size_t i = 0; i < urls.size(); ++i){
        if(urls[i].empty()) continue;
        CURL *curl = curl_easy_init();
        if(!curl) continue;
        set_common_options(curl);
        curl_easy_setopt(curl, CURLOPT_URL, urls[i].c_str());
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_callback);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &bodies[i]);
        curl_easy_setopt(curl, CURLOPT_PRIVATE, (void*)i);
        curl_multi_add_handle(multi, curl);
        handles.push_back(curl);
    }

    int running = 0;
    do {
        curl_multi_perform(multi, &running);
        if(running) curl_multi_poll(multi, NULL, 0, 1000, NULL);
    } while(running);

    CURLMsg *msg;
    int remaining;
    while((msg = curl_multi_info_read(multi, &remaining))){
        if(msg->msg != CURLMSG_DONE) continue;
        void *index;
        long status = 0;
        curl_easy_getinfo(msg->easy_handle, CURLINFO_PRIVATE, &index);
        curl_easy_getinfo(msg->easy_handle, CURLINFO_RESPONSE_CODE, &status);
        if(msg->data.result != CURLE_OK || status != 200){
            bodies[(size_t)index].clear();
        }
    }

    for(CURL *curl : handles){
        curl_multi_remove_handle(multi, curl);
        curl_easy_cleanup(curl);
    }
    curl_multi_cleanup(multi);
    return bodies;
}
