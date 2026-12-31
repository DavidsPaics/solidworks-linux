/* Test the windowless rich edit service that VBA forms use for the text of all their controls.
 *
 * 1. A form tells the service when its text box gets and loses the focus. If the service answers with an error,
 *    the form keeps the focus in the text box and Tab ends up in the text.
 * 2. A form draws into a picture whose origin is moved. Selected text has to be highlighted there as well.
 * 3. The font, the alignment, the margins, the shortcut letter, the background and the length limit come from the form,
 *    and it tells the service when one of them has changed.
 * 4. Labels and buttons only accept a new colour if the service handles WM_SYSCOLORCHANGE.
 * 5. A selection in plain text ends with the last character.
 * 6. The service says when a key did nothing, so that the form can use it, e.g. to go to the next control.
 *
 * Creates no visible window. Exit code 0 when everything is as on Windows. */
#define INITGUID
#include <windows.h>
#include <richedit.h>
#include <stdio.h>

/* textserv.h */
#define TXTBIT_READONLY         0x000004
#define TXTBIT_SHOWACCELERATOR  0x000008
#define TXTBIT_VIEWINSETCHANGE  0x002000
#define TXTBIT_BACKSTYLECHANGE  0x004000
#define TXTBIT_MAXLENGTHCHANGE  0x008000
#define TXTBIT_CHARFORMATCHANGE 0x020000
#define TXTBIT_PARAFORMATCHANGE 0x040000
#define KEY_IGNORED 0x00040201 /* S_MSG_KEY_IGNORED */

#define WIDTH  200
#define HEIGHT 40

typedef struct { void **vtbl; } object;

static HWND window;
static int failures;

/* what the host answers */
static DWORD effects = CFE_AUTOCOLOR, properties, max_length = 0x7fffffff;
static WORD alignment = PFA_LEFT;
static LONG accelerator = -1;
static int back_style = 1; /* opaque */
static RECT inset;

static void check(BOOL ok, const char *what)
{
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) failures++;
}

/* The host: everything a single line text box in Tahoma needs. */
static HRESULT WINAPI host_query(object *o, REFIID iid, void **out)
{
    *out = IsEqualGUID(iid, &IID_IUnknown) ? o : NULL;
    return *out ? S_OK : E_NOINTERFACE;
}
static ULONG WINAPI host_ref(object *o) { (void)o; return 2; }
static HDC WINAPI host_get_dc(object *o) { (void)o; return GetDC(window); }
static INT WINAPI host_release_dc(object *o, HDC dc) { (void)o; return ReleaseDC(window, dc); }
static BOOL WINAPI host_true(object *o) { (void)o; return TRUE; }
static void WINAPI host_nothing(object *o) { (void)o; }
static HRESULT WINAPI host_ok(object *o) { (void)o; return S_OK; }
static HRESULT WINAPI host_zero(object *o, DWORD *value) { (void)o; *value = 0; return S_OK; }
static HRESULT WINAPI host_client_rect(object *o, RECT *rect) { (void)o; SetRect(rect, 0, 0, WIDTH, HEIGHT); return S_OK; }
static HRESULT WINAPI host_inset(object *o, RECT *rect) { (void)o; *rect = inset; return S_OK; }
static COLORREF WINAPI host_color(object *o, int index) { (void)o; return GetSysColor(index); }
static HRESULT WINAPI host_back_style(object *o, int *style) { (void)o; *style = back_style; return S_OK; }
static HRESULT WINAPI host_max_length(object *o, DWORD *length) { (void)o; *length = max_length; return S_OK; }
static HRESULT WINAPI host_password(object *o, WCHAR *ch) { (void)o; *ch = '*'; return S_FALSE; }
static HRESULT WINAPI host_accelerator(object *o, LONG *pos) { (void)o; *pos = accelerator; return S_OK; }
static HRESULT WINAPI host_extent(object *o, SIZEL *size) { (void)o; size->cx = 5292; size->cy = 1058; return S_OK; }
static HRESULT WINAPI host_properties(object *o, DWORD mask, DWORD *bits) { (void)o; *bits = properties & mask; return S_OK; }
static HRESULT WINAPI host_notify(object *o, DWORD code, void *data) { (void)o; (void)code; (void)data; return S_OK; }
static HIMC WINAPI host_imm(object *o) { (void)o; return NULL; }

