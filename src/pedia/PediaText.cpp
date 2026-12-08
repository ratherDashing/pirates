#include "pedia/PediaText.h"

#include <ctype.h>
#include <string.h>

#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/ShipSpawn.h"
#include "input/Input.h"
#include "menu/PauseMenu.h"
#include "pedia/PediaPages.h"
#include "pedia/PediaScreen.h"
#include "render/FrameRender.h"
#include "render/HudDraw.h"
#include "render/SceneLighting.h"
#include "ui/FxWidgets.h"
#ifdef PIRATES_LINUX
#include "platform/SdlHost.h"
#endif
#ifdef PIRATES_MODERN
#include "platform/Gamepad.h"
#include "ui/PadLegend.h"
#endif

const int PEDIA_ARTICLE_SCREEN_ID =
    SCREEN_DRAW_ACTORS | SCREEN_DRAW_INTERFACE | SCREEN_DRAW_BACKDROP | SCREEN_DRAW_WIDGETS;
// Where the article's lines start.
const int PEDIA_TEXT_LEFT = 42;
const int PEDIA_TEXT_TOP = 96;

// Opens the article, runs it until it is closed, and closes it.
void Pedia::RunArticle(String title) {
    bool closed = false;
    OpenArticle(title);
#ifdef PIRATES_MODERN
    // The pad's legend (ui/PadLegend.h, D37): B goes back to the index (HandleArticleInput).
    PadLegendScope legend(g_pPauseMenu->m_open
                              ? "<A> Open   <X> <Y> Entries   <B> Index"
                              : "<A> Open   <X> <Y> Entries   <B> Index");
#endif
    while (m_bArticleShown) {
        DrawArticle();
#ifdef PIRATES_MODERN
        UpdatePediaNavigationForPad();
        // The pad: a link is selected from the start while the article has one, so A opens what is shown.
        if (m_selectedLink.value == -1 && m_linkCount > 0 && IsLastInputGamepad()) {
            m_selectedLink.Set(m_links[0].text, m_links[0].value);
        }
#endif
        m_lastCursorX = g_cursorX;
        m_lastCursorY = g_cursorY;
        int input;
        if (g_pPauseMenu->m_open) {
            input = GetPauseMenuInput(g_pPauseMenu, false);
        } else {
            RenderFrame(false, 0.0f, NULL);
            input = GetInput("Menu");
        }
        HandleArticleInput(input);
        if (g_pPauseMenu == NULL) {
            Sleep(10);
        }
        if (g_bQuitting) {
            CloseArticle();
            closed = true;
            m_bArticleShown = false;
        }
    }
    if (!closed) {
        CloseArticle();
    }
}

bool Pedia::HasArticle(String title) {
    String text;
    text = ReadArticle(title);
    if (text.Length() == 0) {
        return false;
    }
    return true;
}

void Pedia::OpenArticle(String title) {
    m_articleTitle = FindArticleTitle(title);
    m_bArticleShown = true;
    m_linkCount = 0;
    m_selectedLink.text.Clear();
    m_selectedLink.value = -1;
    g_hudTextSize = PEDIA_TEXT_SIZE;
    m_lineHeight = GetHudTextHeight(NULL, NULL);
    g_pPauseMenu->m_hoveredButton = -1;
    SetUpPictureCamera();
    g_clickRegionCount = 0;
    LayOutText(ReadArticle(m_articleTitle));
    AddScrollbar();
    PushScreenState(PEDIA_ARTICLE_SCREEN_ID);
    m_spArticleOverlay = new SceneModel("PediaAlpha2.dds", 0, g_spInterfaceRoot, 0, 0, g_interfaceWidth,
                                        g_interfaceHeight, 0xffffffff, 0, 0, DESIGN_WIDTH, DESIGN_HEIGHT);
    PushHistory(m_articleTitle, PEDIA_HISTORY_ARTICLE);
    AddNavigationButtons();
}

void Pedia::CloseArticle() {
    m_bArticleShown = false;
    PopScreenState();
    RemoveScrollbar();
    RemoveNavigationButtons();
    m_lines.RemoveAll();
    m_spPictureModel = NULL;
    PopCamera();
    SetCameraNearFar(g_spCamera, g_pediaSavedCameraNear, g_pediaSavedCameraFar);
    m_spCamera = NULL;
    m_spArticleOverlay = NULL;
    m_linkCount = 0;
    g_clickRegionCount = 0;
    m_selectedLink.text.Clear();
    m_selectedLink.value = -1;
}

