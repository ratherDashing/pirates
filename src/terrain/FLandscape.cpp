#include "terrain/FLandscape.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <NiImageConverter.h>
#include <NiMessageBox.h>
#include <NiPixelData.h>
#include <NiTexturingProperty.h>

#include "core/MathUtil.h"
#include "core/Profiler.h"
#include "core/Remarks.h"
#include "game/GameGlobals.h"
#include "render/Renderer.h"
#include "terrain/FLandscapeCells.h"

FFileLoaderFactory* g_pLandscapeLoaderFactory;

static const char* s_landscapeRemarkGroup = "Landscape";
// Registered when the program starts, as the original's static initialiser does (the id is not used).
static const char* s_landscapeRemarkGroupId = RegisterRemarkGroup(s_landscapeRemarkGroup);
// GetHeight's answer while the landscape has no node, in height steps: below any sample.
#define LANDSCAPE_HEIGHT_WITHOUT_NODE -256.0f
// InterpolateHeight: a sample square's next row is the one below it unless that is past the last row.
#define LANDSCAPE_NEXT_ROW_MARGIN 1.5f

bool OutputLandscapeRemarksF(int level, const char* format, ...) {
    if (!g_bOutputRemarks || (level != RL_Always && g_remarkLevels == 0)) {
        return false;
    }
    va_list args;
    va_start(args, format);
    return OutputRemarksVF(s_landscapeRemarkGroup, level, format, args);
}

FLandscape::FLandscape()
{
    m_spNode = NULL;
    m_cells = NULL;
    m_name[0] = '\0';
    m_heights = NULL;
    m_terrainMap = NULL;
    m_normals = NULL;
    m_blendMap = NULL;
    m_pSurfaceTypes = NULL;
    m_pShadow = NULL;
    m_width = 0;
    m_height = 0;
    m_cellsX = 0;
    m_cellsY = 0;
    m_cellWidth = 0;
    m_cellHeight = 0;
    m_scaleX = 0.0f;
    m_scaleY = 0.0f;
    m_scaleZ = 0.0f;
    m_textureScaleX = 1.0f;
    m_textureScaleY = 1.0f;
    m_textureOffsetX = 0.0f;
    m_textureOffsetY = 0.0f;
    m_bLoaded = false;
    m_bDirect = false;
    m_bBatchCells = false;
    m_bShadowsEnabled = false;
    m_bUnscaledTexCoords = false;
    m_bDiagonalsByHeight = false;
    m_pRenderMode = NULL;
    m_bCloneCellTextures = true;
}

void FLandscape::SetScaleZ(float scale)
{
    m_scaleZ = scale;
}

bool FLandscape::SetTextureScaleX(float scale, bool unscaledTexCoords)
{
    m_textureOffsetX = (float)fmod((double)(scale / m_textureScaleX * m_textureOffsetX), 1.0);
    m_textureScaleX = scale;
    m_bUnscaledTexCoords = unscaledTexCoords;
    return m_cellsY == 0 && m_cellsX == 0;
}

bool FLandscape::SetTextureScaleY(float scale, bool unscaledTexCoords)
{
    m_textureOffsetY = (float)fmod((double)(scale / m_textureScaleY * m_textureOffsetY), 1.0);
    m_textureScaleY = scale;
    m_bUnscaledTexCoords = unscaledTexCoords;
    return m_cellsY == 0 && m_cellsX == 0;
}

void FLandscape::SetTextureOffsetX(float offset)
{
    m_textureOffsetX = (float)fmod((double)(offset * m_textureScaleX), 1.0);
}

void FLandscape::SetTextureOffsetY(float offset)
{
    m_textureOffsetY = (float)fmod((double)(offset * m_textureScaleY), 1.0);
}

static inline const char* MakeSurfaceTypesPath(char* path, const char* blendMap) {
    sprintf(path, "%s.BHI", blendMap);
    return path;
}

