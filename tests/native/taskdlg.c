/* Task dialogs with command links, as SOLIDWORKS' question "Save modified documents":
 * - Empty texts count as missing: no details button, and the same size as without them.
 * - Opening and closing the details leaves no wrong pixels, compared with a complete redraw.
 * Notices with an OK button: Escape closes them if the program allows it or if there is a Cancel button. */
#include <windows.h>
#include <commctrl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static DWORD *picture(HWND hwnd, int *count)
{
    RECT rect; HDC dc, mem; HBITMAP bitmap; DWORD *bits, *copy; BITMAPINFO info = {{sizeof(info.bmiHeader)}};
    GetClientRect(hwnd, &rect);
    info.bmiHeader.biWidth = rect.right; info.bmiHeader.biHeight = -rect.bottom;
    info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32;
    dc = GetDC(hwnd); mem = CreateCompatibleDC(dc);
    bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, (void **)&bits, NULL, 0);
    SelectObject(mem, bitmap);
    BitBlt(mem, 0, 0, rect.right, rect.bottom, dc, 0, 0, SRCCOPY);
    GdiFlush();
    *count = rect.right * rect.bottom;
    copy = malloc(*count * 4); memcpy(copy, bits, *count * 4);
    DeleteDC(mem); DeleteObject(bitmap); ReleaseDC(hwnd, dc);
    return copy;
}

