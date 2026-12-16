#include "Widgets.h"
#include <Button.h>
#include <LayoutBuilder.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <StringView.h>
#include <ScrollBar.h>
#include <ctime>
#include <sstream>
#include <algorithm>
#include <cmath>
#include <Clipboard.h>
#include <ScrollView.h>
#include <CheckBox.h>
#include <TranslationUtils.h>
#include <cctype>
#include <Url.h>

std::string String(const Json& value, const char* key, const std::string& fallback) {
    auto i = value.find(key);
    return i != value.end() && i->is_string() ? i->get<std::string>() : fallback;
}
void ShowTextWindow(const char* title, const std::string& text, const char* actionLabel,
    const BMessage* action, BMessenger target) {
    auto* window = new BWindow(BRect(0,0,490,320),title,B_TITLED_WINDOW,
        B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE);
    auto* body = new BTextView("details",B_WILL_DRAW | B_NAVIGABLE);
    body->MakeEditable(false);
    body->SetText(text.c_str());
    body->SetExplicitMinSize(BSize(300,130));
    auto* close = new BButton("close","Close",new BMessage(B_QUIT_REQUESTED));
    auto layout = BLayoutBuilder::Group<>(window,B_VERTICAL).SetInsets(B_USE_WINDOW_SPACING)
        .Add(new BScrollView("detailsScroll",body,0,false,true),1);
    auto buttons = layout.AddGroup(B_HORIZONTAL);
    if (action) {
        auto* button = new BButton("action",actionLabel,new BMessage(*action));
        button->SetTarget(target); buttons.Add(button);
    }
    buttons.AddGlue().Add(close);
    window->SetDefaultButton(close);
    window->CenterOnScreen();
    window->Show();
}
namespace {
class QrView : public BView {
public:
    explicit QrView(InvitationQr qr)
        : BView("invitationCode",B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE), fQr(std::move(qr)) {
        SetViewColor(255,255,255);
        const float minimum = std::max(200,2 * (fQr.size + 8));
        SetExplicitMinSize(BSize(minimum,minimum));
    }
    void Draw(BRect) override {
        BRect bounds = Bounds();
        int side = std::min(int(bounds.Width()) + 1,int(bounds.Height()) + 1);
        int unit = std::max(1,side / (fQr.size + 8));
        int left = (int(bounds.Width()) + 1 - unit * fQr.size) / 2;
        int top = (int(bounds.Height()) + 1 - unit * fQr.size) / 2;
        SetHighColor(0,0,0);
        for (auto [x,y] : fQr.modules)
            FillRect(BRect(left + x * unit,top + y * unit,left + (x + 1) * unit - 1,top + (y + 1) * unit - 1));
    }
private:
    InvitationQr fQr;
};
}

void ShowInvitationWindow(const char* title, InvitationQr qr, const std::string& link, BMessenger target) {
    auto* window = new BWindow(BRect(0,0,400,440),title,B_TITLED_WINDOW,
        B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE);
    auto* copyLink = new BMessage('iqcp');
    copyLink->AddString("invitation",link.c_str());
    auto* copy = new BButton("copyInvitation","Copy invitation link",copyLink);
    copy->SetTarget(target);
    auto layout = BLayoutBuilder::Group<>(window,B_VERTICAL).SetInsets(B_USE_WINDOW_SPACING);
    layout.Add(new BStringView("invitationHelp",qr.size
        ? "Scan this code in Parla or Delta Chat." : "Use the invitation link to connect."));
    if (qr.size) layout.Add(new QrView(std::move(qr)),1);
    layout.AddGroup(B_HORIZONTAL).Add(copy).AddGlue()
        .Add(new BButton("close","Close",new BMessage(B_QUIT_REQUESTED))).End();
    window->CenterOnScreen(); window->Show();
}

Composer::Composer() : BTextView("message", B_WILL_DRAW | B_NAVIGABLE | B_FRAME_EVENTS) {
    SetWordWrap(true); SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
    SetLowUIColor(B_DOCUMENT_BACKGROUND_COLOR);
    SetInsets(4,4,4,4);
    SetShiftToSend(false);
    SetExplicitMinSize(BSize(180,ComposeHeight()));
}
void Composer::SetShiftToSend(bool enabled) {
    fShiftToSend = enabled;
    SetToolTip(enabled ? "Shift+Enter sends · Enter adds a line" : "Enter sends · Shift+Enter adds a line");
}
float Composer::ComposeHeight() const {
    font_height metrics; GetFontHeight(&metrics);
    return ceilf(metrics.ascent + metrics.descent + metrics.leading) * std::clamp(CountLines(),int32(1),int32(4)) + 8;
}
void Composer::KeyDown(const char* bytes, int32 count) {
    if (count == 1 && bytes[0] == B_ENTER && bool(modifiers() & B_SHIFT_KEY) == fShiftToSend)
        Window()->PostMessage(kSend);
    else BTextView::KeyDown(bytes, count);
}
void Composer::InsertText(const char* text, int32 length, int32 offset, const text_run_array* runs) {
    BTextView::InsertText(text,length,offset,runs);
    if (Window()) Window()->PostMessage('cmod');
}
void Composer::DeleteText(int32 from, int32 to) {
    BTextView::DeleteText(from,to);
    if (Window()) Window()->PostMessage('cmod');
}
void Composer::FrameResized(float width, float height) {
    BTextView::FrameResized(width,height);
    if (Window()) Window()->PostMessage('csiz');
}
void Composer::MessageReceived(BMessage* message) {
    if (message->what == B_REFS_RECEIVED || message->WasDropped()) {
        entry_ref ref;
        if (message->FindRef("refs", &ref) == B_OK) { Window()->PostMessage(message); return; }
    }
    BTextView::MessageReceived(message);
}
void Composer::Paste(BClipboard* clipboard) {
    BMessage files(B_REFS_RECEIVED);
    if (IsEditable() && clipboard && clipboard->Lock()) {
        BMessage* data = clipboard->Data();
        entry_ref ref;
        if (data) for (int32 i = 0; data->FindRef("refs",i,&ref) == B_OK; ++i) files.AddRef("refs",&ref);
        clipboard->Unlock();
    }
    if (files.HasRef("refs") && Window()) Window()->PostMessage(&files);
    else BTextView::Paste(clipboard);
}
int64 MessageItem::Day(const Json& data) {
    time_t when = data.value("timestamp",int64_t(0));
    tm local{};
    return when && localtime_r(&when,&local) ? int64(local.tm_year) * 366 + local.tm_yday : -1;
}

