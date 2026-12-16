#include "MainWindow.h"
#include "AudioWindow.h"
#include "PollWindow.h"
#include "Branding.h"
#include <Alert.h>
#include <Application.h>
#include <Clipboard.h>
#include <Directory.h>
#include <Entry.h>
#include <File.h>
#include <FindDirectory.h>
#include <LayoutBuilder.h>
#include <MenuBar.h>
#include <MenuItem.h>
#include <Notification.h>
#include <Path.h>
#include <Roster.h>
#include <ScrollBar.h>
#include <ScrollView.h>
#include <SplitView.h>
#include <StringItem.h>
#include <Url.h>
#include <fstream>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cstdio>
#include <ctime>
#include <Invoker.h>
#include "DiagnosticText.h"
#include <cmath>
#include <algorithm>
#include <iterator>
#include <locale>
#include <sstream>

namespace {
struct MediaCategory { const char* label; const char* primary; const char* second; const char* third; };
constexpr MediaCategory kMediaCategories[] = {
    {"Pictures and stickers","Image","Gif","Sticker"},
    {"Audio and video","Audio","Voice","Video"},
    {"Files and contact cards","File","Vcard",nullptr},
    {"Shared Webxdc files","Webxdc",nullptr,nullptr}
};
void Clear(BListView* list) { while (auto* item = list->RemoveItem(int32(0))) delete item; }
const char* Field(const BMessage& message, const char* name) {
    // FindString clears its output on failure; initialization is not a fallback.
    const char* value = nullptr;
    return message.FindString(name, &value) == B_OK && value ? value : "";
}
BMenuItem* MenuItem(BMenu* menu, const char* label, uint32 what, char shortcut = 0, uint32 modifiers = 0) {
    auto* item = new BMenuItem(label, new BMessage(what), shortcut, modifiers);
    menu->AddItem(item); return item;
}
void Copy(const std::string& text) {
    if (be_clipboard->Lock()) {
        be_clipboard->Clear(); be_clipboard->Data()->AddData("text/plain", B_MIME_TYPE, text.data(), text.size());
        be_clipboard->Commit(); be_clipboard->Unlock();
    }
}
Json DraftAttachments(const Json& draft) {
    Json list = Json::array();
    auto attachments = draft.find("attachments");
    if (attachments != draft.end() && attachments->is_array()) {
        for (const auto& attachment : *attachments)
            if (!String(attachment,"file").empty()) list.push_back(attachment);
    } else {
        auto file = String(draft,"file");
        if (!file.empty()) list.push_back({{"file",file},{"type",String(draft,"attachmentType")}});
    }
    return list;
}
std::string AttachmentLabel(const Json& attachment) {
    BPath path(String(attachment,"file").c_str());
    return std::string(String(attachment,"type") == "Sticker" ? "Sticker: " : "")
        + (path.Leaf() ? path.Leaf() : "File");
}
bool Coordinate(const char* label, double limit, double& value) {
    std::istringstream input(label);
    input.imbue(std::locale::classic());
    if (!(input >> value) || !std::isfinite(value) || std::abs(value) > limit) return false;
    input >> std::ws;
    return input.eof();
}
}
MainWindow::MainWindow(bool smokeTest)
    : BWindow(BRect(100,80,1100,780), kAppName, B_TITLED_WINDOW, B_AUTO_UPDATE_SIZE_LIMITS),
      fSmokeTest(smokeTest) {
    BPath path;
    if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) != B_OK) throw std::runtime_error("Cannot find user settings");
    path.Append(kSettingsFolder); fSettings = path.Path();
    if (const char* settingsOverride = getenv("PARLA_SETTINGS_PATH")) fSettings = settingsOverride;
    if (fSmokeTest && getenv("DC_ACCOUNTS_PATH"))
        fSettings = std::string(getenv("DC_ACCOUNTS_PATH")) + "-settings";
    create_directory(fSettings.c_str(), 0700); chmod(fSettings.c_str(), 0700);
    BMessage settings; BFile file((fSettings + "/window").c_str(), B_READ_ONLY);
    if (settings.Unflatten(&file) == B_OK) {
        fShowPreviews = settings.GetBool("previews",true);
        fNotifications = settings.GetBool("notifications",true);
        fShiftToSend = settings.GetBool("shiftToSend",false);
        BRect frame;
        if (settings.FindRect("frame", &frame) == B_OK && frame.IsValid()) { MoveTo(frame.LeftTop()); ResizeTo(frame.Width(), frame.Height()); }
    }
    std::ifstream drafts(fSettings + "/drafts.json");
    if (drafts) {
        Json data = Json::parse(drafts, nullptr, false);
        if (data.is_array()) for (auto& draft : data)
            if (draft.is_object() && draft.contains("account") && draft["account"].is_number_unsigned()
                && draft["account"].get<uint64_t>() > 0 && draft["account"].get<uint64_t>() <= UINT32_MAX
                && draft.contains("chat") && draft["chat"].is_number_unsigned()
                && draft["chat"].get<uint64_t>() > 0 && draft["chat"].get<uint64_t>() <= UINT32_MAX) {
                if (!draft.contains("quote") || !draft["quote"].is_number_unsigned()
                    || draft["quote"].get<uint64_t>() > UINT32_MAX) draft["quote"] = 0u;
                draft["attachments"] = DraftAttachments(draft);
                draft.erase("file"); draft.erase("attachmentType");
                fDrafts[{draft["account"].get<uint32>(),draft["chat"].get<uint32>()}] = draft;
            }
    }
    auto* menu = new BMenuBar("menu");
    auto* profile = new BMenu("Profile"); menu->AddItem(profile);
    MenuItem(profile,"New profile…",'prof');
    MenuItem(profile,"Use existing email…",'mail');
    MenuItem(profile,"Link another device…",'link');
    profile->AddSeparatorItem();
    fAccounts = new BMenu("Switch profile"); profile->AddItem(fAccounts);
    MenuItem(profile,"Profile settings…",'sett');
    auto* appearance = new BMenu("Profile appearance"); profile->AddItem(appearance);
    MenuItem(appearance,"Edit bio…",'bio?');
    MenuItem(appearance,"Choose profile picture…",'pava');
    MenuItem(appearance,"Remove profile picture",'pavr');
    MenuItem(profile,"Save my contact card…",'pcsv');
    MenuItem(profile,"Manage relays…",'rlys');
    MenuItem(profile,"Storage and previews…",'stor');
    MenuItem(profile,"Preferences…",'pref',',');
    MenuItem(profile,"Delete this profile…",'rmcf');
    MenuItem(profile,"Open accounts folder",'adir');
    MenuItem(profile,"Copy my invitation",'invt');
    MenuItem(profile,"Show my invitation code…",'iqr0');
    profile->AddSeparatorItem();
    MenuItem(profile,"Import backup…",'impt'); MenuItem(profile,"Export backup…",'expt');
    profile->AddSeparatorItem();
    MenuItem(profile,"About Parla…",B_ABOUT_REQUESTED)->SetTarget(be_app);
    MenuItem(profile,"Last error…",'err!');
    MenuItem(profile,"Diagnostics…",'diag','D');
    MenuItem(profile,"Quit",B_QUIT_REQUESTED,'Q');
    auto* editMenu = new BMenu("Edit"); menu->AddItem(editMenu);
    MenuItem(editMenu,"Undo",B_UNDO,'Z'); editMenu->AddSeparatorItem();
    MenuItem(editMenu,"Cut",B_CUT,'X'); MenuItem(editMenu,"Copy",B_COPY,'C');
    MenuItem(editMenu,"Paste",B_PASTE,'V'); MenuItem(editMenu,"Select all",B_SELECT_ALL,'A');
    auto* chat = new BMenu("Chat"); menu->AddItem(chat);
    MenuItem(chat,"New chat…",'newc','N'); MenuItem(chat,"New group…",'newg','G');
    MenuItem(chat,"New channel…",'newb','G',B_SHIFT_KEY);
    MenuItem(chat,"Switch chat…",'qcht','K');
    MenuItem(chat,"Join invitation…",'join'); MenuItem(chat,"Copy conversation invitation",'ginv');
    MenuItem(chat,"Open contact card…",'vopn');
    MenuItem(chat,"Show conversation invitation code…",'iqr1');
    auto* group = new BMenu("Group or channel"); chat->AddItem(group);
    MenuItem(group,"Add member…",'memb');
    MenuItem(group,"Remove member…",'remm');
    MenuItem(group,"Rename…",'rnch');
    MenuItem(group,"Leave group…",'lvgr');
    chat->AddSeparatorItem();
    MenuItem(chat,"Chat information…",'cinf','I');
    MenuItem(chat,"Find in conversation…",'find','F');
    MenuItem(chat,"Find messages in all chats…",'fnda','F',B_SHIFT_KEY);
    MenuItem(chat,"Shared media…",'medi','M');
    MenuItem(chat,"Pinned messages…",'pins');
    MenuItem(chat,"Disappearing messages…",'ephr');
    MenuItem(chat,"Jump to latest message",'latr');
    MenuItem(chat,"Pin / unpin chat",'cptg');
    MenuItem(chat,"Mute / unmute chat",'cmtg');
    MenuItem(chat,"Archive / unarchive chat",'arch');
    MenuItem(chat,"Mark as read",'crea'); MenuItem(chat,"Mark as unread",'cunr');
    MenuItem(chat,"Delete chat…",'dcht');
    chat->AddSeparatorItem();
    fArchivedMenu = MenuItem(chat,"Show archived chats",'sarc');
    MenuItem(chat,"Refresh",'rfrs','R');
    auto* message = new BMenu("Message"); menu->AddItem(message);
    MenuItem(message,"Reply",'repl');
    MenuItem(message,"Go to quoted message",'quot');
    MenuItem(message,"Forward…",'fwrd');
    MenuItem(message,"Keep in Saved Messages",'keep');
    MenuItem(message,"Pin / unpin message",'mpin');
    MenuItem(message,"Insert emoji…",'emoj','E');
    MenuItem(message,"Attach sticker…",'astk'); MenuItem(message,"Copy text",'copy');
    MenuItem(message,"New poll…",'poll');
    MenuItem(message,"Send location…",'loc?');
    MenuItem(message,"View shared location…",'locv');
    MenuItem(message,"Read message text…",'txt!');
    MenuItem(message,"Edit…",'edit'); MenuItem(message,"React…",'reac');
    MenuItem(message,"Download attachment",'down');
    MenuItem(message,"Open attachment",'open','O'); MenuItem(message,"Save attachment…",'save');
    MenuItem(message,"Details…",'info'); MenuItem(message,"Retry sending",'retr');
    MenuItem(message,"Delete…",'dele');
    fSearch = new BTextControl("search","Find chats:","",new BMessage('srch'));
    fSearch->SetModificationMessage(new BMessage('srch'));
    fChats = new ChatList(); fChats->SetSelectionMessage(new BMessage('chat'));
    auto* chatScroll = new BScrollView("chatScroll",fChats,0,false,true);
    chatScroll->SetExplicitMinSize(BSize(200,250));
    auto* side = new BGroupView(B_VERTICAL);
    fArchiveButton = new BButton("archive","Archived chats",new BMessage('sarc'));
    BLayoutBuilder::Group<>(side,B_VERTICAL).SetInsets(B_USE_DEFAULT_SPACING)
        .Add(fSearch,0).Add(chatScroll,1).Add(fArchiveButton,0)
        .Add(new BButton("new","New chat…",new BMessage('newc')),0);
    fTitle = new BStringView("title","Welcome to Parla");
    fMessages = new MessageList(); fMessages->SetInvocationMessage(new BMessage('view'));
    auto* scroll = new BScrollView("messageScroll",fMessages,0,false,true);
    scroll->SetExplicitMinSize(BSize(380,300));
    fComposer = new Composer();
    fComposer->SetShiftToSend(fShiftToSend);
    fComposerScroll = new BScrollView("composeScroll",fComposer,0,false,true);
    fSend = new BButton("send","Send",new BMessage(kSend));
    fAttach = new BButton("attach","+",new BMessage('atch'));
    fAttach->SetToolTip("Attach a file");
    fEmoji = new BButton("emoji","☺",new BMessage('emoj'));
    fEmoji->SetToolTip("Insert emoji (Alt+E)");
    font_height metrics; be_plain_font->GetHeight(&metrics);
    float buttonSize = ceilf(metrics.ascent + metrics.descent + metrics.leading) + 12;
    fAttach->SetExplicitMinSize(BSize(buttonSize,buttonSize));
    fAttach->SetExplicitPreferredSize(BSize(buttonSize,buttonSize));
    fAttach->SetExplicitMaxSize(BSize(buttonSize,buttonSize));
    UpdateComposerHeight();
    fAccept = new BButton("accept","Accept contact request",new BMessage('acpt'));
    fOlder = new BButton("older","Load earlier messages",new BMessage('oldr'));
    fNewer = new BButton("newer","Load newer messages",new BMessage('newr'));
    fLatest = new BButton("latest","Jump to latest",new BMessage('latr'));
    fPinned = new BButton("pinned","Pinned messages",new BMessage('pins'));
    fDraftLabel = new BStringView("draft","");
    fReplyLabel = new BStringView("reply",""); fReplyLabel->SetTruncation(B_TRUNCATE_END);
    fCancelReply = new BButton("cancelReply","×",new BMessage('crep'));
    fCancelReply->SetToolTip("Cancel reply");
    fRemoveAttachment = new BButton("removeAttachment","×",new BMessage('catt'));
    fRemoveAttachment->SetToolTip("Remove all attachments");
    fReviewAttachments = new BButton("reviewAttachments","Review…",new BMessage('arev'));
    auto* draftBar = new BGroupView(B_HORIZONTAL); fDraftBar = draftBar;
    auto* replyBar = new BGroupView(B_HORIZONTAL); fReplyBar = replyBar;
    BLayoutBuilder::Group<>(draftBar,B_HORIZONTAL).Add(fDraftLabel,1).Add(fReviewAttachments,0).Add(fRemoveAttachment,0);
    BLayoutBuilder::Group<>(replyBar,B_HORIZONTAL).Add(fReplyLabel,1).Add(fCancelReply,0);
    auto* conversation = new BGroupView(B_VERTICAL);
    BLayoutBuilder::Group<>(conversation,B_VERTICAL).SetInsets(B_USE_DEFAULT_SPACING)
        .AddGroup(B_HORIZONTAL,B_USE_DEFAULT_SPACING,0).Add(fTitle).AddGlue().Add(fAccept).End()
        .AddGroup(B_HORIZONTAL,B_USE_DEFAULT_SPACING,0).Add(fOlder).Add(fPinned).AddGlue().Add(fNewer).Add(fLatest).End()
        .Add(scroll,1).Add(fReplyBar,0).Add(fDraftBar,0)
        .AddGroup(B_HORIZONTAL,B_USE_DEFAULT_SPACING,0).Add(fAttach,0).Add(fEmoji,0).Add(fComposerScroll,1).Add(fSend,0).End();
    auto* clear = new BMenuItem("Clear attachment / reply", new BMessage('clra'));
    message->AddItem(clear);
    auto* split = new BSplitView(B_HORIZONTAL); split->AddChild(side); split->AddChild(conversation);
    split->SetItemWeight(split->GetLayout()->ItemAt(0),0.32f);
    split->SetItemWeight(split->GetLayout()->ItemAt(1),0.68f);
    fStatus = new BStringView("status","Starting Chatmail…");
    fStatus->SetTruncation(B_TRUNCATE_END);
    fTitle->SetTruncation(B_TRUNCATE_END);
    fDraftLabel->SetTruncation(B_TRUNCATE_END);
    BLayoutBuilder::Group<>(this,B_VERTICAL,0).Add(menu,0).Add(split,1).Add(fStatus,0);
    fDraftBar->Hide(); fReplyBar->Hide(); fAccept->Hide();
    fOlder->Hide(); fNewer->Hide(); fLatest->Hide(); fPinned->Hide(); SetComposeEnabled(false);
    BMessage pulse('tick'); fPulse = std::make_unique<BMessageRunner>(BMessenger(this), &pulse, 500000);
    fPreviews = std::make_unique<MediaPreview>(BMessenger(this));
    PostMessage('boot');
}
MainWindow::~MainWindow() { fPulse.reset(); fPreviews.reset(); fRpc.Stop(); Clear(fChats); Clear(fMessages); }
void MainWindow::ShowError(const std::string& error) {
    std::string text = DiagnosticText(error);
    fLastError = text; fStatus->SetText(text.c_str()); Log("ERROR " + text);
    fprintf(stderr, "Parla: %s\n", text.c_str());
    // Keep full diagnostics visible without stacking alerts for pending RPCs.
    if (!fErrorAlert.IsValid()) {
        auto* alert = new BAlert("Parla error", text.c_str(), "OK", "Diagnostics…");
        fErrorAlert = BMessenger(alert); alert->Go(new BInvoker(new BMessage('dtls'),this));
    }
}
std::string MainWindow::DiagnosticText(const std::string& text) const {
    std::string safe = text;
    for (const auto& secret : fSecrets) if (!secret.empty()) {
        size_t pos = 0;
        while ((pos = safe.find(secret, pos)) != std::string::npos) { safe.replace(pos, secret.size(), "[redacted]"); pos += 10; }
    }
    // Normalize invalid UTF-8 from stderr before handing it to native text views.
    return Json::parse(Json(safe).dump(-1, ' ', false, Json::error_handler_t::replace)).get<std::string>();
}
void MainWindow::Log(const std::string& text) {
    std::string safe = DiagnosticText(text);
    time_t now = time(nullptr); tm local{}; localtime_r(&now, &local);
    char stamp[32]; strftime(stamp, sizeof stamp, "%H:%M:%S", &local);
    fLog += std::string(stamp) + " " + safe + "\n";
    if (fLog.size() > 65536) {
        size_t cut = fLog.find('\n', fLog.size() - 65536);
        fLog.erase(0, cut == std::string::npos ? fLog.size() : cut + 1);
    }
    fLogChanged = true;
}
void MainWindow::Diagnostics() {
    std::string text = std::string("Parla ") + kAppVersion + " · " + std::to_string(sizeof(void*) * 8) + "-bit\n"
        + fConnectionDetails[fAccount] + "\nActive profile: " + std::to_string(fAccount)
        + (fReady ? " · RPC pipe open\n" : " · RPC disconnected\n")
        + "Last reply: " + (fLastReply ? std::to_string((system_time()-fLastReply)/1000000) + "s ago" : "none") + "\n"
        + "Last error: " + (fLastError.empty() ? "none" : fLastError);
    if (!fDiagnosticsWindow.IsValid()) fDiagnosticsWindow = BMessenger(new DiagnosticsWindow(text, fLog));
    else { BMessage update('logs'); update.AddString("summary",text.c_str()); update.AddString("text",fLog.c_str()); fDiagnosticsWindow.SendMessage(&update); }
}
void MainWindow::Call(const char* method, Json params, Callback callback, int timeout) {
    std::string operation(method);
    if (!params.empty() && params[0].is_number()) operation += " profile=" + params[0].dump();
    if (std::string(method) == "send_msg" && params.size() > 1) operation += " chat=" + params[1].dump();
    bool trace = std::string(method) != "get_next_event_batch";
    try {
        uint64_t id = fRpc.Call(method,params,timeout);
        operation = "RPC #" + std::to_string(id) + " " + operation;
        auto started = system_time();
        if (trace) Log(operation + " request"); // Never log passwords, setup codes or message bodies.
        fCallbacks[id] = [this,callback,operation,started,trace](const Json& response) {
            std::string elapsed = " (" + std::to_string((system_time() - started) / 1000) + " ms)";
            if (response.contains("error")) {
                ShowError(operation + elapsed + ": " + String(response["error"],"message","Chatmail operation failed"));
                if (callback) callback(Json{{"_rpcError", true},{"message",String(response["error"],"message")}});
            } else {
                auto result = response.value("result",Json());
                if (trace) Log(operation + elapsed + " result=" +
                    (result.is_primitive() && !result.is_string() ? result.dump() : std::string(result.type_name())));
                if (callback) callback(result);
            }
        };
    } catch (const std::exception& e) { ShowError(operation + ": " + e.what()); if (callback) callback(Json{{"_rpcError", true}}); }
}
void MainWindow::Start() {
    app_info info; be_app->GetAppInfo(&info);
    BPath app(&info.ref); app.GetParent(&app); app.Append("deltachat-rpc-server");
    const char* override = getenv("PARLA_RPC_SERVER");
    std::string executable = override ? override : app.Path();
    const char* accountsOverride = getenv("DC_ACCOUNTS_PATH");
    std::string accounts = accountsOverride ? accountsOverride : fSettings + "/accounts";
    fAccountsPath = accounts;
    fStartup = std::string("Parla ") + kAppVersion + " · " + std::to_string(sizeof(void*) * 8) + "-bit\nAccounts: " + accounts
        + "\nServer: " + executable + "\nTLS CA: "
        + (getenv("SSL_CERT_FILE") ? getenv("SSL_CERT_FILE") : "/boot/system/data/ssl/CARootCertificates.pem");
    fStartup += "\nLog: " + fSettings + "/diagnostics.log";
    rename((fSettings + "/diagnostics.log").c_str(),(fSettings + "/diagnostics.previous.log").c_str());
    Log(fStartup);
    create_directory(accounts.c_str(),0700); chmod(accounts.c_str(),0700);
    try {
        BMessenger target(this);
        fRpc.Start(executable,accounts,[target](const Json& response) {
            BMessage message(kRPC);
            message.AddString("json",response.dump(-1, ' ', false, Json::error_handler_t::replace).c_str());
            target.SendMessage(&message,static_cast<BHandler*>(nullptr),1000000);
        });
        Call("get_system_info",Json::array(),[this](const Json& result) {
            if (!result.is_object() || result.contains("_rpcError")) return;
            fReady = true; fStatus->SetText("Ready");
            if (fSmokeTest) {
                if (const char* marker = getenv("PARLA_SMOKE_MARKER")) std::ofstream(marker) << "GUI and Chatmail handshake OK\n";
                // Leave the native window visible briefly for CI's screenshot.
                BMessage quit(B_QUIT_REQUESTED);
                fPulse = std::make_unique<BMessageRunner>(BMessenger(this), &quit, 5000000, 1);
                return;
            }
            Events(); LoadAccounts();
        },20);
    } catch (const std::exception& e) { ShowError(e.what()); }
}
void MainWindow::LoadAccounts() {
    const auto request = ++fAccountListRequest;
    Call("get_all_accounts",Json::array(),[this,request](const Json& accounts) {
        if (request != fAccountListRequest || !accounts.is_array()) return;
        std::set<uint32> ids;
        while (auto* item = fAccounts->RemoveItem(int32(0))) delete item;
        for (const auto& account : accounts) {
            uint32 id = account.value("id",0u);
            if (!id || fDeletingAccounts.count(id)) continue;
            ids.insert(id);
            // Avoid holding the core's global accounts write lock while starting
            // every scheduler. Each profile starts independently and idempotently.
            if (String(account,"kind") != "Unconfigured" && !fSetupAccounts.count(id)
                && fStartedAccounts.insert(id).second) {
                Call("start_io",Json::array({id}),[this,id](const Json& result) {
                    if (!result.is_null()) fStartedAccounts.erase(id);
                    else { Log("Network tasks started profile=" + std::to_string(id)); Connection(id); }
                });
            }
            std::string label = String(account,"displayName","Profile " + std::to_string(id));
            if (String(account,"kind") == "Unconfigured") label += " (setup incomplete)";
            auto* m = new BMessage('acct'); m->AddUInt32("account",id);
            auto* item = new BMenuItem(label.c_str(),m); item->SetMarked(id == fAccount); fAccounts->AddItem(item);
            item->SetTarget(this);
        }
        if (fAccount && !ids.count(fAccount) && !fDeletingAccounts.count(fAccount)) {
            fAccount = 0; ++fChatRequest;
            if (fMediaWindow.IsValid()) fMediaWindow.SendMessage(B_QUIT_REQUESTED);
            ResetChat(); Clear(fChats); ClearPreviews();
        }
        if (!fAccount && !fSelecting && !ids.empty()) {
            Call("get_selected_account_id",Json::array(),[this,ids,request](const Json& selected) {
                if (request != fAccountListRequest || fAccount || fSelecting) return;
                uint32 id = selected.is_number_unsigned() ? selected.get<uint32>() : 0;
                SelectAccount(ids.count(id) ? id : *ids.begin());
            });
        }
        if (ids.empty() && !fSelecting && fDeletingAccounts.empty())
            fTitle->SetText("Create a profile to start chatting");
    });
}
void MainWindow::SaveDraft() {
    fDraftSaveAt = 0;
    if (!fAccount || !fChat) return;
    auto key = std::make_pair(fAccount,fChat);
    if (!fComposer->TextLength() && fAttachments.empty() && !fQuote) {
        if (fDrafts.erase(key)) WriteDrafts();
        return;
    }
    Json draft = {{"account",fAccount},{"chat",fChat},{"text",fComposer->Text()},
        {"attachments",fAttachments},{"quote",fQuote},{"quoteText",fQuoteText}};
    if (auto old = fDrafts.find(key); old != fDrafts.end() && old->second == draft) return;
    fDrafts[key] = std::move(draft);
    WriteDrafts();
}
void MainWindow::UpdateComposerHeight() {
    float height = fComposer->ComposeHeight();
    if (height == fComposeHeight) return;
    fComposeHeight = height;
    fComposerScroll->SetExplicitMinSize(BSize(180,height));
    fComposerScroll->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED,height));
}
void MainWindow::WriteDrafts() {
    Json all = Json::array();
    for (const auto& d : fDrafts)
        if (!String(d.second,"text").empty() || !d.second.at("attachments").empty() || d.second.value("quote",0u))
            all.push_back(d.second);
    std::string temp = fSettings + "/drafts.json.tmp";
    { std::ofstream file(temp); file << all.dump(); if (!file) { ShowError("Cannot save draft"); return; } }
    chmod(temp.c_str(),0600);
    if (rename(temp.c_str(),(fSettings + "/drafts.json").c_str()) != 0) ShowError("Cannot replace the saved drafts");
}
void MainWindow::SelectAccount(uint32 id, bool force) {
    if (!id || fDeletingAccounts.count(id)) return;
    fDesiredAccount = id;
    if (fSelecting) return; // Serialize core selection; IDs are never menu indexes.
    if (id == fAccount && !force) return;
    fSelecting = true;
    Call("select_account",Json::array({id}),[this,id](const Json& result) {
        fSelecting = false;
        if (fDesiredAccount != id) { SelectAccount(fDesiredAccount,true); return; }
        if (!result.is_null() || fDeletingAccounts.count(id)) { LoadAccounts(); return; }
        SaveDraft(); fAccount = id; ++fChatRequest;
        if (fMediaWindow.IsValid()) fMediaWindow.SendMessage(B_QUIT_REQUESTED);
        ResetChat(); Clear(fChats); ClearPreviews();
        for (int32 i = 0; i < fAccounts->CountItems(); ++i) {
            auto* item = fAccounts->ItemAt(i);
            item->SetMarked(item->Message() && item->Message()->GetUInt32("account",0) == id);
        }
        Log("Selected profile=" + std::to_string(id));
        RefreshChats(); Connection(id);
    });
}
void MainWindow::DraftLabel() {
    if (!fQuote) fQuoteText.clear();
    std::string label;
    if (fAttachments.size() == 1) label = AttachmentLabel(fAttachments.front());
    else if (!fAttachments.empty()) label = std::to_string(fAttachments.size()) + " attachments";
    fDraftLabel->SetText(label.c_str());
    fReplyLabel->SetText(("Replying to: " + (fQuoteText.empty() ? "message" : fQuoteText)).c_str());
    if (fAttachments.empty() && !fDraftBar->IsHidden()) fDraftBar->Hide();
    if (!fAttachments.empty() && fDraftBar->IsHidden()) fDraftBar->Show();
    if (!fQuote && !fReplyBar->IsHidden()) fReplyBar->Hide();
    if (fQuote && fReplyBar->IsHidden()) fReplyBar->Show();
}
void MainWindow::LoadPreviews() {
    if (!fShowPreviews) return;
    BRect visible = fMessages->Bounds();
    for (int32 i = 0; i < fMessages->CountItems(); ++i) {
        auto* item = static_cast<MessageItem*>(fMessages->ItemAt(i));
        if (!visible.Intersects(fMessages->ItemFrame(i))) { item->preview.reset(); continue; }
        if (!item->HasPreview() || item->preview) continue;
        item->preview = fPreviews->Get(String(item->data,"file"));
        if (item->preview) fMessages->InvalidateItem(i);
    }
}
void MainWindow::ClearPreviews() {
    for (int32 i = 0; i < fMessages->CountItems(); ++i)
        static_cast<MessageItem*>(fMessages->ItemAt(i))->preview.reset();
    fPreviews->Clear(); fMessages->Invalidate();
}
void MainWindow::Emoji(bool reaction) {
    auto selected = SelectedMessage();
    if (!fCanSend || fSending || (reaction && (!selected.value("id",0u) || selected.value("isInfo",false)))) return;
    BMessage result(reaction ? 'rcok' : 'emok');
    result.AddUInt32("account",fAccount); result.AddUInt32("chat",fChat);
    result.AddUInt32("message",selected.value("id",0u));
    result.AddUInt64("generation",fGeneration);
    new EmojiPicker(BMessenger(this),result,reaction);
}
void MainWindow::Relays(uint32 account) {
    if (!account || fDeletingAccounts.count(account)) return;
    Call("list_transports",Json::array({account}),[this,account](const Json& transports) {
        if (transports.is_array() && !fDeletingAccounts.count(account))
            new RelaysWindow(BMessenger(this),account,transports);
    });
}
void MainWindow::ChatInfo(uint32 account, uint32 chat) {
    if (!account || !chat) return;
    Call("get_full_chat_by_id",Json::array({account,chat}),[this,account](const Json& data) {
        if (account != fAccount || !data.is_object() || data.contains("_rpcError")) return;
        std::string name = String(data,"name","Chat");
        std::string type = String(data,"chatType");
        std::string details = "Conversation";
        if (type == "Group") details = "Group conversation";
        else if (type == "InBroadcast" || type == "OutBroadcast") details = "Broadcast channel";
        else if (type == "Mailinglist") details = "Mailing list";
        details += data.value("isEncrypted",false) ? "\nEnd-to-end encrypted" : "\nUnencrypted email";
        if (data.value("isMuted",false)) details += "\nNotifications muted";
        if (data.value("archived",false)) details += "\nArchived";
        uint32 timer = data.value("ephemeralTimer",0u);
        if (timer) details += "\nDisappearing messages after " + std::to_string(timer) + " seconds";
        auto members = data.value("contactIds",Json::array());
        if (members.empty()) { ShowTextWindow(name.c_str(),details); return; }
        Call("get_contacts_by_ids",Json::array({account,members}),[this,account,name,details,members,type](const Json& contacts) mutable {
            if (account != fAccount || !contacts.is_object() || contacts.contains("_rpcError")) return;
            details += type == "Single" ? "\n\nContact\n" : "\n\nMembers\n";
            for (const auto& id : members) {
                auto contact = contacts.value(id.dump(),Json::object());
                auto address = String(contact,"address");
                auto display = String(contact,"displayName",address);
                details += display;
                if (!address.empty() && address != display) details += " <" + address + ">";
                details += "\n";
                if (type == "Single") {
                    auto bio = String(contact,"status");
                    if (!bio.empty()) details += "\n" + bio + "\n";
                }
            }
            ShowTextWindow(name.c_str(),details);
        });
    });
}

