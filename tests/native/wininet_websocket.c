/*
 * The WebSocket functions of WinINet, against tests/websocket_server.py.
 *
 * x86_64-w64-mingw32-gcc -O2 -Wall -o wininet_websocket.exe wininet_websocket.c -lwininet
 * wininet_websocket.exe PORT SECURE ASYNC (SECURE and ASYNC: 0 or 1)
 */
#include <windows.h>
#include <wininet.h>
#include <stdio.h>

#define UPGRADE_TO_WEB_SOCKET 126
enum { SEND, RECEIVE, CLOSE, SHUTDOWN };
enum { BINARY, BINARY_FRAGMENT, TEXT, TEXT_FRAGMENT, CLOSED };

typedef struct
{
    INTERNET_ASYNC_RESULT result;
    int operation, type;
    DWORD size;
} RESULT;

static HINTERNET (WINAPI *complete_upgrade)(HINTERNET, DWORD_PTR);
static BOOL (WINAPI *ws_send)(HINTERNET, int, void *, DWORD);
static BOOL (WINAPI *ws_receive)(HINTERNET, void *, DWORD, DWORD *, int *);
static BOOL (WINAPI *ws_close)(HINTERNET, USHORT, void *, DWORD);
static BOOL (WINAPI *query_close)(HINTERNET, USHORT *, void *, DWORD, DWORD *);

/* sending and receiving can go on at the same time */
static HANDLE done[2];
static RESULT results[2];
static BOOL async;
static int failures;
static char big[90000], buffer[100000];

static void check(BOOL ok, const char *what)
{
    if (ok) return;
    printf("FAIL: %s (error %lu)\n", what, GetLastError());
    failures++;
}

static void CALLBACK callback(HINTERNET handle, DWORD_PTR context, DWORD status, void *info, DWORD size)
{
    const RESULT *result = info;
    int i;

    if (status != INTERNET_STATUS_REQUEST_COMPLETE) return;
    i = size >= sizeof(*result) && (result->operation == RECEIVE || result->operation == CLOSE);
    memset(&results[i], 0, sizeof(results[i]));
    memcpy(&results[i], info, min(size, sizeof(*result)));
    SetEvent(done[i]);
}

static BOOL finish(BOOL ok, int i)
{
    if (ok || !async) return ok;
    if (GetLastError() != ERROR_IO_PENDING) return FALSE;
    if (WaitForSingleObject(done[i], 5000))
    {
        SetLastError(ERROR_TIMEOUT);
        return FALSE;
    }
    SetLastError(results[i].result.dwError);
    /* for received data, dwResult is the number of bytes */
    return !results[i].result.dwError;
}

/* receive a whole message, returns its type or -1 */
static int receive_data(HINTERNET socket, DWORD *total)
{
    DWORD size;
    int type;

    for (*total = 0;; )
    {
        size = 0;
        type = -1;
        if (!finish(ws_receive(socket, buffer + *total, sizeof(buffer) - *total, &size, &type), 1)) return -1;
        if (async)
        {
            size = results[1].size;
            type = results[1].type;
        }
        *total += size;
        if (type != BINARY_FRAGMENT && type != TEXT_FRAGMENT) return type;
    }
}

static void expect(HINTERNET socket, int type, const void *data, DWORD size, const char *what)
{
    DWORD received;

    check(receive_data(socket, &received) == type && received == size && !memcmp(buffer, data, size), what);
}

static BOOL send_data(HINTERNET socket, int type, const void *data, DWORD size)
{
    return finish(ws_send(socket, type, (void *)data, size), 0);
}

static HINTERNET open_socket(HINTERNET session, BOOL secure)
{
    DWORD status = 0, size = sizeof(status), flags = SECURITY_FLAG_IGNORE_UNKNOWN_CA | SECURITY_FLAG_IGNORE_CERT_CN_INVALID;
    HINTERNET request = HttpOpenRequestW(session, L"GET", L"/test", NULL, NULL, NULL, INTERNET_FLAG_RELOAD |
                                         INTERNET_FLAG_KEEP_CONNECTION | (secure ? INTERNET_FLAG_SECURE : 0), 1);
    HINTERNET socket;

    if (secure) InternetSetOptionW(request, INTERNET_OPTION_SECURITY_FLAGS, &flags, sizeof(flags));
    check(InternetSetOptionW(request, UPGRADE_TO_WEB_SOCKET, NULL, 0), "option");
    check(finish(HttpSendRequestW(request, NULL, 0, NULL, 0), 0), "request");
    HttpQueryInfoW(request, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &status, &size, NULL);
    check(status == 101, "status 101");
    socket = complete_upgrade(request, 2);
    check(socket != NULL, "upgrade");
    InternetCloseHandle(request);  /* not needed any more */
    expect(socket, TEXT, "hello", 5, "first message, sent together with the headers");
    return socket;
}