MessageItem::MessageItem(Json value, bool dayMarker) : data(std::move(value)) {
    time_t when = data.value("timestamp",int64_t(0));
    char buffer[96];
    tm local{};
    if (when && localtime_r(&when,&local)) {
        if (strftime(buffer,sizeof buffer,"%H:%M",&local)) fTime = buffer;
        if (dayMarker && strftime(buffer,sizeof buffer,"%A, %x",&local)) fDate = buffer;
    }
    auto sender = data.value("sender", Json::object());
    fOutgoing = data.value("fromId", 0) == 1;
    fHeading = fOutgoing ? "You" : String(sender, "displayName", String(sender, "address", "Contact"));
    if (fOutgoing && !data.value("isInfo",false)) {
        switch (data.value("state", 0)) {
            case 19: fTime += " · draft"; break;
            case 24: fTime += " · failed"; break;
            case 26: fTime += " · sent"; break;
            case 28: fTime += " · read"; break;
            default: fTime += " · queued";
        }
    }
    if (data.value("isEdited", false)) fTime += " · edited";
    if (data.value("isPinned", false)) fTime += " · pinned";
    if (data.value("isForwarded", false)) fHeading = "Forwarded · " + fHeading;
    if (!data.value("isInfo",false) && !data.value("showPadlock",true)) fTime += " · email";
}
bool MessageItem::HasPreview() const {
    auto type = String(data,"viewType");
    return !String(data,"file").empty() && String(data,"downloadState","Done") == "Done"
        && (type == "Image" || type == "Gif" || type == "Sticker"
            || String(data,"fileMime").find("image/") == 0);
}
bool MessageItem::HasAudio() const {
    auto type = String(data,"viewType");
    return !String(data,"file").empty() && String(data,"downloadState","Done") == "Done"
        && (type == "Voice" || type == "Audio" || String(data,"fileMime").find("audio/") == 0);
}
namespace {
void WrapParagraph(const std::string& paragraph, const BFont& font, float width, std::vector<std::string>& lines) {
    if (paragraph.empty()) { lines.emplace_back(); return; }
    std::vector<size_t> offsets;
    for (size_t byte = 0; byte < paragraph.size(); ++byte)
        if ((static_cast<unsigned char>(paragraph[byte]) & 0xc0) != 0x80) offsets.push_back(byte);
    if (offsets.empty()) { lines.push_back(paragraph); return; }
    offsets.push_back(paragraph.size());
    const size_t count = offsets.size() - 1;
    std::vector<float> advances(count,0);
    constexpr size_t chunk = 512;
    for (size_t start = 0; start < count; start += chunk)
        font.GetEscapements(paragraph.c_str() + offsets[start],std::min(chunk,count - start),advances.data() + start);
    for (size_t start = 0; start < count;) {
        size_t end = start, breakAt = start;
        float length = 0;
        while (end < count) {
            length += std::max(0.0f,advances[end]) * font.Size();
            if (end > start && length > width) break;
            if (paragraph[offsets[end]] == ' ' || paragraph[offsets[end]] == '\t') breakAt = end + 1;
            ++end;
        }
        if (end < count && breakAt > start) end = breakAt;
        lines.push_back(paragraph.substr(offsets[start],offsets[end] - offsets[start]));
        start = end;
    }
}
}

