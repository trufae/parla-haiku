#include "AudioWindow.h"

#include <Button.h>
#include <FileGameSound.h>
#include <LayoutBuilder.h>
#include <MessageRunner.h>
#include <StringView.h>
#include <utility>

AudioWindow::AudioWindow(std::string path, const std::string& title, BMessenger target, BMessage open)
    : BWindow(BRect(0,0,410,110),title.c_str(),B_TITLED_WINDOW,
        B_AUTO_UPDATE_SIZE_LIMITS | B_NOT_ZOOMABLE | B_NOT_RESIZABLE | B_CLOSE_ON_ESCAPE),
      fPath(std::move(path)), fTarget(target), fOpen(open) {
    fStatus = new BStringView("status","Ready to play");
    fStatus->SetTruncation(B_TRUNCATE_END);
    fToggle = new BButton("play","Play",new BMessage('aply'));
    auto* stop = new BButton("stop","Stop",new BMessage('astp'));
    BLayoutBuilder::Group<>(this,B_VERTICAL).SetInsets(B_USE_WINDOW_SPACING)
        .Add(fStatus)
        .AddGroup(B_HORIZONTAL)
            .Add(fToggle).Add(stop)
            .Add(new BButton("openExternally","Open externally…",new BMessage('axop')))
            .AddGlue().Add(new BButton("close","Close",new BMessage(B_QUIT_REQUESTED))).End();
    SetDefaultButton(fToggle);
    BMessage tick('atck');
    fPulse = std::make_unique<BMessageRunner>(BMessenger(this),&tick,250000);
    CenterOnScreen();
    PostMessage('aply');
    Show();
}

AudioWindow::~AudioWindow() {
    fPulse.reset();
    if (fSound && fSound->IsPlaying()) fSound->StopPlaying();
}

void AudioWindow::TogglePlayback() {
    if (!fAvailable) return;
    if (!fSound) fSound = std::make_unique<BFileGameSound>(fPath.c_str(),false);
    if (fSound->InitCheck() != B_OK) {
        fSound.reset(); fAvailable = false;
        UpdateControls();
        return;
    }
    if (fSound->IsPlaying()) fSound->SetPaused(fSound->IsPaused() == BFileGameSound::B_NOT_PAUSED,0);
    else {
        fAvailable = fSound->StartPlaying() == B_OK;
        fStarted = fAvailable;
    }
    UpdateControls();
}

void AudioWindow::UpdateControls() {
    const bool playing = fSound && fSound->IsPlaying();
    const bool paused = playing && fSound->IsPaused() != BFileGameSound::B_NOT_PAUSED;
    const char* label = playing ? (paused ? "Resume" : "Pause") : (fStarted ? "Replay" : "Play");
    const char* status = fAvailable ? (playing ? (paused ? "Paused" : "Playing") : (fStarted ? "Finished" : "Ready to play"))
        : "Playback unavailable";
    if (std::string(fToggle->Label()) != label) fToggle->SetLabel(label);
    if (std::string(fStatus->Text()) != status) fStatus->SetText(status);
    fToggle->SetEnabled(fAvailable);
}

void AudioWindow::MessageReceived(BMessage* message) {
    switch (message->what) {
    case 'aply': TogglePlayback(); break;
    case 'astp':
        if (fSound) {
            fSound->StopPlaying();
            if (fSound->IsPaused() != BFileGameSound::B_NOT_PAUSED) fSound->SetPaused(false,0);
        }
        fStarted = false; UpdateControls(); break;
    case 'atck': UpdateControls(); break;
    case 'axop': fTarget.SendMessage(&fOpen); break;
    default: BWindow::MessageReceived(message); break;
    }
}