int FLandscape::InitLandscape(const char* heightMap, const char* terrainMap, const char* normalMap,
                              const char* blendMap, float scaleX, float scaleY, float scaleZ, unsigned int cellWidth,
                              unsigned int cellHeight, unsigned int* cellsX, unsigned int* cellsY, int renderMode,
                              int meshType, bool direct, bool batchCells)
{
    char path[256];
    m_meshType = meshType;
    m_scaleX = scaleX;
    m_scaleY = scaleY;
    m_scaleZ = scaleZ;
    m_cellWidth = cellWidth;
    m_renderModeId = renderMode;
    m_cellHeight = cellHeight;
    m_bDirect = direct;
    m_bBatchCells = batchCells;
    m_spNode = new NiNode;
    m_pSurfaceTypes = new LandscapeSurfaceTypeMap(MakeSurfaceTypesPath(path, blendMap));
    if (m_pRenderMode == NULL) {
        switch (renderMode) {
        case LRM_FixedFunction:
            m_pRenderMode = GetFixedFunctionRenderMode();
            break;
        case LRM_VertexChannels:
            m_pRenderMode = GetVertexChannelRenderMode();
            break;
        case LRM_Shader:
            m_pRenderMode = GetShaderRenderMode();
            break;
        case LRM_BlendTexture:
            m_pRenderMode = GetBlendTextureRenderMode();
            break;
        }
    }
    m_bLoaded = false;
    if (direct) {
        int result = LoadFileData(heightMap, terrainMap, normalMap, blendMap);
        if (result != LE_OK) {
            return result;
        }
        UpdateCellCounts();
    } else {
        int result = ReadMapInfo(heightMap);
        if (result != LE_OK) {
            return result;
        }
        if (g_pBackgroundLoader == NULL) {
            g_pBackgroundLoader = FLandscapeStreamController::GetStreamController();
        }
        g_pBackgroundLoader->AddFile(this, LF_HeightMap, heightMap);
        g_pBackgroundLoader->AddFile(this, LF_NormalMap, normalMap);
        g_pBackgroundLoader->AddFile(this, LF_BlendMap, blendMap);
    }
    if (m_name[0] == '\0') {
        strcpy(path, heightMap);
        char* name = strtok(path, ".");
        if (strrchr(name, '\\') != NULL) {
            name = strrchr(name, '\\') + 1;
        }
        SetName(name);
    }
    *cellsX = m_cellsX;
    *cellsY = m_cellsY;
    return LE_OK;
}

int FLandscape::Shutdown()
{
    if (m_cells != NULL) {
        for (unsigned int i = 0; i < m_cellsX; i++) {
            for (unsigned int j = 0; j < m_cellsY; j++) {
                FLandscapeCell* cell = m_cells[i][j];
                if (cell != NULL) {
                    UnloadCell(cell->m_x / (m_cellWidth - 1), cell->m_y / (m_cellHeight - 1));
                }
            }
            if (m_cells[i] != NULL) {
                delete[] m_cells[i];
                m_cells[i] = NULL;
            }
        }
        if (m_cells != NULL) {
            delete[] m_cells;
            m_cells = NULL;
        }
    }
    if (m_spNode != NULL) {
        m_spNode->DetachParent();
        m_spNode = NULL;
    }
    if (!m_bDirect) {
        if (m_terrainMap != NULL) {
            g_pBackgroundLoader->DestroyBuffer(m_terrainMap);
        }
        if (m_heights != NULL) {
            g_pBackgroundLoader->DestroyBuffer(m_heights);
        }
        if (m_normals != NULL) {
            g_pBackgroundLoader->DestroyBuffer(m_normals);
        }
        if (m_blendMap != NULL) {
            g_pBackgroundLoader->DestroyBuffer(m_blendMap);
        }
    } else {
        if (m_terrainMap != NULL) {
            delete[] m_terrainMap;
            m_terrainMap = NULL;
        }
        if (m_heights != NULL) {
            delete[] m_heights;
            m_heights = NULL;
        }
        if (m_normals != NULL) {
            delete[] m_normals;
            m_normals = NULL;
        }
        if (m_blendMap != NULL) {
            delete[] m_blendMap;
            m_blendMap = NULL;
        }
    }
    if (m_pSurfaceTypes != NULL) {
        delete m_pSurfaceTypes;
        m_pSurfaceTypes = NULL;
    }
    if (m_pShadow != NULL) {
        delete m_pShadow;
        m_pShadow = NULL;
    }
    return 0;
}