static HRESULT WINAPI host_char_format(object *o, const CHARFORMATW **format)
{
    static CHARFORMAT2W cf;
    (void)o;
    cf.cbSize = sizeof(cf);
    cf.dwMask = CFM_FACE | CFM_SIZE | CFM_CHARSET | CFM_COLOR | CFM_BOLD | CFM_ITALIC | CFM_DISABLED;
    cf.dwEffects = effects;
    cf.yHeight = 200;
    cf.bCharSet = DEFAULT_CHARSET;
    lstrcpyW(cf.szFaceName, L"Tahoma");
    *format = (const CHARFORMATW *)&cf;
    return S_OK;
}

static HRESULT WINAPI host_para_format(object *o, const PARAFORMAT **format)
{
    static PARAFORMAT2 pf;
    (void)o;
    pf.cbSize = sizeof(pf);
    pf.dwMask = PFM_ALL;
    pf.wAlignment = alignment;
    pf.cTabCount = 1;
    pf.rgxTabs[0] = 720;
    *format = (const PARAFORMAT *)&pf;
    return S_OK;
}

static void *host_vtbl[] =
{
    host_query, host_ref, host_ref, host_get_dc, host_release_dc, host_true /* TxShowScrollBar */, host_true /* TxEnableScrollBar */,
    host_true /* TxSetScrollRange */, host_true /* TxSetScrollPos */, host_nothing /* TxInvalidateRect */, host_nothing /* TxViewChange */,
    host_true /* TxCreateCaret */, host_true /* TxShowCaret */, host_true /* TxSetCaretPos */, host_true /* TxSetTimer */,
    host_nothing /* TxKillTimer */, host_nothing /* TxScrollWindowEx */, host_nothing /* TxSetCapture */, host_nothing /* TxSetFocus */,
    host_nothing /* TxSetCursor */, host_true /* TxScreenToClient */, host_true /* TxClientToScreen */, host_zero /* TxActivate */,
    host_ok /* TxDeactivate */, host_client_rect, host_inset, host_char_format, host_para_format, host_color, host_back_style,
    host_max_length, host_zero /* TxGetScrollBars */, host_password, host_accelerator, host_extent, host_ok /* OnTxCharFormatChange */,
    host_ok /* OnTxParaFormatChange */, host_properties, host_notify, host_imm, host_nothing /* TxImmReleaseContext */,
    host_zero /* TxGetSelectionBarWidth */
};
static object host = { host_vtbl };

/* The service: only the functions the test calls. */
static HRESULT send_message(object *service, UINT msg, WPARAM wparam, LPARAM lparam)
{
    LRESULT result;
    return ((HRESULT (WINAPI *)(object *, UINT, WPARAM, LPARAM, LRESULT *))service->vtbl[3])(service, msg, wparam, lparam, &result);
}
static HRESULT draw_text_box(object *service, HDC dc, const RECT *bounds)
{
    return ((HRESULT (WINAPI *)(object *, DWORD, LONG, void *, void *, HDC, HDC, const RECT *, const RECT *, RECT *, void *, DWORD, LONG))
            service->vtbl[4])(service, DVASPECT_CONTENT, 0, NULL, NULL, dc, NULL, bounds, NULL, NULL, NULL, 0, 0);
}
static HRESULT in_place_activate(object *service, const RECT *rect)
{
    return ((HRESULT (WINAPI *)(object *, const RECT *))service->vtbl[9])(service, rect);
}
static HRESULT call(object *service, int index) { return ((HRESULT (WINAPI *)(object *))service->vtbl[index])(service); }
static HRESULT ui_activate(object *service) { return call(service, 11); }
static HRESULT ui_deactivate(object *service) { return call(service, 12); }
static HRESULT set_text(object *service, const WCHAR *text)
{
    return ((HRESULT (WINAPI *)(object *, const WCHAR *))service->vtbl[14])(service, text);
}

static HRESULT properties_changed(object *service, DWORD mask, DWORD bits)
{
    return ((HRESULT (WINAPI *)(object *, DWORD, DWORD))service->vtbl[19])(service, mask, bits);
}

