/* The width of tabs, with and without a text or an icon. Opens no visible window.
 *
 * x86_64-w64-mingw32-gcc -O2 -o test_tab_width.exe test_tab_width.c -lcomctl32 -lgdi32
 */
#include <windows.h>
#include <commctrl.h>
#include <stdio.h>

int main(void)
{
    static const int minimums[] = {0, 10, 24, 60}, paddings[] = {0, 2, 6, 10};
    static WCHAR empty[] = L"";
    INITCOMMONCONTROLSEX init = {sizeof(init), ICC_TAB_CLASSES};
    HIMAGELIST icons;
    int m, p, kind, failed = 0;

    setvbuf(stdout, NULL, _IONBF, 0);
    InitCommonControlsEx(&init);
    icons = ImageList_Create(16, 16, ILC_COLOR32, 2, 2);
    ImageList_SetImageCount(icons, 2);

    for (kind = 0; kind < 4; kind++)
    {
        for (m = 0; m < 4; m++)
        {
            for (p = 0; p < 4; p++)
            {
                BOOL icon = kind & 1, text = kind & 2;
                HWND tab = CreateWindowW(WC_TABCONTROLW, L"", WS_POPUP, 0, 0, 400, 200, NULL, NULL, NULL, NULL);
                int expected = icon ? 16 + 3 * paddings[p] : 2 * paddings[p], width[2], i;

                if (expected < minimums[m]) expected = minimums[m];
                if (icon) SendMessageW(tab, TCM_SETIMAGELIST, 0, (LPARAM)icons);
                SendMessageW(tab, TCM_SETPADDING, 0, MAKELPARAM(paddings[p], 3));
                SendMessageW(tab, TCM_SETMINTABWIDTH, 0, minimums[m]);
                for (i = 0; i < 2; i++)
                {
                    TCITEMW item = {(icon ? TCIF_IMAGE : 0) | (text ? TCIF_TEXT : 0)};

                    item.iImage = i;
                    item.pszText = text ? empty : NULL;
                    SendMessageW(tab, TCM_INSERTITEMW, i, (LPARAM)&item);
                }
                for (i = 0; i < 2; i++)
                {
                    RECT rect = {0};

                    SendMessageW(tab, TCM_GETITEMRECT, i, (LPARAM)&rect);
                    width[i] = rect.right - rect.left;
                }
                if (width[0] != expected || width[1] != expected) failed++;
                printf("%s %s, %s, minimum %d, padding %d: %d and %d, expected %d\n",
                       width[0] == expected && width[1] == expected ? "ok    " : "NOT OK", text ? "empty text" : "no text",
                       icon ? "icon" : "no icon", minimums[m], paddings[p], width[0], width[1], expected);
                DestroyWindow(tab);
            }
        }
    }
    ImageList_Destroy(icons);
    return failed != 0;
}