void MainWindow::ChangeChat(uint32 account, uint32 chat, uint32 action) {
    if (!account || !chat || fDeletingAccounts.count(account)) return;
    auto refresh = [this,account](const Json& result) {
        if (result.is_null() && account == fAccount) RefreshChats();
    };
    if (action == 'crea' || action == 'cunr') {
        if (account == fAccount && chat == fChat) fKeepUnread = action == 'cunr' ? chat : 0;
        if (action == 'cunr') fSeen.erase({account,chat});
        Call(action == 'cunr' ? "markfresh_chat" : "marknoticed_chat",Json::array({account,chat}),
            [this,refresh,account,chat,action](const Json& result) {
                if (!result.is_null() && action == 'cunr' && account == fAccount && chat == fKeepUnread)
                    fKeepUnread = 0;
                refresh(result);
            });
        return;
    }
    if (action == 'cmon' || action == 'cmof') {
        Call("set_chat_mute_duration",Json::array({account,chat,{{"kind",action == 'cmon' ? "Forever" : "NotMuted"}}}),refresh);
        return;
    }
    if (action == 'cpin' || action == 'cunp' || action == 'cark' || action == 'unac') {
        const char* visibility = action == 'cpin' ? "Pinned" : (action == 'cark' ? "Archived" : "Normal");
        Call("set_chat_visibility",Json::array({account,chat,visibility}),refresh);
        return;
    }
    Call("get_full_chat_by_id",Json::array({account,chat}),[this,account,chat,action](const Json& data) {
        if (account != fAccount || !data.is_object() || data.contains("_rpcError")) return;
        if (action == 'arch') ChangeChat(account,chat,data.value("archived",false) ? 'unac' : 'cark');
        else if (action == 'cmtg') ChangeChat(account,chat,data.value("isMuted",false) ? 'cmof' : 'cmon');
        else if (action == 'cptg' && !data.value("archived",false))
            ChangeChat(account,chat,data.value("pinned",false) ? 'cunp' : 'cpin');
        else if (action == 'dcht') {
            std::string question = "Delete “" + String(data,"name","this chat") + "” and its message history?";
            auto* alert = new BAlert("Delete chat",question.c_str(),"Cancel","Delete",nullptr,
                B_WIDTH_AS_USUAL,B_WARNING_ALERT);
            alert->SetShortcut(0,B_ESCAPE);
            auto* result = new BMessage('dkok');
            result->AddUInt32("account",account); result->AddUInt32("chat",chat);
            alert->Go(new BInvoker(result,BMessenger(this)));
        }
    });
}