int ShutdownLandscapes()
{
    DestroyLandscapeCellGlobals();
    FreeLandscapeObjects();
    if (g_pLandscapeLoaderFactory != NULL) {
        delete g_pLandscapeLoaderFactory;
        g_pLandscapeLoaderFactory = NULL;
    }
    for (NiTexturingPropertyPtr* texture = g_landscapeTextures; texture < g_landscapeTextures + LANDSCAPE_TEXTURE_COUNT;
         texture++) {
        *texture = NULL;
    }
    return 0;
}

FFileLoaderFactory* InitLandscapes()
{
    for (unsigned int i = 0; i < LANDSCAPE_TEXTURE_COUNT; i++) {
        g_landscapeTextures[i] = NULL;
    }
    if (g_pLandscapeLoaderFactory == NULL) {
        g_pLandscapeLoaderFactory = new FFileLoaderFactory;
    }
    return g_pLandscapeLoaderFactory;
}

void FLandscape::UpdateCellTextures()
{
    if (m_cells == NULL) {
        return;
    }
    for (unsigned int i = 0; i < m_cellsX; i++) {
        for (unsigned int j = 0; j < m_cellsY; j++) {
            for (int type = 0; type < LANDSCAPE_TEXTURE_COUNT; type++) {
                if (m_cells[i][j] != NULL && g_landscapeTextures[type] != NULL) {
                    m_cells[i][j]->SetTexture(type, g_landscapeTextures[type]->GetBaseTexture());
                }
            }
        }
    }
    m_spNode->UpdateProperties();
}

int LoadLandscapeTexture(const char* path, int id)
{
    if (g_landscapeTextures[id] == NULL) {
        g_landscapeTextures[id] = new NiTexturingProperty;
        NiTexturingProperty* property = g_landscapeTextures[id];
        NiTexturingProperty::Map* map = property->GetBaseMap();
        if (map == NULL) {
            map = new NiTexturingProperty::Map;
            property->SetBaseMap(map);
        }
        map->SetFilterMode(NiTexturingProperty::FILTER_TRILERP);
        g_landscapeTextures[id]->SetName(path);
    }
    NiTexture::FormatPrefs prefs;
    NiTexture::FormatPrefs* formatPrefs = NULL;
    if (_stricmp(path + strlen(path) - 4, ".dds") == 0) {
        prefs.m_ePixelLayout = NiTexture::FormatPrefs::COMPRESSED;
        prefs.m_eMipMapped = NiTexture::FormatPrefs::YES;
        prefs.m_eAlphaFmt = NiTexture::FormatPrefs::NONE;
        formatPrefs = &prefs;
    }
    NiTexturePtr spTexture = LoadTexture(path, formatPrefs);
    g_landscapeTextures[id]->SetBaseTexture(spTexture);
    return 0;
}

int SetLandscapeTexture(unsigned char id, NiTexture* texture)
{
    if (g_landscapeTextures[id] == NULL) {
        g_landscapeTextures[id] = new NiTexturingProperty;
        NiTexturingProperty* property = g_landscapeTextures[id];
        NiTexturingProperty::Map* map = property->GetBaseMap();
        if (map == NULL) {
            map = new NiTexturingProperty::Map;
            property->SetBaseMap(map);
        }
        map->SetFilterMode(NiTexturingProperty::FILTER_TRILERP);
    }
    g_landscapeTextures[id]->SetBaseTexture(texture);
    return 0;
}

int FLandscape::SetShadowMap(const char* path, int resolution)
{
    LandscapeShadowMap* shadow = new LandscapeShadowMap(this, resolution);
    if (m_pShadow != NULL) {
        delete m_pShadow;
        m_pShadow = NULL;
    }
    m_pShadow = shadow;
    if (m_bDirect) {
        shadow->Load(path);
        EnableShadows(true);
        return 0;
    }
    g_pBackgroundLoader->AddFile(this, LF_ShadowMap, path);
    EnableShadows(true);
    return 0;
}

