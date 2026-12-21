/* Exercise the WinINet structured cookie APIs without opening a network connection. */
#include <windows.h>
#include <wininet.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#ifndef INTERNET_COOKIE_HOST_ONLY
#define INTERNET_COOKIE_HOST_ONLY 0x00004000
#endif
#ifndef INTERNET_COOKIE_APPLY_HOST_ONLY
#define INTERNET_COOKIE_APPLY_HOST_ONLY 0x00008000
#endif
#ifndef INTERNET_COOKIE_SAME_SITE_STRICT
#define INTERNET_COOKIE_SAME_SITE_STRICT 0x00100000
#endif

struct cookie2
{
    WCHAR *name, *value, *domain, *path;
    DWORD flags;
    FILETIME expires;
    BOOL expires_set;
};

static DWORD (WINAPI *set_cookie2)(const WCHAR *, const struct cookie2 *, const WCHAR *, DWORD, DWORD *);
static DWORD (WINAPI *get_cookies2)(const WCHAR *, const WCHAR *, DWORD, struct cookie2 **, DWORD *);
static void (WINAPI *free_cookies)(struct cookie2 *, DWORD);

static const WCHAR origin[] = L"https://app.swl.test/documents/item?query=/public/";
static const WCHAR https[] = L"https://app.swl.test/documents/item";
static const WCHAR http[] = L"http://app.swl.test/documents/item";
static const WCHAR subdomain[] = L"https://sub.app.swl.test/documents/item";
static const WCHAR other_path[] = L"https://app.swl.test/public/item";
static const WCHAR similar_path[] = L"https://app.swl.test/documents-extra/item";

static BOOL setting(const char *label, const WCHAR *url, const struct cookie2 *cookie,
                    DWORD source_flags, DWORD expected_result, DWORD expected_state)
{
    DWORD state = ~0u;
    DWORD result = set_cookie2(url, cookie, NULL, source_flags, &state);
    BOOL passed = result == expected_result && state == expected_state;

    printf("%s: %s (%lu, state %lu)\n", label, passed ? "pass" : "fail", result, state);
    return passed;
}

static BOOL lookup(const char *label, const WCHAR *url, const WCHAR *name, DWORD access_flags,
                   const WCHAR *expected_value, DWORD expected_flags, const WCHAR *expected_path)
{
    struct cookie2 *cookies = NULL;
    DWORD count = 0;
    DWORD result = get_cookies2(url, name, access_flags, &cookies, &count);
    BOOL passed;

    if (!expected_value) passed = result == ERROR_NO_MORE_ITEMS && !count && !cookies;
    else passed = result == ERROR_SUCCESS && count == 1 && cookies &&
                  !wcscmp(cookies[0].name, name) && !wcscmp(cookies[0].value, expected_value) &&
                  (cookies[0].flags & expected_flags) == expected_flags &&
                  cookies[0].expires_set == !(expected_flags & INTERNET_COOKIE_IS_SESSION) &&
                  !wcscmp(cookies[0].domain, L"app.swl.test") && !wcscmp(cookies[0].path, expected_path);
    printf("%s: %s (%lu, count %lu)\n", label, passed ? "pass" : "fail", result, count);
    if (cookies) free_cookies(cookies, count);
    return passed;
}

static FILETIME shifted_expiry(BOOL future)
{
    FILETIME time;
    ULARGE_INTEGER value;
    const ULONGLONG day = 86400ULL * 10000000ULL;

    GetSystemTimeAsFileTime(&time);
    value.LowPart = time.dwLowDateTime;
    value.HighPart = time.dwHighDateTime;
    if (future) value.QuadPart += day;
    else value.QuadPart -= day;
    time.dwLowDateTime = value.LowPart;
    time.dwHighDateTime = value.HighPart;
    return time;
}

