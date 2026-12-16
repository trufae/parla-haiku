#pragma once

#include "ChatPoll.h"
#include <Messenger.h>
#include <Window.h>

class BCheckBox;
class BControl;
class BMenu;
class BTextControl;
class BTextView;

class PollFormWindow : public BWindow {
public:
    PollFormWindow(BMessenger target, BMessage result);
    void MessageReceived(BMessage* message) override;
private:
    BMessenger fTarget;
    BMessage fResult;
    BTextControl *fQuestion, *fCorrect, *fExplanation;
    BTextView* fOptions;
    BCheckBox* fAnonymous;
    BMenu* fMode;
};

class PollWindow : public BWindow {
public:
    PollWindow(const Poll& poll, const std::string& voter, bool canClose, BMessenger target, BMessage result);
    void MessageReceived(BMessage* message) override;
private:
    BMessenger fTarget;
    BMessage fResult;
    std::vector<BControl*> fChoices;
    bool fVoting = false;
};
