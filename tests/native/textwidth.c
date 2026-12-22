/*
 * textwidth.exe: text must be as wide on screen as GetTextExtentPoint() says.
 *
 * Wine measured text with other hinting than it used for drawing. Tahoma, the font of SOLIDWORKS' interface,
 * was measured up to 13% too wide, so underlines, text cursors and centred labels were in the wrong place.
 * Also checks that DT_HIDEPREFIX draws no underline and DT_PREFIXONLY draws nothing else.
 * Exit 0 = passed.
 * Build: x86_64-w64-mingw32-gcc -O2 -Wall -o textwidth.exe textwidth.c -lgdi32 -luser32
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#define W 900
#define H 60
static HDC dc;
static DWORD *px;

static void clear(void)
{
    RECT rc = { 0, 0, W, H };
    FillRect(dc, &rc, GetStockObject(WHITE_BRUSH));
}

/* last column with ink */
static int ink_end(void)
{
    int x, y, last = -1;
    GdiFlush();
    for (y = 0; y < H; y++) for (x = last + 1; x < W; x++) if ((px[y * W + x] & 0xffffff) != 0xffffff) last = x;
    return last;
}

static int check_widths(const char *face, int quality)
{
    static const char text[] = "Section 1 Curvature DisplayH";
    int height, weight, bad = 0, worst = 0;

    for (weight = 400; weight <= 700; weight += 300) for (height = 9; height <= 24; height++)
    {
        HFONT font = CreateFontA(-height, 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, quality, 0, face);
        HGDIOBJ old = SelectObject(dc, font);
        int with, alone, diff;
        SIZE size;

        GetTextExtentPointA(dc, text, strlen(text) - 1, &size);
        clear(); ExtTextOutA(dc, 0, 5, 0, NULL, text, strlen(text), NULL); with = ink_end();
        clear(); ExtTextOutA(dc, 0, 5, 0, NULL, "H", 1, NULL); alone = ink_end();
        diff = with - alone - size.cx;   /* the last letter starts where the text before it ends */
        if (diff) { bad++; if (abs(diff) > abs(worst)) worst = diff; }
        SelectObject(dc, old); DeleteObject(font);
    }
    if (bad) printf("%s, quality %d: %d of 32 sizes are drawn with another width, up to %d pixels\n", face, quality, bad, worst);
    return bad;
}

static int check_prefix(void)
{
    static DWORD plain[W * H], hidden[W * H];
    RECT rc = { 0, 0, W, H };
    int bad = 0, i, ink = 0, same = 0;

    clear(); DrawTextA(dc, "Section 1", -1, &rc, DT_NOPREFIX); GdiFlush(); memcpy(plain, px, sizeof(plain));
    clear(); DrawTextA(dc, "Section &1", -1, &rc, DT_HIDEPREFIX); GdiFlush(); memcpy(hidden, px, sizeof(hidden));
    if (memcmp(plain, hidden, sizeof(plain))) { printf("DT_HIDEPREFIX draws an underline\n"); bad++; }
    clear(); DrawTextA(dc, "Section &1", -1, &rc, DT_PREFIXONLY); GdiFlush();
    for (i = 0; i < W * H; i++) if ((px[i] & 0xffffff) != 0xffffff) { ink++; if (px[i] == plain[i]) same++; }
    if (!ink || ink > 40 || same == ink) { printf("DT_PREFIXONLY draws %d pixels\n", ink); bad++; }
    return bad;
}

int main(void)
{
    static const char *faces[] = { "Tahoma", "Verdana", "Arial", "Courier New", "Times New Roman", "Microsoft Sans Serif" };
    static const int qualities[] = { DEFAULT_QUALITY, NONANTIALIASED_QUALITY, ANTIALIASED_QUALITY, CLEARTYPE_QUALITY };
    BITMAPINFO info = { { sizeof(info.bmiHeader), W, -H, 1, 32 } };
    int f, q, bad = 0;

    dc = CreateCompatibleDC(0);
    SelectObject(dc, CreateDIBSection(dc, &info, 0, (void **)&px, NULL, 0));
    for (f = 0; f < 6; f++) for (q = 0; q < 4; q++) bad += check_widths(faces[f], qualities[q]);
    bad += check_prefix();
    printf(bad ? "FAILED\n" : "ok\n");
    return bad ? 1 : 0;
}
