/*
 * msvcenc.exe: compressing video with Microsoft Video 1 ("msvc", msvidc32).
 *
 * SOLIDWORKS Simulation's Animate > Save as AVI file uses Microsoft Video 1 by default
 * (AVICOMPRESSOPTIONS with fccHandler 'msvc', quality 10000) on 16-bit frames of the graphics
 * window, for example 2560x1403. Windows ships an encoder for it; Wine's msvidc32 only decoded,
 * so AVIStreamSetFormat failed with AVIERR_COMPRESSOR and SOLIDWORKS reported "Write Error"
 * (from its writer thread, while holding a lock its window painting needs, so the main window
 * also stopped responding until the message box was closed).
 *
 * Checks:
 *  1. the codec accepts 16-bit RGB input, including heights that are not a multiple of 4,
 *     reports a CRAM output format and a buffer size;
 *  2. a 36x23 frame compressed at quality 10000 decodes (with Wine's/Windows' own decoder, which
 *     keeps whole 4x4 blocks: 36x20) exactly where each 2x2 quadrant has at most two colours,
 *     and within 2 steps per channel on a gradient;
 *  3. SOLIDWORKS' call sequence: AVIFileOpen, AVIFileCreateStream, AVIMakeCompressedStream
 *     (msvc, quality 10000), AVIStreamSetFormat with a 2560x1403 16-bit format, three
 *     AVIStreamWrite calls; frame 1 is read back with AVIStreamRead and decoded.
 * Prints one line per check; exit 0 when all pass.
 * Build: x86_64-w64-mingw32-gcc -O2 -Wall -o msvcenc.exe msvcenc.c -lmsvfw32 -lavifil32 -lole32
 */
#include <windows.h>
#include <vfw.h>
#include <stdio.h>
#include <stdlib.h>

#define W 36
#define H 23

static int failures;