// One frame of the article page: the lines shown (their tags drawn by DrawTaggedText, which also makes the links'
// click regions), the picture, the overlay, the title and the navigation buttons' label.
void Pedia::DrawArticle() {
    String segment;
    String line;
    int pictureOffset = (int)-m_lineHeight;
    if (m_spScrollbar != NULL) {
        PlacePicture();
        // The scrollbar moves in half lines.
        if (m_spScrollbar->GetStep() % 2 == 1) {
            pictureOffset += (int)(m_lineHeight * -0.5f);
        }
    }
    int y = pictureOffset + PEDIA_TEXT_TOP;
    int first = GetScrollLine();
    for (int region = PEDIA_FIRST_LINK; region < m_linkCount + PEDIA_FIRST_LINK; region++) {
        RemoveClickRegion(region);
    }
    m_linkCount = 0;
    if (g_pPauseMenu->m_open) {
        DrawPauseMenuBackdrop(g_pPauseMenu, false);
    }
    bool tagsClosed = true;
    for (int i = first; i < first + GetLinesPerPage(); i++) {
#ifdef PIRATES_BUGFIX
        // m_lines holds m_lineCount lines; the original read one past them.
        if (i >= m_lineCount) {
            break;
        }
#else
        if (i > m_lineCount) {
            break;
        }
#endif
        segment.Clear();
        line = m_lines.GetAt(i);
        int x = PEDIA_TEXT_LEFT;
        if (line.Length() != 0) {
            int pos = 0;
            // A line that starts inside open tags goes to DrawTaggedText from its start.
            int tag = tagsClosed ? line.Find('<') : 0;
            while (tag != -1) {
                segment = line.Mid(pos, tag - pos);
                if (segment.Length() != 0) {
                    g_hudTextSize = PEDIA_TEXT_SIZE;
                    DrawHudText(NULL, segment.m_chars, x, y, PEDIA_TEXT_SIZE, 0xffffffff, HUD_ALIGN_LEFT, -1, 0);
                    g_hudTextSize = PEDIA_TEXT_SIZE;
                    x += (int)MeasureTextScaled(NULL, segment.m_chars);
                    segment.Clear();
                }
                pos = tag;
                tagsClosed = DrawTaggedText(line, &pos, &tag, &x, &y);
                tag = line.Find('<', pos);
            }
            segment = line.Mid(pos, line.Length() - pos);
            if (segment.Length() != 0) {
                g_hudTextSize = PEDIA_TEXT_SIZE;
                DrawHudText(NULL, segment.m_chars, x, y, PEDIA_TEXT_SIZE, 0xffffffff, HUD_ALIGN_LEFT, -1, 0);
                g_hudTextSize = PEDIA_TEXT_SIZE;
                x += (int)MeasureTextScaled(NULL, segment.m_chars);
                segment.Clear();
            }
        }
        y += (int)m_lineHeight;
    }
    m_styles.m_count = 0;
    if (m_spPictureModel != NULL) {
        if (m_pictureKind == PEDIA_PICTURE_MODEL) {
            int animation = -1;
#ifdef PIRATES_MODERN
            double time = 0.0;  // exact: whole ms held the pose above 1000 frames a second
#else
            int time = 0;
#endif
            if (m_picture.animation != -1) {
                animation = m_picture.animation;
                time = GetElapsedTimeMs() - m_picture.startTime;
            }
            m_spPictureModel->Draw(m_picture.offset[0] - (int)m_picture.rootPosition.x + m_picture.left,
                                   (int)-m_picture.rootPosition.y,
                                   m_picture.offset[1] - (int)m_picture.rootPosition.z + m_picture.top,
                                   m_picture.rotation, (int)m_picture.scale, animation, time);
        } else {
            float size = (float)(int)(m_picture.scale * 100.0f);
            int top = m_picture.top + pictureOffset;
            DrawHudModel(m_spPictureModel, (int)(m_spPictureModel->m_width * size * 0.005f + m_picture.left),
                      (int)(m_spPictureModel->m_height * size * 0.005f + top), size, 0.0f);
        }
    }
    if (m_spArticleOverlay != NULL) {
        DrawHudModel(m_spArticleOverlay, (int)(m_spArticleOverlay->m_width * 0.5f),
                  (int)(m_spArticleOverlay->m_height * 0.5f), 100.0f, 0.0f);
    }
    String title = m_articleTitle;
    title.Trim(PEDIA_TITLE_MARK);
    DrawHudText(g_fonts[MENU_FONT_TITLE], title.m_chars, 320, 12, 100, 0xffffffff, HUD_ALIGN_CENTRED, -1, 0);
    DrawNavigationLabel();
}

