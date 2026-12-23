/*
 * Checks how Windows' image library finds its decoders.
 *
 * 1. A decoder that is registered while the program runs must be found at once, and must be gone again
 *    after it was unregistered.
 * 2. Loading a small PNG picture must not search the registry again for every picture. SOLIDWORKS loads
 *    thousands of icons this way when it opens the first document.
 *
 * Build: x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -o codeccache.exe test_codec_cache.c -lgdiplus -lwindowscodecs -lole32 -luuid -ladvapi32
 * Run:   wine codeccache.exe
 * Exit code: 0 = passed, 1 = failed.
 */
#define COBJMACROS
#include <windows.h>
#include <initguid.h>
#include <wincodec.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { UINT32 version; void *callback; BOOL no_thread, no_codecs; } STARTUP_INPUT;
int WINAPI GdiplusStartup(ULONG_PTR *, const STARTUP_INPUT *, void *);
int WINAPI GdipLoadImageFromStream(IStream *, void **);
int WINAPI GdipDisposeImage(void *);

#define DECODERS L"CLSID\\{7ED96837-96F0-4812-B211-F13C24117ED3}\\Instance\\"
#define FAKE     L"{5F1D7E0C-3B0A-4C43-9C55-7A1B1E3D0071}"
static const CLSID fake = {0x5f1d7e0c, 0x3b0a, 0x4c43, {0x9c, 0x55, 0x7a, 0x1b, 0x1e, 0x3d, 0x00, 0x71}};

/* A 2x2 pixel PNG with a resolution (pHYs) and a text (tEXt) block. */
static const BYTE png[] =
{
    0x89,'P','N','G',0x0d,0x0a,0x1a,0x0a, 0,0,0,13,'I','H','D','R', 0,0,0,2,0,0,0,2,8,2,0,0,0, 0xfd,0xd4,0x9a,0x73,
    0x00,0x00,0x00,0x09,0x70,0x48,0x59,0x73,0x00,0x00,0x0e,0xc4,0x00,0x00,0x0e,0xc4,0x01,0x95,0x2b,0x0e,0x1b,
    0x00,0x00,0x00,0x0c,0x74,0x45,0x58,0x74,0x43,0x6f,0x6d,0x6d,0x65,0x6e,0x74,0x00,0x74,0x65,0x73,0x74,0x57,
    0x61,0x2b,0xe9,0x00,0x00,0x00,0x10,0x49,0x44,0x41,0x54,0x78,0xda,0x63,0xf8,0xcf,0x00,0x04,0xff,0x19,0x20,
    0x14,0x00,0x1b,0xf2,0x03,0xfd,0x3e,0x97,0x5d,0xa4,0x00,0x00,0x00,0x00,0x49,0x45,0x4e,0x44,0xae,0x42,0x60,
    0x82
};

static void set_string(HKEY key, const WCHAR *name, const WCHAR *value)
{
    RegSetValueExW(key, name, 0, REG_SZ, (const BYTE *)value, (lstrlenW(value) + 1) * sizeof(WCHAR));
}

static void set_dword(HKEY key, const WCHAR *name, DWORD value)
{
    RegSetValueExW(key, name, 0, REG_DWORD, (const BYTE *)&value, sizeof(value));
}

static BOOL register_fake(void)
{
    static const BYTE pattern[4] = {'S','W','L','1'}, mask[4] = {0xff,0xff,0xff,0xff};
    HKEY key;

    if (RegCreateKeyExW(HKEY_CLASSES_ROOT, L"CLSID\\" FAKE, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &key, NULL)) return FALSE;
    set_string(key, L"FriendlyName", L"SWL test decoder");
    set_string(key, L"ContainerFormat", FAKE);
    set_string(key, L"Vendor", FAKE);
    RegCloseKey(key);
    if (RegCreateKeyExW(HKEY_CLASSES_ROOT, L"CLSID\\" FAKE L"\\Patterns\\0", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &key, NULL)) return FALSE;
    set_dword(key, L"Position", 0);
    set_dword(key, L"Length", 4);
    RegSetValueExW(key, L"Pattern", 0, REG_BINARY, pattern, 4);
    RegSetValueExW(key, L"Mask", 0, REG_BINARY, mask, 4);
    RegCloseKey(key);
    if (RegCreateKeyExW(HKEY_CLASSES_ROOT, DECODERS FAKE, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &key, NULL)) return FALSE;
    set_string(key, L"CLSID", FAKE);
    RegCloseKey(key);
    return TRUE;
}

