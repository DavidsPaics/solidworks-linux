/*
 * Can a program measure the text in a rich edit control?
 *
 * The macro editor of VBA does this for its parameter tips: it asks the control for its size, goes back line by line
 * from the end of the text, and asks for the right edge each time. If that never gets anywhere, SOLIDWORKS hangs.
 * The expected results are those of Windows 11 (build 26300) with riched20.dll.
 *
 * Exit status 0 if everything is right.
 *
 * x86_64-w64-mingw32-gcc -O2 -Wall -o richmeasure.exe test_richedit_measure.c -lole32 -loleaut32 -luuid
 */
#define COBJMACROS
#define INITGUID
#include <stdio.h>
#include <windows.h>
#include <richedit.h>
#include <ole2.h>
#include <richole.h>
#include <tom.h>

DEFINE_GUID(my_ITextDocument, 0x8cc497c0, 0xa1df, 0x11ce, 0x80, 0x98, 0x00, 0xaa, 0x00, 0x47, 0xbe, 0x5d);

static HWND parent, edit;
static ITextDocument *doc;
static RECT requested;
static int failures;

static void check(BOOL ok, const char *name)
{
    printf("%-4s %s\n", ok ? "ok" : "FAIL", name);
    if (!ok) failures++;
}

static LRESULT CALLBACK parent_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_NOTIFY && ((NMHDR *)lp)->code == EN_REQUESTRESIZE)
    {
        requested = ((REQRESIZE *)lp)->rc;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static int char_x(int pos)
{
    POINTL pt = {0};

    SendMessageW(edit, EM_POSFROMCHAR, (WPARAM)&pt, pos);
    return pt.x;
}

/* position in the client area */
static HRESULT get_point(int start, int end, LONG type, POINT *pt)
{
    ITextRange *range;
    HRESULT hr;

    pt->x = pt->y = -7777;
    ITextDocument_Range(doc, start, end, &range);
    hr = ITextRange_GetPoint(range, type, &pt->x, &pt->y);
    ITextRange_Release(range);
    if (hr == S_OK) ScreenToClient(edit, pt);
    return hr;
}

static void set_text(const WCHAR *text)
{
    CHARFORMATW format = { sizeof(format) };

    format.dwMask = CFM_FACE | CFM_SIZE;
    format.yHeight = 200;
    lstrcpyW(format.szFaceName, L"Arial");
    SendMessageW(edit, EM_SETCHARFORMAT, SCF_ALL, (LPARAM)&format);
    SetWindowTextW(edit, text);
}

static void test_move_end(void)
{
    static const struct { int end, count, result, delta; } tests[] =
    {
        { 0, -1, 0, 0 }, { 3, -1, 0, -1 }, { 8, -1, 0, -1 }, { 9, -1, 8, -1 }, { 11, -2, 0, -2 }, { 15, -20, 0, -4 },
        { 0, 1, 8, 1 }, { 3, 2, 13, 2 }, { 8, 1, 13, 1 }, { 14, 1, 18, 1 }, { 3, 20, 18, 4 }, { 18, 1, 18, 0 },
    };
    ITextRange *range;
    LONG delta, end;
    char name[100];
    HRESULT hr;
    int i;

    set_text(L"one two\rfour\r\rend");  /* the lines start at 0, 8, 13 and 14; the text ends at 18 */
    for (i = 0; i < sizeof(tests) / sizeof(tests[0]); i++)
    {
        delta = -7777;
        ITextDocument_Range(doc, 0, tests[i].end, &range);
        hr = ITextRange_MoveEnd(range, tomLine, tests[i].count, &delta);
        ITextRange_GetEnd(range, &end);
        ITextRange_Release(range);
        snprintf(name, sizeof(name), "end %d, %+d lines: end %ld, moved %ld, %lx", tests[i].end, tests[i].count, end, delta, hr);
        check(end == tests[i].result && delta == tests[i].delta && hr == (delta ? S_OK : S_FALSE), name);
    }
}

static void test_get_point(void)
{
    int one = char_x(1) - char_x(0), three = char_x(3) - char_x(2);
    ITextRange *range;
    POINT pt, bottom;
    LONG x;

    get_point(1, 3, tomEnd, &pt); check(pt.x == char_x(3), "end of a range");
    get_point(1, 3, tomStart, &pt); check(pt.x == char_x(1), "start of a range");
    get_point(1, 3, tomEnd | TA_RIGHT, &pt); check(pt.x == char_x(3) + three, "right edge");
    get_point(1, 3, tomEnd | TA_CENTER, &pt); check(pt.x == char_x(3) + three / 2, "centre");
    get_point(0, 0, tomEnd | TA_RIGHT, &pt); check(pt.x == one + char_x(0), "right edge at the start of a line");
    get_point(0, 18, tomEnd | TA_RIGHT, &pt); check(pt.x == char_x(17), "right edge at the end of the text");
    get_point(0, 3, tomEnd | TA_BOTTOM, &bottom); get_point(0, 9, tomEnd, &pt);
    check(bottom.y > 0 && bottom.y == pt.y, "bottom of a line is the top of the next one");

    ITextDocument_Range(doc, 0, 3, &range);
    check(ITextRange_GetPoint(range, tomEnd, NULL, &x) == E_INVALIDARG && ITextRange_GetPoint(range, tomEnd, &x, NULL) == E_INVALIDARG,
          "missing pointer");
    ITextRange_Release(range);

    MoveWindow(edit, 0, 0, 300, 20, TRUE);
    check(get_point(0, 17, tomEnd, &pt) == S_FALSE && !pt.x && !pt.y, "position below the window");
    MoveWindow(edit, 0, 0, 300, bottom.y, TRUE);
    check(get_point(0, 3, tomEnd | TA_BOTTOM, &pt) == S_OK, "position at the edge of the window");
    MoveWindow(edit, 0, 0, 300, bottom.y - 1, TRUE);
    check(get_point(0, 3, tomEnd | TA_BOTTOM, &pt) == S_FALSE, "position just outside the window");
    MoveWindow(edit, 0, 0, 1000, 100, TRUE);
}

/* what the macro editor does */
static void test_tip(void)
{
    ITextRange *range;
    int count, right = 0;
    POINT start, pt;
    LONG delta;

    MoveWindow(edit, 0, 0, 1500, 10, TRUE);
    set_text(L"MsgBox(Prompt, [Buttons As VbMsgBoxStyle = vbOKOnly], [Title], [HelpFile], [Context]) As VbMsgBoxResult");
    SendMessageW(edit, EM_SETEVENTMASK, 0, ENM_REQUESTRESIZE);
    SendMessageW(edit, EM_REQUESTRESIZE, 0, 0);
    SendMessageW(edit, EM_SETEVENTMASK, 0, 0);
    printf("     asks for (%ld,%ld)-(%ld,%ld)\n", requested.left, requested.top, requested.right, requested.bottom);
    check(!requested.left && !requested.top && requested.right == 1500, "the control asks for its own width");
    check(requested.bottom > 10 && requested.bottom < 25, "and for the height of the text");
    MoveWindow(edit, 0, 0, requested.right, requested.bottom, TRUE);

    ITextDocument_Range(doc, 0, 1000000, &range);
    ITextRange_GetPoint(range, tomStart, &start.x, &start.y);
    for (count = 0, delta = -1; count < 100 && delta; count++)
    {
        pt = start;
        ITextRange_GetPoint(range, tomEnd | TA_RIGHT, &pt.x, &pt.y);
        right = max(right, pt.x - start.x);
        ITextRange_MoveEnd(range, tomLine, -1, &delta);
    }
    ITextRange_Release(range);
    printf("     %d pixels wide\n", right);
    check(count < 100, "going back line by line comes to an end");
    check(right > 400 && right == char_x(GetWindowTextLengthW(edit)) - char_x(0), "the measured width is that of the whole text");
}

int main(void)
{
    WNDCLASSW wc = {0};
    IRichEditOle *ole = NULL;

    setvbuf(stdout, NULL, _IONBF, 0);
    OleInitialize(NULL);
    LoadLibraryA("riched20.dll");
    wc.lpfnWndProc = parent_proc;
    wc.lpszClassName = L"rich edit test";
    RegisterClassW(&wc);
    parent = CreateWindowExW(WS_EX_NOACTIVATE, wc.lpszClassName, L"", WS_POPUP | WS_VISIBLE, 100, 100, 1520, 120, 0, 0, 0, NULL);
    edit = CreateWindowExW(0, L"RichEdit20W", L"", WS_CHILD | WS_VISIBLE | ES_MULTILINE, 0, 0, 1000, 100, parent, 0, 0, NULL);
    SendMessageW(edit, EM_GETOLEINTERFACE, 0, (LPARAM)&ole);
    if (!ole || FAILED(IUnknown_QueryInterface((IUnknown *)ole, &my_ITextDocument, (void **)&doc)))
    {
        printf("FAIL no text document\n");
        return 1;
    }
    test_move_end();
    test_get_point();
    test_tip();
    printf("%d failures\n", failures);
    return failures != 0;
}
