/* Exercise InternetErrorDlg with loopback HTTP responses and dismiss any test dialog. */
#include <winsock2.h>
#include <windows.h>
#include <wininet.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

struct response
{
    SOCKET listener;
    char text[512];
};

struct auth_case
{
    const char *title, *headers;
    DWORD status, error;
    BOOL dialog;
};

static BOOL dialog_seen;

static DWORD WINAPI serve_response(void *argument)
{
    struct response *response = argument;
    SOCKET client = accept(response->listener, NULL, NULL);
    char buffer[2048];
    int total = 0, count, sent = 0, length;

    if (client == INVALID_SOCKET) return 1;
    while ((count = recv(client, buffer + total, sizeof(buffer) - total - 1, 0)) > 0)
    {
        total += count;
        buffer[total] = 0;
        if (strstr(buffer, "\r\n\r\n"))
        {
            length = strlen(response->text);
            while (sent < length && (count = send(client, response->text + sent, length - sent, 0)) > 0)
                sent += count;
            closesocket(client);
            return sent != length;
        }
    }
    closesocket(client);
    return 1;
}

static BOOL CALLBACK dismiss_dialog(HWND window, LPARAM owner)
{
    WCHAR name[16];

    if (GetWindow(window, GW_OWNER) != (HWND)owner ||
        !GetClassNameW(window, name, 16) || wcscmp(name, L"#32770")) return TRUE;
    dialog_seen = TRUE;
    PostMessageW(window, WM_COMMAND, IDCANCEL, 0);
    return FALSE;
}

static void CALLBACK poll_dialog(HWND owner, UINT message, UINT_PTR timer, DWORD time)
{
    (void)message;
    (void)timer;
    (void)time;
    EnumThreadWindows(GetCurrentThreadId(), dismiss_dialog, (LPARAM)owner);
}

static BOOL test_case(HWND owner, const struct auth_case *test)
{
    struct sockaddr_in address = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    HINTERNET internet = NULL, connection = NULL, request = NULL;
    BOOL proxy = test->status == 407, passed = FALSE, tested = FALSE;
    struct response response;
    DWORD status, size = sizeof(status), server_status, result;
    int address_size = sizeof(address);
    HANDLE server = NULL;
    char proxy_address[32];

    response.listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (response.listener == INVALID_SOCKET) return FALSE;
    if (bind(response.listener, (struct sockaddr *)&address, sizeof(address)) ||
        listen(response.listener, 1) ||
        getsockname(response.listener, (struct sockaddr *)&address, &address_size)) goto done;

    snprintf(response.text, sizeof(response.text),
             "HTTP/1.1 %lu %s\r\n%sContent-Length: 0\r\nConnection: close\r\n\r\n",
             (unsigned long)test->status, proxy ? "Proxy Authentication Required" : "Unauthorized", test->headers);
    if (!(server = CreateThread(NULL, 0, serve_response, &response, 0, NULL))) goto done;
    snprintf(proxy_address, sizeof(proxy_address), "127.0.0.1:%u", ntohs(address.sin_port));
    internet = InternetOpenA("SWL auth test", proxy ? INTERNET_OPEN_TYPE_PROXY : INTERNET_OPEN_TYPE_DIRECT,
                             proxy ? proxy_address : NULL, NULL, 0);
    if (!internet) goto done;
    connection = InternetConnectA(internet, proxy ? "127.0.0.2" : "127.0.0.1",
                                  proxy ? 80 : ntohs(address.sin_port), NULL, NULL, INTERNET_SERVICE_HTTP, 0, 0);
    if (!connection) goto done;
    request = HttpOpenRequestA(connection, "GET", "/", NULL, NULL, NULL,
                               INTERNET_FLAG_NO_AUTH | INTERNET_FLAG_NO_CACHE_WRITE, 0);
    if (!request || !HttpSendRequestA(request, NULL, 0, NULL, 0) ||
        !HttpQueryInfoA(request, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &status, &size, NULL) ||
        status != test->status || WaitForSingleObject(server, 3000) != WAIT_OBJECT_0 ||
        !GetExitCodeThread(server, &server_status) || server_status) goto done;

    dialog_seen = FALSE;
    if (!SetTimer(owner, 1, 20, poll_dialog)) goto done;
    result = InternetErrorDlg(owner, request, test->error, FLAGS_ERROR_UI_FILTER_FOR_ERRORS, NULL);
    KillTimer(owner, 1);
    tested = TRUE;
    size = sizeof(status);
    passed = dialog_seen == test->dialog && (dialog_seen || result == test->error) &&
             HttpQueryInfoA(request, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &status, &size, NULL) &&
             status == test->status;
    printf("%s: %s (%s, return %lu)\n", test->title, passed ? "pass" : "fail",
           dialog_seen ? "dialog opened" : "no dialog", (unsigned long)result);

done:
    if (!tested) fprintf(stderr, "%s: could not complete the loopback test\n", test->title);
    if (request) InternetCloseHandle(request);
    if (connection) InternetCloseHandle(connection);
    if (internet) InternetCloseHandle(internet);
    closesocket(response.listener);
    if (server)
    {
        if (WaitForSingleObject(server, 3000) != WAIT_OBJECT_0) ExitProcess(1);
        CloseHandle(server);
    }
    return passed;
}

int main(void)
{
    static const struct auth_case cases[] = {
        {"401 without challenge", "", 401, ERROR_SUCCESS, FALSE},
        {"401 with empty challenge", "WWW-Authenticate:\r\n", 401, ERROR_SUCCESS, FALSE},
        {"401 with whitespace-only challenge", "WWW-Authenticate: \t \r\n", 401, ERROR_SUCCESS, FALSE},
        {"401 with empty challenge list", "WWW-Authenticate: , ,\r\n", 401, ERROR_SUCCESS, FALSE},
        {"401 with proxy challenge", "Proxy-Authenticate: Basic realm=\"Test\"\r\n", 401, ERROR_SUCCESS, FALSE},
        {"401 with Basic challenge", "WWW-Authenticate: Basic realm=\"Test\"\r\n", 401, ERROR_SUCCESS, TRUE},
        {"401 with later Basic challenge", "WWW-Authenticate:\r\nWWW-Authenticate: Basic realm=\"Test\"\r\n",
         401, ERROR_SUCCESS, TRUE},
        {"407 without challenge", "", 407, ERROR_SUCCESS, FALSE},
        {"407 with empty challenge", "Proxy-Authenticate:\r\n", 407, ERROR_SUCCESS, FALSE},
        {"407 with origin challenge", "WWW-Authenticate: Basic realm=\"Test\"\r\n", 407, ERROR_SUCCESS, FALSE},
        {"407 with Basic challenge", "Proxy-Authenticate: Basic realm=\"Test\"\r\n", 407, ERROR_SUCCESS, TRUE},
        {"Explicit password error without challenge", "", 401, ERROR_INTERNET_INCORRECT_PASSWORD, FALSE},
    };
    HWND owner;
    WSADATA data;
    BOOL passed = TRUE;
    unsigned int i;

    setvbuf(stdout, NULL, _IONBF, 0);
    if (WSAStartup(MAKEWORD(2, 2), &data)) return 1;
    owner = CreateWindowW(L"STATIC", L"SWL authentication test", WS_OVERLAPPEDWINDOW,
                          40, 50, 320, 220, NULL, NULL, NULL, NULL);
    if (!owner) return 1;
    for (i = 0; i < sizeof(cases) / sizeof(*cases); i++) passed = test_case(owner, &cases[i]) && passed;
    DestroyWindow(owner);
    WSACleanup();
    return !passed;
}