void FLandscape::EnableShadows(bool enable)
{
    m_bShadowsEnabled = enable;
    if (m_cells == NULL) {
        return;
    }
    for (unsigned int i = 0; i < m_cellsX; i++) {
        for (unsigned int j = 0; j < m_cellsY; j++) {
            if (m_cells[i][j] != NULL) {
                if (enable) {
                    m_cells[i][j]->SetShadow(m_pShadow);
                } else {
                    m_cells[i][j]->SetShadow(NULL);
                }
            }
        }
    }
}

int FLandscape::ReadMapInfo(const char* heightMap)
{
    NiPixelFormat format;
    bool mipmap;
    unsigned int width;
    unsigned int height;
    if (!NiImageConverter::GetImageConverter()->ReadImageFileInfo(heightMap, format, mipmap, width, height)) {
        return LE_NO_MAP_INFO;
    }
    m_width = width;
    m_height = height;
    UpdateCellCounts();
    return LE_OK;
}

int FLandscape::LoadFileData(const char* heightMap, const char* terrainMap, const char* normalMap,
                             const char* blendMap)
{
    static ProfileRecord s_record("FLandscape::LoadFileData");
    Profiler::Get()->Begin(&s_record);
    NiImageConverter* converter = NiImageConverter::GetImageConverter();
    unsigned char** maps[4] = {&m_heights, &m_terrainMap, &m_normals, &m_blendMap};
    const char* paths[4] = {heightMap, terrainMap, normalMap, blendMap};
    bool failed = false;
    NiPixelDataPtr spPixels;
    for (int i = 0; i < 4; i++) {
        spPixels = converter->ReadImageFile(paths[i], NULL);
        if (spPixels != NULL) {
            *maps[i] = new unsigned char[spPixels->GetSizeInBytes()];
            memcpy(*maps[i], spPixels->GetPixels(), spPixels->GetSizeInBytes());
        } else {
            char text[512];
            sprintf(text, "Could not load terrain file: %s\n", paths[i]);
            NiMessageBox("Error loading file!", text);
            failed = true;
        }
    }
#ifdef PIRATES_BUGFIX
    // The original reads the sizes from the last map's pixels, which are NULL when the blend map did not load.
    if (spPixels != NULL) {
        m_width = spPixels->GetWidth();
        m_height = spPixels->GetHeight();
    }
#else
    m_width = spPixels->GetWidth();
    m_height = spPixels->GetHeight();
#endif
    if (failed) {
        m_bLoaded = false;
        spPixels = NULL;
        Profiler::Get()->End(&s_record);
        return LE_MAP_NOT_LOADED;
    }
    m_bLoaded = true;
    spPixels = NULL;
    Profiler::Get()->End(&s_record);
    return LE_OK;
}

int FLandscape::AllocateTerrainCells()
{
    static ProfileRecord s_record("FLandscape::AllocateTerrainCells");
    Profiler::Get()->Begin(&s_record);
    m_cells = new FLandscapeCell**[m_cellsX];
    for (unsigned int i = 0; i < m_cellsX; i++) {
        m_cells[i] = new FLandscapeCell*[m_cellsY];
        for (unsigned int j = 0; j < m_cellsY; j++) {
            m_cells[i][j] = NULL;
        }
    }
    Profiler::Get()->End(&s_record);
    return 0;
}

int FLandscape::DeleteCells()
{
    if (m_cells != NULL) {
        for (unsigned int i = 0; i < m_cellsX; i++) {
            for (unsigned int j = 0; j < m_cellsY; j++) {
                FLandscapeCell* cell = m_cells[i][j];
                if (cell != NULL) {
                    UnloadCell(cell->m_x / (m_cellWidth - 1), cell->m_y / (m_cellHeight - 1));
                    OutputLandscapeRemarksF(RL_Info, "[%s:%d] deleting still allocated terrain cell at %d,%d",
                                            ".\\FLandscape.cpp", 922, i, j);
                }
            }
            if (m_cells[i] != NULL) {
                delete[] m_cells[i];
                m_cells[i] = NULL;
            }
        }
        if (m_cells != NULL) {
            delete[] m_cells;
            m_cells = NULL;
        }
    }
    return 0;
}

