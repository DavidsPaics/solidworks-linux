/*
 * sharedname.exe: in old document modes, document.all.NAME must return every element with that name.
 *
 * The SOLIDWORKS Resources page of the Task Pane has two elements with the id
 * IDS_WELCOME_SUBSCRSERVICES: the heading "Subscription Services" and the link below it. Its script
 * reads document.all.IDS_WELCOME_SUBSCRSERVICES and expects a list if there are several elements.
 * Wine's mshtml always returned the first element, so the link had an icon but no text.
 *
 * The test loads a page without a document type and runs the same loop as the page. It also checks
 * names with one element, unknown names, positions, and that IE 9 mode still returns one element.
 * Exit 0 if all checks pass. Build:
 *   x86_64-w64-mingw32-gcc -O2 -o sharedname.exe sharedname.c -lole32 -loleaut32 -luuid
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

static IHTMLDocument2 *load(const char *html)
{
    IHTMLDocument2 *doc = NULL;
    IPersistStreamInit *persist;
    IStream *stream;
    HGLOBAL mem;
    DWORD end;

    if (FAILED(CoCreateInstance(&clsid_htmldocument, NULL, CLSCTX_INPROC_SERVER, &IID_IHTMLDocument2, (void **)&doc))) return NULL;
    mem = GlobalAlloc(GMEM_FIXED, strlen(html));
    memcpy(mem, html, strlen(html));
    CreateStreamOnHGlobal(mem, TRUE, &stream);
    IHTMLDocument2_QueryInterface(doc, &IID_IPersistStreamInit, (void **)&persist);
    IPersistStreamInit_Load(persist, stream);
    IPersistStreamInit_Release(persist);
    IStream_Release(stream);

    for (end = GetTickCount() + 10000; GetTickCount() < end; Sleep(20))
    {
        BSTR state = NULL;
        MSG msg;
        int done;

        while (PeekMessageW(&msg, 0, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        if (FAILED(IHTMLDocument2_get_readyState(doc, &state)) || !state) continue;
        done = !wcscmp(state, L"complete");
        SysFreeString(state);
        if (done) return doc;
    }
    return NULL;
}

/* runs the script, then compares window.result with the expected text */
static void run(IHTMLDocument2 *doc, const WCHAR *code, const WCHAR *want, const char *what)
{
    static WCHAR script[4096];
    IHTMLWindow2 *window;
    BSTR str, lang, title = NULL;
    VARIANT v;
    HRESULT hr;

    swprintf(script, 4096, L"var r; try { r = (function() { %ls })(); } catch(e) { r = 'exception ' + e.message; } document.title = '' + r;", code);
    IHTMLDocument2_get_parentWindow(doc, &window);
    str = SysAllocString(script);
    lang = SysAllocString(L"JScript");
    VariantInit(&v);
    hr = IHTMLWindow2_execScript(window, str, lang, &v);
    SysFreeString(str);
    SysFreeString(lang);
    IHTMLWindow2_Release(window);
    IHTMLDocument2_get_title(doc, &title);
    check(hr == S_OK && title && !wcscmp(title, want), what);
    if (hr != S_OK || !title || wcscmp(title, want)) printf("      hr %#lx, got \"%ls\", want \"%ls\"\n", hr, title ? title : L"", want);
    SysFreeString(title);
}

#define BODY "<body><b id=\"heading\"><span id=\"SERVICES\"></span></b><a href=\"#\"><span id=\"SERVICES\"></span></a>" \
             "<span id=\"PARTNERS\"></span><input name=\"field\" value=\"1\"><input name=\"field\" value=\"2\"><p id=\"last\"></p></body></html>"

/* the loop from SOLIDWORKS' taskpanefuncs.js */
static const WCHAR fill[] =
    L"var strings = ['SERVICES', 'Subscription Services', 'PARTNERS', 'Partner Solutions', 'MISSING', 'x'];"
    L"for (var i = 0; i < strings.length; ) {"
    L"  var id = strings[i++], text = strings[i++], spans = eval('document.all.' + id);"
    L"  if (spans) {"
    L"    var item = spans; if (item) item.innerText = text;"
    L"    var n = spans.length; for (var x = 0; x < n; x++) { item = spans[x]; if (item) item.innerText = text; }"
    L"  }"
    L"}"
    L"var out = [], all = document.getElementsByTagName('span');"
    L"for (i = 0; i < all.length; i++) out.push(all[i].innerText);"
    L"return out.join('|');";

int main(void)
{
    IHTMLDocument2 *doc;

    OleInitialize(NULL);
    doc = load("<html><head><title>t</title></head>" BODY);
    check(doc != NULL, "page without a document type loads");
    if (!doc) return 1;
    run(doc, L"return document.documentMode;", L"5", "it uses an old document mode");
    run(doc, fill, L"Subscription Services|Subscription Services|Partner Solutions", "the page's loop fills both elements that share an id");
    run(doc, L"return document.all.SERVICES.length;", L"2", "a shared id returns a list of two");
    run(doc, L"return document.all.SERVICES[0].parentNode.tagName + document.all.SERVICES[1].parentNode.tagName;", L"BA", "the list has the elements in page order");
    run(doc, L"return document.all['SERVICES'].length + ',' + document.all.item('SERVICES').length;", L"2,2", "brackets and item() agree");
    run(doc, L"return document.all.field.length + document.all.field[1].value;", L"22", "a shared name attribute returns a list");
    run(doc, L"var a = document.all; return a.SERVICES.length + ',' + a.field.length + ',' + a.SERVICES.length + ',' + a.field[0].tagName;", L"2,2,2,INPUT", "two shared names on one collection");
    run(doc, L"return document.all.PARTNERS.tagName + document.all.last.tagName;", L"SPANP", "a single element is returned itself");
    run(doc, L"return typeof document.all.MISSING;", L"undefined", "an unknown name is undefined");
    run(doc, L"var a = document.all, n = a.length, b = a.SERVICES; return typeof a[n] + (a[n - 1].id) + a.length;", L"undefinedlast12", "positions still work after a lookup by name");
    run(doc, L"var a = document.all, k, bad = 0, x = a.SERVICES; for (k in a) if (k === '12') bad++; return bad;", L"0", "a shared name is not listed as a position");
    IHTMLDocument2_Release(doc);

    doc = load("<!DOCTYPE html><html><head><meta http-equiv=\"X-UA-Compatible\" content=\"IE=9\"><title>t</title></head>" BODY);
    check(doc != NULL, "page for IE 9 mode loads");
    if (!doc) return 1;
    run(doc, L"return document.documentMode;", L"9", "it uses IE 9 mode");
    run(doc, L"return document.all.SERVICES.tagName;", L"SPAN", "IE 9 mode: unchanged, the first element");
    IHTMLDocument2_Release(doc);

    printf("%d failure(s)\n", failures);
    fflush(stdout);
    ExitProcess(failures != 0);
}
