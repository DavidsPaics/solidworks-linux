/*
 * rledibits.exe: checks that GetDIBits can return BI_RLE8 / BI_RLE4 compressed bits (patch 0035).
 *
 * SOLIDWORKS renders its View Palette thumbnails into a screen-compatible bitmap and reads them
 * back with GetDIBits(..., biBitCount = 8, biCompression = BI_RLE8); when that fails it adds a
 * NULL bitmap and the palette shows only the view names.  On Windows GDI compresses the bits:
 * the caller passes its buffer size in biSizeImage, GDI writes back the compressed size and
 * returns the number of scan lines, or fails when the data doesn't fit.
 *
 * For several images this compares the RLE output, decoded here, with the same bitmap fetched
 * uncompressed at the same depth, decodes it once more with SetDIBits, and checks that a buffer
 * too small fails.  Prints "ok" lines and exits 0 on success.
 *
 * Build: x86_64-w64-mingw32-gcc -O2 -o rledibits.exe rledibits.c -lgdi32 -luser32
 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define check(cond, ...) do { if (!(cond)) { failures++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

struct info256 { BITMAPINFOHEADER h; RGBQUAD colors[256]; };

/* decode RLE data into an uncompressed bottom-up buffer; returns FALSE on malformed data */
static BOOL decode_rle(const BYTE *in, DWORD size, int bpp, int width, int height, BYTE *out, int stride)
{
    DWORD i = 0;
    int x = 0, y = 0, n;

#define SETPIX(px, v) do { if ((px) < width && y < height) { \
        if (bpp == 8) out[y * stride + (px)] = (v); \
        else { BYTE *p = &out[y * stride + (px) / 2]; \
               *p = ((px) & 1) ? (*p & 0xf0) | ((v) & 0x0f) : (*p & 0x0f) | ((v) << 4); } } } while (0)

    memset(out, 0, stride * height);
    while (i + 1 < size)
    {
        BYTE a = in[i], b = in[i + 1];
        i += 2;
        if (a)
        {
            for (n = 0; n < a; n++, x++)
                SETPIX(x, bpp == 8 ? b : (n & 1) ? (b & 0x0f) : (b >> 4));
        }
        else if (b == 0) { x = 0; y++; }
        else if (b == 1) return i == size;
        else if (b == 2) { if (i + 1 >= size) return FALSE; x += in[i]; y += in[i + 1]; i += 2; }
        else
        {
            int bytes = bpp == 8 ? b : (b + 1) / 2;
            if (i + bytes > size) return FALSE;
            for (n = 0; n < b; n++, x++)
                SETPIX(x, bpp == 8 ? in[i + n] : (n & 1) ? (in[i + n / 2] & 0x0f) : (in[i + n / 2] >> 4));
            i += (bytes + 1) & ~1;
        }
    }
#undef SETPIX
    return FALSE; /* no end of bitmap */
}

typedef void (*painter)(HDC, int, int);

static void paint_thumbnail(HDC dc, int w, int h)
{
    /* like a View Palette thumbnail: white background, a dark outline and a filled face */
    RECT r = {0, 0, w, h};
    FillRect(dc, &r, GetStockObject(WHITE_BRUSH));
    SelectObject(dc, GetStockObject(BLACK_PEN));
    SelectObject(dc, GetStockObject(GRAY_BRUSH));
    Rectangle(dc, w / 5, h / 4, w * 4 / 5, h * 3 / 4);
    MoveToEx(dc, 0, 0, NULL);
    LineTo(dc, w, h);
}

static void paint_stripes(HDC dc, int w, int h)
{
    /* runs of 1, 2, 3, ... pixels in alternating colours, plus runs longer than 255 */
    static const COLORREF colors[] = {RGB(0,0,0), RGB(255,255,255), RGB(255,0,0), RGB(0,0,255), RGB(0,255,0), RGB(128,128,128)};
    int x, y, len, c = 0;
    for (y = 0; y < h; y++)
    {
        if (y % 4 == 3)
        {
            RECT r = {0, y, w, y + 1};
            HBRUSH b = CreateSolidBrush(colors[y % 6]);
            FillRect(dc, &r, b);
            DeleteObject(b);
            continue;
        }
        for (x = 0, len = 1 + y % 5; x < w; x += len, len = len % 7 + 1)
        {
            RECT r = {x, y, min(x + len, w), y + 1};
            HBRUSH b = CreateSolidBrush(colors[c++ % 6]);
            FillRect(dc, &r, b);
            DeleteObject(b);
        }
    }
}

static void paint_checkerboard(HDC dc, int w, int h)
{
    /* no runs at all: absolute mode needs 2 + w bytes per line plus the end of line */
    int x, y;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++)
            SetPixel(dc, x, y, ((x + y) & 1) ? RGB(255,255,255) : RGB(0,0,0));
}

