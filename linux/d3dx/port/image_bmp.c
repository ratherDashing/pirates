/*
 * BMP decoding for the d3dx image loader.
 *
 * Wine's d3dx hands BMP (and PNG, JPG, ...) to the Windows Imaging Component, which does not exist
 * natively. The game's textures are DDS, TGA and BMP; DDS and TGA are decoded by Wine's own code in
 * d3dx_helpers.c, and this file takes the place of WIC for BMP. It fills struct d3dx_image the way
 * d3dx_initialize_image_from_wic() did: top-down rows without padding, in the pixel format the WIC
 * BMP decoder would have reported.
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "d3dx9_private.h"

WINE_DEFAULT_DEBUG_CHANNEL(d3dx);

static uint16_t get_u16(const uint8_t *p) { return p[0] | (p[1] << 8); }
static uint32_t get_u32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }

#define BMP_RGB        0
#define BMP_RLE8       1
#define BMP_RLE4       2
#define BMP_BITFIELDS  3

struct bmp_info
{
    uint32_t width, height, bpp, compression, colors;
    uint32_t red_mask, green_mask, blue_mask;
    BOOL bottom_up;
    const uint8_t *palette;         /* in the file */
    uint32_t palette_entry_size;    /* 3 (OS/2) or 4 */
    const uint8_t *bits;
    uint32_t bits_size;
};

static BOOL bmp_parse_headers(const uint8_t *data, uint32_t size, struct bmp_info *info)
{
    uint32_t header_size, bits_offset, palette_offset, max_colors;
    int32_t height;

    memset(info, 0, sizeof(*info));
    if (size < 14 + 12 || data[0] != 'B' || data[1] != 'M')
        return FALSE;
    bits_offset = get_u32(data + 10);
    header_size = get_u32(data + 14);
    if (header_size > size - 14)
        return FALSE;

    if (header_size == 12)
    {
        /* OS/2 BITMAPCOREHEADER. */
        info->width = get_u16(data + 18);
        height = (int16_t)get_u16(data + 20);
        info->bpp = get_u16(data + 24);
        info->palette_entry_size = 3;
    }
    else if (header_size >= 40)
    {
        info->width = get_u32(data + 18);
        height = (int32_t)get_u32(data + 22);
        info->bpp = get_u16(data + 28);
        info->compression = get_u32(data + 30);
        info->colors = get_u32(data + 46);
        info->palette_entry_size = 4;
    }
    else
    {
        return FALSE;
    }

    info->bottom_up = height > 0;
    info->height = height > 0 ? height : -(int64_t)height;
    if (!info->width || !info->height || info->width > 65536 || info->height > 65536)
        return FALSE;

    palette_offset = 14 + header_size;
    if (info->compression == BMP_BITFIELDS)
    {
        /* The masks follow a 40-byte header, and are part of the larger V2+ headers. */
        if (size < 14 + 40 + 12)
            return FALSE;
        info->red_mask = get_u32(data + 54);
        info->green_mask = get_u32(data + 58);
        info->blue_mask = get_u32(data + 62);
        if (header_size == 40)
            palette_offset += 12;
    }

    if (info->bpp <= 8)
    {
        max_colors = 1u << info->bpp;
        if (!info->colors || info->colors > max_colors)
            info->colors = max_colors;
        /* Some writers leave fewer palette entries than the header promises. */
        if (bits_offset > palette_offset && (bits_offset - palette_offset) / info->palette_entry_size < info->colors)
            info->colors = (bits_offset - palette_offset) / info->palette_entry_size;
        if (palette_offset + info->colors * info->palette_entry_size > size)
            return FALSE;
        info->palette = data + palette_offset;
    }
    else
    {
        info->colors = 0;
    }

    if (!bits_offset || bits_offset < palette_offset)
        bits_offset = palette_offset + info->colors * info->palette_entry_size;
    if (bits_offset > size)
        return FALSE;
    info->bits = data + bits_offset;
    info->bits_size = size - bits_offset;
    return TRUE;
}

