#pragma once

#include "RpcTransport.h"
#include <map>
#include <string>
#include <vector>

inline constexpr char kPollFile[] = "digues-poll-1.0.0.xdc";
inline constexpr char kPollSource[] = "https://digues.me/apps/poll";

class Poll {
public:
    struct Option { std::string id, label; };

    static Poll Read(const Json& updates);
    static Json Create(const std::string& question, const std::vector<std::string>& choices,
        bool anonymous, bool multiple, int correct, const std::string& explanation, const std::string& creator);
    bool Ready() const { return options.size() >= 2; }
    unsigned Total() const { return votes.size(); }
    unsigned Selection(const std::string& voter) const;
    std::vector<std::string> Voters(unsigned option) const;
    bool CanClose(const std::string& identity, bool sender) const;
    Json Vote(const std::string& voter, const std::string& name, unsigned mask) const;
    Json Retract(const std::string& voter) const;
    Json Close(const std::string& identity, bool sender) const;

    std::string question, creator, explanation;
    std::vector<Option> options;
    bool anonymous = true, multiple = false, quiz = false, closed = false;
    int correct = -1;
private:
    struct Ballot { unsigned mask; std::string name; };
    std::map<std::string,Ballot> votes;
    bool ReadQuestion(const Json& payload);
    unsigned ReadSelection(const Json& choices) const;
};
