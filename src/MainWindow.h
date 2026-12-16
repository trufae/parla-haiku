#pragma once
#include "RpcTransport.h"
#include "Widgets.h"
#include "MediaPreview.h"
#include "ConversationHistory.h"
#include "ChatPoll.h"
#include <Button.h>
#include <FilePanel.h>
#include <MenuField.h>
#include <MessageRunner.h>
#include <ScrollView.h>
#include <StringView.h>
#include <map>
#include <memory>
#include <set>

class MainWindow : public BWindow {
public:
    explicit MainWindow(bool smokeTest = false);
    ~MainWindow() override;
    void MessageReceived(BMessage* message) override;
    bool QuitRequested() override;
private:
    using Callback = std::function<void(const Json&)>;
    void Call(const char* method, Json params, Callback callback = {}, int timeout = 60);
    void Start();
    void LoadAccounts();
    void SelectAccount(uint32 id, bool force = false);
    void DraftLabel();
    void LoadPreviews();
    void ClearPreviews();
    void Emoji(bool reaction);
    void Relays(uint32 account);
    void ChatInfo(uint32 account, uint32 chat);
    void ChangeChat(uint32 account, uint32 chat, uint32 action);
    void Notify(uint32 account, uint32 chat);
    void ResetChat();
    void RefreshChats();
    void SelectChat(uint32 id, uint32 target = 0, bool unread = false);
    void RefreshMessages(HistoryMove move = HistoryMove::Keep, uint32 target = 0, bool selectTarget = false);
    void SearchMessages(uint32 account, uint32 chat, const std::string& query);
    void MessageResultPage(uint64_t serial, size_t offset);
    void BrowseMessages(uint32 account, uint32 chat, uint32 category);
    void UpdatePins();
    void ChooseChat(uint32 account, uint32 message = 0);
    void ChooseContact(uint32 account, uint32 chat = 0, bool remove = false);
    void OpenContact(uint32 account, uint32 contact);
    void GroupAction(uint32 account, uint32 chat, uint32 action);
    void ShowArchived(bool archived);
    void Events();
    void Send();
    void SendNext(uint32 account, uint32 chat);
    void FinishSend(uint32 account, uint32 chat);
    void RestoreDraft();
    void SaveDraft();
    void SaveSettings();
    void UpdateComposerHeight();
    void ShowError(const std::string& error);
    void Log(const std::string& text);
    std::string DiagnosticText(const std::string& text) const;
    void Diagnostics();
    void ProfileSettings(uint32 account);
    void Connection(uint32 account);
    void RemoveProfile(uint32 account);
    void DeleteProfile(uint32 account);
    void WriteDrafts();
    void Form(const char* title, const char* help, std::vector<FormField> fields, uint32 what, const char* action = "OK", uint32 retryAccount = 0);
    void CreateProfile(const BMessage& message);
    void OpenAttachment(const Json& message);
    void ViewAttachment(uint32 account, const Json& message);
    void ReviewContactCard(uint32 account, const std::string& path);
    void ReadPoll(uint32 account, uint32 message, std::function<void(const Poll&,const Json&)> callback);
    void ShowPoll(uint32 account, uint32 message);
    void SendPoll(uint32 account, uint32 chat, uint32 quote, const std::string& payload);
    void ApplyPollAction(uint32 account, uint32 message, uint32 action, uint32 choices);
    std::string PollVoter(uint32 account, uint32 message, const Poll& poll, const Json& info);
    void MarkVisible();
    Json SelectedMessage() const;
    void SetComposeEnabled(bool enabled);
    RpcTransport fRpc;
    std::map<uint64_t, Callback> fCallbacks;
    BListView* fChats;
    MessageList* fMessages;
    Composer* fComposer;
    BScrollView* fComposerScroll;
    BTextControl* fSearch;
    BMenu* fAccounts;
    BMenuItem* fArchivedMenu;
    BStringView *fTitle, *fStatus, *fDraftLabel, *fReplyLabel;
    BView *fDraftBar, *fReplyBar;
    BButton *fEmoji, *fCancelReply, *fRemoveAttachment, *fReviewAttachments;
    std::unique_ptr<MediaPreview> fPreviews;
    bool fShowPreviews = true;
    bool fNotifications = true, fShiftToSend = false;
    float fComposeHeight = 0;
    bigtime_t fDraftSaveAt = 0;
    bigtime_t fChatSearchAt = 0;
    std::string fQuoteText;
    Json fAttachments = Json::array();
    BButton *fSend, *fAttach, *fAccept, *fOlder, *fNewer, *fLatest, *fArchiveButton, *fPinned;
    std::unique_ptr<BFilePanel> fPanel;
    std::unique_ptr<BMessageRunner> fPulse;
    uint32 fAccount = 0, fChat = 0, fQuote = 0, fKeepUnread = 0;
    uint64_t fGeneration = 0, fChatRequest = 0, fMessageRequest = 0, fAccountListRequest = 0;
    bool fReady = false, fCanSend = false, fSending = false, fRefreshing = false, fRefreshAgain = false;
    bool fSmokeTest = false, fArchived = false;
    bool fEventsPending = false, fSelecting = false;
    uint32 fDesiredAccount = 0;
    int fConnectionTicks = 0;
    std::set<uint32> fDeletingAccounts, fConnectionPending, fStartedAccounts;
    bigtime_t fLastReply = 0;
    std::map<uint32,std::string> fConnectionDetails;
    int fEventRetryTicks = 0;
    uint32 fHistoryEnd = 0;
    uint64_t fPinRequest = 0;
    uint64_t fResultSerial = 0;
    uint32 fResultAccount = 0;
    uint32 fResultChat = 0, fResultCategory = 0;
    bool fResultArchived = false;
    std::string fResultTitle;
    std::vector<uint32> fResultIDs;
    std::string fSettings;
    std::string fLastError, fLog, fAccountsPath, fStartup;
    std::set<uint32> fSetupAccounts, fRelayPending;
    std::set<std::pair<uint32,uint32>> fPollPending;
    BMessenger fDiagnosticsWindow, fMediaWindow;
    bool fLogChanged = false;
    std::vector<std::string> fSecrets;
    BMessenger fErrorAlert;
    std::map<std::pair<uint32,uint32>, Json> fDrafts;
    std::map<std::pair<uint32,uint32>, std::string> fSeen;
};
