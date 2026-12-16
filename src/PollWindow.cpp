#include "PollWindow.h"

#include <Alert.h>
#include <Button.h>
#include <CheckBox.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <RadioButton.h>
#include <ScrollView.h>
#include <StringView.h>
#include <TextControl.h>
#include <TextView.h>
#include <charconv>
#include <sstream>

PollFormWindow::PollFormWindow(BMessenger target, BMessage result)
    : BWindow(BRect(0,0,500,395),"New poll",B_TITLED_WINDOW,B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE),
      fTarget(target), fResult(result) {
    fQuestion = new BTextControl("question","Question:","",nullptr);
    fQuestion->TextView()->SetMaxBytes(512);
    fOptions = new BTextView("options",B_WILL_DRAW | B_NAVIGABLE);
    fOptions->SetMaxBytes(4096);
    fOptions->SetExplicitMinSize(BSize(220,100));
    fOptions->SetInsets(4,4,4,4);
    fCorrect = new BTextControl("correct","Correct option number:","",nullptr);
    fExplanation = new BTextControl("explanation","Explanation:","",nullptr);
    fExplanation->TextView()->SetMaxBytes(512);
    fAnonymous = new BCheckBox("anonymous","Hide voter names",nullptr);
    fAnonymous->SetValue(B_CONTROL_ON);
    fMode = new BPopUpMenu("Poll type");
    fMode->AddItem(new BMenuItem("Single answer",new BMessage('spol')));
    fMode->AddItem(new BMenuItem("Multiple answers",new BMessage('mpol')));
    fMode->AddItem(new BMenuItem("Quiz",new BMessage('qpol')));
    fMode->ItemAt(0)->SetMarked(true);
    auto* send = new BButton("send","Send poll",new BMessage('psnd'));
    BLayoutBuilder::Group<>(this,B_VERTICAL).SetInsets(B_USE_WINDOW_SPACING)
        .Add(fQuestion).Add(new BStringView("optionsLabel","Options, one per line (2–10)"))
        .Add(new BScrollView("optionsScroll",fOptions,0,false,true),1)
        .Add(new BMenuField("type","Type:",fMode)).Add(fAnonymous).Add(fCorrect).Add(fExplanation)
        .AddGroup(B_HORIZONTAL).AddGlue().Add(new BButton("cancel","Cancel",new BMessage(B_QUIT_REQUESTED))).Add(send).End();
    fCorrect->Hide(); fExplanation->Hide();
    SetDefaultButton(send); CenterOnScreen(); fQuestion->MakeFocus(); Show();
}

void PollFormWindow::MessageReceived(BMessage* message) {
    if (message->what == 'spol' || message->what == 'mpol' || message->what == 'qpol') {
        const bool quiz = message->what == 'qpol';
        for (auto* field : {fCorrect,fExplanation}) {
            if (quiz && field->IsHidden()) field->Show();
            else if (!quiz && !field->IsHidden()) field->Hide();
        }
        return;
    }
    if (message->what != 'psnd') { BWindow::MessageReceived(message); return; }
    std::vector<std::string> options;
    std::string option;
    std::istringstream input(fOptions->Text());
    while (std::getline(input,option)) {
        auto first = option.find_first_not_of(" \t\r");
        if (first != std::string::npos) options.push_back(option.substr(first,option.find_last_not_of(" \t\r") - first + 1));
    }
    auto mode = fMode->IndexOf(fMode->FindMarked());
    int answer = -1;
    if (mode == 2) {
        std::string number = fCorrect->Text();
        int value = 0;
        auto parsed = std::from_chars(number.data(),number.data() + number.size(),value);
        if (parsed.ec != std::errc() || parsed.ptr != number.data() + number.size() || value < 1) value = 0;
        answer = value ? value - 1 : -2;
    }
    auto payload = Poll::Create(fQuestion->Text(),options,fAnonymous->Value() == B_CONTROL_ON,
        mode == 1,answer,fExplanation->Text(),"");
    if (payload.is_null()) {
        (new BAlert("New poll","Enter a question and two to ten options. For a quiz, enter its correct option number.","OK"))->Go(nullptr);
        return;
    }
    BMessage result(fResult);
    result.AddString("update",payload.dump().c_str());
    if (fTarget.SendMessage(&result) == B_OK) Quit();
}