void MessageItem::Update(BView* owner, const BFont* font) {
    BListItem::Update(owner, font);
    font_height metrics; font->GetHeight(&metrics);
    fLineHeight = ceilf(metrics.ascent + metrics.descent + metrics.leading) + 2;
    float width = std::max(40.0f, owner->Bounds().Width() - 70);
    std::string text;
    if (data.contains("quote") && data["quote"].is_object()) {
        auto quoted = String(data["quote"],"text");
        size_t end = 0;
        int lines = 1;
        while (end < quoted.size() && end < 240) {
            if (quoted[end] == '\n' && ++lines > 3) break;
            ++end;
        }
        while (end < quoted.size() && end && (static_cast<unsigned char>(quoted[end]) & 0xc0) == 0x80) --end;
        if (end < quoted.size()) { quoted.resize(end); quoted += "…"; }
        auto author = String(data["quote"],"authorDisplayName");
        text = "> " + (author.empty() ? "" : author + ": ") + quoted + "\n";
    }
    std::string body = String(data, "text");
    if (body.size() > 16384) {
        size_t end = 16384;
        while (end && (static_cast<unsigned char>(body[end]) & 0xc0) == 0x80) --end;
        body.resize(end); body += "\n[Long message: use Copy text for the complete contents]";
    }
    text += body;
    if (!String(data,"fileName").empty()) {
        text += HasAudio() ? "\n[Play audio: " : "\n[Attachment: ";
        text += String(data,"fileName") + "]";
    }
    if (data.value("hasLocation",false)) text += "\n[View shared location]";
    std::string download = String(data, "downloadState");
    if (download == "Available" || download == "Failure")
        text += "\n[Use Message → Download attachment]";
    else if (download == "InProgress") text += "\n[Downloading attachment…]";
    if (!String(data, "error").empty()) text += "\n" + String(data, "error");
    if (data.contains("reactions") && data["reactions"].is_object()) {
        auto reactions = data["reactions"].value("reactions", Json::array());
        if (reactions.is_array()) for (const auto& reaction : reactions)
            text += "\n" + String(reaction, "emoji") + "  " + std::to_string(reaction.value("count", 0u)) + (reaction.value("isFromSelf",false) ? " · you" : "");
    }
    fLines.clear();
    std::istringstream input(text); std::string paragraph;
    while (std::getline(input,paragraph)) WrapParagraph(paragraph,*font,width,fLines);
    if (fLines.empty()) fLines.emplace_back();
    fMediaHeight = previewsEnabled && HasPreview() ? (String(data,"viewType") == "Sticker" ? 168 : 240) : 0;
    SetHeight((fLines.size() + 2) * fLineHeight + 24 + fMediaHeight + (fDate.empty() ? 0 : fLineHeight + 12));
}
void MessageItem::DrawItem(BView* owner, BRect rect, bool) {
    owner->SetHighUIColor(B_LIST_BACKGROUND_COLOR); owner->FillRect(rect);
    BFont font; owner->GetFont(&font); BFont small(font); small.SetSize(font.Size() * 0.88f);
    BRect bubble = rect; bubble.InsetBy(6, 4);
    if (!fDate.empty()) {
        owner->SetHighUIColor(B_LIST_ITEM_TEXT_COLOR);
        owner->SetFont(&small);
        owner->DrawString(fDate.c_str(),BPoint(rect.left + std::max(6.0f,(rect.Width() - small.StringWidth(fDate.c_str())) / 2),
            rect.top + fLineHeight + 2));
        bubble.top += fLineHeight + 12;
        owner->SetFont(&font);
    }
    if (fOutgoing) bubble.left += 24; else bubble.right -= 24;
    rgb_color base = ui_color(IsSelected() ? B_LIST_SELECTED_BACKGROUND_COLOR : B_PANEL_BACKGROUND_COLOR);
    // Blend with theme colors to preserve light/dark theme text contrast.
    if (!IsSelected() && fOutgoing) {
        rgb_color accent = ui_color(B_CONTROL_HIGHLIGHT_COLOR);
        base = {uint8((3 * base.red + accent.red) / 4),
            uint8((3 * base.green + accent.green) / 4),
            uint8((3 * base.blue + accent.blue) / 4),255};
    }
    owner->SetHighColor(base);
    owner->FillRoundRect(bubble, 6, 6);
    owner->SetHighUIColor(IsSelected() ? B_LIST_SELECTED_ITEM_TEXT_COLOR : B_LIST_ITEM_TEXT_COLOR);
    BPoint point(bubble.left + 10, bubble.top + fLineHeight);
    owner->SetFont(&small); owner->DrawString(fHeading.c_str(), point); owner->SetFont(&font);
    for (const auto& line : fLines) { point.y += fLineHeight; owner->DrawString(line.c_str(), point); }
    if (fMediaHeight) {
        BRect area(bubble.left + 10, point.y + 8, bubble.right - 10, point.y + fMediaHeight);
        if (preview) {
            float scale = std::min({1.0f,area.Width() / (preview->Bounds().Width()+1),
                area.Height() / (preview->Bounds().Height()+1)});
            BRect dest(0,0,(preview->Bounds().Width()+1)*scale-1,(preview->Bounds().Height()+1)*scale-1);
            dest.OffsetTo(area.left,area.top);
            owner->SetDrawingMode(B_OP_ALPHA);
            owner->SetBlendingMode(B_PIXEL_ALPHA,B_ALPHA_OVERLAY);
            owner->DrawBitmap(preview.get(),preview->Bounds(),dest);
            owner->SetDrawingMode(B_OP_COPY);
        } else owner->DrawString("Image · double-click to open",BPoint(area.left,area.top+fLineHeight));
    }
    owner->SetFont(&small);
    owner->DrawString(fTime.c_str(), BPoint(std::max(bubble.left + 10, bubble.right - 10 - small.StringWidth(fTime.c_str())), bubble.bottom - 7));
    owner->SetFont(&font);
}
MessageList::MessageList() : BListView("messages", B_SINGLE_SELECTION_LIST, B_WILL_DRAW | B_NAVIGABLE | B_FRAME_EVENTS) {}
void MessageList::FrameResized(float width, float height) {
    BListView::FrameResized(width, height);
    if (auto* bar = ScrollBar(B_VERTICAL)) {
        float total = CountItems() ? ItemFrame(CountItems() - 1).bottom + 1 : 0;
        bar->SetRange(0, std::max(0.0f, total - height));
        bar->SetProportion(total > 0 ? std::min(1.0f, height / total) : 1.0f);
    }
    Invalidate();
}
void MessageList::MouseDown(BPoint point) {
    uint32 buttons = 0; Window()->CurrentMessage()->FindUInt32("buttons", &buttons);
    if (buttons & B_SECONDARY_MOUSE_BUTTON) ShowActions(IndexOf(point),point);
    else BListView::MouseDown(point);
}
void MessageList::KeyDown(const char* bytes, int32 count) {
    auto* key = Window()->CurrentMessage();
    int32 code = key ? key->GetInt32("key",0) : 0;
    uint32 menuKey = 0;
    get_modifier_key(B_MENU_KEY,&menuKey);
    const int32 selected = CurrentSelection();
    if (selected >= 0 && ((code != 0 && uint32(code) == menuKey)
        || (code == B_F10_KEY && count == 1 && bytes[0] == B_FUNCTION_KEY && (modifiers() & B_SHIFT_KEY)))) {
        BRect bounds = ItemFrame(selected) & Bounds();
        ShowActions(selected,BPoint(bounds.left + 12,bounds.top + 10));
        return;
    }
    if (selected >= 0 && count == 1 && bytes[0] == B_ENTER) {
        const auto& data = static_cast<MessageItem*>(ItemAt(selected))->data;
        if (!String(data,"file").empty() || data.value("hasLocation",false) || String(data,"downloadState","Done") != "Done")
            Window()->PostMessage('view');
        else Window()->PostMessage('repl');
        return;
    }
    BListView::KeyDown(bytes,count);
}

