/* Pictures converted to grey and back with the Windows Imaging Component. Windows weights the colours in
 * linear light (0.2126 R + 0.7152 G + 0.0722 B) and uses the sRGB curve for 8 bits, so a grey pixel keeps its
 * value. SOLIDWORKS' Part Reviewer shows unusable buttons as a copy in 32-bit float grey.
 * The expected numbers come from Windows 11. The exit code is the number of failed checks.
 * Build: x86_64-w64-mingw32-gcc -O2 -o grayconv.exe grayconv.c -lole32 -luuid -lwindowscodecs */
#define COBJMACROS
#include <windows.h>
#include <wincodec.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define N 8
/* blue, green, red, alpha */
static BYTE pixels[N * 4] = {0,0,0,255, 255,255,255,255, 0,0,200,255, 0,200,0,255, 200,0,0,255, 128,128,128,255, 50,50,50,255, 0,0,200,128};
static const float want_float[N] = {0, 1, 0.1227936f, 0.4130855f, 0.04170131f, 0.2158605f, 0.03189603f, 0.1227936f};
static const BYTE want_gray[N] = {0, 255, 98, 172, 58, 128, 50, 98};

static HRESULT convert(IWICBitmapSource *source, const GUID *format, void *data, UINT size)
{
    IWICBitmapSource *converted;
    HRESULT hr = WICConvertBitmapSource(format, source, &converted);
    if (FAILED(hr)) return hr;
    hr = IWICBitmapSource_CopyPixels(converted, NULL, size, size, data);
    IWICBitmapSource_Release(converted);
    return hr;
}

int main(void)
{
    static const struct { const GUID *format; const char *name; } back[] =
    {
        {&GUID_WICPixelFormat32bppBGRA, "BGRA"}, {&GUID_WICPixelFormat32bppPBGRA, "PBGRA"}, {&GUID_WICPixelFormat32bppBGR, "BGR"},
    };
    IWICImagingFactory *factory; IWICBitmap *color, *gray;
    float f[N]; BYTE g[N], b[N * 4]; int failed = 0; HRESULT hr;

    CoInitialize(NULL);
    hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&factory);
    if (FAILED(hr)) return 1;
    IWICImagingFactory_CreateBitmapFromMemory(factory, N, 1, &GUID_WICPixelFormat32bppBGRA, sizeof(pixels), sizeof(pixels), pixels, &color);

    hr = convert((IWICBitmapSource *)color, &GUID_WICPixelFormat32bppGrayFloat, f, sizeof(f));
    if (FAILED(hr)) { printf("FAIL to float grey: %#lx\n", hr); failed++; }
    for (int i = 0; SUCCEEDED(hr) && i < N; i++)
        if (fabsf(f[i] - want_float[i]) > 0.0005f) { printf("FAIL to float grey, pixel %d: %f, expected %f\n", i, f[i], want_float[i]); failed++; }

    hr = convert((IWICBitmapSource *)color, &GUID_WICPixelFormat8bppGray, g, sizeof(g));
    if (FAILED(hr)) { printf("FAIL to 8-bit grey: %#lx\n", hr); failed++; }
    for (int i = 0; SUCCEEDED(hr) && i < N; i++)
        if (abs(g[i] - want_gray[i]) > 1) { printf("FAIL to 8-bit grey, pixel %d: %d, expected %d\n", i, g[i], want_gray[i]); failed++; }

    IWICImagingFactory_CreateBitmapFromMemory(factory, N, 1, &GUID_WICPixelFormat32bppGrayFloat, sizeof(want_float), sizeof(want_float), (BYTE *)want_float, &gray);
    for (int k = 0; k < 3; k++)
    {
        hr = convert((IWICBitmapSource *)gray, back[k].format, b, sizeof(b));
        if (FAILED(hr)) { printf("FAIL float grey to %s: %#lx\n", back[k].name, hr); failed++; continue; }
        for (int i = 0; i < N; i++)
            for (int c = 0; c < (k == 2 ? 3 : 4); c++)
                if (abs(b[i * 4 + c] - (c == 3 ? 255 : want_gray[i])) > 1)
                { printf("FAIL float grey to %s, pixel %d, byte %d: %d, expected %d\n", back[k].name, i, c, b[i * 4 + c], c == 3 ? 255 : want_gray[i]); failed++; }
    }
    printf("grey pictures: %d failed\n", failed);
    return failed;
}