static void unregister_fake(void)
{
    RegDeleteKeyW(HKEY_CLASSES_ROOT, DECODERS FAKE);
    RegDeleteKeyW(HKEY_CLASSES_ROOT, L"CLSID\\" FAKE L"\\Patterns\\0");
    RegDeleteKeyW(HKEY_CLASSES_ROOT, L"CLSID\\" FAKE L"\\Patterns");
    RegDeleteKeyW(HKEY_CLASSES_ROOT, L"CLSID\\" FAKE);
}

/* number of decoders, and whether the test decoder is among them */
static int count_decoders(IWICImagingFactory *factory, BOOL *found)
{
    IEnumUnknown *components;
    IUnknown *item;
    int count = 0;

    *found = FALSE;
    if (FAILED(IWICImagingFactory_CreateComponentEnumerator(factory, WICDecoder, WICComponentEnumerateDefault, &components)))
        return -1;
    while (IEnumUnknown_Next(components, 1, &item, NULL) == S_OK)
    {
        IWICComponentInfo *info;
        CLSID clsid;

        if (SUCCEEDED(IUnknown_QueryInterface(item, &IID_IWICComponentInfo, (void **)&info)))
        {
            if (SUCCEEDED(IWICComponentInfo_GetCLSID(info, &clsid)) && IsEqualGUID(&clsid, &fake)) *found = TRUE;
            IWICComponentInfo_Release(info);
        }
        IUnknown_Release(item);
        count++;
    }
    IEnumUnknown_Release(components);
    return count;
}

/* Read calls of this process so far. Each wineserver round trip needs at least one. -1 on Windows. */
static long long read_calls(void)
{
    char buffer[512], *p;
    long long calls = -1;
    DWORD size;
    HANDLE file = CreateFileA("\\\\?\\unix\\proc\\self\\io", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);

    if (file == INVALID_HANDLE_VALUE) return -1;
    if (ReadFile(file, buffer, sizeof(buffer) - 1, &size, NULL))
    {
        buffer[size] = 0;
        if ((p = strstr(buffer, "syscr:"))) calls = atoll(p + 6);
    }
    CloseHandle(file);
    return calls;
}

int main(void)
{
    STARTUP_INPUT input = { 1, NULL, FALSE, FALSE };
    int before, during, after, i, failures = 0, status = 0;
    BOOL found_before, found_during, found_after;
    IWICImagingFactory *factory;
    long long calls;
    ULONG_PTR token;
    IStream *stream;
    HGLOBAL memory;

    CoInitialize(NULL);
    if (FAILED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&factory)))
    {
        printf("FAIL: no imaging factory\n");
        return 1;
    }

    unregister_fake();
    before = count_decoders(factory, &found_before);
    if (!register_fake()) printf("can't write to the registry\n");
    during = count_decoders(factory, &found_during);
    unregister_fake();
    after = count_decoders(factory, &found_after);
    IWICImagingFactory_Release(factory);

    if (before < 1 || found_before || during != before + 1 || !found_during || after != before || found_after) failures++;
    printf("%s: %d decoders, %d after registering one, %d after removing it\n", failures ? "FAIL" : "ok", before, during, after);

    memory = GlobalAlloc(GMEM_MOVEABLE, sizeof(png));
    memcpy(GlobalLock(memory), png, sizeof(png));
    GlobalUnlock(memory);
    CreateStreamOnHGlobal(memory, TRUE, &stream);
    GdiplusStartup(&token, &input, NULL);
    for (i = -1, calls = 0; i < 100 && !status; i++)
    {
        LARGE_INTEGER start = {{0, 0}};
        void *image;

        if (!i) calls = read_calls();
        IStream_Seek(stream, start, STREAM_SEEK_SET, NULL);
        if (!(status = GdipLoadImageFromStream(stream, &image))) GdipDisposeImage(image);
    }
    if (status)
    {
        printf("FAIL: the picture can't be loaded, status %d\n", status);
        failures++;
    }
    else if (calls < 0) printf("skipped: round trips can only be counted in Wine\n");
    else
    {
        calls = (read_calls() - calls) / 100;
        if (calls > 40) failures++;
        printf("%s: %d read calls per loaded picture (at most 40)\n", calls > 40 ? "FAIL" : "ok", (int)calls);
    }
    return failures ? 1 : 0;
}