void MessageList::ShowActions(int32 index, BPoint point) {
    auto* row = dynamic_cast<MessageItem*>(ItemAt(index));
    if (!row) return;
    Select(index);
    BPopUpMenu menu("Message");
    const auto& data = row->data;
    auto add = [&](const char* label, uint32 what) { menu.AddItem(new BMenuItem(label,new BMessage(what))); };
    bool info = data.value("isInfo",false);
    bool own = data.value("fromId",0) == 1;
    int state = data.value("state",0);
    if (!info) {
        add("Reply",'repl');
        add("React…",'reac');
        add("Forward…",'fwrd');
        add("Keep in Saved Messages",'keep');
        if (state != 19 && state != 24) add(data.value("isPinned",false) ? "Unpin message" : "Pin message",'mpin');
        if (own && state >= 26 && !String(data,"text").empty()) add("Edit…",'edit');
    }
    auto quote = data.find("quote");
    if (quote != data.end() && quote->is_object() && quote->contains("messageId"))
        add("Go to quoted message",'quot');
    if (data.value("hasLocation",false)) add("View shared location…",'locv');
    std::string body = String(data,"text");
    if (!body.empty()) {
        add("Read message text…",'txt!');
        add("Copy text",'copy');
        auto* links = new BMenu("Open link");
        size_t start = 0;
        while (links->CountItems() < 12 && (start = body.find("http",start)) != std::string::npos) {
            if (body.compare(start,7,"http://") && body.compare(start,8,"https://")) { start += 4; continue; }
            size_t end = body.find_first_of(" \t\r\n<>\"'",start);
            if (end == std::string::npos) end = body.size();
            auto url = body.substr(start,end - start);
            start = end;
            while (!url.empty() && std::string_view(".,;:!?)]}").find(url.back()) != std::string_view::npos) url.pop_back();
            BUrl address;
            address = url.c_str();
            if (!address.IsValid() || !address.HasHost()) continue;
            auto* open = new BMessage('hurl'); open->AddString("url",url.c_str());
            BString label(url.c_str());
            be_plain_font->TruncateString(&label,B_TRUNCATE_END,480);
            links->AddItem(new BMenuItem(label.String(),open));
        }
        if (links->CountItems()) menu.AddItem(links); else delete links;
    }
    std::string download = String(data,"downloadState");
    if (download == "Available" || download == "Failure") add("Download attachment",'down');
    if (!String(data,"file").empty()) {
        if (row->HasPreview()) add("Preview image…",'view');
        else if (row->HasAudio()) add("Play audio…",'view');
        else if (String(data,"viewType") == "Vcard") add("Read contact card…",'view');
        else if (String(data,"viewType") == "Webxdc") add("Open shared app…",'view');
        add("Open attachment externally…",'open');
        add("Save attachment…",'save');
    }
    if (own && state == 24) add("Retry sending",'retr');
    menu.AddSeparatorItem();
    add("Message details…",'info');
    add("Delete…",'dele');
    if (auto* chosen = menu.Go(ConvertToScreen(point))) Window()->PostMessage(chosen->Message());
}
FormWindow::FormWindow(const char* title, const char* explanation, std::vector<FormField> fields,
    BMessenger target, BMessage result, const char* action)
    : BWindow(BRect(0,0,470,160), title, B_TITLED_WINDOW,
        B_AUTO_UPDATE_SIZE_LIMITS | B_NOT_ZOOMABLE | B_NOT_RESIZABLE | B_CLOSE_ON_ESCAPE),
      fTarget(target), fResult(result) {
    auto* body = new BGroupView(B_VERTICAL);
    auto layout = BLayoutBuilder::Group<>(body, B_VERTICAL, B_USE_DEFAULT_SPACING).SetInsets(B_USE_WINDOW_SPACING);
    layout.Add(new BStringView("explanation", explanation));
    for (const auto& field : fields) {
        auto* control = new BTextControl("field", field.label, "", nullptr);
        // HideTyping(true) clears existing text in Haiku's BTextView.
        control->TextView()->HideTyping(field.secret);
        control->SetText(field.value.c_str());
        layout.Add(control); fFields.push_back(control);
    }
    auto* ok = new BButton("ok", action, new BMessage(kFormOK));
    layout.AddGroup(B_HORIZONTAL).AddGlue()
        .Add(new BButton("cancel", "Cancel", new BMessage(B_QUIT_REQUESTED))).Add(ok).End();
    // The window needs a layout too; AddChild alone leaves body at zero size.
    BLayoutBuilder::Group<>(this, B_VERTICAL, 0).Add(body);
    SetDefaultButton(ok); CenterOnScreen();
    if (!fFields.empty()) fFields[0]->MakeFocus();
    Show();
}
void FormWindow::MessageReceived(BMessage* message) {
    if (message->what != kFormOK) { BWindow::MessageReceived(message); return; }
    for (size_t i = 0; i < fFields.size(); ++i)
        fResult.AddString(("field" + std::to_string(i)).c_str(), fFields[i]->Text());
    if (fTarget.SendMessage(&fResult) == B_OK) Quit();
}

