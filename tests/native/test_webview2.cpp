/* Exercise visible WebView2 content and real keyboard input through the project launcher. */
#include <windows.h>
#include <objbase.h>
#include <WebView2.h>
#include <cstdio>
#include <cwchar>

static const GUID environment_iid = {0x4e8a3389,0xc9d8,0x4bd2,{0xb6,0xb5,0x12,0x4f,0xee,0x6c,0xc1,0x4d}};
static const GUID controller_iid = {0x6c4819f3,0xc9b7,0x4260,{0x81,0x27,0xc9,0xf5,0xbd,0xe7,0xf6,0x8c}};
static const GUID message_iid = {0x57213f19,0x00e6,0x49fa,{0x8e,0x07,0x89,0x8e,0xa0,0x1e,0xcb,0xd2}};

static HWND parent_window;
static ICoreWebView2Controller *controller;
static ICoreWebView2 *webview;
static EventRegistrationToken message_token;
static bool registered, page_ready, rendered, resized, typed;
enum { sample_timer = 1, deadline_timer = 2 };

static const WCHAR fixture_html[] =
    L"<!doctype html><meta charset=utf-8>"
    L"<style>body{margin:0;background:#275bc3;color:white}input{position:absolute;left:34px;top:24px;"
    L"width:250px;height:40px;font-size:18px}"
    L"@media(min-width:800px){body{background:#359166}}</style>"
    L"<input id=fixture autocomplete=off><script>"
    L"let field=document.getElementById('fixture');"
    L"field.addEventListener('input',()=>window.chrome.webview.postMessage(field.value));"
    L"window.chrome.webview.postMessage('fixture-ready');"
    L"</script>";

static HRESULT report_failure(const char *where, HRESULT result)
{
    std::printf("%s failed (0x%08lx)\n", where, static_cast<unsigned long>(result));
    PostQuitMessage(1);
    return result;
}

template <typename Interface, const GUID *iid>
struct Handler : Interface
{
    LONG refs = 1;

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID requested, void **object) override
    {
        if (!object) return E_POINTER;
        *object = nullptr;
        if (!IsEqualIID(requested, IID_IUnknown) && !IsEqualIID(requested, *iid)) return E_NOINTERFACE;
        *object = static_cast<Interface *>(this);
        AddRef();
        return S_OK;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override { return InterlockedDecrement(&refs); }
};

struct PageMessage : Handler<ICoreWebView2WebMessageReceivedEventHandler, &message_iid>
{
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2 *, ICoreWebView2WebMessageReceivedEventArgs *args) override
    {
        LPWSTR text;
        HRESULT result = args->TryGetWebMessageAsString(&text);

        if (FAILED(result)) return report_failure("TryGetWebMessageAsString", result);
        if (!std::wcscmp(text, L"fixture-ready"))
        {
            page_ready = true;
            std::puts("PAGE_READY");
        }
        else if (!std::wcscmp(text, L"wine-webview"))
        {
            typed = true;
            std::puts("KEYBOARD_PASSED");
            PostQuitMessage(0);
        }
        CoTaskMemFree(text);
        return S_OK;
    }
};

static PageMessage page_message;

struct CreateController : Handler<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler, &controller_iid>
{
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT result, ICoreWebView2Controller *created) override
    {
        RECT bounds;

        if (FAILED(result) || !created) return report_failure("Controller callback", FAILED(result) ? result : E_FAIL);
        controller = created;
        controller->AddRef();
        GetClientRect(parent_window, &bounds);
        if (FAILED(result = controller->put_Bounds(bounds))) return report_failure("Set bounds", result);
        if (FAILED(result = controller->put_IsVisible(TRUE))) return report_failure("Make controller visible", result);
        if (FAILED(result = controller->get_CoreWebView2(&webview))) return report_failure("Get CoreWebView2", result);
        if (FAILED(result = webview->add_WebMessageReceived(&page_message, &message_token)))
            return report_failure("Register page message handler", result);
        registered = true;
        if (FAILED(result = webview->NavigateToString(fixture_html))) return report_failure("NavigateToString", result);
        return S_OK;
    }
};

static CreateController create_controller;

struct CreateEnvironment : Handler<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler, &environment_iid>
{
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT result, ICoreWebView2Environment *environment) override
    {
        if (FAILED(result) || !environment) return report_failure("Environment callback", FAILED(result) ? result : E_FAIL);
        result = environment->CreateCoreWebView2Controller(parent_window, &create_controller);
        return FAILED(result) ? report_failure("CreateCoreWebView2Controller", result) : S_OK;
    }
};

static CreateEnvironment create_environment;