void MainWindow::Notify(uint32 account, uint32 chat) {
    if (!fNotifications || !account || !chat || (IsActive() && !IsMinimized() && account == fAccount && chat == fChat)) return;
    Call("is_chat_muted",Json::array({account,chat}),[this,account,chat](const Json& muted) {
        if (!fNotifications || muted != false || (IsActive() && !IsMinimized() && account == fAccount && chat == fChat)) return;
        BNotification notification(B_INFORMATION_NOTIFICATION);
        notification.SetGroup(kAppName);
        notification.SetTitle("New message");
        notification.SetContent("Open Parla to read your messages.");
        notification.SetOnClickApp(kAppSignature); notification.Send();
    });
}

void MainWindow::ResetChat() {
    fChat = fQuote = fKeepUnread = 0; ++fGeneration;
    fRefreshing = fRefreshAgain = false;
    fHistoryEnd = 0;
    fAttachments.clear(); fComposer->SetText("");
    DraftLabel(); Clear(fMessages); SetComposeEnabled(false);
    if (!fAccept->IsHidden()) fAccept->Hide();
    if (!fOlder->IsHidden()) fOlder->Hide();
    if (!fNewer->IsHidden()) fNewer->Hide();
    if (!fLatest->IsHidden()) fLatest->Hide();
    if (!fPinned->IsHidden()) fPinned->Hide();
    fTitle->SetText("Select a conversation");
}
void MainWindow::RefreshChats() {
    fChatSearchAt = 0;
    if (!fReady || !fAccount) return;
    uint32 account = fAccount; uint64_t request = ++fChatRequest;
    std::string query = fSearch->Text();
    if (query.find_first_not_of(" \t\r\n") == std::string::npos) query.clear();
    Call("get_chatlist_entries",Json::array({account,fArchived && query.empty() ? 1 : 0,query.empty() ? Json() : Json(query),nullptr}),
        [this,account,request](const Json& ids) {
        if (!ids.is_array() || account != fAccount || request != fChatRequest) return;
        Call("get_chatlist_items_by_entries",Json::array({account,ids}),[this,ids,account,request](const Json& items) {
            if (!items.is_object() || account != fAccount || request != fChatRequest) return;
            Clear(fChats); int32 selected = -1;
            for (const auto& id : ids) {
                auto key = std::to_string(id.get<uint32>());
                if (!items.contains(key)) continue;
                const auto& item = items[key];
                if (String(item,"kind") != "ChatListItem") continue;
                if (fArchived && !item.value("isArchived",false)) continue;
                if (id.get<uint32>() == fChat) selected = fChats->CountItems();
                fChats->AddItem(new ChatItem(item));
            }
            if (selected >= 0) fChats->Select(selected);
        });
    });
}
void MainWindow::ShowArchived(bool archived) {
    fArchived = archived;
    fArchivedMenu->SetMarked(archived);
    fArchiveButton->SetLabel(archived ? "Back to chats" : "Archived chats");
    RefreshChats();
}

void MainWindow::SearchMessages(uint32 account, uint32 chat, const std::string& query) {
    if (!account || account != fAccount || query.find_first_not_of(" \t\r\n") == std::string::npos) return;
    uint64_t serial = ++fResultSerial;
    Call("search_messages",Json::array({account,query,chat ? Json(chat) : Json()}),
        [this,account,chat,serial](const Json& results) {
            if (account != fAccount || serial != fResultSerial || !results.is_array()) return;
            fResultAccount = account;
            fResultChat = 0; fResultCategory = 0;
            fResultTitle = chat ? "Find in conversation" : "Find messages in all chats";
            fResultIDs = results.get<std::vector<uint32>>();
            // The core's in-chat search returns oldest first. Show newest matches first.
            if (chat) std::reverse(fResultIDs.begin(),fResultIDs.end());
            MessageResultPage(serial,0);
        });
}

void MainWindow::MessageResultPage(uint64_t serial, size_t offset) {
    constexpr size_t pageSize = 50;
    if (serial != fResultSerial || fResultAccount != fAccount || offset > fResultIDs.size()) return;
    const size_t total = fResultIDs.size(), end = std::min(total,offset + pageSize);
    std::vector<uint32> ids(fResultIDs.begin() + offset,fResultIDs.begin() + end);
    Call(fResultChat ? "get_messages" : "message_ids_to_search_results",Json::array({fAccount,ids}),
        [this,serial,offset,end,total,ids](const Json& rows) {
        if (serial != fResultSerial || fResultAccount != fAccount || !rows.is_object() || rows.contains("_rpcError")) return;
        std::vector<Choice> choices;
        for (auto id : ids) {
            auto row = rows.find(std::to_string(id));
            if (row == rows.end()) continue;
            std::string label;
            if (fResultChat) {
                if (String(*row,"kind") != "message") continue;
                auto body = String(*row,"text");
                auto file = String(*row,"fileName");
                label = String(row->value("sender",Json::object()),"displayName","Message") + ": ";
                if (!file.empty()) label += file + (body.empty() ? "" : " · ");
                label += body;
                if (String(*row,"downloadState","Done") != "Done") label += " · download available";
            } else label = String(*row,"chatName") + " · " + String(*row,"authorName") + ": " + String(*row,"message","Message");
            if (label.size() > 400) {
                size_t limit = 400;
                while ((static_cast<unsigned char>(label[limit]) & 0xc0) == 0x80) --limit;
                label.resize(limit); label += "…";
            }
            choices.push_back({std::move(label),id,row->value("chatId",fResultChat),
                fResultChat ? fResultArchived : row->value("isChatArchived",false)});
        }
        BMessage open('rsgo'), previous('rspg'), next('rspg'), categories('medi');
        open.AddUInt32("account",fAccount);
        previous.AddUInt64("serial",serial); previous.AddUInt64("offset",offset > pageSize ? offset - pageSize : 0);
        next.AddUInt64("serial",serial); next.AddUInt64("offset",end);
        std::string status = total ? std::to_string(offset + 1) + "–" + std::to_string(end) + " of " + std::to_string(total)
            : "No messages found";
        if (total == 1000 && fResultTitle == "Find messages in all chats") status += "+";
        ChoicePage page;
        page.status = status.c_str();
        page.previous = offset ? &previous : nullptr;
        page.next = end < total ? &next : nullptr;
        if (fResultCategory) {
            categories.AddUInt32("account",fAccount); categories.AddUInt32("chat",fResultChat);
            page.alternative = &categories;
            page.alternativeLabel = "Categories…";
            page.secondaryAction = 'gatt';
            page.secondaryLabel = "Open / Download";
        }
        new ChoiceWindow(fResultTitle.c_str(),std::move(choices),BMessenger(this),open,"Go to message",page);
    });
}
void MainWindow::BrowseMessages(uint32 account, uint32 chat, uint32 category) {
    if (!account || account != fAccount || !chat || category > std::size(kMediaCategories)) return;
    uint64_t serial = ++fResultSerial;
    Call("get_basic_chat_info",Json::array({account,chat}),[this,account,chat,category,serial](const Json& info) {
        if (account != fAccount || serial != fResultSerial || !info.is_object() || info.contains("_rpcError")) return;
        const char* method = "get_pinned_messages";
        Json params = Json::array({account,chat});
        std::string title = "Pinned messages";
        if (category) {
            auto& types = kMediaCategories[category - 1];
            method = "get_chat_media";
            params.push_back(types.primary);
            params.push_back(types.second ? Json(types.second) : Json());
            params.push_back(types.third ? Json(types.third) : Json());
            title = types.label;
        }
        Call(method,std::move(params),[this,account,chat,serial,category,title,archived = info.value("archived",false)](const Json& ids) {
            if (account != fAccount || serial != fResultSerial || !ids.is_array()) return;
            fResultAccount = account; fResultChat = chat; fResultCategory = category;
            fResultArchived = archived;
            fResultTitle = title;
            fResultIDs = ids.get<std::vector<uint32>>();
            std::reverse(fResultIDs.begin(),fResultIDs.end());
            MessageResultPage(serial,0);
        });
    });
}

void MainWindow::UpdatePins() {
    if (!fAccount || !fChat) return;
    const uint64_t request = ++fPinRequest;
    Call("get_pinned_messages",Json::array({fAccount,fChat}),[this,generation = fGeneration,request](const Json& ids) {
        if (generation != fGeneration || request != fPinRequest || !ids.is_array()) return;
        if (ids.empty()) { if (!fPinned->IsHidden()) fPinned->Hide(); }
        else {
            fPinned->SetLabel(("Pinned messages (" + std::to_string(ids.size()) + ")").c_str());
            if (fPinned->IsHidden()) fPinned->Show();
        }
    });
}

void MainWindow::ChooseChat(uint32 account, uint32 id) {
    if (!account || account != fAccount) return;
    constexpr int kForwardTargets = 0x08 | 0x02;  // FOR_FORWARDING | NO_SPECIALS
    auto show = [this,account,id](const Json& ids) {
        Call("get_chatlist_items_by_entries",Json::array({account,ids}),[this,account,id,ids](const Json& items) {
            if (account != fAccount || !items.is_object() || items.contains("_rpcError")) return;
            std::vector<Choice> choices;
            for (const auto& chat : ids) {
                auto row = items.find(chat.dump());
                if (row == items.end() || String(*row,"kind") != "ChatListItem") continue;
                bool archived = row->value("isArchived",false);
                choices.push_back({String(*row,"name","Chat") + (archived ? " · archived" : ""),
                    chat.get<uint32>(),0,archived,row->value("freshMessageCounter",0u) != 0});
            }
            if (choices.empty()) { fStatus->SetText("No chats available"); return; }
            BMessage result(id ? 'fwok' : 'qcok');
            result.AddUInt32("account",account); result.AddUInt32("message",id);
            new ChoiceWindow(id ? "Forward message" : "Switch chat",std::move(choices),BMessenger(this),result,
                id ? "Forward" : "Open chat");
        });
    };
    Call("get_chatlist_entries",Json::array({account,id ? kForwardTargets : 2,nullptr,nullptr}),
        [this,account,id,show](const Json& ids) {
            if (account != fAccount || !ids.is_array()) return;
            if (id) show(ids);
            else Call("get_chatlist_entries",Json::array({account,1,nullptr,nullptr}),
                [this,account,ids,show](const Json& archived) {
                    if (account != fAccount || !archived.is_array()) return;
                    Json all = ids;
                    for (const auto& item : archived) all.push_back(item);
                    show(all);
                });
        });
}

void MainWindow::OpenContact(uint32 account, uint32 contact) {
    if (!contact || account != fAccount) return;
    Call("create_chat_by_contact_id",Json::array({account,contact}),[this,account](const Json& chat) {
        if (account != fAccount || !chat.is_number_unsigned()) return;
        Call("get_full_chat_by_id",Json::array({account,chat}),[this,account,id = chat.get<uint32>()](const Json& info) {
            if (account != fAccount || !info.is_object() || info.contains("_rpcError")) return;
            fSearch->SetText(""); ShowArchived(info.value("archived",false));
            SelectChat(id,0,info.value("freshMessageCounter",0u) != 0);
        });
    });
}

