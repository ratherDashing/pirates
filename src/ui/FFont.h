#ifndef UI_FFONT_H
#define UI_FFONT_H

#include <NiAlphaProperty.h>
#include <NiAVObject.h>
#include <NiColor.h>
#include <NiGeometryGroupManager.h>
#include <NiObject.h>
#include <NiPoint3.h>
#include <NiTMap.h>
#include <NiSourceTexture.h>
#include <NiTexture.h>
#include <NiTexturingProperty.h>
#include <NiTriShape.h>
#include <NiTriShapeDynamicData.h>
#include <NiVertexColorProperty.h>

#include "core/String.h"
#include "game/GameTypes.h"

class FFontText;

// One character of a font: where it is in the font's texture and how it is placed. Sizes are in texture pixels.
struct FontGlyph {
    float u;           // left edge in the texture, 0..1
    float v;           // top edge in the texture, 0..1
    float width;
    float uWidth;      // the width in texture units
    float baseline;    // the glyph's top above the line's: from the yellow marker pixel, counted from the row's bottom
    float overhang;    // taken off the advance: from the magenta-green marker pixel
};
typedef char _check_size_FontGlyph[sizeof(FontGlyph) == 24 ? 1 : -1];

typedef NiTMap<unsigned short, FontGlyph*> FontGlyphMap;

// Hash slots of a font's glyph map.
const unsigned int FONT_GLYPH_HASH_SIZE = 256;

// A text's layout flags (FFontText::m_flags): one horizontal alignment, FTF_MIDDLE, and the blend.
enum eFontTextFlags {
    FTF_LEFT = 1,         // starts at the position
    FTF_RIGHT = 2,        // ends at it
    FTF_CENTRED = 4,
    FTF_MIDDLE = 8,       // the block of lines centred on it vertically
    FTF_ADDITIVE = 0x10,  // drawn with the font's second alpha property (source alpha, one)
};

// A bitmap font: a texture of glyphs (.dds or .tga) and a .fnt that says where each character is in it. Every font
// is on a list (g_pFontList) from its construction to its destruction.
class FFont {
public:
    FFont();
    ~FFont();

    // Loads the .fnt (looked for in the asset search directories when the path has no directory) and its texture
    // (the same name with .dds, else .tga).
    void Load(const char* path);
    // Builds the font from an image: the glyphs of chars, left to right and row by row, between magenta (0xff00ff)
    // separator columns and rows. save writes the .fnt next to it.
    void CreateFromImage(const char* imagePath, const wchar_t* chars, bool save);
    // Draws the font's texts through a new dynamic geometry group.
    void CreateGeometryGroup() {
        m_pkGeometryGroup = NiGeometryGroupManager::GetManager()->CreateGroup(NiGeometryGroupManager::DYNAMIC);
    }
    // Whether the font was loaded from name, by the whole path or by the file name alone.
    bool IsNamed(const char* name) const;

    // The glyph of a character, NULL if the font has none.
    FontGlyph* GetGlyph(char c) {
        FontGlyph* glyph = NULL;
        m_glyphMap->GetAt((unsigned char)c, glyph);
        return glyph;
    }
    // A <COLOR:r,g,b,a> or <REVERTCOLOR> tag at text[pos]: its length (0 if it is not one). Unless measureOnly,
    // sets the colour the text goes on in.
    unsigned int ParseMarkup(const char* text, unsigned int pos, bool measureOnly);
    // The characters of text that make glyphs (not spaces, line breaks or tags).
    unsigned int CountGlyphs(const char* text);
    String VisibleCharacters(const char* text);

    void ReadGlyphs(const wchar_t* chars, bool save);
    void SaveFnt(const char* path, const wchar_t* chars);