static BOOL inspect_policy_failure(void)
{
    struct cookie2 *cookies = (struct cookie2 *)1;
    DWORD count = 7;
    DWORD result = get_cookies2(https, L"private", INTERNET_COOKIE_THIRD_PARTY, &cookies, &count);
    BOOL passed = result == ERROR_NOT_SUPPORTED && !cookies && !count;

    printf("Unsupported retrieval policy leaves the output empty: %s (%lu)\n", passed ? "pass" : "fail", result);
    return passed;
}

static BOOL inspect_multiple_cookies(void)
{
    struct cookie2 *cookies = NULL;
    DWORD count = 0;
    DWORD result = get_cookies2(https, NULL, 0, &cookies, &count);
    BOOL passed = result == ERROR_SUCCESS && count == 2 && cookies &&
                  !wcscmp(cookies[0].name, L"session") && !wcscmp(cookies[1].name, L"persistent") &&
                  !wcscmp(cookies[0].path, L"/documents/") && !wcscmp(cookies[1].path, L"/documents");

    printf("An unfiltered read returns both allowed cookies: %s (%lu, count %lu)\n",
           passed ? "pass" : "fail", result, count);
    if (cookies) free_cookies(cookies, count);
    return passed;
}

static BOOL exercise(void)
{
    struct cookie2 cookie = {.name = L"private", .value = L"fixture", .flags = INTERNET_COOKIE_HTTPONLY |
                            INTERNET_COOKIE_IS_SECURE};
    const DWORD private_flags = INTERNET_COOKIE_IS_SESSION | INTERNET_COOKIE_HOST_ONLY |
                                INTERNET_COOKIE_HTTPONLY | INTERNET_COOKIE_IS_SECURE;
    const DWORD session_flags = INTERNET_COOKIE_IS_SESSION | INTERNET_COOKIE_HOST_ONLY;
    BOOL passed;

    passed = setting("Script cannot set HttpOnly", origin, &cookie, 0, ERROR_INVALID_OPERATION, COOKIE_STATE_REJECT);
    passed = setting("Secure cookie requires HTTPS", http, &cookie, INTERNET_COOKIE_NON_SCRIPT,
                     ERROR_INVALID_OPERATION, COOKIE_STATE_REJECT) && passed;
    passed = setting("Store a non-script Secure cookie", origin, &cookie,
                     INTERNET_COOKIE_NON_SCRIPT | INTERNET_COOKIE_APPLY_HOST_ONLY,
                     ERROR_SUCCESS, COOKIE_STATE_ACCEPT) && passed;
    passed = lookup("Non-script read includes the Secure cookie and its metadata", https, cookie.name,
                    INTERNET_COOKIE_NON_SCRIPT, L"fixture", private_flags, L"/documents/") && passed;
    passed = lookup("Script read filters HttpOnly", https, cookie.name, 0, NULL, 0, NULL) && passed;
    passed = lookup("HTTP read filters Secure", http, cookie.name, INTERNET_COOKIE_NON_SCRIPT, NULL, 0, NULL) && passed;
    passed = lookup("Another path filters the cookie", other_path, cookie.name, INTERNET_COOKIE_NON_SCRIPT,
                    NULL, 0, NULL) && passed;
    passed = lookup("Cookie names remain case-sensitive", https, L"PRIVATE", INTERNET_COOKIE_NON_SCRIPT,
                    NULL, 0, NULL) && passed;

    cookie.flags = 0;
    cookie.value = L"replacement";
    passed = setting("Script cannot overwrite HttpOnly", origin, &cookie, 0,
                     ERROR_INVALID_OPERATION, COOKIE_STATE_REJECT) && passed;
    passed = lookup("Rejected overwrite leaves the original cookie", https, cookie.name, INTERNET_COOKIE_NON_SCRIPT,
                    L"fixture", private_flags, L"/documents/") && passed;

    cookie.name = L"unscoped";
    cookie.domain = L"swl.test";
    passed = setting("A broader domain is unsupported", https, &cookie, INTERNET_COOKIE_NON_SCRIPT,
                     ERROR_NOT_SUPPORTED, COOKIE_STATE_UNKNOWN) && passed;
    cookie.domain = NULL;
    passed = setting("Third-party policy is unsupported", https, &cookie, INTERNET_COOKIE_THIRD_PARTY,
                     ERROR_NOT_SUPPORTED, COOKIE_STATE_UNKNOWN) && passed;
    cookie.flags = INTERNET_COOKIE_SAME_SITE_STRICT;
    passed = setting("Unsupported SameSite metadata is not silently discarded", https, &cookie, 0,
                     ERROR_NOT_SUPPORTED, COOKIE_STATE_UNKNOWN) && passed;
    passed = inspect_policy_failure() && passed;

    cookie.name = L"seed";
    cookie.value = L"neighbor";
    cookie.flags = 0;
    passed = setting("Create an independent subdomain cookie", subdomain, &cookie, 0,
                     ERROR_SUCCESS, COOKIE_STATE_ACCEPT) && passed;
    passed = lookup("Subdomain cannot read the origin's cookie", subdomain, L"private", INTERNET_COOKIE_NON_SCRIPT,
                    NULL, 0, NULL) && passed;

    cookie.name = L"session";
    cookie.value = L"present";
    cookie.domain = L"APP.SWL.TEST";
    cookie.path = L"/documents/";
    cookie.flags = INTERNET_COOKIE_HOST_ONLY;
    passed = setting("Explicit host-only session cookie", https, &cookie, 0, ERROR_SUCCESS, COOKIE_STATE_ACCEPT) && passed;
    passed = lookup("Session cookie metadata", https, cookie.name, 0, L"present", session_flags, L"/documents/") && passed;

    cookie.name = L"persistent";
    cookie.domain = NULL;
    cookie.path = L"/documents";
    cookie.flags = 0;
    cookie.expires = shifted_expiry(TRUE);
    cookie.expires_set = TRUE;
    passed = setting("Store a persistent cookie", https, &cookie, 0, ERROR_SUCCESS, COOKIE_STATE_ACCEPT) && passed;
    passed = lookup("A similarly named directory is outside the cookie path", similar_path, cookie.name,
                    0, NULL, 0, NULL) && passed;
    passed = inspect_multiple_cookies() && passed;
    return passed;
}