void MainWindow::ChooseContact(uint32 account, uint32 chat, bool remove) {
    if (!account || account != fAccount) return;
    auto show = [this,account,chat,remove](const Json& contacts, const Json& members) {
        if (account != fAccount) return;
        std::vector<Choice> choices;
        auto add = [&](const Json& contact) {
            uint32 id = contact.value("id",0u);
            if (!id || (chat && id == 1) || (!remove && std::find(members.begin(),members.end(),Json(id)) != members.end())) return;
            auto address = String(contact,"address"), label = String(contact,"displayName",address);
            if (!address.empty() && address != label) label += " <" + address + ">";
            if (!chat) label += contact.value("isKeyContact",false) ? " · encrypted" : " · email";
            choices.push_back({std::move(label),id});
        };
        for (const auto& contact : contacts) add(contact);
        BMessage result(remove ? 'rmmb' : (chat ? 'pkmb' : 'pkct')), address('nwad');
        result.AddUInt32("account",account); result.AddUInt32("chat",chat);
        address.AddUInt32("account",account);
        ChoicePage page;
        if (!chat) { page.alternative = &address; page.alternativeLabel = "New email contact…"; }
        if (choices.empty()) page.status = chat ? "No contacts to choose from" : "No known contacts";
        new ChoiceWindow(remove ? "Remove group member" : (chat ? "Add member" : "New chat"),
            std::move(choices),BMessenger(this),result,remove ? "Remove…" : (chat ? "Add" : "Open chat"),page);
    };
    if (!chat) {
        Call("get_contacts",Json::array({account,0,nullptr}),[this,account,show](const Json& keys) {
            if (account != fAccount || !keys.is_array()) return;
            Call("get_contacts",Json::array({account,4,nullptr}),[show,keys](const Json& addresses) {
                if (!addresses.is_array()) return;
                Json contacts = keys;
                for (const auto& contact : addresses) contacts.push_back(contact);
                show(contacts,Json::array());
            });
        });
    } else Call("get_chat_contacts",Json::array({account,chat}),[this,account,remove,show](const Json& members) {
        if (account != fAccount || !members.is_array()) return;
        const char* method = remove ? "get_contacts_by_ids" : "get_contacts";
        Json params = remove ? Json::array({account,members}) : Json::array({account,0,nullptr});
        Call(method,std::move(params),[show,members,remove](const Json& data) {
            if (data.contains("_rpcError") || (!data.is_object() && !data.is_array())) return;
            show(data,remove ? Json::array() : members);
        });
    });
}

void MainWindow::GroupAction(uint32 account, uint32 chat, uint32 action) {
    if (!account || !chat || account != fAccount) return;
    Call("get_full_chat_by_id",Json::array({account,chat}),[this,account,chat,action](const Json& info) {
        if (account != fAccount || !info.is_object() || info.contains("_rpcError")) return;
        auto type = String(info,"chatType"), name = String(info,"name","Conversation");
        bool group = type == "Group" && info.value("selfInGroup",false);
        bool editable = (group || type == "OutBroadcast") && info.value("isEncrypted",false);
        if (action == 'ephr') {
            if (!info.value("canSend",false) || type == "OutBroadcast" || type == "InBroadcast") {
                fStatus->SetText("Disappearing messages are unavailable in this conversation"); return;
            }
            std::vector<Choice> choices{{"Off",0},{"30 seconds",30},{"5 minutes",300},{"1 hour",3600},
                {"1 day",86400},{"1 week",604800},{"4 weeks",2419200}};
            uint32 timer = info.value("ephemeralTimer",0u);
            std::string status = timer ? "Current timer: " + std::to_string(timer) + " seconds" : "Current timer: Off";
            BMessage result('epok');
            result.AddUInt32("account",account); result.AddUInt32("chat",chat);
            ChoicePage page; page.status = status.c_str();
            new ChoiceWindow("Disappearing messages",std::move(choices),BMessenger(this),result,"Set timer",page);
        } else if (action == 'lvgr' && group) {
            auto* alert = new BAlert("Leave group",("Leave “" + name + "”? You can still read its message history.").c_str(),
                "Cancel","Leave",nullptr,B_WIDTH_AS_USUAL,B_WARNING_ALERT);
            alert->SetShortcut(0,B_ESCAPE);
            auto* result = new BMessage('lvok');
            result->AddUInt32("account",account); result->AddUInt32("chat",chat);
            alert->Go(new BInvoker(result,BMessenger(this)));
        } else if (editable && (action == 'memb' || action == 'remm')) ChooseContact(account,chat,action == 'remm');
        else if (editable && action == 'rnch') {
            BMessage result('rnok');
            result.AddUInt32("account",account); result.AddUInt32("chat",chat);
            new FormWindow("Rename conversation","This name is visible to other members.",{{"Name:",name}},
                BMessenger(this),result,"Rename");
        } else fStatus->SetText("This action is unavailable in this conversation");
    });
}
void MainWindow::SetComposeEnabled(bool enabled) {
    fEmoji->SetEnabled(enabled && !fSending);
    fCancelReply->SetEnabled(enabled && !fSending); fRemoveAttachment->SetEnabled(enabled && !fSending);
    fReviewAttachments->SetEnabled(enabled && !fSending);
    fCanSend = enabled; fComposer->MakeEditable(enabled && !fSending);
    fSend->SetEnabled(enabled && !fSending); fAttach->SetEnabled(enabled && !fSending);
}
void MainWindow::SelectChat(uint32 id, uint32 target, bool unread) {
    if (!id) return;
    if (id == fChat) {
        if (target) RefreshMessages(HistoryMove::Keep,target,true);
        return;
    }
    SaveDraft(); ResetChat(); fChat = id; UpdatePins();
    fTitle->SetText("Loading conversation…");
    RestoreDraft();
    if (unread && !target) {
        fRefreshing = true;
        Call("get_first_unread_message_of_chat",Json::array({fAccount,id}),
            [this,generation = fGeneration,request = fMessageRequest](const Json& first) {
                if (fGeneration != generation || fMessageRequest != request) return;
                fRefreshing = fRefreshAgain = false;
                RefreshMessages(HistoryMove::Keep,first.is_number_unsigned() ? first.get<uint32>() : 0u);
            });
    } else RefreshMessages(HistoryMove::Keep,target,target != 0);
}
void MainWindow::RestoreDraft() {
    auto draft = fDrafts.find({fAccount,fChat});
    if (draft == fDrafts.end()) {
        fComposer->SetText(""); fAttachments.clear(); fQuote = 0; fQuoteText.clear();
    } else {
        fComposer->SetText(String(draft->second,"text").c_str());
        fAttachments = draft->second.at("attachments"); fQuote = draft->second.value("quote",0u);
        fQuoteText = String(draft->second,"quoteText");
    }
    DraftLabel();
}
void MainWindow::RefreshMessages(HistoryMove move, uint32 target, bool selectTarget) {
    if (!fAccount || !fChat) return;
    if (fRefreshing && move == HistoryMove::Keep && !target) { fRefreshAgain = true; return; }
    fRefreshing = true;
    uint64_t generation = fGeneration, request = ++fMessageRequest;
    uint32 account = fAccount, chat = fChat;
    Call("get_full_chat_by_id",Json::array({account,chat}),[this,generation,request](const Json& data) {
        if (generation != fGeneration || request != fMessageRequest || !data.is_object() || data.contains("_rpcError")) return;
        fTitle->SetText((String(data,"name") + (data.value("isEncrypted",false) ? "" : " · unencrypted email")).c_str());
        SetComposeEnabled(data.value("canSend",false));
        bool request = data.value("isContactRequest",false);
        if (request && fAccept->IsHidden()) fAccept->Show();
        else if (!request && !fAccept->IsHidden()) fAccept->Hide();
    });
    Call("get_message_ids",Json::array({account,chat,false,false}),
        [this,generation,request,account,move,target,selectTarget](const Json& all) {
        if (generation != fGeneration || request != fMessageRequest) return;
        if (!all.is_array()) { fRefreshing = fRefreshAgain = false; return; }
        auto history = all.get<std::vector<uint32_t>>();
        auto range = ConversationPage(history,fHistoryEnd,move,target);
        bool more = range.end < history.size();
        uint32 last = more ? history[range.end - 1] : 0;
        Json ids(std::vector<uint32_t>(history.begin() + range.first,history.begin() + range.end));
        Call("get_messages",Json::array({account,ids}),
            [this,generation,request,ids,move,target,selectTarget,range,more,last](const Json& objects) {
            if (generation != fGeneration || request != fMessageRequest) return;
            fRefreshing = false;
            if (!objects.is_object() || objects.contains("_rpcError")) { fRefreshAgain = false; return; }
            fHistoryEnd = last;
            for (auto item : {std::make_pair(fOlder,range.first > 0),
                    std::make_pair(fNewer,more),std::make_pair(fLatest,more)}) {
                if (item.second && item.first->IsHidden()) item.first->Show();
                else if (!item.second && !item.first->IsHidden()) item.first->Hide();
            }
            BRect bounds = fMessages->Bounds();
            float lastBottom = fMessages->CountItems() ? fMessages->ItemFrame(fMessages->CountItems()-1).bottom : 0;
            bool bottom = bounds.bottom >= lastBottom - 10;
            uint32 selection = SelectedMessage().value("id",0u);
            // Preserve both selection and scroll position when updating delivery receipts.
            uint32 anchor = 0; float offset = 0;
            int32 top = fMessages->IndexOf(BPoint(2,bounds.top + 1));
            if (auto* item = dynamic_cast<MessageItem*>(fMessages->ItemAt(top))) {
                anchor = item->data.value("id",0u); offset = bounds.top - fMessages->ItemFrame(top).top;
            }
            Clear(fMessages); int32 anchorIndex = -1, selected = -1, jumpIndex = -1;
            int64 day = -1;
            for (const auto& id : ids) {
                std::string key = std::to_string(id.get<uint32>());
                if (!objects.contains(key) || String(objects[key],"kind") != "message") continue;
                if (id == anchor) anchorIndex = fMessages->CountItems();
                if (id == selection) selected = fMessages->CountItems();
                if (target && id == target) jumpIndex = fMessages->CountItems();
                int64 nextDay = MessageItem::Day(objects[key]);
                auto* item = new MessageItem(objects[key],nextDay != day && nextDay >= 0);
                day = nextDay;
                item->previewsEnabled = fShowPreviews;
                fMessages->AddItem(item);
            }
            if (selectTarget && jumpIndex >= 0) { selected = jumpIndex; fMessages->MakeFocus(); }
            if (selected >= 0) fMessages->Select(selected);
            const float end = fMessages->CountItems() ? fMessages->ItemFrame(fMessages->CountItems()-1).bottom : 0;
            const float maxScroll = std::max(0.0f,end - fMessages->Bounds().Height());
            float scroll = 0;
            if (jumpIndex >= 0) scroll = fMessages->ItemFrame(jumpIndex).top;
            else if (move == HistoryMove::Latest || (bottom && move == HistoryMove::Keep && !more)) scroll = maxScroll;
            else if (anchorIndex >= 0) scroll = fMessages->ItemFrame(anchorIndex).top + offset;
            else if (move == HistoryMove::Earlier) scroll = maxScroll;
            fMessages->ScrollTo(0,std::clamp(scroll,0.0f,maxScroll));
            if (selectTarget && jumpIndex < 0)
                fStatus->SetText(range.foundTarget ? "Could not load that message" : "That message is no longer available");
            if (++fConnectionTicks >= 20) { fConnectionTicks = 0; Connection(fAccount); }
            LoadPreviews(); MarkVisible();
            if (fRefreshAgain) { fRefreshAgain = false; RefreshMessages(); }
        });
    });
}
void MainWindow::MarkVisible() {
    if (!fReady || !IsActive() || IsMinimized() || !fAccount || !fChat || fKeepUnread == fChat) return;
    Json ids = Json::array(); BRect bounds = fMessages->Bounds();
    for (int32 i = 0; i < fMessages->CountItems(); ++i) {
        auto* item = static_cast<MessageItem*>(fMessages->ItemAt(i));
        BRect row = fMessages->ItemFrame(i);
        if (row.top >= bounds.top && row.bottom <= bounds.bottom
            && item->data.value("fromId",0) != 1 && item->data.value("state",0) < 16)
            ids.push_back(item->data.value("id",0u));
    }
    if (ids.empty()) return;
    auto key = std::make_pair(fAccount,fChat); std::string signature = ids.dump();
    if (fSeen[key] == signature) return;
    fSeen[key] = signature;
    Call("markseen_msgs",Json::array({fAccount,ids}),[this,key,signature](const Json& result) {
        if (!result.is_null() && fSeen[key] == signature) fSeen.erase(key);
    });
}
void MainWindow::Events() {
    if (!fReady || fEventsPending) return;
    fEventsPending = true;
    Call("get_next_event_batch",Json::array(),[this](const Json& events) {
        fEventsPending = false;
        if (!events.is_array()) { fEventRetryTicks = 10; return; }
        bool chats = false, messages = false, pins = false;
        std::set<std::pair<uint32,uint32>> incoming;
        for (const auto& event : events) {
            auto data = event.value("event",Json::object());
            std::string kind = String(data,"kind"); uint32 account = event.value("contextId",0u);
            if (kind == "IncomingMsg") incoming.emplace(account,data.value("chatId",0u));
            std::string detail = String(data,"msg",String(data,"comment"));
            if (!detail.empty() || kind == "MsgFailed" || kind == "MsgDelivered" || kind == "ConfigureProgress")
                Log("Core profile=" + std::to_string(account) + " " + kind + " " + detail
                    + (data.contains("msgId") ? " message=" + data["msgId"].dump() : ""));
            if (kind == "AccountsChanged" || kind == "AccountChanged") LoadAccounts();
            if (kind == "MsgFailed") {
                uint32 msg = data.value("msgId",0u);
                Call("get_message",Json::array({account,msg}),[this,account,msg](const Json& value) {
                    if (value.is_object() && !value.contains("_rpcError"))
                        ShowError("Sending failed · profile " + std::to_string(account) + " · message " + std::to_string(msg)
                            + ": " + String(value,"error","See Diagnostics for server details."));
                });
            }
            if (account != fAccount) continue;
            if (kind == "Error") ShowError(String(data,"msg"));
            if (kind == "ConfigureProgress" || kind == "ImexProgress") {
                int progress = data.value("progress", 0);
                std::string text = kind == "ImexProgress" ? "Transferring profile: " : "Configuring profile: ";
                text += std::to_string(progress / 10) + "%";
                std::string comment = String(data, "comment");
                if (!comment.empty()) text += " · " + comment;
                fStatus->SetText(text.c_str());
            }
            if (kind == "MsgsChanged" || kind == "IncomingMsg" || kind == "MsgsNoticed" || kind == "ChatlistChanged"
                || kind == "ChatlistItemChanged" || kind == "ChatModified") chats = true;
            if (kind == "MsgsChanged" || kind == "IncomingMsg" || kind == "MsgDelivered" || kind == "MsgRead"
                || kind == "MsgFailed" || kind == "ChatModified" || kind == "ReactionsChanged") messages = true;
            if (kind == "PinnedMessagesChanged" && data.value("chatId",0u) == fChat) pins = messages = true;
            if (kind == "ConnectivityChanged") Connection(account);
            if (kind == "MsgDelivered") fStatus->SetText("Message sent to server");
        }
        for (const auto& item : incoming) Notify(item.first,item.second);
        if (chats) RefreshChats();
        if (messages) RefreshMessages();
        if (pins) UpdatePins();
        Events();
    },0);
}
void MainWindow::Connection(uint32 account) {
    if (!account || fDeletingAccounts.count(account) || !fConnectionPending.insert(account).second) return;
    Call("get_connectivity_html",Json::array({account}),[this,account](const Json& html) {
        fConnectionPending.erase(account);
        if (fDeletingAccounts.count(account)) return;
        std::string detail = html.is_string() ? DiagnosticText(ConnectivityText(html.get<std::string>()))
            : "Connectivity query failed · see last RPC error below";
        if (fConnectionDetails[account] != detail) {
            fConnectionDetails[account] = detail;
            Log("Connectivity profile=" + std::to_string(account) + "\n" + detail);
        }
    },20);
}
void MainWindow::Send() {
    if (!fReady || !fCanSend || fSending || (!fComposer->TextLength() && fAttachments.empty())) return;
    SaveDraft(); fSending = true; SetComposeEnabled(fCanSend); fStatus->SetText("Sending…");
    SendNext(fAccount,fChat);
}