    char* m_path;                   // the file name it was loaded or created from, without the directory
    float m_lineHeight;             // in texture pixels
    unsigned int m_textureWidth;
    unsigned int m_textureHeight;
    // Added to every glyph's advance, in texture pixels; 1 as loaded (sailing/FleetAndLandmarks sets 2.5).
    float m_spacing;
    NiColorA m_defaultColor;        // CreateFontText's colour when it is given (-1, -1, -1, -1)
    NiColorA m_textColor;           // the colour of the text being built; <REVERTCOLOR> goes back to it
    NiColorA m_markupColor;         // the colour of the glyphs being added
    FontGlyphMap* m_glyphMap;       // character -> m_glyphs entry
    FontGlyph* m_glyphs;            // a glyph per character, then the space
    NiSourceTexturePtr m_spTexture;
    NiTexturingPropertyPtr m_spTexturing;
    NiVertexColorPropertyPtr m_spVertexColor;
    NiAlphaPropertyPtr m_spAlpha[2];  // blended; additive (FTF_ADDITIVE)
    FFont* m_pNext;                 // g_pFontList
    NiGeometryGroup* m_pkGeometryGroup;  // CreateGeometryGroup's, or NULL
};

// A text built in an FFont: quads of its glyphs in a dynamic tri shape (m_spRoot), in the plane y = 0 (x right,
// z up) with the first line's top at z = 0. CreateFontText makes one; the HUD and world text functions place it.
class FFontText {
public:
    FFontText(FFont* font, int flags, NiColorA colour);
    ~FFontText();

    // The text after the last one, in the same line, from where it ended.
    void Append(const char* text, NiColorA colour);
    // Replaces the text, keeping where the shape is in its parent.
    void SetText(const char* text);
    // The colour of the whole text: the glyphs in the old colour get the new one.
    void SetColor(NiColorA colour);
    // The colour of one glyph's quad.
    void SetQuadColor(unsigned int quad, NiColorA colour);

    // Room for count more glyphs (append) or count in all.
    void Reserve(unsigned int count, bool append);
    // A glyph's quad: its top-left corner (left, top) and size, the same in the texture.
    void AddQuad(float top, float left, float width, float height, float v, float u, float uWidth, float vHeight,
                 NiColorA colour);
    // Makes or refreshes the tri shape from the quads.
    void UpdateGeometry();

    FFont* m_font;
    int m_flags;                    // eFontTextFlags
    NiColorA m_color;
    unsigned int m_quadCount;       // reserved for the text
    unsigned int m_quadsUsed;
    unsigned int m_quadCapacity;
    NiPoint3* m_positions;          // four per quad
    NiPoint2* m_texCoords;
    NiColorA* m_colors;
    unsigned short* m_triangles;    // six per quad
    NiTriShapePtr m_spRoot;
    NiTriShapeDynamicDataPtr m_spData;
    float m_lineTop;                // the line being built
    int m_trailingSpaces;           // spaces at the end so far: an appended text starts after them
#ifdef PIRATES_MODERN
    // The pad buttons' glyphs in the text (ui/PadGlyphs.h), drawn by DrawHudText: each one's top left in the
    // text's space, in the font's texture pixels as the quads.
    struct PadGlyph {
        float left;
        float top;
        int button;
    };
    // The longest legends (the sailing and land battle lines beside the keypad) have nine; at eight, Start's was left
    // out.
    enum { MAX_PAD_GLYPHS = 16 };
    // Leaves the room of the button's glyph at x in the line being built; the x after it.
    float AddPadGlyph(int button, float x);
    PadGlyph m_padGlyphs[MAX_PAD_GLYPHS];
    unsigned int m_padGlyphCount;
#endif
};

// Makes the .fnt files of the game's fonts from their .tga images (InitEngine, under g_bCreateFNT).
void CreateFontFiles();

// Builds text into out: from position (append) or, for a new text, laid out about the shape's origin which is then
// moved to position.
void BuildFontText(FFont* font, NiPoint3 position, const char* text, int flags, FFontText* out, bool append,
                   NiColorA colour);
// A new text in the font at position (in the space of the node it is attached to) in the colour; flags as
// eFontTextFlags (render/HudDraw.h's eHudTextAlign are the horizontal ones).
FFontText* CreateFontText(FFont* font, NiPoint3 position, const char* text, int flags, NiColorA colour);
// Word-wraps the text at width (in texture pixels) into out; the height of the lines it made.
float WrapText(FFont* font, float width, const char* text, char* out);
// The width of the text's widest line (of the first line only if firstLineOnly), in texture pixels.
float MeasureText(FFont* font, const char* text, bool firstLineOnly);
// The height of the text in the font: a line per line break.
float MeasureTextHeight(const char* text, FFont* font);

#endif
