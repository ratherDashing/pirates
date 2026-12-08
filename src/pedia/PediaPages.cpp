#include "pedia/PediaPages.h"

#include <NiFrustum.h>
#include <string.h>

#include "core/Angles.h"
#include "core/TextFormat.h"
#include "game/GameGlobals.h"
#include "input/Input.h"
#include "menu/PauseMenu.h"
#include "pedia/PediaNavigation.h"
#include "pedia/PediaScreen.h"
#include "platform/WinMain.h"
#include "render/FrameRender.h"
#include "render/GameCamera.h"
#include "render/HudDraw.h"
#include "render/ModelParts.h"
#include "render/Renderer.h"
#include "render/SceneLighting.h"
#include "render/Sky.h"
#include "render/Widescreen.h"
#ifdef PIRATES_MODERN
#include "platform/Gamepad.h"
#include "ui/PadGlyphs.h"
#include "ui/PadLegend.h"
#endif

// The English languages, from LANGUAGE_ENGLISH_US on, show the pedia's wind diagram as it is; the others have their
// own.
const int PEDIA_LAST_ENGLISH_LANGUAGE = 11;
#define PEDIA_DEGREES_TO_RADIANS (3.14159265358979323846 / 180.0)

float g_pediaSavedCameraFar;
float g_pediaSavedCameraNear;

int GetPediaPictureKind(const String& fileName);
int ReadPediaNumber(const String& text, int* start, int* end);

// The article's first line shown, from the scrollbar.
int Pedia::GetScrollLine() {
    if (m_spScrollbar != NULL && GetScrollRange() > 0) {
        float position = (float)m_spScrollbar->GetStep() / max(GetScrollRange(), 0);
        int line = (int)(max(GetScrollRange(), 0) * 0.5f * position + 0.005f);
        if (line >= 0) {
            return line;
        }
    }
    return 0;
}

// The camera the article's model picture is drawn with; the main camera's near and far planes are kept for when the
// article closes.
void Pedia::SetUpPictureCamera() {
    NiFrustum frustum = g_spCamera->GetViewFrustum();
    g_pediaSavedCameraFar = frustum.m_fFar;
    g_pediaSavedCameraNear = frustum.m_fNear;
#ifdef PIRATES_MODERN
    // Widescreen: the interface camera's frustum, fitted to the screen's height on a wide one (WinMain InitEngine);
    // vanilla's is fitted to the width, which cuts off the top and bottom of a wide screen.
    float halfWidth;
    float halfHeight;
    GetInterfaceFrustum(&halfWidth, &halfHeight);
#else
    float halfWidth = (float)g_windowWidth / g_frustumWindowWidth * 0.5f;
    float halfHeight = (float)g_windowHeight / g_frustumWindowWidth * 0.5f;
#endif
    m_spCamera = new GameCamera(45.0f);
    m_spCamera->SetScene(g_spSceneRoot);
    m_spCamera->SetRenderer(g_spRenderer);
    m_spCamera->SetRotate(NiMatrix3(NiPoint3::UNIT_Y, NiPoint3::UNIT_Z, NiPoint3::UNIT_X));
    m_spCamera->SetViewFrustum(NiFrustum(-halfWidth, halfWidth, halfHeight, -halfHeight, g_interfaceCameraDistance * 0.1f,
                                         g_interfaceCameraDistance * 20.0f, false));
    m_spCamera->SetTranslate(NiPoint3(0.0f, (float)-g_interfaceCameraDistance, 0.0f));
    AnimateCamera(m_spCamera, 0.0f);
    PushCamera(m_spCamera);
    m_spCamera->SetViewFrustum(NiFrustum(-halfWidth, halfWidth, halfHeight, -halfHeight, g_interfaceCameraDistance * 0.1f,
                                         g_interfaceCameraDistance * 20.0f, false));
}

void Pedia::AddScrollbar() {
    if (GetScrollRange() > 0) {
        m_spScrollbar = new FxScrollbar("Scrollbar", "ScrollBarTile.tga", "ScrollBarThumb.nif", "ScrollBarUP.nif",
                                        "ScrollBarDOWN.nif", 947.2f,
                                        ((GetLinesPerPage() - 2) * m_lineHeight * 0.5f + 96.0f - 2.0f) * 1.6f, -10.0f,
                                        480.0f, 16.0f, -1.0f, 0, true);
        m_spScrollbar->SetStepCount(max(GetScrollRange(), 0));
        m_spScrollbar->SetStep(0);
        FxWidgetManager* widgets = g_pPauseMenu->m_widgets;
        widgets->AddWidget(m_spScrollbar);
        widgets->m_root->AttachChild(m_spScrollbar, true);
        m_spScrollbar->UpdateProperties();
        m_spScrollbar->Update(0.0f, true);
    }
}

