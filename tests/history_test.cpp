#include "ConversationHistory.h"
#include <iostream>
#include <numeric>

int main()
{
    std::vector<uint32_t> ids(460);
    std::iota(ids.begin(),ids.end(),10);
    auto latest = ConversationPage(ids,0,HistoryMove::Keep);
    auto earlier = ConversationPage(ids,0,HistoryMove::Earlier);
    auto jump = ConversationPage(ids,0,HistoryMove::Keep,201);
    const uint32_t endId = ids[jump.end - 1];
    ids.push_back(470);
    auto refreshed = ConversationPage(ids,endId,HistoryMove::Keep);
    auto later = ConversationPage(ids,endId,HistoryMove::Later);
    auto missing = ConversationPage(ids,endId,HistoryMove::Keep,999);
    auto empty = ConversationPage({},0,HistoryMove::Latest);
    auto first = ConversationPage(ids,ids[99],HistoryMove::Earlier);
    if (latest.first != 360 || latest.end != 460 || earlier.first != 280 || earlier.end != 380
        || !jump.foundTarget || jump.first != 171 || jump.end != 271
        || refreshed.first != jump.first || refreshed.end != jump.end || later.first != jump.first + 80
        || missing.foundTarget || missing.end != refreshed.end
        || empty.first || empty.end || first.first || first.end != 100) {
        std::cerr << "Unexpected conversation page\n";
        return 1;
    }
}
