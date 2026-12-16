#pragma once

#include <Messenger.h>
#include <Window.h>
#include <memory>
#include <string>

class BButton;
class BFileGameSound;
class BMessageRunner;
class BStringView;

class AudioWindow : public BWindow {
public:
    AudioWindow(std::string path, const std::string& title, BMessenger target, BMessage open);
    ~AudioWindow() override;
    void MessageReceived(BMessage* message) override;
private:
    void TogglePlayback();
    void UpdateControls();

    std::string fPath;
    BMessenger fTarget;
    BMessage fOpen;
    BButton* fToggle;
    BStringView* fStatus;
    std::unique_ptr<BFileGameSound> fSound;
    std::unique_ptr<BMessageRunner> fPulse;
    bool fStarted = false, fAvailable = true;
};