int FLandscape::OnContextLoaded()
{
    if (m_bLoaded) {
        return 0;
    }
    for (int file = 0; file < LF_COUNT; file++) {
        switch (file) {
        case LF_HeightMap:
            g_pBackgroundLoader->CopyBuffer(this, LF_HeightMap, &m_heights);
            break;
        case LF_NormalMap:
            g_pBackgroundLoader->CopyBuffer(this, LF_NormalMap, &m_normals);
            break;
        case LF_BlendMap:
            g_pBackgroundLoader->CopyBuffer(this, LF_BlendMap, &m_blendMap);
            break;
        case LF_ShadowMap:
            if (m_pShadow != NULL) {
                unsigned char* pixels = m_pShadow->GetPixels();
                g_pBackgroundLoader->CopyBuffer(this, LF_ShadowMap, &pixels);
                m_pShadow->SetPalette(
                    static_cast<FBMPLoader*>(g_pBackgroundLoader->GetLoader(this, LF_ShadowMap))->GetPalette());
            }
            break;
        }
    }
    m_bLoaded = true;
    AttachModels();
    g_pBackgroundLoader->DestroyLoaders(this);
    return 0;
}

int FLandscape::UnloadMaps()
{
    if (m_bLoaded) {
        DetachModels();
        if (!m_bDirect) {
            g_pBackgroundLoader->DestroyBuffer(m_heights);
            if (m_terrainMap != NULL) {
                g_pBackgroundLoader->DestroyBuffer(m_terrainMap);
            }
            g_pBackgroundLoader->DestroyBuffer(m_normals);
            g_pBackgroundLoader->DestroyBuffer(m_blendMap);
        } else {
            if (m_heights != NULL) {
                delete[] m_heights;
                m_heights = NULL;
            }
            if (m_terrainMap != NULL) {
                delete[] m_terrainMap;
                m_terrainMap = NULL;
            }
            if (m_normals != NULL) {
                delete[] m_normals;
                m_normals = NULL;
            }
            if (m_blendMap != NULL) {
                delete[] m_blendMap;
                m_blendMap = NULL;
            }
        }
        for (unsigned int i = 0; i < m_spNode->GetArrayCount(); i++) {
            m_spNode->DetachChildAt(i);
        }
        m_spNode->Update(0.0f);
        if (m_pShadow != NULL) {
            m_pShadow->Unload();
        }
        DeleteCells();
    }
    m_bLoaded = false;
    return 0;
}

int FLandscape::UnloadCell(unsigned int column, unsigned int row)
{
    if (column >= m_cellsX || row >= m_cellsY) {
        return LE_CELL_OUT_OF_RANGE;
    }
    if (m_cells == NULL || m_cells[column][row] == NULL) {
        return LE_NO_CELL;
    }
    OnCellUnloading(m_cells[column][row]);
    if (m_spNode != NULL) {
        m_spNode->DetachChild(m_cells[column][row]->GetNode());
    }
    if (m_cells[column][row] != NULL) {
        delete m_cells[column][row];
        m_cells[column][row] = NULL;
    }
    if (m_pShadow != NULL) {
        m_pShadow->ReleaseCellTexture(column, row);
    }
    return 0;
}

FLandscapeCell* FLandscape::LoadCell(unsigned int column, unsigned int row)
{
    unsigned int width = m_width - (m_cellWidth - 1) * column;
    if (width > m_cellWidth) {
        width = m_cellWidth;
    }
    unsigned int height = m_height - (m_cellHeight - 1) * row;
    if (height > m_cellHeight) {
        height = m_cellHeight;
    }
    FLandscapeCell* cell = CreateCell(column, row, width, height);
    if (cell != NULL && m_bDirect) {
        m_cells[column][row] = cell;
        if (cell->GetNode() != NULL) {
            AttachCell(column, row);
        }
    }
    return cell;
}

