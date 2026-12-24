/* How many lines does DrawText count if a text ends with a line break?
 *
 * SOLIDWORKS shows "Processing\n" while Defeature works, to leave room for a second line. With a wrong height it
 * rearranges the panel from the wrong thread and crashes (patch 0140). The expected values are from Windows 11.
 *
 * x86_64-w64-mingw32-gcc -O2 -o test_drawtext_lines.exe test_drawtext_lines.c -lgdi32 -luser32
 */
#include <windows.h>
#include <stdio.h>

static const struct
{
    const WCHAR *text;
    const char *name;
    int lines, edit_lines;  /* without and with DT_EDITCONTROL */
} tests[] =
{
    {L"A",                "A",                1, 1},
    {L"A\n",              "A\\n",             2, 1},
    {L"A\r",              "A\\r",             2, 1},
    {L"A\r\n",            "A\\r\\n",          2, 1},
    {L"A \n",             "A \\n",            2, 1},
    {L"A\n ",             "A\\n ",            2, 2},
    {L"A\n\n",            "A\\n\\n",          3, 2},
    {L"A\r\n\r\n",        "A\\r\\n\\r\\n",    3, 2},
    {L"\n",               "\\n",              2, 1},
    {L"\n\n",             "\\n\\n",           3, 2},
    {L"\r\n",             "\\r\\n",           2, 1},
    {L"A\nB",             "A\\nB",            2, 2},
    {L"A\nB\n",           "A\\nB\\n",         3, 2},
    {L"wide words here",  "wide words here",  3, 3},  /* only with DT_WORDBREAK */
    {L"wide words here\n","wide words here\\n", 4, 3},
};

static const UINT flags[] = {0, DT_WORDBREAK, DT_SINGLELINE, DT_EDITCONTROL, DT_WORDBREAK | DT_EDITCONTROL, DT_EXTERNALLEADING,
                             DT_NOCLIP | DT_EXPANDTABS, DT_END_ELLIPSIS, DT_WORD_ELLIPSIS | DT_WORDBREAK};

int main(void)
{
    HDC dc = CreateCompatibleDC(NULL);
    int i, j, lines, ret, line, failures = 0, count = 0;
    DRAWTEXTPARAMS params = {sizeof(params)};
    TEXTMETRICW tm;
    RECT rect;

    SelectObject(dc, CreateFontW(-13, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, 0, 0, L"Tahoma"));
    GetTextMetricsW(dc, &tm);
    for (i = 0; i < ARRAYSIZE(flags); i++)
    {
        line = tm.tmHeight + (flags[i] & DT_EXTERNALLEADING ? tm.tmExternalLeading : 0);
        for (j = 0; j < ARRAYSIZE(tests); j++)
        {
            lines = flags[i] & DT_EDITCONTROL ? tests[j].edit_lines : tests[j].lines;
            if (tests[j].text[0] == 'w' && !(flags[i] & DT_WORDBREAK)) lines -= 2;
            if (flags[i] & DT_SINGLELINE) lines = 1;
            SetRect(&rect, 10, 20, 55, 25);
            ret = DrawTextW(dc, tests[j].text, -1, &rect, flags[i] | DT_CALCRECT);
            count++;
            if (ret == lines * line && rect.bottom - rect.top == ret) continue;
            printf("NOT OK \"%s\", flags %#x: %d and %ld pixels instead of %d lines with %d pixels\n",
                   tests[j].name, flags[i], ret, rect.bottom - rect.top, lines, line);
            failures++;
        }
    }

    SetRect(&rect, 10, 20, 55, 100);
    ret = DrawTextExW(dc, (WCHAR *)L"A\n", -1, &rect, DT_WORDBREAK, &params);
    count++;
    if (ret != 2 * tm.tmHeight || params.uiLengthDrawn != 2)
    {
        printf("NOT OK drawing \"A\\n\": %d pixels, %u characters\n", ret, params.uiLengthDrawn);
        failures++;
    }
    printf("%d checks, %d failures\n", count, failures);
    return failures != 0;
}
