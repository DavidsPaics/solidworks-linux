/* Check Wine's NT filename expression exports without touching the filesystem. */
#include <windows.h>
#include <winternl.h>
#include <stdio.h>
#include <wchar.h>

typedef BOOLEAN (NTAPI *name_expression)(const UNICODE_STRING *, const UNICODE_STRING *,
                                         BOOLEAN, const WCHAR *);

static UNICODE_STRING counted(const WCHAR *text, size_t length)
{
    USHORT bytes = length * sizeof(WCHAR);
    UNICODE_STRING result = {bytes, bytes, (PWSTR)text};

    return result;
}

static BOOL check(name_expression match, const char *description, UNICODE_STRING pattern, UNICODE_STRING name,
                  BOOLEAN ignore_case, const WCHAR *upcase, BOOLEAN expected)
{
    BOOLEAN actual = match(&pattern, &name, ignore_case, upcase);

    printf("%s: %s\n", description, actual == expected ? "pass" : "fail");
    return actual == expected;
}

int main(void)
{
    static const struct {
        const char *description;
        const WCHAR *pattern, *name;
        BOOLEAN ignore_case, expected;
    } cases[] = {
        {"Exact match", L"model.SLDPRT", L"model.SLDPRT", FALSE, TRUE},
        {"Case-sensitive mismatch", L"model.SLDPRT", L"MODEL.sldprt", FALSE, FALSE},
        {"Uppercase pattern ignores the name's case", L"MODEL.SLDPRT", L"model.sldprt", TRUE, TRUE},
        {"Unicode uppercase mapping", L"\x00c5.PRT", L"\x00e5.prt", TRUE, TRUE},
        {"Star matches an empty span", L"part*.SLDPRT", L"part.SLDPRT", FALSE, TRUE},
        {"Star matches multiple characters", L"part*.SLDPRT", L"part-final.SLDPRT", FALSE, TRUE},
        {"Question mark consumes one character", L"part?.SLDPRT", L"part1.SLDPRT", FALSE, TRUE},
        {"Question mark cannot match an empty span", L"part?.SLDPRT", L"part.SLDPRT", FALSE, FALSE},
        {"Later star transition reaches a match", L"*ab?*ab?", L"xab1ab2", FALSE, TRUE},
        {"DOS star spans earlier dots", L"<.SLDPRT", L"part.rev1.SLDPRT", FALSE, TRUE},
        {"DOS star stops at the last dot", L"<txt", L"part.txt", FALSE, FALSE},
        {"DOS star spans an extensionless name", L"<", L"part", FALSE, TRUE},
        {"DOS question marks skip at the dot", L"part>>.SLDPRT", L"part.SLDPRT", FALSE, TRUE},
        {"DOS question marks consume before the dot", L"part>>.SLDPRT", L"part1.SLDPRT", FALSE, TRUE},
        {"DOS question marks cannot consume three characters", L"part>>.SLDPRT", L"part123.SLDPRT", FALSE, FALSE},
        {"DOS question marks skip at end of name", L"part>>", L"part", FALSE, TRUE},
        {"DOS dot consumes a literal period", L"part\"", L"part.", FALSE, TRUE},
        {"DOS dot can match the end of a name", L"part\"", L"part", FALSE, TRUE},
        {"DOS dot cannot consume a letter", L"part\"", L"partX", FALSE, FALSE},
        {"Only one empty string does not match", L"*", L"", FALSE, FALSE},
        {"Two empty strings match", L"", L"", FALSE, TRUE},
    };
    static const WCHAR fragment[] = {L'A', L'B', L'C', L'X'};
    static const WCHAR different[] = {L'A', L'B', L'C', L'Y'};
    static WCHAR upcase[65536], long_pattern[257], long_name[257];
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    name_expression match, unupcased;
    unsigned int i;
    BOOL passed = TRUE;

    setvbuf(stdout, NULL, _IONBF, 0);
    match = (void *)GetProcAddress(ntdll, "RtlIsNameInExpression");
    unupcased = (void *)GetProcAddress(ntdll, "RtlIsNameInUnUpcasedExpression");
    if (!match || !unupcased)
    {
        fputs("The NT filename expression exports are missing.\n", stderr);
        return 1;
    }

    for (i = 0; i < ARRAYSIZE(cases); i++)
        passed = check(match, cases[i].description, counted(cases[i].pattern, wcslen(cases[i].pattern)),
                       counted(cases[i].name, wcslen(cases[i].name)), cases[i].ignore_case,
                       NULL, cases[i].expected) && passed;
    passed = check(match, "Counts UTF-16 units without reading the suffix", counted(fragment, 3),
                   counted(different, 3), FALSE, NULL, TRUE) && passed;
    passed = check(unupcased, "The unupcased API also folds the pattern", counted(L"Model*", 6),
                   counted(L"MODEL.SLDPRT", 12), TRUE, NULL, TRUE) && passed;

    for (i = 0; i < ARRAYSIZE(upcase); i++) upcase[i] = (WCHAR)i;
    upcase[L'x'] = L'Q';
    passed = check(match, "Caller-supplied uppercase table is used", counted(L"Q", 1),
                   counted(L"x", 1), TRUE, upcase, TRUE) && passed;
    passed = check(match, "Case-sensitive match ignores the uppercase table", counted(L"Q", 1),
                   counted(L"x", 1), FALSE, upcase, FALSE) && passed;

    for (i = 0; i < ARRAYSIZE(long_pattern) - 1; i++)
    {
        long_pattern[i] = i % 2 ? L'X' : L'*';
        long_name[i] = L'X';
    }
    long_pattern[i] = long_name[i] = L'Z';
    passed = check(match, "Long expression spills its states to the heap",
                   counted(long_pattern, ARRAYSIZE(long_pattern)), counted(long_name, ARRAYSIZE(long_name)),
                   FALSE, NULL, TRUE) && passed;
    long_name[i] = L'Y';
    passed = check(match, "Long expression rejects an unmatched suffix",
                   counted(long_pattern, ARRAYSIZE(long_pattern)), counted(long_name, ARRAYSIZE(long_name)),
                   FALSE, NULL, FALSE) && passed;
    return !passed;
}
