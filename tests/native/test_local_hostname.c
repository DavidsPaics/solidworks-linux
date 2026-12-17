/* Check local computer-name lookup against the namespace's synthetic hosts file. */
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdio.h>
#include <string.h>

static BOOL check_lookup(const char *label, const char *name, int flags, const char *expected)
{
    struct addrinfo hints = {0}, *result = NULL;
    BOOL passed;
    int ret;

    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = flags;
    ret = getaddrinfo(name, "8512", &hints, &result);
    if (expected)
    {
        const struct sockaddr_in *address = result ? (const struct sockaddr_in *)result->ai_addr : NULL;

        passed = !ret && address && result->ai_family == AF_INET &&
                 address->sin_port == htons(8512) && address->sin_addr.s_addr == inet_addr(expected);
    }
    else passed = ret == WSAHOST_NOT_FOUND;
    printf("%s: %s (%d)\n", label, passed ? "pass" : "fail", ret);
    if (result) freeaddrinfo(result);
    return passed;
}

static BOOL check_wide_lookup(const char *expected)
{
    WCHAR name[MAX_COMPUTERNAME_LENGTH + 1];
    ADDRINFOW hints = {0}, *result = NULL;
    DWORD size = sizeof(name) / sizeof(*name);
    const struct sockaddr_in *address;
    BOOL passed;
    int ret;

    if (!GetComputerNameW(name, &size)) return FALSE;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    ret = GetAddrInfoW(name, L"8512", &hints, &result);
    address = result ? (const struct sockaddr_in *)result->ai_addr : NULL;
    passed = !ret && address && result->ai_family == AF_INET &&
             address->sin_port == htons(8512) && address->sin_addr.s_addr == inet_addr(expected);
    printf("Wide local computer name: %s (%d)\n", passed ? "pass" : "fail", ret);
    if (result) FreeAddrInfoW(result);
    return passed;
}

static BOOL check_custom_computer_name(const char *original)
{
    const char custom[] = "SWL-CUSTOM-HOST";
    HKEY key;
    BOOL passed;

    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "System\\CurrentControlSet\\Control\\ComputerName\\ActiveComputerName",
                      0, KEY_SET_VALUE, &key)) return FALSE;
    if (RegSetValueExA(key, "ComputerName", 0, REG_SZ, (const BYTE *)custom, sizeof(custom)))
    {
        RegCloseKey(key);
        return FALSE;
    }
    passed = check_lookup("A renamed computer does not keep the old alias", original, 0, NULL);
    passed = !RegSetValueExA(key, "ComputerName", 0, REG_SZ, (const BYTE *)original, strlen(original) + 1) && passed;
    RegCloseKey(key);
    return passed;
}

int main(int argc, char **argv)
{
    static const char hostname[] = "swl-long-test-hostname";
    char name[MAX_COMPUTERNAME_LENGTH + 1], dns[256];
    DWORD size = sizeof(name), dns_size = sizeof(dns);
    const char *expected;
    WSADATA data;
    BOOL passed, collision;

    if (argc != 2 || (strcmp(argv[1], "fallback") && strcmp(argv[1], "collision"))) return 1;
    collision = !strcmp(argv[1], "collision");
    expected = collision ? "127.0.0.77" : "127.0.0.42";
    if (WSAStartup(MAKEWORD(2, 2), &data) || !GetComputerNameA(name, &size) ||
        !GetComputerNameExA(ComputerNamePhysicalDnsHostname, dns, &dns_size) ||
        size != MAX_COMPUTERNAME_LENGTH || _strnicmp(name, hostname, size) || strcmp(dns, hostname))
    {
        fputs("The private namespace did not initialize the expected computer names.\n", stderr);
        return 1;
    }

    passed = check_lookup("Full DNS name", dns, AI_CANONNAME, "127.0.0.42");
    passed = check_lookup(collision ? "Existing resolver entry keeps precedence" : "Truncated local computer name",
                          name, AI_CANONNAME, expected) && passed;
    passed = check_wide_lookup(expected) && passed;
    passed = check_lookup("Numeric-only lookup rejects a name", name, AI_NUMERICHOST, NULL) && passed;
    passed = check_lookup("An unrelated name stays unresolved", "missing-swl-test-host", 0, NULL) && passed;
    if (!collision) passed = check_custom_computer_name(name) && passed;

    WSACleanup();
    return !passed;
}