static DWORD WINAPI close_later(void *handle)
{
    Sleep(500);
    InternetCloseHandle(handle);
    return 0;
}

int main(int argc, char **argv)
{
    HMODULE wininet = LoadLibraryA("wininet.dll");
    HINTERNET internet, session, socket;
    BOOL secure = atoi(argv[2]);
    char reason[124];
    USHORT status;
    DWORD i, size;

    complete_upgrade = (void *)GetProcAddress(wininet, "HttpWebSocketCompleteUpgrade");
    ws_send = (void *)GetProcAddress(wininet, "HttpWebSocketSend");
    ws_receive = (void *)GetProcAddress(wininet, "HttpWebSocketReceive");
    ws_close = (void *)GetProcAddress(wininet, "HttpWebSocketClose");
    query_close = (void *)GetProcAddress(wininet, "HttpWebSocketQueryCloseStatus");
    if (!complete_upgrade)
    {
        printf("FAIL: wininet has no WebSocket functions\n");
        return 1;
    }

    async = atoi(argv[3]);
    for (i = 0; i < 2; i++) done[i] = CreateEventA(NULL, FALSE, FALSE, NULL);
    for (i = 0; i < sizeof(big); i++) big[i] = 'a' + i % 23;
    internet = InternetOpenW(L"swltest", INTERNET_OPEN_TYPE_DIRECT, NULL, NULL, async ? INTERNET_FLAG_ASYNC : 0);
    InternetSetStatusCallbackW(internet, callback);
    session = InternetConnectW(internet, L"127.0.0.1", atoi(argv[1]), NULL, NULL, INTERNET_SERVICE_HTTP, 0, 3);

    /* the server sends everything back */
    socket = open_socket(session, secure);
    check(send_data(socket, TEXT, "text", 4), "send text");
    expect(socket, TEXT, "text", 4, "text");
    check(send_data(socket, BINARY, "\0\1\2", 3), "send binary");
    expect(socket, BINARY, "\0\1\2", 3, "binary");
    check(send_data(socket, TEXT_FRAGMENT, "par", 3) && send_data(socket, TEXT, "ts", 2), "send fragments");
    expect(socket, TEXT, "parts", 5, "sent in fragments");
    check(send_data(socket, BINARY, big, sizeof(big)), "send 90000 bytes");
    expect(socket, BINARY, big, sizeof(big), "90000 bytes");
    check(send_data(socket, TEXT, "ping", 4), "send ping");
    expect(socket, TEXT, "ping", 4, "message after a ping");
    check(send_data(socket, TEXT, "split", 5), "send split");
    expect(socket, TEXT, "one two three", 13, "received in fragments");
    check(!query_close(socket, &status, reason, sizeof(reason), &size), "no close status before the end");
    check(finish(ws_close(socket, 1000, (void *)"done", 4), 1), "close");
    check(query_close(socket, &status, reason, sizeof(reason), &size) && status == 1000 && size == 4 &&
          !memcmp(reason, "done", 4), "close status");
    InternetCloseHandle(socket);

    socket = open_socket(session, secure);
    check(send_data(socket, TEXT, "bye", 3), "send bye");
    check(receive_data(socket, &size) == CLOSED, "closed by the server");
    check(query_close(socket, &status, reason, sizeof(reason), &size) && status == 1001 && size == 7 &&
          !memcmp(reason, "see you", 7), "close status of the server");
    InternetCloseHandle(socket);

    socket = open_socket(session, secure);
    check(send_data(socket, TEXT, "drop", 4), "send drop");
    check(receive_data(socket, &size) == -1, "lost connection");
    InternetCloseHandle(socket);

    socket = open_socket(session, secure);
    CloseHandle(CreateThread(NULL, 0, close_later, socket, 0, NULL));
    i = GetTickCount();
    check(receive_data(socket, &size) == -1 && GetTickCount() - i < 3000, "handle closed while waiting");

    InternetCloseHandle(session);
    InternetCloseHandle(internet);
    if (!failures) printf("ok: WebSocket%s%s\n", secure ? ", TLS" : "", async ? ", asynchronous" : "");
    return failures != 0;
}
