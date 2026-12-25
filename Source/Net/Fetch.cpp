#include "Net/Fetch.h"

namespace Lumen {

std::string QueryText(const std::string& text) {
    constexpr char kFigures[] = "0123456789ABCDEF";
    std::string query;
    for (const char c : text) {
        const auto byte = static_cast<unsigned char>(c);
        if ((byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') || (byte >= '0' && byte <= '9') || byte == '-' || byte == '_' || byte == '.' || byte == '~') query += c;
        else query += '%', query += kFigures[byte >> 4], query += kFigures[byte & 15];
    }
    return query;
}

} // namespace Lumen