ChatItem::ChatItem(const Json& data) : id(data.value("id", 0u)),
    fName(String(data,"name")), fPreview(String(data,"summaryText2")),
    fUnread(data.value("freshMessageCounter",0u)), fArchived(data.value("isArchived",false)),
    fPinned(data.value("isPinned",false)), fMuted(data.value("isMuted",false)) {
    if (data.value("isSelfTalk",false) && (fPreview.empty() || fPreview == "No messages.")) fPreview = "Private notes to yourself";
    if (data.value("isDeviceTalk",false) && (fPreview.empty() || fPreview == "No messages.")) fPreview = "Notices from Chatmail";
    auto path = String(data,"avatarPath");
    if (!path.empty()) fAvatar.reset(BTranslationUtils::GetBitmap(path.c_str()));
    unsigned color = 0x607d8b; auto hex = String(data,"color");
    if (!hex.empty()) sscanf(hex.c_str(), "#%x", &color);
    fColor = {uint8(color >> 16),uint8(color >> 8),uint8(color),255};
    size_t end = 1;
    while (end < fName.size() && (static_cast<unsigned char>(fName[end]) & 0xc0) == 0x80) ++end;
    fInitial = fName.substr(0,end);
    std::string sender = String(data,"summaryText1");
    if (!sender.empty() && !fPreview.empty()) fPreview = sender + ": " + fPreview;
    if (data.value("isContactRequest",false)) fPreview = "Contact request · " + fPreview;
    if (fPinned) fPreview = "Pinned · " + fPreview;
    if (fMuted) fPreview = "Muted · " + fPreview;
    auto updated = data.find("lastUpdated");
    if (updated != data.end() && updated->is_number_integer()) {
        time_t when = updated->get<int64_t>() / 1000, now = time(nullptr);
        tm local{}, today{};
        char date[32];
        if (localtime_r(&now,&today) && localtime_r(&when,&local)) {
            const char* format = local.tm_year == today.tm_year && local.tm_yday == today.tm_yday
                ? "%H:%M" : (when <= now && difftime(now,when) < 6 * 86400 ? "%a" : "%x");
            if (strftime(date,sizeof date,format,&local)) fTime = date;
        }
    }
}
void ChatItem::Update(BView* owner, const BFont* font) {
    BListItem::Update(owner,font); SetHeight(std::max(54.0f, font->Size() * 3.5f));
}
void ChatItem::DrawItem(BView* owner, BRect rect, bool) {
    owner->SetHighUIColor(IsSelected() ? B_LIST_SELECTED_BACKGROUND_COLOR : B_LIST_BACKGROUND_COLOR);
    owner->FillRect(rect);
    BRect avatar(rect.left + 7, rect.top + 8, rect.left + 43, rect.top + 44);
    if (fAvatar) {
        owner->SetDrawingMode(B_OP_ALPHA); owner->DrawBitmap(fAvatar.get(),fAvatar->Bounds(),avatar);
        owner->SetDrawingMode(B_OP_COPY);
    } else {
        owner->SetHighColor(fColor); owner->FillEllipse(avatar);
        owner->SetHighColor(255,255,255); owner->DrawString(fInitial.c_str(),BPoint(avatar.left + 11,avatar.top + 24));
    }
    owner->SetHighUIColor(IsSelected() ? B_LIST_SELECTED_ITEM_TEXT_COLOR : B_LIST_ITEM_TEXT_COLOR);
    BFont font; owner->GetFont(&font); BString name(fName.c_str()), preview(fPreview.c_str());
    BFont title(font);
    if (fUnread && !fMuted) { title = *be_bold_font; title.SetSize(font.Size()); }
    const float left = rect.left + 53, right = rect.right - 9;
    const float timeWidth = font.StringWidth(fTime.c_str());
    title.TruncateString(&name,B_TRUNCATE_END,std::max(1.0f,right - left - timeWidth - 8));
    owner->SetFont(&title);
    owner->DrawString(name.String(),BPoint(left,rect.top + 22));
    owner->SetFont(&font);
    owner->DrawString(fTime.c_str(),BPoint(right - timeWidth,rect.top + 22));
    BFont small(font); small.SetSize(font.Size() * 0.88f); owner->SetFont(&small);
    std::string unread = fUnread ? std::to_string(fUnread) : "";
    const float badgeWidth = unread.empty() ? 0 : small.StringWidth(unread.c_str()) + 12;
    small.TruncateString(&preview,B_TRUNCATE_END,std::max(1.0f,right - left - badgeWidth - 5));
    owner->DrawString(preview.String(),BPoint(left,rect.top + 42));
    if (badgeWidth) {
        owner->SetHighUIColor(fMuted || IsSelected() ? B_PANEL_BACKGROUND_COLOR : B_LIST_SELECTED_BACKGROUND_COLOR);
        owner->FillRoundRect(BRect(right - badgeWidth,rect.top + 29,right,rect.top + 46),6,6);
        owner->SetHighUIColor(fMuted || IsSelected() ? B_PANEL_TEXT_COLOR : B_LIST_SELECTED_ITEM_TEXT_COLOR);
        owner->DrawString(unread.c_str(),BPoint(right - badgeWidth + 6,rect.top + 42));
    }
    owner->SetFont(&font);
}

ChatList::ChatList() : BListView("chats") {}

void ChatList::MouseDown(BPoint point) {
    uint32 buttons = Window()->CurrentMessage()->GetUInt32("buttons",0);
    if (!(buttons & B_SECONDARY_MOUSE_BUTTON)) { BListView::MouseDown(point); return; }
    const auto* chat = dynamic_cast<ChatItem*>(ItemAt(IndexOf(point)));
    if (!chat) return;
    BPopUpMenu menu("Chat");
    auto add = [&](const char* label, uint32 what) {
        auto* message = new BMessage(what);
        message->AddUInt32("chat",chat->id);
        menu.AddItem(new BMenuItem(label,message));
    };
    add("Chat information…",'cinf');
    add(chat->Unread() ? "Mark as read" : "Mark as unread",chat->Unread() ? 'crea' : 'cunr');
    if (!chat->Archived()) add(chat->Pinned() ? "Unpin chat" : "Pin chat",chat->Pinned() ? 'cunp' : 'cpin');
    add(chat->Muted() ? "Unmute chat" : "Mute chat",chat->Muted() ? 'cmof' : 'cmon');
    add(chat->Archived() ? "Unarchive chat" : "Archive chat",chat->Archived() ? 'unac' : 'cark');
    menu.AddSeparatorItem();
    add("Delete chat…",'dcht');
    if (auto* chosen = menu.Go(ConvertToScreen(point))) Window()->PostMessage(chosen->Message());
}
PreferencesWindow::PreferencesWindow(BMessenger target, bool notifications, bool previews, bool shiftToSend)
    : BWindow(BRect(0,0,350,175),"Parla preferences",B_TITLED_WINDOW,
        B_AUTO_UPDATE_SIZE_LIMITS | B_NOT_ZOOMABLE | B_NOT_RESIZABLE | B_CLOSE_ON_ESCAPE),
      fTarget(target) {
    fNotifications = new BCheckBox("notifications","Show desktop notifications",nullptr);
    fPreviews = new BCheckBox("previews","Show inline image previews",nullptr);
    fShiftToSend = new BCheckBox("shiftToSend","Press Shift+Enter to send",nullptr);
    fNotifications->SetValue(notifications ? B_CONTROL_ON : B_CONTROL_OFF);
    fPreviews->SetValue(previews ? B_CONTROL_ON : B_CONTROL_OFF);
    fShiftToSend->SetValue(shiftToSend ? B_CONTROL_ON : B_CONTROL_OFF);
    auto* apply = new BButton("apply","Apply",new BMessage('pfok'));
    BLayoutBuilder::Group<>(this,B_VERTICAL).SetInsets(B_USE_WINDOW_SPACING)
        .Add(fNotifications).Add(fPreviews).Add(fShiftToSend)
        .AddGroup(B_HORIZONTAL).AddGlue()
            .Add(new BButton("cancel","Cancel",new BMessage(B_QUIT_REQUESTED))).Add(apply).End();
    SetDefaultButton(apply); CenterOnScreen(); Show();
}

