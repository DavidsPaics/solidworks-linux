/*
 * A program that opens a window while it handles a drop must keep getting X11 events.
 *
 * SOLIDWORKS asks "Are you trying to make a derived part?" when a part file is dropped on an open part. Wine called
 * the drop target from its X11 event handler, where it processes no other events. The question stayed empty,
 * and SOLIDWORKS never reacted again.
 *
 * Shows "SWL drop target". On a drop it opens "SWL drop dialog" and waits up to 4 s until that window is closed.
 * xdnd_drop.c drops a file on the first window and closes the second.
 * Exit 0 = passed.
 * Build: x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -o drop.exe test_drop_dialog.c -lole32 -luuid -luser32 -lshell32
 */
#define COBJMACROS
#include <stdio.h>
#include <windows.h>
#include <ole2.h>
#include <shellapi.h>

static int dropped, closed, files;

static LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_CLOSE) { closed = 1; return 0; }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

static HWND create(const char *title, int x)
{
    HWND hwnd = CreateWindowExA(WS_EX_TOPMOST | WS_EX_NOACTIVATE, "swl drop", title, WS_POPUP | WS_CAPTION | WS_SYSMENU,
                                x, 100, 300, 200, 0, 0, 0, NULL);
    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    UpdateWindow(hwnd);
    return hwnd;
}

/* run a message loop until *flag is set */
static void wait_for(int *flag, DWORD ms)
{
    DWORD end = GetTickCount() + ms;
    MSG msg;

    while (!*flag && (int)(end - GetTickCount()) > 0)
    {
        while (PeekMessageA(&msg, 0, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
        MsgWaitForMultipleObjects(0, NULL, FALSE, 20, QS_ALLINPUT);
    }
}

static HRESULT WINAPI target_QueryInterface(IDropTarget *iface, REFIID iid, void **out)
{
    if (!IsEqualGUID(iid, &IID_IUnknown) && !IsEqualGUID(iid, &IID_IDropTarget)) { *out = NULL; return E_NOINTERFACE; }
    *out = iface;
    return S_OK;
}
static ULONG WINAPI target_AddRef(IDropTarget *iface) { (void)iface; return 2; }
static ULONG WINAPI target_Release(IDropTarget *iface) { (void)iface; return 1; }
static HRESULT WINAPI target_DragEnter(IDropTarget *iface, IDataObject *data, DWORD keys, POINTL pt, DWORD *effect)
{
    (void)iface; (void)data; (void)keys; (void)pt;
    *effect = DROPEFFECT_COPY;
    return S_OK;
}
static HRESULT WINAPI target_DragOver(IDropTarget *iface, DWORD keys, POINTL pt, DWORD *effect)
{
    (void)iface; (void)keys; (void)pt;
    *effect = DROPEFFECT_COPY;
    return S_OK;
}
static HRESULT WINAPI target_DragLeave(IDropTarget *iface) { (void)iface; return S_OK; }
static HRESULT WINAPI target_Drop(IDropTarget *iface, IDataObject *data, DWORD keys, POINTL pt, DWORD *effect)
{
    FORMATETC format = { CF_HDROP, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
    STGMEDIUM medium;
    HWND dialog;

    (void)iface; (void)keys; (void)pt;
    if (SUCCEEDED(IDataObject_GetData(data, &format, &medium)))
    {
        files = DragQueryFileA(medium.hGlobal, ~0u, NULL, 0);
        ReleaseStgMedium(&medium);
    }
    dialog = create("SWL drop dialog", 500);
    wait_for(&closed, 4000);
    DestroyWindow(dialog);
    *effect = DROPEFFECT_COPY;
    dropped = 1;
    return S_OK;
}
static IDropTargetVtbl vtbl = { target_QueryInterface, target_AddRef, target_Release, target_DragEnter, target_DragOver,
                                target_DragLeave, target_Drop };

int main(void)
{
    WNDCLASSA class = { 0, window_proc, 0, 0, NULL, NULL, NULL, (HBRUSH)(COLOR_WINDOW + 1), NULL, "swl drop" };
    IDropTarget target = { &vtbl };
    int never = 0;
    HWND hwnd;

    RegisterClassA(&class);
    OleInitialize(NULL);
    hwnd = create("SWL drop target", 100);
    RegisterDragDrop(hwnd, &target);
    wait_for(&dropped, 15000);
    wait_for(&never, 300);   /* let Wine tell the source that the drop is finished */
    RevokeDragDrop(hwnd);
    DestroyWindow(hwnd);
    OleUninitialize();
    printf("dropped %d (1 expected), files %d (1 expected), window closed during the drop %d (1 expected)\n",
           dropped, files, closed);
    return !(dropped == 1 && files == 1 && closed == 1);
}
