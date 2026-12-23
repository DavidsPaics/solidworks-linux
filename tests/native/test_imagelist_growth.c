/*
 * Checks that a long image list doesn't make room for more images again and again while it is filled one by one.
 *
 * Each time, Wine copies all images. It made room for only a few more images, so adding 2000 images copied the
 * list 400 times. SOLIDWORKS fills such lists when it opens the first document.
 * Also checks that every image is still in its place afterwards.
 *
 * Build: x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -o imagelist.exe test_imagelist_growth.c -lcomctl32 -lgdi32
 * Run:   wine imagelist.exe
 * Exit code: 0 = passed, 1 = failed.
 */
#include <windows.h>
#include <commctrl.h>
#include <stdio.h>

#define SIZE   16
#define IMAGES 2000

/* a different colour for each image */
static COLORREF colour(int i) { return RGB(i & 0xff, 0x40 + (i >> 8), 0x80); }

static LONG list_height(HIMAGELIST list)
{
    IMAGEINFO info;
    BITMAP bitmap;

    if (!ImageList_GetImageInfo(list, 0, &info) || !GetObjectA(info.hbmImage, sizeof(bitmap), &bitmap)) return -1;
    return bitmap.bmHeight;
}

int main(void)
{
    BITMAPINFO bi = {{sizeof(BITMAPINFOHEADER), SIZE, -SIZE, 1, 32, BI_RGB, 0, 0, 0, 0, 0}, {{0, 0, 0, 0}}};
    int i, k, steps = 0, wrong = 0, failures = 0;
    LONG height, last = 0;
    HIMAGELIST list;
    HBITMAP bitmap;
    DWORD *bits;
    HDC dc;

    InitCommonControls();
    dc = CreateCompatibleDC(NULL);
    bitmap = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void **)&bits, NULL, 0);
    list = ImageList_Create(SIZE, SIZE, ILC_COLOR24, 1, 1);

    for (i = 0; i < IMAGES; i++)
    {
        COLORREF c = colour(i);

        GdiFlush();
        for (k = 0; k < SIZE * SIZE; k++) bits[k] = GetRValue(c) << 16 | GetGValue(c) << 8 | GetBValue(c);
        if (ImageList_Add(list, bitmap, NULL) != i) { printf("FAIL: image %d can't be added\n", i); return 1; }
        height = list_height(list);
        if (height != last) steps++;
        last = height;
    }

    SelectObject(dc, bitmap);
    for (i = 0; i < IMAGES; i++)
    {
        ImageList_Draw(list, i, dc, 0, 0, ILD_NORMAL);
        if (GetPixel(dc, 0, 0) != colour(i) || GetPixel(dc, SIZE - 1, SIZE - 1) != colour(i)) wrong++;
    }

    if (ImageList_GetImageCount(list) != IMAGES || wrong) failures++;
    printf("%s: %d images, %d of them wrong\n", failures ? "FAIL" : "ok", ImageList_GetImageCount(list), wrong);
    if (steps > 100) failures++;
    printf("%s: the list grew %d times (at most 100)\n", steps > 100 ? "FAIL" : "ok", steps);
    ImageList_Destroy(list);
    return failures ? 1 : 0;
}