void PreferencesWindow::MessageReceived(BMessage* message) {
    if (message->what != 'pfok') { BWindow::MessageReceived(message); return; }
    BMessage result('pfok');
    result.AddBool("notifications",fNotifications->Value() == B_CONTROL_ON);
    result.AddBool("previews",fPreviews->Value() == B_CONTROL_ON);
    result.AddBool("shiftToSend",fShiftToSend->Value() == B_CONTROL_ON);
    if (fTarget.SendMessage(&result) == B_OK) Quit();
}

ChoiceWindow::ChoiceWindow(const char* title, std::vector<Choice> choices, BMessenger target,
    BMessage result, const char* action, ChoicePage page)
    : BWindow(BRect(0,0,600,390),title,B_TITLED_WINDOW,B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE),
      fTarget(target), fResult(result), fChoices(std::move(choices)), fSecondaryAction(page.secondaryAction) {
    fList = new BListView("choices");
    fList->SetSelectionMessage(new BMessage('csel'));
    fList->SetInvocationMessage(new BMessage('cact'));
    fAction = new BButton("choose",action,new BMessage('cact'));
    auto* scroll = new BScrollView("choiceScroll",fList,0,false,true);
    scroll->SetExplicitMinSize(BSize(340,160));
    auto layout = BLayoutBuilder::Group<>(this,B_VERTICAL).SetInsets(B_USE_WINDOW_SPACING);
    fFilter = page.status ? nullptr : new BTextControl("filter","Filter:","",nullptr);
    if (fFilter) {
        fFilter->SetModificationMessage(new BMessage('cftr'));
        layout.Add(fFilter,0);
    } else layout.Add(new BStringView("status",page.status));
    layout.Add(scroll,1);
    auto buttons = layout.AddGroup(B_HORIZONTAL);
    if (page.previous || page.next) {
        auto* back = new BButton("previous","Previous page",new BMessage('calt'));
        auto* forward = new BButton("next","Next page",new BMessage('calt'));
        for (auto item : {std::make_pair(back,page.previous),std::make_pair(forward,page.next)}) {
            if (item.second) item.first->Message()->AddMessage("action",item.second);
            else item.first->SetEnabled(false);
            buttons.Add(item.first);
        }
    }
    if (page.alternative && page.alternativeLabel) {
        auto* other = new BButton("alternative",page.alternativeLabel,new BMessage('calt'));
        other->Message()->AddMessage("action",page.alternative);
        buttons.Add(other);
    }
    buttons.AddGlue().Add(new BButton("cancel","Close",new BMessage(B_QUIT_REQUESTED)));
    if (page.secondaryAction && page.secondaryLabel) {
        fSecondary = new BButton("secondary",page.secondaryLabel,new BMessage('csec'));
        buttons.Add(fSecondary);
    }
    buttons.Add(fAction);
    Filter();
    SetDefaultButton(fAction); CenterOnScreen();
    if (fFilter) fFilter->MakeFocus(); else fList->MakeFocus();
    Show();
}

ChoiceWindow::~ChoiceWindow() {
    while (auto* item = fList->RemoveItem(int32(0))) delete item;
}

void ChoiceWindow::Filter() {
    BString query(fFilter ? fFilter->Text() : "");
    while (auto* item = fList->RemoveItem(int32(0))) delete item;
    fVisible.clear();
    for (size_t i = 0; i < fChoices.size(); ++i) {
        BString label(fChoices[i].label.c_str());
        if (!query.IsEmpty() && label.IFindFirst(query.String()) < 0) continue;
        label.ReplaceAll("\n"," "); label.ReplaceAll("\r"," ");
        fList->AddItem(new BStringItem(label.String()));
        fVisible.push_back(i);
    }
    if (!fVisible.empty()) fList->Select(0);
    fAction->SetEnabled(!fVisible.empty());
    if (fSecondary) fSecondary->SetEnabled(!fVisible.empty());
}

void ChoiceWindow::MessageReceived(BMessage* message) {
    switch (message->what) {
    case 'cftr': Filter(); break;
    case 'csel':
        fAction->SetEnabled(fList->CurrentSelection() >= 0);
        if (fSecondary) fSecondary->SetEnabled(fList->CurrentSelection() >= 0);
        break;
    case 'cact': case 'csec': {
        int32 index = fList->CurrentSelection();
        if (index < 0 || size_t(index) >= fVisible.size()) break;
        const auto& choice = fChoices[fVisible[index]];
        BMessage result(fResult);
        if (message->what == 'csec') result.what = fSecondaryAction;
        result.AddUInt32("choice",choice.id);
        result.AddUInt32("destination",choice.chat);
        result.AddBool("archived",choice.archived);
        result.AddBool("unread",choice.unread);
        if (fTarget.SendMessage(&result) == B_OK && message->what == 'cact') Quit();
        break;
    }
    case 'calt': {
        BMessage result;
        if (message->FindMessage("action",&result) == B_OK && fTarget.SendMessage(&result) == B_OK) Quit();
        break;
    }
    default: BWindow::MessageReceived(message); break;
    }
}