void MainWindow::SendNext(uint32 account, uint32 chat) {
    auto key = std::make_pair(account,chat);
    auto draft = fDrafts.find(key);
    if (draft == fDrafts.end() || fDeletingAccounts.count(account)) { FinishSend(account,chat); return; }
    Json data = {{"text",String(draft->second,"text")}};
    const auto& attachments = draft->second.at("attachments");
    if (!attachments.empty()) {
        data["file"] = String(attachments.front(),"file");
        auto type = String(attachments.front(),"type");
        if (!type.empty()) data["viewtype"] = type;
    }
    uint32 quote = draft->second.value("quote",0u);
    if (quote) data["quotedMessageId"] = quote;
    Call("send_msg",Json::array({account,chat,data}),[this,account,chat,key](const Json& result) {
        auto sent = fDrafts.find(key);
        if (!result.is_number_unsigned() || sent == fDrafts.end()) { FinishSend(account,chat); return; }
        auto& pending = sent->second.at("attachments");
        if (!pending.empty()) pending.erase(pending.begin());
        bool more = !pending.empty();
        if (more) {
            sent->second["text"] = ""; sent->second["quote"] = 0u; sent->second["quoteText"] = "";
        } else fDrafts.erase(sent);
        WriteDrafts();
        if (account == fAccount && chat == fChat) RestoreDraft();
        if (more) SendNext(account,chat);
        else {
            if (account == fAccount && chat == fChat) fStatus->SetText("Message queued · waiting for server");
            FinishSend(account,chat);
        }
    });
}