/* Draw the text box into a picture that shows the part of the form from (x,y) on; return the number of highlighted pixels. */
static int highlighted(object *service, int x, int y, DWORD *pixels)
{
    BITMAPINFO info = { .bmiHeader = { sizeof(info.bmiHeader), WIDTH, -HEIGHT, 1, 32, BI_RGB, 0, 0, 0, 0, 0 } };
    COLORREF color = GetSysColor(COLOR_HIGHLIGHT);
    DWORD wanted = GetRValue(color) << 16 | GetGValue(color) << 8 | GetBValue(color), *bits;
    HDC dc = CreateCompatibleDC(NULL);
    HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, (void **)&bits, NULL, 0), old = SelectObject(dc, bitmap);
    RECT rect = { 0, 0, WIDTH, HEIGHT };
    int i, count = 0;

    FillRect(dc, &rect, GetStockObject(WHITE_BRUSH));
    SetViewportOrgEx(dc, -x, -y, NULL);
    OffsetRect(&rect, x, y);
    draw_text_box(service, dc, &rect);
    GdiFlush();
    for (i = 0; i < WIDTH * HEIGHT; i++) if ((bits[i] & 0xffffff) == wanted) count++;
    memcpy(pixels, bits, WIDTH * HEIGHT * 4);
    SelectObject(dc, old);
    DeleteObject(bitmap);
    DeleteDC(dc);
    return count;
}

/* Draw the text box onto green, find the box around the text and the pixels in one colour. */
static RECT draw_text(object *service, int color_index, int *colored, int *green)
{
    static DWORD bits[WIDTH * HEIGHT];
    BITMAPINFO info = { .bmiHeader = { sizeof(info.bmiHeader), WIDTH, -HEIGHT, 1, 32, BI_RGB, 0, 0, 0, 0, 0 } };
    COLORREF back = GetSysColor(COLOR_WINDOW), color = GetSysColor(color_index);
    DWORD background = GetRValue(back) << 16 | GetGValue(back) << 8 | GetBValue(back);
    DWORD wanted = GetRValue(color) << 16 | GetGValue(color) << 8 | GetBValue(color), *pixels;
    HDC dc = CreateCompatibleDC(NULL);
    HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, (void **)&pixels, NULL, 0), old = SelectObject(dc, bitmap);
    HBRUSH brush = CreateSolidBrush(RGB(0, 255, 0));
    RECT rect = { 0, 0, WIDTH, HEIGHT }, box = { WIDTH, HEIGHT, 0, 0 };
    int x, y;

    FillRect(dc, &rect, brush);
    draw_text_box(service, dc, &rect);
    GdiFlush();
    memcpy(bits, pixels, sizeof(bits));
    *colored = *green = 0;
    for (y = 0; y < HEIGHT; y++)
        for (x = 0; x < WIDTH; x++)
        {
            DWORD pixel = bits[y * WIDTH + x] & 0xffffff;
            if (pixel == wanted) (*colored)++;
            if (pixel == 0x00ff00) { (*green)++; continue; }
            if (pixel == background) continue;
            box.left = min(box.left, x);
            box.top = min(box.top, y);
            box.right = max(box.right, x + 1);
            box.bottom = max(box.bottom, y + 1);
        }
    SelectObject(dc, old);
    DeleteObject(bitmap);
    DeleteObject(brush);
    DeleteDC(dc);
    printf("     text at (%ld,%ld)-(%ld,%ld), %d pixels in colour %d, %d not painted\n", box.left, box.top, box.right, box.bottom,
           *colored, color_index, *green);
    return box;
}

/* Close a message box that Ctrl+W may open. */
static DWORD WINAPI close_box(void *found)
{
    int i;
    for (i = 0; i < 30; i++)
    {
        HWND box = FindWindowA("#32770", NULL);
        DWORD pid = 0;
        if (box) GetWindowThreadProcessId(box, &pid);
        if (pid == GetCurrentProcessId()) { *(BOOL *)found = TRUE; PostMessageA(box, WM_CLOSE, 0, 0); }
        Sleep(50);
    }
    return 0;
}

