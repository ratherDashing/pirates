#include "ui/FxInputWidgets.h"

#include <string.h>

#include <NiStream.h>

#include "game/GameGlobals.h"

#include "render/FAnimation.h"
#include "ui/FxText.h"
#include "ui/FxWidgets.h"
#ifdef PIRATES_LINUX
#include "platform/SdlHost.h"
#endif

// winuser.h's, missing from the original's SDK.
#ifndef VK_OEM_NEC_EQUAL
#define VK_OEM_NEC_EQUAL 0x92  // '=' on a NEC PC-9800 numeric keypad
#endif
#ifndef MAPVK_VK_TO_CHAR
#define MAPVK_VK_TO_CHAR 2
#endif

// The edit box's file version: from 1.01 it has the text and cursor offsets.
const float EDIT_BOX_VERSION = 1.01f;
// The text is placed this far right of m_textOffset and this much nearer (z) than it.
const float EDIT_BOX_TEXT_INSET = 4.0f;
const float EDIT_BOX_TEXT_LIFT = 0.1f;
// Between the text's end and the cursor (before m_cursorOffset).
const float EDIT_BOX_CURSOR_GAP = 2.0f;

NiImplementRTTI(FxListBox, FxWidget);
NiImplementRTTI(FxEditBox, FxWidget);
NiImplementRTTI(FxRadioButton, FxWidget);

FxListBox::FxListBox() : FxWidget((const char*)-1, NULL, 0.0f, 0.0f, 0.0f, 1.0f, NULL) {
}

FxListBox::~FxListBox() {
    RemoveAll();
}

int FxListBox::AddItem(const char* text, int id, const NiColorA* color) {
    FxText* item = new FxText(text, NULL, m_pFont->m_path, FTF_LEFT, 0.0f, 0.0f, 0.0f, 1.0f, true, this);
    NiPoint3 position = GetNextLinePosition();
    item->SetPosition(position);
    item->SetColor(color != NULL ? *color : m_textColor);
    item->m_passThrough = true;
    if (id >= 0) {
        item->m_id = id;
    }
    if (!IsLineVisible(position)) {
        item->SetAppCulled(true);
    }
    int index = (int)m_items.AddFirstEmpty(item);
    UpdateScrollbar();
    return index;
}

void FxListBox::RemoveAll() {
    for (unsigned int i = 0; i < m_items.GetSize(); i++) {
        FxText* item = m_items.GetAt(i);
        if (item != NULL) {
            item->Detach();
        }
    }
    m_firstShown = 0;
    m_items.RemoveAll();
    m_selected = NULL;
    if (m_scrollbar != NULL) {
        m_scrollbar->SetStepCount(0);
        m_scrollbar->SetAppCulled(true);
    }
}

void FxListBox::Select(int index) {
    FxText* item = m_items.GetAt(index);
    if (m_selected != NULL) {
        m_selected->SetColor(m_textColor);
    }
    m_selected = item;
    m_selected->SetColor(m_selectedColor);
}

void FxListBox::ScrollUp(int lines) {
    if (IsScrollable()) {
        if (m_firstShown - lines < 0) {
            lines = m_firstShown;
            m_firstShown = 0;
        } else {
            m_firstShown -= lines;
        }
        Layout();
        FxScrollbar* scrollbar = m_scrollbar;
        if (scrollbar != NULL && !scrollbar->m_thumb->m_pressed) {
            scrollbar->SetStep(scrollbar->GetStep() - lines);
        }
    }
}

void FxListBox::ScrollDown(int lines) {
    int lastFirst = m_items.GetEffectiveSize() - GetVisibleLineCount();
    if (IsScrollable()) {
        if (m_firstShown + lines > lastFirst) {
            lines = lastFirst - m_firstShown;
            m_firstShown = lastFirst;
        } else {
            m_firstShown += lines;
        }
        Layout();
        FxScrollbar* scrollbar = m_scrollbar;
        if (scrollbar != NULL && !scrollbar->m_thumb->m_pressed) {
            scrollbar->SetStep(scrollbar->GetStep() + lines);
        }
    }
}

