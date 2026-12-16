#pragma once

#include <algorithm>
#include <charconv>
#include <string_view>
#include <utility>
#include <vector>

struct InvitationQr {
    int size = 0;
    std::vector<std::pair<int,int>> modules;
};

// Chatmail's create_qr_svg returns one unit-square path for the QR modules.
// Draw those modules directly so invitations work without an SVG translator.
inline InvitationQr ReadInvitationQr(std::string_view svg)
{
    const auto path = svg.find("<path ");
    const auto close = svg.find('>',path);
    if (path == svg.npos || close == svg.npos) return {};
    auto attributes = svg.substr(path,close - path);
    const auto start = attributes.find(" d=\"");
    if (start == attributes.npos) return {};
    attributes.remove_prefix(start + 4);
    const auto end = attributes.find('"');
    if (end == attributes.npos) return {};
    auto modules = attributes.substr(0,end);
    InvitationQr qr;
    int width = 0, height = 0;
    auto read = [&modules](char delimiter, int& number) {
        if (modules.empty()) return false;
        const char* end = modules.data() + modules.size();
        auto result = std::from_chars(modules.data(),end,number);
        if (result.ec != std::errc() || result.ptr == end || *result.ptr != delimiter || number < 0 || number >= 177)
            return false;
        modules.remove_prefix(result.ptr + 1 - modules.data());
        return true;
    };
    while (!modules.empty()) {
        if (modules.front() != 'M') return {};
        modules.remove_prefix(1);
        int x, y;
        if (!read(',',x) || !read('h',y) || modules.substr(0,7) != "1v1h-1z") return {};
        modules.remove_prefix(7);
        if (qr.modules.size() >= 177 * 177) return {};
        qr.modules.emplace_back(x,y);
        width = std::max(width,x + 1); height = std::max(height,y + 1);
    }
    if (width != height || width < 21 || (width - 21) % 4) return {};
    qr.size = width;
    return qr;
}