static BOOL check_restart(void)
{
    struct cookie2 expiration = {.name = L"persistent", .path = L"/documents", .expires_set = TRUE};
    BOOL passed = lookup("Persistent cookie survives a process restart", https, expiration.name, 0,
                         L"present", INTERNET_COOKIE_HOST_ONLY, L"/documents");

    passed = lookup("Session cookie ends with the original process", https, L"session", 0, NULL, 0, NULL) && passed;
    expiration.expires = shifted_expiry(FALSE);
    passed = setting("An expired replacement deletes the cookie", https, &expiration, 0,
                     ERROR_SUCCESS, COOKIE_STATE_ACCEPT) && passed;
    passed = lookup("Expired cookie is absent", https, expiration.name, 0, NULL, 0, NULL) && passed;
    return passed;
}

int main(int argc, char **argv)
{
    HMODULE wininet = LoadLibraryW(L"wininet.dll");

    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc != 2 || !wininet) return 1;
    set_cookie2 = (void *)GetProcAddress(wininet, "InternetSetCookieEx2");
    get_cookies2 = (void *)GetProcAddress(wininet, "InternetGetCookieEx2");
    free_cookies = (void *)GetProcAddress(wininet, "InternetFreeCookies");
    if (!set_cookie2 || !get_cookies2 || !free_cookies)
    {
        fputs("Structured cookie APIs are missing from this WinINet build.\n", stderr);
        return 1;
    }
    if (!strcmp(argv[1], "exercise")) return !exercise();
    if (!strcmp(argv[1], "restart")) return !check_restart();
    return 1;
}
