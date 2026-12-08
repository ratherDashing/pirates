#include "ui/PadGlyphs.h"

#ifdef PIRATES_MODERN

#include <NiAlphaProperty.h>
#include <NiNode.h>
#include <NiSourceTexture.h>
#include <NiTexturingProperty.h>
#include <NiTriStrips.h>
#include <NiVertexColorProperty.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "core/FileStream.h"
#include "game/GameGlobals.h"
#include "platform/Gamepad.h"
#include "render/Renderer.h"
#include "render/SceneModel.h"
#include "render/Widescreen.h"
#include "ui/FFont.h"

// The tags, by ePadButton.
static const char* const s_padButtonTags[PAD_BUTTON_COUNT] = {
    "<A>",  "<B>",  "<X>",    "<Y>",      "<LB>",     "<RB>",       "<LT>",       "<RT>",   "<LS>",    "<RS>",
    "<L3>", "<R3>", "<DPAD>", "<DPADUP>", "<DPADDOWN>", "<DPADLEFT>", "<DPADRIGHT>", "<BACK>", "<START>",
};

// The art's families (ePadArtFamily; generic pads draw the Xbox's).
static const int s_padArtFamilies = PAD_ART_FAMILY_COUNT;
static const char* const s_padArtPrefixes[s_padArtFamilies] = {"xbox", "ps", "nin", "deck"};
// Each family's picture of the button in that position. Nintendo's face buttons are labelled the other way about
// (its bottom button is B, its left Y). The Deck's are the Xbox's letters, its shoulders L1/R1 and L2/R2.
static const char* const s_padArtNames[s_padArtFamilies][PAD_BUTTON_COUNT] = {
    {"a", "b", "x", "y", "lb", "rb", "lt", "rt", "ls", "rs", "l3", "r3", "dpad", "dpad_up", "dpad_down", "dpad_left",
     "dpad_right", "view", "menu"},
    {"cross", "circle", "square", "triangle", "l1", "r1", "l2", "r2", "ls", "rs", "l3", "r3", "dpad", "dpad_up",
     "dpad_down", "dpad_left", "dpad_right", "create", "options"},
    {"b", "a", "y", "x", "l", "r", "zl", "zr", "ls", "rs", "l3", "r3", "dpad", "dpad_up", "dpad_down", "dpad_left",
     "dpad_right", "minus", "plus"},
    {"a", "b", "x", "y", "l1", "r1", "l2", "r2", "ls", "rs", "l3", "r3", "dpad", "dpad_up", "dpad_down", "dpad_left",
     "dpad_right", "view", "menu"},
};

// The glyph's size and room in a line, in line heights. The pictures have a halo of an eighth of their width around
// the button, so at 1.2 lines the button is as high as the font's own A/B/X/Y spheres, which fill the line; its room
// is the button's width, so the halo overlaps the spaces on either side.
static const float s_padGlyphLines = 1.2f;
static const float s_padGlyphAdvanceLines = 1.05f;
// Whether each glyph's picture is there, by family and button: 0 not looked for yet, 1 there, -1 missing.
static signed char s_padGlyphPresent[s_padArtFamilies][PAD_BUTTON_COUNT];

int ParsePadButtonTag(const char* text, unsigned int* length)
{
    if (text[0] != '<') {
        return -1;
    }
    const char* end = strchr(text + 1, '>');
    if (end == NULL) {
        return -1;
    }
    size_t tagLength = end - text + 1;
    for (int button = 0; button < PAD_BUTTON_COUNT; button++) {
        if (strlen(s_padButtonTags[button]) == tagLength && strncmp(text, s_padButtonTags[button], tagLength) == 0) {
            *length = (unsigned int)tagLength;
            return button;
        }
    }
    return -1;
}

const char* GetPadButtonTag(int button)
{
    return s_padButtonTags[button];
}

float GetPadGlyphAdvance(const FFont* font)
{
    return font->m_lineHeight * s_padGlyphAdvanceLines + font->m_spacing;
}

float GetPadGlyphSize(const FFont* font)
{
    return font->m_lineHeight * s_padGlyphLines;
}

