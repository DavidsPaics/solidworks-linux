/* document-windows [log]: one entry in Alt+Tab and the taskbar for each open SOLIDWORKS document.
 *
 * SOLIDWORKS shows all documents in one window. For each document that is not the active one this
 * program keeps a window with its title and last picture behind the SOLIDWORKS window. Selecting it
 * activates the document, and the SOLIDWORKS window comes to the front. It ends with SOLIDWORKS. */
#include <windows.h>
#include <winternl.h>
#include <stdio.h>

#define MAX_DOCS 64
struct doc { HWND child, proxy; HBITMAP picture; SIZE size; BOOL seen, refused; WCHAR title[300]; };
static struct doc docs[MAX_DOCS];
static HWND frame, client, active; static HICON icon_big, icon_small; static BOOL verbose; static DWORD active_since, last_picture;
static HINSTANCE inst;

#define LOG(...) do { if (verbose) { printf("%lu ", GetTickCount() % 1000000); printf(__VA_ARGS__); printf("\n"); fflush(stdout); } } while (0)

static BOOL CALLBACK find_frame(HWND hwnd, LPARAM param)
{
    WCHAR path[MAX_PATH]; DWORD pid, size = MAX_PATH; HANDLE process; HWND mdi; const WCHAR *name;
    (void)param;
    if (!IsWindowVisible(hwnd) || !(mdi = FindWindowExW(hwnd, 0, L"swMdiClient", NULL))) return TRUE;
    GetWindowThreadProcessId(hwnd, &pid);
    if (!(process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid))) return TRUE;
    if (!QueryFullProcessImageNameW(process, 0, path, &size)) *path = 0;
    CloseHandle(process);
    name = wcsrchr(path, '\\');
    if (!name || lstrcmpiW(name + 1, L"SLDWORKS.exe")) return TRUE;
    frame = hwnd; client = mdi;
    ExtractIconExW(path, 0, &icon_big, &icon_small, 1);
    return FALSE;
}

static void update(void);
static void hide_proxy(struct doc *doc);

static struct doc *find_doc(HWND child, HWND proxy)
{
    int i;
    for (i = 0; i < MAX_DOCS; i++)
        if (docs[i].child && ((child && docs[i].child == child) || (proxy && docs[i].proxy == proxy))) return &docs[i];
    return NULL;
}

static HWND active_child(void)
{
    DWORD_PTR result = 0;
    if (!SendMessageTimeoutW(client, WM_MDIGETACTIVE, 0, 0, SMTO_ABORTIFHUNG, 1000, &result)) return active;
    return (HWND)result;
}

