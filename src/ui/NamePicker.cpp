#include "ui/NamePicker.h"

#ifdef PIRATES_MODERN

#include <string.h>

#include "game/GameGlobals.h"
#include "input/Input.h"
#include "menu/PauseMenu.h"
#include "platform/Gamepad.h"
#include "render/HudDraw.h"
#include "render/HudPanel.h"
#include "render/Widescreen.h"
#include "ui/PadGlyphs.h"
#ifdef PIRATES_LINUX
#include "platform/SdlHost.h"
#endif

static int s_textEntryScopes;

TextEntryScope::TextEntryScope(int x, int y, int width, int height)
{
    s_textEntryScopes++;
#ifdef PIRATES_LINUX
    RECT area;
    int left;
    int top;
    int right;
    int bottom;
    HudToPixel(x, y, &left, &top);
    HudToPixel(x + width, y + height, &right, &bottom);
    SetRect(&area, left, top, right, bottom);
    SdlBeginTextEntry(&area);
#else
    (void)x;
    (void)y;
    (void)width;
    (void)height;
#endif
}

TextEntryScope::~TextEntryScope()
{
    s_textEntryScopes--;
#ifdef PIRATES_LINUX
    SdlEndTextEntry();
#endif
}

bool IsTextEntryActive()
{
    return s_textEntryScopes > 0;
}

// ---- The grid

enum eNamePickerCell {
    NPC_Character = 0,
    NPC_Case = 1,
    NPC_Delete = 2,
    NPC_Space = 3,
    NPC_Done = 4,
};

static const int s_namePickerColumns = 10;
static const int s_namePickerRows = 5;
// The rows of single characters, the letters as capitals; the rest of the third row and the last row are the wide
// cells (GetNamePickerCell).
static const char* const s_namePickerCharacters[s_namePickerRows - 1] = {
    "ABCDEFGHIJ",
    "KLMNOPQRST",
    "UVWXYZ",
    "1234567890",
};
static const int s_namePickerCaseColumn = 6;
static const int s_namePickerDeleteColumn = 8;
static const int s_namePickerDoneColumn = 5;

// HUD units. The frame is the dialog frame's multiple of 16.
static const int s_namePickerCellWidth = 24;
static const int s_namePickerCellHeight = 19;
static const int s_namePickerMargin = 8;
static const int s_namePickerTextSize = 85;
static const int s_namePickerLabelSize = 70;
static const unsigned int s_namePickerColour = 0xffffffff;

// The cell at (row, column): its kind, its character (a capital) and the columns it covers.
static int GetNamePickerCell(int row, int column, char* character, int* firstColumn, int* columns)
{
    *character = '\0';
    *firstColumn = column;
    *columns = 1;
    if (row == s_namePickerRows - 1) {
        bool done = column >= s_namePickerDoneColumn;
        *firstColumn = done ? s_namePickerDoneColumn : 0;
        *columns = done ? s_namePickerColumns - s_namePickerDoneColumn : s_namePickerDoneColumn;
        return done ? NPC_Done : NPC_Space;
    }
    if (column < (int)strlen(s_namePickerCharacters[row])) {
        *character = s_namePickerCharacters[row][column];
        return NPC_Character;
    }
    bool erase = column >= s_namePickerDeleteColumn;
    *firstColumn = erase ? s_namePickerDeleteColumn : s_namePickerCaseColumn;
    *columns = erase ? s_namePickerColumns - s_namePickerDeleteColumn : s_namePickerDeleteColumn - s_namePickerCaseColumn;
    return erase ? NPC_Delete : NPC_Case;
}

NamePicker::NamePicker() : m_row(0), m_column(0), m_bTyped(false), m_caseFlipLength(-1) {}

bool NamePicker::IsShown() const
{
    return UsePadPrompts() && !m_bTyped;
}

int NamePicker::GetWidth()
{
    return s_namePickerColumns * s_namePickerCellWidth + 2 * s_namePickerMargin;
}

int NamePicker::GetHeight()
{
    // As DrawDialogFrame rounds it.
    return (s_namePickerRows * s_namePickerCellHeight + 2 * s_namePickerMargin + 15) / 16 * 16;
}

const char* NamePicker::GetLegend() const
{
    return IsShown() ? "<A> Select   <X> Delete   <Y> Shift   <START> Done   <B> Clear" : "<A> Done   <B> Clear";
}

// A word starts with a capital and goes on in small letters, unless Y turned that over for the next letter.
bool NamePicker::IsUpperCase(const char* name) const
{
    int length = (int)strlen(name);
    bool upper = length == 0 || name[length - 1] == ' ';
    return m_caseFlipLength == length ? !upper : upper;
}