int GetPadArtFamily()
{
    switch (GetActiveGamepadFamily()) {
    case PAD_FAMILY_PlayStation:
        return PAD_ART_PlayStation;
    case PAD_FAMILY_Nintendo:
        return PAD_ART_Nintendo;
    case PAD_FAMILY_Steam:
        return PAD_ART_Deck;
    default:
        return PAD_ART_Xbox;
    }
}

const char* GetPadArtPrefix()
{
    return s_padArtPrefixes[GetPadArtFamily()];
}

// The position on the pad of the button the game reads as this one. With a Nintendo pad read by its labels
// ([Modern] GamepadNintendoLayout, platform/Gamepad.h) the game's A is the pad's right button, its B the bottom one,
// and X and Y likewise the other's: the glyph and the controls page's anchor must be the button the player presses.
static int GetPadButtonPosition(int button)
{
    if (!IsGamepadReadByLabel()) {
        return button;
    }
    switch (button) {
    case PADB_A:
        return PADB_B;
    case PADB_B:
        return PADB_A;
    case PADB_X:
        return PADB_Y;
    case PADB_Y:
        return PADB_X;
    default:
        return button;
    }
}

const char* GetPadButtonArtName(int button)
{
    return s_padArtNames[GetPadArtFamily()][GetPadButtonPosition(button)];
}

NiTexture* LoadPadArt(const char* name)
{
    // A release file beside the exe, not in Assets, read by its path (as the WASD keypad's faces).
    char path[96];
    snprintf(path, sizeof(path), "pirates64_assets\\pad\\%s.tga", name);
    if (!DoesPathExist(path)) {
        return NULL;
    }
    // The glyphs are drawn at a fifth of their size and less: they need their mipmaps.
    NiTexture::FormatPrefs prefs;
    prefs.m_ePixelLayout = NiTexture::FormatPrefs::TRUE_COLOR_32;
    prefs.m_eMipMapped = NiTexture::FormatPrefs::YES;
    prefs.m_eAlphaFmt = NiTexture::FormatPrefs::SMOOTH;
    return LoadTexture(path, &prefs);
}

NiTexture* GetPadGlyphTexture(int button)
{
    if (button < 0 || button >= PAD_BUTTON_COUNT) {
        return NULL;
    }
    int family = GetPadArtFamily();
    button = GetPadButtonPosition(button);
    signed char& present = s_padGlyphPresent[family][button];
    if (present < 0) {
        return NULL;
    }
    char name[32];
    snprintf(name, sizeof(name), "%s_%s", s_padArtPrefixes[family], s_padArtNames[family][button]);
    NiTexture* texture = LoadPadArt(name);
    present = texture != NULL ? 1 : -1;
    return texture;
}

// A quad in the interface root's plane (x right, z up, the 640 x 480 HUD's centre at 0), drawn this frame over what
// was drawn before; corners bottom left, bottom right, top left, top right. DrawHudQuad's, with float corners.
static void DrawInterfaceQuad(NiTexture* texture, const float x[4], const float z[4], float u0, float v0, float u1,
                              float v1, const NiColorA& colour)
{
    float depth = NextHudModelDepth();
    NiPoint3* vertices = new NiPoint3[4];
    NiColorA* colors = new NiColorA[4];
    NiPoint2* texCoords = new NiPoint2[4];
    for (int i = 0; i < 4; i++) {
        vertices[i] = NiPoint3(x[i], -depth, z[i]);
        colors[i] = colour;
    }
    texCoords[0] = NiPoint2(u0, v1);
    texCoords[1] = NiPoint2(u1, v1);
    texCoords[2] = NiPoint2(u0, v0);
    texCoords[3] = NiPoint2(u1, v0);
    unsigned short* stripLengths = new unsigned short(4);
    unsigned short* stripIndices = new unsigned short[4];
    for (unsigned short i = 0; i < 4; i++) {
        stripIndices[i] = i;
    }
    NiTriStrips* quad = new NiTriStrips(4, vertices, NULL, colors, texCoords, 1, NiGeometryData::NBT_METHOD_NONE, 2, 1,
                                        stripLengths, stripIndices);
    if (texture != NULL) {
        NiTexturingProperty* texturing = new NiTexturingProperty;
        texturing->SetBaseTexture(texture);
        texturing->SetBaseFilterMode(NiTexturingProperty::FILTER_TRILERP_ALWAYS);
        quad->AttachProperty(texturing);
    }
    NiVertexColorProperty* vertexColor = new NiVertexColorProperty;
    vertexColor->SetLightingMode(NiVertexColorProperty::LIGHTING_E);
    vertexColor->SetSourceMode(NiVertexColorProperty::SOURCE_EMISSIVE);
    quad->AttachProperty(vertexColor);
    NiAlphaProperty* alpha = new NiAlphaProperty;
    alpha->SetTestRef(0);
    alpha->SetAlphaBlending(true);
    alpha->SetSrcBlendMode(NiAlphaProperty::ALPHA_SRCALPHA);
    alpha->SetDestBlendMode(NiAlphaProperty::ALPHA_INVSRCALPHA);
    alpha->SetAlphaTesting(true);
    alpha->SetTestMode(NiAlphaProperty::TEST_NOTEQUAL);
    alpha->SetNoSorter(false);
    quad->AttachProperty(alpha);
    static_cast<NiNode*>(g_spInterfaceRoot->GetAt(0))->AttachChild(quad, true);
}

