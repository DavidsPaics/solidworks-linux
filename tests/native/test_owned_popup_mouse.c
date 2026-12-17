/* Report real Win32 button messages from a ribbon-like stack of owned popups. */
#include <windows.h>
#include <stdio.h>
#include <string.h>

static const WCHAR class_name[] = L"SWLOwnedPopupMouse";

struct window_role
{
    const char *name;
    BOOL transparent;
};

struct other_thread
{
    HINSTANCE instance;
    HWND owner, window;
    HANDLE ready;
};

static const struct window_role owner_role = {"owner", FALSE};
static const struct window_role button_role = {"button", FALSE};
static const struct window_role lower_opaque = {"lower", FALSE};
static const struct window_role lower_transparent = {"lower", TRUE};
static const struct window_role top_role = {"top", TRUE};

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    const struct window_role *role = (const struct window_role *)GetWindowLongPtrW(window, GWLP_USERDATA);

    switch (message)
    {
    case WM_NCCREATE:
        SetWindowLongPtrW(window, GWLP_USERDATA, (LONG_PTR)((CREATESTRUCTW *)lparam)->lpCreateParams);
        return TRUE;
    case WM_NCHITTEST:
        return role->transparent ? HTTRANSPARENT : HTCLIENT;
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
        printf("CLICK %s %s\n", role->name, message == WM_LBUTTONDOWN ? "down" : "up");
        return 0;
    case WM_TIMER:
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(window, message, wparam, lparam);
    }
}

static HWND show_popup(HINSTANCE instance, const WCHAR *title, HWND owner, int x, int y,
                       int width, int height, const struct window_role *role)
{
    DWORD ex_style = owner ? WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE : WS_EX_APPWINDOW;
    HWND window = CreateWindowExW(ex_style, class_name, title, WS_POPUP, x, y, width, height,
                                 owner, NULL, instance, (void *)role);

    if (window) ShowWindow(window, owner ? SW_SHOWNOACTIVATE : SW_SHOW);
    return window;
}

static DWORD WINAPI run_other_thread(void *argument)
{
    struct other_thread *thread = argument;
    MSG message;

    thread->window = show_popup(thread->instance, L"SWL mouse other thread", thread->owner,
                                190, 130, 120, 110, &lower_opaque);
    SetEvent(thread->ready);
    if (!thread->window) return 1;
    while (GetMessageW(&message, NULL, 0, 0) > 0) DispatchMessageW(&message);
    return 0;
}

int main(int argc, char **argv)
{
    HINSTANCE instance = GetModuleHandleW(NULL);
    WNDCLASSW cls = {0};
    struct other_thread other = {0};
    HWND owner, button, lower = NULL, top;
    HANDLE thread = NULL;
    UINT_PTR xwindow;
    MSG message;
    int status;
    BOOL single, opaque, foreign, nested;

    if (argc != 2) return 1;
    single = !strcmp(argv[1], "single");
    opaque = !strcmp(argv[1], "opaque");
    foreign = !strcmp(argv[1], "foreign");
    nested = !strcmp(argv[1], "nested");
    if (!single && !opaque && !foreign && !nested && strcmp(argv[1], "stacked")) return 1;

    setvbuf(stdout, NULL, _IONBF, 0);
    cls.lpfnWndProc = window_proc;
    cls.hInstance = instance;
    cls.hCursor = LoadCursorW(NULL, MAKEINTRESOURCEW(32512));
    cls.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    cls.lpszClassName = class_name;
    if (!RegisterClassW(&cls)) return 1;

    owner = show_popup(instance, L"SWL mouse owner", NULL, 40, 50, 630, 400, &owner_role);
    if (!owner) return 1;
    button = CreateWindowW(class_name, L"Ribbon button", WS_CHILD | WS_VISIBLE,
                           80, 60, 350, 130, owner, NULL, instance, (void *)&button_role);
    if (!button) return 1;

    if (foreign)
    {
        other.instance = instance;
        other.owner = owner;
        other.ready = CreateEventW(NULL, TRUE, FALSE, NULL);
        if (!other.ready || !(thread = CreateThread(NULL, 0, run_other_thread, &other, 0, NULL)) ||
            WaitForSingleObject(other.ready, 3000) != WAIT_OBJECT_0) return 1;
        lower = other.window;
        CloseHandle(thread);
        CloseHandle(other.ready);
    }
    else if (!single)
        lower = show_popup(instance, L"SWL mouse lower popup", owner, 190, 130, 120, 110,
                           opaque ? &lower_opaque : &lower_transparent);
    if (!single && !lower) return 1;

    top = show_popup(instance, L"SWL mouse top popup", nested ? lower : owner, 160, 110, 250, 140, &top_role);
    if (!top || !SetWindowPos(top, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE) ||
        GetWindow(top, GW_HWNDNEXT) != (single ? owner : lower)) return 1;
    xwindow = (UINT_PTR)GetPropW(top, L"__wine_x11_whole_window");
    if (!xwindow || !SetTimer(owner, 1, 3200, NULL)) return 1;
    printf("READY %llu\n", (unsigned long long)xwindow);
    while ((status = GetMessageW(&message, NULL, 0, 0)) > 0) DispatchMessageW(&message);
    return status < 0;
}