int NamePicker::HandleKey(int key, const char* name)
{
    if (m_caseFlipLength != (int)strlen(name)) {
        // The letter it was turned over for has been typed (or deleted).
        m_caseFlipLength = -1;
    }
    if (key == 0) {
        return 0;
    }
    if (!WasRawInputFromGamepad()) {
        if (key < INPUT_KEY_VIRTUAL) {
            m_bTyped = true;
        }
        return key;
    }
    bool arrow = key == INPUT_KEY_VIRTUAL + VK_UP || key == INPUT_KEY_VIRTUAL + VK_DOWN
        || key == INPUT_KEY_VIRTUAL + VK_LEFT || key == INPUT_KEY_VIRTUAL + VK_RIGHT;
    if (m_bTyped) {
        if (!arrow && key != INPUT_KEY_GAMEPAD + GPAD_X && key != INPUT_KEY_GAMEPAD + GPAD_Y) {
            return key;
        }
        // The grid comes back; the press that brought it does nothing else.
        m_bTyped = false;
        PlayMenuSound(MNS_MouseOver);
        return 0;
    }
    if (!IsShown()) {
        return key;
    }
    char character;
    int firstColumn;
    int columns;
    int cell = GetNamePickerCell(m_row, m_column, &character, &firstColumn, &columns);
    if (arrow) {
        switch (key - INPUT_KEY_VIRTUAL) {
        case VK_UP:
            m_row = (m_row + s_namePickerRows - 1) % s_namePickerRows;
            break;
        case VK_DOWN:
            m_row = (m_row + 1) % s_namePickerRows;
            break;
        case VK_LEFT:
            m_column = (firstColumn + s_namePickerColumns - 1) % s_namePickerColumns;
            break;
        case VK_RIGHT:
            m_column = (firstColumn + columns) % s_namePickerColumns;
            break;
        }
        PlayMenuSound(MNS_MouseOver);
        return 0;
    }
    if (key == INPUT_KEY_GAMEPAD + GPAD_X) {
        return MI_Backspace;
    }
    if (key == INPUT_KEY_GAMEPAD + GPAD_START) {
        return MI_Enter;
    }
    if (key == INPUT_KEY_GAMEPAD + GPAD_Y || (key == MI_Enter && cell == NPC_Case)) {
        int length = (int)strlen(name);
        m_caseFlipLength = m_caseFlipLength == length ? -1 : length;
        PlayMenuSound(MNS_ButtonClick);
        return 0;
    }
    if (key != MI_Enter) {
        return key;
    }
    switch (cell) {
    case NPC_Character:
        if (character >= 'A' && character <= 'Z' && !IsUpperCase(name)) {
            character = (char)(character - 'A' + 'a');
        }
        return character;
    case NPC_Delete:
        return MI_Backspace;
    case NPC_Space:
        return ' ';
    }
    return MI_Enter;
}

void NamePicker::Draw(const char* name, int centreX, int top)
{
    if (!IsShown()) {
        return;
    }
    bool upper = IsUpperCase(name);
    int left = centreX - GetWidth() / 2;
    DrawDialogFrame(GetWidth(), GetHeight(), left, top);
    int gridX = left + s_namePickerMargin;
    int gridY = top + (GetHeight() - s_namePickerRows * s_namePickerCellHeight) / 2;
    for (int row = 0; row < s_namePickerRows; row++) {
        for (int column = 0; column < s_namePickerColumns;) {
            char character;
            int firstColumn;
            int columns;
            int cell = GetNamePickerCell(row, column, &character, &firstColumn, &columns);
            int x = gridX + firstColumn * s_namePickerCellWidth;
            int y = gridY + row * s_namePickerCellHeight;
            int width = columns * s_namePickerCellWidth;
            bool selected = row == m_row && m_column >= firstColumn && m_column < firstColumn + columns;
            if (selected) {
                DrawHudQuad(NULL, 0, 0, 0, 0, x + 1, y + 1, width - 2, s_namePickerCellHeight - 2, MENU_BAR_COLOUR, 0);
            }
            char label[2] = {character, '\0'};
            const char* text = label;
            int size = s_namePickerLabelSize;
            switch (cell) {
            case NPC_Character:
                if (character >= 'A' && character <= 'Z' && !upper) {
                    label[0] = (char)(character - 'A' + 'a');
                }
                size = s_namePickerTextSize;
                break;
            case NPC_Case:
                text = upper ? "abc" : "ABC";
                break;
            case NPC_Delete:
                text = "Delete";
                break;
            case NPC_Space:
                text = "Space";
                break;
            case NPC_Done:
                text = "Done";
                break;
            }
            g_hudTextSize = size;
            int textY = y + (s_namePickerCellHeight - (int)GetHudTextHeight(NULL, text)) / 2;
            DrawHudText(NULL, text, x + width / 2, textY, size, selected ? MENU_GOLD_COLOUR : s_namePickerColour,
                        HUD_ALIGN_CENTRED, -1, 0);
            column = firstColumn + columns;
        }
    }
}

#endif