static enum d3dx_pixel_format_id bmp_pixel_format(const struct bmp_info *info)
{
    switch (info->bpp)
    {
        case 1:
        case 4:
        case 8:
            if (info->compression == BMP_RGB || (info->bpp == 8 && info->compression == BMP_RLE8)
                    || (info->bpp == 4 && info->compression == BMP_RLE4))
                return D3DX_PIXEL_FORMAT_P8_UINT;
            break;

        case 16:
            if (info->compression == BMP_RGB)
                return D3DX_PIXEL_FORMAT_B5G5R5X1_UNORM;
            if (info->compression == BMP_BITFIELDS)
            {
                if (info->red_mask == 0xf800 && info->green_mask == 0x07e0 && info->blue_mask == 0x001f)
                    return D3DX_PIXEL_FORMAT_B5G6R5_UNORM;
                if (info->red_mask == 0x7c00 && info->green_mask == 0x03e0 && info->blue_mask == 0x001f)
                    return D3DX_PIXEL_FORMAT_B5G5R5X1_UNORM;
            }
            break;

        case 24:
            if (info->compression == BMP_RGB)
                return D3DX_PIXEL_FORMAT_B8G8R8_UNORM;
            break;

        case 32:
            if (info->compression == BMP_RGB || (info->compression == BMP_BITFIELDS
                    && info->red_mask == 0xff0000 && info->green_mask == 0x00ff00 && info->blue_mask == 0x0000ff))
                return D3DX_PIXEL_FORMAT_B8G8R8X8_UNORM;
            break;
    }
    return D3DX_PIXEL_FORMAT_COUNT;
}

/* RLE4 / RLE8 into one index byte per pixel, bottom-up as stored. Truncated data leaves zeroes. */
static void bmp_decode_rle(const struct bmp_info *info, uint8_t *indices)
{
    const uint8_t *src = info->bits, *end = info->bits + info->bits_size;
    BOOL rle4 = info->compression == BMP_RLE4;
    uint32_t x = 0, y = 0, i;

    while (src + 2 <= end && y < info->height)
    {
        uint8_t count = *src++, value = *src++;

        if (count)
        {
            for (i = 0; i < count && x < info->width; ++i, ++x)
                indices[y * info->width + x] = rle4 ? ((i & 1) ? (value & 0xf) : (value >> 4)) : value;
            x += count - i;
        }
        else if (value == 0)
        {
            x = 0;
            ++y;
        }
        else if (value == 1)
        {
            break;
        }
        else if (value == 2)
        {
            if (src + 2 > end)
                break;
            x += *src++;
            y += *src++;
        }
        else
        {
            uint32_t bytes = rle4 ? (value + 1) / 2 : value;

            if (src + bytes > end)
                break;
            for (i = 0; i < value; ++i, ++x)
            {
                uint8_t index = rle4 ? ((i & 1) ? (src[i / 2] & 0xf) : (src[i / 2] >> 4)) : src[i];
                if (x < info->width && y < info->height)
                    indices[y * info->width + x] = index;
            }
            src += (bytes + 1) & ~1u;
        }
    }
}