static void run_case(const char *name, painter paint, int w, int h, int bpp, BOOL expect_fit)
{
    HDC screen = GetDC(NULL), mem = CreateCompatibleDC(screen);
    HBITMAP bmp = CreateCompatibleBitmap(screen, w, h), old = SelectObject(mem, bmp);
    struct info256 info, plain;
    int stride = ((w * bpp + 31) / 32) * 4, ret;
    DWORD full = stride * h;
    BYTE *rle = calloc(1, full * 2), *ref = calloc(1, full), *dec = calloc(1, full);

    paint(mem, w, h);
    GdiFlush();
    /* SOLIDWORKS reads the bitmap while it is still selected into the DC; test both */
    if (bpp == 4) SelectObject(mem, old);

    memset(&plain, 0, sizeof(plain));
    plain.h.biSize = sizeof(plain.h);
    plain.h.biWidth = w;
    plain.h.biHeight = h;
    plain.h.biPlanes = 1;
    plain.h.biBitCount = bpp;
    plain.h.biCompression = BI_RGB;
    ret = GetDIBits(mem, bmp, 0, h, ref, (BITMAPINFO *)&plain, DIB_RGB_COLORS);
    check(ret == h, "%s: uncompressed GetDIBits returned %d", name, ret);

    /* size query as SOLIDWORKS does it, then the real call with the uncompressed size as buffer */
    memset(&info, 0, sizeof(info));
    info.h = plain.h;
    info.h.biCompression = bpp == 8 ? BI_RLE8 : BI_RLE4;
    info.h.biSizeImage = 0;
    ret = GetDIBits(mem, bmp, 0, h, NULL, (BITMAPINFO *)&info, DIB_RGB_COLORS);
    check(ret, "%s: RLE size query failed", name);
    info.h.biSizeImage = full;
    memset(rle, 0xcc, full * 2);
    ret = GetDIBits(mem, bmp, 0, h, rle, (BITMAPINFO *)&info, DIB_RGB_COLORS);

    if (!expect_fit)
    {
        check(ret == 0, "%s: incompressible data into %lu bytes returned %d", name, full, ret);
        if (!ret) printf("ok %s: %lu byte buffer too small, GetDIBits failed as expected\n", name, full);
        goto out;
    }
    check(ret == h, "%s: RLE GetDIBits returned %d, expected %d", name, ret, h);
    if (ret != h) goto out;
    check(info.h.biCompression == (bpp == 8 ? BI_RLE8 : BI_RLE4), "%s: compression changed to %lu", name, info.h.biCompression);
    check(info.h.biSizeImage > 0 && info.h.biSizeImage <= full, "%s: biSizeImage %lu", name, info.h.biSizeImage);
    check(rle[info.h.biSizeImage] == 0xcc, "%s: wrote past biSizeImage", name);
    check(!memcmp(info.colors, plain.colors, (1 << bpp) * sizeof(RGBQUAD)), "%s: colour tables differ", name);
    check(decode_rle(rle, info.h.biSizeImage, bpp, w, h, dec, stride), "%s: malformed RLE stream", name);
    check(!memcmp(dec, ref, full), "%s: decoded RLE differs from the uncompressed bits", name);

    /* GDI must decode its own output too */
    {
        struct info256 dib32 = {{sizeof(BITMAPINFOHEADER), w, h, 1, 32, BI_RGB}};
        DWORD *a, *b;
        HBITMAP da = CreateDIBSection(NULL, (BITMAPINFO *)&dib32, DIB_RGB_COLORS, (void **)&a, NULL, 0);
        HBITMAP db = CreateDIBSection(NULL, (BITMAPINFO *)&dib32, DIB_RGB_COLORS, (void **)&b, NULL, 0);
        int r1 = SetDIBits(mem, da, 0, h, rle, (BITMAPINFO *)&info, DIB_RGB_COLORS);
        int r2 = SetDIBits(mem, db, 0, h, ref, (BITMAPINFO *)&plain, DIB_RGB_COLORS);
        check(r1 == h && r2 == h, "%s: SetDIBits returned %d / %d", name, r1, r2);
        check(!memcmp(a, b, w * h * 4), "%s: SetDIBits of the RLE data differs from the uncompressed data", name);
        DeleteObject(da);
        DeleteObject(db);
    }
    printf("ok %s: %dx%d %d bpp, %lu bytes RLE for %lu uncompressed\n", name, w, h, bpp, info.h.biSizeImage, full);

out:
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(NULL, screen);
    free(rle);
    free(ref);
    free(dec);
}

int main(void)
{
    run_case("thumbnail rle8", paint_thumbnail, 80, 64, 8, TRUE);
    run_case("stripes rle8", paint_stripes, 600, 37, 8, TRUE);
    run_case("thumbnail rle4", paint_thumbnail, 81, 64, 4, TRUE);
    run_case("stripes rle4", paint_stripes, 599, 37, 4, TRUE);
    run_case("checkerboard rle8", paint_checkerboard, 80, 64, 8, FALSE);
    printf(failures ? "%d failures\n" : "all passed\n", failures);
    return failures != 0;
}