// The mouse's window pixels are compared with the list's interface units as they are: right only in a 1024 x 768
// window.
bool FxListBox::OnMouse(unsigned int x, unsigned int y, unsigned int flags) {
    if (flags & (FXM_LeftDown | FXM_LeftDoubleClick)) {
        NiPoint3 screen = GetScreenPosition();
        NiPoint3 point((float)x - (m_rect.m_left + (screen.x + FX_INTERFACE_WIDTH * 0.5f)),
                       (float)y - (m_rect.m_top + (screen.y + FX_INTERFACE_HEIGHT * 0.5f)), -screen.z);
        if (point.x >= 0.0f && point.y >= 0.0f && IsLineVisible(point)) {
            int line = (int)(point.y / m_pFont->m_lineHeight) + m_firstShown;
            int count = (int)m_items.GetEffectiveSize();
            int shownEnd = GetVisibleLineCount() + m_firstShown;
            if (line < (count < shownEnd ? count : shownEnd)) {
                Select(line);
            }
            if (flags & FXM_LeftDoubleClick) {
                FxWidget::OnEvent(this, FXE_DoubleClick, line, 0);
                return true;
            }
            FxWidget::OnEvent(this, FXE_Click, line, 0);
            FxWidget::OnEvent(this, FXE_Select, line, 0);
        }
    } else if (flags & FXM_Wheel) {
        if (IsScrollable()) {
            ScrollUp(1);
        } else {
            FxWidget::OnEvent(this, FXE_WheelUp, 0, 0);
        }
    } else if (flags & FXM_XDown) {
        if (IsScrollable()) {
            ScrollDown(1);
        } else {
            FxWidget::OnEvent(this, FXE_WheelDown, 0, 0);
        }
    }
    return true;
}

bool FxListBox::IsLineVisible(NiPoint3 position) const {
    return position.y + m_pFont->m_lineHeight
           <= m_marginY + m_rect.m_top + (NiAbs(m_rect.m_top - m_rect.m_bottom) - m_marginY);
}

NiPoint3 FxListBox::GetNextLinePosition() const {
    return NiPoint3(m_marginX + m_rect.m_left,
                    (m_items.GetEffectiveSize() - m_firstShown) * m_pFont->m_lineHeight + m_marginY + m_rect.m_top,
                    -0.1f);
}

void FxListBox::Layout() {
    float top = m_marginY + m_rect.m_top;
    float left = m_marginX + m_rect.m_left;
    int line = 0;
    for (int i = 0; i < (int)m_items.GetSize(); i++) {
        FxText* item = m_items.GetAt(i);
        if (item == NULL) {
            continue;
        }
        if (i < m_firstShown) {
            item->SetAppCulled(true);
            continue;
        }
        item->SetAppCulled(false);
        NiPoint3 position(left, line * m_pFont->m_lineHeight + top, -0.1f);
        if (!IsLineVisible(position)) {
            item->SetAppCulled(true);
        } else {
            item->SetAppCulled(false);
            item->SetPosition(position);
        }
        line++;
    }
}

int FxListBox::GetItemText(int index, char* buffer) const {
    FxText* item = m_items.GetAt(index);
    if (buffer != NULL) {
        strcpy(buffer, item->m_text.m_chars);
        return 0;
    }
    return (int)strlen(item->m_text.m_chars);
}

bool FxListBox::OnKey(int key, bool shift) {
    if (key == VK_DOWN) {
        ScrollDown(1);
        return true;
    }
    if (key == VK_UP) {
        ScrollUp(1);
        return true;
    }
    if (key == VK_NEXT) {
        ScrollDown(GetVisibleLineCount());
        return true;
    }
    if (key == VK_PRIOR) {
        ScrollUp(GetVisibleLineCount());
        return true;
    }
    if (key == VK_END) {
        ScrollDown(m_items.GetEffectiveSize());
        return true;
    }
    if (key == VK_HOME) {
        ScrollUp(m_items.GetEffectiveSize());
        return true;
    }
    return false;
}