FLandscapeCell* FLandscape::CreateCell(unsigned int column, unsigned int row, unsigned int width,
                                       unsigned int height)
{
    static ProfileRecord s_record("FLandscape::CreateCell");
    Profiler::Get()->Begin(&s_record);
    FLandscapeCell* cell =
        m_pRenderMode->CreateCell(this, width, height, (m_cellWidth - 1) * column, (m_cellHeight - 1) * row);
    if (cell->Build(m_heights, m_terrainMap, m_normals, GetBlendMap(), g_landscapeTextures) == 0) {
        cell->GetNode()->SetTranslate(NiPoint3((float)(m_cellWidth - 1) * m_scaleX * (float)column,
                                               -((float)(m_cellHeight - 1) * m_scaleY * (float)row), 0.0f));
        if (m_pShadow != NULL) {
            cell->SetShadow(m_pShadow);
        }
    } else {
        cell->GetNode()->SetTranslate(NiPoint3((float)(m_cellWidth - 1) * m_scaleX * (float)column,
                                               -((float)(m_cellHeight - 1) * m_scaleY * (float)row), 0.0f));
    }
    Profiler::Get()->End(&s_record);
    return cell;
}

void FLandscape::AttachCell(unsigned int column, unsigned int row)
{
    static ProfileRecord s_record("FLandscape::AttachCell");
    Profiler::Get()->Begin(&s_record);
    NiNode* node = m_cells[column][row]->GetNode();
    m_spNode->AttachChild(node, true);
    node->UpdateProperties();
    node->UpdateEffects();
    node->Update(0.0f);
    Profiler::Get()->End(&s_record);
}

bool FLandscape::WorldToCell(float x, float y, int* column, int* row)
{
    float columns = (float)(m_width - 1);
    float width = columns * m_scaleX;
    float rows = (float)(m_height - 1);
    float height = rows * m_scaleY;
    const NiPoint3& origin = m_spNode->GetWorldTranslate();
    x -= origin.x;
    y -= origin.y;
    if (x >= 0.0f && x <= width && y <= 0.0f && -height <= y) {
        *column = (int)(x / width * columns);
        *row = (int)(-(y / height) * rows);
        return true;
    }
    *row = 0;
    *column = 0;
    return false;
}

float FLandscape::GetHeight(const NiPoint3& position, NiPoint3* normal)
{
    if (!m_bLoaded) {
        return 0.0f;
    }
    NiPoint3 local = position;
    if (m_spNode != NULL) {
        const NiPoint3& origin = m_spNode->GetWorldTranslate();
        local.x -= origin.x;
        local.y -= origin.y;
        return InterpolateHeight(local, m_width, m_height, m_heights, m_scaleX, m_scaleY, m_scaleZ,
                                 LANDSCAPE_DIAGONALS_ALTERNATING, normal);
    }
    return m_scaleZ * LANDSCAPE_HEIGHT_WITHOUT_NODE;
}

// The fraction of value; its whole part goes to *whole.
static float SplitFloat(float value, float* whole)
{
    double wholePart;
    double fraction = modf(value, &wholePart);
    *whole = (float)wholePart;
    return (float)fraction;
}