// Opens a tag: its kind, a colour tag's colour into *colour, a link's title; its text starts at start.
void Pedia::PushStyle(const String& tag, unsigned int* colour, int start) {
    PediaStyle style;
    style.kind = GetTagKind(tag);
    if (style.kind == PEDIA_TAG_COLOUR) {
        ParseColour(tag, colour);
    } else if (style.kind == PEDIA_TAG_LINK) {
        ParseLink(tag, &style.link);
        *colour = PEDIA_LINK_COLOUR;
    }
    style.start = start;
#ifdef PIRATES_BUGFIX
    // The stack has room for PEDIA_STYLE_CAPACITY open tags; the original wrote past it.
    if (m_styles.m_count >= PEDIA_STYLE_CAPACITY) {
        return;
    }
#endif
    m_styles.m_entries[m_styles.m_count++] = style;
}

// Draws the line's text from the style's start to end (the tags in it take no room) at (*x, *y) and moves *x past
// it. Bold is drawn twice, a pixel apart; a colour is used once and reset; a link gets its click region (the first
// time it is drawn this frame) and the mouse over it selects it.
void Pedia::DrawStyledText(int end, const PediaStyle& style, unsigned int* colour, const String& line, int* x,
                           int* y) {
    if (style.kind == PEDIA_TAG_BOLD) {
        String text;
        text = line.Mid(style.start, end - style.start + 1);
        RemoveTags(&text);
        g_hudTextSize = PEDIA_TEXT_SIZE;
        DrawHudText(NULL, text.m_chars, *x, *y, PEDIA_TEXT_SIZE, *colour, HUD_ALIGN_LEFT, -1, 0);
        g_hudTextSize = PEDIA_TEXT_SIZE;
        DrawHudText(NULL, text.m_chars, *x + 1, *y + 1, PEDIA_TEXT_SIZE, *colour, HUD_ALIGN_LEFT, -1, 0);
        g_hudTextSize = PEDIA_TEXT_SIZE;
        *x += (int)MeasureTextScaled(NULL, text.m_chars) + 1;
    } else if (style.kind == PEDIA_TAG_COLOUR) {
        String text;
        text = line.Mid(style.start, end - style.start + 1);
        RemoveTags(&text);
        g_hudTextSize = PEDIA_TEXT_SIZE;
        DrawHudText(NULL, text.m_chars, *x, *y, PEDIA_TEXT_SIZE, *colour, HUD_ALIGN_LEFT, -1, 0);
        g_hudTextSize = PEDIA_TEXT_SIZE;
        *x += (int)MeasureTextScaled(NULL, text.m_chars);
        *colour = 0xffffffff;
    } else if (style.kind == PEDIA_TAG_LINK) {
        String link;
        String text;
        link = style.link;
        text = line.Mid(style.start, end - style.start + 1);
        RemoveTags(&text);
        if (!HasClickRegion(m_linkCount + PEDIA_FIRST_LINK)) {
            m_links[m_linkCount].Set(link, m_linkCount + PEDIA_FIRST_LINK);
            g_hudTextSize = PEDIA_TEXT_SIZE;
            AddClickRegionSized(m_linkCount + PEDIA_FIRST_LINK, *x, *y, (int)MeasureTextScaled(NULL, text.m_chars),
                                (int)m_lineHeight);
            m_linkCount++;
        }
        int region = m_links[m_linkCount - 1].value;
        unsigned int linkColour = PEDIA_LINK_COLOUR;
        if (HitTestClickRegions(g_cursorX, g_cursorY) == region && HasCursorMoved() &&
            m_selectedLink.value != region) {
            m_selectedLink.Set(m_links[m_linkCount - 1].text, region);
            PlayMenuSound(MNS_MouseOver);
        }
        if (m_selectedLink.value == m_linkCount - 1 + PEDIA_FIRST_LINK) {
            linkColour = PEDIA_SELECTED_LINK_COLOUR;
        }
        g_hudTextSize = PEDIA_TEXT_SIZE;
        DrawHudText(NULL, text.m_chars, *x, *y, PEDIA_TEXT_SIZE, linkColour, HUD_ALIGN_LEFT, -1, 0);
        g_hudTextSize = PEDIA_TEXT_SIZE;
        *x += (int)MeasureTextScaled(NULL, text.m_chars);
    }
}

