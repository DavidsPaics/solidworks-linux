/* Tabs and line breaks in text on a single line: Windows draws nothing for them, unless the font has a glyph.
 * SOLIDWORKS shows hints with line breaks in its status bar. Draws into memory only.
 *
 * x86_64-w64-mingw32-gcc -O2 -o test_blank_controls.exe test_blank_controls.c -lgdi32
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

#define WIDTH 160
#define HEIGHT 30

static DWORD *bits, expected[WIDTH * HEIGHT];
static HDC dc;
static int failed;

static void draw(const WCHAR *text, int method)
{
    RECT rect = {2, 2, WIDTH, HEIGHT};

    memset(bits, 0xff, WIDTH * HEIGHT * 4);
    if (method) DrawTextW(dc, text, -1, &rect, DT_SINGLELINE | DT_NOPREFIX);
    else TextOutW(dc, 2, 2, text, lstrlenW(text));
    GdiFlush();
}

int main(void)
{
    static const WCHAR controls[] = L"\n\r\t";
    static const char *fonts[] = {"Tahoma", "Arial", "Segoe UI"}, *names[] = {"line feed", "carriage return", "tab"};
    BITMAPINFO info = {{sizeof(BITMAPINFOHEADER), WIDTH, -HEIGHT, 1, 32}};
    int font, control, method;

    dc = CreateCompatibleDC(NULL);
    SelectObject(dc, CreateDIBSection(dc, &info, DIB_RGB_COLORS, (void **)&bits, NULL, 0));
    SetBkMode(dc, TRANSPARENT);
    for (font = 0; font < 3; font++)
    {
        WORD glyphs[3];

        SelectObject(dc, CreateFontA(-12, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, NONANTIALIASED_QUALITY,
                                     0, fonts[font]));
        GetGlyphIndicesW(dc, controls, 3, glyphs, GGI_MARK_NONEXISTING_GLYPHS);
        for (control = 0; control < 3; control++) for (method = 0; method < 2; method++)
        {
            WCHAR text[] = {'H', controls[control], 'H', 0};
            const char *result = "ok    ";

            if (glyphs[control] != 0xffff) continue;  /* the font decides */
            draw(L"HH", method);
            memcpy(expected, bits, sizeof(expected));
            draw(text, method);
            if (memcmp(expected, bits, sizeof(expected))) { result = "NOT OK"; failed = 1; }
            printf("%s %s, %s, %s\n", result, fonts[font], names[control], method ? "DrawText" : "TextOut");
        }
    }
    return failed;
}
