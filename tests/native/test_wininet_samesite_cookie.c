/*
 * InternetSetCookieEx2 with a domain and with the SameSite attribute. Without them, the sign-in window of
 * the 3DEXPERIENCE connector loses its session.
 *
 * x86_64-w64-mingw32-gcc -O2 -Wall -o samesite.exe test_wininet_samesite_cookie.c
 */
#include <windows.h>
#include <stdio.h>

typedef struct
{
    WCHAR *name, *value, *domain, *path;
    DWORD flags;
    FILETIME expires;
    BOOL expires_set;
} COOKIE2;

enum { SECURE = 0x1, SESSION = 0x2, HTTPONLY = 0x2000,
       SAME_SITE_STRICT = 0x100000, SAME_SITE_LAX = 0x200000 };
enum { NON_SCRIPT = 0x1000 };

static DWORD (WINAPI *set_cookie)(const WCHAR *, const COOKIE2 *, const WCHAR *, DWORD, DWORD *);
static DWORD (WINAPI *get_cookie)(const WCHAR *, const WCHAR *, DWORD, COOKIE2 **, DWORD *);
static void (WINAPI *free_cookies)(COOKIE2 *, DWORD);
static int failures;

/* expected_domain NULL: the cookie has to be refused */
static void test(const char *what, const WCHAR *domain, DWORD flags, const WCHAR *read_url, const WCHAR *expected_domain)
{
    static int count;
    WCHAR name[32];
    COOKIE2 cookie = {name, (WCHAR *)L"value", (WCHAR *)domain, (WCHAR *)L"/", flags | SECURE}, *found = NULL;
    DWORD state = 0, n = 0, err;
    BOOL ok;

    wsprintfW(name, L"swltest%d", ++count);
    if (!(flags & SESSION))
    {
        GetSystemTimeAsFileTime(&cookie.expires);
        cookie.expires.dwHighDateTime += 5000;
        cookie.expires_set = TRUE;
    }
    err = set_cookie(L"https://a.test.example.com/x/y", &cookie, NULL, NON_SCRIPT, &state);
    get_cookie(read_url, name, NON_SCRIPT, &found, &n);
    if (expected_domain)
        ok = !err && n == 1 && !lstrcmpW(found->domain, expected_domain) && found->expires_set == cookie.expires_set &&
             (found->flags & (SECURE | HTTPONLY | SAME_SITE_STRICT | SAME_SITE_LAX)) == cookie.flags - (flags & SESSION);
    else
        ok = err && !n;
    printf("%s: %s: error %lu, state %lu, %lu found\n", ok ? "ok" : "FAIL", what, err, state, n);
    if (!ok) failures++;
    if (found) free_cookies(found, n);
}

int main(void)
{
    static const WCHAR same[] = L"https://a.test.example.com/", other[] = L"https://b.test.example.com/";
    HMODULE wininet = LoadLibraryA("wininet.dll");

    set_cookie = (void *)GetProcAddress(wininet, "InternetSetCookieEx2");
    get_cookie = (void *)GetProcAddress(wininet, "InternetGetCookieEx2");
    free_cookies = (void *)GetProcAddress(wininet, "InternetFreeCookies");

    test("no domain", NULL, HTTPONLY, same, L"a.test.example.com");
    test("SameSite=Lax", NULL, HTTPONLY | SAME_SITE_LAX, same, L"a.test.example.com");
    test("SameSite=Strict", NULL, HTTPONLY | SAME_SITE_STRICT, same, L"a.test.example.com");
    test("session, SameSite=Lax", NULL, HTTPONLY | SAME_SITE_LAX | SESSION, same, L"a.test.example.com");
    test("domain with a dot", L".test.example.com", HTTPONLY, other, L"test.example.com");
    test("domain without a dot", L"test.example.com", HTTPONLY, other, L"test.example.com");
    test("domain, SameSite=Lax", L".test.example.com", HTTPONLY | SAME_SITE_LAX, other, L"test.example.com");
    test("own host as domain", L"a.test.example.com", HTTPONLY, same, L"a.test.example.com");
    test("foreign domain", L"other.org", HTTPONLY, same, NULL);
    test("top-level domain", L".com", HTTPONLY, same, NULL);
    return failures != 0;
}