// The tags of the line from *pos (at a '<', or the line's start when tags are still open from the line before):
// opens and closes them, drawing each tag's text when it closes, until no tag is open. *pos and *end are left after
// the last tag read. False when the line ends with tags open (their text up to the end is drawn).
bool Pedia::DrawTaggedText(String line, int* pos, int* end, int* x, int* y) {
    String tag;
    unsigned int colour;
    bool closed = true;
#ifdef PIRATES_BUGFIX
    // A colour tag carried over from the line before was drawn in whatever the stack held.
    colour = 0xffffffff;
#endif
    if (m_styles.m_count == 0) {
        m_styles.m_count = 0;
        colour = 0xffffffff;
        *end = line.Find('>', *pos);
        (*pos)++;
        tag = line.Mid(*pos, *end - *pos);
        if (tag.Length() != 0 && !IsClosingTag(tag)) {
            PushStyle(tag, &colour, *end + 1);
        }
        *pos = *end + 1;
    } else {
        for (unsigned int i = 0; i < m_styles.m_count; i++) {
            m_styles.m_entries[m_styles.m_count - i - 1].start = 0;
        }
    }
    while (m_styles.m_count != 0 && closed) {
        *end = line.Find('<', *pos);
        if (*end >= 0) {
            *pos = *end + 1;
            *end = line.Find('>', *pos);
            if (*end < 0) {
                m_styles.m_count = 0;
                return true;
            }
            tag = line.Mid(*pos, *end - *pos);
            (*pos)++;
            if (IsClosingTag(tag)) {
                m_styles.m_count--;
                PediaStyle style = m_styles.m_entries[m_styles.m_count];
                DrawStyledText(*end, style, &colour, line, x, y);
            } else if (tag.Length() != 0) {
                PushStyle(tag, &colour, *end + 1);
            }
        } else {
            tag = line.Mid(*pos, line.Length() - *pos);
            *end = line.Length() - 1;
            closed = false;
            // Every open tag draws the rest of the line from the same place.
            int lineX;
            int lineY;
            for (unsigned int i = 0; i < m_styles.m_count; i++) {
                lineX = *x;
                lineY = *y;
                DrawStyledText(*end, m_styles.m_entries[m_styles.m_count - i - 1], &colour, line, &lineX, &lineY);
            }
            *x = lineX;
            *y = lineY;
        }
        *pos = *end + 1;
    }
    return closed;
}

int GetTagKind(String tag) {
    tag.TrimStart();
    tag.TrimEnd();
    if (_strnicmp(tag.m_chars, "B", 1) == 0) {
        return PEDIA_TAG_BOLD;
    }
    if (_strnicmp(tag.m_chars, "L", 1) == 0) {
        return PEDIA_TAG_LINK;
    }
    if (_strnicmp(tag.m_chars, "C", 1) == 0) {
        return PEDIA_TAG_COLOUR;
    }
    return PEDIA_TAG_NONE;
}

bool IsClosingTag(String tag) {
    tag.TrimStart();
    tag.TrimEnd();
    return _strnicmp(tag.m_chars, "/", 1) == 0;
}