PollWindow::PollWindow(const Poll& poll, const std::string& voter, bool canClose, BMessenger target, BMessage result)
    : BWindow(BRect(0,0,520,430),poll.quiz ? "Quiz" : "Poll",B_TITLED_WINDOW,B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE),
      fTarget(target), fResult(result) {
    auto layout = BLayoutBuilder::Group<>(this,B_VERTICAL).SetInsets(B_USE_WINDOW_SPACING);
    auto* question = new BTextView("question",B_WILL_DRAW | B_NAVIGABLE);
    question->MakeEditable(false);
    question->SetText(poll.question.c_str());
    question->SetExplicitMinSize(BSize(330,50));
    question->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED,86));
    layout.Add(new BScrollView("questionScroll",question,0,false,true),0);
    const unsigned selected = poll.Selection(voter);
    fVoting = !poll.closed && !selected && !voter.empty();
    if (fVoting) {
        auto* choices = new BGroupView(B_VERTICAL,B_USE_SMALL_SPACING);
        auto options = BLayoutBuilder::Group<>(choices,B_VERTICAL).SetInsets(B_USE_SMALL_SPACING);
        for (const auto& option : poll.options) {
            BString label(option.label.c_str());
            be_plain_font->TruncateString(&label,B_TRUNCATE_END,435);
            BControl* control = poll.multiple
                ? static_cast<BControl*>(new BCheckBox("option",label.String(),nullptr))
                : static_cast<BControl*>(new BRadioButton("option",label.String(),nullptr));
            control->SetToolTip(option.label.c_str());
            options.Add(control); fChoices.push_back(control);
        }
        layout.Add(choices,1);
    } else if (selected || poll.closed) {
        std::string report;
        for (size_t i = 0; i < poll.options.size(); ++i) {
            report += poll.options[i].label;
            if (selected & (1u << i)) report += " · your choice";
            if (poll.quiz && int(i) == poll.correct) report += " · correct answer";
            auto names = poll.Voters(i);
            report += " · " + std::to_string(names.size()) + "\n";
            if (!poll.anonymous) for (const auto& name : names) report += "    " + name + "\n";
        }
        if (poll.quiz && !poll.explanation.empty()) report += "\n" + poll.explanation;
        auto* results = new BTextView("results",B_WILL_DRAW | B_NAVIGABLE);
        results->MakeEditable(false);
        results->SetText(report.c_str());
        results->SetExplicitMinSize(BSize(330,150));
        layout.Add(new BScrollView("resultsScroll",results,0,false,true),1);
    } else layout.Add(new BStringView("status","Voting is unavailable on this device"));
    auto buttons = layout.AddGroup(B_HORIZONTAL);
    if (canClose) buttons.Add(new BButton("stop","Stop poll…",new BMessage('polc')));
    buttons.Add(new BButton("refresh","Refresh",new BMessage('polv'))).AddGlue();
    if (!poll.closed && !poll.quiz && selected) buttons.Add(new BButton("retract","Retract vote",new BMessage('polr')));
    if (fVoting) buttons.Add(new BButton("vote","Vote",new BMessage('polb')));
    buttons.Add(new BButton("close","Close",new BMessage(B_QUIT_REQUESTED)));
    CenterOnScreen(); Show();
}

void PollWindow::MessageReceived(BMessage* message) {
    switch (message->what) {
    case 'polb': case 'polr': case 'polc': case 'polv': {
        BMessage result(fResult); result.what = message->what;
        if (message->what == 'polb') {
            unsigned mask = 0;
            for (size_t i = 0; i < fChoices.size(); ++i)
                if (fChoices[i]->Value() == B_CONTROL_ON) mask |= 1u << i;
            if (!mask) return;
            result.AddUInt32("choices",mask);
        }
        if (fTarget.SendMessage(&result) == B_OK) Quit();
        break;
    }
    default: BWindow::MessageReceived(message); break;
    }
}