static void test_properties(object *service)
{
    LRESULT limit = 0;
    RECT plain, box;
    int pixels, green, dpi, i, moved;
    HDC dc = GetDC(NULL);

    dpi = GetDeviceCaps(dc, LOGPIXELSX);
    ReleaseDC(NULL, dc);
    ui_deactivate(service);
    send_message(service, WM_KILLFOCUS, 0, 0);
    send_message(service, EM_SETSEL, 0, 0);
    plain = draw_text(service, COLOR_WINDOWTEXT, &pixels, &green);
    check(!green, "the background is painted");

    effects = CFE_AUTOCOLOR | CFE_BOLD;
    properties_changed(service, TXTBIT_CHARFORMATCHANGE, TXTBIT_CHARFORMATCHANGE);
    box = draw_text(service, COLOR_WINDOWTEXT, &pixels, &green);
    check(box.right > plain.right, "bold text is wider");
    effects = CFE_AUTOCOLOR | CFE_DISABLED;
    properties_changed(service, TXTBIT_CHARFORMATCHANGE, TXTBIT_CHARFORMATCHANGE);
    draw_text(service, COLOR_3DSHADOW, &pixels, &green);
    check(pixels > 10, "disabled text has the colour of a shadow");
    effects = CFE_AUTOCOLOR;
    properties_changed(service, TXTBIT_CHARFORMATCHANGE, TXTBIT_CHARFORMATCHANGE);
    box = draw_text(service, COLOR_WINDOWTEXT, &pixels, &green);
    check(EqualRect(&box, &plain), "the text is normal again");

    alignment = PFA_RIGHT;
    properties_changed(service, TXTBIT_PARAFORMATCHANGE, TXTBIT_PARAFORMATCHANGE);
    box = draw_text(service, COLOR_WINDOWTEXT, &pixels, &green);
    check(box.right > WIDTH - 6 && box.left > WIDTH / 2, "the text is on the right side");
    alignment = PFA_LEFT;
    properties_changed(service, TXTBIT_PARAFORMATCHANGE, TXTBIT_PARAFORMATCHANGE);

    SetRect(&inset, 508, 254, 0, 0); /* 1/100 mm */
    properties_changed(service, TXTBIT_VIEWINSETCHANGE, TXTBIT_VIEWINSETCHANGE);
    box = draw_text(service, COLOR_WINDOWTEXT, &pixels, &green);
    moved = box.left - plain.left;
    check(moved == MulDiv(508, dpi, 2540) && box.top - plain.top == MulDiv(254, dpi, 2540), "the text keeps the margins");
    check(!green, "the margins are painted");
    SetRectEmpty(&inset);
    properties_changed(service, TXTBIT_VIEWINSETCHANGE, TXTBIT_VIEWINSETCHANGE);

    accelerator = 1;
    properties = TXTBIT_SHOWACCELERATOR;
    properties_changed(service, TXTBIT_SHOWACCELERATOR, TXTBIT_SHOWACCELERATOR);
    box = draw_text(service, COLOR_WINDOWTEXT, &pixels, &green);
    check(box.bottom > plain.bottom && box.right == plain.right, "the shortcut letter is underlined");
    accelerator = -1; /* only the position counts, not the bit */
    properties_changed(service, TXTBIT_SHOWACCELERATOR, TXTBIT_SHOWACCELERATOR);
    box = draw_text(service, COLOR_WINDOWTEXT, &pixels, &green);
    check(EqualRect(&box, &plain), "it isn't underlined any more");

    back_style = 0;
    properties_changed(service, TXTBIT_BACKSTYLECHANGE, TXTBIT_BACKSTYLECHANGE);
    draw_text(service, COLOR_WINDOWTEXT, &pixels, &green);
    check(green > WIDTH * HEIGHT * 3 / 4, "a transparent background isn't painted");
    back_style = 1;
    properties_changed(service, TXTBIT_BACKSTYLECHANGE, TXTBIT_BACKSTYLECHANGE);

    max_length = 6;
    properties_changed(service, TXTBIT_MAXLENGTHCHANGE, TXTBIT_MAXLENGTHCHANGE);
    ((HRESULT (WINAPI *)(object *, UINT, WPARAM, LPARAM, LRESULT *))service->vtbl[3])(service, EM_GETLIMITTEXT, 0, 0, &limit);
    send_message(service, EM_SETSEL, 4, 4);
    for (i = 0; i < 4; i++) send_message(service, WM_CHAR, 'a' + i, 1);
    ((HRESULT (WINAPI *)(object *, UINT, WPARAM, LPARAM, LRESULT *))service->vtbl[3])(service, WM_GETTEXTLENGTH, 0, 0, &limit);
    printf("     %ld characters\n", (long)limit);
    check(limit == 6, "no more characters than allowed can be typed");
    set_text(service, L"Text");
}

static void test_selection(object *service, UINT msg, WPARAM wparam, LPARAM lparam, const char *what)
{
    CHARRANGE range = {0};

    send_message(service, EM_SETSEL, 0, 0);
    send_message(service, msg, wparam, lparam);
    send_message(service, EM_EXGETSEL, 0, (LPARAM)&range);
    printf("     characters %ld to %ld\n", range.cpMin, range.cpMax);
    check(!range.cpMin && range.cpMax == 4, what);
}