// "C:name": the colour by name; *colour is left as it is for a name not in the list.
void ParseColour(String tag, unsigned int* colour) {
    String name;
    int colon = tag.Find(':');
    if (colon == -1) {
        return;
    }
    name = tag.Mid(colon + 1, tag.Length() - (colon + 1));
    name.TrimStart();
    name.TrimEnd();
    if (_stricmp(name.m_chars, "BLACK") == 0) {
        *colour = 0xff000000;
    } else if (_stricmp(name.m_chars, "NORMAL") == 0) {
        *colour = 0xffffffff;
    } else if (_stricmp(name.m_chars, "HILITE") == 0) {
        *colour = MENU_GOLD_COLOUR;
    } else if (_stricmp(name.m_chars, "LOLITE") == 0) {
        *colour = 0xffffffff;
    } else if (_stricmp(name.m_chars, "RED") == 0) {
        *colour = 0xffc00000;
    } else if (_stricmp(name.m_chars, "PURPLE") == 0) {
        *colour = 0xff800080;
    } else if (_stricmp(name.m_chars, "BROWN") == 0) {
        *colour = 0xff804000;
    } else if (_stricmp(name.m_chars, "BLUE") == 0) {
        *colour = 0xff0000c0;
    } else if (_stricmp(name.m_chars, "GREEN") == 0) {
        *colour = 0xff00c000;
    } else if (_stricmp(name.m_chars, "YELLOW") == 0) {
        *colour = 0xffffff80;
    } else if (_stricmp(name.m_chars, "WHITE") == 0) {
        *colour = 0xffffffff;
    } else if (_stricmp(name.m_chars, "ORANGE") == 0) {
        *colour = 0xffffc080;
    } else if (_stricmp(name.m_chars, "CYAN") == 0) {
        *colour = 0xff008080;
    } else if (_stricmp(name.m_chars, "DBLUE") == 0) {
        *colour = 0xff000080;
    } else if (_stricmp(name.m_chars, "MGRAY") == 0) {
        *colour = 0xff808080;
    } else if (_stricmp(name.m_chars, "LGRAY") == 0) {
        *colour = 0xffc0c0c0;
    } else if (_stricmp(name.m_chars, "DGRAY") == 0) {
        *colour = 0xff404040;
    } else if (_stricmp(name.m_chars, "LBLUE") == 0) {
        *colour = 0xff4040ff;
    } else if (_stricmp(name.m_chars, "LGREEN") == 0) {
        *colour = 0xff40ff40;
    } else if (_stricmp(name.m_chars, "LCYAN") == 0) {
        *colour = 0xff00ffff;
    } else if (_stricmp(name.m_chars, "LRED") == 0) {
        *colour = 0xffff4040;
    } else if (_stricmp(name.m_chars, "LPURPLE") == 0) {
        *colour = 0xffff00ff;
    }
}

// "L:title": the title the link opens.
void ParseLink(String tag, String* title) {
    String text;
    int colon = tag.Find(':');
    if (colon == -1) {
        return;
    }
    text = tag.Mid(colon + 1, tag.Length() - (colon + 1));
    text.TrimStart();
    text.TrimEnd();
    *title = text;
}