float FLandscape::InterpolateHeight(const NiPoint3& position, unsigned int width, unsigned int height,
                                    const unsigned char* heights, float scaleX, float scaleY, float scaleZ,
                                    int diagonals, NiPoint3* normal)
{
    NiPoint3 point = position;
    float bottom = (float)(height - 1) * scaleY;
    if (point.x < 0.0f || (float)(width - 1) * scaleX < point.x || -bottom > point.y || point.y > 0.0f) {
        return 0.0f;
    }
    float column = point.x / scaleX;
    float row = -(point.y / scaleY);
    // The triangle's corners in samples: p0 and p1 share an edge with the square's corner p2.
    float x0;
    float y0;
    float x1;
    float y1;
    float x2;
    float y2;
    switch (diagonals) {
    case LANDSCAPE_DIAGONALS_ALTERNATING:
    case 2:
        if ((((int)row ^ (int)column) & 1) == 0) {
            float whole;
            if (SplitFloat(row, &whole) + SplitFloat(column, &whole) > 1.0f) {
                x0 = floorf(column) + 1.0f;
                y0 = floorf(row);
                y1 = y0 + ((float)height > y0 + LANDSCAPE_NEXT_ROW_MARGIN ? 1.0f : -1.0f);
                x1 = x0;
                y2 = y1;
                x2 = x0 - 1.0f;
            } else {
                x0 = floorf(column) + 1.0f;
                y0 = floorf(row);
                x1 = x0 - 1.0f;
                y1 = y0;
                x2 = x1;
                y2 = y0 + ((float)height > y0 + LANDSCAPE_NEXT_ROW_MARGIN ? 1.0f : -1.0f);
            }
            break;
        }
        // the odd squares are cut the other way
    case LANDSCAPE_DIAGONALS_ONE_WAY: {
        double wholeColumn;
        double wholeRow;
        float columnFraction = (float)modf(column, &wholeColumn);
        if (columnFraction - modf(row, &wholeRow) < 0.0) {
            x0 = (float)floor(column);
            y0 = (float)floor(row);
            x1 = x0 + 1.0f;
            y1 = y0 + ((float)height > y0 + LANDSCAPE_NEXT_ROW_MARGIN ? 1.0f : -1.0f);
            x2 = x0;
            y2 = y1;
        } else {
            x0 = (float)floor(column) + 1.0f;
            y0 = (float)floor(row);
            x1 = x0 - 1.0f;
            y1 = y0;
            x2 = x0;
            y2 = y0 + ((float)height > y0 + LANDSCAPE_NEXT_ROW_MARGIN ? 1.0f : -1.0f);
        }
        break;
    }
    }
    float z0 = heights[(int)y0 * width + (int)x0] * scaleZ;
    float z1 = heights[(int)y1 * width + (int)x1] * scaleZ;
    float z2 = heights[(int)y2 * width + (int)x2] * scaleZ;
    x0 *= scaleX;
    x1 *= scaleX;
    x2 *= scaleX;
    y0 *= scaleY;
    y1 *= scaleY;
    y2 *= scaleY;
    point.y = -point.y;
    NiPoint3 edge0(x0 - x1, y0 - y1, z0 - z1);
    NiPoint3 edge1(x1 - x2, y1 - y2, z1 - z2);
    NiPoint3 up = edge0.UnitCross(edge1);
    float result = ((x2 - point.x) * up.x + (y2 - point.y) * up.y + (z2 - point.z) * up.z) /
                       (up * NiPoint3(0.0f, 0.0f, 1.0f)) +
                   point.z;
    if (normal != NULL) {
        if (up.z < 0.0f) {
            up = -up;
        }
        *normal = NiPoint3(up.x, -up.y, up.z);
    }
    return result;
}

bool FLandscape::GetTerrainCode(const NiPoint3& position, unsigned int* code)
{
    if (m_spNode == NULL) {
        return false;
    }
    const NiPoint3& origin = m_spNode->GetWorldTranslate();
    float x = position.x - origin.x;
    float y = position.y - origin.y;
    float height = (float)(m_height - 1) * m_scaleY;
    if (x >= 0.0f && (float)(m_width - 1) * m_scaleX >= x && -height <= y && y <= 0.0f) {
        int column = RoundHalfTowardZero(x / m_scaleX);
        int row = RoundHalfTowardZero(-(y / m_scaleY));
        *code = GetBlendMap()[row * m_width + column];
        return true;
    }
    return false;
}

void FLandscape::SetName(const char* name)
{
    if (strlen(name) > LANDSCAPE_NAME_LENGTH - 1) {
        strncpy(m_name, name, LANDSCAPE_NAME_LENGTH - 1);
        m_name[LANDSCAPE_NAME_LENGTH - 1] = '\0';
    } else {
        strcpy(m_name, name);
    }
}

// ---- The shadow map

NiSourceTexturePtr LandscapeShadowMap::GetCellTexture(int column, int row)
{
    if (m_textures == NULL) {
        m_textures = new NiSourceTexturePtr*[m_pLandscape->m_cellsX];
        for (int i = 0; i < (int)m_pLandscape->m_cellsX; i++) {
            m_textures[i] = new NiSourceTexturePtr[m_pLandscape->m_cellsY];
            for (int j = 0; j < (int)m_pLandscape->m_cellsY; j++) {
                m_textures[i][j] = NULL;
            }
        }
    }
    if (m_textures[column][row] == NULL) {
        m_textures[column][row] = CreateCellTexture(column, row);
    }
    return m_textures[column][row];
}