static HRESULT bmp_decode_pixels(const struct bmp_info *info, enum d3dx_pixel_format_id format,
        uint8_t **out_pixels)
{
    uint32_t row_pitch, slice_pitch, src_pitch, x, y;
    uint8_t *pixels, *rle = NULL;
    HRESULT hr;

    if (FAILED(hr = d3dx_calculate_pixels_size(format, info->width, info->height, &row_pitch, &slice_pitch)))
        return hr;
    if (!(pixels = calloc(1, slice_pitch)))
        return E_OUTOFMEMORY;

    if (info->compression == BMP_RLE8 || info->compression == BMP_RLE4)
    {
        if (!(rle = calloc(info->width, info->height)))
        {
            free(pixels);
            return E_OUTOFMEMORY;
        }
        bmp_decode_rle(info, rle);
    }

    /* Rows are padded to 32 bits in the file. */
    src_pitch = ((info->width * info->bpp + 31) / 32) * 4;
    for (y = 0; y < info->height; ++y)
    {
        uint32_t src_y = info->bottom_up ? info->height - 1 - y : y;
        uint8_t *dst = pixels + (size_t)y * row_pitch;
        const uint8_t *src;

        if (rle)
        {
            memcpy(dst, rle + (size_t)src_y * info->width, info->width);
            continue;
        }

        if ((uint64_t)src_y * src_pitch + src_pitch > info->bits_size)
        {
            /* A truncated file: D3DX is lenient with these, leave the missing rows black. A last
             * row short of its padding only is still read. */
            if ((uint64_t)src_y * src_pitch + (info->width * info->bpp + 7) / 8 > info->bits_size)
                continue;
        }
        src = info->bits + (size_t)src_y * src_pitch;

        switch (info->bpp)
        {
            case 1:
                for (x = 0; x < info->width; ++x)
                    dst[x] = (src[x / 8] >> (7 - (x & 7))) & 1;
                break;
            case 4:
                for (x = 0; x < info->width; ++x)
                    dst[x] = (x & 1) ? (src[x / 2] & 0xf) : (src[x / 2] >> 4);
                break;
            default:
                memcpy(dst, src, row_pitch);
                break;
        }
    }

    free(rle);
    *out_pixels = pixels;
    return S_OK;
}

HRESULT d3dx_port_initialize_image_from_bmp(const void *src_data, uint32_t src_data_size,
        struct d3dx_image *image, uint32_t flags)
{
    enum d3dx_pixel_format_id format;
    PALETTEENTRY *palette = NULL;
    uint8_t *pixels = NULL;
    struct bmp_info info;
    uint32_t i;
    HRESULT hr;

    if (!bmp_parse_headers(src_data, src_data_size, &info))
        return D3DXERR_INVALIDDATA;
    if ((format = bmp_pixel_format(&info)) == D3DX_PIXEL_FORMAT_COUNT)
    {
        WARN("Unsupported BMP: %u bpp, compression %u.\n", info.bpp, info.compression);
        return D3DXERR_INVALIDDATA;
    }

    /* A 32-bit BMP is xRGB unless at least one pixel has alpha, which takes a look at the pixels
     * even when only the image information was asked for (as in Wine's image_is_argb()). */
    if (!(flags & D3DX_IMAGE_INFO_ONLY) || format == D3DX_PIXEL_FORMAT_B8G8R8X8_UNORM)
    {
        if (FAILED(hr = bmp_decode_pixels(&info, format, &pixels)))
            return hr;
    }

    if (format == D3DX_PIXEL_FORMAT_B8G8R8X8_UNORM && !(flags & D3DX_IMAGE_SUPPORT_DXT10))
    {
        for (i = 0; i < info.width * info.height; ++i)
        {
            if (pixels[i * 4 + 3])
            {
                format = D3DX_PIXEL_FORMAT_B8G8R8A8_UNORM;
                break;
            }
        }
    }

    if (flags & D3DX_IMAGE_INFO_ONLY)
    {
        free(pixels);
        pixels = NULL;
    }
    else if (format == D3DX_PIXEL_FORMAT_P8_UINT)
    {
        if (!(palette = malloc(256 * sizeof(*palette))))
        {
            free(pixels);
            return E_OUTOFMEMORY;
        }
        /* Unused entries are opaque white, like the WIC path leaves them. */
        memset(palette, 0xff, 256 * sizeof(*palette));
        for (i = 0; i < info.colors; ++i)
        {
            const uint8_t *entry = info.palette + i * info.palette_entry_size;

            palette[i].peBlue = entry[0];
            palette[i].peGreen = entry[1];
            palette[i].peRed = entry[2];
            palette[i].peFlags = 0xff; /* alpha: BMP palettes are opaque */
        }
    }

    image->image_file_format = D3DX_IMAGE_FILE_FORMAT_BMP;
    image->format = format;
    image->size.width = info.width;
    image->size.height = info.height;
    image->size.depth = 1;
    image->mip_levels = 1;
    image->layer_count = 1;
    image->resource_type = D3DX_RESOURCE_TYPE_TEXTURE_2D;
    image->image_buf = image->pixels = pixels;
    image->image_palette = image->palette = palette;
    return S_OK;
}