bool FxListBox::OnEvent(FxWidget* widget, int event, int arg1, int arg2) {
    bool forward = true;
    if (m_pListener != NULL) {
        forward = m_pListener->OnEvent(widget, event, arg1, arg2);
    }
    if (widget == m_scrollbar) {
        // arg1 is the key that stepped the scrollbar, if a key did.
        int lines = 1;
        switch (arg1) {
            case VK_PRIOR:
            case VK_NEXT:
                lines = GetVisibleLineCount();
                break;
            case VK_END:
            case VK_HOME:
                lines = m_items.GetEffectiveSize();
                break;
        }
        if (event == FXE_WheelUp) {
            ScrollUp(lines);
        } else if (event == FXE_WheelDown) {
            ScrollDown(lines);
        }
    } else if (forward) {
        forward = FxWidget::OnEvent(widget, event, arg1, arg2);
    }
    return forward;
}

void FxListBox::AttachWidget(FxWidget* child) {
    FxWidget::AttachWidget(child);
    if (child != NULL && NiIsExactKindOf(FxScrollbar, child)) {
        m_scrollbar = (FxScrollbar*)child;
        UpdateScrollbar();
        if (IsScrollable()) {
            m_scrollbar->SetStepCount(m_items.GetEffectiveSize() - GetVisibleLineCount());
        } else {
            m_scrollbar->SetAppCulled(true);
            m_scrollbar->SetStepCount(0);
        }
        m_scrollbar->SetStep(0);
    }
}

void FxListBox::LoadBinary(NiStream& stream) {
    FxWidget::LoadBinary(stream);
    float version;
    stream.Istr().Read(&version, sizeof(version));
    unsigned int length;
    stream.Istr().Read(&length, sizeof(length));
    char fontName[512];
    stream.Istr().Read(fontName, length);
    fontName[length] = '\0';
    FFont* font;
    for (font = g_pFontList; font != NULL; font = font->m_pNext) {
        if (font->IsNamed(fontName)) {
            break;
        }
    }
    m_pFont = font;
    stream.Istr().Read(&m_rect, sizeof(m_rect));
    stream.Istr().Read(&m_textColor, sizeof(m_textColor));
    stream.Istr().Read(&m_selectedColor, sizeof(m_selectedColor));
    stream.Istr().Read(&m_marginX, sizeof(m_marginX));
    stream.Istr().Read(&m_marginY, sizeof(m_marginY));
    stream.ReadLinkID();
    stream.ReadLinkID();
    stream.Istr().Read(&m_loadedItemCount, sizeof(m_loadedItemCount));
    for (unsigned int i = 0; i < m_loadedItemCount; i++) {
        stream.ReadLinkID();
    }
}

void FxListBox::SaveBinary(NiStream& stream) {
    FxWidget::SaveBinary(stream);
    float version = 1.0f;
    stream.Ostr().Write(&version, sizeof(version));
    unsigned int length = strlen(m_pFont->m_path);
    stream.Ostr().Write(&length, sizeof(length));
    stream.Ostr().Write(m_pFont->m_path, strlen(m_pFont->m_path));
    stream.Ostr().Write(&m_rect, sizeof(m_rect));
    stream.Ostr().Write(&m_textColor, sizeof(m_textColor));
    stream.Ostr().Write(&m_selectedColor, sizeof(m_selectedColor));
    stream.Ostr().Write(&m_marginX, sizeof(m_marginX));
    stream.Ostr().Write(&m_marginY, sizeof(m_marginY));
    stream.SaveLinkID(m_scrollbar);
    stream.SaveLinkID(m_selected);
    unsigned int count = m_items.GetEffectiveSize();
    stream.Ostr().Write(&count, sizeof(count));
    for (unsigned int i = 0; i < m_items.GetEffectiveSize(); i++) {
        stream.SaveLinkID(m_items.GetAt(i));
    }
}

