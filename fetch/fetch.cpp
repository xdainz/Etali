#include "fetch.hpp"

#include <cstdio>
#include <cstdlib>

const std::string BASE_URL = "https://api.scryfall.com/cards/";
static const char *USER_AGENT = "Etali/" ETALI_VERSION;

// Overridable at build time for testing the updater against a local server,
// which may be plain http. Otherwise only https is allowed, redirects included.
#ifndef ETALI_RELEASES_API
#define ETALI_RELEASES_API "https://api.github.com/repos/xdainz/Etali/releases/latest"
#define ETALI_PROTOCOLS "https"
#define ETALI_PROTOCOL_BITS CURLPROTO_HTTPS
#else
#define ETALI_PROTOCOLS "http,https"
#define ETALI_PROTOCOL_BITS (CURLPROTO_HTTP | CURLPROTO_HTTPS)
#endif

static size_t write_callback(void *contents, size_t size, size_t nmemb, void *userp){
    size_t real_size = size * nmemb;
    std::string *buf = static_cast<std::string*>(userp);
    buf->append(static_cast<char*>(contents), real_size);
    return real_size;
}

// Options shared by every request
static void set_common_options(CURL *curl){
    curl_easy_setopt(curl, CURLOPT_USERAGENT, USER_AGENT);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);
#if LIBCURL_VERSION_NUM >= 0x075500
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, ETALI_PROTOCOLS);
    curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, ETALI_PROTOCOLS);
#else
    // libcurl < 7.85 (e.g. Ubuntu 22.04) only has the older bitmask options
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS, (long)ETALI_PROTOCOL_BITS);
    curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS, (long)ETALI_PROTOCOL_BITS);
#endif
    // CA certificates: libcurl doesn't read SSL_CERT_FILE / CURL_CA_BUNDLE
    // itself, so honor them here. Otherwise, release binaries for Linux & co
    // bundle their own OpenSSL, which doesn't know where this system keeps its
    // CA certificates: use the first bundle that exists. Windows (Schannel) and
    // macOS (SecTrust) use the OS store, which setting a CA file would disable.
    static const char *ca_bundle = [](){
        for(const char *var : {"SSL_CERT_FILE", "CURL_CA_BUNDLE"}){
            const char *path = getenv(var);
            if(path && *path) return path;
        }
#if !defined(_WIN32) && !defined(__APPLE__)
        const char *paths[] = {
            "/etc/ssl/certs/ca-certificates.crt",                // Debian, Ubuntu, Arch, Fedora
            "/etc/pki/tls/certs/ca-bundle.crt",                  // older Fedora/RHEL
            "/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem", // RHEL/CentOS
            "/etc/ssl/ca-bundle.pem",                            // openSUSE
            "/etc/ssl/cert.pem",                                 // Alpine
        };
        for(const char *path : paths){
            if(FILE *f = fopen(path, "r")){
                fclose(f);
                return path;
            }
        }
#endif
        return (const char*)nullptr;
    }();
    if(ca_bundle) curl_easy_setopt(curl, CURLOPT_CAINFO, ca_bundle);
}

// Performs a GET request. Scryfall error responses (404, 429, ...) are JSON
// bodies and are returned as-is; only network failures set the error.
static Response fetch(const std::string &url){
    CURL* curl = curl_easy_init();
    if(!curl){
        return {"", "could not initialize curl"};
    }

    struct curl_slist *headers = NULL;
    headers = curl_slist_append(headers, "Accept: application/json");

    std::string response_body;
    set_common_options(curl);
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);
    curl_easy_setopt(curl, CURLOPT_MAXFILESIZE_LARGE, (curl_off_t)32 << 20);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_callback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response_body);

    CURLcode res = curl_easy_perform(curl);

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if(res != CURLE_OK){
        return {"", curl_easy_strerror(res)};
    }

    return {response_body, ""};
}

Response fetch_search(const std::string &query){
    return fetch(BASE_URL + "search?q=" + query);
}

Response fetch_scryfall(const std::string &url){
    if(url.rfind("https://api.scryfall.com/", 0) != 0){
        return {"", "refusing to fetch a URL outside Scryfall's API"};
    }
    return fetch(url);
}

Response fetch_random_commander(){
    return fetch(BASE_URL + "random?q=is%3Acommander");
}

Response fetch_latest_release(){
    return fetch(ETALI_RELEASES_API);
}

bool download(const std::string &url, std::string &body){
    CURL *curl = curl_easy_init();
    if(!curl) return false;

    set_common_options(curl);
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_callback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &body);
    curl_easy_setopt(curl, CURLOPT_MAXFILESIZE_LARGE, (curl_off_t)64 << 20);
    // no total timeout for big files, but give up if it stalls for 30s
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1L);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 30L);

    CURLcode res = curl_easy_perform(curl);
    long status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    curl_easy_cleanup(curl);

    return res == CURLE_OK && status == 200;
}

// Downloads all images in parallel, calling done(i, body) for urls[i] as soon
// as it finishes. Failed downloads are passed as empty strings.
void fetch_images(const std::vector<std::string> &urls,
                  const std::function<void(size_t, const std::string&)> &done){
    std::vector<std::string> bodies(urls.size());
    std::vector<CURL*> handles;
    CURLM *multi = curl_multi_init();
    if(!multi) return;

    for(size_t i = 0; i < urls.size(); ++i){
        if(urls[i].empty()) continue;
        CURL *curl = curl_easy_init();
        if(!curl) continue;
        set_common_options(curl);
        curl_easy_setopt(curl, CURLOPT_URL, urls[i].c_str());
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);
        curl_easy_setopt(curl, CURLOPT_MAXFILESIZE_LARGE, (curl_off_t)16 << 20);
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_callback);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &bodies[i]);
        curl_easy_setopt(curl, CURLOPT_PRIVATE, (void*)i);
        curl_multi_add_handle(multi, curl);
        handles.push_back(curl);
    }

    int running = 0;
    do {
        curl_multi_perform(multi, &running);

        CURLMsg *msg;
        int remaining;
        while((msg = curl_multi_info_read(multi, &remaining))){
            if(msg->msg != CURLMSG_DONE) continue;
            void *index;
            long status = 0;
            curl_easy_getinfo(msg->easy_handle, CURLINFO_PRIVATE, &index);
            curl_easy_getinfo(msg->easy_handle, CURLINFO_RESPONSE_CODE, &status);
            std::string &body = bodies[(size_t)index];
            if(msg->data.result != CURLE_OK || status != 200) body.clear();
            done((size_t)index, body);
        }

        if(running) curl_multi_poll(multi, NULL, 0, 1000, NULL);
    } while(running);

    for(CURL *curl : handles){
        curl_multi_remove_handle(multi, curl);
        curl_easy_cleanup(curl);
    }
    curl_multi_cleanup(multi);
}
