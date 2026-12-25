#pragma once

// One thing asked of the network at a time: Windows' WinHTTP, libcurl on Linux.

#include <memory>
#include <optional>
#include <string>

namespace Lumen {

struct Fetched {
    int status = 0;     // HTTP's
    std::string body;
};

class Fetcher {
public:
    Fetcher();
    ~Fetcher();
    Fetcher(const Fetcher&) = delete;
    Fetcher& operator=(const Fetcher&) = delete;

    // None when nothing answered. It waits, some seconds at the most for each step. `bearer`: the Authorization's token, none when empty.
    std::optional<Fetched> Get(const std::string& url, const std::string& bearer = {});

private:
    struct Session;
    std::unique_ptr<Session> session_;
};

// Text in a query, percent encoded.
std::string QueryText(const std::string& text);

} // namespace Lumen