void FxListBox::LinkObject(NiStream& stream) {
    NiNode::LinkObject(stream);
    m_scrollbar = (FxScrollbar*)stream.GetObjectFromLinkID();
    m_selected = (FxText*)stream.GetObjectFromLinkID();
    for (unsigned int i = 0; i < m_loadedItemCount; i++) {
        m_items.Add((FxText*)stream.GetObjectFromLinkID());
    }
}

void FxListBox::PostLinkObject(NiStream& stream) {
    m_firstShown = 0;
    for (unsigned int i = 0; i < m_items.GetEffectiveSize(); i++) {
        if (m_items.GetAt(i) == m_selected) {
            m_items.GetAt(i)->SetColor(m_selectedColor);
        } else {
            m_items.GetAt(i)->SetColor(m_textColor);
        }
    }
}

FxEditBox::FxEditBox(): FxWidget((const char*)-1, NULL, 0.0f, 0.0f, 0.0f, 1.0f, NULL) {
}

FxEditBox::~FxEditBox() {
}

void FxEditBox::InsertChar(char c) {
    if (m_pText == NULL) {
        char text[2] = {c, '\0'};
        SetText(text);
        return;
    }
    if (GetTextLength() == m_cursor) {
        AppendChar(c);
        return;
    }
    String text(m_text);
    text.Insert(m_cursor, c);
    SetText(text.m_chars);
    SetCursor(m_cursor + 1);
}

void FxEditBox::AppendChar(char c) {
    char text[2] = {c, '\0'};
    if (m_pText == NULL) {
        SetText(text);
        return;
    }
    m_pText->AppendChar(m_passwordChar != '\0' ? m_passwordChar : c, NiColorA::WHITE);
    SetCursor(m_cursor + 1);
    m_text.Append(text, 1);
}

void FxEditBox::Backspace() {
    if (m_pText == NULL) {
        return;
    }
    int length = (int)strlen(m_text.m_chars);
    if (m_cursor > 0) {
        if (length < 2) {
            Clear();
        } else {
            String text(m_text.m_chars);
            text.Delete(m_cursor - 1, 1);
            SetText(text.m_chars);
            SetCursor(m_cursor - 1);
        }
    }
}

void FxEditBox::DeleteChar() {
    if (m_pText == NULL) {
        return;
    }
    int length = GetTextLength();
    if (GetTextLength() != m_cursor) {
        if (length < 2) {
            Clear();
        } else {
            String text(m_text);
            text.Delete(m_cursor, 1);
            SetText(text.m_chars);
            SetCursor(m_cursor);
        }
    }
}

void FxEditBox::SetText(const char* text) {
    char password[2] = {m_passwordChar, '\0'};
    String shown;
    if (strcmp(text, "") == 0) {
        Clear();
    } else {
        m_text = String(text);
        if (m_passwordChar != '\0') {
            for (int count = m_text.Length(); count > 0; count--) {
                shown.Append(password, 1);
            }
        } else {
            shown = m_text;
        }
        if (m_pText != NULL) {
            m_pText->SetText(shown.m_chars);
        } else {
            m_pText = new FxText(shown.m_chars, NULL, m_pFont->m_path, FTF_LEFT, 0.0f, 0.0f, 0.0f, 1.0f, true, this);
            m_pText->SetPosition(NiPoint3(m_textOffset.x + EDIT_BOX_TEXT_INSET, m_textOffset.y,
                                          m_textOffset.z - EDIT_BOX_TEXT_LIFT));
            m_pText->m_passThrough = true;
            SetCursor(GetTextLength());
        }
    }
}

void FxEditBox::Clear() {
    if (m_pText != NULL) {
        m_pText->Detach();
        m_pText = NULL;
        SetCursor(0);
    }
    m_text.Clear();
}