// The article page's input: a click on a link, the keys that move the link selection and open it, scrolling,
// the navigation buttons, and leaving the pedia.
void Pedia::HandleArticleInput(int input) {
#ifdef PIRATES_MODERN
    // The pad: the Xbox's X / Y step to the previous / next entry, as the right stick does (Home / Page Up).
    if (input == INPUT_KEY_GAMEPAD + GPAD_X) {
        input = INPUT_KEY_VIRTUAL + VK_HOME;
    } else if (input == INPUT_KEY_GAMEPAD + GPAD_Y) {
        input = INPUT_KEY_VIRTUAL + VK_PRIOR;
    }
    // B goes back one level, to the index at the article's letter, as the index button does (at the first letter);
    // the keyboard's Escape still closes the Pedia.
    if (input == MI_Escape && IsLastInputGamepad()) {
        int letter = 0;
        if (m_currentTopic.Length() > 0) {
            for (int i = 0; i < m_letters.Length(); i++) {
                if (toupper((unsigned char)m_letters.m_chars[i]) == toupper((unsigned char)m_currentTopic.m_chars[0])) {
                    letter = i;
                    break;
                }
            }
        }
        m_padIndexTopic = m_currentTopic;
        m_selectedLink.Clear();
        m_currentTopic.AssignChar(m_letters.m_chars[letter]);
        m_nextPage = PEDIA_PAGE_INDEX;
        m_bArticleShown = false;
        PlayMenuSound(MNS_Back);
        return;
    }
#endif
    bool selectionShown = false;
    for (int i = 0; i < m_linkCount; i++) {
        if (input == INPUT_KEY_REGION + m_links[i].value && HasArticle(m_links[i].text)) {
            m_currentTopic = m_links[i].text;
            m_bArticleShown = false;
            m_nextPage = PEDIA_PAGE_ARTICLE;
            PlayMenuSound(MNS_Select);
            return;
        }
        if (m_selectedLink.value == -1 || _stricmp(m_selectedLink.text.m_chars, m_links[i].text.m_chars) == 0) {
            selectionShown = true;
        }
    }
    if (!selectionShown) {
        m_selectedLink.text.Clear();
        m_selectedLink.value = -1;
    }
    switch (input) {
    case MI_PageChanged:
    case MI_Escape:
        m_bOpen = false;
        m_bArticleShown = false;
        PlayMenuSound(MNS_Back);
        return;
    case MI_Enter:
    case INPUT_KEY_VIRTUAL + VK_CLEAR:
        if (m_selectedLink.value != -1 && HasArticle(m_selectedLink.text)) {
            m_bArticleShown = false;
            m_currentTopic = m_selectedLink.text;
            m_nextPage = PEDIA_PAGE_ARTICLE;
            PlayMenuSound(MNS_Select);
            return;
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
            ShowNext(PEDIA_PAGE_ARTICLE);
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
            ShowPrevious(PEDIA_PAGE_ARTICLE);
        }
        break;
    case INPUT_KEY_VIRTUAL + VK_LEFT:
        if (m_selectedLink.value == PEDIA_FIRST_LINK || (m_selectedLink.value == -1 && m_linkCount > 0)) {
            m_selectedLink.Set(m_links[m_linkCount - 1].text, m_links[m_linkCount - 1].value);
            PlayMenuSound(MNS_MouseOver);
        } else if (m_selectedLink.value > PEDIA_FIRST_LINK) {
            int previous = m_selectedLink.value - PEDIA_FIRST_LINK - 1;
            m_selectedLink.Set(m_links[previous].text, m_links[previous].value);
            PlayMenuSound(MNS_MouseOver);
        }
        break;
    case INPUT_KEY_VIRTUAL + VK_RIGHT:
        if ((m_selectedLink.value == -1 && m_linkCount > 0) ||
            (m_linkCount > 0 && m_selectedLink.value == m_linkCount - 1 + PEDIA_FIRST_LINK)) {
            m_selectedLink.Set(m_links[0].text, m_links[0].value);
            PlayMenuSound(MNS_MouseOver);
        } else if (m_linkCount > 0) {
            int next = m_selectedLink.value - PEDIA_FIRST_LINK + 1;
            m_selectedLink.Set(m_links[next].text, m_links[next].value);
            PlayMenuSound(MNS_MouseOver);
        }
        break;
    case INPUT_KEY_VIRTUAL + VK_UP:
        if (m_spScrollbar != NULL) {
            int step = m_spScrollbar->GetStep();
            m_spScrollbar->StepBack();
            if (step != m_spScrollbar->GetStep()) {
                PlayMenuSound(MNS_MouseOver);
            }
        }
        break;
    case INPUT_KEY_VIRTUAL + VK_DOWN:
        if (m_spScrollbar != NULL) {
            int step = m_spScrollbar->GetStep();
            m_spScrollbar->StepForward();
            if (step != m_spScrollbar->GetStep()) {
                PlayMenuSound(MNS_MouseOver);
            }
        }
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
        m_bArticleShown = false;
        PlayMenuSound(MNS_Select);
        return;
    case INPUT_KEY_REGION + PEDIA_REGION_LEFT:
        ShowPrevious(PEDIA_PAGE_ARTICLE);
        break;
    case INPUT_KEY_REGION + PEDIA_REGION_RIGHT:
        ShowNext(PEDIA_PAGE_ARTICLE);
        break;
    }
    ApplyHistoryMove(PEDIA_PAGE_ARTICLE);
    if (HasCursorMoved() && HitTestClickRegions(g_cursorX, g_cursorY) != m_selectedLink.value) {
        m_selectedLink.text.Clear();
        m_selectedLink.value = -1;
    }
}
