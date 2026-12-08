#include "pedia/PediaScreen.h"

#include <ctype.h>
#include <string.h>

#include "audio/AudioControl.h"
#include "core/TextFormat.h"
#include "game/GameGlobals.h"
#include "input/Input.h"
#include "menu/PauseMenu.h"
#include "pedia/PediaText.h"
#include "render/HudDraw.h"
#ifdef PIRATES_LINUX
#include "platform/SdlHost.h"
#endif

// The index page's text: the letters at 100 percent (the selected one at PEDIA_SELECTED_LETTER_SIZE), the titles at
// PEDIA_TEXT_SIZE in the columns from PEDIA_INDEX_TOP down.
const int PEDIA_LETTER_SIZE = 100;
const int PEDIA_SELECTED_LETTER_SIZE = 140;
const int PEDIA_LETTERS_TOP = 60;
const int PEDIA_INDEX_TOP = 100;
// The letter of the page shown, and the shadow of a letter heading in the columns.
const unsigned int PEDIA_CURRENT_LETTER_COLOUR = 0xffff4040;
const unsigned int PEDIA_HEADING_SHADOW_COLOUR = 0xffc0c0c0;
// The bar under the selected title, and the full title of a shortened one, shown at the cursor.
const unsigned int PEDIA_HIGHLIGHT_COLOUR = 0xff1d5d90;
const unsigned int PEDIA_TOOLTIP_SHADOW_COLOUR = 0xff000000;
const unsigned int PEDIA_TOOLTIP_COLOUR = 0xffff0000;

// The classification functions take only EOF and unsigned char values.
static bool PediaIsAlpha(int c) {
    return c >= -128 && c < 256 && isalpha(c & 0xff) != 0;
}

static int PediaToUpper(int c) {
    if (c < -128 || c >= 256) {
        return 0;
    }
    return toupper(c & 0xff);
}