// Without a cursor widget m_cursor is never moved from 0.
void FxEditBox::SetCursor(int position) {
    if (position > GetTextLength()) {
        position = GetTextLength();
    } else if (position < 0) {
        position = 0;
    }
    if (m_pCursor == NULL) {
        return;
    }
    if (m_pText != NULL && position != 0) {
        m_pCursor->SetTranslate(NiPoint3(m_pText->GetTextWidth(position) + m_textOffset.x + EDIT_BOX_CURSOR_GAP
                                             + m_cursorOffset.x,
                                         m_cursorOffset.y, m_cursorOffset.z));
        m_cursor = position;
    } else {
        m_pCursor->SetTranslate(NiPoint3(m_textOffset.x + EDIT_BOX_CURSOR_GAP + m_cursorOffset.x, m_cursorOffset.y,
                                         m_cursorOffset.z));
        m_cursor = 0;
    }
}

char FxEditBox::ShiftPunctuation(char c) {
    switch (c) {
        case '-':
            return '_';
        case '=':
            return '+';
        case '[':
            return '{';
        case ']':
            return '}';
        case '\\':
            return '|';
        case ';':
            return ':';
        case '\'':
            return '"';
        case ',':
            return '<';
        case '.':
            return '>';
        case '/':
            return '?';
        case ' ':
            return ' ';
    }
    return '\0';
}

char FxEditBox::ShiftDigit(char c) {
    switch (c) {
        case '1':
            return '!';
        case '2':
            return '@';
        case '3':
            return '#';
        case '4':
            return '$';
        case '5':
            return '%';
        case '6':
            return '^';
        case '7':
            return '&';
        case '8':
            return '*';
        case '9':
            return '(';
        case '0':
            return ')';
    }
    return '\0';
}

bool FxEditBox::IsPrintable(char c) const {
    if (c == ' ' || c == '\n') {
        return true;
    }
    return m_pFont->GetGlyph(c) != NULL;
}

void FxEditBox::SetFocus(bool focus) {
    if (focus) {
        if (m_pCursor != NULL) {
            m_pCursor->SetAppCulled(false);
        }
        SetCursor(m_cursor);
    } else if (m_pCursor != NULL) {
        m_pCursor->SetAppCulled(true);
    }
}

char FxEditBox::KeyToChar(int key, bool shift) {
    char c;
    if (key == VK_OEM_NEC_EQUAL) {
        c = '=';
    } else {
#ifdef PIRATES_LINUX
        c = (char)SdlMapVirtualKey(key, MAPVK_VK_TO_CHAR);
#else
        c = (char)MapVirtualKeyA(key, MAPVK_VK_TO_CHAR);
#endif
    }
    if (IsAlnumChar(c)) {
        if (IsDigitChar(c)) {
            return shift ? ShiftDigit(c) : c;
        }
        // MapVirtualKey gives the letters in upper case.
        if (shift) {
            return c;
        }
        return (char)ToLowerChar(c);
    }
    return shift ? ShiftPunctuation(c) : c;
}

bool FxEditBox::OnKey(int key, bool shift) {
    if (key == VK_BACK) {
        Backspace();
        return true;
    }
    if (key == VK_END) {
        SetCursor(GetTextLength());
        return true;
    }
    if (key == VK_HOME) {
        SetCursor(0);
        return true;
    }
    if (key == VK_DELETE) {
        DeleteChar();
        return true;
    }
    if (key == VK_LEFT) {
        SetCursor(m_cursor - 1);
        return true;
    }
    if (key == VK_RIGHT) {
        SetCursor(m_cursor + 1);
        return true;
    }
    char c = KeyToChar(key, shift);
    if (IsPrintable(c)) {
        InsertChar(c);
        return true;
    }
    return FxWidget::OnKey(key, shift);
}

