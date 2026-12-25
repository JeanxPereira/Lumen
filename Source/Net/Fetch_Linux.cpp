#include "Net/Fetch.h"

#include <curl/curl.h>

#include <cstddef>

namespace Lumen {

namespace {

constexpr long kWait = 5000, kWhole = 30000;     // milliseconds: to connect, and for all of it
constexpr std::size_t kMost = 32u << 20;

std::size_t Take(char* data, std::size_t size, std::size_t count, void* to) {
    std::string& body = *static_cast<std::string*>(to);
    if (body.size() + size * count > kMost) return 0;
    body.append(data, size * count);
    return size * count;
}

} // namespace

struct Fetcher::Session {
    CURL* handle = nullptr;
};

Fetcher::Fetcher() : session_(std::make_unique<Session>()) {
    static const CURLcode started = curl_global_init(CURL_GLOBAL_DEFAULT);
    if (started == CURLE_OK) session_->handle = curl_easy_init();
}

Fetcher::~Fetcher() {
    if (session_->handle != nullptr) curl_easy_cleanup(session_->handle);
}

std::optional<Fetched> Fetcher::Get(const std::string& url, const std::string& bearer) {
    CURL* const handle = session_->handle;
    if (handle == nullptr) return std::nullopt;
    curl_easy_reset(handle);   // its connections stay
    Fetched fetched;
    curl_easy_setopt(handle, CURLOPT_URL, url.c_str());
    curl_easy_setopt(handle, CURLOPT_USERAGENT, "Lumen");
    curl_easy_setopt(handle, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(handle, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(handle, CURLOPT_ACCEPT_ENCODING, "");
    curl_easy_setopt(handle, CURLOPT_CONNECTTIMEOUT_MS, kWait);
    curl_easy_setopt(handle, CURLOPT_TIMEOUT_MS, kWhole);
    curl_easy_setopt(handle, CURLOPT_WRITEFUNCTION, &Take);
    curl_easy_setopt(handle, CURLOPT_WRITEDATA, &fetched.body);
    curl_slist* const headers = bearer.empty() ? nullptr : curl_slist_append(nullptr, ("Authorization: Bearer " + bearer).c_str());
    curl_easy_setopt(handle, CURLOPT_HTTPHEADER, headers);
    const CURLcode done = curl_easy_perform(handle);
    curl_slist_free_all(headers);
    if (done != CURLE_OK) return std::nullopt;
    long status = 0;
    curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &status);
    fetched.status = static_cast<int>(status);
    return fetched;
}

} // namespace Lumen
