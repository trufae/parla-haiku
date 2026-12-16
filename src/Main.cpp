#include "MainWindow.h"
#include "Branding.h"
#include <Application.h>
#include <Alert.h>
#include <cstring>
#include <string>
class ParlaApplication : public BApplication {
public:
    ParlaApplication(bool smoke) : BApplication(kAppSignature), fSmoke(smoke) {}
    void ReadyToRun() override {
        try { (new MainWindow(fSmoke))->Show(); }
        catch (const std::exception& error) {
            (new BAlert("Parla startup error", error.what(), "Quit"))->Go();
            PostMessage(B_QUIT_REQUESTED);
        }
    }
    void AboutRequested() override {
        const std::string text = std::string("Parla for Haiku ") + kAppVersion
            + "\n\nNative messaging with Chatmail core.\nCompatible with Delta Chat."
              "\n\nGNU GPL version 3 or later.\nChatmail core: Mozilla Public License 2.0."
              "\nName and artwork are provisional.";
        (new BAlert("About", text.c_str(), "OK"))->Go(nullptr);
    }
private: bool fSmoke;
};
int main(int argc, char** argv) {
    ParlaApplication app(argc > 1 && !strcmp(argv[1], "--smoke-test"));
    app.Run();
}