static void pump(DWORD time)
{
    DWORD end = GetTickCount() + time; MSG msg;
    while (GetTickCount() < end)
        if (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        else Sleep(5);
}

static BOOL CALLBACK find_details(HWND hwnd, LPARAM param)
{
    WCHAR text[40];
    GetWindowTextW(hwnd, text, 40);
    if (!lstrcmpW(text, L"See details") || !lstrcmpW(text, L"Hide details")) *(HWND *)param = hwnd;
    return TRUE;
}

enum {NO_TEXTS, EMPTY_TEXTS, DETAILS};
static int wrong;

static HRESULT CALLBACK callback(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam, LONG_PTR data)
{
    static BOOL done; static RECT size; RECT rect; HWND button = NULL;
    if (msg == TDN_CREATED) done = FALSE;
    if (msg != TDN_TIMER || done || wparam < 300) return S_OK;
    done = TRUE;
    GetClientRect(hwnd, &rect);
    EnumChildWindows(hwnd, find_details, (LPARAM)&button);
    if (data == NO_TEXTS) size = rect;
    if (data == EMPTY_TEXTS)
    {
        printf("empty texts: %ldx%ld, without texts: %ldx%ld, details button: %s\n", rect.right, rect.bottom,
               size.right, size.bottom, button ? "yes" : "no");
        wrong += button || !EqualRect(&rect, &size);
    }
    for (int step = 0; data == DETAILS && step < 4; step++)
    {
        HWND details = NULL; DWORD *before, *after; int i, count, count2, differ = 0;
        EnumChildWindows(hwnd, find_details, (LPARAM)&details);
        if (!details) { printf("no details button\n"); wrong++; break; }
        SendMessageW(details, BM_CLICK, 0, 0);
        pump(300);
        before = picture(hwnd, &count);
        RedrawWindow(hwnd, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
        pump(300);
        after = picture(hwnd, &count2);
        for (i = 0; i < count && count == count2; i++) if ((before[i] ^ after[i]) & 0xffffff) differ++;
        printf("details %s: %d wrong pixels\n", step % 2 ? "closed" : "opened", differ);
        wrong += differ != 0 || count != count2;
        free(before); free(after);
    }
    fflush(stdout);
    EndDialog(hwnd, IDCANCEL);
    return S_OK;
}

/* Presses Escape twice. lParam: number of times that the program refuses to close. */
static int cancels;
static HRESULT CALLBACK escape_callback(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam, LONG_PTR refuse)
{
    static int presses;
    if (msg == TDN_CREATED) presses = cancels = 0;
    if (msg == TDN_BUTTON_CLICKED && wparam == IDCANCEL) return cancels++ < refuse ? S_FALSE : S_OK;
    if (msg != TDN_TIMER || wparam < 300 * (presses + 1)) return S_OK;
    if (presses++ < 2) PostMessageW(GetFocus(), WM_KEYDOWN, VK_ESCAPE, 0);
    else EndDialog(hwnd, 99);
    return S_OK;
}

/* Task dialogs exist only in version 6 of the common controls. */
static BOOL use_version_6(void)
{
    static const char manifest[] =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
        "<assembly xmlns=\"urn:schemas-microsoft-com:asm.v1\" manifestVersion=\"1.0\">"
        "<dependency><dependentAssembly><assemblyIdentity type=\"win32\" name=\"Microsoft.Windows.Common-Controls\" "
        "version=\"6.0.0.0\" processorArchitecture=\"*\" publicKeyToken=\"6595b64144ccf1df\" language=\"*\"/>"
        "</dependentAssembly></dependency></assembly>";
    char path[MAX_PATH]; ACTCTXA ctx = {sizeof(ctx)}; ULONG_PTR cookie; DWORD written; HANDLE file, actctx;
    GetTempPathA(sizeof(path), path);
    strcat(path, "taskdlg.manifest");
    file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    WriteFile(file, manifest, sizeof(manifest) - 1, &written, NULL);
    CloseHandle(file);
    ctx.lpSource = path;
    actctx = CreateActCtxA(&ctx);
    DeleteFileA(path);
    return actctx != INVALID_HANDLE_VALUE && ActivateActCtx(actctx, &cookie);
}

int main(void)
{
    static const TASKDIALOG_BUTTON buttons[] = {{100, L"&Save all\nAll modified documents will be saved."},
                                                {101, L"Do&n't Save\nAll changes to unsaved documents will be lost."}};
    static const struct
    {
        const char *name; TASKDIALOG_FLAGS flags; TASKDIALOG_COMMON_BUTTON_FLAGS buttons; int refuse, result, cancels;
    }
    escape[] =
    {
        {"OK", 0, TDCBF_OK_BUTTON, 0, 99, 0},
        {"OK, may be cancelled", TDF_ALLOW_DIALOG_CANCELLATION, TDCBF_OK_BUTTON, 0, IDCANCEL, 1},
        {"OK, may be cancelled, refused once", TDF_ALLOW_DIALOG_CANCELLATION, TDCBF_OK_BUTTON, 1, IDCANCEL, 2},
        {"OK and Cancel", 0, TDCBF_OK_BUTTON | TDCBF_CANCEL_BUTTON, 0, IDCANCEL, 1},
    };
    static const WCHAR *details[] = {NULL, L"", L"First document\nSecond document\nThird document"};
    TASKDIALOGCONFIG config = {sizeof(config)};
    HRESULT (WINAPI *task_dialog)(const TASKDIALOGCONFIG *, int *, int *, BOOL *);
    setvbuf(stdout, NULL, _IONBF, 0);
    if (!use_version_6()) { printf("no version 6 of the common controls\n"); return 1; }
    task_dialog = (void *)GetProcAddress(LoadLibraryW(L"comctl32.dll"), "TaskDialogIndirect");
    for (int i = 0; i < 3; i++)
    {
        config.dwFlags = TDF_USE_COMMAND_LINKS | TDF_CALLBACK_TIMER;
        config.dwCommonButtons = TDCBF_CANCEL_BUTTON;
        config.pszWindowTitle = L"Task dialog";
        config.pszMainIcon = TD_WARNING_ICON;
        config.pszMainInstruction = L"Save modified documents";
        config.pszContent = L"One or more documents have been modified.";
        config.cButtons = 2; config.pButtons = buttons;
        config.pszExpandedInformation = details[i];
        config.pszFooter = config.pszVerificationText = i == EMPTY_TEXTS ? L"" : NULL;
        config.pszExpandedControlText = L"Hide details"; config.pszCollapsedControlText = L"See details";
        config.pfCallback = callback; config.lpCallbackData = i;
        if (!task_dialog || FAILED(task_dialog(&config, NULL, NULL, NULL))) { printf("no task dialog\n"); return 1; }
    }
    for (int i = 0; i < ARRAYSIZE(escape); i++)
    {
        TASKDIALOGCONFIG notice = {sizeof(notice)}; int result = 0;
        notice.dwFlags = TDF_CALLBACK_TIMER | escape[i].flags;
        notice.dwCommonButtons = escape[i].buttons;
        notice.pszWindowTitle = L"Task dialog"; notice.pszContent = L"Press Escape.";
        notice.pfCallback = escape_callback; notice.lpCallbackData = escape[i].refuse;
        task_dialog(&notice, &result, NULL, NULL);
        printf("Escape, %s: result %d, asked %d times\n", escape[i].name, result, cancels);
        wrong += result != escape[i].result || cancels != escape[i].cancels;
    }
    printf(wrong ? "FAIL\n" : "pass\n");
    return wrong != 0;
}