DiagnosticsWindow::DiagnosticsWindow(const std::string& summary, const std::string& text)
    : BWindow(BRect(30,40,820,580),"Parla diagnostics",B_TITLED_WINDOW,B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE) {
    fSummary = new BTextView("diagnosticSummary", B_WILL_DRAW | B_NAVIGABLE);
    fSummary->MakeEditable(false); fSummary->SetWordWrap(true); fSummary->SetText(summary.c_str());
    fSummary->SetExplicitMinSize(BSize(570,165)); fSummary->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED,200));
    fText = new BTextView("diagnostics", B_WILL_DRAW | B_NAVIGABLE);
    fText->MakeEditable(false); fText->SetWordWrap(true); fText->SetText(text.c_str());
    fText->SetExplicitMinSize(BSize(570,220));
    auto* scroll = new BScrollView("logs",fText,0,false,true);
    BLayoutBuilder::Group<>(this,B_VERTICAL).SetInsets(B_USE_WINDOW_SPACING)
        .Add(new BScrollView("summary",fSummary,0,false,true))
        .Add(new BStringView("help","RPC results, core events and server stderr · newest entries below"))
        .Add(scroll,1).AddGroup(B_HORIZONTAL)
            .Add(new BCheckBox("pause","Pause updates",new BMessage('paus')))
            .AddGlue().Add(new BButton("copy","Copy all",new BMessage('copy')))
            .Add(new BButton("close","Close",new BMessage(B_QUIT_REQUESTED))).End();
    Show(); PostMessage('tail');
}
void DiagnosticsWindow::MessageReceived(BMessage* message) {
    if (message->what == 'tail') fText->ScrollToOffset(fText->TextLength());
    else if (message->what == 'logs') {
        const char* text;
        if (!fPaused && message->FindString("text",&text) == B_OK) {
            fText->SetText(text); fText->ScrollToOffset(fText->TextLength());
            if (message->FindString("summary",&text) == B_OK) fSummary->SetText(text);
        }
    } else if (message->what == 'paus') fPaused = !fPaused;
    else if (message->what == 'copy') {
        if (be_clipboard->Lock()) {
            std::string report = std::string(fSummary->Text()) + "\n\n" + fText->Text();
            be_clipboard->Clear(); be_clipboard->Data()->AddData("text/plain",B_MIME_TYPE,report.data(),report.size());
            be_clipboard->Commit(); be_clipboard->Unlock();
        }
    } else BWindow::MessageReceived(message);
}
ProfileWindow::ProfileWindow(BMessenger target, uint32 account, const std::string& name,
    const std::string& details, bool configured)
    : BWindow(BRect(0,0,620,360),"Profile settings",B_TITLED_WINDOW,B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE),
      fTarget(target), fAccount(account) {
    fName = new BTextControl("name","Display name:",name.c_str(),nullptr);
    auto* info = new BTextView("profileDetails",B_WILL_DRAW | B_NAVIGABLE);
    info->MakeEditable(false); info->SetWordWrap(true); info->SetText(details.c_str());
    info->SetExplicitMinSize(BSize(350,130));
    auto layout = BLayoutBuilder::Group<>(this,B_VERTICAL).SetInsets(B_USE_WINDOW_SPACING);
    layout.Add(fName).Add(new BScrollView("info",info,0,false,true),1);
    if (!configured) layout.AddGroup(B_HORIZONTAL)
        .Add(new BButton("chatmail","Set up Chatmail…",new BMessage('rprf')))
        .Add(new BButton("email","Use email…",new BMessage('rmai')))
        .Add(new BButton("link","Link device…",new BMessage('rlnk'))).End();
    layout.AddGroup(B_HORIZONTAL)
        .Add(new BButton("delete","Delete profile…",new BMessage('rmcf')))
        .Add(new BButton("diagnostics","Diagnostics…",new BMessage('diag'))).AddGlue()
        .Add(new BButton("cancel","Close",new BMessage(B_QUIT_REQUESTED)))
        .Add(new BButton("ok","Save name",new BMessage('svst'))).End();
    CenterOnScreen(); Show();
}
void ProfileWindow::MessageReceived(BMessage* message) {
    switch (message->what) {
    case 'svst': case 'rprf': case 'rmai': case 'rlnk': case 'rmcf': case 'diag': {
        BMessage result(message->what); result.AddUInt32("account",fAccount); result.AddString("field0",fName->Text());
        if (fTarget.SendMessage(&result) == B_OK && message->what != 'diag') Quit();
        break;
    }
    default: BWindow::MessageReceived(message);
    }
}

