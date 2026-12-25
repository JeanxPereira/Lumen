#include "Net/Fetch.h"

#include <windows.h>
#include <winhttp.h>

#include <algorithm>
#include <cstddef>

namespace Lumen {

namespace {

constexpr int kWait = 5000;                      // milliseconds, for each step
constexpr std::size_t kMost = 32u << 20;

struct Closer {
    void operator()(HINTERNET handle) const { WinHttpCloseHandle(handle); }
};
using Handle = std::unique_ptr<void, Closer>;

std::wstring Wide(const std::string& text) {
    std::wstring wide(static_cast<std::size_t>(MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), static_cast<int>(wide.size()));
    return wide;
}

} // namespace

struct Fetcher::Session {
    Handle handle;
};

Fetcher::Fetcher() : session_(std::make_unique<Session>()) {
    session_->handle.reset(WinHttpOpen(L"Lumen", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session_->handle) return;
    WinHttpSetTimeouts(session_->handle.get(), kWait, kWait, kWait, kWait);
    DWORD packed = WINHTTP_DECOMPRESSION_FLAG_ALL;
    WinHttpSetOption(session_->handle.get(), WINHTTP_OPTION_DECOMPRESSION, &packed, sizeof packed);
}

Fetcher::~Fetcher() = default;

std::optional<Fetched> Fetcher::Get(const std::string& url, const std::string& bearer) {
    if (!session_->handle) return std::nullopt;
    const std::wstring address = Wide(url);
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof parts;
    parts.dwHostNameLength = parts.dwUrlPathLength = parts.dwExtraInfoLength = static_cast<DWORD>(-1);
    if (!WinHttpCrackUrl(address.c_str(), 0, 0, &parts)) return std::nullopt;
    const std::wstring host(parts.lpszHostName, parts.dwHostNameLength);
    const std::wstring path(parts.lpszUrlPath, parts.dwUrlPathLength + parts.dwExtraInfoLength);
    const Handle connection(WinHttpConnect(session_->handle.get(), host.c_str(), parts.nPort, 0));
    if (!connection) return std::nullopt;
    const Handle request(WinHttpOpenRequest(connection.get(), L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                            parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0));
    if (!request) return std::nullopt;
    const std::wstring header = bearer.empty() ? std::wstring() : L"Authorization: Bearer " + Wide(bearer);
    if (!WinHttpSendRequest(request.get(), header.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : header.c_str(), static_cast<DWORD>(header.size()), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.get(), nullptr))
        return std::nullopt;
    DWORD status = 0, size = sizeof status;
    if (!WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX)) return std::nullopt;
    Fetched fetched{static_cast<int>(status), {}};
    while (true) {
        DWORD ready = 0, read = 0;
        if (!WinHttpQueryDataAvailable(request.get(), &ready)) return std::nullopt;
        if (ready == 0) return fetched;
        const std::size_t at = fetched.body.size();
        if (at + ready > kMost) return std::nullopt;
        fetched.body.resize(at + ready);
        if (!WinHttpReadData(request.get(), fetched.body.data() + at, ready, &read)) return std::nullopt;
        fetched.body.resize(at + read);
        if (read == 0) return fetched;
    }
}

} // namespace Lumen
