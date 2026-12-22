/*
 * docopen.exe: IHTMLDocument2::open must accept a NULL window pointer.
 *
 * SOLIDWORKS Simulation fills the page of a new study through a WebBrowser control. It calls
 * IHTMLDocument2::open without asking for the window (last argument NULL). Wine's mshtml wrote
 * through that pointer and crashed, so New Study closed SOLIDWORKS with its crash report.
 *
 * The test loads a document, opens it again with a NULL window pointer, writes new content and
 * checks that the new content replaced the old. It also checks the usual call with a pointer.
 * Exit 0 if all checks pass. Build:
 *   x86_64-w64-mingw32-gcc -O2 -o docopen.exe docopen.c -lole32 -loleaut32 -luuid
 */
#define COBJMACROS
#include <windows.h>
#include <ole2.h>
#include <mshtml.h>
#include <stdio.h>

/* mingw's libuuid lacks it */
static const CLSID clsid_htmldocument = {0x25336920, 0x03f9, 0x11cf, {0x8f, 0xd0, 0x00, 0xaa, 0x00, 0x68, 0x6f, 0x13}};
static int failures;

static void check(int ok, const char *what)
{
    printf("%s: %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) failures++;
}

static void wait_complete(IHTMLDocument2 *doc)
{
    DWORD end = GetTickCount() + 10000;
    while (GetTickCount() < end)
    {
        MSG msg;
        BSTR state = NULL;
        while (PeekMessageW(&msg, 0, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        if (SUCCEEDED(IHTMLDocument2_get_readyState(doc, &state)) && state)
        {
            int done = !wcscmp(state, L"complete");
            SysFreeString(state);
            if (done) return;
        }
        Sleep(20);
    }
}

static void write_html(IHTMLDocument2 *doc, const WCHAR *html)
{
    SAFEARRAY *sa = SafeArrayCreateVector(VT_VARIANT, 0, 1);
    VARIANT *v;
    SafeArrayAccessData(sa, (void **)&v);
    V_VT(v) = VT_BSTR;
    V_BSTR(v) = SysAllocString(html);
    SafeArrayUnaccessData(sa);
    check(IHTMLDocument2_write(doc, sa) == S_OK, "write");
    SafeArrayDestroy(sa);
    check(IHTMLDocument2_close(doc) == S_OK, "close");
}

static int body_is(IHTMLDocument2 *doc, const WCHAR *want)
{
    IHTMLElement *body = NULL;
    BSTR text = NULL;
    int same = 0;
    if (SUCCEEDED(IHTMLDocument2_get_body(doc, &body)) && body)
    {
        if (SUCCEEDED(IHTMLElement_get_innerText(body, &text)) && text)
        {
            same = !wcscmp(text, want);
            printf("    body text: %ls\n", text);
            SysFreeString(text);
        }
        IHTMLElement_Release(body);
    }
    return same;
}

int main(void)
{
    static const char html[] = "<html><body>before</body></html>";
    IPersistStreamInit *init;
    IHTMLDocument2 *doc;
    IDispatch *window;
    IStream *stream;
    HGLOBAL mem;
    VARIANT none;
    BSTR type;
    HRESULT hr;

    CoInitialize(NULL);
    hr = CoCreateInstance(&clsid_htmldocument, NULL, CLSCTX_INPROC_SERVER, &IID_IHTMLDocument2, (void **)&doc);
    if (FAILED(hr)) { printf("FAIL: CoCreateInstance(HTMLDocument) %08lx\n", hr); return 2; }

    mem = GlobalAlloc(GMEM_MOVEABLE, sizeof html - 1);
    memcpy(GlobalLock(mem), html, sizeof html - 1);
    GlobalUnlock(mem);
    CreateStreamOnHGlobal(mem, TRUE, &stream);
    IHTMLDocument2_QueryInterface(doc, &IID_IPersistStreamInit, (void **)&init);
    check(IPersistStreamInit_Load(init, stream) == S_OK, "load");
    IPersistStreamInit_Release(init);
    IStream_Release(stream);
    wait_complete(doc);
    check(body_is(doc, L"before"), "loaded document");

    V_VT(&none) = VT_ERROR;
    V_ERROR(&none) = DISP_E_PARAMNOTFOUND;
    type = SysAllocString(L"text/html");

    printf("open without a window pointer (crashed before the fix)...\n");
    fflush(stdout);
    hr = IHTMLDocument2_open(doc, type, none, none, none, NULL);
    printf("    open returned %08lx\n", hr);
    check(hr == S_OK, "open with a NULL window pointer");
    write_html(doc, L"<html><body>after</body></html>");
    check(body_is(doc, L"after"), "new content after open/write/close");

    window = NULL;
    hr = IHTMLDocument2_open(doc, type, none, none, none, &window);
    check(hr == S_OK && window != NULL, "open with a window pointer returns the window");
    if (window) IDispatch_Release(window);
    write_html(doc, L"<html><body>again</body></html>");
    check(body_is(doc, L"again"), "second open/write/close");

    SysFreeString(type);
    IHTMLDocument2_Release(doc);
    CoUninitialize();
    printf("%d failures\n", failures);
    return failures != 0;
}
