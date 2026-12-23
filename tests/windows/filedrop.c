/*
 * filedrop.exe: which windows get WM_DROPFILES at the end of an OLE drag?
 *
 * SOLIDWORKS takes a dragged appearance (.p2m) this way: its model view has a drop target that answers "no drop",
 * and the WS_EX_ACCEPTFILES style (issue #81). This program drags a file name over windows with different
 * combinations of the two and prints every call and message.
 *
 * It opens a small window, moves the pointer over it and needs about 15 seconds. It presses no button. Don't move the
 * mouse meanwhile. It only passes the name of win.ini around and opens no file.
 * Output: the console and filedrop.log in the current folder.
 *
 * Build: x86_64-w64-mingw32-gcc -O2 -Wall -o filedrop.exe filedrop.c -lole32 -luuid -lshell32 -luser32
 */
#define COBJMACROS
#include <windows.h>
#include <ole2.h>
#include <shlobj.h>
#include <stdio.h>
#include <stdarg.h>

static FILE *logfile;
static BOOL offer_files;            /* does the data object have CF_HDROP? */
static DWORD drag_start, last_effect;
static LONG stop_moving;

static void say(const char *format, ...)
{
    char text[512];
    va_list args;

    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    fputs(text, stdout);
    fflush(stdout);
    if (logfile) { fputs(text, logfile); fflush(logfile); }
}

/* A drop target with a fixed answer. It prints each call, but repeated DragOver calls only once. */
struct target
{
    IDropTarget IDropTarget_iface;
    const char *name;
    HRESULT enter_result;
    DWORD answer;
    BOOL over_seen;
};

static struct target *target_from_iface(IDropTarget *iface) { return CONTAINING_RECORD(iface, struct target, IDropTarget_iface); }

static HRESULT WINAPI target_QueryInterface(IDropTarget *iface, REFIID iid, void **out)
{
    *out = IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IDropTarget) ? iface : NULL;
    return *out ? S_OK : E_NOINTERFACE;
}
static ULONG WINAPI target_AddRef(IDropTarget *iface) { return 2; }
static ULONG WINAPI target_Release(IDropTarget *iface) { return 1; }
static HRESULT WINAPI target_DragEnter(IDropTarget *iface, IDataObject *data, DWORD keys, POINTL point, DWORD *effect)
{
    struct target *target = target_from_iface(iface);

    say(" enter(%s, %#lx)", target->name, *effect);
    target->over_seen = FALSE;
    *effect = target->answer;
    return target->enter_result;
}
static HRESULT WINAPI target_DragOver(IDropTarget *iface, DWORD keys, POINTL point, DWORD *effect)
{
    struct target *target = target_from_iface(iface);

    if (!target->over_seen) say(" over(%s, %#lx)", target->name, *effect);
    target->over_seen = TRUE;
    *effect = target->answer;
    return S_OK;
}
static HRESULT WINAPI target_DragLeave(IDropTarget *iface) { say(" leave(%s)", target_from_iface(iface)->name); return S_OK; }
static HRESULT WINAPI target_Drop(IDropTarget *iface, IDataObject *data, DWORD keys, POINTL point, DWORD *effect)
{
    struct target *target = target_from_iface(iface);

    say(" DROP(%s, %#lx)", target->name, *effect);
    *effect = target->answer;
    return S_OK;
}
static IDropTargetVtbl target_vtbl = {target_QueryInterface, target_AddRef, target_Release, target_DragEnter,
                                      target_DragOver, target_DragLeave, target_Drop};

