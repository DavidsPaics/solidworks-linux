/*
 * xmltyped.exe: typed values and style sheet scripts of MSXML.
 *
 * Wine refused to write a date into an XML node, and ignored a script in a style sheet that isn't in a CDATA
 * section. The page "Diagnostics" in SOLIDWORKS Rx stayed empty for both reasons.
 *
 * The expected texts are those of Windows 11. Exit 0 if all are right. Build:
 *   x86_64-w64-mingw32-gcc -O2 -o xmltyped.exe xmltyped.c -lole32 -loleaut32 -luuid
 */
#define COBJMACROS
#include <stdio.h>
#include <windows.h>
#include <initguid.h>
#include <msxml2.h>

DEFINE_GUID(CLSID_document30, 0xf5078f32, 0xc551, 0x11d3, 0x89, 0xb9, 0x00, 0x00, 0xf8, 0x1f, 0xe2, 0x21);
DEFINE_GUID(IID_document, 0x2933bf81, 0x7b36, 0x11d2, 0xb2, 0x0e, 0x00, 0xc0, 0x4f, 0x98, 0x3e, 0x60);

static int failures;

static IXMLDOMDocument *load( const WCHAR *text )
{
    IXMLDOMDocument *doc = NULL;
    VARIANT_BOOL ok = VARIANT_FALSE;
    BSTR str = SysAllocString( text );

    CoCreateInstance( &CLSID_document30, NULL, CLSCTX_INPROC_SERVER, &IID_document, (void **)&doc );
    if (doc) IXMLDOMDocument_loadXML( doc, str, &ok );
    SysFreeString( str );
    if (!ok)
    {
        printf( "NOT OK can't load the XML text\n" );
        exit( 1 );
    }
    return doc;
}

/* expected is NULL if the value has to be refused */
static void check_value( const WCHAR *type, VARIANT value, const WCHAR *expected )
{
    IXMLDOMDocument *doc = load( L"<a/>" );
    IXMLDOMElement *element;
    BSTR str = SysAllocString( type ), text = NULL;
    HRESULT hr;
    BOOL good;

    IXMLDOMDocument_get_documentElement( doc, &element );
    IXMLDOMElement_put_dataType( element, str );
    hr = IXMLDOMElement_put_nodeTypedValue( element, value );
    IXMLDOMElement_get_text( element, &text );
    good = expected ? hr == S_OK && text && !wcscmp( text, expected ) : FAILED( hr );
    printf( "%s %ls: %#lx \"%ls\"\n", good ? "ok    " : "NOT OK", type, hr, text ? text : L"" );
    if (!good) failures++;
    SysFreeString( text );
    SysFreeString( str );
    IXMLDOMElement_Release( element );
    IXMLDOMDocument_Release( doc );
}

static void check_script( const char *what, const WCHAR *before, const WCHAR *after )
{
    IXMLDOMDocument *doc = load( L"<a/>" ), *sheet;
    BSTR result = NULL;
    WCHAR text[1024];
    HRESULT hr;
    BOOL good;

    swprintf( text, ARRAYSIZE(text), L"<x:stylesheet version=\"1.0\" xmlns:x=\"http://www.w3.org/1999/XSL/Transform\" "
              L"xmlns:ms=\"urn:schemas-microsoft-com:xslt\" xmlns:user=\"urn:test\">"
              L"<ms:script language=\"JScript\" implements-prefix=\"user\">%lsfunction twice(n) { return 2 * n; }%ls"
              L"</ms:script><x:output method=\"text\"/><x:template match=\"/\"><x:value-of select=\"user:twice(21)\"/>"
              L"</x:template></x:stylesheet>", before, after );
    sheet = load( text );
    hr = IXMLDOMDocument_transformNode( doc, (IXMLDOMNode *)sheet, &result );
    good = hr == S_OK && result && !wcscmp( result, L"42" );
    printf( "%s script %s: %#lx \"%ls\"\n", good ? "ok    " : "NOT OK", what, hr, result ? result : L"" );
    if (!good) failures++;
    SysFreeString( result );
    IXMLDOMDocument_Release( sheet );
    IXMLDOMDocument_Release( doc );
}

int main( void )
{
    VARIANT date, number, truth, string;

    CoInitialize( NULL );
    V_VT( &date ) = VT_DATE;     V_DATE( &date ) = 46380.465127;    /* 2026-12-24 11:09:46.97 */
    V_VT( &number ) = VT_R8;     V_R8( &number ) = 1.5;
    V_VT( &truth ) = VT_BOOL;    V_BOOL( &truth ) = VARIANT_TRUE;
    V_VT( &string ) = VT_BSTR;   V_BSTR( &string ) = SysAllocString( L"abc" );

    check_value( L"dateTime", date, L"2026-12-24T11:09:47.000" );
    check_value( L"date", date, L"2026-12-24" );
    check_value( L"time", date, L"11:09:47.000" );
    check_value( L"r8", number, L"1.5" );
    check_value( L"i4", number, L"2" );
    check_value( L"fixed.14.4", number, L"1.5" );
    check_value( L"boolean", truth, L"1" );
    check_value( L"boolean", number, L"1" );
    check_value( L"string", string, L"abc" );
    check_value( L"dateTime", string, NULL );
    check_value( L"number", string, NULL );

    check_script( "in a CDATA section", L"<![CDATA[", L"]]>" );
    check_script( "as plain text", L"", L"" );

    printf( failures ? "FAILED\n" : "PASSED\n" );
    return failures != 0;
}
