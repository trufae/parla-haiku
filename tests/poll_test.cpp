#include "ChatPoll.h"
#include <iostream>

int main()
{
    auto question = Poll::Create("Lunch?",{"Soup","Rice"},true,true,-1,"","owner");
    auto updates = Json::array({nullptr,question});
    auto poll = Poll::Read(updates);
    auto vote = poll.Vote("a:123","Private name",3);
    if (!poll.Ready() || !poll.multiple || vote.is_null() || vote["payload"].contains("name")) return 1;
    vote["serial"] = 2;
    updates.push_back(vote);
    updates.push_back(vote);
    poll = Poll::Read(updates);
    if (poll.Total() != 1 || poll.Selection("a:123") != 3 || poll.Voters(1) != std::vector<std::string>{""}) return 2;
    if (!poll.Close("other",true).is_null() || !poll.Vote("a:123","",1).is_null()) return 3;
    auto retract = poll.Retract("a:123");
    if (retract.is_null()) return 4;
    updates.push_back(retract);
    updates.push_back(poll.Close("owner",true));
    updates.push_back(vote);
    poll = Poll::Read(updates);
    if (!poll.closed || poll.Total() || !poll.Vote("a:123","",1).is_null()) return 5;

    auto quiz = Poll::Create("Quiz",{"Yes","No"},false,true,1,"Because","owner");
    updates = Json::array({quiz});
    poll = Poll::Read(updates);
    if (!poll.quiz || poll.correct != 1 || poll.multiple || !poll.Vote("voter","Voter",3).is_null()) return 6;
    updates.push_back(poll.Vote("voter","Voter",2));
    poll = Poll::Read(updates);
    if (poll.Voters(1) != std::vector<std::string>{"Voter"} || !poll.Retract("voter").is_null()) return 7;

    auto malformed = question;
    malformed["payload"]["opts"][1]["id"] = "o1";
    if (Poll::Read(Json::array({malformed})).Ready() || !Poll::Create(" ",{"x","y"},false,false,-1,"","").is_null()
        || !Poll::Create("Quiz",{"x","y"},false,false,2,"","").is_null()) return 8;
    std::cout << "Poll create, vote, anonymity, retract, close and quiz validation OK\n";
}