void Pedia::RemoveScrollbar() {
    if (m_spScrollbar != NULL) {
        g_pPauseMenu->m_widgets->RemoveWidget(m_spScrollbar);
        m_spScrollbar->GetParent()->DetachChild(m_spScrollbar);
        m_spScrollbar = NULL;
    }
}

// A model picture scrolls with the text; any other stays below the first line shown.
void Pedia::PlacePicture() {
    int lineHeight = (int)m_lineHeight;
    if (GetScrollRange() > 0) {
        if (m_pictureKind == PEDIA_PICTURE_MODEL) {
            float position = (float)m_spScrollbar->GetStep() / max(GetScrollRange(), 0);
            m_picture.top = 144 - (int)(max(GetScrollRange(), 0) * position * m_lineHeight * -0.5f) -
                            m_picture.height - lineHeight;
        } else {
            m_picture.top = (1 - GetScrollLine()) * lineHeight + 96;
        }
    }
}

// Back and Forward while there is history that way, Index, and Left and Right on the index and on listed articles.
void Pedia::AddNavigationButtons() {
    AddPauseMenuButton(g_pPauseMenu, PEDIA_BUTTON_BACK, "BackButton", "button_leftArrow.kfm", 270,
                       GetLinesPerPage() * (int)m_lineHeight + 93, -10);
    if (m_historyPos != m_historyFirst && m_historyPos != -1) {
        AddClickRegion(PEDIA_REGION_BACK, 260, GetLinesPerPage() * (int)m_lineHeight + 83, 280,
                       GetLinesPerPage() * (int)m_lineHeight + 106);
    } else {
        HidePauseMenuButton(g_pPauseMenu, PEDIA_BUTTON_BACK);
    }
    AddPauseMenuButton(g_pPauseMenu, PEDIA_BUTTON_FORWARD, "ForwardButton", "button_rightArrow.kfm", 370,
                       GetLinesPerPage() * (int)m_lineHeight + 93, -10);
    if (m_historyPos != m_historyLast) {
        AddClickRegion(PEDIA_REGION_FORWARD, 360, GetLinesPerPage() * (int)m_lineHeight + 83, 380,
                       GetLinesPerPage() * (int)m_lineHeight + 106);
    } else {
        HidePauseMenuButton(g_pPauseMenu, PEDIA_BUTTON_FORWARD);
    }
    AddPauseMenuButton(g_pPauseMenu, PEDIA_BUTTON_INDEX, "IndexButton", "button_return.kfm", 320,
                       GetLinesPerPage() * (int)m_lineHeight + 93, -10);
    AddClickRegion(PEDIA_REGION_INDEX, 298, GetLinesPerPage() * (int)m_lineHeight + 71, 343,
                   GetLinesPerPage() * (int)m_lineHeight + 116);
    AddPauseMenuButton(g_pPauseMenu, PEDIA_BUTTON_LEFT, "LeftButton", "button_leftArrow.kfm", 70,
                       GetLinesPerPage() * (int)m_lineHeight + 93, -10);
    if (m_bIndexShown || (m_bArticleShown && IsListedTitle(m_articleTitle))) {
        AddClickRegion(PEDIA_REGION_LEFT, 60, GetLinesPerPage() * (int)m_lineHeight + 83, 80,
                       GetLinesPerPage() * (int)m_lineHeight + 106);
    } else {
        HidePauseMenuButton(g_pPauseMenu, PEDIA_BUTTON_LEFT);
    }
    AddPauseMenuButton(g_pPauseMenu, PEDIA_BUTTON_RIGHT, "RightButton", "button_rightArrow.kfm", 570,
                       GetLinesPerPage() * (int)m_lineHeight + 93, -10);
    if (m_bIndexShown || (m_bArticleShown && IsListedTitle(m_articleTitle))) {
        AddClickRegion(PEDIA_REGION_RIGHT, 560, GetLinesPerPage() * (int)m_lineHeight + 83, 580,
                       GetLinesPerPage() * (int)m_lineHeight + 106);
    } else {
        HidePauseMenuButton(g_pPauseMenu, PEDIA_BUTTON_RIGHT);
    }
}

