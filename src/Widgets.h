#pragma once
#include "RpcTransport.h"
#include "InvitationQr.h"
#include <ListView.h>
#include <StringItem.h>
#include <TextView.h>
#include <Window.h>
#include <Messenger.h>
#include <TextControl.h>
#include <vector>
#include <memory>
#include <Bitmap.h>
#include <Button.h>
#include <CheckBox.h>

constexpr uint32 kSend = 'send', kFormOK = 'frok', kRPC = 'rpc!';
class Composer : public BTextView {
public:
    Composer();
    void KeyDown(const char* bytes, int32 count) override;
    void MessageReceived(BMessage* message) override;
    void Paste(BClipboard* clipboard) override;
    void FrameResized(float width, float height) override;
    void SetShiftToSend(bool enabled);
    float ComposeHeight() const;
protected:
    void InsertText(const char* text, int32 length, int32 offset, const text_run_array* runs) override;
    void DeleteText(int32 from, int32 to) override;
private:
    bool fShiftToSend = false;
};
class MessageItem : public BListItem {
public:
    explicit MessageItem(Json data, bool dayMarker = false);
    static int64 Day(const Json& data);
    void Update(BView* owner, const BFont* font) override;
    void DrawItem(BView* owner, BRect rect, bool complete = false) override;
    Json data;
    std::shared_ptr<BBitmap> preview;
    bool HasPreview() const;
    bool HasAudio() const;
    bool previewsEnabled = true;
private:
    std::vector<std::string> fLines;
    std::string fHeading, fTime, fDate;
    bool fOutgoing = false;
    float fLineHeight = 18, fMediaHeight = 0;
};
class MessageList : public BListView {
public:
    MessageList();
    void FrameResized(float width, float height) override;
    void MouseDown(BPoint point) override;
    void KeyDown(const char* bytes, int32 count) override;
private:
    void ShowActions(int32 index, BPoint point);
};
struct FormField { const char* label; std::string value; bool secret = false; };
class FormWindow : public BWindow {
public:
    FormWindow(const char* title, const char* explanation, std::vector<FormField> fields,
        BMessenger target, BMessage result, const char* action = "OK");
    void MessageReceived(BMessage* message) override;
private:
    BMessenger fTarget;
    BMessage fResult;
    std::vector<BTextControl*> fFields;
};
std::string String(const Json& value, const char* key, const std::string& fallback = "");
void ShowTextWindow(const char* title, const std::string& text, const char* actionLabel = nullptr,
    const BMessage* action = nullptr, BMessenger target = BMessenger());
void ShowInvitationWindow(const char* title, InvitationQr qr, const std::string& link, BMessenger target);

class ChatItem : public BListItem {
public:
    explicit ChatItem(const Json& data);
    void Update(BView* owner, const BFont* font) override;
    void DrawItem(BView* owner, BRect rect, bool complete = false) override;
    uint32 id;
    bool Archived() const { return fArchived; }
    bool Pinned() const { return fPinned; }
    bool Muted() const { return fMuted; }
    uint32 Unread() const { return fUnread; }
private:
    std::string fName, fPreview, fInitial, fTime;
    std::unique_ptr<BBitmap> fAvatar;
    rgb_color fColor;
    uint32 fUnread;
    bool fArchived, fPinned, fMuted;
};

class ChatList : public BListView {
public:
    ChatList();
    void MouseDown(BPoint point) override;
};

struct Choice {
    std::string label;
    uint32 id;
    uint32 chat = 0;
    bool archived = false;
    bool unread = false;
};
struct ChoicePage {
    const char* status = nullptr;
    const BMessage* previous = nullptr;
    const BMessage* next = nullptr;
    const BMessage* alternative = nullptr;
    const char* alternativeLabel = nullptr;
    uint32 secondaryAction = 0;
    const char* secondaryLabel = nullptr;
};

class ChoiceWindow : public BWindow {
public:
    ChoiceWindow(const char* title, std::vector<Choice> choices, BMessenger target,
        BMessage result, const char* action, ChoicePage page = {});
    ~ChoiceWindow() override;
    void MessageReceived(BMessage* message) override;
private:
    void Filter();
    BMessenger fTarget;
    BMessage fResult;
    std::vector<Choice> fChoices;
    std::vector<size_t> fVisible;
    BTextControl* fFilter;
    BListView* fList;
    BButton *fAction, *fSecondary = nullptr;
    uint32 fSecondaryAction;
};

class DiagnosticsWindow : public BWindow {
public:
    DiagnosticsWindow(const std::string& summary, const std::string& text);
    void MessageReceived(BMessage* message) override;
private:
    BTextView *fText, *fSummary;
    bool fPaused = false;
};
class ProfileWindow : public BWindow {
public:
    ProfileWindow(BMessenger target, uint32 account, const std::string& name,
        const std::string& details, bool configured);
    void MessageReceived(BMessage* message) override;
private:
    BMessenger fTarget;
    uint32 fAccount;
    BTextControl* fName;
};

class PreferencesWindow : public BWindow {
public:
    PreferencesWindow(BMessenger target, bool notifications, bool previews, bool shiftToSend);
    void MessageReceived(BMessage* message) override;
private:
    BMessenger fTarget;
    BCheckBox *fNotifications, *fPreviews, *fShiftToSend;
};

class EmojiPicker : public BWindow {
public:
    EmojiPicker(BMessenger target, BMessage result, bool reaction);
    ~EmojiPicker() override;
    void MessageReceived(BMessage* message) override;
private:
    void Filter();
    BMessenger fTarget;
    BMessage fResult;
    BTextControl *fSearch, *fCustom;
    BListView* fList;
};

class RelaysWindow : public BWindow {
public:
    RelaysWindow(BMessenger target, uint32 account, const Json& transports);
    ~RelaysWindow() override;
    void MessageReceived(BMessage* message) override;
private:
    BMessenger fTarget;
    uint32 fAccount;
    BListView* fList;
    std::vector<std::string> fAddresses;
};