void FxEditBox::LoadBinary(NiStream& stream) {
    FxWidget::LoadBinary(stream);
    float version;
    stream.Istr().Read(&version, sizeof(version));
    stream.Istr().Read(&m_rect, sizeof(m_rect));
    unsigned int length = 0;
    stream.Istr().Read(&length, sizeof(length));
    char fontName[512];
    stream.Istr().Read(fontName, length);
    fontName[length] = '\0';
    FFont* font;
    for (font = g_pFontList; font != NULL; font = font->m_pNext) {
        if (font->IsNamed(fontName)) {
            break;
        }
    }
    m_pFont = font;
    if (version >= EDIT_BOX_VERSION) {
        stream.Istr().Read(&m_textOffset, sizeof(m_textOffset));
        stream.Istr().Read(&m_cursorOffset, sizeof(m_cursorOffset));
    }
    stream.ReadLinkID();
    stream.ReadLinkID();
}

void FxEditBox::SaveBinary(NiStream& stream) {
    FxWidget::SaveBinary(stream);
    float version = EDIT_BOX_VERSION;
    stream.Ostr().Write(&version, sizeof(version));
    stream.Ostr().Write(&m_rect, sizeof(m_rect));
    unsigned int length = strlen(m_pFont->m_path);
    stream.Ostr().Write(&length, sizeof(length));
    stream.Ostr().Write(m_pFont->m_path, strlen(m_pFont->m_path));
    stream.Ostr().Write(&m_textOffset, sizeof(m_textOffset));
    stream.Ostr().Write(&m_cursorOffset, sizeof(m_cursorOffset));
    stream.SaveLinkID(m_pText);
    stream.SaveLinkID(m_pCursor);
}

void FxEditBox::LinkObject(NiStream& stream) {
    NiNode::LinkObject(stream);
    m_pText = (FxText*)stream.GetObjectFromLinkID();
    m_pCursor = (FxWidget*)stream.GetObjectFromLinkID();
    SetCursor(GetTextLength());
}

FxRadioButton::FxRadioButton() {
}

void FxRadioButton::SetChecked(int checked) {
    if (checked == 0) {
        // A radio button is cleared only by checking another of its group.
        if (m_checked != 0) {
            return;
        }
    } else if (checked == 1) {
        for (NiTListIterator pos = m_group.GetHeadPos(); pos != NULL;) {
            FxRadioButton* other = m_group.GetNext(pos);
            other->FxCheckBox::SetChecked(0);
        }
    }
    FxCheckBox::SetChecked(checked);
}

void FxRadioButton::LoadBinary(NiStream& stream) {
    FxCheckBox::LoadBinary(stream);
    float version;
    stream.Istr().Read(&version, sizeof(version));
    stream.Istr().Read(&m_loadedGroupCount, sizeof(m_loadedGroupCount));
    for (unsigned int i = 0; i < m_loadedGroupCount; i++) {
        stream.ReadLinkID();
    }
}

void FxRadioButton::SaveBinary(NiStream& stream) {
    FxCheckBox::SaveBinary(stream);
    float version = 1.0f;
    stream.Ostr().Write(&version, sizeof(version));
    unsigned int count = m_group.GetSize();
    stream.Ostr().Write(&count, sizeof(count));
    for (NiTListIterator pos = m_group.GetHeadPos(); pos != NULL;) {
        stream.SaveLinkID(m_group.GetNext(pos));
    }
}

void FxRadioButton::LinkObject(NiStream& stream) {
    NiNode::LinkObject(stream);
    for (unsigned int i = 0; i < m_loadedGroupCount; i++) {
        m_group.AddTail((FxRadioButton*)stream.GetObjectFromLinkID());
    }
}

// The listener sees each event twice: here and again in FxWidget::OnEvent (as FxCheckBox's).
bool FxRadioButton::OnEvent(FxWidget* widget, int event, int arg1, int arg2) {
    bool forward = true;
    if (m_pListener != NULL) {
        forward = m_pListener->OnEvent(widget, event, arg1, arg2);
    }
    if (widget == this && event == FXE_Click) {
        SetChecked(m_checked == 0);
    }
    if (forward) {
        return FxWidget::OnEvent(widget, event, arg1, arg2);
    }
    return forward;
}