/* Copies what the window shows. SOLIDWORKS does not notice it, so it also works while it is busy. */
static void take_picture(struct doc *doc)
{
    RECT rect; HDC dc, mem; HBITMAP bmp; HGDIOBJ old; DWORD start = GetTickCount();
    GetClientRect(frame, &rect);
    if (IsIconic(frame) || rect.right <= 0 || rect.bottom <= 0) return;
    dc = GetDC(frame); mem = CreateCompatibleDC(dc); bmp = CreateCompatibleBitmap(dc, rect.right, rect.bottom);
    old = SelectObject(mem, bmp);
    BitBlt(mem, 0, 0, rect.right, rect.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(mem, old); DeleteDC(mem); ReleaseDC(frame, dc);
    if (doc->picture) DeleteObject(doc->picture);
    doc->picture = bmp; doc->size.cx = rect.right; doc->size.cy = rect.bottom; last_picture = GetTickCount();
    LOG("picture of %ls %ldx%ld in %lu ms", doc->title, rect.right, rect.bottom, last_picture - start);
}

/* The dialog that locks SOLIDWORKS, or 0. Opening a file from outside enables the window again while the question is
 * still open. Changing the document then can crash SOLIDWORKS, so the dialog counts until it is closed. */
static HWND open_dialog(void)
{
    static HWND dialog;
    if (!IsWindowEnabled(frame))
    {
        HWND popup = GetLastActivePopup(frame);
        if (popup != frame && IsWindowEnabled(popup)) dialog = popup;
    }
    if (dialog && !IsWindowVisible(dialog)) dialog = 0;
    return dialog;
}

/* While a dialog is open, SOLIDWORKS disables its window. With a box such as Modify it disables only the other
 * documents. If one is activated then, its window mixes both documents. */
static BOOL can_switch(HWND child)
{
    return !open_dialog() && IsWindowEnabled(frame) && IsWindowEnabled(child);
}

/* When SOLIDWORKS is minimized, the desktop activates the next window, and that is one of the entries: not a
 * selection. Wine learns of a minimize by the desktop only when SOLIDWORKS handles it, so wait a moment for it. */
static BOOL being_minimized(void)
{
    DWORD_PTR result; int i;
    for (i = 0; i < 5 && !IsIconic(frame); i++)
    {
        SendMessageTimeoutW(frame, WM_NULL, 0, 0, SMTO_ABORTIFHUNG, 200, &result);
        Sleep(10);
    }
    return IsIconic(frame);
}

static void select_doc(struct doc *doc)
{
    DWORD start = GetTickCount(); HWND child = doc->child, front = frame;
    if (being_minimized())
    {
        LOG("minimized, %ls is not selected", doc->title);
        update();       /* removes all entries, so that the focus goes to another program */
        return;
    }
    LOG("select %ls, frame enabled %d", doc->title, IsWindowEnabled(frame));
    if (can_switch(child))
    {
        struct doc *left = find_doc(active, 0);
        if (left) take_picture(left);
        PostMessageW(client, WM_MDIACTIVATE, (WPARAM)child, 0);
        while (GetTickCount() - start < 3000 && active_child() != child) Sleep(20);
    }
    else
    {
        HWND popup = open_dialog();      /* it has to be answered first */
        if (!popup) popup = GetLastActivePopup(frame);
        if (IsWindowVisible(popup) && IsWindowEnabled(popup)) front = popup;
    }
    SetForegroundWindow(front);
    if (front != frame)
    {
        /* Its entry comes back when the dialog is closed. Until then some desktops would activate it by themselves. */
        doc->refused = TRUE;
        hide_proxy(doc);
    }
    update();
    LOG("selected after %lu ms, foreground %p frame %p", GetTickCount() - start, GetForegroundWindow(), frame);
}

static LRESULT CALLBACK proxy_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    struct doc *doc = find_doc(0, hwnd);
    switch (msg)
    {
    case WM_MOUSEACTIVATE:   /* Wine wants to activate the window before it closes it: that is not a selection */
        if (LOWORD(lp) == HTCLOSE) return MA_NOACTIVATE;
        break;
    case WM_ACTIVATE:
        if (LOWORD(wp) != WA_INACTIVE && doc) PostMessageW(hwnd, WM_APP, 0, 0);
        return 0;
    case WM_APP:
        if (doc) select_doc(doc);
        return 0;
    case WM_CLOSE:
        if (doc)
        {
            HWND child = doc->child;
            select_doc(doc);     /* SOLIDWORKS asks whether to save, and does not say which document it means */
            if (can_switch(child)) PostMessageW(child, WM_SYSCOMMAND, SC_CLOSE, 0);
        }
        return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT:
    {
        PAINTSTRUCT ps; HDC dc = BeginPaint(hwnd, &ps); RECT rect; GetClientRect(hwnd, &rect);
        if (doc && doc->picture)
        {
            HDC mem = CreateCompatibleDC(dc); HGDIOBJ old = SelectObject(mem, doc->picture);
            StretchBlt(dc, 0, 0, rect.right, rect.bottom, mem, 0, 0, doc->size.cx, doc->size.cy, SRCCOPY);
            SelectObject(mem, old); DeleteDC(mem);
        }
        else
        {
            FillRect(dc, &rect, GetStockObject(DKGRAY_BRUSH));
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, RGB(230, 230, 230));
            if (doc) DrawTextW(dc, doc->title, -1, &rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* Desktops sort windows by program name, and Wine takes it from here when it opens the first window. */
static void use_solidworks_name(void)
{
    static WCHAR name[] = L"C:\\SLDWORKS.exe";
    UNICODE_STRING *path = &NtCurrentTeb()->ProcessEnvironmentBlock->ProcessParameters->ImagePathName;
    path->Buffer = name; path->Length = sizeof(name) - sizeof(WCHAR); path->MaximumLength = sizeof(name);
}

static void show_proxy(struct doc *doc)
{
    RECT rect; WCHAR title[320]; FLASHWINFO stop = {sizeof(stop), 0, FLASHW_STOP, 0, 0};
    GetWindowRect(frame, &rect);
    wsprintfW(title, L"%s - SOLIDWORKS", doc->title);
    if (!doc->proxy)
    {
        /* no title bar: it covers exactly the area of the SOLIDWORKS window, and adds no second shadow */
        doc->proxy = CreateWindowExW(WS_EX_APPWINDOW, L"SwlDocument", title, WS_POPUP | WS_SYSMENU, rect.left, rect.top,
                                     rect.right - rect.left, rect.bottom - rect.top, 0, 0, inst, NULL);
        SendMessageW(doc->proxy, WM_SETICON, ICON_BIG, (LPARAM)icon_big);
        SendMessageW(doc->proxy, WM_SETICON, ICON_SMALL, (LPARAM)icon_small);
        LOG("new entry %ls", title);
    }
    SetWindowPos(doc->proxy, frame, rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_NOOWNERZORDER);
    stop.hwnd = doc->proxy;
    FlashWindowEx(&stop);   /* a window that opens in the background asks for attention on some desktops */
}

static void hide_proxy(struct doc *doc)
{
    HWND proxy = doc->proxy;
    if (!proxy) return;
    LOG("entry of %ls removed", doc->title);
    doc->proxy = 0; DestroyWindow(proxy);
}

static BOOL solidworks_in_front(void)
{
    DWORD pid = 0, frame_pid;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    GetWindowThreadProcessId(frame, &frame_pid);
    return pid == frame_pid;
}

/* turning a model must not stutter */
static BOOL no_mouse_button(void)
{
    return !(GetAsyncKeyState(VK_LBUTTON) & 0x8000) && !(GetAsyncKeyState(VK_MBUTTON) & 0x8000) &&
           !(GetAsyncKeyState(VK_RBUTTON) & 0x8000);
}

static void update(void)
{
    static RECT last_rect; HWND child, now; RECT rect; int i; WCHAR title[300]; BOOL in_front;
    if (!IsWindow(frame)) { LOG("SOLIDWORKS closed"); PostQuitMessage(0); return; }
    now = active_child();
    for (i = 0; i < MAX_DOCS; i++) docs[i].seen = FALSE;
    for (child = GetWindow(client, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT))
    {
        struct doc *doc;
        if (!IsWindowVisible(child) || !(GetWindowLongW(child, GWL_EXSTYLE) & WS_EX_MDICHILD)) continue;
        GetWindowTextW(child, title, 280);      /* " - SOLIDWORKS" is added below */
        if (!*title) continue;
        if (!(doc = find_doc(child, 0)))
        {
            for (i = 0; i < MAX_DOCS && docs[i].child; i++) ;
            if (i == MAX_DOCS) continue;
            doc = &docs[i]; memset(doc, 0, sizeof(*doc)); doc->child = child; lstrcpyW(doc->title, title);
            LOG("document %ls", title);
        }
        doc->seen = TRUE;
        if (lstrcmpW(doc->title, title))
        {
            lstrcpyW(doc->title, title);
            if (doc->proxy) { lstrcatW(title, L" - SOLIDWORKS"); SetWindowTextW(doc->proxy, title); }
        }
    }
    for (i = 0; i < MAX_DOCS; i++)
        if (docs[i].child && !docs[i].seen)
        {
            hide_proxy(&docs[i]);
            if (docs[i].picture) DeleteObject(docs[i].picture);
            memset(&docs[i], 0, sizeof(docs[i]));
        }
    if (now != active) { active = now; active_since = GetTickCount(); last_picture = 0; }
    GetWindowRect(frame, &rect);
    in_front = solidworks_in_front();
    open_dialog();      /* notices a dialog as soon as it opens */
    for (i = 0; i < MAX_DOCS; i++)
    {
        struct doc *doc = &docs[i];
        if (!doc->child) continue;
        if (doc->refused && can_switch(doc->child)) doc->refused = FALSE;
        if (doc->child == now || IsIconic(frame) || !now || doc->refused) hide_proxy(doc);
        /* A desktop puts a new window right behind the active one in Alt+Tab, and also activates it when that one is
         * closed. So wait until SOLIDWORKS is the active one. */
        else if (doc->proxy ? !EqualRect(&rect, &last_rect) : in_front) show_proxy(doc);
        /* early, for documents that are opened one after the other, once more when it is complete, then rarely */
        if (doc->child == now && in_front && no_mouse_button() &&
            ((!doc->picture && GetTickCount() - active_since > 400) ||
             (GetTickCount() - active_since > 2000 && (!last_picture || last_picture - active_since < 2000 ||
                                                       GetTickCount() - last_picture > 30000)))) take_picture(doc);
    }
    last_rect = rect;
}

int wmain(int argc, WCHAR **argv)
{
    (void)argv;
    WNDCLASSW wc = {0}; MSG msg; int i;
    verbose = argc > 1; inst = GetModuleHandleW(NULL);
    use_solidworks_name(); SetProcessDPIAware();
    /* only one at a time: SOLIDWORKS may have been started by the launcher and by a 3DEXPERIENCE platform */
    WaitForSingleObject(CreateMutexW(NULL, FALSE, L"SwlDocumentWindows"), INFINITE);
    for (i = 0; i < 1200 && !frame; i++) { EnumWindows(find_frame, 0); if (!frame) Sleep(500); }
    if (!frame) return 1;
    LOG("frame %p client %p", frame, client);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = proxy_proc; wc.hInstance = inst; wc.lpszClassName = L"SwlDocument"; wc.hIcon = icon_big; wc.hCursor = LoadCursorW(0, (LPCWSTR)IDC_ARROW);
    RegisterClassW(&wc);
    SetTimer(0, 0, 250, NULL);
    while (GetMessageW(&msg, 0, 0, 0) > 0)
        if (msg.message == WM_TIMER && !msg.hwnd) update();
        else DispatchMessageW(&msg);
    return 0;
}