void DrawHudQuadCorners(NiTexture* texture, const float x[4], const float y[4], float u0, float v0, float u1, float v1,
                        const NiColorA& colour)
{
    float planeX[4];
    float planeZ[4];
    for (int i = 0; i < 4; i++) {
        planeX[i] = x[i] + g_hudDrawShiftX - g_interfaceWidth * 0.5f;
        planeZ[i] = -(y[i] + g_hudDrawShiftY - g_interfaceHeight * 0.5f);
    }
    DrawInterfaceQuad(texture, planeX, planeZ, u0, v0, u1, v1, colour);
}

void DrawHudRect(NiTexture* texture, float x, float y, float width, float height, float u0, float v0, float u1,
                 float v1, const NiColorA& colour)
{
    const float cornerX[4] = {x, x + width, x, x + width};
    const float cornerY[4] = {y + height, y + height, y, y};
    DrawHudQuadCorners(texture, cornerX, cornerY, u0, v0, u1, v1, colour);
}

void DrawHudLine(float x0, float y0, float x1, float y1, float width, const NiColorA& colour)
{
    float dx = x1 - x0;
    float dy = y1 - y0;
    float length = sqrtf(dx * dx + dy * dy);
    if (length <= 0.0f) {
        return;
    }
    // Half the width across the line, turned from it as a rectangle's top edge is from its bottom one, so the quad
    // keeps DrawHudQuad's winding.
    float nx = dy / length * width * 0.5f;
    float ny = -dx / length * width * 0.5f;
    const float cornerX[4] = {x0 - nx, x1 - nx, x0 + nx, x1 + nx};
    const float cornerY[4] = {y0 - ny, y1 - ny, y0 + ny, y1 + ny};
    DrawHudQuadCorners(NULL, cornerX, cornerY, 0.0f, 0.0f, 1.0f, 1.0f, colour);
}

void DrawFontTextPadGlyphs(FFontText* text, const NiColorA& colour)
{
    if (text->m_padGlyphCount == 0 || text->m_spRoot == NULL) {
        return;
    }
    const NiPoint3& origin = text->m_spRoot->GetTranslate();
    float scale = text->m_spRoot->GetScale();
    float size = GetPadGlyphSize(text->m_font) * scale;
    NiColorA tint(1.0f, 1.0f, 1.0f, colour.a);
    if (colour.r == 0.0f && colour.g == 0.0f && colour.b == 0.0f) {
        tint = colour;
    }
    for (unsigned int i = 0; i < text->m_padGlyphCount; i++) {
        const FFontText::PadGlyph& glyph = text->m_padGlyphs[i];
        NiTexture* texture = GetPadGlyphTexture(glyph.button);
        if (texture == NULL) {
            continue;
        }
        float left = origin.x + glyph.left * scale;
        float top = origin.z + glyph.top * scale;
        const float x[4] = {left, left + size, left, left + size};
        const float z[4] = {top - size, top - size, top, top};
        DrawInterfaceQuad(texture, x, z, 0.0f, 0.0f, 1.0f, 1.0f, tint);
    }
}

bool UsePadPrompts()
{
    return g_bGamepadEnabled && IsLastInputGamepad();
}

#endif