static void test_messages(object *service)
{
    BYTE state[256] = {0};
    BOOL found = FALSE;
    HANDLE thread;
    HRESULT hr;

    hr = send_message(service, WM_SYSCOLORCHANGE, 0, 0);
    printf("     answer %08lx\n", hr);
    check(hr == S_OK, "changed colours are handled");

    send_message(service, EM_SETSEL, 0, 0);
    check(send_message(service, WM_KEYDOWN, VK_LEFT, 1) == KEY_IGNORED, "Left at the start is ignored");
    check(send_message(service, WM_KEYDOWN, VK_HOME, 1) == KEY_IGNORED, "Home at the start is ignored");
    check(send_message(service, WM_KEYDOWN, VK_BACK, 1) == KEY_IGNORED, "Backspace at the start is ignored");
    check(send_message(service, WM_KEYDOWN, VK_UP, 1) == KEY_IGNORED, "Up is ignored");
    check(send_message(service, WM_KEYDOWN, VK_RIGHT, 1) == S_OK, "Right at the start is used");
    send_message(service, EM_SETSEL, 4, 4);
    check(send_message(service, WM_KEYDOWN, VK_RIGHT, 1) == KEY_IGNORED, "Right at the end is ignored");
    check(send_message(service, WM_KEYDOWN, VK_LEFT, 1) == S_OK, "Left at the end is used");
    check(send_message(service, WM_KEYDOWN, VK_TAB, 1) == S_FALSE, "Tab isn't handled");

    test_selection(service, EM_SETSEL, 0, -1, "selecting everything doesn't include a hidden character");
    test_selection(service, EM_SETSEL, 0, 100, "a selection ends with the text");
    state[VK_SHIFT] = 0x80;
    SetKeyboardState(state);
    test_selection(service, WM_KEYDOWN, VK_DOWN, 1, "Shift+Down selects the text only");
    state[VK_SHIFT] = 0;
    SetKeyboardState(state);

    thread = CreateThread(NULL, 0, close_box, &found, 0, NULL);
    state[VK_CONTROL] = 0x80;
    SetKeyboardState(state);
    send_message(service, WM_KEYDOWN, 'W', 1);
    state[VK_CONTROL] = 0;
    SetKeyboardState(state);
    WaitForSingleObject(thread, 5000);
    check(!found, "Ctrl+W doesn't open a window");
}

int main(void)
{
    static DWORD pictures[3][WIDTH * HEIGHT];
    HMODULE module = LoadLibraryA("riched20.dll");
    HRESULT (WINAPI *create)(IUnknown *, object *, IUnknown **) = (void *)GetProcAddress(module, "CreateTextServices");
    const IID *iid = (const IID *)GetProcAddress(module, "IID_ITextServices");
    RECT rect = { 0, 0, WIDTH, HEIGHT };
    IUnknown *unknown = NULL;
    object *service = NULL;
    HRESULT hr;
    int none, all, moved;

    OleInitialize(NULL);
    window = CreateWindowA("static", "", WS_POPUP, 0, 0, WIDTH, HEIGHT, NULL, NULL, NULL, NULL);
    if (!create || !iid || create(NULL, &host, &unknown) || !unknown ||
        unknown->lpVtbl->QueryInterface(unknown, iid, (void **)&service))
    {
        printf("FAIL cannot create the text service\n");
        return 1;
    }

    hr = in_place_activate(service, &rect);
    check(hr == S_OK, "the text box can be activated in place");
    hr = ui_activate(service);
    printf("     answer %08lx\n", hr);
    check(hr == S_OK, "the text box can take the focus");
    hr = ui_deactivate(service);
    printf("     answer %08lx\n", hr);
    check(hr == S_OK, "the text box can give the focus away");
    ui_activate(service);

    set_text(service, L"Text");
    send_message(service, WM_SETFOCUS, 0, 0);
    send_message(service, EM_SETSEL, 0, 0);
    none = highlighted(service, 0, 0, pictures[0]);
    send_message(service, EM_SETSEL, 0, 4);
    all = highlighted(service, 0, 0, pictures[1]);
    moved = highlighted(service, 60, 20, pictures[2]);
    printf("     highlighted pixels: %d without a selection, %d with one, %d with a moved origin\n", none, all, moved);
    check(!none, "nothing is highlighted without a selection");
    check(all > 100, "selected text is highlighted");
    check(moved == all, "selected text is highlighted when the origin is moved");
    check(!memcmp(pictures[1], pictures[2], sizeof(pictures[1])), "the pictures are the same");

    test_properties(service);
    test_messages(service);

    printf("%d failures\n", failures);
    return failures ? 1 : 0;
}