static void check(int ok, const char *what)
{
    printf("%s: %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) failures++;
}

static WORD rgb555(int r, int g, int b)
{
    return (WORD)((r << 10) | (g << 5) | b);
}

/* Fills a bottom-up 16-bit frame. Block columns 0-2 have at most two colours per 2x2 quadrant
 * (exact at quality 10000), the others hold a gradient. */
static void fill(WORD *px, int width, int height, int stride_words, int seed)
{
    int x, y;
    for (y = 0; y < height; y++)
        for (x = 0; x < width; x++)
        {
            WORD v;
            int bx = x / 4;
            if (bx == 0) v = rgb555((seed + y / 4) & 31, 7, 20);                  /* one colour */
            else if (bx == 1) v = ((x + y) & 1) ? rgb555(31, 0, 0) : rgb555(1, 31, 1); /* two colours */
            else if (bx == 2) /* each 2x2 quadrant: its own pair of colours in a checkerboard */
                v = rgb555(((x & 2) ? 5 : 25) + ((x + y) & 1), (y & 2) ? 3 : 28, (x + y) & 1 ? 9 : 17);
            else v = rgb555((x * 31) / width, (y * 31) / height, (seed + x + y) & 31);
            px[y * stride_words + x] = v;
        }
}

static int channel_diff(WORD a, WORD b)
{
    int d, m = 0, s;
    for (s = 0; s < 15; s += 5)
    {
        d = abs(((a >> s) & 31) - ((b >> s) & 31));
        if (d > m) m = d;
    }
    return m;
}

static void test_codec(void)
{
    struct { BITMAPINFOHEADER h; } in = {{ sizeof(BITMAPINFOHEADER), W, H, 1, 16, BI_RGB }};
    struct { BITMAPINFOHEADER h; RGBQUAD pad[4]; } out, dec;
    BITMAPINFOHEADER big = { sizeof(BITMAPINFOHEADER), 2560, 1403, 1, 16, BI_RGB };
    int stride = ((W * 16 + 31) / 32) * 4, dstride = stride / 2, x, y, exact = 1, maxdiff = 0;
    WORD *src = calloc(stride / 2 * H, sizeof(WORD)), *back = calloc(stride / 2 * H, sizeof(WORD));
    DWORD flags = 0, ckid = 0, size;
    LRESULT r;
    BYTE *buf;
    HIC hic = ICOpen(ICTYPE_VIDEO, mmioFOURCC('m','s','v','c'), ICMODE_COMPRESS), hdec;

    check(hic != NULL, "ICOpen msvc for compression");
    if (!hic) return;
    r = ICCompressQuery(hic, &big, NULL);
    printf("   ICCompressQuery 2560x1403 16 bit: %lld\n", (long long)r);
    check(r == ICERR_OK, "16-bit input with a height that is not a multiple of 4 is accepted");
    r = ICCompressQuery(hic, &in, NULL);
    check(r == ICERR_OK, "36x23 16-bit input is accepted");
    size = ICCompressGetFormatSize(hic, &in);
    memset(&out, 0, sizeof(out));
    r = ICCompressGetFormat(hic, &in, &out);
    printf("   format size %lu, result %lld, %.4s %ux%u %u bit, max %lu bytes\n", size, (long long)r,
           (char *)&out.h.biCompression, (unsigned)out.h.biWidth, (unsigned)out.h.biHeight,
           out.h.biBitCount, out.h.biSizeImage);
    check(size >= sizeof(BITMAPINFOHEADER) && r == ICERR_OK && out.h.biBitCount == 16 &&
          out.h.biWidth == W && out.h.biHeight == H, "output format");
    size = ICCompressGetSize(hic, &in, &out);
    check((LONG)size > 0, "compressed buffer size");
    if ((LONG)size <= 0 || r != ICERR_OK) { ICClose(hic); return; }
    check(ICCompressBegin(hic, &in, &out) == ICERR_OK, "ICCompressBegin");

    fill(src, W, H, dstride, 3);
    buf = calloc(1, size);
    r = ICCompress(hic, ICCOMPRESS_KEYFRAME, &out.h, buf, &in.h, src, &ckid, &flags, 0, 0, 10000, NULL, NULL);
    printf("   ICCompress: %lld, %lu bytes, flags %#lx\n", (long long)r, out.h.biSizeImage, flags);
    check(r == ICERR_OK && out.h.biSizeImage > 0 && out.h.biSizeImage <= size && (flags & AVIIF_KEYFRAME),
          "ICCompress makes a key frame");
    ICCompressEnd(hic);
    ICClose(hic);
    if (r != ICERR_OK) return;

    hdec = ICOpen(ICTYPE_VIDEO, mmioFOURCC('m','s','v','c'), ICMODE_DECOMPRESS);
    memset(&dec, 0, sizeof(dec));
    dec.h = out.h;
    dec.h.biCompression = BI_RGB;
    dec.h.biSizeImage = 0;
    r = hdec ? ICDecompressBegin(hdec, &out, &dec) : -1;
    if (r == ICERR_OK) r = ICDecompress(hdec, 0, &out.h, buf, &dec.h, back);
    check(r == ICERR_OK, "Wine's decoder reads the frame");
    for (y = 0; y < H / 4 * 4; y++)
        for (x = 0; x < W / 4 * 4; x++)
        {
            WORD a = src[y * dstride + x] & 0x7fff, b = back[y * dstride + x] & 0x7fff;
            if (x < 12 && a != b)
            {
                if (exact) printf("   first difference at %d,%d: %04x -> %04x\n", x, y, a, b);
                exact = 0;
            }
            if (x >= 12 && channel_diff(a, b) > maxdiff) maxdiff = channel_diff(a, b);
        }
    check(exact, "blocks with at most two colours per quadrant decode exactly");
    printf("   largest channel difference on the gradient: %d\n", maxdiff);
    check(maxdiff <= 2, "gradient within 2 steps per channel");
    if (hdec) ICClose(hdec);
    free(buf);
    free(src);
    free(back);
}

static void test_avifile(void)
{
    WCHAR path[MAX_PATH];
    PAVIFILE file = NULL;
    PAVISTREAM stream = NULL, comp = NULL;
    AVISTREAMINFOW info;
    AVICOMPRESSOPTIONS opts;
    BITMAPINFOHEADER bih = { sizeof(BITMAPINFOHEADER), 2560, 1403, 1, 16, BI_RGB };
    int stride = 2560 * 2, i, ok = 1;
    WORD *frame = malloc(stride * 1403 * 2);
    HRESULT hr;

    GetTempPathW(MAX_PATH, path);
    lstrcatW(path, L"msvcenc-test.avi");
    DeleteFileW(path);
    AVIFileInit();
    hr = AVIFileOpenW(&file, path, OF_CREATE | OF_WRITE, NULL);
    check(hr == S_OK, "AVIFileOpen");
    if (hr != S_OK) return;
    memset(&info, 0, sizeof(info));
    info.fccType = streamtypeVIDEO;
    info.dwScale = 1;
    info.dwRate = 98;
    info.dwSuggestedBufferSize = stride * 1403;
    SetRect(&info.rcFrame, 0, 0, 2560, 1403);
    hr = AVIFileCreateStreamW(file, &stream, &info);
    check(hr == S_OK, "AVIFileCreateStream");
    memset(&opts, 0, sizeof(opts));
    opts.fccHandler = mmioFOURCC('m','s','v','c');
    opts.dwQuality = 10000;
    opts.dwFlags = AVICOMPRESSF_VALID;
    hr = AVIMakeCompressedStream(&comp, stream, &opts, NULL);
    check(hr == S_OK, "AVIMakeCompressedStream msvc");
    hr = comp ? AVIStreamSetFormat(comp, 0, &bih, sizeof(bih)) : E_FAIL;
    printf("   AVIStreamSetFormat 2560x1403 16 bit: %#lx\n", hr);
    check(hr == S_OK, "AVIStreamSetFormat (was AVIERR_COMPRESSOR, SOLIDWORKS' \"Write Error\")");
    for (i = 0; hr == S_OK && i < 3; i++)
    {
        fill(frame, 2560, 1403, 2560, i);
        hr = AVIStreamWrite(comp, i, 1, frame, stride * 1403, AVIIF_KEYFRAME, NULL, NULL);
        if (hr != S_OK) { printf("   AVIStreamWrite %d: %#lx\n", i, hr); ok = 0; }
    }
    check(ok && hr == S_OK, "three AVIStreamWrite calls");
    if (comp) AVIStreamRelease(comp);
    if (stream) AVIStreamRelease(stream);
    AVIFileRelease(file);

    if (hr == S_OK)
    {
        LONG bytes = 0, fmtsize = 0;
        BYTE *data = NULL;
        struct { BITMAPINFOHEADER h; RGBQUAD pad[4]; } fmt, dst;
        HIC hdec;

        hr = AVIStreamOpenFromFileW(&stream, path, streamtypeVIDEO, 0, OF_READ, NULL);
        check(hr == S_OK, "reopen the file");
        if (hr == S_OK)
        {
            fmtsize = sizeof(fmt);
            memset(&fmt, 0, sizeof(fmt));
            AVIStreamReadFormat(stream, 0, &fmt, &fmtsize);
            AVIStreamRead(stream, 1, 1, NULL, 0, &bytes, NULL);
            data = malloc(bytes > 0 ? bytes : 1);
            hr = AVIStreamRead(stream, 1, 1, data, bytes, &bytes, NULL);
            printf("   stream format %.4s %ldx%ld %u bit, frame 1 is %ld bytes\n", (char *)&fmt.h.biCompression,
                   fmt.h.biWidth, fmt.h.biHeight, fmt.h.biBitCount, bytes);
            dst = fmt;
            dst.h.biCompression = BI_RGB;
            dst.h.biSizeImage = 0;
            hdec = ICOpen(ICTYPE_VIDEO, mmioFOURCC('m','s','v','c'), ICMODE_DECOMPRESS);
            if (hr == S_OK && hdec && ICDecompressBegin(hdec, &fmt, &dst) == ICERR_OK &&
                ICDecompress(hdec, 0, &fmt.h, data, &dst.h, frame + 2560 * 1403) == ICERR_OK)
            {
                WORD *bits = frame + 2560 * 1403, want;
                fill(frame, 2560, 1403, 2560, 1);
                want = frame[10 * 2560 + 5];
                printf("   frame 1 pixel (5,10): %04x, written %04x\n", bits[10 * 2560 + 5] & 0x7fff, want);
                check((bits[10 * 2560 + 5] & 0x7fff) == want, "frame 1 reads back");
            }
            else check(0, "frame 1 reads back");
            if (hdec) ICClose(hdec);
            free(data);
            AVIStreamRelease(stream);
        }
    }
    AVIFileExit();
    DeleteFileW(path);
    free(frame);
}

int main(void)
{
    test_codec();
    test_avifile();
    printf("%s\n", failures ? "FAIL" : "all checks passed");
    return failures ? 1 : 0;
}