/* The data object: CF_HDROP with one name, or CF_UNICODETEXT. */
static HRESULT WINAPI data_QueryInterface(IDataObject *iface, REFIID iid, void **out)
{
    *out = IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IDataObject) ? iface : NULL;
    return *out ? S_OK : E_NOINTERFACE;
}
static ULONG WINAPI data_AddRef(IDataObject *iface) { return 2; }
static ULONG WINAPI data_Release(IDataObject *iface) { return 1; }
static HRESULT WINAPI data_QueryGetData(IDataObject *iface, FORMATETC *format)
{
    if (format->cfFormat != (offer_files ? CF_HDROP : CF_UNICODETEXT)) return DV_E_FORMATETC;
    return format->tymed & TYMED_HGLOBAL ? S_OK : DV_E_TYMED;
}
static HRESULT WINAPI data_GetData(IDataObject *iface, FORMATETC *format, STGMEDIUM *medium)
{
    static const WCHAR name[] = L"C:\\windows\\win.ini\0";
    HRESULT hr = data_QueryGetData(iface, format);
    DROPFILES *drop;

    if (hr != S_OK) return hr;
    if (offer_files) say(" GetData");
    medium->tymed = TYMED_HGLOBAL;
    medium->pUnkForRelease = NULL;
    medium->hGlobal = GlobalAlloc(GHND | GMEM_SHARE, sizeof(*drop) + sizeof(name));
    drop = GlobalLock(medium->hGlobal);
    drop->pFiles = sizeof(*drop);
    drop->fWide = TRUE;
    memcpy(drop + 1, name, sizeof(name));
    GlobalUnlock(medium->hGlobal);
    return S_OK;
}
static HRESULT WINAPI data_GetDataHere(IDataObject *iface, FORMATETC *format, STGMEDIUM *medium) { return E_NOTIMPL; }
static HRESULT WINAPI data_GetCanonicalFormatEtc(IDataObject *iface, FORMATETC *in, FORMATETC *out) { return E_NOTIMPL; }
static HRESULT WINAPI data_SetData(IDataObject *iface, FORMATETC *format, STGMEDIUM *medium, BOOL release) { return E_NOTIMPL; }
static HRESULT WINAPI data_EnumFormatEtc(IDataObject *iface, DWORD direction, IEnumFORMATETC **out)
{
    FORMATETC format = {offer_files ? CF_HDROP : CF_UNICODETEXT, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};

    if (direction != DATADIR_GET) return E_NOTIMPL;
    return SHCreateStdEnumFmtEtc(1, &format, out);
}
static HRESULT WINAPI data_DAdvise(IDataObject *iface, FORMATETC *f, DWORD a, IAdviseSink *s, DWORD *c) { return OLE_E_ADVISENOTSUPPORTED; }
static HRESULT WINAPI data_DUnadvise(IDataObject *iface, DWORD connection) { return OLE_E_ADVISENOTSUPPORTED; }
static HRESULT WINAPI data_EnumDAdvise(IDataObject *iface, IEnumSTATDATA **out) { return OLE_E_ADVISENOTSUPPORTED; }
static IDataObjectVtbl data_vtbl = {data_QueryInterface, data_AddRef, data_Release, data_GetData, data_GetDataHere,
                                    data_QueryGetData, data_GetCanonicalFormatEtc, data_SetData, data_EnumFormatEtc,
                                    data_DAdvise, data_DUnadvise, data_EnumDAdvise};
static IDataObject data_object = {&data_vtbl};

/* The source drops after half a second. */
static HRESULT WINAPI source_QueryInterface(IDropSource *iface, REFIID iid, void **out)
{
    *out = IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IDropSource) ? iface : NULL;
    return *out ? S_OK : E_NOINTERFACE;
}
static ULONG WINAPI source_AddRef(IDropSource *iface) { return 2; }
static ULONG WINAPI source_Release(IDropSource *iface) { return 1; }
static HRESULT WINAPI source_QueryContinueDrag(IDropSource *iface, BOOL escape, DWORD keys)
{
    if (escape) return DRAGDROP_S_CANCEL;
    return GetTickCount() - drag_start < 500 ? S_OK : DRAGDROP_S_DROP;
}
static HRESULT WINAPI source_GiveFeedback(IDropSource *iface, DWORD effect)
{
    if (effect != last_effect) say(" [answer %#lx]", effect);
    last_effect = effect;
    return DRAGDROP_S_USEDEFAULTCURSORS;
}
static IDropSourceVtbl source_vtbl = {source_QueryInterface, source_AddRef, source_Release, source_QueryContinueDrag,
                                      source_GiveFeedback};
static IDropSource drop_source = {&source_vtbl};

/* DoDragDrop looks at the pointer only when messages arrive. */
static DWORD WINAPI move_thread(void *arg)
{
    int step = 1;

    while (!stop_moving)
    {
        mouse_event(MOUSEEVENTF_MOVE, step, 0, 0, 0);
        step = -step;
        Sleep(20);
    }
    return 0;
}

static LRESULT CALLBACK window_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
    if (message == WM_DROPFILES)
    {
        char name[32];
        POINT point;
        BOOL client = DragQueryPoint((HDROP)wparam, &point);

        GetWindowTextA(hwnd, name, sizeof(name));
        say(" WM_DROPFILES(%s, %u file, point %ld,%ld client %d)", name,
            DragQueryFileW((HDROP)wparam, ~0u, NULL, 0), point.x, point.y, client);
        DragFinish((HDROP)wparam);
        return 0;
    }
    return DefWindowProcA(hwnd, message, wparam, lparam);
}

