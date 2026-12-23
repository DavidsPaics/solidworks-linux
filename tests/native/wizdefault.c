/*
 * wizdefault.exe: Enter must press "Next" in a wizard whose sheet keeps DM_SETDEFID to itself.
 *
 * Some programs, such as SOLIDWORKS' Animation Wizard, catch DM_SETDEFID. The default button is then the one from
 * the creation of the sheet. On Windows that is "Next". In Wine it was the hidden "Finish", so Enter did nothing.
 * Exit 0 = passed.
 * Build: x86_64-w64-mingw32-gcc -O2 -Wall -o wizdefault.exe wizdefault.c -lcomctl32 -luser32
 */
#include <stdio.h>
#include <windows.h>
#include <commctrl.h>
#include <prsht.h>

#define ID_NEXT 0x3024

static HHOOK hook;
static WNDPROC sheet_proc;
static HWND sheet;
static int swallow, next_pressed;

static LRESULT CALLBACK filter(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == DM_SETDEFID && swallow) return 0;
    return CallWindowProcA(sheet_proc, hwnd, msg, wp, lp);
}

/* the dialog's own procedure must be known before the first DM_SETDEFID, so subclass while it is being created */
static LRESULT CALLBACK on_create(int code, WPARAM wp, LPARAM lp)
{
    if (code == HCBT_CREATEWND && !sheet)
    {
        char name[16];
        GetClassNameA((HWND)wp, name, sizeof(name));
        if (!strcmp(name, "#32770"))
        {
            sheet = (HWND)wp;
            sheet_proc = (WNDPROC)SetWindowLongPtrA(sheet, GWLP_WNDPROC, (LONG_PTR)filter);
        }
    }
    return CallNextHookEx(hook, code, wp, lp);
}

static INT_PTR CALLBACK page_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg != WM_NOTIFY) return FALSE;
    if (((NMHDR *)lp)->code == PSN_SETACTIVE) PostMessageA(GetParent(hwnd), PSM_SETWIZBUTTONS, 0, PSWIZB_NEXT);
    if (((NMHDR *)lp)->code == PSN_WIZNEXT) next_pressed++;
    return FALSE;
}

static void pump(DWORD ms)
{
    DWORD end = GetTickCount() + ms;
    MSG msg;
    while ((int)(end - GetTickCount()) > 0)
    {
        while (PeekMessageA(&msg, 0, 0, 0, PM_REMOVE))
            if (!PropSheet_IsDialogMessage(sheet, &msg)) { TranslateMessage(&msg); DispatchMessageA(&msg); }
        Sleep(5);
    }
}

static int run(int catch_message)
{
    static struct { DLGTEMPLATE header; WORD empty[6]; } __attribute__((aligned(4))) page_template =
        { { WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, 200, 100 } };
    PROPSHEETPAGEA pages[2] = { { sizeof(pages[0]) }, { sizeof(pages[0]) } };
    PROPSHEETHEADERA header = { sizeof(header) };
    DWORD id;
    int i;

    for (i = 0; i < 2; i++)
    {
        pages[i].dwFlags = PSP_DLGINDIRECT;
        pages[i].pResource = &page_template.header;
        pages[i].pfnDlgProc = page_proc;
    }
    header.dwFlags = PSH_WIZARD | PSH_PROPSHEETPAGE | PSH_MODELESS;
    header.pszCaption = "wizdefault";
    header.nPages = 2;
    header.ppsp = pages;
    sheet = 0; next_pressed = 0; swallow = catch_message;
    hook = SetWindowsHookExA(WH_CBT, on_create, 0, GetCurrentThreadId());
    PropertySheetA(&header);
    UnhookWindowsHookEx(hook);
    if (!sheet) { printf("no sheet\n"); return 1; }
    pump(200);
    id = SendMessageA(sheet, DM_GETDEFID, 0, 0);
    PostMessageA(GetFocus() ? GetFocus() : sheet, WM_KEYDOWN, VK_RETURN, 1);
    pump(200);
    printf("DM_SETDEFID %s: default button 0x%x (0x%x expected), Enter pressed Next %d times (1 expected)\n",
           catch_message ? "caught" : "passed on", LOWORD(id), ID_NEXT, next_pressed);
    DestroyWindow(sheet);
    return LOWORD(id) != ID_NEXT || next_pressed != 1;
}

int main(void)
{
    int bad = run(0) + run(1);
    printf(bad ? "FAILED\n" : "ok\n");
    return bad != 0;
}