// The index page's input: a letter's region or key opens the index at that letter, a title's region its article; the
// arrows move the selection, Enter opens it.
void Pedia::HandleIndexInput(int input) {
#ifdef PIRATES_MODERN
    // The pad: the Xbox's X / Y step to the previous / next entry, as the right stick does (Home / Page Up).
    if (input == INPUT_KEY_GAMEPAD + GPAD_X) {
        input = INPUT_KEY_VIRTUAL + VK_HOME;
    } else if (input == INPUT_KEY_GAMEPAD + GPAD_Y) {
        input = INPUT_KEY_VIRTUAL + VK_PRIOR;
    }
#endif
    for (int i = 0; i < m_letterCount; i++) {
        if (input == INPUT_KEY_REGION + PEDIA_FIRST_LINK + i ||
            (PediaIsAlpha(input) && m_letters.m_chars[i] == PediaToUpper((char)input))) {
            String letter;
            letter.AssignChar(m_letters.m_chars[i]);
            if (_stricmp(letter.m_chars, m_currentTopic.m_chars) != 0) {
                m_currentTopic = letter;
                m_nextPage = PEDIA_PAGE_INDEX;
                m_bIndexShown = false;
                PlayMenuSound(MNS_Select);
                return;
            }
        }
    }
    for (int i = m_letterCount + PEDIA_FIRST_LINK; i < m_linkCount; i++) {
        if (input == INPUT_KEY_REGION + i) {
            if (m_links[i].text.Length() == 1) {
                String letter = m_links[i].text;
                if (_stricmp(letter.m_chars, m_currentTopic.m_chars) != 0) {
                    m_currentTopic = letter;
                    m_nextPage = PEDIA_PAGE_INDEX;
                    m_bIndexShown = false;
                    PlayMenuSound(MNS_Select);
                    return;
                }
            } else {
                m_currentTopic = m_links[i].text;
                m_nextPage = PEDIA_PAGE_ARTICLE;
                m_bIndexShown = false;
                PlayMenuSound(MNS_Select);
                return;
            }
        }
    }
    switch (input) {
    case MI_Enter:
    case INPUT_KEY_VIRTUAL + VK_CLEAR:
        if (m_selectedLink.value != -1) {
            if (m_selectedLink.text.Length() == 1) {
                if (_stricmp(m_selectedLink.text.m_chars, m_currentTopic.m_chars) != 0) {
                    m_bIndexShown = false;
                    m_currentTopic = m_selectedLink.text;
                    m_nextPage = PEDIA_PAGE_INDEX;
                    PlayMenuSound(MNS_Select);
                    return;
                }
            } else if (HasArticle(m_selectedLink.text)) {
                m_bIndexShown = false;
                m_currentTopic = m_selectedLink.text;
                m_nextPage = PEDIA_PAGE_ARTICLE;
                m_selectedLink.Clear();
                PlayMenuSound(MNS_Select);
                return;
            }
        }
        break;
    case INPUT_KEY_VIRTUAL + VK_PRIOR:
#ifdef PIRATES_LINUX
        if (SdlKeyState(VK_SHIFT)) {
#else
        if (GetAsyncKeyState(VK_SHIFT)) {
#endif
            HistoryForward();
        } else {
            ShowNext(PEDIA_PAGE_INDEX);
        }
        break;
    case INPUT_KEY_VIRTUAL + VK_HOME:
#ifdef PIRATES_LINUX
        if (SdlKeyState(VK_SHIFT)) {
#else
        if (GetAsyncKeyState(VK_SHIFT)) {
#endif
            HistoryBack();
        } else {
            ShowPrevious(PEDIA_PAGE_INDEX);
        }
        break;
    case INPUT_KEY_VIRTUAL + VK_LEFT:
        SelectLeftLink();
        PlayMenuSound(MNS_MouseOver);
        break;
    case INPUT_KEY_VIRTUAL + VK_UP:
        SelectUpperLink();
        PlayMenuSound(MNS_MouseOver);
        break;
    case INPUT_KEY_VIRTUAL + VK_RIGHT:
        SelectRightLink();
        PlayUiSound(UIS_MouseOver);
        break;
    case INPUT_KEY_VIRTUAL + VK_DOWN:
        SelectLowerLink();
        PlayMenuSound(MNS_MouseOver);
        break;
    case INPUT_KEY_REGION + PEDIA_REGION_BACK:
        HistoryBack();
        break;
    case INPUT_KEY_REGION + PEDIA_REGION_FORWARD:
        HistoryForward();
        break;
    case INPUT_KEY_REGION + PEDIA_REGION_INDEX:
        m_currentTopic.AssignChar(m_letters.m_chars[0]);
        m_nextPage = PEDIA_PAGE_INDEX;
        m_bIndexShown = false;
        PlayMenuSound(MNS_Select);
        break;
    case INPUT_KEY_REGION + PEDIA_REGION_LEFT:
        ShowPrevious(PEDIA_PAGE_INDEX);
        break;
    case INPUT_KEY_REGION + PEDIA_REGION_RIGHT:
        ShowNext(PEDIA_PAGE_INDEX);
        break;
    default:
        if (input == MI_PageChanged || input == MI_Escape) {
            m_bOpen = false;
            m_bIndexShown = false;
            PlayMenuSound(MNS_Back);
            return;
        }
        break;
    }
    ApplyHistoryMove(PEDIA_PAGE_INDEX);
    if (HasCursorMoved() && HitTestClickRegions(g_cursorX, g_cursorY) != m_selectedLink.value) {
        m_selectedLink.text.Clear();
        m_selectedLink.value = -1;
    }
}

// One frame of the index page: the title, the letters (the mouse over one selects it), the page's titles in columns
// (a title too wide for its column is shortened, and the whole of it is shown at the cursor while it is selected),
// the navigation buttons' label.
void Pedia::DrawIndex() {
    String letter;
    String fullTitle;
    int hovered = HitTestClickRegions(g_cursorX, g_cursorY);
    DrawPauseMenuBackdrop(g_pPauseMenu, true);
    fullTitle.Clear();
    g_textFormatter.SetText("Pirate-O-Pedia");
    g_hudTextSize = PEDIA_LETTER_SIZE;
    DrawHudText(g_fonts[MENU_FONT_TITLE], g_strBuffer, 320, 12, PEDIA_LETTER_SIZE, 0xffffffff, HUD_ALIGN_CENTRED, -1, 0);
    g_hudTextSize = PEDIA_LETTER_SIZE;
    float x = 320.0f - (float)MeasureTextScaled(g_fonts[MENU_FONT_HEADING], m_spacedLetters.m_chars) * 0.5f;
    int letterCount = m_letters.Length();
    g_hudTextSize = PEDIA_LETTER_SIZE;
    float letterHeight = GetHudTextHeight(g_fonts[MENU_FONT_HEADING], NULL);
    for (int i = 0; i < letterCount; i++) {
        letter = m_letters.Mid(i, 1);
        g_hudTextSize = PEDIA_LETTER_SIZE;
        float right = (float)MeasureTextScaled(g_fonts[MENU_FONT_HEADING], letter.m_chars) + x;
        if (hovered == m_links[PEDIA_FIRST_LINK + i].value && _stricmp(m_currentTopic.m_chars, letter.m_chars) != 0 &&
            HasCursorMoved() && hovered != m_selectedLink.value) {
            m_selectedLink.Set(letter, m_links[PEDIA_FIRST_LINK + i].value);
            PlayMenuSound(MNS_MouseOver);
        }
        if (m_selectedLink.value == m_links[PEDIA_FIRST_LINK + i].value &&
            _strnicmp(m_selectedLink.text.m_chars, m_currentTopic.m_chars, 1) != 0) {
            g_hudTextSize = PEDIA_SELECTED_LETTER_SIZE;
            DrawHudText(g_fonts[MENU_FONT_HEADING], letter.m_chars, (int)x - 4, PEDIA_LETTERS_TOP - 6, PEDIA_SELECTED_LETTER_SIZE,
                        0xffffffff, HUD_ALIGN_LEFT, -1, 0);
        } else {
            unsigned int colour =
                _stricmp(m_currentTopic.m_chars, letter.m_chars) == 0 ? PEDIA_CURRENT_LETTER_COLOUR : 0xffffffff;
            g_hudTextSize = PEDIA_LETTER_SIZE;
            DrawHudText(g_fonts[MENU_FONT_HEADING], letter.m_chars, (int)x, PEDIA_LETTERS_TOP, PEDIA_LETTER_SIZE, colour,
                        HUD_ALIGN_LEFT, -1, 0);
        }
        g_hudTextSize = PEDIA_LETTER_SIZE;
        x = (float)MeasureTextScaled(g_fonts[MENU_FONT_HEADING], " ") + right;
    }
    PediaTopic* topic = m_pageTopics->m_next;
    if (m_pageTopicCount == 0) {
        g_textFormatter.SetText("~ No Entries ~");
        DrawHudText(NULL, g_strBuffer, PEDIA_PAGE_LEFT, PEDIA_INDEX_TOP, g_hudTextSize, 0xffffffff,
                    HUD_ALIGN_CENTRED, -1, 0);
    }
    for (int column = 0; column < PEDIA_INDEX_COLUMNS; column++) {
        if (topic == NULL) {
            break;
        }
        int left = (g_interfaceWidth - 2 * PEDIA_PAGE_LEFT) / PEDIA_INDEX_COLUMNS * column + PEDIA_PAGE_LEFT;
        for (int row = 0; row < GetTopicsPerColumn(); row++) {
            if (topic == NULL) {
                break;
            }
            unsigned int colour = 0xffffffff;
            bool shortened = false;
            g_hudTextSize = PEDIA_TEXT_SIZE;
            int y = (int)GetHudTextHeight(NULL, NULL) * row + PEDIA_INDEX_TOP;
            int link = GetTopicsPerColumn() * column + m_letterCount + row + PEDIA_FIRST_LINK;
            String text = m_links[link].text;
            String title = text;
            int value = m_links[link].value;
            bool isLetter = text.Length() == 1;
            if (!isLetter) {
                shortened = ShortenToWidth(&text, (g_interfaceWidth - 2 * PEDIA_PAGE_LEFT) / PEDIA_INDEX_COLUMNS - 8,
                                           PEDIA_TEXT_SIZE);
            }
            g_hudTextSize = PEDIA_TEXT_SIZE;
            int width = (int)MeasureTextScaled(NULL, text.m_chars);
            if (hovered == value) {
                if ((m_currentTopic.Length() > 1 || _stricmp(m_currentTopic.m_chars, title.m_chars) != 0) &&
                    HasCursorMoved() && hovered != m_selectedLink.value) {
                    m_selectedLink.Set(title, hovered);
                    PlayMenuSound(MNS_MouseOver);
                }
            }
            if (m_selectedLink.value == value) {
                g_hudTextSize = PEDIA_TEXT_SIZE;
                int height = (int)GetHudTextHeight(NULL, text.m_chars);
                if (isLetter) {
                    width *= 4;
                }
                DrawHudImage("textHighlightBar.dds", 0, 0, 255, 64, left - 1, y - 1, width, height,
                             PEDIA_HIGHLIGHT_COLOUR, 0);
                colour = PEDIA_LINK_COLOUR;
                if (shortened) {
                    fullTitle = title;
                }
            }
            if (isLetter) {
                g_hudTextSize = PEDIA_TEXT_SIZE;
                DrawHudText(NULL, text.m_chars, left + 1, y + 1, PEDIA_TEXT_SIZE, PEDIA_HEADING_SHADOW_COLOUR,
                            HUD_ALIGN_LEFT, -1, 0);
                g_hudTextSize = PEDIA_TEXT_SIZE;
                DrawHudText(NULL, text.m_chars, left, y, PEDIA_TEXT_SIZE, colour, HUD_ALIGN_LEFT, -1, 0);
            } else {
                g_hudTextSize = PEDIA_TEXT_SIZE;
                DrawHudText(NULL, text.m_chars, left, y, PEDIA_TEXT_SIZE, colour, HUD_ALIGN_LEFT, -1, 0);
            }
            topic = topic->m_next;
        }
    }
    if (fullTitle.Length() != 0) {
        int cursorX = g_cursorX;
        int cursorY = g_cursorY;
        g_hudTextSize = PEDIA_TEXT_SIZE;
        int width = (int)MeasureTextScaled(NULL, fullTitle.m_chars);
        int halfWidth = (int)(width * 0.5f + 0.5f);
        if (cursorX - halfWidth < PEDIA_PAGE_LEFT) {
            cursorX = halfWidth + PEDIA_PAGE_LEFT;
        } else if (halfWidth + cursorX > PEDIA_PAGE_RIGHT) {
            cursorX = PEDIA_PAGE_RIGHT - halfWidth;
        }
        g_hudTextSize = PEDIA_TEXT_SIZE;
        DrawHudText(NULL, fullTitle.m_chars, cursorX + 1, cursorY - 19, PEDIA_TEXT_SIZE, PEDIA_TOOLTIP_SHADOW_COLOUR,
                    HUD_ALIGN_CENTRED, -1, 0);
        g_hudTextSize = PEDIA_TEXT_SIZE;
        DrawHudText(NULL, fullTitle.m_chars, cursorX, cursorY - 20, PEDIA_TEXT_SIZE, PEDIA_TOOLTIP_COLOUR,
                    HUD_ALIGN_CENTRED, -1, 0);
    }
    DrawNavigationLabel();
}

bool ShortenToWidth(String* text, int width, int size) {
    g_hudTextSize = size;
    int textWidth = (int)MeasureTextScaled(NULL, text->m_chars);
    String ellipsis;
    ellipsis = "\x85";
    g_hudTextSize = size;
    int ellipsisWidth = (int)MeasureTextScaled(NULL, ellipsis.m_chars);
    if (textWidth <= width) {
        return false;
    }
    for (textWidth += ellipsisWidth; textWidth > width;
         textWidth = (int)MeasureTextScaled(NULL, text->m_chars) + ellipsisWidth) {
        *text = text->Left(text->Length() - 1);
        g_hudTextSize = size;
    }
    *text += ellipsis;
    return true;
}

// The arrow keys on the index page move the selection between the links: along the letters, which wrap, or across
// the columns and down their rows, between a column's top or bottom and the letter over it. A move that lands on
// the page shown (its letter or its first title) moves on once more; with nothing selected the first link is.
void Pedia::SelectRightLink() {
    while (m_selectedLink.value != -1) {
        int link = FindLink(m_selectedLink.value);
        if (link < PEDIA_FIRST_LINK) {
            return;
        }
        int next;
        if (link < m_letterCount + PEDIA_FIRST_LINK) {
            next = link == m_letterCount + PEDIA_FIRST_LINK - 1 ? PEDIA_FIRST_LINK : link + 1;
        } else {
            int column = GetIndexColumn(link);
            int row = GetIndexRow(link);
            column = column == PEDIA_INDEX_COLUMNS - 1 ? 0 : column + 1;
            next = GetTopicsPerColumn() * column + m_letterCount + row + PEDIA_FIRST_LINK;
        }
        m_selectedLink.Set(m_links[next].text, m_links[next].value);
        if (_stricmp(m_selectedLink.text.m_chars, m_currentTopic.m_chars) != 0) {
            return;
        }
    }
    SelectFirstLink();
}

void Pedia::SelectLeftLink() {
    while (m_selectedLink.value != -1) {
        int link = FindLink(m_selectedLink.value);
        if (link < PEDIA_FIRST_LINK) {
            return;
        }
        int next;
        if (link < m_letterCount + PEDIA_FIRST_LINK) {
            next = link == PEDIA_FIRST_LINK ? m_letterCount + PEDIA_FIRST_LINK - 1 : link - 1;
        } else {
            int column = GetIndexColumn(link);
            int row = GetIndexRow(link);
            column = column == 0 ? PEDIA_INDEX_COLUMNS - 1 : column - 1;
            next = GetTopicsPerColumn() * column + m_letterCount + row + PEDIA_FIRST_LINK;
        }
        m_selectedLink.Set(m_links[next].text, m_links[next].value);
        if (_stricmp(m_selectedLink.text.m_chars, m_currentTopic.m_chars) != 0) {
            return;
        }
    }
    SelectFirstLink();
}

void Pedia::SelectUpperLink() {
    while (m_selectedLink.value != -1) {
        int link = FindLink(m_selectedLink.value);
        if (link < PEDIA_FIRST_LINK) {
            return;
        }
        if (link < m_letterCount + PEDIA_FIRST_LINK) {
            int next = (GetLetterColumn(link) + 1) * GetTopicsPerColumn() + m_letterCount + PEDIA_FIRST_LINK - 1;
            m_selectedLink.Set(m_links[next].text, m_links[next].value);
        } else {
            int column = GetIndexColumn(link);
            int row = GetIndexRow(link);
            if (row == 0) {
                int letter = GetColumnLetter(column);
                m_selectedLink.Set(m_links[letter].text, m_links[letter].value);
                if (_stricmp(m_selectedLink.text.m_chars, m_currentTopic.m_chars) == 0) {
                    if (letter == m_letterCount + PEDIA_FIRST_LINK - 1) {
                        SelectLeftLink();
                    } else {
                        SelectRightLink();
                    }
                }
            } else {
                int next = GetTopicsPerColumn() * column + m_letterCount + row + PEDIA_FIRST_LINK - 1;
                m_selectedLink.Set(m_links[next].text, m_links[next].value);
            }
        }
        if (_stricmp(m_selectedLink.text.m_chars, m_currentTopic.m_chars) != 0) {
            return;
        }
    }
    SelectFirstLink();
}

void Pedia::SelectLowerLink() {
    while (m_selectedLink.value != -1) {
        int link = FindLink(m_selectedLink.value);
        if (link < PEDIA_FIRST_LINK) {
            return;
        }
        if (link < m_letterCount + PEDIA_FIRST_LINK) {
            int next = GetLetterColumn(link) * GetTopicsPerColumn() + m_letterCount + PEDIA_FIRST_LINK;
            m_selectedLink.Set(m_links[next].text, m_links[next].value);
        } else {
            int column = GetIndexColumn(link);
            int row = GetIndexRow(link);
            if (row == GetTopicsPerColumn() - 1) {
                int letter = GetColumnLetter(column);
                m_selectedLink.Set(m_links[letter].text, m_links[letter].value);
                if (_stricmp(m_selectedLink.text.m_chars, m_currentTopic.m_chars) == 0) {
                    if (letter == m_letterCount + PEDIA_FIRST_LINK - 1) {
                        SelectLeftLink();
                    } else {
                        SelectRightLink();
                    }
                }
            } else {
                int next = GetTopicsPerColumn() * column + m_letterCount + row + PEDIA_FIRST_LINK + 1;
                m_selectedLink.Set(m_links[next].text, m_links[next].value);
            }
        }
        if (_stricmp(m_selectedLink.text.m_chars, m_currentTopic.m_chars) != 0) {
            return;
        }
    }
    SelectFirstLink();
}

// The first letter, or the second when the page shown is the first letter's.
void Pedia::SelectFirstLink() {
    String letter;
    letter.AssignChar(m_letters.m_chars[0]);
    if (_stricmp(m_currentTopic.m_chars, letter.m_chars) == 0) {
        m_selectedLink.Set(m_links[PEDIA_FIRST_LINK + 1].text, m_links[PEDIA_FIRST_LINK + 1].value);
    } else {
        m_selectedLink.Set(m_links[PEDIA_FIRST_LINK].text, m_links[PEDIA_FIRST_LINK].value);
    }
    PlayMenuSound(MNS_MouseOver);
}

// A title link's row in its column.
__declspec(noinline) int Pedia::GetIndexRow(int link) {
    return link - GetIndexColumn(link) * GetTopicsPerColumn() - m_letterCount - PEDIA_FIRST_LINK;
}

// A title link's column (0 for a link past the last).
__declspec(noinline) int Pedia::GetIndexColumn(int link) {
    int index = link - m_letterCount - PEDIA_FIRST_LINK;
    int perColumn = GetTopicsPerColumn();
    for (int column = 0; column < PEDIA_INDEX_COLUMNS; column++) {
        if (index >= column * perColumn && index < (column + 1) * perColumn) {
            return column;
        }
    }
    return 0;
}

// The column under a letter link, by the letter's place in the alphabet.
__declspec(noinline) int Pedia::GetLetterColumn(int link) {
    if (link >= PEDIA_FIRST_LINK && link < m_letterCount + PEDIA_FIRST_LINK) {
        return (int)((float)(link - PEDIA_FIRST_LINK) / m_letterCount * PEDIA_INDEX_COLUMNS + 0.5f);
    }
    return 0;
}

// The letter link over a column.
__declspec(noinline) int Pedia::GetColumnLetter(int column) {
    if (column >= 0 && column < PEDIA_INDEX_COLUMNS) {
        return (int)((float)column / PEDIA_INDEX_COLUMNS * m_letterCount + 0.5f) + PEDIA_FIRST_LINK;
    }
    return PEDIA_FIRST_LINK;
}

// The selection again from the page's link with its region id, once the index page is laid out.
void Pedia::RefreshSelectedLink() {
    if (m_selectedLink.value != -1) {
        int link = FindLink(m_selectedLink.value);
#ifdef PIRATES_BUGFIX
        // The new page may have fewer links; the original then copied the selection from before m_links.
        if (link == -1) {
            m_selectedLink.Clear();
            return;
        }
#endif
        m_selectedLink.Set(m_links[link].text, m_links[link].value);
    }
}

void PediaPicture::Reset() {
    left = 0;
    top = 0;
    width = 0;
    height = 0;
    scale = 1.0f;
    offset[0] = 0;
    offset[1] = 0;
    offset[2] = 0;
    angles[0] = 0;
    angles[1] = 0;
    angles[2] = 0;
    animation = -1;
    startTime = 0;
    rootPosition = NiPoint3(0.0f, 0.0f, 0.0f);
    object = NULL;
    rotation = NiMatrix3(NiPoint3(0.0f, 0.0f, 0.0f), NiPoint3(0.0f, 0.0f, 0.0f), NiPoint3(0.0f, 0.0f, 0.0f));
}
