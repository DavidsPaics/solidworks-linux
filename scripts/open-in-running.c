/* open-in-running.exe [FILE...]: open files in the SOLIDWORKS that is already running, and bring its window
 * to the front. bin/solidworks starts it instead of a second SOLIDWORKS.
 *
 * SOLIDWORKS' own swShellFileLauncher.exe, which Windows uses for a double-click on a file, does the opening. It
 * silently drops the file while SOLIDWORKS is still starting, so wait until SOLIDWORKS says that it is ready.
 *
 * Prints the X11 window to bring to the front. Exit code: 0 done, 2 SOLIDWORKS has ended meanwhile, 3 it did not become ready in time. */
#define COBJMACROS
#include <windows.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <oleauto.h>
#include <stdio.h>
#include <wchar.h>

#define TIMEOUT_SECONDS 180

static DWORD solidworks_pid(void)
{
    PROCESSENTRY32W entry = { .dwSize = sizeof(entry) };
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    DWORD pid = 0;

    if (snapshot == INVALID_HANDLE_VALUE) return 0;
    if (Process32FirstW(snapshot, &entry)) do
        if (!_wcsicmp(entry.szExeFile, L"SLDWORKS.exe")) pid = entry.th32ProcessID;
    while (!pid && Process32NextW(snapshot, &entry));
    CloseHandle(snapshot);
    return pid;
}

/* ISldWorks::StartupProcessCompleted of the running session */
static BOOL is_ready(void)
{
    WCHAR property[] = L"StartupProcessCompleted", *name = property;
    DISPPARAMS none = { 0 };
    IDispatch *dispatch;
    IUnknown *unknown;
    VARIANT result;
    BOOL ready = FALSE;
    DISPID id;
    CLSID clsid;

    if (FAILED(CLSIDFromProgID(L"SldWorks.Application", &clsid)) || FAILED(GetActiveObject(&clsid, NULL, &unknown)))
        return FALSE;
    if (SUCCEEDED(IUnknown_QueryInterface(unknown, &IID_IDispatch, (void **)&dispatch)))
    {
        VariantInit(&result);
        if (SUCCEEDED(IDispatch_GetIDsOfNames(dispatch, &IID_NULL, &name, 1, LOCALE_USER_DEFAULT, &id)) &&
            SUCCEEDED(IDispatch_Invoke(dispatch, id, &IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_PROPERTYGET, &none,
                                       &result, NULL, NULL)))
            ready = V_VT(&result) == VT_BOOL && V_BOOL(&result);
        IDispatch_Release(dispatch);
    }
    IUnknown_Release(unknown);
    return ready;
}

struct search { DWORD pid; HWND window; };

/* The main window has no owner and can be maximized. SOLIDWORKS draws the frame itself, so there is no
 * WS_CAPTION or WS_THICKFRAME. The splash screen has no maximize button. */
static BOOL CALLBACK find_main_window(HWND window, LPARAM parameter)
{
    struct search *search = (struct search *)parameter;
    DWORD pid = 0;

    GetWindowThreadProcessId(window, &pid);
    if (pid != search->pid || !IsWindowVisible(window) || GetWindow(window, GW_OWNER) ||
        !(GetWindowLongW(window, GWL_STYLE) & WS_MAXIMIZEBOX))
        return TRUE;
    search->window = window;
    return FALSE;
}

int wmain(int argc, WCHAR **argv)
{
    ULONGLONG end = GetTickCount64() + TIMEOUT_SECONDS * 1000;
    struct search search = { 0 };
    DWORD_PTR answer;
    int i;

    CoInitialize(NULL);
    for (;; Sleep(500))
    {
        if (!(search.pid = solidworks_pid())) return 2;
        EnumWindows(find_main_window, (LPARAM)&search);
        /* A call to a busy SOLIDWORKS would wait without a limit. */
        if (search.window && (argc < 2 || (SendMessageTimeoutW(search.window, WM_NULL, 0, 0, SMTO_ABORTIFHUNG, 2000,
                                                               &answer) && is_ready()))) break;
        search.window = NULL;
        if (GetTickCount64() > end) return 3;
    }

    if (IsIconic(search.window)) ShowWindowAsync(search.window, SW_RESTORE);
    for (i = 1; i < argc; i++)
    {
        INT_PTR result = (INT_PTR)ShellExecuteW(NULL, NULL, argv[i], NULL, NULL, SW_SHOWNORMAL);
        if (result <= 32) fwprintf(stderr, L"could not open %ls (error %d)\n", argv[i], (int)result);
    }
    /* a modal dialog has the focus instead of its disabled owner */
    if (!IsWindowEnabled(search.window)) search.window = GetLastActivePopup(search.window);
    printf("%p\n", GetPropW(search.window, L"__wine_x11_whole_window"));
    return 0;
}