void MainWindow::FinishSend(uint32 account, uint32 chat) {
    fSending = false;
    SetComposeEnabled(fCanSend); RefreshChats();
    if (account == fAccount && chat == fChat) RefreshMessages();
}
Json MainWindow::SelectedMessage() const {
    auto* item = dynamic_cast<MessageItem*>(fMessages->ItemAt(fMessages->CurrentSelection()));
    return item ? item->data : Json::object();
}
void MainWindow::Form(const char* title, const char* help, std::vector<FormField> fields, uint32 what, const char* action, uint32 retryAccount) {
    BMessage message(what);
    if (retryAccount) message.AddUInt32("retryAccount", retryAccount);
    message.AddUInt32("account",fAccount); message.AddUInt32("chat",fChat);
    message.AddUInt32("message",SelectedMessage().value("id",0u));
    new FormWindow(title,help,std::move(fields),BMessenger(this),message,action);
}
void MainWindow::CreateProfile(const BMessage& message) {
    std::string name = Field(message,"field0"), credential = Field(message,"field1"), secret = Field(message,"field2");
    if (name.empty()) { ShowError("Enter a display name"); return; }
    uint32 action = message.what;
    if ((action == 'crml' || action == 'crlk') && credential.empty()) {
        ShowError(action == 'crml' ? "Enter an email address" : "Enter a second-device setup code"); return;
    }
    if (!fSetupAccounts.empty()) { ShowError("A profile setup is still running. Wait for it to finish before retrying."); return; }
    auto setup = [this,name,credential,secret,action](const Json& result) {
        if (!result.is_number_unsigned()) return;
        uint32 id = result.get<uint32>();
        fSetupAccounts.insert(id);
        if (!credential.empty()) fSecrets.push_back(credential);
        if (!secret.empty()) fSecrets.push_back(secret);
        SelectAccount(id); LoadAccounts(); fStatus->SetText("Setting up profile…");
        auto done = [this,id](const Json& result) {
            if (String(result,"message").find("result is unknown") != std::string::npos) {
                Call("stop_ongoing_process",Json::array({id}),[this,id](const Json& stopped) {
                    if (stopped.is_null()) fSetupAccounts.erase(id);
                });
                return;
            }
            fSetupAccounts.erase(id);
            if (result.is_object() && result.contains("_rpcError")) { LoadAccounts(); return; }
            Call("is_configured",Json::array({id}),[this,id](const Json& configured) {
                LoadAccounts();
                if (configured == true) Call("start_io",Json::array({id}),[this,id](const Json& started) {
                    if (started.is_null() && id == fAccount) { RefreshChats(); fStatus->SetText("Profile ready"); }
                });
                else if (configured == false) ShowError("Profile setup incomplete. Open Profile settings to choose how to finish setup.");
            });
        };
        Call("set_config",Json::array({id,"displayname",name}),[this,id,credential,secret,action,done](const Json& setName) {
            if (!setName.is_null()) { done(setName); return; }
            if (action == 'crml') {
                // Use the current API. Legacy configure() reads unrelated stored keys.
                Call("add_or_update_transport",Json::array({id,Json{{"addr",credential},{"password",secret}}}),done,300);
            } else if (action == 'crlk') Call("get_backup",Json::array({id,credential}),done,300);
            else Call("init_transports",Json::array({id,credential.empty() ? Json() : Json(credential)}),done,300);
        });
    };
    uint32 retry = message.GetUInt32("retryAccount", 0);
    if (retry) Call("is_configured",Json::array({retry}),[this,retry,setup](const Json& configured) {
        if (configured == false) setup(Json(retry));
        else if (configured == true) ShowError("This profile is already configured. Open Diagnostics to investigate connectivity.");
    });
    else { fStatus->SetText("Creating profile…"); Call("add_account",Json::array(),setup); }
}
void MainWindow::ProfileSettings(uint32 account) {
    if (!account) return;
    Call("get_config",Json::array({account,"displayname"}),[this,account](const Json& name) {
        if (!name.is_string() && !name.is_null()) return;
        Call("is_configured",Json::array({account}),[this,account,name](const Json& configured) {
            if (!configured.is_boolean()) return;
            Call("list_transports",Json::array({account}),[this,account,name,configured](const Json& transports) {
                if (!transports.is_array() || account != fAccount) return;
                std::string details = "Profile " + std::to_string(account)
                    + (configured == true ? " · configured\n" : " · setup incomplete\nChoose Chatmail, existing email or device transfer below.\n");
                for (const auto& transport : transports) details += "\nEmail: " + String(transport,"addr")
                    + "\nIMAP: " + String(transport,"imapServer","automatic")
                    + " · SMTP: " + String(transport,"smtpServer","automatic") + "\n";
                details += "\nAccounts folder: " + fAccountsPath;
                new ProfileWindow(BMessenger(this),account,name.is_string() ? name.get<std::string>() : "",details,configured == true);
            });
        });
    });
}
void MainWindow::RemoveProfile(uint32 account) {
    if (!account) return;
    if (fSetupAccounts.count(account)) { ShowError("Wait for profile setup to finish before deleting it."); return; }
    auto* alert = new BAlert("Delete profile", ("Permanently delete profile " + std::to_string(account)
        + " and its messages and attachments from this computer? Other devices are unaffected.\n\nFolder: "
        + fAccountsPath).c_str(), "Cancel", "Delete", nullptr, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
    auto* result = new BMessage('rmac'); result->AddUInt32("account",account);
    alert->Go(new BInvoker(result,this));
}
void MainWindow::DeleteProfile(uint32 account) {
    if (!account || fSetupAccounts.count(account) || !fDeletingAccounts.insert(account).second) return;
    ++fAccountListRequest;
    LoadAccounts(); fStatus->SetText("Deleting profile…");
    Call("remove_account",Json::array({account}),[this,account](const Json& result) {
        if (!result.is_null()) { fDeletingAccounts.erase(account); LoadAccounts(); return; }
        ++fAccountListRequest;
        if (fDesiredAccount == account) fDesiredAccount = 0;
        if (fAccount == account) {
            fAccount = 0; ++fChatRequest;
            if (fMediaWindow.IsValid()) fMediaWindow.SendMessage(B_QUIT_REQUESTED);
            ResetChat(); Clear(fChats); ClearPreviews();
        }
        for (auto i = fDrafts.begin(); i != fDrafts.end();) {
            if (i->first.first == account) i = fDrafts.erase(i); else ++i;
        }
        for (auto i = fSeen.begin(); i != fSeen.end();) {
            if (i->first.first == account) i = fSeen.erase(i); else ++i;
        }
        fConnectionDetails.erase(account); fStartedAccounts.erase(account);
        fDeletingAccounts.erase(account);
        WriteDrafts(); LoadAccounts(); fStatus->SetText("Profile deleted from this computer");
    });
}

void MainWindow::OpenAttachment(const Json& message) {
    std::string path = String(message,"file");
    if (path.empty()) { ShowError("Select a downloaded attachment first"); return; }
    entry_ref ref;
    if (get_ref_for_path(path.c_str(),&ref) != B_OK) { ShowError("Attachment is unavailable"); return; }
    // Opening files is explicit. Never execute received applications automatically.
    BEntry entry(&ref); BPath actual; entry.GetPath(&actual);
    auto* alert = new BAlert("Open attachment",("Open “" + String(message,"fileName","attachment") + "” with its associated application?").c_str(),"Cancel","Open");
    if (alert->Go() == 1 && be_roster->Launch(&ref) != B_OK) ShowError("No application could open this attachment");
}
void MainWindow::ViewAttachment(uint32 account, const Json& message) {
    uint32 id = message.value("id",0u);
    if (!account || !id) return;
    std::string path = String(message,"file");
    if (!path.empty() && (String(message,"viewType") == "Vcard" || String(message,"fileMime") == "text/vcard")) {
        ReviewContactCard(account,path);
        return;
    }
    if (!path.empty() && String(message,"viewType") == "Webxdc") {
        ReadPoll(account,id,[this,account,id,message](const Poll& poll, const Json& info) {
            if (info.empty()) { OpenAttachment(message); return; }
            if (!poll.Ready()) { fStatus->SetText("Waiting for the poll question"); return; }
            auto voter = PollVoter(account,id,poll,info);
            BMessage open('polv'); open.AddUInt32("account",account); open.AddUInt32("message",id);
            new PollWindow(poll,voter,poll.CanClose(String(info,"selfAddr"),info.value("isAppSender",false)),BMessenger(this),open);
        });
        return;
    }
    MessageItem item(message);
    if (!item.HasPreview() && !item.HasAudio()) {
        if (!path.empty()) OpenAttachment(message);
        else if (String(message,"downloadState") == "Available" || String(message,"downloadState") == "Failure")
            Call("download_full_message",Json::array({account,id}),[this](const Json& result) {
                if (result.is_null()) fStatus->SetText("Attachment download queued");
            });
        return;
    }
    if (fMediaWindow.IsValid()) fMediaWindow.SendMessage(B_QUIT_REQUESTED);
    BMessage open('ixfl');
    open.AddUInt32("account",account); open.AddUInt32("message",id);
    BWindow* viewer;
    if (item.HasAudio()) viewer = new AudioWindow(path,String(message,"fileName","Audio"),BMessenger(this),open);
    else viewer = new ImageWindow(path,String(message,"fileName","Image"),BMessenger(this),open);
    fMediaWindow = BMessenger(viewer);
}
void MainWindow::ReviewContactCard(uint32 account, const std::string& path) {
    constexpr off_t limit = 4 * 1024 * 1024;
    BFile file(path.c_str(),B_READ_ONLY);
    off_t size;
    if (file.InitCheck() != B_OK || file.GetSize(&size) != B_OK || size <= 0 || size > limit) {
        ShowError("Choose a contact card smaller than 4 MiB"); return;
    }
    Call("parse_vcard",Json::array({path}),[this,account,path](const Json& contacts) {
        if (account != fAccount || !contacts.is_array()) return;
        if (contacts.empty()) { fStatus->SetText("No contacts found in this card"); return; }
        bool importable = false;
        std::string details;
        for (const auto& contact : contacts) {
            std::string name = String(contact,"displayName","Contact"), address = String(contact,"addr");
            details += name + "\n";
            if (!address.empty()) { details += address + "\n"; importable = true; }
            if (!String(contact,"key").empty()) details += "Contains a public encryption key\n";
            details += "\n";
        }
        BMessage import('vimc');
        import.AddUInt32("account",account); import.AddString("path",path.c_str());
        ShowTextWindow("Contact card",details,"Import contacts",importable && account ? &import : nullptr,BMessenger(this));
    });
}

void MainWindow::ReadPoll(uint32 account, uint32 id, std::function<void(const Poll&,const Json&)> callback) {
    Call("get_webxdc_info",Json::array({account,id}),[this,account,id,callback](const Json& info) {
        if (account != fAccount || !info.is_object() || info.contains("_rpcError")) return;
        if (String(info,"sourceCodeUrl") != kPollSource) { callback(Poll(),Json::object()); return; }
        Call("get_webxdc_status_updates",Json::array({account,id,0}),[this,account,info,callback](const Json& rows) {
            if (account != fAccount || !rows.is_string()) return;
            auto updates = Json::parse(rows.get_ref<const std::string&>(),nullptr,false);
            callback(Poll::Read(updates),info);
        });
    });
}

std::string MainWindow::PollVoter(uint32 account, uint32 id, const Poll& poll, const Json& info) {
    if (!poll.anonymous) return String(info,"selfAddr");
    std::string path = fSettings + "/poll-" + std::to_string(account) + "-" + std::to_string(id);
    auto read = [&]() {
        std::ifstream file(path);
        std::string value;
        file >> value;
        return value.size() == 34 && value.compare(0,2,"a:") == 0
            && value.find_first_not_of("0123456789abcdef",2) == std::string::npos ? value : "";
    };
    auto voter = read();
    if (!voter.empty()) return voter;
    unsigned char bytes[16];
    if (getentropy(bytes,sizeof bytes) == 0) {
        int file = open(path.c_str(),O_WRONLY | O_CREAT | O_EXCL,0600);
        if (file >= 0) {
            static constexpr char hex[] = "0123456789abcdef";
            voter = "a:";
            for (auto byte : bytes) { voter += hex[byte >> 4]; voter += hex[byte & 15]; }
            auto count = write(file,voter.data(),voter.size());
            close(file);
            if (count == ssize_t(voter.size())) return voter;
            unlink(path.c_str());
        } else if (auto existing = read(); !existing.empty()) return existing;
    }
    fStatus->SetText("Could not save an anonymous voting ID");
    return "";
}

void MainWindow::ShowPoll(uint32 account, uint32 id) {
    ReadPoll(account,id,[this,account,id](const Poll& poll, const Json& info) {
        if (!poll.Ready()) { fStatus->SetText("Poll question unavailable"); return; }
        auto voter = PollVoter(account,id,poll,info);
        BMessage open('polv'); open.AddUInt32("account",account); open.AddUInt32("message",id);
        new PollWindow(poll,voter,poll.CanClose(String(info,"selfAddr"),info.value("isAppSender",false)),BMessenger(this),open);
    });
}

void MainWindow::SendPoll(uint32 account, uint32 chat, uint32 quote, const std::string& payload) {
    if (!account || account != fAccount || !chat || !fReady || fSending) return;
    auto update = Json::parse(payload,nullptr,false);
    if (!update.is_object() || !update.contains("payload") || !update["payload"].is_object()) return;
    app_info app;
    BPath path;
    if (be_app->GetAppInfo(&app) != B_OK || path.SetTo(&app.ref) != B_OK || path.GetParent(&path) != B_OK
        || path.Append(kPollFile) != B_OK || !BEntry(path.Path()).IsFile()) {
        ShowError("The bundled poll attachment is unavailable"); return;
    }
    Json data = {{"file",path.Path()},{"viewtype","Webxdc"}};
    if (quote) data["quotedMessageId"] = quote;
    fSending = true; SetComposeEnabled(fCanSend);
    Call("send_msg",Json::array({account,chat,data}),[this,account,chat,update](const Json& message) {
        if (!message.is_number_unsigned()) { FinishSend(account,chat); return; }
        Call("get_webxdc_info",Json::array({account,message}),[this,account,chat,message,update](const Json& info) mutable {
            auto identity = String(info,"selfAddr");
            if (identity.empty() || String(info,"sourceCodeUrl") != kPollSource) {
                fStatus->SetText("The poll attachment was sent before its question could be added");
                FinishSend(account,chat); return;
            }
            update["payload"]["creator"] = identity;
            Call("send_webxdc_status_update",Json::array({account,message,update.dump(),""}),
                [this,account,chat](const Json& result) {
                    if (result.is_null()) fStatus->SetText("Poll sent");
                    else fStatus->SetText("The poll attachment was sent before its question could be added");
                    FinishSend(account,chat);
                });
        });
    });
}

void MainWindow::ApplyPollAction(uint32 account, uint32 id, uint32 action, uint32 choices) {
    if (!account || account != fAccount || !id) return;
    auto key = std::make_pair(account,id);
    if (!fPollPending.insert(key).second) return;
    // Re-read the shared ballot before writing a vote or closing the poll.
    Call("get_webxdc_info",Json::array({account,id}),[this,account,id,key,action,choices](const Json& info) {
        if (account != fAccount || String(info,"sourceCodeUrl") != kPollSource) { fPollPending.erase(key); return; }
        Call("get_webxdc_status_updates",Json::array({account,id,0}),[this,account,id,key,action,choices,info](const Json& rows) {
            if (account != fAccount || !rows.is_string()) { fPollPending.erase(key); return; }
            auto poll = Poll::Read(Json::parse(rows.get_ref<const std::string&>(),nullptr,false));
            auto voter = PollVoter(account,id,poll,info);
            auto publish = [this,account,id,key](const Json& update) {
                if (account != fAccount || update.is_null()) {
                    fPollPending.erase(key);
                    if (account == fAccount) ShowPoll(account,id);
                    return;
                }
                Call("send_webxdc_status_update",Json::array({account,id,update.dump(),""}),[this,account,id,key](const Json&) {
                    fPollPending.erase(key);
                    if (account == fAccount) ShowPoll(account,id);
                });
            };
            if (action == 'polb' && !poll.anonymous)
                Call("get_config",Json::array({account,"displayname"}),[publish,poll,voter,choices](const Json& name) {
                    publish(poll.Vote(voter,name.is_string() ? name.get<std::string>() : "",choices));
                });
            else if (action == 'polb') publish(poll.Vote(voter,"",choices));
            else if (action == 'polr') publish(poll.Retract(voter));
            else publish(poll.Close(String(info,"selfAddr"),info.value("isAppSender",false)));
        });
    });
}
void MainWindow::SaveSettings() {
    BMessage settings;
    settings.AddRect("frame",Frame());
    settings.AddBool("previews",fShowPreviews);
    settings.AddBool("notifications",fNotifications);
    settings.AddBool("shiftToSend",fShiftToSend);
    BFile file((fSettings + "/window").c_str(),B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE); settings.Flatten(&file);
}
bool MainWindow::QuitRequested() {
    SaveDraft(); SaveSettings();
    be_app->PostMessage(B_QUIT_REQUESTED); return true;
}
void MainWindow::MessageReceived(BMessage* message) try {
    if (!fReady && (message->what == 'prof' || message->what == 'mail' || message->what == 'link')) {
        ShowError(fLastError.empty() ? "Chatmail is not connected yet. If startup failed, restart Parla to reconnect." : fLastError);
        return;
    }
    // FindUInt32 also zeroes its output on failure. Menu and drop messages
    // usually omit these fields and must retain the current selection.
    uint32 account = message->GetUInt32("account", fAccount);
    uint32 chat = message->GetUInt32("chat", fChat);
    uint32 msgid = message->GetUInt32("message", 0);
    auto selected = SelectedMessage();
    uint32 selectedId = selected.value("id",0u);
    switch (message->what) {
    case B_CUT: case B_COPY: case B_PASTE: case B_SELECT_ALL: case B_UNDO:
        if (auto* editor = dynamic_cast<BTextView*>(CurrentFocus())) editor->MessageReceived(message);
        else if (message->what == B_COPY && CurrentFocus() == fMessages && selectedId)
            Copy(String(selected,"text"));
        break;
    case 'boot': Start(); break;
    case kRPC: {
        Json response = Json::parse(Field(*message,"json"),nullptr,false);
        if (!response.is_object()) return;
        if (response.contains("disconnected")) {
            fReady = false; SetComposeEnabled(false); ShowError(String(response,"disconnected")); return;
        }
        auto replyId = response.find("id");
        if (replyId == response.end() || !replyId->is_number_unsigned()) {
            ShowError("Cannot complete this action: Invalid Chatmail reply ID");
            break;
        }
        if (response.contains("result")) fLastReply = system_time();
        uint64_t id = replyId->get<uint64_t>();
        auto i = fCallbacks.find(id);
        if (i != fCallbacks.end()) {
            auto callback = std::move(i->second); fCallbacks.erase(i);
            try { callback(response); } catch (const std::exception& e) { ShowError(e.what()); }
        }
        break;
    }
    case 'tick': {
        if (fDraftSaveAt && system_time() >= fDraftSaveAt) SaveDraft();
        if (fChatSearchAt && system_time() >= fChatSearchAt) RefreshChats();
        auto output = fRpc.TakeDiagnostics();
        if (!output.empty()) Log("Server stderr: " + output);
        if (fLogChanged) {
            // Keep a bounded report after closing Parla; retain the previous run.
            std::string path = fSettings + "/diagnostics.log";
            BFile log(path.c_str(),B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
            chmod(path.c_str(),0600);
            std::string report = fStartup + "\nLast error: " + fLastError + "\n\n" + fLog;
            log.Write(report.data(),report.size());
            if (fDiagnosticsWindow.IsValid()) Diagnostics();
            fLogChanged = false;
        }
        if (++fConnectionTicks >= 20) { fConnectionTicks = 0; Connection(fAccount); }
        LoadPreviews(); MarkVisible();
        if (fEventRetryTicks > 0 && --fEventRetryTicks == 0) Events();
        break;
    }
    case 'dtls': if (message->GetInt32("which",0) == 1) Diagnostics(); break;
    case 'cmod': fDraftSaveAt = system_time() + 500000; UpdateComposerHeight(); break;
    case 'csiz': UpdateComposerHeight(); break;
    case 'pref': new PreferencesWindow(BMessenger(this),fNotifications,fShowPreviews,fShiftToSend); break;
    case 'pfok': {
        fNotifications = message->GetBool("notifications",fNotifications);
        fShiftToSend = message->GetBool("shiftToSend",fShiftToSend);
        fComposer->SetShiftToSend(fShiftToSend);
        bool previews = message->GetBool("previews",fShowPreviews);
        if (previews != fShowPreviews) { fShowPreviews = previews; ClearPreviews(); RefreshMessages(); }
        SaveSettings(); break;
    }
    case 'pvrd': LoadPreviews(); break;
    case 'diag': Diagnostics(); Connection(fAccount); break;
    case 'rmcf': RemoveProfile(account); break;
    case 'rmac': if (message->GetInt32("which",0) == 1) DeleteProfile(account); break;
    case 'adir': {
        entry_ref ref;
        if (get_ref_for_path(fAccountsPath.c_str(), &ref) == B_OK) be_roster->Launch(&ref);
        break;
    }
    case 'err!': (new BAlert("Last error",fLastError.empty() ? "No errors reported" : fLastError.c_str(),"OK"))->Go(nullptr); break;
    case 'acct': SelectAccount(account); break;
    case 'srch': ++fChatRequest; fChatSearchAt = system_time() + 180000; break;
    case 'chat': {
        auto* item = dynamic_cast<ChatItem*>(fChats->ItemAt(fChats->CurrentSelection()));
        if (item) SelectChat(item->id,0,item->Unread() != 0);
        break;
    }
    case 'find':
        if (fChat) Form("Find in conversation","Search this conversation’s full history.",{{"Text:",""}},'fnok',"Find");
        break;
    case 'qcht': ChooseChat(fAccount); break;
    case 'qcok': {
        uint32 id = message->GetUInt32("choice",0);
        if (account == fAccount && id) {
            fSearch->SetText(""); ShowArchived(message->GetBool("archived",false));
            SelectChat(id,0,message->GetBool("unread",false));
        }
        break;
    }
    case 'fnda':
        if (fAccount) Form("Find messages in all chats","Search messages in this profile, including archived chats.",{{"Text:",""}},'faok',"Find");
        break;
    case 'fnok': case 'faok':
        SearchMessages(account,message->what == 'fnok' ? chat : 0,Field(*message,"field0")); break;
    case 'rspg': MessageResultPage(message->GetUInt64("serial",0),message->GetUInt64("offset",0)); break;
    case 'medi': {
        if (!account || !chat || account != fAccount) break;
        BMessage result('mdok');
        result.AddUInt32("account",account); result.AddUInt32("chat",chat);
        std::vector<Choice> choices;
        for (size_t i = 0; i < std::size(kMediaCategories); ++i)
            choices.push_back({kMediaCategories[i].label,uint32(i + 1)});
        ChoicePage page;
        page.status = "Choose a category";
        new ChoiceWindow("Shared media",std::move(choices),BMessenger(this),result,"Browse",page);
        break;
    }
    case 'mdok': BrowseMessages(account,chat,message->GetUInt32("choice",0)); break;
    case 'pins': BrowseMessages(account,chat,0); break;
    case 'gatt': {
        uint32 id = message->GetUInt32("choice",0);
        if (!id || account != fAccount) break;
        Call("get_message",Json::array({account,id}),[this,account,id](const Json& value) {
            if (account != fAccount || !value.is_object() || value.contains("_rpcError")) return;
            ViewAttachment(account,value);
        }); break;
    }
    case 'rsgo': {
        uint32 destination = message->GetUInt32("destination",0), id = message->GetUInt32("choice",0);
        if (account == fAccount && destination && id) {
            fSearch->SetText("");
            ShowArchived(message->GetBool("archived",false));
            SelectChat(destination,id);
        }
        break;
    }
    case 'rfrs': RefreshChats(); RefreshMessages(); Call("maybe_network",Json::array()); break;
    case 'oldr': RefreshMessages(HistoryMove::Earlier); break;
    case 'newr': RefreshMessages(HistoryMove::Later); break;
    case 'latr': RefreshMessages(HistoryMove::Latest); break;
    case kSend: Send(); break;
    case 'poll': {
        if (!fCanSend || fSending) break;
        BMessage result('pols');
        result.AddUInt32("account",fAccount); result.AddUInt32("chat",fChat); result.AddUInt32("message",fQuote);
        new PollFormWindow(BMessenger(this),result);
        break;
    }
    case 'pols': SendPoll(account,chat,msgid,Field(*message,"update")); break;
    case 'loc?':
        if (fCanSend && !fSending)
            Form("Send location","Enter coordinates in decimal degrees.",{{"Latitude:",""},{"Longitude:",""},{"Label (optional):",""}},
                'locs',"Send");
        break;
    case 'locs': {
        if (!account || !chat || account != fAccount || fSending) break;
        double latitude, longitude;
        if (!Coordinate(Field(*message,"field0"),90,latitude) || !Coordinate(Field(*message,"field1"),180,longitude)
            || (latitude == 0 && longitude == 0)) {
            ShowError("Enter decimal latitude and longitude. Chatmail cannot attach the point at 0°, 0°.");
            break;
        }
        std::string caption = Field(*message,"field2");
        Json data = {{"text",caption.empty() ? "Shared location" : caption},{"location",Json::array({latitude,longitude})}};
        Call("send_msg",Json::array({account,chat,data}),[this,account,chat](const Json& result) {
            if (!result.is_number_unsigned() || account != fAccount) return;
            fStatus->SetText("Location queued"); RefreshChats();
            if (chat == fChat) RefreshMessages(HistoryMove::Latest);
        });
        break;
    }
    case 'locv': {
        if (!account || !chat || !selectedId || !selected.value("hasLocation",false)) break;
        int64 timestamp = selected.value("timestamp",int64_t(0));
        if (timestamp <= 0 || timestamp >= INT64_MAX - 300) break;
        Call("get_locations",Json::array({account,chat,selected.value("fromId",0u),timestamp - 300,timestamp + 300}),
            [this,account,selectedId](const Json& locations) {
                if (account != fAccount || !locations.is_array()) return;
                for (const auto& location : locations) {
                    if (location.value("msgId",0u) != selectedId) continue;
                    auto latitude = location.at("latitude").dump(), longitude = location.at("longitude").dump();
                    std::string point = latitude + ", " + longitude;
                    auto* result = new BMessage('loca');
                    result->AddString("point",point.c_str());
                    result->AddString("map",("https://www.openstreetmap.org/?mlat=" + latitude + "&mlon=" + longitude
                        + "#map=15/" + latitude + "/" + longitude).c_str());
                    auto* alert = new BAlert("Shared location",point.c_str(),"Close","Copy coordinates","Open map");
                    alert->SetShortcut(0,B_ESCAPE);
                    alert->Go(new BInvoker(result,BMessenger(this)));
                    return;
                }
                fStatus->SetText("Coordinates unavailable for this message");
            });
        break;
    }
    case 'loca':
        if (message->GetInt32("which",0) == 1) Copy(Field(*message,"point"));
        else if (message->GetInt32("which",0) == 2) {
            BMessage open('hurl'); open.AddString("url",Field(*message,"map")); PostMessage(&open);
        }
        break;
    case 'polv': if (account == fAccount && msgid) ShowPoll(account,msgid); break;
    case 'polb': case 'polr':
        ApplyPollAction(account,msgid,message->what,message->GetUInt32("choices",0)); break;
    case 'polc': {
        if (account != fAccount || !msgid) break;
        auto* alert = new BAlert("Stop poll","Stop accepting votes and publish the final results?","Cancel","Stop",
            nullptr,B_WIDTH_AS_USUAL,B_WARNING_ALERT);
        alert->SetShortcut(0,B_ESCAPE);
        auto* result = new BMessage(*message);
        result->what = 'plcf';
        alert->Go(new BInvoker(result,BMessenger(this)));
        break;
    }
    case 'plcf':
        if (message->GetInt32("which",0) == 1) ApplyPollAction(account,msgid,'polc',0);
        else if (account == fAccount && msgid) ShowPoll(account,msgid);
        break;
    case 'prof':
        if (fReady) Form("New profile","Choose a name. Leave the invitation empty to use Chatmail relays.",
            {{"Display name:",""},{"Invitation (optional):",""}},'crpr',"Create");
        break;
    case 'mail':
        if (fReady) Form("Existing email","Sign in to an existing email account.",
            {{"Display name:",""},{"Email address:",""},{"Password:","",true}},'crml',"Sign in");
        break;
    case 'link':
        if (fReady) Form("Link another device","Paste the setup code from Delta Chat's Add second device screen.",
            {{"Display name:",""},{"Setup code:",""}},'crlk',"Link");
        break;
    case 'crpr': case 'crml': case 'crlk': CreateProfile(*message); break;
    case 'sett': ProfileSettings(account); break;
    case 'bio?':
        if (account) Call("get_config",Json::array({account,"selfstatus"}),[this,account](const Json& value) {
            if (account == fAccount && (value.is_string() || value.is_null()))
                Form("Edit profile bio","Your contacts can see this text.",{{"Bio:",value.is_string() ? value.get<std::string>() : ""}},
                    'biok',"Save");
        });
        break;
    case 'biok':
        if (account && !fDeletingAccounts.count(account))
            Call("set_config",Json::array({account,"selfstatus",Field(*message,"field0")}),[this,account](const Json& result) {
                if (result.is_null() && account == fAccount) fStatus->SetText("Profile bio saved");
            });
        break;
    case 'pava': case 'vopn': {
        if (!account) break;
        BMessage result(message->what == 'pava' ? 'paok' : 'vrok');
        result.AddUInt32("account",account);
        BMessenger target(this);
        fPanel = std::make_unique<BFilePanel>(B_OPEN_PANEL,&target,nullptr,B_FILE_NODE,false,&result);
        fPanel->Show();
        break;
    }
    case 'paok': case 'pavr': {
        if (!account || fDeletingAccounts.count(account)) break;
        Json photo;
        if (message->what == 'paok') {
            entry_ref ref; BPath path;
            if (message->FindRef("refs",&ref) != B_OK) break;
            BEntry entry(&ref,true);
            if (!entry.IsFile() || entry.GetPath(&path) != B_OK) { ShowError("Choose an image file"); break; }
            photo = path.Path();
        }
        Call("set_config",Json::array({account,"selfavatar",photo}),[this,account](const Json& result) {
            if (result.is_null() && account == fAccount) {
                fStatus->SetText("Profile picture updated"); RefreshChats();
            }
        });
        break;
    }
    case 'vrok': {
        entry_ref ref; BPath path;
        if (account == fAccount && message->FindRef("refs",&ref) == B_OK) {
            BEntry entry(&ref,true);
            if (entry.IsFile() && entry.GetPath(&path) == B_OK) ReviewContactCard(account,path.Path());
        }
        break;
    }
    case 'vimc': {
        const char* path = Field(*message,"path");
        if (!account || account != fAccount || !*path) break;
        BFile file(path,B_READ_ONLY);
        off_t size;
        if (file.InitCheck() != B_OK || file.GetSize(&size) != B_OK || size <= 0 || size > 4 * 1024 * 1024) {
            ShowError("The contact card is unavailable"); break;
        }
        Call("import_vcard",Json::array({account,path}),[this,account](const Json& ids) {
            if (!ids.is_array() || account != fAccount) return;
            fStatus->SetText(ids.empty() ? "No contacts imported" : "Contacts imported");
        });
        break;
    }
    case 'pcsv': {
        if (!account) break;
        BMessage result('pcok');
        result.AddUInt32("account",account);
        BMessenger target(this);
        fPanel = std::make_unique<BFilePanel>(B_SAVE_PANEL,&target,nullptr,B_FILE_NODE,false,&result);
        fPanel->SetSaveText("My contact.vcf"); fPanel->Show();
        break;
    }
    case 'pcok': {
        entry_ref directory; BPath path;
        std::string name = Field(*message,"name");
        if (!account || name.empty() || name == "." || name == ".." || name.find('/') != std::string::npos
            || message->FindRef("directory",&directory) != B_OK || BEntry(&directory).GetPath(&path) != B_OK
            || path.Append(name.c_str()) != B_OK) break;
        Call("make_vcard",Json::array({account,Json::array({1})}),[this,path](const Json& data) {
            if (!data.is_string()) return;
            const auto& text = data.get_ref<const std::string&>();
            BFile file(path.Path(),B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
            if (file.InitCheck() != B_OK || file.Write(text.data(),text.size()) != ssize_t(text.size())) {
                ShowError("Could not save your contact card"); return;
            }
            fStatus->SetText("Contact card saved");
        });
        break;
    }
    case 'rlys': Relays(account); break;
    case 'rlad': {
        BMessage result('rlok'); result.AddUInt32("account",account);
        new FormWindow("Add relay","Paste the relay's DCACCOUNT invitation link.",{{"Invitation:",""}},
            BMessenger(this),result,"Add relay"); break;
    }
    case 'rlok': {
        if (!account || fDeletingAccounts.count(account)) break;
        std::string invitation = Field(*message,"field0");
        if (invitation.empty()) { ShowError("Enter a relay invitation"); break; }
        if (!fRelayPending.insert(account).second) { ShowError("A relay change is still in progress."); break; }
        fSecrets.push_back(invitation);
        Call("add_transport_from_qr",Json::array({account,invitation}),[this,account](const Json& result) {
            fRelayPending.erase(account);
            if (result.is_null()) { Relays(account); Connection(account); }
        },300); break;
    }
    case 'rlrm': {
        std::string address = Field(*message,"address");
        if (!account || address.empty() || fDeletingAccounts.count(account)) break;
        auto* alert = new BAlert("Remove relay",("Remove " + address + " from profile " + std::to_string(account)
            + "? This profile will stop receiving mail at this address. Keep at least one working relay.").c_str(),
            "Cancel","Remove",nullptr,B_WIDTH_AS_USUAL,B_WARNING_ALERT);
        auto* result = new BMessage('rldo'); result->AddUInt32("account",account); result->AddString("address",address.c_str());
        alert->Go(new BInvoker(result,this)); break;
    }
    case 'rldo': {
        if (message->GetInt32("which",0) != 1 || !account || fDeletingAccounts.count(account)) break;
        std::string address = Field(*message,"address");
        if (!fRelayPending.insert(account).second) { ShowError("A relay change is still in progress."); break; }
        Call("list_transports",Json::array({account}),[this,account,address](const Json& list) {
            if (!list.is_array() || list.size() < 2) {
                fRelayPending.erase(account);
                if (list.is_array()) ShowError("Add another relay before removing the last one.");
                return;
            }
            Call("delete_transport",Json::array({account,address}),[this,account](const Json& result) {
                fRelayPending.erase(account);
                if (result.is_null()) { Relays(account); Connection(account); }
            });
        }); break;
    }
    case 'stor': {
        auto* alert = new BAlert("Storage and previews",
            "Image previews use a bounded memory cache (up to 19 MiB). Clearing it keeps messages and original attachments. "
            "Visible previews are rebuilt on demand.\n\n"
            "To free disk space, delete unwanted messages. Chatmail cleans up unused attachments automatically. "
            "Backups and copies saved elsewhere must be removed separately.",
            "Close","Clear previews",fShowPreviews ? "Hide previews" : "Show previews");
        alert->Go(new BInvoker(new BMessage('stdo'),this)); break;
    }
    case 'stdo':
        if (message->GetInt32("which",0) == 2) { fShowPreviews = !fShowPreviews; SaveSettings(); }
        if (message->GetInt32("which",0) > 0) { ClearPreviews(); RefreshMessages(); LoadPreviews(); }
        break;
    case 'svst':
        if (account) Call("set_config",Json::array({account,"displayname",Field(*message,"field0")}),[this](const Json& result) {
            if (result.is_null()) { LoadAccounts(); fStatus->SetText("Profile name saved"); }
        }); break;
    case 'rprf': case 'rmai': case 'rlnk': {
        uint32 what = message->what;
        std::string name = Field(*message,"field0");
        if (what == 'rprf') Form("Finish Chatmail setup","Leave invitation empty to select Chatmail relays.",
            {{"Display name:",name},{"Invitation (optional):",""}},'crpr',"Set up",account);
        else if (what == 'rmai') Form("Finish email setup","Enter your existing email credentials.",
            {{"Display name:",name},{"Email address:",""},{"Password:","",true}},'crml',"Sign in",account);
        else Form("Finish device transfer","Get a fresh Add second device code from your other device.",
            {{"Display name:",name},{"Setup code:",""}},'crlk',"Link",account);
        break;
    }
    case 'newc': ChooseContact(fAccount); break;
    case 'nwad':
        if (account && account == fAccount) Form("New email contact","Use Join invitation to add an encrypted contact.",
            {{"Name:",""},{"Email address:",""}},'mkch',"Create chat");
        break;
    case 'pkct': OpenContact(account,message->GetUInt32("choice",0)); break;
    case 'mkch': {
        if (!account || account != fAccount) break;
        std::string name = Field(*message,"field0"), addr = Field(*message,"field1");
        if (addr.empty()) { ShowError("Enter an email address"); break; }
        auto openChat = [this,account](const Json& id) {
            if (id.is_number_unsigned()) OpenContact(account,id.get<uint32>());
        };
        // create_contact always creates an unencrypted address-contact. Preserve
        // an existing key-contact when starting a chat from its email address.
        Call("lookup_contact_id_by_addr",Json::array({account,addr}),[this,account,addr,name,openChat](const Json& id) {
            if (id.is_number()) openChat(id);
            else if (id.is_null()) Call("create_contact",Json::array({account,addr,name}),openChat);
        }); break;
    }
    case 'newg': if (fAccount) Form("New group","Invite people or add known members after creating the group.",{{"Group name:",""}},'mkgr',"Create"); break;
    case 'newb': if (fAccount) Form("New channel","Create a broadcast channel and share its invitation with readers.",{{"Channel name:",""}},'mkbc',"Create"); break;
    case 'mkgr': case 'mkbc': {
        std::string name = Field(*message,"field0");
        if (!account || account != fAccount || name.find_first_not_of(" \t\r\n") == std::string::npos) break;
        bool broadcast = message->what == 'mkbc';
        Call(broadcast ? "create_broadcast" : "create_group_chat",
            broadcast ? Json::array({account,name}) : Json::array({account,name,false}),[this,account](const Json& id) {
                if (account == fAccount && id.is_number_unsigned()) {
                    SelectChat(id.get<uint32>()); fSearch->SetText(""); ShowArchived(false);
                }
            }); break;
    }
    case 'join': if (fAccount) Form("Join invitation","Paste a Delta Chat contact or group invitation.",{{"Invitation:",""}},'joqr',"Join"); break;
    case 'joqr':
        Call("secure_join",Json::array({account,Field(*message,"field0")}),[this,account](const Json& id) {
            if (account == fAccount && id.is_number()) { SelectChat(id.get<uint32>()); RefreshChats(); }
        },120); break;
    case 'invt': case 'ginv':
        if (fAccount && (message->what == 'invt' || fChat))
            Call("get_chat_securejoin_qr_code",Json::array({fAccount,message->what == 'ginv' ? Json(fChat) : Json()}),
            [this](const Json& qr) { if (qr.is_string()) { Copy(qr.get<std::string>()); fStatus->SetText("Invitation copied to clipboard"); } });
        break;
    case 'iqr0': case 'iqr1': {
        bool conversation = message->what == 'iqr1';
        if (!account || (conversation && !chat)) break;
        Call("get_chat_securejoin_qr_code",Json::array({account,conversation ? Json(chat) : Json()}),
            [this,account,conversation](const Json& link) {
                if (account != fAccount || !link.is_string()) return;
                Call("create_qr_svg",Json::array({link}),[this,account,conversation,link](const Json& svg) {
                    if (account != fAccount) return;
                    auto qr = svg.is_string() ? ReadInvitationQr(svg.get_ref<const std::string&>()) : InvitationQr();
                    ShowInvitationWindow(conversation ? "Conversation invitation" : "My invitation",
                        std::move(qr),link.get<std::string>(),BMessenger(this));
                });
            });
        break;
    }
    case 'iqcp': Copy(Field(*message,"invitation")); fStatus->SetText("Invitation copied to clipboard"); break;
    case 'memb': case 'remm': case 'rnch': case 'lvgr': case 'ephr':
        GroupAction(account,chat,message->what); break;
    case 'rmmb': {
        uint32 id = message->GetUInt32("choice",0);
        if (account != fAccount || !id || !chat) break;
        auto* alert = new BAlert("Remove member","Remove the selected member from this conversation?",
            "Cancel","Remove",nullptr,B_WIDTH_AS_USUAL,B_WARNING_ALERT);
        alert->SetShortcut(0,B_ESCAPE);
        auto* result = new BMessage(*message);
        result->what = 'mbok';
        alert->Go(new BInvoker(result,BMessenger(this)));
        break;
    }
    case 'pkmb': case 'mbok': case 'rnok': case 'lvok': case 'epok': {
        if (!account || !chat || account != fAccount || fDeletingAccounts.count(account)) break;
        if ((message->what == 'lvok' || message->what == 'mbok') && message->GetInt32("which",0) != 1) break;
        const char* method = "leave_group";
        Json params = Json::array({account,chat});
        if (message->what == 'pkmb' || message->what == 'mbok') {
            uint32 id = message->GetUInt32("choice",0);
            if (!id || id == 1) break;
            method = message->what == 'pkmb' ? "add_contact_to_chat" : "remove_contact_from_chat";
            params.push_back(id);
        } else if (message->what == 'rnok') {
            std::string name = Field(*message,"field0");
            if (name.find_first_not_of(" \t\r\n") == std::string::npos) break;
            method = "set_chat_name"; params.push_back(name);
        } else if (message->what == 'epok') {
            uint32 timer;
            if (message->FindUInt32("choice",&timer) != B_OK) break;
            method = "set_chat_ephemeral_timer"; params.push_back(timer);
        }
        Call(method,std::move(params),[this,account,chat](const Json& result) {
            if (!result.is_null() || account != fAccount) return;
            RefreshChats(); if (chat == fChat) RefreshMessages();
        }); break;
    }
    case 'sarc': ShowArchived(!fArchived); break;
    case 'cinf': ChatInfo(account,chat); break;
    case 'arch': case 'cark': case 'unac': case 'cpin': case 'cunp': case 'cptg':
    case 'cmon': case 'cmof': case 'cmtg': case 'crea': case 'cunr': case 'dcht':
        ChangeChat(account,chat,message->what); break;
    case 'dkok':
        if (account && chat && message->GetInt32("which",0) == 1)
            Call("delete_chat",Json::array({account,chat}),[this,account,chat](const Json& result) {
                if (!result.is_null()) return;
                fDrafts.erase({account,chat}); fSeen.erase({account,chat}); WriteDrafts();
                if (account != fAccount) return;
                if (chat == fChat) ResetChat();
                RefreshChats();
            });
        break;
    case 'acpt':
        if (fChat) Call("accept_chat",Json::array({fAccount,fChat}),[this](const Json&){ RefreshChats(); RefreshMessages(); });
        break;
    case 'astk': case 'atch': {
        if (!fCanSend || fSending) break;
        BMessage result(B_REFS_RECEIVED); result.AddBool("sticker",message->what == 'astk'); result.AddUInt64("generation",fGeneration); result.AddUInt32("account",fAccount); result.AddUInt32("chat",fChat);
        BMessenger target(this);
        fPanel = std::make_unique<BFilePanel>(B_OPEN_PANEL,&target,nullptr,B_FILE_NODE,true,&result); fPanel->Show(); break;
    }
    case B_SIMPLE_DATA: case B_REFS_RECEIVED: {
        if (!fCanSend || fSending || account != fAccount || chat != fChat
            || message->GetUInt64("generation",fGeneration) != fGeneration) break;
        entry_ref ref;
        bool skipped = false;
        for (int32 i = 0; message->FindRef("refs",i,&ref) == B_OK; ++i) {
            BEntry entry(&ref,true); BPath path;
            if (!entry.IsFile() || entry.GetPath(&path) != B_OK) { skipped = true; continue; }
            Json item = {{"file",path.Path()},{"type",message->GetBool("sticker",false) ? "Sticker" : ""}};
            if (std::find(fAttachments.begin(),fAttachments.end(),item) == fAttachments.end())
                fAttachments.push_back(std::move(item));
        }
        DraftLabel(); SaveDraft();
        if (skipped) fStatus->SetText("Some items were skipped. Attach regular files.");
        break;
    }
    case 'arev': {
        if (!fCanSend || fSending || fAttachments.empty()) break;
        BMessage result('arok');
        result.AddUInt64("generation",fGeneration);
        std::vector<Choice> choices;
        for (const auto& attachment : fAttachments) {
            result.AddString("file",String(attachment,"file").c_str());
            result.AddString("type",String(attachment,"type").c_str());
            choices.push_back({AttachmentLabel(attachment),uint32(choices.size())});
        }
        new ChoiceWindow("Draft attachments",std::move(choices),BMessenger(this),result,"Remove");
        break;
    }
    case 'arok': {
        if (fSending || message->GetUInt64("generation",0) != fGeneration) break;
        uint32 index = message->GetUInt32("choice",UINT32_MAX);
        const char *path = nullptr, *type = nullptr;
        if (index >= INT32_MAX || message->FindString("file",index,&path) != B_OK
            || message->FindString("type",index,&type) != B_OK) break;
        auto item = std::find(fAttachments.begin(),fAttachments.end(),Json{{"file",path},{"type",type}});
        if (item != fAttachments.end()) { fAttachments.erase(item); DraftLabel(); SaveDraft(); }
        break;
    }
    case 'crep': case 'catt': case 'clra':
        if (fSending) break;
        if (message->what != 'crep') fAttachments.clear();
        if (message->what != 'catt') fQuote = 0;
        DraftLabel(); SaveDraft(); fComposer->MakeFocus(); break;
    case 'repl':
        if (selectedId && fCanSend && !fSending && !selected.value("isInfo",false)) {
            fQuote = selectedId;
            fQuoteText = String(selected.value("sender",Json::object()),"displayName","You") + ": "
                + String(selected,"text");
            if (String(selected,"text").empty()) fQuoteText += String(selected,"fileName","Message");
            if (fQuoteText.size() > 240) {
                size_t end = 240;
                while (end && (static_cast<unsigned char>(fQuoteText[end]) & 0xc0) == 0x80) --end;
                fQuoteText.resize(end); fQuoteText += "…";
            }
            std::replace(fQuoteText.begin(),fQuoteText.end(),'\n',' ');
            DraftLabel(); SaveDraft(); fComposer->MakeFocus();
        }
        break;
    case 'quot': {
        auto quote = selected.find("quote");
        if (quote == selected.end() || !quote->is_object()) break;
        uint32 id = quote->value("messageId",0u), destination = quote->value("chatId",0u);
        if (!id || !destination) break;
        if (destination == fChat) SelectChat(destination,id);
        else Call("get_full_chat_by_id",Json::array({account,destination}),
            [this,account,destination,id](const Json& data) {
                if (account != fAccount || !data.is_object() || data.contains("_rpcError")) return;
                fSearch->SetText(""); ShowArchived(data.value("archived",false)); SelectChat(destination,id);
            });
        break;
    }
    case 'copy': if (selectedId) Copy(String(selected,"text")); break;
    case 'txt!':
        if (selectedId && !String(selected,"text").empty()) ShowTextWindow("Message text",String(selected,"text"));
        break;
    case 'hurl': {
        BUrl url;
        url = Field(*message,"url");
        if (url.IsValid() && url.HasHost() && (url.Protocol() == "https" || url.Protocol() == "http"))
            if (url.OpenWithPreferredApplication(false) != B_OK) ShowError("Could not open this link");
        break;
    }
    case 'down':
        if (selectedId) Call("download_full_message",Json::array({fAccount,selectedId}),[this](const Json& result) {
            if (result.is_null()) { fStatus->SetText("Attachment download queued"); RefreshMessages(); }
        });
        break;
    case 'open': OpenAttachment(selected); break;
    case 'view':
        if (selected.value("hasLocation",false)) PostMessage('locv');
        else ViewAttachment(account,selected);
        break;
    case 'ixfl':
        if (account && account == fAccount && msgid)
            Call("get_message",Json::array({account,msgid}),[this,account](const Json& value) {
                if (account == fAccount && value.is_object() && !value.contains("_rpcError")) OpenAttachment(value);
            });
        break;
    case 'info':
        if (account && selectedId) Call("get_message_info",Json::array({account,selectedId}),[this,account](const Json& info) {
            if (account == fAccount && info.is_string()) ShowTextWindow("Message details",info.get<std::string>());
        });
        break;
    case 'edit':
        if (selectedId && selected.value("fromId",0) == 1)
            Form("Edit message","Update your message for everyone.",{{"Text:",String(selected,"text")}},'edok',"Save");
        break;
    case 'fwrd':
        if (account && selectedId && !selected.value("isInfo",false)) ChooseChat(account,selectedId);
        break;
    case 'fwok': {
        uint32 destination = message->GetUInt32("choice",0);
        if (!msgid || !destination || account != fAccount) break;
        Call("forward_messages",Json::array({account,Json::array({msgid}),destination}),
            [this,account,destination](const Json& result) {
                if (!result.is_null() || account != fAccount) return;
                fStatus->SetText("Message forwarded"); RefreshChats();
                if (destination == fChat) RefreshMessages(HistoryMove::Latest);
            }); break;
    }
    case 'keep':
        if (account && selectedId && !selected.value("isInfo",false))
            Call("save_msgs",Json::array({account,Json::array({selectedId})}),[this,account](const Json& result) {
                if (result.is_null() && account == fAccount) {
                    fStatus->SetText("Kept in Saved Messages"); RefreshChats();
                }
            });
        break;
    case 'mpin':
        if (account && selectedId && !selected.value("isInfo",false) && fCanSend)
            Call("set_pinned_message_state",Json::array({account,selectedId,!selected.value("isPinned",false)}),
                [this,generation = fGeneration](const Json& result) {
                    if (result.is_null() && generation == fGeneration) { UpdatePins(); RefreshMessages(); }
                });
        break;
    case 'edok': Call("send_edit_request",Json::array({account,msgid,Field(*message,"field0")}),[this](const Json&){ RefreshMessages(); }); break;
    case 'emoj': Emoji(false); break;
    case 'reac': Emoji(true); break;
    case 'emok': {
        if (!fCanSend || fSending || account != fAccount || chat != fChat
            || message->GetUInt64("generation",fGeneration) != fGeneration) break;
        int32 start, end; fComposer->GetSelection(&start,&end);
        fComposer->Delete(start,end); fComposer->Insert(Field(*message,"emoji"));
        SaveDraft(); fComposer->MakeFocus(); break;
    }
    case 'rcok': {
        if (!account || !msgid || fDeletingAccounts.count(account)) break;
        std::string emoji = Field(*message,"emoji");
        // Read fresh reactions: choosing one toggles it, preserving other emojis.
        Call("get_message",Json::array({account,msgid}),[this,account,msgid,emoji](const Json& value) {
            if (!value.is_object() || value.contains("_rpcError")) return;
            Json mine = Json::array();
            auto reactions = value.find("reactions");
            if (!emoji.empty() && reactions != value.end() && reactions->is_object()) {
                auto totals = reactions->find("reactions");
                if (totals != reactions->end() && totals->is_array()) {
                    for (const auto& reaction : *totals)
                        if (reaction.value("isFromSelf",false)) mine.push_back(String(reaction,"emoji"));
                } else {
                    auto byContact = reactions->find("reactionsByContact");
                    if (byContact != reactions->end() && byContact->is_object()
                        && byContact->contains("1") && (*byContact)["1"].is_array()) mine = (*byContact)["1"];
                }
            }
            if (!emoji.empty()) {
                auto found = std::find(mine.begin(),mine.end(),Json(emoji));
                if (found == mine.end()) mine.push_back(emoji); else mine.erase(found);
            }
            Call("send_reaction",Json::array({account,msgid,mine}),[this,account](const Json& result) {
                if (result.is_number() && account == fAccount) RefreshMessages();
            });
        }); break;
    }
    case 'retr':
        if (selectedId && selected.value("fromId",0) == 1 && selected.value("state",0) == 24)
            Call("resend_messages",Json::array({fAccount,Json::array({selectedId})}),[this](const Json&){ RefreshMessages(); });
        break;
    case 'dele': {
        if (!account || !selectedId) break;
        const bool everyone = selected.value("fromId",0) == 1 && selected.value("showPadlock",false)
            && !selected.value("isInfo",false) && selected.value("state",0) >= 26;
        auto* alert = new BAlert("Delete message",
            everyone ? "Delete this message for your profile, or request deletion for everyone in the conversation?"
                : "Delete this message from your profile and linked devices?",
            "Cancel","Delete for me",everyone ? "Delete for everyone" : nullptr,
            B_WIDTH_AS_USUAL,B_WARNING_ALERT);
        alert->SetShortcut(0,B_ESCAPE);
        auto* result = new BMessage('dmok');
        result->AddUInt32("account",account); result->AddUInt32("chat",chat); result->AddUInt32("message",selectedId);
        alert->Go(new BInvoker(result,BMessenger(this)));
        break;
    }
    case 'dmok': {
        int32 action = message->GetInt32("which",0);
        if (!account || !msgid || (action != 1 && action != 2)) break;
        Call(action == 2 ? "delete_messages_for_all" : "delete_messages",Json::array({account,Json::array({msgid})}),
            [this,account,chat](const Json& result) {
                if (!result.is_null() || account != fAccount) return;
                RefreshChats();
                if (chat == fChat) { UpdatePins(); RefreshMessages(); }
            });
        break;
    }
    case 'save': {
        if (!selectedId) break;
        BMessage result('svfl'); result.AddUInt32("account",fAccount); result.AddUInt32("message",selectedId);
        BMessenger target(this); fPanel = std::make_unique<BFilePanel>(B_SAVE_PANEL,&target,nullptr,B_FILE_NODE,false,&result);
        fPanel->SetSaveText(String(selected,"fileName","attachment").c_str()); fPanel->Show(); break;
    }
    case 'svfl': {
        entry_ref directory; BPath path;
        if (message->FindRef("directory",&directory) != B_OK || BEntry(&directory).GetPath(&path) != B_OK) break;
        path.Append(Field(*message,"name")); Call("save_msg_file",Json::array({account,msgid,path.Path()})); break;
    }
    case 'impt': {
        BMessage result('ibak'); BMessenger target(this);
        fPanel = std::make_unique<BFilePanel>(B_OPEN_PANEL,&target,nullptr,B_FILE_NODE,false,&result); fPanel->Show(); break;
    }
    case 'ibak': {
        entry_ref ref; BPath path;
        if (message->FindRef("refs",&ref) != B_OK || BEntry(&ref).GetPath(&path) != B_OK) break;
        Form("Import backup","Restore into a new profile; existing profiles are retained.",{{"Backup:",path.Path()},{"Passphrase:","",true}},'imbk',"Import"); break;
    }
    case 'imbk': {
        std::string path = Field(*message,"field0"), pass = Field(*message,"field1");
        Call("add_account",Json::array(),[this,path,pass](const Json& id) {
            if (!id.is_number()) return;
            SelectAccount(id.get<uint32>()); LoadAccounts();
            Call("import_backup",Json::array({id,path,pass}),[this,id](const Json& result) {
                if (!result.is_null()) { LoadAccounts(); return; }
                LoadAccounts(); Call("is_configured",Json::array({id}),[this,id](const Json& c) {
                    if (c == true) { SelectAccount(id.get<uint32>()); Call("start_io",Json::array({id})); }
                });
            },300);
        }); break;
    }
    case 'expt': {
        if (!fAccount) break;
        BMessage result('ebak'); result.AddUInt32("account",fAccount); BMessenger target(this);
        fPanel = std::make_unique<BFilePanel>(B_OPEN_PANEL,&target,nullptr,B_DIRECTORY_NODE,false,&result); fPanel->Show(); break;
    }
    case 'ebak': {
        entry_ref ref; BPath path;
        if (message->FindRef("refs",&ref) != B_OK || BEntry(&ref).GetPath(&path) != B_OK) break;
        BMessage result('exbk'); result.AddUInt32("account",account);
        new FormWindow("Export backup","Choose a passphrase to protect your backup.",{{"Folder:",path.Path()},{"Passphrase:","",true}},BMessenger(this),result,"Export"); break;
    }
    case 'exbk': Call("export_backup",Json::array({account,Field(*message,"field0"),Field(*message,"field1")}),{},300); break;
    case 'noop': break;
    default: BWindow::MessageReceived(message);
    }
} catch (const std::exception& error) {
    // Never let input/JSON exceptions unwind through Haiku's window looper.
    ShowError(std::string("Cannot complete this action: ") + error.what());
}
