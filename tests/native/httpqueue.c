/*
 * httpqueue.exe: HttpShutdownRequestQueue ends the calls that wait for a request.
 *
 * Wine had no such function. A program that called it was ended, for example the service of the 3DEXPERIENCE
 * Launcher when it was stopped (issue 163).
 *
 * Exit 0 if a waiting call returns ERROR_OPERATION_ABORTED. Build:
 *   x86_64-w64-mingw32-gcc -O2 -o httpqueue.exe httpqueue.c -lhttpapi
 */
#include <stdio.h>
#include <winsock2.h>
#include <windows.h>
#include <http.h>

static int failures;
static HANDLE queue;

static void check( const char *what, ULONG got, ULONG expected )
{
    printf( "%s %s: %lu\n", got == expected ? "ok    " : "NOT OK", what, got );
    if (got != expected) failures++;
}

static DWORD CALLBACK wait_for_request( void *arg )
{
    static BYTE buffer[4096];
    ULONG size;

    return HttpReceiveHttpRequest( queue, HTTP_NULL_ID, 0, (HTTP_REQUEST *)buffer, sizeof(buffer), &size, NULL );
}

int main( void )
{
    HTTPAPI_VERSION version = HTTPAPI_VERSION_2;
    HANDLE thread;
    DWORD code = 0;

    setvbuf( stdout, NULL, _IONBF, 0 );
    check( "HttpInitialize", HttpInitialize( version, HTTP_INITIALIZE_SERVER, NULL ), 0 );
    check( "HttpCreateRequestQueue", HttpCreateRequestQueue( version, NULL, NULL, 0, &queue ), 0 );
    thread = CreateThread( NULL, 0, wait_for_request, NULL, 0, NULL );
    check( "the call waits", WaitForSingleObject( thread, 500 ), WAIT_TIMEOUT );
    check( "HttpShutdownRequestQueue", HttpShutdownRequestQueue( queue ), 0 );
    check( "the call has ended", WaitForSingleObject( thread, 5000 ), WAIT_OBJECT_0 );
    GetExitCodeThread( thread, &code );
    check( "its result", code, ERROR_OPERATION_ABORTED );
    check( "HttpCloseRequestQueue", HttpCloseRequestQueue( queue ), 0 );
    HttpTerminate( HTTP_INITIALIZE_SERVER, NULL );
    printf( "%d failures\n", failures );
    return failures != 0;
}