#ifdef PIRATES_MODERN
// The pad in use: the navigation buttons hide (B, X and Y do their jobs, the legend names them, and the legend bar is
// where the right arrow sits); a real mouse move shows the ones with a click region again. Once a frame.
void UpdatePediaNavigationForPad() {
    static const int s_buttons[5] = {PEDIA_BUTTON_BACK, PEDIA_BUTTON_FORWARD, PEDIA_BUTTON_INDEX, PEDIA_BUTTON_LEFT,
                                     PEDIA_BUTTON_RIGHT};
    static const int s_regions[5] = {PEDIA_REGION_BACK, PEDIA_REGION_FORWARD, PEDIA_REGION_INDEX, PEDIA_REGION_LEFT,
                                     PEDIA_REGION_RIGHT};
    bool pad = ShowPadPrompts();  // while the legend shows (platform/Gamepad.h)
    for (int i = 0; i < 5; i++) {
        if (pad) {
            HidePauseMenuButton(g_pPauseMenu, s_buttons[i]);
        } else if (HasClickRegion(s_regions[i])) {
            ShowPauseMenuButton(g_pPauseMenu, s_buttons[i]);
        }
    }
}
#endif

void RemoveNavigationButtons() {
    RemoveClickRegion(PEDIA_REGION_BACK);
    RemoveClickRegion(PEDIA_REGION_FORWARD);
    RemoveClickRegion(PEDIA_REGION_INDEX);
    RemoveClickRegion(PEDIA_REGION_LEFT);
    RemoveClickRegion(PEDIA_REGION_RIGHT);
    RemovePauseMenuButton(g_pPauseMenu, PEDIA_BUTTON_BACK);
    RemovePauseMenuButton(g_pPauseMenu, PEDIA_BUTTON_FORWARD);
    RemovePauseMenuButton(g_pPauseMenu, PEDIA_BUTTON_INDEX);
    RemovePauseMenuButton(g_pPauseMenu, PEDIA_BUTTON_LEFT);
    RemovePauseMenuButton(g_pPauseMenu, PEDIA_BUTTON_RIGHT);
}

