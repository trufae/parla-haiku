#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

enum class HistoryMove { Keep, Earlier, Later, Latest };

struct HistoryRange {
    std::size_t first;
    std::size_t end;
    bool foundTarget;
};

inline HistoryRange ConversationPage(const std::vector<uint32_t>& ids, uint32_t previousEnd,
    HistoryMove move, uint32_t target = 0)
{
    constexpr std::size_t pageSize = 100;
    constexpr std::size_t step = 80;
    auto anchor = std::find(ids.begin(),ids.end(),previousEnd);
    auto jump = target ? std::find(ids.begin(),ids.end(),target) : ids.end();
    const bool foundTarget = jump != ids.end();
    auto end = ids.size();
    if (foundTarget) end = std::min(ids.size(),std::size_t(jump - ids.begin()) + step);
    else if (move != HistoryMove::Latest && anchor != ids.end())
        end = std::size_t(anchor - ids.begin()) + 1;
    if (move == HistoryMove::Earlier && end > pageSize) end = std::max(pageSize,end - step);
    if (move == HistoryMove::Later) end = std::min(ids.size(),end + step);
    return {end > pageSize ? end - pageSize : 0,end,foundTarget};
}