static void pump(DWORD duration)
{
    DWORD start = GetTickCount();
    MSG msg;

    do
    {
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
        Sleep(5);
    } while (GetTickCount() - start < duration);
}

struct window { const char *kind; HRESULT enter_result; DWORD answer; BOOL has_target, accepts; };

/* One drag: the pointer is over the child, which lies in the parent. */
static void trial(const char *name, struct window child, struct window parent, DWORD allowed, BOOL files)
{
    struct target child_target = {{&target_vtbl}, "child", child.enter_result, child.answer};
    struct target parent_target = {{&target_vtbl}, "parent", parent.enter_result, parent.answer};
    HWND parent_window, child_window;
    DWORD effect = 0xdead;
    POINT center = {100, 60};
    HANDLE thread;
    HRESULT hr;

    say("%s:\n  ", name);
    parent_window = CreateWindowExA(WS_EX_TOPMOST | (parent.accepts ? WS_EX_ACCEPTFILES : 0), "swl_filedrop", "parent",
                                    WS_POPUP | WS_BORDER | WS_VISIBLE, 300, 300, 240, 160, NULL, NULL, NULL, NULL);
    child_window = CreateWindowExA(child.accepts ? WS_EX_ACCEPTFILES : 0, "swl_filedrop", "child",
                                   WS_CHILD | WS_BORDER | WS_VISIBLE, 20, 20, 200, 120, parent_window, NULL, NULL, NULL);
    if (parent.has_target) RegisterDragDrop(parent_window, &parent_target.IDropTarget_iface);
    if (child.has_target) RegisterDragDrop(child_window, &child_target.IDropTarget_iface);
    ClientToScreen(child_window, &center);
    SetCursorPos(center.x, center.y);
    pump(200);

    offer_files = files;
    last_effect = 0xdead;
    stop_moving = FALSE;
    thread = CreateThread(NULL, 0, move_thread, NULL, 0, NULL);
    drag_start = GetTickCount();
    hr = DoDragDrop(&data_object, &drop_source, allowed, &effect);
    stop_moving = TRUE;
    WaitForSingleObject(thread, 1000);
    CloseHandle(thread);
    say(" result %#lx effect %#lx", hr, effect);
    pump(200);
    say("\n");
    RevokeDragDrop(child_window);
    RevokeDragDrop(parent_window);
    DestroyWindow(parent_window);
}

int main(void)
{
    static const struct window plain = {"plain"}, accepts = {"accepts", 0, 0, FALSE, TRUE},
        refuses = {"refuses", S_OK, DROPEFFECT_NONE, TRUE, FALSE}, both = {"both", S_OK, DROPEFFECT_NONE, TRUE, TRUE},
        links = {"links", S_OK, DROPEFFECT_LINK, TRUE, TRUE}, fails = {"fails", E_FAIL, DROPEFFECT_NONE, TRUE, TRUE};
    WNDCLASSA class = {0, window_proc, 0, 0, GetModuleHandleA(NULL), 0, LoadCursorA(NULL, (LPCSTR)IDC_ARROW),
                       (HBRUSH)(COLOR_BTNFACE + 1), 0, "swl_filedrop"};
    const DWORD all = DROPEFFECT_COPY | DROPEFFECT_MOVE | DROPEFFECT_LINK;
    POINT old;

    logfile = fopen("filedrop.log", "w");
    GetCursorPos(&old);
    OleInitialize(NULL);
    RegisterClassA(&class);
    trial("1 no target, accepts files", accepts, plain, all, TRUE);
    trial("2 target refuses, accepts files (SOLIDWORKS)", both, plain, all, TRUE);
    trial("3 like 2, allowed effects copy and scroll (SOLIDWORKS)", both, plain, 0x80000001, TRUE);
    trial("4 like 2, only link allowed", both, plain, DROPEFFECT_LINK, TRUE);
    trial("5 like 2, text instead of files", both, plain, all, FALSE);
    trial("6 target refuses, doesn't accept files", refuses, plain, all, TRUE);
    trial("7 target answers link, accepts files", links, plain, all, TRUE);
    trial("8 target fails, accepts files", fails, plain, all, TRUE);
    trial("9 plain child, parent accepts files", plain, accepts, all, TRUE);
    trial("10 target of the child refuses, parent accepts files", refuses, accepts, all, TRUE);
    trial("11 plain child, target of the parent refuses, parent accepts files", plain, both, all, TRUE);
    trial("12 child accepts files, target of the parent refuses", accepts, refuses, all, TRUE);
    trial("13 child accepts files, target of the parent answers link", accepts, links, all, TRUE);
    SetCursorPos(old.x, old.y);
    OleUninitialize();
    return 0;
}