// Breaks the article's text into m_lines: words (the tags in them take no room) up to a line's width, a line
// break in the text ends a line. The lines beside the picture are shorter. The first line is an empty one.
void Pedia::LayOutText(String text) {
    String line;
    String word;
    String plainWord;
    int pos = 0;
    float lineWidth = 0.0f;
    int end = 0;
    g_hudTextSize = 67;
    float spaceWidth = (float)MeasureTextScaled(NULL, " ");
    m_lines.RemoveAll();
    ReadPicture(text, &pos, &end);
    m_lines.Add("\n");
    int lineCount = 1;
    int row = 2;
    while (pos < text.Length()) {
        float maxWidth = 542.0f;
        if (m_spPictureModel != NULL) {
            int lineHeight = (int)m_lineHeight;
            if (lineHeight * row < m_picture.height + lineHeight * 2) {
                maxWidth = 542.0f - (m_picture.width + 20.0f);
            }
        }
        int brk = pos;
        do {
            brk = text.FindOneOf(" \n<", brk);
            if (brk == -1 || text.m_chars[brk] != '<') {
                break;
            }
            brk = text.Find('>', brk);
        } while (brk != -1);
        if (brk == -1) {
            break;
        }
        word = text.Mid(pos, brk - pos);
        plainWord = word;
        RemoveTags(&plainWord);
        g_hudTextSize = 67;
        float width = (float)MeasureTextScaled(NULL, plainWord.m_chars) + lineWidth;
#ifdef PIRATES_BUGFIX
        // A word wider than a whole line gets a line of its own; the original retried it on every new, empty line
        // and never ended.
        if (width < maxWidth || line.Length() == 0) {
#else
        if (width < maxWidth) {
#endif
            line.Append(word.m_chars, word.Length());
            lineWidth = width;
            pos += word.Length();
            if (text.m_chars[brk] == ' ') {
                line.AppendChar(' ');
                lineWidth += spaceWidth;
            }
            pos++;
            if (text.m_chars[brk] != '\n') {
                continue;
            }
        }
        m_lines.Add(line);
        lineCount++;
        row++;
        lineWidth = 0.0f;
        line.Clear();
    }
    if (line.Length() != 0) {
        m_lines.Add(line);
        lineCount++;
    }
    m_lineCount = lineCount;
}

// The article's picture, from its first line "#file, numbers...": the numbers are read from *end on, and *start is
// left after the line.
void Pedia::ReadPicture(const String& text, int* start, int* end) {
    String fileName;
    m_spPictureModel = NULL;
    m_pictureKind = PEDIA_PICTURE_OTHER;
    m_picture.Reset();
    int hash = text.Find('#');
    if (hash != -1) {
        *start = hash + 1;
#ifdef PIRATES_BUGFIX
        // The file name ends at the first ',' or line break after the '#'; the original searched from the text's
        // start.
        *end = text.FindOneOf(",\n", *start);
#else
        *end = text.FindOneOf(",\n");
#endif
        fileName = text.Mid(*start, *end - *start);
        fileName.TrimStart();
        fileName.TrimEnd();
        if ((g_textFormatter.m_language < LANGUAGE_ENGLISH_US || g_textFormatter.m_language > PEDIA_LAST_ENGLISH_LANGUAGE) &&
            _stricmp(fileName.m_chars, "pedia_diagram_wind.dds") == 0) {
            fileName = "pedia_diagram_wind" + g_textFormatter.GetLanguageCode() + ".dds";
        }
        m_pictureKind = GetPediaPictureKind(fileName);
        m_picture.startTime = GetElapsedTimeMs();
        m_picture.left = ReadPediaNumber(text, start, end);
        m_picture.top = ReadPediaNumber(text, start, end);
        if (m_pictureKind == PEDIA_PICTURE_TEXTURE) {
            m_picture.width = ReadPediaNumber(text, start, end);
            m_picture.height = ReadPediaNumber(text, start, end);
        } else {
            m_picture.offset[0] = ReadPediaNumber(text, start, end);
            m_picture.offset[1] = ReadPediaNumber(text, start, end);
            m_picture.offset[2] = ReadPediaNumber(text, start, end);
            m_picture.width = m_picture.left;
            m_picture.height = m_picture.top;
        }
        m_picture.scale = ReadPediaNumber(text, start, end) * 0.01f;
        if (m_pictureKind == PEDIA_PICTURE_MODEL) {
            m_picture.angles[0] = ReadPediaNumber(text, start, end);
            m_picture.angles[1] = ReadPediaNumber(text, start, end);
            m_picture.angles[2] = ReadPediaNumber(text, start, end);
            m_picture.animation = ReadPediaNumber(text, start, end);
        }
        *start = *end + 1;
        if (m_pictureKind == PEDIA_PICTURE_MODEL) {
            m_picture.left = 264 - m_picture.width / 2;
            m_picture.top = 144 - (int)m_lineHeight - m_picture.height;
            m_spPictureModel = new SceneModel(g_spActorRoot, fileName.m_chars, 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
            SetAlphaTestReference(m_spPictureModel->GetRoot(), 0x80);
            m_spPictureModel->SetAnimationTime(m_picture.animation, GetElapsedTimeMs());
            m_spPictureModel->GetRoot()->Update(0.0f, true);
            NiAVObject* root = m_spPictureModel->GetRoot()->GetObjectByName("Bip01 NonAccum");
            if (root == NULL) {
                root = m_spPictureModel->GetRoot()->GetObjectByName("Bip01 Pelvis");
            }
            if (root != NULL) {
                m_picture.rootPosition = root->GetWorldTranslate();
            }
            m_picture.rotation = MakeEulerRotation((float)(m_picture.angles[2] * PEDIA_DEGREES_TO_RADIANS),
                                                   (float)(m_picture.angles[0] * PEDIA_DEGREES_TO_RADIANS),
                                                   (float)(m_picture.angles[1] * PEDIA_DEGREES_TO_RADIANS));
        } else {
            m_spPictureModel = new SceneModel(g_spInterfaceRoot, fileName.m_chars, 0, 0, m_picture.width,
                                              m_picture.height, -1, m_picture.left, m_picture.top,
                                              m_picture.left + m_picture.width, m_picture.top + m_picture.height, 0);
            m_picture.width = (int)(m_picture.width * m_picture.scale);
            m_picture.height = (int)(m_picture.height * m_picture.scale);
            m_picture.left = 584 - m_picture.width;
            m_picture.top = (int)m_lineHeight + 96;
        }
        m_spPictureModel->Animate();
    }
}

int GetPediaPictureKind(const String& fileName) {
    if (_stricmp(fileName.Extension().m_chars, ".nif") == 0 ||
        _stricmp(fileName.Extension().m_chars, ".kfm") == 0) {
        return PEDIA_PICTURE_MODEL;
    }
    bool texture = _stricmp(fileName.Extension().m_chars, ".dds") == 0;
    return texture ? PEDIA_PICTURE_TEXTURE : PEDIA_PICTURE_OTHER;
}

// The next number of a comma-separated list: the text after *end up to the next comma or line break.
int ReadPediaNumber(const String& text, int* start, int* end) {
    *start = *end + 1;
    *end = text.FindOneOf(",\n", *start);
    String number = text.Mid(*start, *end - *start);
    number.TrimStart();
    number.TrimEnd();
    return number.ParseInt(10);
}

void RemoveTags(String* text) {
    String tag;
    String delimited;
    do {
        int pos = 0;
        tag = text->Between(&pos, '<', '>');
        if (tag.Length() != 0) {
            delimited = '<' + tag + '>';
            text->EraseAll(delimited.m_chars);
        }
    } while (tag.Length() != 0);
}

// Opens the pedia, runs the page it asks for until it is closed, and closes it.
void Pedia::Run() {
    Open();
    while (m_bOpen) {
        if (m_nextPage == PEDIA_PAGE_ARTICLE) {
            m_bArticleShown = true;
        } else if (m_nextPage == PEDIA_PAGE_INDEX) {
            m_bIndexShown = true;
        }
        m_nextPage = PEDIA_PAGE_NONE;
        if (m_bIndexShown) {
            RunIndex();
        }
        if (m_bArticleShown) {
            RunArticle(m_currentTopic);
        }
        if (g_bQuitting) {
            m_bOpen = false;
        }
    }
    Close();
}

void Pedia::RunIndex() {
    OpenIndex();
#ifdef PIRATES_MODERN
    // The pad's legend (ui/PadLegend.h, D37); B closes the Pedia (back to the game from the pause menu).
    PadLegendScope legend(g_pPauseMenu->m_open
                              ? "<A> Open   <X> <Y> Entries   <B> Resume"
                              : "<A> Open   <X> <Y> Entries   <B> Back");
#endif
    while (m_bIndexShown) {
        DrawIndex();
#ifdef PIRATES_MODERN
        UpdatePediaNavigationForPad();
        // The pad: a title is selected from the start, the article B came back from when it is on the page, else
        // the page's first.
        if (m_selectedLink.value == -1 && m_linkCount > PEDIA_FIRST_LINK + m_letterCount && IsLastInputGamepad()) {
            int link = PEDIA_FIRST_LINK + m_letterCount;
            for (int i = link; i < m_linkCount; i++) {
                if (m_padIndexTopic.Length() > 0 && _stricmp(m_links[i].text.m_chars, m_padIndexTopic.m_chars) == 0) {
                    link = i;
                    break;
                }
            }
            m_selectedLink.Set(m_links[link].text, m_links[link].value);
        }
        m_padIndexTopic.Clear();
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
        HandleIndexInput(input);
        if (g_pPauseMenu == NULL) {
            Sleep(10);
        }
        if (g_bQuitting) {
            break;
        }
    }
    CloseIndex();
}

void Pedia::OpenIndex() {
    m_bOpen = true;
    g_clickRegionCount = 0;
    m_linkCount = 0;
    g_hudTextSize = 67;
    m_lineHeight = GetHudTextHeight(NULL, NULL);
    BuildIndexPage();
    if (m_currentTopic.Length() == 1) {
        PushHistory(m_currentTopic, PEDIA_HISTORY_LETTER);
    } else {
        PushHistory(m_currentTopic, PEDIA_HISTORY_INDEX_TITLE);
    }
    LayOutIndex();
    AddNavigationButtons();
    RefreshSelectedLink();
}

void Pedia::CloseIndex() {
    RemoveNavigationButtons();
    m_linkCount = 0;
    if (m_pageTopics != NULL) {
        delete m_pageTopics;
        m_pageTopics = NULL;
    }
    g_clickRegionCount = 0;
}

// The links of the index page: the letters across the top, then the page's headings and titles in columns.
void Pedia::LayOutIndex() {
    String letter;
    g_hudTextSize = 100;
    float x = 320.0f - (float)MeasureTextScaled(g_fonts[MENU_FONT_HEADING], m_spacedLetters.m_chars) * 0.5f;
    int letterCount = m_letters.Length();
    g_hudTextSize = 100;
    float letterHeight = GetHudTextHeight(g_fonts[MENU_FONT_HEADING], NULL);
    m_linkCount = PEDIA_FIRST_LINK;
    for (int i = 0; i < letterCount; i++) {
        letter = m_letters.Mid(i, 1);
        g_hudTextSize = 100;
        float right = (float)MeasureTextScaled(g_fonts[MENU_FONT_HEADING], letter.m_chars) + x;
        AddClickRegionSized(m_linkCount, (int)x, 60, (int)(right - x), (int)letterHeight);
        g_hudTextSize = 100;
        x = (float)MeasureTextScaled(g_fonts[MENU_FONT_HEADING], " ") + right;
        m_links[m_linkCount].Set(letter, m_linkCount);
        m_linkCount++;
    }
    PediaTopic* topic = m_pageTopics->m_next;
    for (int column = 0; column < PEDIA_INDEX_COLUMNS; column++) {
        if (topic == NULL) {
            break;
        }
        int left = (g_interfaceWidth - 84) / PEDIA_INDEX_COLUMNS * column + 42;
        for (int row = 0; row < GetTopicsPerColumn(); row++) {
            if (topic == NULL) {
                break;
            }
            g_hudTextSize = 67;
            int height = (int)GetHudTextHeight(NULL, NULL);
            int top = height * row + 100;
            String title = topic->m_title;
            g_hudTextSize = 67;
            int width = (int)MeasureTextScaled(NULL, title.m_chars);
            if (title.Length() == 1) {
                width = 16;
            }
            m_links[m_linkCount].Set(title, GetTopicsPerColumn() * column + row + m_letterCount + PEDIA_FIRST_LINK);
            AddClickRegionSized(GetTopicsPerColumn() * column + row + m_letterCount + PEDIA_FIRST_LINK, left, top,
                                width, height);
            m_linkCount++;
            topic = topic->m_next;
        }
    }
}

// m_sortedTopics: the listed titles, without the section headers ("%..."), in alphabetical order.
void Pedia::SortTopics() {
    m_sortedTopics = new PediaTopic;
    m_sortedTopicCount = 0;
    PediaTopic* at = m_sortedTopics;
    for (PediaTopic* topic = m_topics->m_next; topic != NULL; topic = topic->m_next) {
        if (topic->m_title.m_chars[0] != PEDIA_TITLE_MARK && IsListedTitle(topic->m_title)) {
            PediaTopic* node = new PediaTopic;
            node->m_title = topic->m_title;
            while (at->m_next != NULL && _stricmp(node->m_title.m_chars, at->m_next->m_title.m_chars) > 0) {
                at = at->m_next;
            }
            node->m_next = at->m_next;
            node->m_prev = at;
            at->m_next = node;
            if (node->m_next != NULL) {
                node->m_next->m_prev = node;
            }
            at = m_sortedTopics;
            m_sortedTopicCount++;
        }
    }
}

// m_pageTopics: the index page from m_currentTopic on. A letter heads its titles; a title starts the page at the
// titles after it with its letter. The following letters fill the rest of the page.
void Pedia::BuildIndexPage() {
    String start = m_currentTopic;
    String letter;
    m_pageTopics = new PediaTopic;
    PediaTopic* topic = m_sortedTopics->m_next;
    PediaTopic* last = m_pageTopics;
    m_pageTopicCount = 0;
    int capacity = GetTopicsPerColumn() * PEDIA_INDEX_COLUMNS;
    while (m_pageTopicCount < capacity) {
        PediaTopic* heading = new PediaTopic;
        heading->m_title = start;
        last->m_next = heading;
        heading->m_prev = last;
        last = last->m_next;
        m_pageTopicCount++;
        letter.AssignChar(start.m_chars[0]);
        for (int i = 0; i < m_sortedTopicCount; i++) {
            if (topic == NULL) {
                topic = m_sortedTopics->m_next;
            }
            if ((start.Length() == 1 && _strnicmp(topic->m_title.m_chars, start.m_chars, 1) == 0) ||
                (start.Length() > 1 && _strnicmp(topic->m_title.m_chars, letter.m_chars, 1) == 0 &&
                 _stricmp(topic->m_title.m_chars, start.m_chars) > 0)) {
                PediaTopic* node = new PediaTopic;
                node->m_title = FindTitle(topic->m_title);
                last->m_next = node;
                node->m_prev = last;
                last = last->m_next;
                m_pageTopicCount++;
            }
            topic = topic->m_next;
        }
        if (m_pageTopicCount < capacity) {
            letter.AssignChar(start.m_chars[0]);
            int at = m_letters.Find(letter.m_chars);
            if (at != -1) {
                start = m_letters.Mid((at + 1) % m_letterCount, 1);
                if (start.Length() == 0) {
                    break;
                }
            }
        }
        topic = m_sortedTopics->m_next;
    }
}