namespace {
struct Emoji { const char* text; const char* name; };
const Emoji kEmojis[] = {
    {"👍","thumbs up yes like"}, {"👎","thumbs down no"}, {"❤️","red heart love"},
    {"😂","laugh tears joy"}, {"😊","smile happy"}, {"😍","heart eyes love"},
    {"🥰","smiling hearts"}, {"😘","kiss"}, {"😎","cool sunglasses"},
    {"🤔","thinking"}, {"😮","surprised wow"}, {"😢","cry sad"},
    {"😭","sob crying"}, {"😡","angry"}, {"😅","sweat smile relieved"},
    {"😉","wink"}, {"🙃","upside down"}, {"🤣","rolling laughing"},
    {"😴","sleep tired"}, {"🤯","mind blown"}, {"🥳","party celebrate"},
    {"🤗","hug"}, {"🫠","melting"}, {"🤦","facepalm"},
    {"🤷","shrug"}, {"👀","eyes looking"}, {"💯","hundred perfect"},
    {"🎉","party celebration"}, {"🔥","fire"}, {"✨","sparkles"},
    {"✅","check done yes"}, {"❌","cross no"}, {"❓","question"},
    {"⚠️","warning"}, {"🙏","thanks please pray"}, {"👏","clap applause"},
    {"👋","wave hello goodbye"}, {"👌","okay"}, {"🤞","fingers crossed luck"},
    {"💪","strong muscle"}, {"🫶","heart hands"}, {"✌️","peace victory"},
    {"💔","broken heart"}, {"💚","green heart"}, {"💙","blue heart"},
    {"💜","purple heart"}, {"🐱","cat"}, {"🐶","dog"},
    {"🐾","paw prints"}, {"🌻","sunflower"}, {"🌱","seedling plant vegan"},
    {"🌍","earth world"}, {"☀️","sun"}, {"🌙","moon night"},
    {"🌈","rainbow"}, {"☕","coffee tea"}, {"🍕","pizza"},
    {"🎂","birthday cake"}, {"🎁","gift present"}, {"🎵","music"},
    {"🚀","rocket"}, {"💻","computer coding"}, {"📷","camera photo"},
    {"📍","location pin"}, {"🏠","home"}, {"⏳","waiting hourglass"},
};
class EmojiItem : public BStringItem {
public:
    explicit EmojiItem(const Emoji& value) : BStringItem((std::string(value.text)+"   "+value.name).c_str()), emoji(value.text) {}
    std::string emoji;
};
}
EmojiPicker::EmojiPicker(BMessenger target, BMessage result, bool reaction)
    : BWindow(BRect(0,0,360,420),reaction ? "React with emoji" : "Insert emoji",B_TITLED_WINDOW,
        B_AUTO_UPDATE_SIZE_LIMITS | B_NOT_ZOOMABLE | B_CLOSE_ON_ESCAPE), fTarget(target), fResult(result) {
    fSearch = new BTextControl("emojiSearch","Search:","",nullptr);
    fSearch->SetModificationMessage(new BMessage('eflt'));
    fList = new BListView("emojis"); fList->SetInvocationMessage(new BMessage('epck'));
    auto* scroll = new BScrollView("emojiScroll",fList,0,false,true);
    scroll->SetExplicitMinSize(BSize(300,250));
    fCustom = new BTextControl("customEmoji","Or paste emoji:","",nullptr);
    fCustom->TextView()->SetMaxBytes(64);
    auto* choose = new BButton("chooseEmoji",reaction ? "React" : "Insert",new BMessage('epck'));
    auto layout = BLayoutBuilder::Group<>(this,B_VERTICAL).SetInsets(B_USE_WINDOW_SPACING)
        .Add(fSearch).Add(scroll).Add(fCustom);
    if (reaction) layout.Add(new BButton("removeReaction","Remove my reactions",new BMessage('erem')));
    layout.AddGroup(B_HORIZONTAL).AddGlue()
        .Add(new BButton("cancel","Cancel",new BMessage(B_QUIT_REQUESTED))).Add(choose).End();
    SetDefaultButton(choose); Filter(); CenterOnScreen(); fSearch->MakeFocus(); Show();
}
void EmojiPicker::Filter() {
    while (auto* item = fList->RemoveItem(int32(0))) delete item;
    std::string query = fSearch->Text();
    std::transform(query.begin(),query.end(),query.begin(),[](unsigned char c) { return std::tolower(c); });
    for (const auto& emoji : kEmojis)
        if (query.empty() || std::string(emoji.name).find(query) != std::string::npos || query == emoji.text)
            fList->AddItem(new EmojiItem(emoji));
    if (fList->CountItems()) fList->Select(0);
}
void EmojiPicker::MessageReceived(BMessage* message) {
    if (message->what == 'eflt') { Filter(); return; }
    if (message->what == 'epck' || message->what == 'erem') {
        auto* item = dynamic_cast<EmojiItem*>(fList->ItemAt(fList->CurrentSelection()));
        std::string emoji = fCustom->Text();
        if (emoji.empty() && item) emoji = item->emoji;
        if (message->what == 'epck' && emoji.empty()) return;
        BMessage result(fResult); result.AddString("emoji",message->what == 'erem' ? "" : emoji.c_str());
        if (fTarget.SendMessage(&result) == B_OK) {
            Quit();
        }
        return;
    }
    BWindow::MessageReceived(message);
}

RelaysWindow::RelaysWindow(BMessenger target, uint32 account, const Json& transports)
    : BWindow(BRect(0,0,520,320),("Relays · profile " + std::to_string(account)).c_str(),B_TITLED_WINDOW,
        B_AUTO_UPDATE_SIZE_LIMITS | B_NOT_ZOOMABLE | B_CLOSE_ON_ESCAPE),fTarget(target),fAccount(account) {
    fList = new BListView("relays");
    for (const auto& transport : transports) {
        auto address = String(transport,"addr");
        if (address.empty()) continue;
        fAddresses.push_back(address);
        fList->AddItem(new BStringItem((address + " · IMAP: " + String(transport,"imapServer","automatic")
            + " · SMTP: " + String(transport,"smtpServer","automatic")).c_str()));
    }
    auto* scroll = new BScrollView("relayScroll",fList,0,false,true);
    scroll->SetExplicitMinSize(BSize(480,150));
    BLayoutBuilder::Group<>(this,B_VERTICAL).SetInsets(B_USE_WINDOW_SPACING)
        .Add(new BStringView("hint","Relay addresses used by this profile"))
        .Add(scroll)
        .AddGroup(B_HORIZONTAL)
            .Add(new BButton("addRelay","Add relay…",new BMessage('rlad')))
            .Add(new BButton("removeRelay","Remove selected…",new BMessage('rlrm'))).AddGlue()
            .Add(new BButton("close","Close",new BMessage(B_QUIT_REQUESTED))).End();
    CenterOnScreen(); Show();
}
void RelaysWindow::MessageReceived(BMessage* message) {
    if (message->what == 'rlad' || message->what == 'rlrm') {
        BMessage result(message->what); result.AddUInt32("account",fAccount);
        if (message->what == 'rlrm') {
            int32 index = fList->CurrentSelection();
            if (index < 0 || size_t(index) >= fAddresses.size()) return;
            result.AddString("address",fAddresses[index].c_str());
        }
        if (fTarget.SendMessage(&result) == B_OK) {
            Quit();
        }
        return;
    }
    BWindow::MessageReceived(message);
}

EmojiPicker::~EmojiPicker() {
    while (auto* item = fList->RemoveItem(int32(0))) delete item;
}
RelaysWindow::~RelaysWindow() {
    while (auto* item = fList->RemoveItem(int32(0))) delete item;
}
