#include <windows.h>
#include <wincrypt.h>
#include <wininet.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static PCCERT_CONTEXT trust_test_root(void)
{
    BYTE der[4096];
    HANDLE file;
    DWORD size;
    HCERTSTORE store;
    PCCERT_CONTEXT context = NULL;

    file = CreateFileW(L"C:\\swl-test-root.der", GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) return NULL;
    if (!ReadFile(file, der, sizeof(der), &size, NULL) || !size)
    {
        CloseHandle(file);
        return NULL;
    }
    CloseHandle(file);
    store = CertOpenStore(CERT_STORE_PROV_SYSTEM_W, 0, 0, CERT_SYSTEM_STORE_CURRENT_USER, L"ROOT");
    if (!store) return NULL;
    CertAddEncodedCertificateToStore(store, X509_ASN_ENCODING, der, size, CERT_STORE_ADD_REPLACE_EXISTING, &context);
    CertCloseStore(store, 0);
    return context;
}

static BOOL set_samples(const WCHAR *origin)
{
    return InternetSetCookieW(origin, L"ordinary", L"fixture; Path=/session") &&
           InternetSetCookieW(origin, L"protected", L"fixture; Path=/session; SeCuRe");
}

static BOOL check_cookie_api(const WCHAR *url, BOOL expect_secure)
{
    WCHAR cookies[512];
    DWORD size = sizeof(cookies) / sizeof(*cookies);
    BOOL passed = InternetGetCookieW(url, NULL, cookies, &size) && wcsstr(cookies, L"ordinary=fixture") &&
                  !!wcsstr(cookies, L"protected=fixture") == expect_secure;

    printf("Cookie getter for %s: %s\n", expect_secure ? "HTTPS" : "HTTP", passed ? "pass" : "fail");
    return passed;
}

static BOOL check_request(HINTERNET session, const char *label, const WCHAR *url,
                          const WCHAR *headers, DWORD extra_flags, const char *expected)
{
    HINTERNET request;
    DWORD status = 0, status_size = sizeof(status), received = 0, total = 0, error;
    char body[96] = {0};
    BOOL passed;

    request = InternetOpenUrlW(session, url, headers, headers ? lstrlenW(headers) : 0,
                               INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_NO_UI | extra_flags, 0);
    if (!request)
    {
        printf("%s: fail (WinINet error %lu)\n", label, GetLastError());
        return FALSE;
    }
    passed = HttpQueryInfoW(request, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &status, &status_size, NULL);
    if (passed)
    {
        while ((passed = InternetReadFile(request, body + total, sizeof(body) - total - 1, &received)) && received)
            total += received;
    }
    error = passed ? 0 : GetLastError();
    passed = passed && status == 200 && !strcmp(body, expected);
    printf("%s: %s (status %lu, error %lu, fixture flags [%s])\n",
           label, passed ? "pass" : "fail", status, error, body);
    InternetCloseHandle(request);
    return passed;
}

int main(int argc, char **argv)
{
    PCCERT_CONTEXT root;
    HINTERNET direct, proxy;
    WCHAR http[96], https[96], redirect[96], outside[96], tunnel[96], proxy_address[48];
    BOOL passed;

    if (argc != 4) return 1;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (!(root = trust_test_root()))
    {
        fputs("Could not load the disposable test root certificate.\n", stderr);
        return 1;
    }
    swprintf(http, sizeof(http) / sizeof(*http), L"http://127.0.0.1:%d/session/check", atoi(argv[1]));
    swprintf(https, sizeof(https) / sizeof(*https), L"https://127.0.0.1:%d/session/check", atoi(argv[2]));
    swprintf(redirect, sizeof(redirect) / sizeof(*redirect), L"https://127.0.0.1:%d/session/redirect", atoi(argv[2]));
    swprintf(outside, sizeof(outside) / sizeof(*outside), L"http://127.0.0.1:%d/outside", atoi(argv[1]));
    swprintf(tunnel, sizeof(tunnel) / sizeof(*tunnel), L"https://127.0.0.2/session/tunnel");
    swprintf(proxy_address, sizeof(proxy_address) / sizeof(*proxy_address), L"127.0.0.1:%d", atoi(argv[3]));

    direct = InternetOpenW(L"SWL cookie conformance", INTERNET_OPEN_TYPE_DIRECT, NULL, NULL, 0);
    proxy = InternetOpenW(L"SWL cookie conformance", INTERNET_OPEN_TYPE_PROXY, proxy_address, NULL, 0);
    passed = direct && proxy && set_samples(https) && set_samples(tunnel);
    if (passed)
    {
        passed = check_cookie_api(https, TRUE);
        passed = check_cookie_api(http, FALSE) && passed;
        passed = check_request(direct, "HTTPS request", https, NULL, 0, "ordinary=1 protected=1 manual=0") && passed;
        passed = check_request(direct, "HTTP request", http, NULL, 0, "ordinary=1 protected=0 manual=0") && passed;
        passed = check_request(direct, "Redirect re-evaluates the cookie path and transport", redirect, NULL,
                               INTERNET_FLAG_IGNORE_REDIRECT_TO_HTTP, "ordinary=0 protected=0 manual=0") && passed;
        passed = check_request(direct, "Explicit cookie header", outside, L"Cookie: manual=fixture\r\n",
                               INTERNET_FLAG_NO_COOKIES, "ordinary=0 protected=0 manual=1") && passed;
        passed = check_request(proxy, "Proxy tunnel adds cookies after TLS", tunnel, NULL, 0,
                               "ordinary=1 protected=1 manual=0") && passed;
    }
    if (direct) InternetCloseHandle(direct);
    if (proxy) InternetCloseHandle(proxy);
    CertDeleteCertificateFromStore(root);
    return !passed;
}
