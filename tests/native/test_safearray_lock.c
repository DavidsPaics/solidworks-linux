/* An array whose lock counter is already beyond the limit must be refused without writing to it.
 *
 * SOLIDWORKS returns an empty VARIANT with a stale pointer when a part has no tolerance annotations.
 * SOLIDWORKS CAM passes that pointer (to read-only memory) to SafeArrayAccessData and expects an error.
 *
 * x86_64-w64-mingw32-gcc -O2 -o test_safearray_lock.exe test_safearray_lock.c -loleaut32
 */
#include <windows.h>
#include <oleauto.h>
#include <stdio.h>

static int failures;

static void check( int ok, const char *what, HRESULT hr )
{
    printf( "%s: %s (0x%08lx)\n", ok ? "ok" : "FAILED", what, (unsigned long)hr );
    if (!ok) failures++;
}

static LONG WINAPI crashed( EXCEPTION_POINTERS *info )
{
    printf( "FAILED: exception 0x%08lx\n", (unsigned long)info->ExceptionRecord->ExceptionCode );
    fflush( stdout );
    ExitProcess( 1 );
}

int main(void)
{
    SAFEARRAY *page = VirtualAlloc( NULL, 4096, MEM_COMMIT, PAGE_READWRITE ), *array;
    HRESULT hr = S_OK;
    void *data;
    DWORD old;
    LONG i;

    SetUnhandledExceptionFilter( crashed );

    /* normal use */
    array = SafeArrayCreateVector( VT_I4, 0, 4 );
    hr = SafeArrayAccessData( array, &data );
    check( hr == S_OK && array->cLocks == 1, "lock", hr );
    hr = SafeArrayUnaccessData( array );
    check( hr == S_OK && !array->cLocks, "unlock", hr );

    /* the limit */
    for (i = 0; i < 70000 && (hr = SafeArrayLock( array )) == S_OK; i++) /* nothing */;
    check( i == 65535 && hr == E_UNEXPECTED && array->cLocks == 65535, "65535 locks", hr );
    while (i--) SafeArrayUnlock( array );
    check( !array->cLocks, "all unlocked", S_OK );
    SafeArrayDestroy( array );

    /* a stale pointer to read-only memory */
    memset( page, 0x48, 4096 );
    VirtualProtect( page, 4096, PAGE_READONLY, &old );
    hr = SafeArrayAccessData( page, &data );
    check( hr == E_UNEXPECTED, "stale pointer", hr );

    return failures != 0;
}
