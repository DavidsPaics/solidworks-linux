/* GetFontUnicodeRanges for symbol fonts. SOLIDWORKS asks it whether the font "Symbol" has the letter "S", which looks
 * like a sigma there, and takes another font if not. The ranges must agree with GetGlyphIndices, which finds the
 * characters of these fonts at 0x00xx and at 0xf0xx.
 *
 * Exit status 0 if everything is right.
 *
 * x86_64-w64-mingw32-gcc -O2 -Wall -o test_symbol_ranges.exe test_symbol_ranges.c -lgdi32 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;

static void check( BOOL ok, const char *font, const char *what )
{
    printf( "%s %s: %s\n", ok ? "ok  " : "FAIL", font, what );
    if (!ok) failures++;
}

static BOOL in_ranges( const GLYPHSET *set, WCHAR ch )
{
    DWORD i;

    for (i = 0; i < set->cRanges; i++)
        if (ch >= set->ranges[i].wcLow && ch < set->ranges[i].wcLow + set->ranges[i].cGlyphs) return TRUE;
    return FALSE;
}

static void test_font( const char *name, WCHAR known )
{
    HDC dc = CreateCompatibleDC( 0 );
    HFONT font = CreateFontA( -21, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, 0, 0, name );
    HGDIOBJ old = SelectObject( dc, font );
    DWORD size, i, sum = 0, wrong = 0, order = 0;
    GLYPHSET *set;
    TEXTMETRICA tm;
    char face[LF_FACESIZE];
    unsigned int ch;

    GetTextFaceA( dc, sizeof(face), face );
    GetTextMetricsA( dc, &tm );
    if (lstrcmpiA( face, name ) || tm.tmCharSet != SYMBOL_CHARSET)
    {
        printf( "skip %s is not installed (%s, charset %d)\n", name, face, tm.tmCharSet );
        goto done;
    }
    size = GetFontUnicodeRanges( dc, NULL );
    set = calloc( 1, size + sizeof(*set) );
    set->cGlyphsSupported = 0xdeadbeef;
    check( GetFontUnicodeRanges( dc, set ) == size && set->cbThis == size, name, "size of the data" );
    check( set->cRanges != 0, name, "has ranges" );
    check( in_ranges( set, known ), name, "has the known character" );
    check( in_ranges( set, 0xf000 + known ), name, "has the known character at 0xf0xx" );

    for (i = 0; i < set->cRanges; i++)
    {
        sum += set->ranges[i].cGlyphs;
        if (i && set->ranges[i].wcLow <= set->ranges[i - 1].wcLow + set->ranges[i - 1].cGlyphs - 1) order++;
    }
    check( sum == set->cGlyphsSupported, name, "number of glyphs" );
    check( !order, name, "order of the ranges" );

    for (ch = 0xf020; ch < 0xf100; ch++)
    {
        WCHAR str = ch;
        WORD index;

        GetGlyphIndicesW( dc, &str, 1, &index, GGI_MARK_NONEXISTING_GLYPHS );
        if ((index != 0xffff) != in_ranges( set, ch )) wrong++;
    }
    check( !wrong, name, "agrees with GetGlyphIndices" );
    free( set );
done:
    SelectObject( dc, old );
    DeleteObject( font );
    DeleteDC( dc );
}

int main( void )
{
    test_font( "Symbol", 'S' );
    test_font( "Marlett", 'a' );
    printf( "%d failures\n", failures );
    return failures != 0;
}