static COLORREF sample_page(HWND window, POINT point)
{
    COLORREF color = CLR_INVALID;
    ClientToScreen(window, &point);
    HDC screen = GetDC(nullptr);
    if (!screen) return color;
    HDC sample = CreateCompatibleDC(screen);
    HBITMAP image = CreateCompatibleBitmap(screen, 1, 1);
    if (sample && image)
    {
        HGDIOBJ original = SelectObject(sample, image);
        if (BitBlt(sample, 0, 0, 1, 1, screen, point.x, point.y, SRCCOPY)) color = GetPixel(sample, 0, 0);
        SelectObject(sample, original);
    }
    if (image) DeleteObject(image);
    if (sample) DeleteDC(sample);
    ReleaseDC(nullptr, screen);
    return color;
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    if (message == WM_SIZE && controller)
    {
        RECT bounds;
        GetClientRect(window, &bounds);
        HRESULT result = controller->put_Bounds(bounds);
        if (FAILED(result)) return report_failure("Resize controller", result);
        RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW | RDW_NOCHILDREN);
    }
    else if (message == WM_TIMER && wparam == sample_timer && page_ready)
    {
        if (!rendered && sample_page(window, {500, 150}) == RGB(39, 91, 195))
        {
            rendered = true;
            std::puts("RENDERING_PASSED");
        }
        else if (rendered && sample_page(window, {815, 150}) == RGB(53, 145, 102))
        {
            resized = true;
            KillTimer(window, sample_timer);
            std::puts("RESIZE_PASSED");
        }
    }
    else if (message == WM_TIMER && wparam == deadline_timer)
    {
        if (!rendered) std::puts("WebView2 did not render the test page");
        else if (!resized) std::puts("WebView2 did not repaint after resizing");
        else std::puts("Input did not reach WebView2");
        PostQuitMessage(1);
    }
    else if (message == WM_DESTROY) PostQuitMessage(0);
    return DefWindowProcW(window, message, wparam, lparam);
}

int main()
{
    using create_fn = HRESULT (STDAPICALLTYPE *)(PCWSTR, PCWSTR, ICoreWebView2EnvironmentOptions *,
                                                 ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler *);
    using version_fn = HRESULT (STDAPICALLTYPE *)(PCWSTR, LPWSTR *);
    HMODULE loader;
    create_fn create;
    version_fn version;
    WNDCLASSW cls = {};
    HRESULT result;
    LPWSTR version_text;
    MSG msg;

    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (FAILED(result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
        return report_failure("CoInitializeEx", result), 1;
    loader = LoadLibraryW(L"WebView2Loader.dll");
    if (!loader) return report_failure("LoadLibrary", HRESULT_FROM_WIN32(GetLastError())), 1;
    create = reinterpret_cast<create_fn>(GetProcAddress(loader, "CreateCoreWebView2EnvironmentWithOptions"));
    version = reinterpret_cast<version_fn>(GetProcAddress(loader, "GetAvailableCoreWebView2BrowserVersionString"));
    if (!create || !version) return report_failure("Find WebView2 exports", E_FAIL), 1;
    if (FAILED(result = version(nullptr, &version_text))) return report_failure("Find WebView2 runtime", result), 1;
    std::printf("WebView2 runtime %ls\n", version_text);
    CoTaskMemFree(version_text);

    cls.lpfnWndProc = window_proc;
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    cls.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    cls.lpszClassName = L"SWLBrowserFixture";
    if (!RegisterClassW(&cls)) return report_failure("RegisterClassW", HRESULT_FROM_WIN32(GetLastError())), 1;
    parent_window = CreateWindowW(cls.lpszClassName, L"SWL WebView2 fixture", WS_OVERLAPPEDWINDOW,
                           70, 90, 720, 470, nullptr, nullptr, cls.hInstance, nullptr);
    if (!parent_window) return report_failure("CreateWindowW", HRESULT_FROM_WIN32(GetLastError())), 1;
    ShowWindow(parent_window, SW_SHOW);
    UpdateWindow(parent_window);
    SetTimer(parent_window, sample_timer, 100, nullptr);
    SetTimer(parent_window, deadline_timer, 45000, nullptr);
    result = create(nullptr, L"C:\\swl-test-browser-profile", nullptr, &create_environment);
    if (FAILED(result)) return report_failure("CreateCoreWebView2EnvironmentWithOptions", result), 1;

    while (GetMessageW(&msg, nullptr, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    if (registered) webview->remove_WebMessageReceived(message_token);
    if (webview) webview->Release();
    if (controller) { controller->Close(); controller->Release(); controller = nullptr; }
    DestroyWindow(parent_window);
    CoUninitialize();
    return !(page_ready && rendered && resized && typed);
}