NiSourceTexturePtr LandscapeShadowMap::CreateCellTexture(int column, int row)
{
    NiPixelDataPtr spPixels;
    NiPixelDataPtr spConverted;
    NiTexture::FormatPrefs prefs;
    NiImageConverter* converter = NiImageConverter::GetImageConverter();
    FLandscape* landscape = m_pLandscape;
    int cellWidth = landscape->m_cellWidth * m_resolution;
    int cellHeight = landscape->m_cellHeight * m_resolution;
    int mapWidth = landscape->m_width * m_resolution;
    int mapHeight = landscape->m_height * m_resolution;
#ifdef PIRATES_BUGFIX
    // Cells start (cell size - 1) samples apart, m_resolution pixels each; the original multiplies the cell's size
    // in pixels by the resolution again, so with a resolution above 1 the cells past the first read the wrong
    // pixels, and those far enough out copy a negative length.
    int left = (landscape->m_cellWidth - 1) * m_resolution * column;
    int top = (landscape->m_cellHeight - 1) * m_resolution * row;
#else
    int left = (cellWidth - 1) * m_resolution * column;
    int top = (cellHeight - 1) * m_resolution * row;
#endif
    NiPixelFormat format = NiPixelFormat::PAL8;
    spPixels = new NiPixelData(cellWidth, cellHeight, format);
    int rowsLeft = mapHeight - top;
    for (int y = 0; y < (rowsLeft > cellHeight ? cellHeight : rowsLeft); y++) {
        int length = mapWidth - left;
        if (length > cellWidth) {
            length = cellWidth;
        }
        memcpy(spPixels->GetPixels() + y * cellWidth, m_pixels + (top + y) * mapWidth + left, length);
    }
    spPixels->SetPalette(m_spPalette);
    NiPixelFormat destination = NiPixelFormat::RGBA32;
    spConverted = converter->ConvertPixelData(*spPixels, destination, NULL, false);
    prefs.m_ePixelLayout = NiTexture::FormatPrefs::TRUE_COLOR_32;
    prefs.m_eMipMapped = NiTexture::FormatPrefs::NO;
    prefs.m_eAlphaFmt = NiTexture::FormatPrefs::NONE;
    NiSourceTexturePtr spTexture = NiSourceTexture::Create(spConverted, prefs);
    m_textures[column][row] = spTexture;
    return m_textures[column][row];
}

void LandscapeShadowMap::Unload()
{
    for (int i = 0; i < (int)m_pLandscape->m_cellsX; i++) {
        for (int j = 0; j < (int)m_pLandscape->m_cellsY; j++) {
            if (m_textures != NULL && m_textures[i][j] != NULL) {
                m_textures[i][j] = NULL;
            }
        }
    }
    if (m_textures != NULL) {
        for (int i = 0; i < (int)m_pLandscape->m_cellsX; i++) {
            if (m_textures[i] != NULL) {
                delete[] m_textures[i];
                m_textures[i] = NULL;
            }
        }
        if (m_textures != NULL) {
            delete[] m_textures;
            m_textures = NULL;
        }
    }
    if (m_pixels != NULL) {
        delete[] m_pixels;
        m_pixels = NULL;
    }
}

void LandscapeShadowMap::Load(const char* path)
{
    NiPixelDataPtr spPixels = NiImageConverter::GetImageConverter()->ReadImageFile(path, NULL);
    m_pixels = new unsigned char[spPixels->GetWidth() * spPixels->GetHeight()];
    memcpy(m_pixels, spPixels->GetPixels(), spPixels->GetSizeInBytes());
    m_spPalette = spPixels->GetPalette();
}

void LandscapeShadowMap::ReleaseCellTexture(unsigned int column, unsigned int row)
{
    if (m_textures != NULL) {
        NiSourceTexturePtr& texture = m_textures[column][row];
        if (texture != NULL) {
            texture = NULL;
        }
    }
}

void LandscapeShadowMap::SetPalette(NiPalettePtr spPalette)
{
    m_spPalette = spPalette;
}

unsigned char* LandscapeShadowMap::GetPixels()
{
    if (m_pixels == NULL) {
        m_pixels = new unsigned char[m_resolution * m_resolution * m_pLandscape->m_width * m_pLandscape->m_height];
    }
    return m_pixels;
}
