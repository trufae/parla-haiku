#include "ChatPoll.h"
#include <algorithm>

namespace {
std::string Text(const Json& data, const char* key) {
    auto it = data.find(key);
    return it != data.end() && it->is_string() ? it->get<std::string>() : "";
}
bool Flag(const Json& data, const char* key, bool fallback = false) {
    auto it = data.find(key);
    return it != data.end() && it->is_boolean() ? it->get<bool>() : fallback;
}
bool HasText(const std::string& text) {
    return text.find_first_not_of(" \t\r\n") != std::string::npos;
}
Json Update(Json payload, bool quiz, unsigned count, bool closed) {
    payload["v"] = 1;
    std::string summary = std::to_string(count) + (quiz ? " answer" : " vote");
    if (count != 1) summary += "s";
    if (closed) summary = count ? "Final results · " + summary : "Final results";
    return {{"payload",std::move(payload)},{"summary",summary}};
}
}

bool Poll::ReadQuestion(const Json& payload) {
    std::string text = Text(payload,"q");
    auto list = payload.find("opts");
    if (!HasText(text) || list == payload.end() || !list->is_array() || list->size() < 2 || list->size() > 10)
        return false;
    std::vector<Option> choices;
    for (const auto& entry : *list) {
        std::string id = Text(entry,"id"), label = Text(entry,"text");
        if (id.empty() || !HasText(label) || std::any_of(choices.begin(),choices.end(),[&](const Option& option) {
            return option.id == id;
        })) return false;
        choices.push_back({std::move(id),std::move(label)});
    }
    bool isQuiz = Flag(payload,"quiz");
    int answer = -1;
    if (isQuiz) {
        auto id = Text(payload,"correct");
        auto found = std::find_if(choices.begin(),choices.end(),[&](const Option& option) { return option.id == id; });
        if (found == choices.end()) return false;
        answer = found - choices.begin();
    }
    options = std::move(choices); question = std::move(text);
    anonymous = Flag(payload,"anon",true); multiple = !isQuiz && Flag(payload,"multi");
    quiz = isQuiz; correct = answer; explanation = Text(payload,"exp"); creator = Text(payload,"creator");
    return true;
}

unsigned Poll::ReadSelection(const Json& choices) const {
    if (!choices.is_array()) return 0;
    unsigned mask = 0;
    for (const auto& choice : choices) {
        if (!choice.is_string()) continue;
        auto found = std::find_if(options.begin(),options.end(),[&](const Option& option) { return option.id == choice; });
        if (found == options.end()) continue;
        mask |= 1u << (found - options.begin());
        if (!multiple) break;
    }
    return mask;
}

Poll Poll::Read(const Json& updates) {
    Poll state;
    if (!updates.is_array()) return state;
    uint64_t serial = 0;
    for (const auto& entry : updates) {
        auto next = entry.find("serial");
        if (next != entry.end() && next->is_number_unsigned()) {
            uint64_t current = next->get<uint64_t>();
            if (current <= serial) continue;
            serial = current;
        }
        auto payload = entry.find("payload");
        if (payload == entry.end() || !payload->is_object() || payload->find("v") == payload->end()
            || (*payload)["v"] != 1) continue;
        auto type = Text(*payload,"t");
        if (!state.Ready()) {
            if (type == "create") state.ReadQuestion(*payload);
            continue;
        }
        if (type == "close" && (state.creator.empty() || state.creator == Text(*payload,"by"))) {
            state.closed = true; break;
        }
        auto voter = Text(*payload,"voter");
        if (voter.empty()) continue;
        if (type == "retract" && !state.quiz) state.votes.erase(voter);
        else if (type == "vote" && (!state.quiz || !state.Selection(voter))) {
            auto choices = payload->find("ids");
            unsigned mask = choices == payload->end() ? 0 : state.ReadSelection(*choices);
            if (mask) state.votes[voter] = {mask,state.anonymous ? "" : Text(*payload,"name")};
        }
    }
    return state;
}

Json Poll::Create(const std::string& question, const std::vector<std::string>& choices,
    bool anonymous, bool multiple, int correct, const std::string& explanation, const std::string& creator) {
    if (!HasText(question) || choices.size() < 2 || choices.size() > 10 || correct < -1
        || (correct >= 0 && size_t(correct) >= choices.size())) return {};
    Json options = Json::array();
    for (size_t i = 0; i < choices.size(); ++i) {
        if (!HasText(choices[i])) return {};
        options.push_back({{"id","o" + std::to_string(i + 1)},{"text",choices[i]}});
    }
    Json payload = {{"t","create"},{"q",question},{"opts",options},{"anon",anonymous},
        {"multi",multiple && correct < 0},{"quiz",correct >= 0},{"creator",creator}};
    if (correct >= 0) {
        payload["correct"] = "o" + std::to_string(correct + 1);
        if (HasText(explanation)) payload["exp"] = explanation;
    }
    auto update = Update(std::move(payload),correct >= 0,0,false);
    update["document"] = question;
    return update;
}

unsigned Poll::Selection(const std::string& voter) const {
    auto it = votes.find(voter);
    return it == votes.end() ? 0 : it->second.mask;
}

std::vector<std::string> Poll::Voters(unsigned option) const {
    std::vector<std::string> names;
    if (option >= options.size()) return names;
    for (const auto& [id,ballot] : votes)
        if (ballot.mask & (1u << option))
            names.push_back(anonymous ? "" : (ballot.name.empty() ? id : ballot.name));
    if (!anonymous) std::sort(names.begin(),names.end());
    return names;
}

bool Poll::CanClose(const std::string& identity, bool sender) const {
    return Ready() && !closed && (creator.empty() ? sender : creator == identity);
}

Json Poll::Vote(const std::string& voter, const std::string& name, unsigned mask) const {
    if (!Ready() || closed || voter.empty() || Selection(voter)) return {};
    Json ids = Json::array();
    for (unsigned i = 0; i < options.size(); ++i)
        if (mask & (1u << i)) ids.push_back(options[i].id);
    if (ids.empty() || (!multiple && ids.size() != 1)) return {};
    Json payload = {{"t","vote"},{"voter",voter},{"ids",ids}};
    if (!anonymous) payload["name"] = name.empty() ? voter : name;
    return Update(std::move(payload),quiz,Total() + 1,false);
}

Json Poll::Retract(const std::string& voter) const {
    if (closed || quiz || !Selection(voter)) return {};
    return Update({{"t","retract"},{"voter",voter}},quiz,Total() - 1,false);
}

Json Poll::Close(const std::string& identity, bool sender) const {
    if (!CanClose(identity,sender)) return {};
    return Update({{"t","close"},{"by",identity}},quiz,Total(),true);
}
