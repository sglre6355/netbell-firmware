#pragma once

#include <algorithm>
#include <optional>
#include <span>
#include <string>

#include "core/text.h"

namespace netbell {

// A version is a fixed field in the image and one line in the update log.
// Do not read past a missing terminator or put a line break into the log.
inline std::optional<std::string> image_version(std::span<const char> field) {
    const auto end = std::ranges::find(field, '\0');
    if (end == field.end() || end == field.begin()) return std::nullopt;
    std::string version(field.begin(), end);
    if (!count_characters(version)) return std::nullopt;
    return version;
}

// Bound the number of requests even when a server keeps pointing back to itself.
// Check the transport again after each redirect, before opening the next connection.
template <class Client>
bool open_download(Client &client) {
    constexpr int kMaxRedirects = 5;
    for (int redirects = 0; redirects <= kMaxRedirects; ++redirects) {
        if (!client.https()) return false;
        const int status = client.open();
        if (status == 200) return true;
        if (status != 301 && status != 302 && status != 303 && status != 307 && status != 308) return false;
        if (redirects == kMaxRedirects || !client.redirect()) return false;
    }
    return false;
}

// A short read can be followed by more data. A timeout or EOF before the descriptor is a failed check.
template <class Read>
bool read_header(std::span<char> header, Read read) {
    while (!header.empty()) {
        const int received = read(header);
        if (received <= 0) return false;
        header = header.subspan(received);
    }
    return true;
}

}  // namespace netbell
