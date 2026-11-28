// ============================================================================
//  SimpleNotepad.cpp  -  single-file Win32 / C++20 Notepad with Scintilla
//
//  Needs next to the .exe: Scintilla.dll, Lexilla.dll and the MinGW runtime
//  DLLs libstdc++-6.dll, libgcc_s_seh-1.dll and libwinpthread-1.dll.
//  (no Scintilla headers needed - the message constants are defined below)
//
//  Build the app, embedding the high-resolution icon and DPI manifest, and
//  refresh the portable zip with: powershell -File source\build.ps1
//
//  Match the compiler target, Scintilla.dll/Lexilla.dll, and MinGW runtime
//  architecture (x86, x64, or ARM64).
//  Extra command-line switches:  --register  /  --unregister
//    (adds / removes an "Open with" entry for supported extensions in HKCU;
//     never touches your existing default-app associations)
//
//  Diagnostics switches:
//    --gpu         legacy compatibility switch (text stays on GDI)
//    --crash-test  raise a test exception once running (checks crash reporting)
//
//  GPU switches select Windows' per-app adapter preference. Text and scrolling
//  stay on the CPU/GDI path; Windows DWM composes the animated UI frames.
//    --gpu=power   integrated GPU first                   GpuPreference=1
//    --gpu=high    discrete GPU                           GpuPreference=2
//    --gpu=default let Windows decide (removes the per-app entry)
//
//  Nothing is written unless one of those flags is given: a normal start leaves
//  the user's Windows settings exactly as they were.
//
//  Logs (plain text, safe to hand to support):
//    %APPDATA%\SimpleNotepad\logs\app.log          startup, slow I/O, errors
//    %APPDATA%\SimpleNotepad\logs\crash-*.log  crash report (memory dumps are opt-in)
// ============================================================================
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <timeapi.h>
#include <commdlg.h>
#include <shellapi.h>
#include <dbghelp.h>
#include <dxgi.h>
#include <psapi.h>
#include <ole2.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <exception>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

// ----------------------------------------------------------------------------
//  Scintilla message numbers (subset)
// ----------------------------------------------------------------------------
namespace sc {
constexpr UINT GETLENGTH = 2006, GETCURRENTPOS = 2008, SETSAVEPOINT = 2014, GETTEXT = 2182,
    UNDO = 2176, CANUNDO = 2174, REDO = 2011, CANREDO = 2016, CUT = 2177, COPY = 2178, PASTE = 2179,
    CANPASTE = 2173, CLEAR = 2180, SELECTALL = 2013, GETMODIFY = 2159, EMPTYUNDOBUFFER = 2175, GOTOPOS = 2025,
    SETSEL = 2160, GETSELSTART = 2143, GETSELEND = 2145, LINEFROMPOSITION = 2166, GETCOLUMN = 2129,
    GETANCHOR = 2009, GETMARGINLEFT = 2156, GETMARGINWIDTHN = 2243,
    GETLINECOUNT = 2154, SETEOLMODE = 2031, GETEOLMODE = 2030, SETCODEPAGE = 2037, STYLESETFORE = 2051,
    STYLESETBACK = 2052, STYLESETBOLD = 2053, STYLESETITALIC = 2054, STYLESETSIZE = 2055, STYLESETFONT = 2056,
    STYLECLEARALL = 2050, SETMARGINTYPEN = 2240, SETMARGINWIDTHN = 2242, TEXTWIDTH = 2276, SETWRAPMODE = 2268,
    SETTABWIDTH = 2036, SETUSETABS = 2124, SETVIEWWS = 2021,
    SETCARETFORE = 2069, SETSELBACK = 2068, SETCARETLINEVISIBLE = 2096, SETCARETLINEBACK = 2098, SETILEXER = 4033,
    SETKEYWORDS = 4005, SETPROPERTY = 4004, SETSEARCHFLAGS = 2198, SETTARGETSTART = 2190, SETTARGETEND = 2192,
    GETTARGETEND = 2193, SEARCHINTARGET = 2197, REPLACETARGET = 2194, REPLACESEL = 2170, GETSELTEXT = 2161,
    SETSCROLLWIDTH = 2274, SETSCROLLWIDTHTRACKING = 2516, GETOVERTYPE = 2187, SETMODEVENTMASK = 2359,
    COUNTCHARACTERS = 2633, SCROLLCARET = 2169, BEGINUNDO = 2078, ENDUNDO = 2079, SETMARGINLEFT = 2155,
    SETWHITESPACEFORE = 2084, GETLINEINDENTATION = 2127, SETLINEINDENTATION = 2126, GETLINEINDENTPOS = 2128,
    STARTSTYLING = 2032, SETSTYLING = 2033, STYLESETUNDERLINE = 2059, GETLINE = 2153,
    GETLINEENDPOSITION = 2136, POSITIONFROMLINE = 2167, GETFIRSTVISIBLELINE = 2152, LINESONSCREEN = 2370,
    GETCHARAT = 2007, INSERTTEXT = 2003, DELETERANGE = 2645, SETTECH = 2630, GETTECH = 2631,
    SETFONTQUALITY = 2611,
    APPENDTEXT = 2282, SETUNDOCOLLECTION = 2012, GETTEXTRANGE = 2162,
    SETINDICATORCURRENT = 2500, INDICATORFILLRANGE = 2504, INDICATORCLEARRANGE = 2505,
    INDICSETSTYLE = 2080, INDICSETFORE = 2082, INDICSETUNDER = 2510, INDICSETALPHA = 2520;
// Scintilla's TextRange uses Sci_PositionCR, which is a 32-bit long even on
// 64-bit builds.  Using ptrdiff_t here corrupts the message and crashes.
struct TextPos { int32_t cpMin, cpMax; };
struct SciTextRange { TextPos chrg; char* lpstrText; };
constexpr int STYLE_DEFAULT = 32, STYLE_LINENUMBER = 33, MARGIN_NUMBER = 1, CP_UTF8_ = 65001;
constexpr int EOL_CRLF = 0, EOL_CR = 1, EOL_LF = 2, FIND_MATCHCASE = 4;
constexpr UINT N_CHARADDED = 2001, N_SAVEPOINTREACHED = 2002, N_SAVEPOINTLEFT = 2003, N_UPDATEUI = 2007,
    N_MODIFIED = 2008, N_URIDROPPED = 2015;
}  // namespace sc

struct SciNotify {
    NMHDR nmhdr;
    ptrdiff_t position;
    int ch;
    int modifiers;
    int modificationType;
    const char* text;
    ptrdiff_t length, linesAdded;
    int message;
    uintptr_t wParam;
    intptr_t lParam;
    ptrdiff_t line;
    int foldLevelNow, foldLevelPrev, margin, listType, x, y, token;
    ptrdiff_t annotationLinesAdded;
    int updated;
};

// ----------------------------------------------------------------------------
//  Themes
// ----------------------------------------------------------------------------
enum class Cat : int {
    Default, Keyword, Type, String, Comment, Number, Operator, Function, Class, Variable, Preproc, Tag, Attr, Prop,
    Selector, Entity, Constant, Error, Heading, Strong, Emph, Link, COUNT
};

struct Theme {
    bool dark;
    COLORREF editorBg, editorFg, gutterBg, gutterFg, caretLine, selBg, uiBg, uiFg, uiDim, border, hot, tabBg,
             titleBg, menuBg, statusBg, accent;
    COLORREF syn[(int)Cat::COUNT];
};

static COLORREF mixc(COLORREF a, COLORREF b, int pct) {
    pct = std::clamp(pct, 0, 100);
    auto f = [&](int x, int y) { return (BYTE)((x * (100 - pct) + y * pct + 50) / 100); };
    return RGB(f(GetRValue(a), GetRValue(b)), f(GetGValue(a), GetGValue(b)), f(GetBValue(a), GetBValue(b)));
}

static COLORREF readableText(COLORREF c, bool dark, int amount = 8) {
    return mixc(c, dark ? RGB(255, 255, 255) : RGB(0, 0, 0), amount);
}

static Theme makeTheme(bool dark) {
    Theme t{};
    t.dark = dark;
    auto set = [&](std::initializer_list<COLORREF> l) {
        int i = 0;
        for (COLORREF c : l) t.syn[i++] = readableText(c, dark);
    };
    if (!dark) {
        t.editorBg = RGB(255, 255, 255); t.editorFg = RGB(28, 28, 28);
        t.gutterBg = RGB(245, 245, 245); t.gutterFg = RGB(124, 124, 124);
        t.caretLine = RGB(242, 246, 252); t.selBg = RGB(173, 214, 255);
        t.uiBg = RGB(246, 246, 246); t.uiFg = RGB(30, 30, 30); t.uiDim = RGB(96, 96, 96);
        t.border = RGB(222, 222, 222); t.hot = RGB(232, 232, 232); t.tabBg = RGB(239, 239, 239);
        t.titleBg = t.menuBg = t.statusBg = t.uiBg;
        t.accent = RGB(0, 120, 212);
        set({RGB(28, 28, 28), RGB(0, 0, 200), RGB(38, 127, 153), RGB(163, 21, 21), RGB(0, 128, 0), RGB(9, 134, 88),
             RGB(70, 70, 70), RGB(121, 94, 38), RGB(38, 127, 153), RGB(0, 16, 128), RGB(143, 8, 196), RGB(128, 0, 0),
             RGB(200, 40, 40), RGB(0, 112, 193), RGB(128, 0, 0), RGB(200, 80, 0), RGB(0, 93, 150), RGB(205, 0, 0),
             RGB(0, 0, 160), RGB(38, 127, 153), RGB(86, 86, 86), RGB(0, 102, 204)});
    } else {
        t.editorBg = RGB(44, 46, 50); t.editorFg = RGB(232, 232, 232);
        t.gutterBg = RGB(44, 46, 50); t.gutterFg = RGB(151, 157, 167);
        t.caretLine = RGB(50, 53, 59); t.selBg = RGB(48, 83, 119);
        t.uiBg = RGB(52, 54, 59); t.uiFg = RGB(238, 238, 238); t.uiDim = RGB(177, 177, 177);
        t.border = RGB(70, 72, 78); t.hot = RGB(69, 72, 79); t.tabBg = RGB(38, 40, 44);
        t.titleBg = t.menuBg = t.statusBg = t.uiBg;
        t.accent = RGB(86, 156, 214);
        set({RGB(232, 232, 232), RGB(86, 156, 214), RGB(78, 201, 176), RGB(206, 145, 120), RGB(106, 153, 85),
             RGB(181, 206, 168), RGB(190, 190, 190), RGB(220, 220, 170), RGB(78, 201, 176), RGB(156, 220, 254),
             RGB(197, 134, 192), RGB(86, 156, 214), RGB(156, 220, 254), RGB(156, 220, 254), RGB(215, 186, 125),
             RGB(220, 220, 170), RGB(79, 193, 255), RGB(244, 71, 71), RGB(86, 156, 214), RGB(78, 201, 176),
             RGB(190, 190, 190), RGB(79, 193, 255)});
    }
    return t;
}

// ----------------------------------------------------------------------------
//  Named themes
//
//  Ids 0-2 are the original Light / Dark / System entries and keep the values
//  older versions stored in settings.ini, so a saved choice is still
//  understood.  Everything from 3 on is a full palette with its own colours.
// ----------------------------------------------------------------------------
// A palette only has to name the colours it really defines; the remaining
// surface colours are derived so the borders, hover, gutter and selection
// always belong to the same family.
static Theme buildTheme(bool dark, COLORREF bg, COLORREF fg, COLORREF ui, COLORREF accent,
                        COLORREF kw, COLORREF type, COLORREF str, COLORREF com, COLORREF num,
                        COLORREF fn, COLORREF err) {
    Theme t{};
    t.dark = dark;
    // Nudge text away from its surface just enough to make every palette
    // comfortable to read without replacing the theme's chosen hues.
    t.editorBg = mixc(bg, RGB(255, 255, 255), dark ? 3 : 1);
    t.editorFg = readableText(fg, dark);
    t.uiBg = mixc(ui, RGB(255, 255, 255), dark ? 3 : 1);
    t.uiFg = readableText(fg, dark);
    t.uiDim = mixc(readableText(fg, dark, 12), t.uiBg, 38);
    t.gutterBg = mixc(t.editorBg, t.uiBg, 35);
    t.gutterFg = mixc(t.editorFg, t.editorBg, 42);
    t.caretLine = mixc(t.editorBg, t.editorFg, dark ? 7 : 5);
    t.selBg = mixc(accent, t.editorBg, 58);
    t.border = mixc(t.uiBg, t.uiFg, dark ? 17 : 14);
    t.hot = mixc(t.uiBg, t.uiFg, dark ? 11 : 7);
    t.tabBg = mixc(t.uiBg, RGB(0, 0, 0), dark ? 12 : 4);
    t.titleBg = t.menuBg = t.statusBg = t.uiBg;
    t.accent = accent;
    auto set = [&](Cat c, COLORREF v) { t.syn[(int)c] = v; };
    set(Cat::Default, t.editorFg);
    set(Cat::Keyword, readableText(kw, dark));
    set(Cat::Type, readableText(type, dark));
    set(Cat::String, readableText(str, dark));
    set(Cat::Comment, readableText(com, dark));
    set(Cat::Number, readableText(num, dark));
    set(Cat::Operator, readableText(mixc(fg, ui, 30), dark));
    set(Cat::Function, readableText(fn, dark));
    set(Cat::Class, readableText(type, dark));
    set(Cat::Variable, readableText(mixc(fg, accent, 40), dark));
    set(Cat::Preproc, readableText(kw, dark));
    set(Cat::Tag, readableText(kw, dark));
    set(Cat::Attr, readableText(fn, dark));
    set(Cat::Prop, readableText(mixc(fg, accent, 40), dark));
    set(Cat::Selector, readableText(str, dark));
    set(Cat::Entity, readableText(num, dark));
    set(Cat::Constant, readableText(num, dark));
    set(Cat::Error, readableText(err, dark));
    set(Cat::Heading, readableText(accent, dark));
    set(Cat::Strong, readableText(type, dark));
    set(Cat::Emph, t.editorFg);
    set(Cat::Link, readableText(accent, dark));
    return t;
}

struct ThemeEntry {
    std::wstring name;
    Theme theme;
};

static const std::vector<ThemeEntry>& themeList() {
    static const std::vector<ThemeEntry> v = [] {
        std::vector<ThemeEntry> r;
        r.push_back({L"Light (Default)", makeTheme(false)});
        r.push_back({L"Dark (Default)", makeTheme(true)});
        r.push_back({L"System (Automatic)", makeTheme(true)});  // resolved when used
        r.push_back({L"One Dark", buildTheme(true, RGB(40, 44, 52), RGB(171, 178, 191), RGB(33, 37, 43),
                    RGB(97, 175, 239), RGB(198, 120, 221), RGB(229, 192, 123), RGB(152, 195, 121),
                    RGB(92, 99, 112), RGB(209, 154, 102), RGB(97, 175, 239), RGB(224, 108, 117))});
        r.push_back({L"Dracula", buildTheme(true, RGB(40, 42, 54), RGB(248, 248, 242), RGB(33, 34, 44),
                    RGB(189, 147, 249), RGB(255, 121, 198), RGB(139, 233, 253), RGB(241, 250, 140),
                    RGB(98, 114, 164), RGB(189, 147, 249), RGB(80, 250, 123), RGB(255, 85, 85))});
        r.push_back({L"Nord", buildTheme(true, RGB(46, 52, 64), RGB(216, 222, 233), RGB(39, 44, 54),
                    RGB(136, 192, 208), RGB(129, 161, 193), RGB(143, 188, 187), RGB(163, 190, 140),
                    RGB(97, 110, 136), RGB(180, 142, 173), RGB(136, 192, 208), RGB(191, 97, 106))});
        r.push_back({L"Gruvbox Dark", buildTheme(true, RGB(40, 40, 40), RGB(235, 219, 178), RGB(29, 32, 33),
                    RGB(250, 189, 47), RGB(251, 73, 52), RGB(131, 165, 152), RGB(184, 187, 38),
                    RGB(146, 131, 116), RGB(211, 134, 155), RGB(142, 192, 124), RGB(251, 73, 52))});
        r.push_back({L"Monokai", buildTheme(true, RGB(39, 40, 34), RGB(248, 248, 242), RGB(30, 31, 28),
                    RGB(102, 217, 239), RGB(249, 38, 114), RGB(102, 217, 239), RGB(230, 219, 116),
                    RGB(117, 113, 94), RGB(174, 129, 255), RGB(166, 226, 46), RGB(249, 38, 114))});
        r.push_back({L"Tokyo Night", buildTheme(true, RGB(26, 27, 38), RGB(192, 202, 245), RGB(22, 22, 30),
                    RGB(122, 162, 247), RGB(187, 154, 247), RGB(42, 195, 222), RGB(158, 206, 106),
                    RGB(86, 95, 137), RGB(255, 158, 100), RGB(122, 162, 247), RGB(247, 118, 142))});
        r.push_back({L"Catppuccin Mocha", buildTheme(true, RGB(30, 30, 46), RGB(205, 214, 244), RGB(24, 24, 37),
                    RGB(137, 180, 250), RGB(203, 166, 247), RGB(137, 220, 235), RGB(166, 227, 161),
                    RGB(108, 112, 134), RGB(250, 179, 135), RGB(137, 180, 250), RGB(243, 139, 168))});
        r.push_back({L"GitHub Dark", buildTheme(true, RGB(13, 17, 23), RGB(230, 237, 243), RGB(1, 4, 9),
                    RGB(47, 129, 247), RGB(255, 123, 114), RGB(121, 192, 255), RGB(165, 214, 255),
                    RGB(139, 148, 158), RGB(121, 192, 255), RGB(210, 168, 255), RGB(248, 81, 73))});
        r.push_back({L"GitHub Light", buildTheme(false, RGB(255, 255, 255), RGB(31, 35, 40), RGB(246, 248, 250),
                    RGB(9, 105, 218), RGB(207, 34, 46), RGB(5, 80, 174), RGB(10, 48, 105),
                    RGB(110, 119, 129), RGB(5, 80, 174), RGB(130, 80, 223), RGB(209, 36, 47))});
        r.push_back({L"Solarized Dark", buildTheme(true, RGB(0, 43, 54), RGB(147, 161, 161), RGB(7, 54, 66),
                    RGB(38, 139, 210), RGB(133, 153, 0), RGB(181, 137, 0), RGB(42, 161, 152),
                    RGB(88, 110, 117), RGB(211, 54, 130), RGB(38, 139, 210), RGB(220, 50, 47))});
        r.push_back({L"Solarized Light", buildTheme(false, RGB(253, 246, 227), RGB(101, 123, 131), RGB(238, 232, 213),
                    RGB(38, 139, 210), RGB(133, 153, 0), RGB(181, 137, 0), RGB(42, 161, 152),
                    RGB(147, 161, 161), RGB(211, 54, 130), RGB(38, 139, 210), RGB(220, 50, 47))});
        r.push_back({L"VS Code Dark+", buildTheme(true, RGB(30, 30, 30), RGB(212, 212, 212), RGB(37, 37, 38),
                    RGB(0, 122, 204), RGB(86, 156, 214), RGB(78, 201, 176), RGB(206, 145, 120),
                    RGB(106, 153, 85), RGB(181, 206, 168), RGB(220, 220, 170), RGB(244, 71, 71))});
        r.push_back({L"VS Code Light+", buildTheme(false, RGB(255, 255, 255), RGB(31, 31, 31), RGB(243, 243, 243),
                    RGB(0, 122, 204), RGB(0, 0, 255), RGB(38, 127, 153), RGB(163, 21, 21),
                    RGB(0, 128, 0), RGB(9, 134, 88), RGB(121, 94, 38), RGB(205, 49, 49))});
        r.push_back({L"Windows Terminal (Campbell)", buildTheme(true, RGB(12, 12, 12), RGB(204, 204, 204), RGB(23, 23, 23),
                    RGB(59, 120, 255), RGB(59, 120, 255), RGB(35, 209, 139), RGB(229, 229, 16),
                    RGB(118, 118, 118), RGB(249, 241, 165), RGB(97, 214, 214), RGB(231, 72, 86))});
        r.push_back({L"Windows Terminal (One Half Dark)", buildTheme(true, RGB(40, 44, 52), RGB(220, 223, 228), RGB(33, 37, 43),
                    RGB(97, 175, 239), RGB(198, 120, 221), RGB(86, 182, 194), RGB(152, 195, 121),
                    RGB(92, 99, 112), RGB(229, 192, 123), RGB(97, 175, 239), RGB(224, 108, 117))});
        r.push_back({L"GNOME Terminal (Tango Dark)", buildTheme(true, RGB(46, 52, 54), RGB(211, 215, 207), RGB(36, 41, 42),
                    RGB(114, 159, 207), RGB(114, 159, 207), RGB(52, 226, 226), RGB(138, 226, 52),
                    RGB(136, 138, 133), RGB(252, 233, 79), RGB(173, 127, 168), RGB(239, 41, 41))});
        r.push_back({L"Ubuntu Terminal", buildTheme(true, RGB(48, 10, 36), RGB(238, 238, 236), RGB(36, 7, 26),
                    RGB(240, 119, 70), RGB(114, 159, 207), RGB(52, 226, 226), RGB(138, 226, 52),
                    RGB(136, 138, 133), RGB(252, 233, 79), RGB(173, 127, 168), RGB(204, 0, 0))});
        r.push_back({L"Ayu Mirage", buildTheme(true, RGB(31, 35, 45), RGB(203, 204, 198), RGB(36, 41, 52),
                    RGB(255, 204, 102), RGB(255, 167, 89), RGB(92, 207, 230), RGB(186, 230, 126),
                    RGB(92, 103, 115), RGB(212, 191, 255), RGB(255, 213, 128), RGB(242, 135, 121))});
        r.push_back({L"Rosé Pine Moon", buildTheme(true, RGB(35, 33, 54), RGB(224, 222, 248), RGB(42, 39, 63),
                    RGB(234, 154, 151), RGB(196, 167, 231), RGB(156, 207, 216), RGB(246, 193, 119),
                    RGB(110, 106, 134), RGB(235, 188, 186), RGB(156, 207, 216), RGB(235, 111, 146))});
        r.push_back({L"Everforest Dark", buildTheme(true, RGB(45, 53, 59), RGB(211, 198, 170), RGB(39, 46, 51),
                    RGB(167, 192, 128), RGB(230, 126, 128), RGB(127, 187, 179), RGB(167, 192, 128),
                    RGB(133, 146, 137), RGB(214, 153, 182), RGB(131, 192, 146), RGB(230, 126, 128))});
        r.push_back({L"Palenight", buildTheme(true, RGB(41, 45, 62), RGB(166, 172, 205), RGB(32, 35, 49),
                    RGB(199, 146, 234), RGB(199, 146, 234), RGB(130, 170, 255), RGB(195, 232, 141),
                    RGB(103, 110, 149), RGB(247, 140, 108), RGB(130, 170, 255), RGB(255, 83, 112))});
        r.push_back({L"Abyss", buildTheme(true, RGB(0, 12, 24), RGB(209, 217, 224), RGB(7, 26, 44),
                    RGB(79, 193, 255), RGB(79, 193, 255), RGB(156, 220, 254), RGB(206, 145, 120),
                    RGB(96, 139, 78), RGB(181, 206, 168), RGB(220, 220, 170), RGB(244, 71, 71))});
        r.push_back({L"Quiet Light", buildTheme(false, RGB(245, 245, 245), RGB(51, 51, 51), RGB(236, 236, 236),
                    RGB(46, 139, 87), RGB(122, 62, 157), RGB(0, 102, 179), RGB(68, 140, 39),
                    RGB(145, 145, 145), RGB(171, 101, 38), RGB(170, 55, 49), RGB(217, 30, 24))});
        r.push_back({L"Ayu Light", buildTheme(false, RGB(250, 250, 250), RGB(92, 97, 102), RGB(243, 243, 243),
                    RGB(255, 153, 64), RGB(250, 112, 89), RGB(85, 172, 191), RGB(134, 179, 0),
                    RGB(172, 182, 190), RGB(250, 173, 100), RGB(242, 128, 13), RGB(240, 113, 120))});
        r.push_back({L"High Contrast", buildTheme(true, RGB(0, 0, 0), RGB(255, 255, 255), RGB(0, 0, 0),
                    RGB(255, 255, 0), RGB(86, 156, 214), RGB(78, 201, 176), RGB(206, 145, 120),
                    RGB(120, 190, 120), RGB(181, 206, 168), RGB(220, 220, 170), RGB(255, 80, 80))});
        r.push_back({L"Kanagawa Dragon", buildTheme(true, RGB(24, 22, 22), RGB(197, 201, 197), RGB(29, 28, 25),
                    RGB(139, 164, 176), RGB(139, 164, 176), RGB(142, 164, 162), RGB(163, 184, 108),
                    RGB(98, 94, 90), RGB(182, 146, 123), RGB(230, 195, 132), RGB(228, 104, 118))});
        r.push_back({L"Night Owl", buildTheme(true, RGB(1, 22, 39), RGB(214, 222, 235), RGB(1, 14, 26),
                    RGB(130, 170, 255), RGB(199, 146, 234), RGB(173, 219, 103), RGB(236, 196, 141),
                    RGB(99, 119, 119), RGB(247, 140, 108), RGB(130, 170, 255), RGB(239, 83, 80))});
        r.push_back({L"Material Ocean", buildTheme(true, RGB(15, 17, 26), RGB(188, 190, 199), RGB(9, 11, 16),
                    RGB(132, 255, 255), RGB(199, 146, 234), RGB(255, 203, 107), RGB(195, 232, 141),
                    RGB(84, 110, 122), RGB(247, 140, 108), RGB(130, 170, 255), RGB(255, 83, 112))});
        r.push_back({L"Cobalt2", buildTheme(true, RGB(25, 53, 73), RGB(255, 255, 255), RGB(18, 39, 56),
                    RGB(255, 198, 0), RGB(255, 157, 0), RGB(128, 255, 187), RGB(165, 255, 144),
                    RGB(0, 136, 255), RGB(255, 98, 140), RGB(255, 198, 0), RGB(255, 0, 136))});
        r.push_back({L"GitHub Dark Dimmed", buildTheme(true, RGB(34, 39, 46), RGB(173, 186, 199), RGB(28, 33, 40),
                    RGB(108, 182, 255), RGB(244, 112, 103), RGB(108, 182, 255), RGB(150, 208, 255),
                    RGB(118, 131, 144), RGB(220, 189, 251), RGB(220, 189, 251), RGB(244, 112, 103))});
        r.push_back({L"Gruvbox Light", buildTheme(false, RGB(251, 241, 199), RGB(60, 56, 54), RGB(242, 229, 188),
                    RGB(7, 102, 120), RGB(157, 0, 6), RGB(66, 123, 88), RGB(121, 116, 14),
                    RGB(146, 131, 116), RGB(143, 63, 113), RGB(181, 118, 20), RGB(204, 36, 29))});
        r.push_back({L"Rosé Pine Dawn", buildTheme(false, RGB(250, 244, 237), RGB(87, 82, 121), RGB(242, 233, 225),
                    RGB(215, 130, 126), RGB(144, 122, 169), RGB(86, 148, 159), RGB(234, 157, 52),
                    RGB(152, 147, 165), RGB(180, 99, 122), RGB(40, 105, 131), RGB(180, 99, 122))});
        r.push_back({L"PaperColor Light", buildTheme(false, RGB(255, 255, 255), RGB(68, 68, 68), RGB(238, 238, 238),
                    RGB(0, 135, 175), RGB(175, 0, 95), RGB(0, 95, 135), RGB(0, 135, 0),
                    RGB(135, 135, 135), RGB(215, 95, 0), RGB(95, 95, 175), RGB(175, 0, 0))});
        return r;
    }();
    return v;
}
static int themeCount() { return (int)themeList().size(); }

// ----------------------------------------------------------------------------
//  Languages (Lexilla lexer names + Scintilla style ids)
// ----------------------------------------------------------------------------
struct SM { int id; Cat cat; };
struct Lang {
    const wchar_t* name;
    const char* lexer;
    const wchar_t* exts;
    std::vector<SM> styles;
    std::vector<std::pair<int, std::string>> kw;
    std::vector<std::pair<std::string, std::string>> props;
    const wchar_t* badge;
    COLORREF badgeCol;
};

static const std::vector<Lang>& langs() {
    static const std::vector<Lang> v = [] {
        using C = Cat;
        std::vector<Lang> r;
        auto add = [&](const wchar_t* n, const char* lx, const wchar_t* ex, std::vector<SM> st,
                       std::vector<std::pair<int, std::string>> kw, const wchar_t* badge, COLORREF col,
                       std::vector<std::pair<std::string, std::string>> props = {}) {
            r.push_back(Lang{n, lx, ex, std::move(st), std::move(kw), std::move(props), badge, col});
        };
        const std::vector<SM> cpp = {{1, C::Comment}, {2, C::Comment}, {3, C::Comment}, {15, C::Comment},
            {17, C::Comment}, {18, C::Comment}, {23, C::Comment}, {24, C::Comment}, {26, C::Comment}, {4, C::Number},
            {25, C::Number}, {5, C::Keyword}, {6, C::String}, {7, C::String}, {12, C::String}, {13, C::String},
            {14, C::String}, {20, C::String}, {21, C::String}, {22, C::String}, {27, C::Entity}, {8, C::Constant},
            {9, C::Preproc}, {10, C::Operator}, {16, C::Type}, {19, C::Class}};
        const std::vector<SM> html = {{1, C::Tag}, {2, C::Tag}, {3, C::Attr}, {4, C::Attr}, {5, C::Number},
            {6, C::String}, {7, C::String}, {9, C::Comment}, {10, C::Entity}, {11, C::Tag}, {12, C::Preproc},
            {13, C::Preproc}, {14, C::Tag}, {17, C::String}, {18, C::Preproc}, {19, C::String}, {20, C::Comment},
            {42, C::Comment}, {43, C::Comment}, {44, C::Comment}, {45, C::Number}, {47, C::Keyword},
            {46, C::Variable}, {48, C::String}, {49, C::String}, {50, C::Operator}, {52, C::String},
            {119, C::String}, {120, C::String}, {121, C::Keyword}, {122, C::Number}, {123, C::Variable},
            {124, C::Comment}, {125, C::Comment}, {126, C::Variable}, {127, C::Operator}};
        const std::vector<SM> py = {{1, C::Comment}, {12, C::Comment}, {2, C::Number}, {3, C::String},
            {4, C::String}, {6, C::String}, {7, C::String}, {16, C::String}, {17, C::String}, {18, C::String},
            {19, C::String}, {5, C::Keyword}, {14, C::Type}, {8, C::Class}, {9, C::Function}, {10, C::Operator},
            {15, C::Preproc}};

        const char* kC = "auto break case const continue default do else enum extern for goto if inline register restrict return sizeof static struct switch typedef union volatile while true false NULL";
        const char* tC = "char double float int long short signed unsigned void size_t bool _Bool FILE";
        const char* kCpp = "alignas alignof asm auto break case catch class concept const consteval constexpr constinit const_cast continue co_await co_return co_yield decltype default delete do dynamic_cast else enum explicit export extern false final for friend goto if inline mutable namespace new noexcept nullptr operator override private protected public register reinterpret_cast requires return sizeof static static_assert static_cast struct switch template this thread_local throw true try typedef typeid typename union using virtual volatile while";
        const char* tCpp = "bool char char8_t char16_t char32_t double float int long short signed unsigned void wchar_t size_t int8_t int16_t int32_t int64_t uint8_t uint16_t uint32_t uint64_t string vector map set";
        const char* kJs = "async await break case catch class const continue debugger default delete do else export extends false finally for function if import in instanceof let new null of return static super switch this throw true try typeof undefined var void while with yield get set";
        const char* tJs = "Array Boolean Date Error Function JSON Map Math Number Object Promise Proxy RegExp Set String Symbol WeakMap WeakSet BigInt console document window";
        const char* kTs = "async await break case catch class const continue debugger default delete do else export extends false finally for function if import in instanceof let new null of return static super switch this throw true try typeof undefined var void while with yield get set abstract any as asserts declare enum implements interface is keyof module namespace never private protected public readonly require type unknown unique infer override satisfies";
        const char* tTs = "boolean number string symbol bigint object void Array Promise Map Set Record Partial";
        const char* kPhp = "abstract and array as break case catch class clone const continue declare default do echo else elseif empty extends final finally fn for foreach function global if implements include include_once instanceof interface isset list match namespace new or print private protected public require require_once return static switch throw trait try unset use var while xor yield true false null";
        const char* kHtml = "a abbr article aside audio b body br button canvas caption code col div em footer form h1 h2 h3 h4 h5 h6 head header hr html i iframe img input label li link main meta nav ol option p pre script section select small span strong style sub sup table tbody td textarea tfoot th thead title tr u ul video";

        add(L"Python", "python", L"py pyw pyi", py,
            {{0, "False None True and as assert async await break class continue def del elif else except finally for from global if import in is lambda nonlocal not or pass raise return try while with yield match case"},
             {1, "abs all any bool bytes dict enumerate filter float int isinstance len list map max min object open print range set sorted str sum super tuple type zip self cls"}},
            L"Py", RGB(55, 118, 171));
        add(L"C", "cpp", L"c h", cpp, {{0, kC}, {1, tC}}, L"C", RGB(85, 110, 190));
        add(L"C++", "cpp", L"cpp cxx cc hpp hxx hh inl", cpp, {{0, kCpp}, {1, tCpp}}, L"C+", RGB(0, 89, 156));
        add(L"C#", "cpp", L"cs", cpp,
            {{0, "abstract as base break case catch checked class const continue default delegate do else enum event explicit extern false finally fixed for foreach goto if implicit in interface internal is lock namespace new null operator out override params private protected public readonly ref return sealed sizeof stackalloc static struct switch this throw true try typeof unchecked unsafe using virtual volatile while var async await record init get set yield"},
             {1, "bool byte char decimal double float int long object sbyte short string uint ulong ushort void dynamic"}},
            L"C#", RGB(104, 33, 122));
        add(L"CSS", "css", L"css",
            {{9, C::Comment}, {1, C::Selector}, {2, C::Selector}, {3, C::Selector}, {4, C::Selector}, {10, C::Selector},
             {5, C::Operator}, {6, C::Prop}, {7, C::Prop}, {15, C::Prop}, {8, C::Constant}, {16, C::Attr},
             {11, C::Keyword}, {12, C::Preproc}, {13, C::String}, {14, C::String}},
            {{0, "color background background-color background-image border border-radius margin padding width height display position top left right bottom font font-family font-size font-weight line-height text-align text-decoration flex grid overflow opacity z-index transition transform cursor box-shadow content float clear visibility min-width max-width min-height max-height"},
             {1, "hover active focus first-child last-child nth-child before after visited link not root"}},
            L"#", RGB(38, 77, 228));
        add(L"HTML", "hypertext", L"html htm xhtml", html, {{0, kHtml}, {1, kJs}}, L"<>", RGB(228, 77, 38));
        add(L"Java", "cpp", L"java", cpp,
            {{0, "abstract assert break case catch class const continue default do else enum extends final finally for goto if implements import instanceof interface native new package private protected public return static strictfp super switch synchronized this throw throws transient try volatile while true false null var record sealed permits yield"},
             {1, "boolean byte char double float int long short void String Object"}},
            L"J", RGB(176, 114, 25));
        add(L"JavaScript", "cpp", L"js mjs cjs jsx", cpp, {{0, kJs}, {1, tJs}}, L"JS", RGB(240, 219, 79));
        add(L"TypeScript", "cpp", L"ts tsx", cpp, {{0, kTs}, {1, tTs}}, L"TS", RGB(49, 120, 198));
        add(L"JSON", "json",  L"json",
            {{1, C::Number}, {2, C::String}, {3, C::Error}, {4, C::Prop}, {5, C::Entity}, {6, C::Comment},
             {7, C::Comment}, {8, C::Link}, {9, C::Link}, {10, C::Keyword}, {11, C::Keyword}, {12, C::Error}},
            {{0, "true false null"}}, L"{}", RGB(120, 120, 120), {{"lexer.json.allow.comments", "1"}});
        add(L"XML", "xml", L"xml", html, {}, L"</>", RGB(0, 150, 136));
        add(L"SQL", "sql", L"sql",
            {{1, C::Comment}, {2, C::Comment}, {3, C::Comment}, {15, C::Comment}, {4, C::Number}, {5, C::Keyword},
             {6, C::String}, {7, C::String}, {8, C::Type}, {10, C::Operator}, {23, C::Variable}},
            {{0, "select from where insert into values update set delete create table alter drop index view join inner left right outer full cross on group by order having limit offset union all distinct as and or not null is in like between exists case when then else end primary key foreign references default constraint unique check begin commit rollback transaction"},
             {1, "int integer bigint smallint decimal numeric float real double varchar char text date datetime timestamp boolean blob"}},
            L"SQL", RGB(205, 90, 90));
        add(L"PHP", "hypertext", L"php", html, {{0, kHtml}, {1, kJs}, {4, kPhp}}, L"php", RGB(119, 123, 179));
        add(L"Ruby", "ruby", L"rb",
            {{1, C::Error}, {2, C::Comment}, {3, C::Comment}, {19, C::Comment}, {4, C::Number}, {5, C::Keyword},
             {6, C::String}, {7, C::String}, {8, C::Class}, {9, C::Function}, {10, C::Operator}, {12, C::String},
             {13, C::Variable}, {14, C::Constant}, {15, C::Class}, {16, C::Variable}, {17, C::Variable},
             {18, C::String}, {20, C::String}, {21, C::String}, {22, C::String}, {23, C::String}, {24, C::String},
             {25, C::String}, {26, C::String}, {27, C::String}, {28, C::String}},
            {{0, "BEGIN END alias and begin break case class def defined? do else elsif end ensure false for if in module next nil not or redo rescue retry return self super then true undef unless until when while yield"}},
            L"Rb", RGB(204, 52, 45));
        add(L"Go", "cpp", L"go", cpp,
            {{0, "break case chan const continue default defer else fallthrough for func go goto if import interface map package range return select struct switch type var true false nil iota"},
             {1, "bool byte complex64 complex128 error float32 float64 int int8 int16 int32 int64 rune string uint uint8 uint16 uint32 uint64 uintptr any"}},
            L"Go", RGB(0, 173, 216));
        add(L"Rust", "rust", L"rs",
            {{1, C::Comment}, {2, C::Comment}, {3, C::Comment}, {4, C::Comment}, {5, C::Number}, {6, C::Keyword},
             {7, C::Type}, {8, C::Type}, {9, C::Type}, {10, C::Type}, {11, C::Type}, {12, C::Type}, {13, C::String},
             {14, C::String}, {15, C::String}, {16, C::Operator}, {18, C::Constant}, {19, C::Preproc},
             {20, C::Error}, {21, C::String}, {22, C::String}, {23, C::String}},
            {{0, "as async await break const continue crate dyn else enum extern false fn for if impl in let loop match mod move mut pub ref return self Self static struct super trait true type unsafe use where while"},
             {1, "bool char f32 f64 i8 i16 i32 i64 i128 isize u8 u16 u32 u64 u128 usize str String Vec Option Result Box"}},
            L"Rs", RGB(183, 65, 14));
        add(L"Markdown", "markdown", L"md markdown",
            {{1, C::Strong}, {2, C::Strong}, {3, C::Emph}, {4, C::Emph}, {5, C::Heading}, {6, C::Heading},
             {7, C::Heading}, {8, C::Heading}, {9, C::Heading}, {10, C::Heading}, {12, C::Operator},
             {13, C::Operator}, {14, C::Comment}, {15, C::Comment}, {16, C::Operator}, {17, C::Link},
             {18, C::String}, {19, C::String}, {20, C::String}},
            {}, L"MD", RGB(80, 90, 110));
        add(L"YAML", "yaml", L"yaml yml",
            {{1, C::Comment}, {2, C::Prop}, {3, C::Keyword}, {4, C::Number}, {5, C::Variable}, {6, C::Preproc},
             {7, C::String}, {8, C::Error}, {9, C::Operator}},
            {{0, "true false null yes no on off"}}, L"Y", RGB(203, 23, 30));
        add(L"Shell", "bash", L"sh bash",
            {{1, C::Error}, {2, C::Comment}, {3, C::Number}, {4, C::Keyword}, {5, C::String}, {6, C::String},
             {7, C::Operator}, {9, C::Variable}, {10, C::Variable}, {11, C::String}, {12, C::String},
             {13, C::String}},
            {{0, "if then elif else fi case esac for select while until do done in function time coproc echo cd exit export local readonly return set shift source test trap unset alias read printf true false"}},
            L"sh", RGB(76, 175, 80));
        add(L"PowerShell", "powershell", L"ps1 psm1",
            {{1, C::Comment}, {13, C::Comment}, {16, C::Comment}, {2, C::String}, {3, C::String}, {14, C::String},
             {15, C::String}, {4, C::Number}, {5, C::Variable}, {6, C::Operator}, {8, C::Keyword}, {9, C::Function},
             {10, C::Function}, {11, C::Function}, {12, C::Type}},
            {{0, "begin break catch class continue data do dynamicparam else elseif end exit filter finally for foreach from function if in param process return switch throw trap try until using var while workflow"},
             {1, "get-childitem get-content set-content write-host write-output get-item set-item new-item remove-item copy-item move-item select-object where-object foreach-object sort-object get-process get-service invoke-command invoke-expression import-module"}},
            L"PS", RGB(1, 36, 86));
        add(L"Batch", "batch", L"bat cmd",
            {{1, C::Comment}, {2, C::Keyword}, {3, C::Preproc}, {5, C::Function}, {6, C::Variable}, {7, C::Operator}},
            {{0, "rem set if else for in do goto call exit echo off on pause cd md mkdir rd del copy move ren type cls start title"}},
            L"BAT", RGB(90, 90, 90));
        add(L"INI / Config", "props", L"ini cfg conf",
            {{1, C::Comment}, {2, C::Class}, {3, C::Operator}, {4, C::Constant}, {5, C::Prop}}, {}, L"INI",
            RGB(120, 120, 120));
        return r;
    }();
    return v;
}

static std::wstring lowerExt(const std::wstring& path) {
    std::wstring e = std::filesystem::path(path).extension().wstring();
    if (!e.empty() && e[0] == L'.') e.erase(0, 1);
    for (auto& c : e) c = (wchar_t)towlower(c);
    return e;
}

static const Lang* findLang(const std::wstring& path) {
    std::wstring e = lowerExt(path);
    if (e.empty()) return nullptr;
    for (auto& l : langs())
        if ((std::wstring(L" ") + l.exts + L" ").find(L" " + e + L" ") != std::wstring::npos) return &l;
    return nullptr;
}

// ----------------------------------------------------------------------------
//  Types and global state
// ----------------------------------------------------------------------------
enum class Enc { Utf8, Utf8Bom, Utf16LE, Utf16BE, Ansi };

struct MdLine {
    unsigned char block = 0;
    unsigned char quote = 0;
    unsigned char fenceChar = 0, fenceLen = 0;
    unsigned int content = 0;      // byte offset where block content begins
    const Lang* code = nullptr;    // language of a fenced code body
};

struct MdState {
    unsigned char fenceChar = 0, fenceLen = 0, front = 0, math = 0;
    const Lang* code = nullptr;
};

struct Doc {
    HWND hwnd = nullptr;
    std::wstring path;
    std::wstring untitled;
    Enc enc = Enc::Utf8;
    const Lang* lang = nullptr;
    bool langAuto = false;                 // language came from content detection
    int gutterW = -1;
    // Markdown block structure (see the markdown engine): one record per line,
    // a checkpoint every kMdCheckEvery lines, and the first line that has to be
    // rescanned after the last edit.
    std::vector<MdLine> mdLines;
    std::vector<MdState> mdChecks;
    long long mdValid = 0, mdDirty = 0;
    long long charLen = -1, charVal = 0;    // status-bar character count cache
    DWORD charTick = 0;
};

enum { IDM_NEW = 101, IDM_OPEN, IDM_SAVE, IDM_SAVEAS, IDM_CLOSE, IDM_EXIT, IDM_RECENT0 = 120,
       IDM_CLEAR_RECENT = 130,
       IDM_UNDO = 201, IDM_REDO, IDM_CUT, IDM_COPY, IDM_PASTE, IDM_DELETE, IDM_SELALL, IDM_FIND, IDM_REPLACE,
       IDM_FINDNEXT, IDM_FINDPREV,
       IDM_WRAP = 301, IDM_FONT,
       IDM_TAB2 = 312, IDM_TAB4 = 314, IDM_TAB8 = 318,
       IDM_LINES = 401, IDM_WS, IDM_ZOOMIN, IDM_ZOOMOUT, IDM_ZOOMRESET, IDM_NEXTTAB = 420, IDM_PREVTAB,
       IDM_FONTINC, IDM_FONTDEC, IDM_FONTRESET, IDM_PASTEPLAIN = 445, IDM_AUTOPAIR, IDM_AUTODETECT,
       IDM_MDPREVIEW = 448,
       IDM_THEME0 = 600 };
constexpr WORD IDI_APP_ICON = 101;
constexpr int ID_DOC_BASE = 5000;

using FnCreateLexer = void* (__stdcall*)(const char*);

struct App {
    HINSTANCE inst = nullptr;
    HWND main = nullptr, tabs = nullptr, status = nullptr, findDlg = nullptr;
    std::vector<std::unique_ptr<Doc>> docs;
    int active = -1, nextId = ID_DOC_BASE, untitledCount = 0, dpi = 96;
    int themeId = 2;        // 0 light, 1 dark, 2 system, 3+ named themes
    bool dark = false, lineNumbers = true, wordWrap = false, whitespace = false;
    bool autoPair = true, detectLang = true;
    bool mdPreview = true;   // markdown live preview (Settings menu, persisted)
    int techMode = -1;      // Scintilla text backend (GDI is preferred)
    int gpuMode = 0;        // 0 = leave Windows alone, 1 = integrated, 2 = discrete, 3 = drop entry
    int tabWidth = 4, fontSize = 11;
    std::wstring fontName = L"Consolas";
    std::vector<std::wstring> recent;
    HFONT uiFont = nullptr, badgeFont = nullptr;
    HBRUSH brUi = nullptr, brEdit = nullptr, brBar = nullptr, brHot = nullptr;
    Theme theme = makeTheme(false);
    HMENU menu = nullptr, recentMenu = nullptr;
    HACCEL accel = nullptr;
    FnCreateLexer createLexer = nullptr;
    std::wstring settings;
    std::wstring statusL, statusR, windowTitle;
    HICON iconBig = nullptr, iconSmall = nullptr;
} g;

static int D(int v) { return MulDiv(v, g.dpi, 96); }
static LRESULT S(HWND h, UINT m, WPARAM w = 0, LPARAM l = 0) { return SendMessageW(h, m, w, l); }
static Doc* cur() { return (g.active >= 0 && g.active < (int)g.docs.size()) ? g.docs[g.active].get() : nullptr; }

static std::string toUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s;
}
static std::wstring toWide(const std::string& s, UINT cp = CP_UTF8) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(cp, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(cp, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}
static std::wstring baseName(const std::wstring& p) { return std::filesystem::path(p).filename().wstring(); }
static std::wstring docName(const Doc& d) { return d.path.empty() ? d.untitled : baseName(d.path); }

static bool isModified(const Doc& d) {
    return S(d.hwnd, sc::GETMODIFY) != 0;
}

// ----------------------------------------------------------------------------
//  Diagnostics
//
//  %APPDATA%\SimpleNotepad\logs holds a small rolling app.log plus a readable
//  text report per unhandled exception. Memory dumps are opt-in because they
//  can contain fragments of open documents. Nothing here is needed to run.
// ----------------------------------------------------------------------------
static std::wstring s_logDir;
static volatile LONG s_logLock = 0, s_crashBusy = 0, s_crumbAt = 0;
static bool s_crashDumpEnabled = false;

struct Crumb { wchar_t t[192]; };
static Crumb s_crumbs[32];

// Breadcrumbs: a tiny fixed-size trail of what the app was doing, copied into
// every crash report.  Fixed buffers only, so it is safe when things go wrong.
static void crumb(const wchar_t* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    LONG n = InterlockedIncrement(&s_crumbAt) - 1;
    wvsprintfW(s_crumbs[(int)(n & 31)].t, fmt, ap);
    va_end(ap);
}

static void logWrite(const std::wstring& path, const char* data, DWORD len, bool append) {
    if (path.empty() || !len) return;
    while (InterlockedCompareExchange(&s_logLock, 1, 0) != 0) Sleep(1);
    HANDLE h = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           append ? OPEN_ALWAYS : CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        if (append) SetFilePointer(h, 0, nullptr, FILE_END);
        DWORD wrote = 0;
        WriteFile(h, data, len, &wrote, nullptr);
        FlushFileBuffers(h);
        CloseHandle(h);
    }
    InterlockedExchange(&s_logLock, 0);
}

// Logs and crash reports are local, but they are still text the user may share:
// the profile, %APPDATA% and the program folder are shortened to variable-style
// names so the files do not become a record of the machine's folder layout.
static std::string s_redactAppData, s_redactProfile, s_redactExeDir;
static void redactInit() {
    wchar_t b[MAX_PATH];
    if (GetEnvironmentVariableW(L"APPDATA", b, MAX_PATH)) s_redactAppData = toUtf8(b);
    if (GetEnvironmentVariableW(L"USERPROFILE", b, MAX_PATH)) s_redactProfile = toUtf8(b);
    if (GetModuleFileNameW(nullptr, b, MAX_PATH)) s_redactExeDir = toUtf8(std::filesystem::path(b).parent_path().wstring());
}
static std::string redact(const std::string& in) {
    std::string s = in;
    auto rep = [&s](const std::string& what, const char* with) {
        if (what.size() < 3) return;
        for (size_t p = 0; (p = s.find(what, p)) != std::string::npos;) s.replace(p, what.size(), with), p += strlen(with);
    };
    rep(s_redactAppData, "%APPDATA%");
    rep(s_redactProfile, "%USERPROFILE%");
    rep(s_redactExeDir, "%EXEDIR%");
    return s;
}
static void logLine(const char* s) {
    if (s_logDir.empty()) return;
    SYSTEMTIME st;
    GetLocalTime(&st);
    char body[2100];
    int n = _snprintf(body, sizeof body - 2, "%04d-%02d-%02d %02d:%02d:%02d.%03d  %s\r\n",
                      st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, s);
    if (n < 0 || n > (int)sizeof body - 2) n = (int)sizeof body - 2;
    std::string line = redact(std::string(body, (size_t)n));
    logWrite(s_logDir + L"\\app.log", line.data(), (DWORD)line.size(), true);
}

static void logf(const wchar_t* fmt, ...) {
    wchar_t w[1024];
    va_list ap;
    va_start(ap, fmt);
    _vsnwprintf(w, 1023, fmt, ap);
    w[1023] = 0;
    va_end(ap);
    logLine(toUtf8(w).c_str());
}

// Crash report builder: static buffer, no allocation, no std::string.
static char s_cbuf[65536];
static size_t s_cn = 0;
static void cbReset() { s_cn = 0; s_cbuf[0] = 0; }
static void cbText(const char* s, size_t n) {
    if (s_cn + n + 1 >= sizeof s_cbuf) n = sizeof s_cbuf - 2 - s_cn;
    if ((ptrdiff_t)n <= 0) return;
    memcpy(s_cbuf + s_cn, s, n);
    s_cn += n;
    s_cbuf[s_cn] = 0;
}
static void cb(const char* s) { cbText(s, strlen(s)); }
static void cbw(const wchar_t* w) {
    char t[600];
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, t, sizeof t - 1, nullptr, nullptr);
    if (n > 1) cbText(t, (size_t)n - 1);
}
static void cbf(const char* fmt, ...) {
    char t[600];
    va_list ap;
    va_start(ap, fmt);
    _vsnprintf(t, sizeof t - 1, fmt, ap);
    va_end(ap);
    t[sizeof t - 1] = 0;
    cb(t);
}

// System DLLs are opened from System32 only.  SetDllDirectoryW points the search
// path at the program folder, so a file dropped next to the exe must not be able
// to stand in for dbghelp/dxgi/dwmapi/uxtheme, which are all requested by name.
static HMODULE loadSystemDll(const wchar_t* name) {
    if (!name || !*name || wcschr(name, L'\\')) return nullptr;
    return LoadLibraryExW(name, nullptr, 0x00000800 /* LOAD_LIBRARY_SEARCH_SYSTEM32 */);
}

// Module owning an address, plus its offset inside that module.
static const wchar_t* modName(const void* addr, unsigned long long* off) {
    static wchar_t name[64];
    wcscpy(name, L"?");
    *off = 0;
    MEMORY_BASIC_INFORMATION mbi{};
    if (!VirtualQuery(addr, &mbi, sizeof mbi) || !mbi.AllocationBase) return name;
    wchar_t full[MAX_PATH] = L"";
    GetModuleFileNameW((HMODULE)mbi.AllocationBase, full, MAX_PATH);
    const wchar_t* b = wcsrchr(full, L'\\');
    wcsncpy(name, b ? b + 1 : full, 63);
    name[63] = 0;
    *off = (unsigned long long)((const char*)addr - (const char*)mbi.AllocationBase);
    return name;
}

static void crashStack() {
    void* frames[48];
    USHORT n = (USHORT)CaptureStackBackTrace(0, 48, frames, nullptr);
    HMODULE dbg = loadSystemDll(L"dbghelp.dll");
    auto init = dbg ? (BOOL(WINAPI*)(HANDLE, PCSTR, BOOL))(void*)GetProcAddress(dbg, "SymInitialize") : nullptr;
    auto from = dbg ? (BOOL(WINAPI*)(HANDLE, DWORD64, PDWORD64, PSYMBOL_INFO))(void*)GetProcAddress(dbg, "SymFromAddr") : nullptr;
    if (init) init(GetCurrentProcess(), nullptr, FALSE);
    cb("\r\ncall stack (crashing frame first):\r\n");
    for (USHORT i = 0; i < n; ++i) {
        unsigned long long off = 0;
        const wchar_t* m = modName(frames[i], &off);
        cbf("  #%02u ", i);
        cbw(m);
        cbf("+0x%llX  (0x%p)", off, frames[i]);
        if (from) {
            struct { SYMBOL_INFO si; char buf[256]; } sym{};
            sym.si.SizeOfStruct = sizeof(SYMBOL_INFO);
            sym.si.MaxNameLen = 256;
            DWORD64 disp = 0;
            if (from(GetCurrentProcess(), (DWORD64)(uintptr_t)frames[i], &disp, &sym.si)) {
                cb("  ");
                cb(sym.si.Name);
                if (disp) cbf("+0x%llX", (unsigned long long)disp);
            }
        }
        cb("\r\n");
    }
    if (dbg) FreeLibrary(dbg);
}

static void crashDump(const std::wstring& path) {
    HMODULE dbg = loadSystemDll(L"dbghelp.dll");
    if (!dbg) return;
    auto fn = (BOOL(WINAPI*)(HANDLE, DWORD, HANDLE, MINIDUMP_TYPE, void*, void*, void*))(void*)GetProcAddress(dbg, "MiniDumpWriteDump");
    if (fn) {
        HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (f != INVALID_HANDLE_VALUE) {
            fn(GetCurrentProcess(), GetCurrentProcessId(), f, (MINIDUMP_TYPE)(MiniDumpNormal | MiniDumpWithThreadInfo),
               nullptr, nullptr, nullptr);
            CloseHandle(f);
        }
    }
    FreeLibrary(dbg);
}

static LONG WINAPI crashFilter(EXCEPTION_POINTERS* ep) {
    if (InterlockedCompareExchange(&s_crashBusy, 1, 0) != 0) return EXCEPTION_EXECUTE_HANDLER;
    cbReset();
    SYSTEMTIME st;
    GetLocalTime(&st);
    cb("SimpleNotepad crash report\r\n");
    cbf("time          : %04d-%02d-%02d %02d:%02d:%02d\r\n", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    cbf("thread        : %lu\r\n", GetCurrentThreadId());
    wchar_t exe[MAX_PATH] = L"";
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    cb("program       : ");
    cbw(exe);
    cb("\r\n");
    if (ep && ep->ExceptionRecord) {
        EXCEPTION_RECORD* er = ep->ExceptionRecord;
        unsigned long long off = 0;
        const wchar_t* m = modName(er->ExceptionAddress, &off);
        cbf("exception     : 0x%08lX\r\n", (unsigned long)er->ExceptionCode);
        cbf("fault address : 0x%p  (", er->ExceptionAddress);
        cbw(m);
        cbf("+0x%llX)\r\n", off);
        cbf("flags         : 0x%08lX   parameters: %lu\r\n", (unsigned long)er->ExceptionFlags,
            (unsigned long)er->NumberParameters);
        for (DWORD i = 0; i < er->NumberParameters && i < 4; ++i)
            cbf("  parameter %lu : 0x%llX\r\n", i, (unsigned long long)er->ExceptionInformation[i]);
#if defined(_M_ARM64) || defined(__aarch64__) || defined(__arm64__)
        if (ep->ContextRecord)
            cbf("instruction   : pc=0x%llX sp=0x%llX fp=0x%llX\r\n", (unsigned long long)ep->ContextRecord->Pc,
                (unsigned long long)ep->ContextRecord->Sp, (unsigned long long)ep->ContextRecord->Fp);
#elif defined(_M_X64) || defined(__x86_64__) || defined(_WIN64)
        if (ep->ContextRecord)
            cbf("instruction   : rip=0x%llX rsp=0x%llX rbp=0x%llX\r\n", (unsigned long long)ep->ContextRecord->Rip,
                (unsigned long long)ep->ContextRecord->Rsp, (unsigned long long)ep->ContextRecord->Rbp);
#endif
    }
    MEMORYSTATUSEX ms{};
    ms.dwLength = sizeof ms;
    if (GlobalMemoryStatusEx(&ms))
        cbf("memory        : %llu MB physical free of %llu MB, %llu MB page file free\r\n",
            (unsigned long long)(ms.ullAvailPhys >> 20), (unsigned long long)(ms.ullTotalPhys >> 20),
            (unsigned long long)(ms.ullAvailPageFile >> 20));
    PROCESS_MEMORY_COUNTERS pmc{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof pmc))
        cbf("process memory: %llu MB working set, %llu MB peak\r\n",
            (unsigned long long)(pmc.WorkingSetSize >> 20), (unsigned long long)(pmc.PeakWorkingSetSize >> 20));
    cbf("state         : theme=%d tech=%s docs=%d active=%d\r\n", g.themeId,
        g.techMode == 1 ? "Direct2D" : "GDI", (int)g.docs.size(), g.active);
    cb("\r\nrecent activity (oldest first):\r\n");
    LONG at = s_crumbAt;
    int have = at < 32 ? (int)at : 32;
    for (int i = 0; i < have; ++i) {
        cb("  - ");
        cbw(s_crumbs[(int)((at - have + i) & 31)].t);
        cb("\r\n");
    }
    crashStack();
    wchar_t name[128];
    _snwprintf(name, 127, L"crash-%04d%02d%02d-%02d%02d%02d", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    name[127] = 0;
    std::wstring base = s_logDir.empty() ? std::wstring() : s_logDir + L"\\" + name;
    cb("\r\nreport end\r\n");
    if (!base.empty()) {
        if (s_crashDumpEnabled) crashDump(base + L".dmp");
        std::string report = redact(std::string(s_cbuf, s_cn));
        logWrite(base + L".log", report.data(), (DWORD)report.size(), false);
        cbReset();
        cbf("crash report written: %ls.log%s", name, s_crashDumpEnabled ? " / .dmp" : "");
        logLine(s_cbuf);
    }
    InterlockedExchange(&s_crashBusy, 0);
    return EXCEPTION_EXECUTE_HANDLER;
}

static void diagTerminate() {
    crumb(L"std::terminate");
    logLine("std::terminate called (uncaught C++ exception) - aborting");
    std::abort();
}

// Rotates app.log at 2 MB and keeps the ten most recent crash reports.
static void diagPrune() {
    std::wstring log = s_logDir + L"\\app.log";
    HANDLE h = CreateFileW(log.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        LARGE_INTEGER sz{};
        GetFileSizeEx(h, &sz);
        CloseHandle(h);
        if (sz.QuadPart > 2LL * 1024 * 1024) {
            std::wstring old = s_logDir + L"\\app.old.log";
            DeleteFileW(old.c_str());
            MoveFileExW(log.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING);
        }
    }
    WIN32_FIND_DATAW fd{};
    HANDLE f = FindFirstFileW((s_logDir + L"\\crash-*.log").c_str(), &fd);
    std::vector<std::pair<unsigned long long, std::wstring>> found;
    if (f != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            ULARGE_INTEGER t;
            t.LowPart = fd.ftLastWriteTime.dwLowDateTime;
            t.HighPart = fd.ftLastWriteTime.dwHighDateTime;
            found.push_back({t.QuadPart, s_logDir + L"\\" + fd.cFileName});
        } while (FindNextFileW(f, &fd));
        FindClose(f);
    }
    if (found.size() > 10) {
        std::sort(found.begin(), found.end());
        for (size_t i = 0; i + 10 < found.size(); ++i) {
            DeleteFileW(found[i].second.c_str());
            std::wstring dmp = found[i].second;
            dmp.replace(dmp.size() - 4, 4, L".dmp");
            DeleteFileW(dmp.c_str());
        }
    }
}

static void diagBegin(const std::wstring& logDir) {
    s_logDir = logDir;
    redactInit();
    diagPrune();
    wchar_t dumpSetting[8]{};
    DWORD dumpSettingLength = GetEnvironmentVariableW(L"SIMPLE_NOTEPAD_CRASH_DUMPS", dumpSetting, 8);
    s_crashDumpEnabled = dumpSettingLength == 1 && dumpSetting[0] == L'1';
    logf(L"crash memory dumps: %s", s_crashDumpEnabled ? L"enabled by environment" : L"disabled by default");
    wchar_t exe[MAX_PATH] = L"";
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    logf(L"---- SimpleNotepad start (pid %lu, dpi %d)", GetCurrentProcessId(), g.dpi);
    logf(L"exe: %s", exe);
    SetUnhandledExceptionFilter(crashFilter);
    std::set_terminate(diagTerminate);
}

// ----------------------------------------------------------------------------
//  GPU and composition
//
//  Scintilla text and editor scrolling use GDI on the CPU. Windows' DWM
//  compositor presents window frames and the existing tab-strip glide using
//  the system's normal GPU composition path. The optional adapter preference
//  flags below remain available for older launch shortcuts:
//
//    --gpu=power    integrated GPU first                GpuPreference=1
//    --gpu=high     discrete GPU                        GpuPreference=2
//    --gpu=default  let Windows decide (drops the entry)
//
//  The default is to touch no registry value at all.  Writing a preference is a
//  change to a Windows setting, so it only happens when the user asks for it.
//
//  The default is to touch no registry value. An explicit preference is only
//  written when requested, and an existing Windows choice is left in charge.
// ----------------------------------------------------------------------------
static void setGpuPreference(int mode) {
    wchar_t exe[MAX_PATH] = L"";
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    const wchar_t* key = L"Software\\Microsoft\\DirectX\\UserGpuPreferences";
    std::wstring old;
    DWORD sz = 0;
    if (RegGetValueW(HKEY_CURRENT_USER, key, exe, RRF_RT_REG_SZ, nullptr, nullptr, &sz) == ERROR_SUCCESS && sz > 2) {
        std::wstring buf(sz / sizeof(wchar_t), 0);
        if (RegGetValueW(HKEY_CURRENT_USER, key, exe, RRF_RT_REG_SZ, nullptr, buf.data(), &sz) == ERROR_SUCCESS) {
            buf.resize(wcslen(buf.c_str()));
            old = buf;
        }
    }
    if (mode == 0) {   // untouched: no read, no write, no delete
        logf(L"gpu preference: left to Windows (no registry change)");
        return;
    }
    if (mode == 3) {
        if (!old.empty()) RegDeleteKeyValueW(HKEY_CURRENT_USER, key, exe);
        logf(L"gpu preference: removed (was %s)", old.empty() ? L"none" : old.c_str());
        return;
    }
    const wchar_t* val = mode == 2 ? L"GpuPreference=2;" : L"GpuPreference=1;";
    if (old.empty()) {
        RegSetKeyValueW(HKEY_CURRENT_USER, key, exe, REG_SZ, val, (DWORD)((wcslen(val) + 1) * sizeof(wchar_t)));
        logf(L"gpu preference: wrote %s (takes effect on the next start)", val);
    } else {
        logf(L"gpu preference: kept %s", old.c_str());
    }
}

// Logs the adapters DXGI sees for diagnostics.
static void logGpuAdapters() {
    HMODULE d = loadSystemDll(L"dxgi.dll");
    if (!d) {
        logf(L"gpu: dxgi.dll not available");
        return;
    }
    static const GUID kFactory1 = {0x770aae78, 0xf26f, 0x4dba, {0xa8, 0x29, 0x25, 0x3c, 0x83, 0xd1, 0xb3, 0x87}};
    auto create = (HRESULT(WINAPI*)(REFIID, void**))(void*)GetProcAddress(d, "CreateDXGIFactory1");
    if (create) {
        IDXGIFactory1* f = nullptr;
        if (SUCCEEDED(create(kFactory1, (void**)&f)) && f) {
            IDXGIAdapter1* a = nullptr;
            int i = 0;
            for (; f->EnumAdapters1((UINT)i, &a) == S_OK; ++i) {
                DXGI_ADAPTER_DESC1 desc{};
                if (SUCCEEDED(a->GetDesc1(&desc)))
                    logf(L"gpu[%d]%s %s: video %llu MB, shared %llu MB", i, i == 0 ? L" (used by text)" : L"",
                         desc.Description, (unsigned long long)(desc.DedicatedVideoMemory >> 20),
                         (unsigned long long)(desc.SharedSystemMemory >> 20));
                a->Release();
            }
            f->Release();
            logf(L"gpu: %d adapter(s)", i);
        }
    }
    FreeLibrary(d);
}

// ----------------------------------------------------------------------------
//  Forward declarations
// ----------------------------------------------------------------------------
static void layout();
static HWND g_menubar = nullptr;
static void updateStatus();
static bool frameResizeCursor();
static void updateTitle();
static void invalidateTabs();
static void activate(int i);
static void cancelTabSwitchMotion();
static void startTabSwitchMotion(int oldIndex, int newIndex);
static void tabSwitchMotionTick();
static Doc* newDoc();
static bool openFile(const std::wstring& path);
static bool closeDoc(int i);
static bool saveDoc(int i, bool saveAs);
static void ensureVisible(HWND h);
static void applyTheme();
static void showFind(bool replace);
static void findNext(bool forward);
static void showEditorMenu(Doc& d);
static void recreateUiFonts();
constexpr UINT_PTR TIMER_DETECT = 1, TIMER_CRASH_TEST = 99;

// ----------------------------------------------------------------------------
//  Message box with Save / Don't Save / Cancel captions
// ----------------------------------------------------------------------------
static void drawOwnerButton(const DRAWITEMSTRUCT* di);
static HWND s_titleHwnd = nullptr;
static bool s_titleDark = false;
static COLORREF s_titleCap = (COLORREF)-1;
// Ask Windows 11 for native rounding; pre-Windows 11 builds receive an exact
// rectangular region because their DWM corner preference API is unavailable.
static bool s_squareLegacyCorners = false;
static int s_squareRegionWidth = 0, s_squareRegionHeight = 0;
static void updateLegacySquareRegion(HWND h, bool redraw) {
    if (!s_squareLegacyCorners || !h) return;
    RECT wr{};
    if (!GetWindowRect(h, &wr)) return;
    int width = wr.right - wr.left, height = wr.bottom - wr.top;
    if (width <= 0 || height <= 0 || (width == s_squareRegionWidth && height == s_squareRegionHeight)) return;
    HRGN region = CreateRectRgn(0, 0, width, height);
    if (!region) return;
    if (SetWindowRgn(h, region, redraw)) {
        // SetWindowRgn owns the region after a successful call.
        s_squareRegionWidth = width;
        s_squareRegionHeight = height;
    } else {
        DeleteObject(region);
    }
}

static void applyWindowCorners(HWND h) {
    if (!h) return;
    DWORD build = 0;
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    auto rtlGetVersion = ntdll ? (LONG(WINAPI*)(OSVERSIONINFOW*))
        (void*)GetProcAddress(ntdll, "RtlGetVersion") : nullptr;
    if (rtlGetVersion) {
        OSVERSIONINFOW version{};
        version.dwOSVersionInfoSize = sizeof(version);
        if (rtlGetVersion(&version) == 0) build = version.dwBuildNumber;
    }
    s_squareLegacyCorners = build > 0 && build < 22000;
    HMODULE dwm = loadSystemDll(L"dwmapi.dll");
    auto fn = dwm ? (HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD))
        (void*)GetProcAddress(dwm, "DwmSetWindowAttribute") : nullptr;
    if (fn) {
        constexpr DWORD DWMWA_WINDOW_CORNER_PREFERENCE = 33;
        constexpr DWORD DWMWCP_DEFAULT = 0;
        constexpr DWORD DWMWCP_DONOTROUND = 1;
        constexpr DWORD DWMWCP_ROUND = 2;
        const DWORD preference = build == 0 ? DWMWCP_DEFAULT :
                                build >= 22000 ? DWMWCP_ROUND : DWMWCP_DONOTROUND;
        fn(h, DWMWA_WINDOW_CORNER_PREFERENCE, &preference, sizeof(preference));
    }
    // The DWM corner preference first shipped in Windows 11. On Windows 10 a
    // rectangular region keeps the custom client and its children sharp too.
    updateLegacySquareRegion(h, false);
}

static void darkTitle(HWND h) {
    if (!h) return;
    // Avoid a frame refresh on every activation when nothing changed.
    if (h == g.main) {
        if (s_titleHwnd == h && s_titleDark == g.dark && s_titleCap == g.theme.uiBg) return;
        s_titleHwnd = h;
        s_titleDark = g.dark;
        s_titleCap = g.theme.uiBg;
    }
    BOOL dark = g.dark ? TRUE : FALSE;
    HMODULE dwm = loadSystemDll(L"dwmapi.dll");
    if (!dwm) return;
    auto fn = (HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD))(void*)GetProcAddress(dwm, "DwmSetWindowAttribute");
    if (!fn) return;
    // 20 = DWMWA_USE_IMMERSIVE_DARK_MODE (Win10 2004+ / Win11); 19 = older Win10 builds.
    if (FAILED(fn(h, 20, &dark, sizeof dark))) fn(h, 19, &dark, sizeof dark);
    // Windows 11 also lets us choose the exact caption colour.  Every theme
    // paints the caption in its own surface colour so the frame belongs to the
    // app; older Windows just ignores the attribute.
    const DWORD DWMWA_BORDER_COLOR = 34, DWMWA_CAPTION_COLOR = 35, DWMWA_TEXT_COLOR = 36;
    COLORREF cap = g.theme.uiBg, txt = g.theme.uiFg;
    constexpr COLORREF kDwmBorderUseDefault = 0xFFFFFFFEu;
    COLORREF brd = kDwmBorderUseDefault;
    fn(h, DWMWA_CAPTION_COLOR, &cap, sizeof cap);
    fn(h, DWMWA_BORDER_COLOR, &brd, sizeof brd);
    fn(h, DWMWA_TEXT_COLOR, &txt, sizeof txt);
    // DWM caches the frame, so repaint it now instead of waiting for a
    // minimize/restore cycle to show the new colours.
    SetWindowPos(h, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    RedrawWindow(h, nullptr, nullptr, RDW_FRAME | RDW_INVALIDATE | RDW_UPDATENOW);
}
struct MsgCtx { std::wstring text; int result = 0; int closeId = IDOK; };
static LRESULT CALLBACK MsgProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    auto* c = (MsgCtx*)GetWindowLongPtrW(h, GWLP_USERDATA);
    switch (m) {
    case WM_COMMAND: {
        UINT id = LOWORD(w);
        if (c && (id == IDOK || id == IDYES || id == IDNO || id == IDCANCEL)) { c->result = (int)id; DestroyWindow(h); }
        return 0;
    }
    case WM_DRAWITEM: drawOwnerButton((DRAWITEMSTRUCT*)l); return TRUE;
    case WM_ERASEBKGND: { RECT rc; GetClientRect(h, &rc); FillRect((HDC)w, &rc, g.brUi); return 1; }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc;
        GetClientRect(h, &rc);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, g.theme.uiFg);
        SelectObject(dc, g.uiFont);
        RECT r{D(20), D(18), rc.right - D(20), rc.bottom};
        if (c) DrawTextW(dc, c->text.c_str(), -1, &r, DT_WORDBREAK | DT_NOPREFIX);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_CLOSE: if (c) c->result = c->closeId; DestroyWindow(h); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
static int msgBox(const wchar_t* text, const wchar_t* title, UINT type, const wchar_t* yes = nullptr, const wchar_t* no = nullptr) {
    HWND owner = (g.findDlg && GetActiveWindow() == g.findDlg) ? g.findDlg : g.main;
    MsgCtx ctx;
    ctx.text = text;
    UINT bt = type & 0xF;
    std::vector<std::pair<int, const wchar_t*>> bs;
    if (bt == MB_YESNO || bt == MB_YESNOCANCEL) {
        bs.push_back({IDYES, yes ? yes : L"Yes"});
        bs.push_back({IDNO, no ? no : L"No"});
        if (bt == MB_YESNOCANCEL) bs.push_back({IDCANCEL, L"Cancel"});
    } else bs.push_back({IDOK, L"OK"});
    ctx.closeId = bt == MB_YESNOCANCEL ? IDCANCEL : bt == MB_YESNO ? IDNO : IDOK;
    HDC dc = GetDC(nullptr);
    SelectObject(dc, g.uiFont);
    RECT tr{0, 0, D(380), 0};
    DrawTextW(dc, text, -1, &tr, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    ReleaseDC(nullptr, dc);
    int cw = D(420), ch = D(18) + tr.bottom + D(24) + D(30) + D(16);
    DWORD st = WS_POPUP | WS_CAPTION | WS_SYSMENU;
    RECT r{0, 0, cw, ch};
    AdjustWindowRectEx(&r, st, FALSE, WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT);
    RECT orc{};
    if (owner) GetWindowRect(owner, &orc);
    else { orc.left = 0; orc.top = 0; orc.right = GetSystemMetrics(SM_CXSCREEN); orc.bottom = GetSystemMetrics(SM_CYSCREEN); }
    int W = r.right - r.left, H = r.bottom - r.top;
    HWND h = CreateWindowExW(WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT, L"SNMsg", title, st,
                             (orc.left + orc.right - W) / 2, (orc.top + orc.bottom - H) / 2, W, H, owner, nullptr, g.inst, nullptr);
    SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)&ctx);
    int n = (int)bs.size(), bw = D(100), bx = cw - D(16) - n * bw - (n - 1) * D(8);
    HWND first = nullptr;
    for (int i = 0; i < n; ++i) {
        HWND b = CreateWindowExW(0, L"BUTTON", bs[i].second,
                                 WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW | (i == 0 ? BS_DEFPUSHBUTTON : 0),
                                 bx + i * (bw + D(8)), ch - D(16) - D(30), bw, D(30), h, (HMENU)(INT_PTR)bs[i].first, g.inst, nullptr);
        SendMessageW(b, WM_SETFONT, (WPARAM)g.uiFont, TRUE);
        if (!first) first = b;
    }
    darkTitle(h);
    EnableWindow(owner, FALSE);
    ShowWindow(h, SW_SHOW);
    SetFocus(first);
    MSG msg;
    while (IsWindow(h) && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE && (msg.hwnd == h || IsChild(h, msg.hwnd))) {
            ctx.result = ctx.closeId;
            DestroyWindow(h);
            continue;
        }
        if (!IsDialogMessageW(h, &msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    }
    EnableWindow(owner, TRUE);
    SetForegroundWindow(owner);
    return ctx.result ? ctx.result : ctx.closeId;
}
static int askSave(const std::wstring& name) {
    return msgBox((L"Do you want to save changes to " + name + L"?").c_str(), L"Notepad", MB_YESNOCANCEL, L"Save", L"Don't Save");
}
static void errBox(const std::wstring& msg) { msgBox(msg.c_str(), L"Notepad", MB_OK | MB_ICONERROR); }
static std::wstring lastErr(DWORD e = GetLastError()) {
    wchar_t* buf = nullptr;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                   nullptr, e, 0, (LPWSTR)&buf, 0, nullptr);
    std::wstring s = buf ? buf : L"Unknown error";
    if (buf) LocalFree(buf);
    return s;
}

// ----------------------------------------------------------------------------
//  Scintilla styling
// ----------------------------------------------------------------------------
static void updateGutter(Doc& d, bool force = false) {
    HWND h = d.hwnd;
    int w = 0;
    if (g.lineNumbers) {
        int lines = (int)S(h, sc::GETLINECOUNT);
        int digits = std::max<int>(3, (int)std::to_wstring(lines).size());
        std::string nines(digits, '9');
        w = (int)S(h, sc::TEXTWIDTH, sc::STYLE_LINENUMBER, (LPARAM)nines.c_str()) + D(14);
    }
    if (force || w != d.gutterW) {
        S(h, sc::SETMARGINWIDTHN, 0, w);
        d.gutterW = w;
    }
}

static void highlightFuncs(Doc& d) {
    if (!d.lang || strcmp(d.lang->lexer, "cpp") != 0) return;
    HWND h = d.hwnd;
    S(h, 2500, 8);  // SCI_SETINDICATORCURRENT
    long long first = S(h, 2152), on = S(h, 2370), lines = S(h, sc::GETLINECOUNT);
    long long l0 = S(h, 2221, first), l1 = std::min<long long>(lines - 1, S(h, 2221, first + on) + 1);
    long long a = S(h, 2167, l0), b = S(h, 2136, l1);
    S(h, 2505, a, b - a);  // SCI_INDICATORCLEARRANGE
    static const char* pat = "[A-Za-z_][A-Za-z0-9_]*(?=[ \t]*\\()";
    S(h, sc::SETSEARCHFLAGS, 0x00200000 | 0x00800000);
    long long pos = a;
    for (int guard = 0; pos < b && guard < 4000; ++guard) {
        S(h, 2686, pos, b);
        long long f = S(h, sc::SEARCHINTARGET, strlen(pat), (LPARAM)pat);
        if (f < 0) break;
        long long e = S(h, sc::GETTARGETEND);
        if (S(h, 2010, f) == 11) S(h, 2504, f, e - f);
        pos = e > f ? e : f + 1;
    }
}

// ---------------------------------------------------------------------------
//  Markdown engine: block scan -> inline parse -> Scintilla styles
//
//  The document buffer is never modified.  Everything below only computes
//  style bytes for character ranges and hands them to SCI_SETSTYLING, so the
//  source text ("- ", "* ", "+ ", "**", "#", fences, tables, frontmatter) is
//  always exactly what the user typed and saving is a plain copy of the
//  buffer.  No visual transformation ever has to be reversed.
//
//  Two independent layers:
//    * block scan   - line oriented, one compact record per line plus a
//                     checkpoint every 256 lines, so an edit only rescans from
//                     the nearest checkpoint instead of the whole document.
//    * inline parse - per line, with real delimiter/link/code handling and
//                     source offsets; markers are styled, never removed.
// ---------------------------------------------------------------------------
// Style numbers 32..39 are reserved by Scintilla (STYLE_DEFAULT and friends),
// so the markdown styles start at 40; a markdown document has no lexer, so the
// whole 40..255 range belongs to this engine.
enum MdStyle : int {
    MD_TEXT = 40, MD_HIDE, MD_MARK, MD_H1, MD_H2, MD_H3, MD_H4, MD_H5, MD_H6,
    MD_BOLD, MD_ITALIC, MD_BOLDITALIC, MD_STRIKE, MD_CODE, MD_CODEBLOCK, MD_CODEFENCE,
    MD_LINK, MD_URL, MD_QUOTE, MD_LIST, MD_RULE, MD_TASK, MD_TABLEPIPE, MD_TABLEHEAD,
    MD_FRONT, MD_COMMENT, MD_HILITE, MD_MATH, MD_CALLOUT, MD_FOOTNOTE,
    MD_CODEKW, MD_CODESTR, MD_CODECMT, MD_COUNT
};
static_assert(MD_COUNT <= 96, "markdown style ids must stay inside the usable range");

enum MdBlock : unsigned char {
    MB_TEXT = 0, MB_BLANK, MB_H1, MB_H2, MB_H3, MB_H4, MB_H5, MB_H6, MB_QUOTE,
    MB_LIST, MB_RULE, MB_FENCE_OPEN, MB_FENCE_BODY, MB_FENCE_CLOSE, MB_INDENTCODE,
    MB_TABLE_ROW, MB_TABLE_SEP, MB_FRONT, MB_MATH_OPEN, MB_MATH_BODY,
    MB_SETEXT_H1, MB_SETEXT_H2, MB_REFDEF
};

static constexpr int kMdCheckEvery = 256;   // incremental scan checkpoint

static const Lang* langByExt(const char* ext);   // defined with the language table

static bool isMarkdown(const Doc& d) { return d.lang && strcmp(d.lang->lexer, "markdown") == 0; }
static bool isPlainTxt(const Doc& d) { return lowerExt(d.path) == L"txt"; }

static void mdDefineStyles(HWND h, const Theme& t) {
    std::string face = toUtf8(g.fontName);
    auto pt = [](double f) { return std::max(1, (int)std::lround(g.fontSize * f)); };
    auto def = [&](int st, COLORREF fg, COLORREF bg, double scale, bool bold, bool italic, bool under) {
        S(h, sc::STYLESETFONT, st, (LPARAM)face.c_str());
        S(h, sc::STYLESETSIZE, st, pt(scale));
        S(h, sc::STYLESETFORE, st, fg);
        S(h, sc::STYLESETBACK, st, bg);
        S(h, sc::STYLESETBOLD, st, bold ? 1 : 0);
        S(h, sc::STYLESETITALIC, st, italic ? 1 : 0);
        S(h, sc::STYLESETUNDERLINE, st, under ? 1 : 0);
    };
    const COLORREF bg = t.editorBg, fg = t.editorFg;
    const COLORREF head = t.syn[(int)Cat::Heading], code = t.syn[(int)Cat::Class];
    // Scintilla cannot give text a zero width, so a folded marker is drawn in
    // the paper colour at 1pt: it stays in the buffer and in the selection, it
    // just becomes a hairline the eye skips over.
    def(MD_HIDE, bg, bg, 0.1, false, false, false);
    def(MD_TEXT, fg, bg, 1.0, false, false, false);
    def(MD_MARK, t.uiDim, bg, 1.0, false, false, false);
    def(MD_H1, head, bg, 1.30, true, false, false);
    def(MD_H2, head, bg, 1.18, true, false, false);
    def(MD_H3, mixc(head, bg, 20), bg, 1.08, true, false, false);
    def(MD_H4, fg, bg, 1.0, true, false, false);
    def(MD_H5, mixc(fg, bg, 25), bg, 1.0, true, false, false);
    def(MD_H6, mixc(fg, bg, 40), bg, 1.0, true, true, false);
    def(MD_BOLD, fg, bg, 1.0, true, false, false);
    def(MD_ITALIC, fg, bg, 1.0, false, true, false);
    def(MD_BOLDITALIC, fg, bg, 1.0, true, true, false);
    def(MD_STRIKE, mixc(fg, bg, 45), bg, 1.0, false, false, false);
    def(MD_CODE, code, t.caretLine, 0.95, false, false, false);
    def(MD_CODEBLOCK, code, t.caretLine, 1.0, false, false, false);
    def(MD_CODEFENCE, t.uiDim, mixc(bg, t.caretLine, 60), 0.95, false, false, false);
    def(MD_LINK, t.accent, bg, 1.0, false, false, true);
    def(MD_URL, t.uiDim, bg, 0.92, false, false, false);
    def(MD_QUOTE, mixc(fg, bg, 25), bg, 1.0, false, true, false);
    def(MD_LIST, t.uiDim, bg, 1.0, false, false, false);
    def(MD_RULE, t.uiDim, bg, 1.0, false, false, false);
    def(MD_TASK, t.syn[(int)Cat::Keyword], bg, 1.0, true, false, false);
    def(MD_TABLEPIPE, mixc(t.uiDim, bg, 35), bg, 1.0, false, false, false);
    def(MD_TABLEHEAD, fg, bg, 1.0, true, false, false);
    def(MD_FRONT, mixc(fg, bg, 35), mixc(bg, t.caretLine, 55), 0.95, false, true, false);
    def(MD_COMMENT, mixc(fg, bg, 55), bg, 0.95, false, true, false);
    def(MD_HILITE, fg, mixc(t.accent, bg, 22), 1.0, false, false, false);
    def(MD_MATH, code, t.caretLine, 0.98, false, false, false);
    def(MD_CALLOUT, t.accent, bg, 1.0, true, false, false);
    def(MD_FOOTNOTE, t.accent, bg, 0.88, false, false, false);
    def(MD_CODEKW, t.syn[(int)Cat::Keyword], t.caretLine, 1.0, true, false, false);
    def(MD_CODESTR, t.syn[(int)Cat::String], t.caretLine, 1.0, false, false, false);
    def(MD_CODECMT, t.syn[(int)Cat::Comment], t.caretLine, 1.0, false, true, false);
    // A font cannot draw a strike-through in Scintilla, so ~~text~~ is drawn
    // with an indicator (INDIC_STRIKE) over the already styled range.
    constexpr int kStrikeInd = 9;
    S(h, sc::INDICSETSTYLE, kStrikeInd, 4);
    // The strike line is drawn in the text colour and fully opaque; a dimmed
    // colour made it invisible against the editor background.
    S(h, sc::INDICSETALPHA, kStrikeInd, 255);
    S(h, sc::INDICSETFORE, kStrikeInd, fg);
    S(h, sc::INDICSETUNDER, kStrikeInd, 1);
}

// ---------------------------------------------------------------------------
//  Small text helpers
// ---------------------------------------------------------------------------
static std::string mdLineText(HWND h, long long line) {
    long long a = S(h, sc::POSITIONFROMLINE, line);
    long long b = S(h, sc::GETLINEENDPOSITION, line);
    size_t len = (size_t)std::max<long long>(0, b - a);
    std::string s(len + 1, '\0');
    S(h, sc::GETLINE, line, (LPARAM)s.data());
    s.resize(len);
    return s;
}

static void mdFill(std::vector<unsigned char>& st, size_t a, size_t b, unsigned char v) {
    if (a > st.size()) return;
    if (b > st.size()) b = st.size();
    for (size_t i = a; i < b; ++i) st[i] = v;
}

static bool mdSp(char c) { return c == ' ' || c == '\t' || c == '\r'; }
static bool mdPunct(char c) { return std::ispunct((unsigned char)c) != 0; }
static bool mdAlnum(char c) { return std::isalnum((unsigned char)c) != 0 || c == '_'; }

static size_t mdRTrim(const std::string& s, size_t a) {
    size_t e = s.size();
    while (e > a && mdSp(s[e - 1])) --e;
    return e;
}

static const Lang* mdLangFromInfo(const std::string& info) {
    size_t a = 0, b = info.size();
    while (a < b && mdSp(info[a])) ++a;
    size_t e = a;
    while (e < b && !mdSp(info[e])) ++e;
    if (e == a) return nullptr;
    std::string n = info.substr(a, e - a);
    for (auto& c : n) c = (char)std::tolower((unsigned char)c);
    static const struct { const char* name; const char* ext; } alias[] = {
        {"c++", "cpp"}, {"cc", "cpp"}, {"cxx", "cpp"}, {"cs", "cs"}, {"csharp", "cs"},
        {"javascript", "js"}, {"jsx", "js"}, {"typescript", "ts"}, {"tsx", "ts"},
        {"python", "py"}, {"py3", "py"}, {"shell", "bash"}, {"sh", "bash"}, {"zsh", "bash"},
        {"powershell", "ps1"}, {"ps", "ps1"}, {"rust", "rs"}, {"golang", "go"},
        {"ruby", "rb"}, {"yml", "yaml"}, {"markdown", "markdown"}, {"md", "markdown"},
        {"plain", "txt"}, {"text", "txt"}, {"hpp", "cpp"}, {"h", "c"}, {"objc", "c"}};
    for (auto& a2 : alias)
        if (n == a2.name) return langByExt(a2.ext);
    return langByExt(n.c_str());   // cpp, c, js, py, json, html, ... (unknown -> nullptr)
}

// ---------------------------------------------------------------------------
//  Block scan
// ---------------------------------------------------------------------------
static bool mdIsAtx(const std::string& s, size_t i, int& level, size_t& textStart) {
    if (i >= s.size() || s[i] != '#') return false;
    size_t k = i;
    int n = 0;
    while (k < s.size() && s[k] == '#' && n < 7) { ++k; ++n; }
    if (n < 1 || n > 6) return false;
    if (k < s.size() && s[k] != ' ' && s[k] != '\t') return false;
    level = n;
    while (k < s.size() && (s[k] == ' ' || s[k] == '\t')) ++k;
    textStart = k;
    return true;
}

static bool mdIsFenceOpen(const std::string& s, size_t i, char& ch, size_t& len, size_t& infoStart) {
    if (i >= s.size() || (s[i] != '`' && s[i] != '~')) return false;
    ch = s[i];
    size_t k = i;
    while (k < s.size() && s[k] == ch) ++k;
    len = k - i;
    if (len < 3) return false;
    if (ch == '`' && s.find('`', k) != std::string::npos) return false;  // info-string rule
    infoStart = k;
    return true;
}

static bool mdIsFenceClose(const std::string& s, size_t i, char ch, size_t len) {
    if (i >= s.size() || s[i] != ch) return false;
    size_t k = i;
    while (k < s.size() && s[k] == ch) ++k;
    if (k - i < len) return false;
    for (size_t j = k; j < s.size(); ++j)
        if (!mdSp(s[j])) return false;
    return true;
}

static bool mdIsRule(const std::string& s, size_t i, char& ch) {
    if (i >= s.size()) return false;
    char c = s[i];
    if (c != '-' && c != '*' && c != '_') return false;
    int count = 0;
    for (size_t k = i; k < s.size(); ++k) {
        if (s[k] == c) ++count;
        else if (!mdSp(s[k])) return false;
    }
    if (count < 3) return false;
    ch = c;
    return true;
}

static bool mdIsListMarker(const std::string& s, size_t i, size_t& after) {
    if (i >= s.size()) return false;
    char c = s[i];
    if (c == '-' || c == '*' || c == '+') {
        if (i + 1 < s.size() && (s[i + 1] == ' ' || s[i + 1] == '\t')) { after = i + 1; return true; }
        return false;
    }
    size_t k = i;
    int digits = 0;
    while (k < s.size() && std::isdigit((unsigned char)s[k]) && digits < 10) { ++k; ++digits; }
    if (!digits) return false;
    if (k < s.size() && (s[k] == '.' || s[k] == ')') && k + 1 < s.size() && (s[k + 1] == ' ' || s[k + 1] == '\t')) {
        after = k + 1;
        return true;
    }
    return false;
}

static int mdPipes(const std::string& s, size_t i) {
    int n = 0;
    bool esc = false;
    for (size_t k = i; k < s.size(); ++k) {
        if (esc) { esc = false; continue; }
        if (s[k] == '\\') { esc = true; continue; }
        if (s[k] == '|') ++n;
    }
    return n;
}

static bool mdIsTableSep(const std::string& s, size_t i) {
    bool dash = false;
    int pipes = 0;
    for (size_t k = i; k < s.size(); ++k) {
        char c = s[k];
        if (c == '|') ++pipes;
        else if (c == '-') dash = true;
        else if (c != ':' && !mdSp(c)) return false;
    }
    return dash && pipes >= 1;
}

static bool mdIsRefDef(const std::string& s, size_t i) {
    if (i >= s.size() || s[i] != '[') return false;
    size_t rb = s.find(']', i + 1);
    if (rb == std::string::npos || rb + 1 >= s.size() || s[rb + 1] != ':') return false;
    return rb > i + 1;
}

static void mdLexLine(const std::string& s, MdState& st, Doc& d, long long ln, MdLine& out) {
    out = MdLine{};
    size_t i = 0;
    unsigned quotes = 0;
    for (;;) {
        size_t j = i;
        while (j < s.size() && (s[j] == ' ' || s[j] == '\t')) ++j;
        if (j < s.size() && s[j] == '>') {
            ++quotes;
            ++j;
            if (j < s.size() && (s[j] == ' ' || s[j] == '\t')) ++j;
            i = j;
            continue;
        }
        break;
    }
    out.quote = (unsigned char)std::min(quotes, 255u);
    size_t indentStart = i;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
    size_t indent = i - indentStart;
    size_t content = i;
    out.content = (unsigned int)content;
    size_t e = mdRTrim(s, content);
    bool blank = e <= content;

    if (st.front) {
        out.block = MB_FRONT;
        if (ln > 0 && e - content == 3 && s.compare(content, 3, "---") == 0) st.front = 0;
        return;
    }
    if (st.math) {
        out.block = MB_MATH_BODY;
        if (e - content == 2 && s.compare(content, 2, "$$") == 0) st.math = 0;
        return;
    }
    if (st.fenceChar) {
        if (mdIsFenceClose(s, content, (char)st.fenceChar, st.fenceLen)) {
            out.block = MB_FENCE_CLOSE;
            out.fenceChar = st.fenceChar;
            out.fenceLen = st.fenceLen;
            st.fenceChar = st.fenceLen = 0;
            st.code = nullptr;
        } else {
            out.block = MB_FENCE_BODY;
            out.code = st.code;
        }
        return;
    }
    if (blank) { out.block = MB_BLANK; return; }
    if (ln == 0 && indent == 0 && e - content == 3 && s.compare(content, 3, "---") == 0) {
        out.block = MB_FRONT;
        st.front = 1;
        return;
    }
    char fch = 0;
    size_t flen = 0, info = 0;
    if (mdIsFenceOpen(s, content, fch, flen, info)) {
        out.block = MB_FENCE_OPEN;
        out.fenceChar = (unsigned char)fch;
        out.fenceLen = (unsigned char)std::min<size_t>(flen, 255);
        out.code = mdLangFromInfo(s.substr(info, e - info));
        st.fenceChar = out.fenceChar;
        st.fenceLen = out.fenceLen;
        st.code = out.code;
        return;
    }
    if (indent >= 4) { out.block = MB_INDENTCODE; return; }
    int level = 0;
    size_t tstart = 0;
    if (mdIsAtx(s, content, level, tstart)) {
        out.block = (unsigned char)(MB_H1 + level - 1);
        out.content = (unsigned int)tstart;
        return;
    }
    char rch = 0;
    if (mdIsRule(s, content, rch)) {
        bool prevText = ln > 0 && (d.mdLines[(size_t)ln - 1].block == MB_TEXT ||
                                   d.mdLines[(size_t)ln - 1].block == MB_QUOTE);
        if (rch == '-' && prevText) { out.block = MB_SETEXT_H2; return; }
        out.block = MB_RULE;
        return;
    }
    if (s[content] == '=') {
        bool allEq = true;
        for (size_t k = content; k < e; ++k)
            if (s[k] != '=') { allEq = false; break; }
        if (allEq) {
            bool prevText = ln > 0 && (d.mdLines[(size_t)ln - 1].block == MB_TEXT ||
                                       d.mdLines[(size_t)ln - 1].block == MB_QUOTE);
            out.block = prevText ? MB_SETEXT_H1 : MB_RULE;
            return;
        }
    }
    if (quotes) { out.block = MB_QUOTE; return; }
    size_t after = 0;
    if (mdIsListMarker(s, content, after)) { out.block = MB_LIST; return; }
    if (mdIsTableSep(s, content) && mdPipes(s, content) >= 1) { out.block = MB_TABLE_SEP; return; }
    if (mdIsRefDef(s, content)) { out.block = MB_REFDEF; return; }
    if (mdPipes(s, content) >= 1) { out.block = MB_TABLE_ROW; return; }
    out.block = MB_TEXT;
}

static void mdScan(Doc& d, long long upto) {
    if (!d.hwnd) return;
    HWND h = d.hwnd;
    long long total = S(h, sc::GETLINECOUNT);
    if (total <= 0) return;
    if (d.mdValid > total) {
        d.mdValid = total;
        d.mdDirty = std::min<long long>(d.mdDirty, total);
        if ((long long)d.mdLines.size() > total) d.mdLines.resize((size_t)total);
        size_t cbs = (size_t)(total / kMdCheckEvery) + 1;
        if (d.mdChecks.size() > cbs) d.mdChecks.resize(cbs);
    }
    if (upto > total - 1) upto = total - 1;

    if (d.mdDirty < d.mdValid) {
        long long keep = (d.mdDirty / kMdCheckEvery) * (long long)kMdCheckEvery;
        if (keep < d.mdValid) {
            d.mdValid = keep;
            if ((long long)d.mdLines.size() > keep) d.mdLines.resize((size_t)keep);
            size_t cbs = (size_t)(keep / kMdCheckEvery) + 1;
            if (d.mdChecks.size() > cbs) d.mdChecks.resize(cbs);
        }
        d.mdDirty = d.mdValid;
    }
    if (d.mdValid > upto) return;

    MdState st;
    long long cb = d.mdValid / kMdCheckEvery;
    if (d.mdValid > 0 && (long long)d.mdChecks.size() > cb) st = d.mdChecks[(size_t)cb];
    if ((long long)d.mdLines.size() < d.mdValid) d.mdLines.resize((size_t)d.mdValid);

    for (long long ln = d.mdValid; ln <= upto; ++ln) {
        if (ln % kMdCheckEvery == 0) {
            size_t idx = (size_t)(ln / kMdCheckEvery);
            if (d.mdChecks.size() <= idx) d.mdChecks.resize(idx + 1);
            d.mdChecks[idx] = st;
        }
        std::string s = mdLineText(h, ln);
        MdLine info;
        mdLexLine(s, st, d, ln, info);
        if ((long long)d.mdLines.size() <= ln) d.mdLines.resize((size_t)ln + 1);
        d.mdLines[(size_t)ln] = info;
        d.mdValid = ln + 1;
    }
}

// ---------------------------------------------------------------------------
//  Inline parse
// ---------------------------------------------------------------------------
enum : unsigned char { M_BOLD = 1, M_ITAL = 2, M_STRIKE = 4, M_CODE = 8, M_LINK = 16, M_MARK = 32 };

static unsigned char mdInlineStyle(unsigned char mask) {
    if (mask & M_CODE) return (unsigned char)MD_CODE;
    if (mask & M_LINK) return (unsigned char)MD_LINK;
    if (mask & M_STRIKE) return (unsigned char)MD_STRIKE;
    if (mask & M_MARK) return (unsigned char)MD_HILITE;
    bool b = (mask & M_BOLD) != 0, it = (mask & M_ITAL) != 0;
    if (b && it) return (unsigned char)MD_BOLDITALIC;
    if (b) return (unsigned char)MD_BOLD;
    if (it) return (unsigned char)MD_ITALIC;
    return (unsigned char)MD_TEXT;
}

struct MdInline {
    const std::string& s;
    std::vector<unsigned char>& st;
    size_t caret;       // caret offset inside this line, or npos
    bool preview;       // live preview: fold markers
    bool caretHere;     // caret is on this line
};

static inline bool mdReveal(const MdInline& c, size_t open, size_t closeEnd) {
    return !c.preview || (c.caretHere && c.caret != std::string::npos && c.caret >= open && c.caret <= closeEnd);
}

// Position just past the code span that starts at i, or i when it is not closed.
static size_t mdSkipCode(const std::string& s, size_t i, size_t b) {
    size_t k = i;
    while (k < b && s[k] == '`') ++k;
    size_t ticks = k - i;
    for (size_t j = k; j < b;) {
        if (s[j] == '`') {
            size_t m = j;
            while (m < b && s[m] == '`') ++m;
            if (m - j == ticks) return m;
            j = m;
        } else {
            ++j;
        }
    }
    return i;
}

static void mdInlineScan(MdInline& c, size_t a, size_t b, unsigned char mask);

static void mdInlineScan(MdInline& c, size_t a, size_t b, unsigned char mask) {
    const std::string& s = c.s;
    std::vector<unsigned char>& st = c.st;
    if (a > s.size()) return;
    if (b > s.size()) b = s.size();
    size_t i = a;
    while (i < b) {
        char ch = s[i];
        if (ch == '\\' && i + 1 < b && mdPunct(s[i + 1])) {
            st[i] = mdReveal(c, i, i + 1) ? (unsigned char)MD_MARK : (unsigned char)MD_HIDE;
            st[i + 1] = mdInlineStyle(mask);
            i += 2;
            continue;
        }
        if (ch == '`') {
            size_t after = mdSkipCode(s, i, b);
            if (after == i) { st[i] = mdInlineStyle(mask); ++i; continue; }
            size_t k = i;
            while (k < b && s[k] == '`') ++k;
            size_t ticks = k - i;
            bool rev = mdReveal(c, i, after);
            mdFill(st, i, k, rev ? (unsigned char)MD_MARK : (unsigned char)MD_HIDE);
            mdFill(st, k, after - ticks, MD_CODE);
            mdFill(st, after - ticks, after, rev ? (unsigned char)MD_MARK : (unsigned char)MD_HIDE);
            i = after;
            continue;
        }
        if (ch == '$' && i + 1 < b && s[i + 1] != '$') {
            size_t close = std::string::npos;
            for (size_t j = i + 1; j < b; ++j) {
                if (s[j] == '\\') { ++j; continue; }
                if (s[j] == '$' && !mdSp(j > i + 1 ? s[j - 1] : ' ')) { close = j; break; }
            }
            if (close != std::string::npos) {
                bool rev = mdReveal(c, i, close);
                st[i] = rev ? (unsigned char)MD_MARK : (unsigned char)MD_HIDE;
                mdFill(st, i + 1, close, MD_MATH);
                st[close] = rev ? (unsigned char)MD_MARK : (unsigned char)MD_HIDE;
                i = close + 1;
                continue;
            }
        }
        if (ch == '%' && i + 1 < b && s[i + 1] == '%') {
            size_t close = std::string::npos;
            for (size_t j = i + 2; j + 1 < b; ++j)
                if (s[j] == '%' && s[j + 1] == '%') { close = j; break; }
            if (close != std::string::npos) {
                bool rev = mdReveal(c, i, close + 2);
                mdFill(st, i, close + 2, rev ? (unsigned char)MD_COMMENT : (unsigned char)MD_HIDE);
                i = close + 2;
                continue;
            }
        }
        if (ch == '!' && i + 1 < b && s[i + 1] == '[') {
            st[i] = c.preview ? (unsigned char)MD_HIDE : (unsigned char)MD_MARK;
            ++i;
            continue;
        }
        if (ch == '[' && i + 1 < b && s[i + 1] == '[') {
            size_t close = std::string::npos;
            for (size_t j = i + 2; j + 1 < b; ++j)
                if (s[j] == ']' && s[j + 1] == ']') { close = j; break; }
            if (close != std::string::npos) {
                size_t bar = std::string::npos;
                for (size_t j = i + 2; j < close; ++j)
                    if (s[j] == '|') { bar = j; break; }
                bool rev = mdReveal(c, i, close + 2);
                mdFill(st, i, i + 2, rev ? (unsigned char)MD_MARK : (unsigned char)MD_HIDE);
                if (bar != std::string::npos) {
                    mdFill(st, i + 2, bar + 1, rev ? (unsigned char)MD_MARK : (unsigned char)MD_HIDE);
                    mdFill(st, bar + 1, close, MD_LINK);
                } else {
                    mdFill(st, i + 2, close, MD_LINK);
                }
                mdFill(st, close, close + 2, rev ? (unsigned char)MD_MARK : (unsigned char)MD_HIDE);
                i = close + 2;
                continue;
            }
        }
        if (ch == '[' && i + 1 < b && s[i + 1] == '^') {
            size_t rb = std::string::npos;
            for (size_t j = i + 2; j < b; ++j)
                if (s[j] == ']') { rb = j; break; }
            if (rb != std::string::npos) {
                bool rev = mdReveal(c, i, rb);
                mdFill(st, i, i + 2, rev ? (unsigned char)MD_MARK : (unsigned char)MD_HIDE);
                mdFill(st, i + 2, rb, MD_FOOTNOTE);
                st[rb] = rev ? (unsigned char)MD_MARK : (unsigned char)MD_HIDE;
                i = rb + 1;
                continue;
            }
        }
        if (ch == '[') {
            size_t rb = std::string::npos;
            int depth = 0;
            for (size_t j = i; j < b; ++j) {
                if (s[j] == '\\') { ++j; continue; }
                if (s[j] == '[') ++depth;
                else if (s[j] == ']' && --depth == 0) { rb = j; break; }
            }
            if (rb == std::string::npos) { st[i] = mdInlineStyle(mask); ++i; continue; }
            size_t endAll = rb + 1;
            bool haveDest = false;
            if (rb + 1 < b && s[rb + 1] == '(') {
                int pd = 0;
                for (size_t j = rb + 1; j < b; ++j) {
                    if (s[j] == '\\') { ++j; continue; }
                    if (s[j] == '(') ++pd;
                    else if (s[j] == ')' && --pd == 0) { endAll = j + 1; haveDest = true; break; }
                }
            } else if (rb + 1 < b && s[rb + 1] == '[') {
                for (size_t j = rb + 2; j < b; ++j)
                    if (s[j] == ']') { endAll = j + 1; haveDest = true; break; }
            }
            bool rev = mdReveal(c, i, haveDest ? endAll : rb);
            mdFill(st, i, i + 1, rev ? (unsigned char)MD_MARK : (unsigned char)MD_HIDE);
            mdInlineScan(c, i + 1, rb, (unsigned char)(mask | M_LINK));
            mdFill(st, rb, rb + 1, rev ? (unsigned char)MD_MARK : (unsigned char)MD_HIDE);
            if (haveDest) {
                mdFill(st, rb + 1, endAll, rev ? (unsigned char)MD_URL : (unsigned char)MD_HIDE);
                i = endAll;
            } else {
                i = rb + 1;
            }
            continue;
        }
        if (ch == '<') {
            size_t gt = s.find('>', i + 1);
            if (gt != std::string::npos && gt < b) {
                std::string in = s.substr(i + 1, gt - i - 1);
                bool looksUrl = in.find("://") != std::string::npos || in.rfind("mailto:", 0) == 0 ||
                                (in.find('@') != std::string::npos && in.find(' ') == std::string::npos);
                if (!in.empty() && in.find(' ') == std::string::npos && looksUrl) {
                    bool rev = mdReveal(c, i, gt);
                    st[i] = rev ? (unsigned char)MD_MARK : (unsigned char)MD_HIDE;
                    mdFill(st, i + 1, gt, MD_LINK);
                    st[gt] = rev ? (unsigned char)MD_MARK : (unsigned char)MD_HIDE;
                    i = gt + 1;
                    continue;
                }
            }
        }
        if ((ch == 'h' || ch == 'H') && b - i > 7 && (i == a || !mdAlnum(s[i - 1])) &&
            (s.compare(i, 7, "http://") == 0 || s.compare(i, 8, "https://") == 0)) {
            size_t j = i;
            while (j < b && !mdSp(s[j]) && s[j] != ')' && s[j] != ']' && s[j] != '>' && s[j] != '"' && s[j] != '<') ++j;
            while (j > i && (s[j - 1] == '.' || s[j - 1] == ',' || s[j - 1] == ';' || s[j - 1] == ':' ||
                             s[j - 1] == '!' || s[j - 1] == '?' || s[j - 1] == '*'))
                --j;
            mdFill(st, i, j, MD_LINK);
            i = j > i ? j : i + 1;
            continue;
        }
        if (ch == '*' || ch == '_' || ch == '~' || ch == '=') {
            size_t k = i;
            while (k < b && s[k] == ch) ++k;
            size_t run = k - i;
            if ((ch == '~' || ch == '=') && run < 2) { mdFill(st, i, k, mdInlineStyle(mask)); i = k; continue; }
            if (run > 3) { mdFill(st, i, k, mdInlineStyle(mask)); i = k; continue; }
            char pc = i > a ? s[i - 1] : ' ';
            char nc = k < b ? s[k] : ' ';
            bool canOpen = !mdSp(nc);
            bool canClose = !mdSp(pc);
            if (ch == '_') {
                canOpen = canOpen && !mdAlnum(pc);
                canClose = canClose && !mdAlnum(nc);
            }
            size_t closeAt = std::string::npos, closeLen = 0;
            if (canOpen) {
                for (size_t j = k; j < b;) {
                    if (s[j] == '\\') { j += 2; continue; }
                    if (s[j] == '`') { size_t nx = mdSkipCode(s, j, b); j = nx > j ? nx : j + 1; continue; }
                    if (s[j] == ch) {
                        size_t m = j;
                        while (m < b && s[m] == ch) ++m;
                        size_t cl = m - j;
                        char pcm = j > i ? s[j - 1] : ' ';
                        char ncm = m < b ? s[m] : ' ';
                        bool cClose = !mdSp(pcm);
                        if (ch == '_') cClose = cClose && !mdAlnum(ncm);
                        bool bigEnough = (ch == '~' || ch == '=') ? (cl >= 2 && cl >= run) : (cl >= run);
                        if (bigEnough && cClose) { closeAt = j; closeLen = cl; break; }
                        j = m;
                        continue;
                    }
                    ++j;
                }
            }
            if (closeAt == std::string::npos) { mdFill(st, i, k, mdInlineStyle(mask)); i = k; continue; }
            size_t use = (ch == '~' || ch == '=') ? 2 : std::min<size_t>({run, closeLen, 3});
            unsigned char bit;
            if (ch == '~') bit = M_STRIKE;
            else if (ch == '=') bit = M_MARK;
            else if (use >= 3) bit = (unsigned char)(M_BOLD | M_ITAL);
            else if (use == 2) bit = M_BOLD;
            else bit = M_ITAL;
            size_t oStart = k - use, cStart = closeAt;
            bool rev = mdReveal(c, oStart, cStart + use);
            mdFill(st, i, oStart, mdInlineStyle(mask));
            mdFill(st, oStart, k, rev ? (unsigned char)MD_MARK : (unsigned char)MD_HIDE);
            mdFill(st, cStart, cStart + use, rev ? (unsigned char)MD_MARK : (unsigned char)MD_HIDE);
            mdInlineScan(c, k, closeAt, (unsigned char)(mask | bit));
            i = cStart + use;
            continue;
        }
        size_t j = i;
        while (j < b) {
            char c2 = s[j];
            if (c2 == '\\' || c2 == '`' || c2 == '$' || c2 == '%' || c2 == '!' || c2 == '[' || c2 == '<' ||
                c2 == '*' || c2 == '_' || c2 == '~' || c2 == '=' || c2 == 'h' || c2 == 'H')
                break;
            ++j;
        }
        if (j == i) { st[i] = mdInlineStyle(mask); ++i; continue; }
        mdFill(st, i, j, mdInlineStyle(mask));
        i = j;
    }
}

// ---------------------------------------------------------------------------
//  Fenced-code colours: keywords / strings / comments for known languages
// ---------------------------------------------------------------------------
static const std::unordered_set<std::string>& mdKeywords(const Lang* lang) {
    static std::map<const Lang*, std::unordered_set<std::string>> cache;
    auto it = cache.find(lang);
    if (it != cache.end()) return it->second;
    std::unordered_set<std::string> set;
    for (auto& kv : lang->kw) {
        std::string cur;
        for (char c : kv.second) {
            if (c == ' ' || c == '\t' || c == '\n') {
                if (!cur.empty()) { set.insert(cur); cur.clear(); }
            } else {
                cur += c;
            }
        }
        if (!cur.empty()) set.insert(cur);
    }
    return cache.emplace(lang, std::move(set)).first->second;
}

static void mdCodeTokens(const std::string& s, std::vector<unsigned char>& st, const Lang* lang,
                         size_t from, size_t to) {
    mdFill(st, from, to, MD_CODEBLOCK);
    if (!lang) return;
    const auto& kw = mdKeywords(lang);
    size_t firstNonSpace = from;
    while (firstNonSpace < to && mdSp(s[firstNonSpace])) ++firstNonSpace;
    size_t i = from;
    while (i < to) {
        char c = s[i];
        if (c == '/' && i + 1 < to && s[i + 1] == '/') { mdFill(st, i, to, MD_CODECMT); return; }
        if (c == '-' && i + 1 < to && s[i + 1] == '-') { mdFill(st, i, to, MD_CODECMT); return; }
        if ((c == '#' || c == ';') && i == firstNonSpace) { mdFill(st, i, to, MD_CODECMT); return; }
        if (c == '"' || c == '\'' || c == '`') {
            size_t j = i + 1;
            while (j < to && s[j] != c) {
                if (s[j] == '\\') ++j;
                ++j;
            }
            if (j < to) ++j;
            mdFill(st, i, j, MD_CODESTR);
            i = j;
            continue;
        }
        if (std::isalpha((unsigned char)c) || c == '_') {
            size_t j = i;
            while (j < to && (std::isalnum((unsigned char)s[j]) || s[j] == '_')) ++j;
            if (j - i <= 24 && kw.count(s.substr(i, j - i))) mdFill(st, i, j, MD_CODEKW);
            i = j;
            continue;
        }
        ++i;
    }
}

// ---------------------------------------------------------------------------
//  Presentation
// ---------------------------------------------------------------------------
static void mdSend(HWND h, long long ln, const std::vector<unsigned char>& st) {
    if (st.empty()) return;
    long long start = S(h, sc::POSITIONFROMLINE, ln);
    if (start < 0) return;
    S(h, sc::STARTSTYLING, start, 0x1f);
    for (size_t i = 0, n = st.size(); i < n;) {
        size_t j = i;
        while (j < n && st[j] == st[i]) ++j;
        S(h, sc::SETSTYLING, (WPARAM)(j - i), st[i]);
        i = j;
    }
}

// "> [!note] Title": returns the offset just past the badge, or 0.
static size_t mdCalloutEnd(const std::string& s, size_t from) {
    if (from + 2 >= s.size() || s[from] != '[' || s[from + 1] != '!') return 0;
    size_t rb = s.find(']', from + 2);
    if (rb == std::string::npos) return 0;
    return rb + 1;
}

static void mdRenderLine(Doc& d, long long ln, const std::string& s, std::vector<unsigned char>& st,
                         size_t caret, bool caretHere) {
    const size_t n = s.size();
    st.assign(n, MD_TEXT);
    if (n == 0) return;
    if ((size_t)ln >= d.mdLines.size()) return;
    const MdLine& li = d.mdLines[(size_t)ln];
    unsigned char next = (d.mdLines.size() > (size_t)ln + 1) ? d.mdLines[(size_t)ln + 1].block : (unsigned char)MB_BLANK;
    unsigned char prev = ln > 0 ? d.mdLines[(size_t)ln - 1].block : (unsigned char)MB_BLANK;
    const bool preview = g.mdPreview;
    const bool reveal = !preview || caretHere;
    const unsigned char hidden = preview ? (unsigned char)MD_HIDE : (unsigned char)MD_MARK;
    const unsigned char shown = reveal ? (unsigned char)MD_MARK : hidden;
    MdInline in{s, st, caret, preview, caretHere};

    unsigned char block = li.block;
    if (block == MB_TEXT && (next == MB_SETEXT_H1 || next == MB_SETEXT_H2))
        block = (next == MB_SETEXT_H1) ? MB_H1 : MB_H2;

    switch (block) {
    case MB_BLANK:
        return;
    case MB_H1: case MB_H2: case MB_H3: case MB_H4: case MB_H5: case MB_H6: {
        size_t c = std::min<size_t>(li.content, n);
        unsigned char hs = (unsigned char)(MD_H1 + (block - MB_H1));
        mdFill(st, 0, c, shown);
        mdFill(st, c, n, hs);
        mdInlineScan(in, c, n, 0);
        for (size_t i = c; i < n; ++i)
            if (in.st[i] == MD_TEXT) in.st[i] = hs;
        return;
    }
    case MB_SETEXT_H1: case MB_SETEXT_H2:
        mdFill(st, 0, n, shown);
        return;
    case MB_RULE:
        mdFill(st, 0, n, MD_RULE);
        return;
    case MB_QUOTE: {
        size_t c = std::min<size_t>(li.content, n);
        for (size_t i = 0; i < c; ++i)
            st[i] = (s[i] == '>') ? shown : (unsigned char)MD_QUOTE;
        mdFill(st, c, n, MD_QUOTE);
        size_t scanFrom = c;
        if (li.quote) {
            size_t ce = mdCalloutEnd(s, c);
            if (ce) {
                mdFill(st, c, ce, MD_CALLOUT);
                scanFrom = ce;
            }
        }
        mdInlineScan(in, scanFrom, n, 0);
        for (size_t i = scanFrom; i < n; ++i)
            if (in.st[i] == MD_TEXT) in.st[i] = MD_QUOTE;
        return;
    }
    case MB_LIST: {
        size_t c = std::min<size_t>(li.content, n);
        size_t after = c;
        mdIsListMarker(s, c, after);
        mdFill(st, 0, after, MD_LIST);
        size_t t = after;
        while (t < n && mdSp(s[t])) ++t;
        if (t + 2 < n && s[t] == '[' && (s[t + 1] == ' ' || s[t + 1] == 'x' || s[t + 1] == 'X') && s[t + 2] == ']') {
            mdFill(st, t, t + 3, MD_TASK);
            t += 3;
            while (t < n && mdSp(s[t])) ++t;
        }
        mdInlineScan(in, t, n, 0);
        return;
    }
    case MB_TABLE_SEP: {
        bool realTable = prev == MB_TABLE_ROW || prev == MB_TEXT;
        if (!realTable) {
            for (size_t i = 0; i < n; ++i)
                if (s[i] == '|') st[i] = MD_TABLEPIPE;
            return;
        }
        // The separator is the table's header rule, so it stays visible as a
        // faint line instead of vanishing (Scintilla cannot draw borders).
        mdFill(st, 0, n, MD_URL);
        return;
    }
    case MB_TABLE_ROW: {
        bool head = next == MB_TABLE_SEP;
        bool inTable = head || prev == MB_TABLE_SEP || prev == MB_TABLE_ROW;
        if (!inTable) {
            for (size_t i = 0; i < n; ++i)
                if (s[i] == '|') st[i] = MD_TABLEPIPE;
            mdInlineScan(in, 0, n, 0);
            return;
        }
        size_t cellStart = 0;
        for (size_t i = 0; i <= n; ++i) {
            bool last = i == n;
            bool pipe = !last && s[i] == '|' && (i == 0 || s[i - 1] != '\\');
            if (!last && !pipe) continue;
            if (pipe) st[i] = MD_TABLEPIPE;
            size_t a2 = cellStart, b2 = i;
            mdInlineScan(in, a2, b2, 0);
            if (head)
                for (size_t q = a2; q < b2; ++q)
                    if (in.st[q] == MD_TEXT || in.st[q] == MD_BOLD) in.st[q] = MD_TABLEHEAD;
            cellStart = i + 1;
        }
        return;
    }
    case MB_FENCE_OPEN: case MB_FENCE_CLOSE: {
        mdFill(st, 0, n, MD_CODEFENCE);
        if (block == MB_FENCE_OPEN) {
            // The info string (```cpp) is dimmer than the fence itself.
            size_t c = std::min<size_t>((size_t)li.content + (size_t)li.fenceLen, n);
            mdFill(st, c, n, MD_URL);
        }
        return;
    }
    case MB_FENCE_BODY:
        mdCodeTokens(s, st, li.code, 0, n);
        return;
    case MB_INDENTCODE:
        mdFill(st, 0, n, MD_CODEBLOCK);
        return;
    case MB_FRONT:
        mdFill(st, 0, n, MD_FRONT);
        return;
    case MB_MATH_OPEN: case MB_MATH_BODY:
        mdFill(st, 0, n, MD_MATH);
        return;
    case MB_REFDEF: {
        size_t c = std::min<size_t>(li.content, n);
        size_t rb = s.find(']', c);
        mdFill(st, c, n, MD_URL);
        if (rb != std::string::npos && rb < n) {
            mdFill(st, c, rb + 1, MD_FOOTNOTE);
            if (rb + 1 < n) st[rb + 1] = MD_MARK;
        }
        return;
    }
    default: {
        size_t c = std::min<size_t>(li.content, n);
        if (li.quote) mdFill(st, 0, c, MD_QUOTE);
        mdInlineScan(in, c, n, 0);
        return;
    }
    }
}

// Fill the strike indicator over the MD_STRIKE runs of one line.  Scintilla
// keeps indicators separate from styles, so this never touches the text.
static void mdPaintStrikes(HWND h, long long lineStart, const std::vector<unsigned char>& st) {
    constexpr int kStrikeInd = 9;
    S(h, sc::SETINDICATORCURRENT, kStrikeInd);
    S(h, sc::INDICATORCLEARRANGE, lineStart, (long long)st.size());
    for (size_t i = 0, n = st.size(); i < n;) {
        if (st[i] != MD_STRIKE) { ++i; continue; }
        size_t j = i;
        while (j < n && st[j] == MD_STRIKE) ++j;
        S(h, sc::INDICATORFILLRANGE, lineStart + (long long)i, (long long)(j - i));
        i = j;
    }
}

static void styleMarkdown(Doc& d) {
    if (!isMarkdown(d) || !d.hwnd) return;
    HWND h = d.hwnd;
    long long total = S(h, sc::GETLINECOUNT);
    if (total <= 0) return;
    long long first = S(h, sc::GETFIRSTVISIBLELINE);
    long long screen = S(h, sc::LINESONSCREEN);
    if (screen < 1) screen = 1;
    long long pos = S(h, sc::GETCURRENTPOS);
    long long caretLine = S(h, sc::LINEFROMPOSITION, pos);
    long long l0 = std::max<long long>(0, first - 1);
    long long l1 = std::min<long long>(total - 1, first + screen + 2);
    mdScan(d, std::min<long long>(total - 1, l1 + 1));
    std::vector<unsigned char> st;
    for (long long ln = l0; ln <= l1; ++ln) {
        std::string s = mdLineText(h, ln);
        long long ls = S(h, sc::POSITIONFROMLINE, ln);
        size_t caret = (ln == caretLine && pos >= ls && pos <= ls + (long long)s.size())
                           ? (size_t)(pos - ls)
                           : std::string::npos;
        mdRenderLine(d, ln, s, st, caret, ln == caretLine);
        mdSend(h, ln, st);
        mdPaintStrikes(h, ls, st);
    }
}

// Strips markdown markup so pasted text arrives as plain prose.
static bool mdFence(const std::string& s, size_t ind);

static std::string mdStripInline(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size();) {
        char c = s[i];
        if (c == '\\' && i + 1 < s.size()) { o += s[i + 1]; i += 2; continue; }
        if ((c == '*' || c == '_' || c == '~') && i + 1 < s.size() && s[i + 1] == c) { i += 2; continue; }
        if (c == '*' || c == '_' || c == '~' || c == '`') {
            if (s.find(c, i + 1) == std::string::npos) { o += c; ++i; }
            else ++i;
            continue;
        }
        if (c == '!' && i + 1 < s.size() && s[i + 1] == '[') { ++i; continue; }
        if (c == '[') {
            size_t rb = s.find(']', i + 1);
            if (rb != std::string::npos) {
                o += s.substr(i + 1, rb - i - 1);
                i = rb + 1;
                if (i < s.size() && s[i] == '(') {
                    size_t rp = s.find(')', i);
                    if (rp != std::string::npos) i = rp + 1;
                }
                continue;
            }
        }
        o += c;
        ++i;
    }
    return o;
}

static std::string mdStrip(const std::string& in) {
    std::string out, line;
    bool inCode = false, firstLine = true;
    for (size_t i = 0; i <= in.size(); ++i) {
        if (i == in.size() || in[i] == '\n') {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            size_t ind = 0;
            while (ind < line.size() && (line[ind] == ' ' || line[ind] == '\t')) ++ind;
            std::string body;
            if (mdFence(line, ind)) {
                inCode = !inCode;
                body.clear();
            } else if (inCode) {
                body = line;
            } else {
                std::string t = mdStripInline(line);
                size_t k = 0;
                while (k < t.size() && (t[k] == ' ' || t[k] == '\t')) ++k;
                body = t.substr(k);
                size_t h = 0;
                while (h < body.size() && body[h] == '#') ++h;
                if (h > 0 && h <= 6 && (h == body.size() || body[h] == ' ' || body[h] == '\t')) {
                    while (h < body.size() && (body[h] == ' ' || body[h] == '\t')) ++h;
                    body = body.substr(h);
                }
                while (!body.empty() && body[0] == '>') {
                    body.erase(0, 1);
                    while (!body.empty() && (body[0] == ' ' || body[0] == '\t')) body.erase(0, 1);
                }
                if (body.size() > 1 && (body[0] == '-' || body[0] == '*' || body[0] == '+') && (body[1] == ' ' || body[1] == '\t'))
                    body = body.substr(2);
                else {
                    size_t dg = 0;
                    while (dg < body.size() && std::isdigit((unsigned char)body[dg])) ++dg;
                    if (dg > 0 && dg + 1 < body.size() && (body[dg] == '.' || body[dg] == ')') && (body[dg + 1] == ' ' || body[dg + 1] == '\t'))
                        body = body.substr(dg + 2);
                }
                if (body.size() >= 3 && body[0] == '[' && body[2] == ']') body = body.size() > 4 ? body.substr(4) : std::string();
                size_t e = body.size();
                while (e > 0 && (body[e - 1] == ' ' || body[e - 1] == '\t')) --e;
                body.resize(e);
            }
            if (!firstLine) out += '\n';
            out += body;
            firstLine = false;
            line.clear();
            if (i == in.size()) break;
        } else line += in[i];
    }
    return out;
}

// Fence opener test used by the paste-as-plain stripper.
static bool mdFence(const std::string& s, size_t ind) {
    if (s.size() < ind + 3) return false;
    char c = s[ind];
    if (c != '`' && c != '~') return false;
    size_t k = ind;
    while (k < s.size() && s[k] == c) ++k;
    return k - ind >= 3;
}

static void pastePlain(Doc& d) {
    std::string utf8;
    if (OpenClipboard(g.main)) {
        if (HANDLE h = GetClipboardData(CF_UNICODETEXT))
            if (auto* p = (const wchar_t*)GlobalLock(h)) {
                utf8 = toUtf8(p);
                GlobalUnlock(h);
            }
        CloseClipboard();
    }
    // Nothing readable as text (e.g. clip held only HTML): fall back to paste.
    if (utf8.empty()) { S(d.hwnd, sc::PASTE); return; }
    std::string clean = mdStrip(utf8);
    // One undo action, so Ctrl+Z brings back what was there before the paste.
    S(d.hwnd, sc::BEGINUNDO);
    S(d.hwnd, sc::REPLACESEL, 1, (LPARAM)clean.c_str());
    S(d.hwnd, sc::ENDUNDO);
    S(d.hwnd, sc::SCROLLCARET);
    updateGutter(d);
    updateStatus();
    updateTitle();
    invalidateTabs();
}

static void applyStyles(Doc& d) {
    HWND h = d.hwnd;
    const Theme& t = g.theme;
    // Keep plain .txt documents as readable as the built-in Windows editor,
    // even when the surrounding UI uses a tinted custom theme.
    const COLORREF textFg = isPlainTxt(d)
                                ? (t.dark ? RGB(255, 255, 255) : RGB(0, 0, 0))
                                : t.editorFg;
    std::string font = toUtf8(g.fontName);
    S(h, sc::STYLESETFONT, sc::STYLE_DEFAULT, (LPARAM)font.c_str());
    // Scintilla scales style point sizes by the monitor DPI itself - passing a
    // DPI-scaled value here doubled the text size on scaled displays.
    S(h, sc::STYLESETSIZE, sc::STYLE_DEFAULT, g.fontSize);
    S(h, sc::STYLESETFORE, sc::STYLE_DEFAULT, textFg);
    S(h, sc::STYLESETBACK, sc::STYLE_DEFAULT, t.editorBg);
    S(h, sc::STYLECLEARALL);
    S(h, sc::STYLESETFORE, sc::STYLE_LINENUMBER, t.gutterFg);
    S(h, sc::STYLESETBACK, sc::STYLE_LINENUMBER, t.gutterBg);
    if (d.lang) {
        for (auto& sm : d.lang->styles) {
            S(h, sc::STYLESETFORE, sm.id, t.syn[(int)sm.cat]);
            if (sm.cat == Cat::Heading || sm.cat == Cat::Strong) S(h, sc::STYLESETBOLD, sm.id, 1);
            if (sm.cat == Cat::Emph) S(h, sc::STYLESETITALIC, sm.id, 1);
        }
    }
    S(h, sc::SETCARETFORE, textFg);
    S(h, sc::SETSELBACK, 1, t.selBg);
    S(h, sc::SETCARETLINEVISIBLE, 1);
    S(h, sc::SETCARETLINEBACK, t.caretLine);
    S(h, sc::SETWHITESPACEFORE, 1, t.gutterFg);
    S(h, 2080, 8, 17);  // INDIC_TEXTFORE
    S(h, 2082, 8, t.syn[(int)Cat::Function]);
    updateGutter(d, true);
    if (isMarkdown(d)) {
        mdDefineStyles(h, t);
        styleMarkdown(d);
    } else highlightFuncs(d);
}

// Syntax highlighting on a huge file costs a full lexer pass whenever the view
// jumps far (Ctrl+End on a 40 MB source file froze for about three seconds), so
// above this size the file is shown as plain text: same editing, same find, no
// stall.  Ordinary source files stay far below it.
static constexpr long long kMaxSyntaxBytes = 10LL * 1024 * 1024;

static void applyLexer(Doc& d) {
    HWND h = d.hwnd;
    bool tooBig = S(h, sc::GETLENGTH) > kMaxSyntaxBytes;
    // Markdown is drawn by our own live-formatting styler, not by a lexer.
    void* lx = (d.lang && g.createLexer && !isMarkdown(d) && !tooBig) ? g.createLexer(d.lang->lexer) : nullptr;
    S(h, sc::SETILEXER, 0, (LPARAM)lx);
    if (lx) {
        for (auto& k : d.lang->kw) S(h, sc::SETKEYWORDS, k.first, (LPARAM)k.second.c_str());
        for (auto& p : d.lang->props) S(h, sc::SETPROPERTY, (WPARAM)p.first.c_str(), (LPARAM)p.second.c_str());
    }
    applyStyles(d);
}

static void applyViewSettings(Doc& d) {
    HWND h = d.hwnd;
    S(h, sc::SETWRAPMODE, g.wordWrap ? 1 : 0);
    S(h, sc::SETVIEWWS, g.whitespace ? 1 : 0);
    S(h, sc::SETTABWIDTH, g.tabWidth);
    // Re-applied here so a DPI change (restyleAll runs again) re-scales it too.
    S(h, sc::SETMARGINLEFT, 0, D(4));
    updateGutter(d, true);
}

static LRESULT CALLBACK SciSubclass(HWND h, UINT m, WPARAM w, LPARAM l);
static WNDPROC g_sciOldProc = nullptr;

class DropT : public IDropTarget {
    LONG rc = 1;
    bool ok = false;
public:
    virtual ~DropT() = default;
    STDMETHODIMP QueryInterface(REFIID r, void** o) override {
        if (r == IID_IUnknown || r == IID_IDropTarget) { *o = this; AddRef(); return S_OK; }
        *o = nullptr; return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&rc); }
    STDMETHODIMP_(ULONG) Release() override { LONG n = InterlockedDecrement(&rc); if (!n) delete this; return n; }
    STDMETHODIMP DragEnter(IDataObject* d, DWORD, POINTL, DWORD* e) override {
        FORMATETC f = {CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
        ok = d->QueryGetData(&f) == S_OK;
        *e = ok ? DROPEFFECT_COPY : DROPEFFECT_NONE;
        return S_OK;
    }
    STDMETHODIMP DragOver(DWORD, POINTL, DWORD* e) override { *e = ok ? DROPEFFECT_COPY : DROPEFFECT_NONE; return S_OK; }
    STDMETHODIMP DragLeave() override { return S_OK; }
    STDMETHODIMP Drop(IDataObject* d, DWORD, POINTL, DWORD* e) override {
        *e = DROPEFFECT_NONE;
        FORMATETC f = {CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
        STGMEDIUM sm{};
        if (d->GetData(&f, &sm) == S_OK) {
            HDROP hd = (HDROP)sm.hGlobal;
            auto* v = new std::vector<std::wstring>;
            UINT n = DragQueryFileW(hd, 0xFFFFFFFF, nullptr, 0);
            for (UINT i = 0; i < n; ++i) { wchar_t p[MAX_PATH * 2]; DragQueryFileW(hd, i, p, MAX_PATH * 2); v->push_back(p); }
            ReleaseStgMedium(&sm);
            PostMessageW(g.main, WM_APP + 1, 0, (LPARAM)v);
            *e = DROPEFFECT_COPY;
        }
        return S_OK;
    }
};

// Sets the native window theme of an editor window so its scrollbars follow dark mode.
static void setWindowTheme(HWND h, const wchar_t* sub) {
    typedef HRESULT(WINAPI * Fn)(HWND, LPCWSTR, LPCWSTR);
    static Fn fn = nullptr;
    static bool ready = false;
    if (!ready) {
        ready = true;
        if (HMODULE ux = loadSystemDll(L"uxtheme.dll")) fn = (Fn)(void*)GetProcAddress(ux, "SetWindowTheme");
    }
    if (fn && h) fn(h, sub, nullptr);
}

static void applyScrollTheme(HWND h) {
    if (!h) return;
    const wchar_t* sub = g.dark ? L"DarkMode_Explorer" : nullptr;
    setWindowTheme(h, sub);
    // Scintilla hosts its scrollbars as child SCROLLBAR windows, so theme them too.
    for (HWND c = GetWindow(h, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        wchar_t cls[64] = {};
        GetClassNameW(c, cls, 63);
        if (_wcsicmp(cls, L"SCROLLBAR") == 0) setWindowTheme(c, sub);
    }
}

static HWND makeView(int id) {
    HWND h = CreateWindowExW(0, L"Scintilla", L"", WS_CHILD | WS_CLIPCHILDREN, 0, 0, 10, 10, g.main,
                             (HMENU)(INT_PTR)id, g.inst, nullptr);
    if (!h) return nullptr;
    S(h, sc::SETCODEPAGE, sc::CP_UTF8_);
    S(h, sc::SETMODEVENTMASK, 0);
    S(h, sc::SETMARGINTYPEN, 0, sc::MARGIN_NUMBER);
    for (int m = 1; m <= 4; ++m) S(h, sc::SETMARGINWIDTHN, m, 0);
    S(h, sc::SETMARGINLEFT, 0, D(4));
    // Track the width of visible text instead of reserving a fixed 2000 px;
    // the fixed default kept a horizontal scrollbar visible in narrow windows
    // even when every line fit on screen.
    S(h, sc::SETSCROLLWIDTH, 1);
    S(h, sc::SETSCROLLWIDTHTRACKING, 1);
    // Scintilla's default layout cache covers only the caret. Cache a page so
    // nearby visible lines can reuse their layout metrics during scrolling.
    S(h, 2272 /* SCI_SETLAYOUTCACHE */, 2 /* SC_CACHE_PAGE */);
    // Keep editor text and scrolling on Scintilla's CPU/GDI path. The DWM
    // compositor handles presentation of the tab-strip glide and other window
    // animations, so enabling an adapter preference never moves text painting
    // onto Direct2D (which made large-file scrolling wait on GPU presentation).
    constexpr int want = 0;
    S(h, sc::SETTECH, want);
    int tech = (int)S(h, sc::GETTECH);
    if (tech != want) {
        S(h, sc::SETTECH, 0);
        tech = (int)S(h, sc::GETTECH);
    }
    if (g.techMode < 0) {
        g.techMode = tech;
        logf(L"text technology: %s (CPU text and scroll)", tech == 1 ? L"Direct2D" : L"GDI");
    }
    // LCD-optimized GDI text uses ClearType's subpixel rendering, which keeps
    // small code glyphs crisp while preserving CPU-side painting and scrolling.
    S(h, sc::SETFONTQUALITY, 3 /* SC_EFF_QUALITY_LCD_OPTIMIZED */);
    // Turn on change notifications so the markdown fence cache can be dropped.
    S(h, sc::SETMODEVENTMASK, 3);
    S(h, sc::SETUSETABS, 1);
    S(h, sc::SETEOLMODE, sc::EOL_CRLF);
    return h;
}

static void createView(Doc& d) {
    d.hwnd = makeView(g.nextId++);
    if (!d.hwnd) return;
    RevokeDragDrop(d.hwnd);
    auto* t = new DropT;
    RegisterDragDrop(d.hwnd, t);
    t->Release();
    // Right-click gets our own themed menu (shown by SciSubclass).
    WNDPROC old = (WNDPROC)SetWindowLongPtrW(d.hwnd, GWLP_WNDPROC, (LONG_PTR)SciSubclass);
    if (!g_sciOldProc) g_sciOldProc = old;
    S(d.hwnd, 4011, 0, 0);  // SCI_USEPOPUP: never show Scintilla's own menu
    applyLexer(d);
    applyViewSettings(d);
    applyScrollTheme(d.hwnd);
}

static void restyleAll() {
    for (auto& d : g.docs) {
        applyStyles(*d);
        applyViewSettings(*d);
        applyScrollTheme(d->hwnd);
    }
}

// ----------------------------------------------------------------------------
//  Typing helpers: bracket/quote pairing (code files, VS Code style)
// ----------------------------------------------------------------------------
static int sciChar(HWND h, long long pos) {
    long long len = S(h, sc::GETLENGTH);
    if (pos < 0 || pos >= len) return 0;
    return (int)(unsigned char)S(h, sc::GETCHARAT, (WPARAM)pos);
}

static void autoPair(Doc& d, int ch) {
    if (!g.autoPair || !d.lang || isMarkdown(d)) return;
    HWND h = d.hwnd;
    if (S(h, sc::GETSELSTART) != S(h, sc::GETSELEND)) return;
    long long pos = S(h, sc::GETCURRENTPOS);
    int next = sciChar(h, pos);
    int prev = pos >= 2 ? sciChar(h, pos - 2) : 0;
    auto word = [](int c) { return (bool)std::isalnum(c) || c == '_' || c == '$'; };
    static const int open[] = {'(', '[', '{'};
    static const int close[] = {')', ']', '}'};
    for (int k = 0; k < 3; ++k) {
        if (ch == close[k]) {
            // Typing the closer in front of one that is already there steps over
            // it instead of producing "))".
            if (next == ch) {
                S(h, sc::DELETERANGE, (WPARAM)(pos - 1), 1);
                S(h, sc::SETSEL, pos, pos);
            }
            return;
        }
        if (ch != open[k]) continue;
        if (prev == '\\') return;
        if (next && (word(next) || next == close[k])) return;
        std::string q(1, (char)close[k]);
        S(h, sc::INSERTTEXT, (WPARAM)pos, (LPARAM)q.c_str());
        S(h, sc::SETSEL, pos, pos);
        return;
    }
    if (ch == '"' || ch == '\'') {
        if (next == ch) {
            S(h, sc::DELETERANGE, (WPARAM)(pos - 1), 1);
            S(h, sc::SETSEL, pos, pos);
            return;
        }
        if (next && (word(next) || next == ch)) return;
        if (prev && (word(prev) || prev == ch || prev == '\\')) return;
        std::string q(1, (char)ch);
        S(h, sc::INSERTTEXT, (WPARAM)pos, (LPARAM)q.c_str());
        S(h, sc::SETSEL, pos, pos);
    }
}

// ----------------------------------------------------------------------------
//  Language auto-detection for .txt / untitled documents
//
//  Only strong signals count and the text must already be shaped like code
//  (lines ending in ; { } or import/preprocessor lines).  Ordinary prose stays
//  Plain Text, which is the whole point of the checks below.
// ----------------------------------------------------------------------------
static const Lang* langByExt(const char* ext) {
    std::wstring w = toWide(ext);
    for (auto& l : langs())
        if ((std::wstring(L" ") + l.exts + L" ").find(L" " + w + L" ") != std::wstring::npos) return &l;
    return nullptr;
}

static const Lang* detectLang(const std::string& text) {
    std::string h = text.substr(0, std::min<size_t>(text.size(), 40000));
    for (auto& c : h) c = (char)std::tolower((unsigned char)c);
    size_t letters = 0;
    for (unsigned char c : h)
        if (std::isalnum(c)) ++letters;
    if (letters < 12) return nullptr;
    auto has = [&](const char* n) { return h.find(n) != std::string::npos; };

    // JSON is usually one enormous line, so it gets its own check.
    size_t pos = h.find_first_not_of(" \t\r\n");
    if (pos != std::string::npos && (h[pos] == '{' || h[pos] == '[') && h.find("\":") != std::string::npos &&
        !has(";\n"))
        return langByExt("json");

    int lines = 0, codeLines = 0;
    for (size_t start = 0; start < h.size();) {
        size_t end = h.find('\n', start);
        if (end == std::string::npos) end = h.size();
        std::string ln = h.substr(start, end - start);
        start = end + 1;
        while (!ln.empty() && (ln.back() == '\r' || ln.back() == ' ' || ln.back() == '\t')) ln.pop_back();
        if (ln.empty()) continue;
        ++lines;
        size_t b = ln.find_first_not_of(" \t");
        if (b == std::string::npos) continue;
        char last = ln.back();
        bool importish = ln.compare(b, 7, "#includ") == 0 || ln.compare(b, 7, "import ") == 0 ||
                         ln.compare(b, 6, "from ") == 0 || ln.compare(b, 7, "package") == 0 ||
                         ln.compare(b, 5, "using") == 0 || (b == 0 && ln.compare(0, 2, "#!") == 0);
        if (last == '{' || last == '}' || last == ';' || last == ')' || last == ',' || importish) ++codeLines;
    }
    if (lines < 2 || codeLines < 2 || codeLines * 5 < lines) return nullptr;

    struct Cand { const char* ext; int score; };
    std::vector<Cand> v;
    auto add = [&](const char* ext, int pts) {
        for (auto& x : v)
            if (!strcmp(x.ext, ext)) { x.score += pts; return; }
        v.push_back({ext, pts});
    };
    if (has("<?php")) add("php", 14);
    if (has("<!doctype html") || has("<html")) add("html", 14);
    if (has("<?xml")) add("xml", 14);
    if (has("@echo off") || has("@rem ")) add("bat", 14);
    if (has("#include")) {
        int extra = (has("std::") ? 4 : 0) + (has("template <") ? 3 : 0) + (has("using namespace") ? 3 : 0) +
                    (has("public:") ? 3 : 0) + (has("class ") ? 2 : 0);
        add(extra >= 3 ? "cpp" : "c", 8 + extra);
    }
    if (has("using system;")) add("cs", 14);
    if (has("import java.") || (has("public class ") && has("public static void main"))) add("java", 14);
    if (has("package main") && has("func ")) add("go", 14);
    if (has("fn main(") || (has("let mut ") && has("use std::")) || (has("impl ") && has("-> ")))
        add("rs", 14);
    if (pos != std::string::npos && h.compare(pos, 2, "#!") == 0) {
        if (has("bash") || has("env sh")) add("bash", 12);
        else if (has("python")) add("py", 12);
        else if (has("ruby")) add("rb", 12);
    }
    if (has("if __name__")) add("py", 12);
    if (has("def ") && has("):")) add("py", 7);
    if (has("print(")) add("py", 2);
    if (has("console.log")) add("js", 9);
    if (has("=>")) add("js", 5);
    if (has("document.") || has("window.")) add("js", 3);
    if (has("function ")) add("js", 3);
    if (has("interface ") && (has(": string") || has(": number") || has(": boolean"))) add("ts", 11);
    if (has(": void") || has("import type")) add("ts", 5);
    if (has("select ") && has(" from ")) add("sql", 14);
    if (has("create table") || has("insert into")) add("sql", 14);
    if (has("$env:") || has("write-host") || has("get-childitem")) add("ps1", 12);
    if (has("def ") && has("\nend") && (has("puts ") || has("require '"))) add("rb", 10);
    if (has("def ") && has("end") && has("::") && has("do |")) add("rb", 6);

    int best = 0;
    const char* bestExt = nullptr;
    for (auto& x : v)
        if (x.score > best) { best = x.score; bestExt = x.ext; }
    if (!bestExt || best < 8) return nullptr;
    return langByExt(bestExt);
}

static bool detectEligible(const Doc& d) {
    if (!g.detectLang || d.lang || !d.hwnd) return false;
    std::wstring e = lowerExt(d.path);
    return e.empty() || e == L"log" || e == L"text";
}

static void autoDetect(Doc& d) {
    if (!detectEligible(d)) return;
    long long len = S(d.hwnd, sc::GETLENGTH);
    if (len < 12 || len > kMaxSyntaxBytes) return;
    int n = (int)std::min<long long>(len, 40000);
    std::string buf((size_t)n + 1, '\0');
    S(d.hwnd, sc::GETTEXT, n + 1, (LPARAM)buf.data());
    buf.resize(strlen(buf.c_str()));
    const Lang* l = detectLang(buf);
    if (!l) return;
    d.lang = l;
    d.langAuto = true;
    applyLexer(d);
    updateStatus();
    invalidateTabs();
}

// ----------------------------------------------------------------------------
//  File I/O + encodings
//
//  Files are streamed in 4 MB chunks straight into the editor, so a very large
//  file needs roughly one copy of its text instead of several.  Saving streams
//  the same way into a temporary file that replaces the original only after all
//  of it has been written and flushed.
// ----------------------------------------------------------------------------
static bool readFull(HANDLE f, void* p, size_t n) {
    size_t off = 0;
    while (off < n) {
        DWORD got = 0;
        if (!ReadFile(f, (char*)p + off, (DWORD)std::min<size_t>(n - off, 1u << 20), &got, nullptr) || !got) return false;
        off += got;
    }
    return true;
}

static std::string utf16ToUtf8(const char* p, size_t bytes, bool le) {
    size_t n = bytes / 2;
    std::wstring w(n, 0);
    for (size_t i = 0; i < n; ++i) {
        unsigned char a = (unsigned char)p[2 * i], b = (unsigned char)p[2 * i + 1];
        w[i] = le ? (wchar_t)(a | (b << 8)) : (wchar_t)((a << 8) | b);
    }
    return toUtf8(w);
}

// Length of s up to its last complete UTF-8 sequence (at most 3 bytes held back).
static size_t utf8Complete(const std::string& s) {
    size_t n = s.size();
    if (!n) return 0;
    size_t i = n, cont = 0;
    while (i > 0 && cont < 4 && ((unsigned char)s[i - 1] & 0xC0) == 0x80) { --i; ++cont; }
    if (i == 0) return 0;
    unsigned char lead = (unsigned char)s[i - 1];
    int need = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
    return cont + 1 < (size_t)need ? i - 1 : n;
}

static bool validUtf8(const std::string& s);

// Streams a file into the (still empty) editor window h.
static bool loadFileInto(HWND h, const std::wstring& path, Enc& enc, std::wstring& err, long long& bytes) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) { err = lastErr(); return false; }
    LARGE_INTEGER sz{};
    GetFileSizeEx(f, &sz);
    if (sz.QuadPart > 1536LL * 1024 * 1024) {
        CloseHandle(f);
        err = L"The file is too large (limit 1.5 GB).";
        return false;
    }
    bytes = (long long)sz.QuadPart;
    const size_t kHead = 512 * 1024;
    size_t headN = (size_t)std::min<unsigned long long>((unsigned long long)sz.QuadPart, kHead);
    std::string head(headN, 0);
    if (headN && !readFull(f, head.data(), headN)) { err = lastErr(); CloseHandle(f); return false; }
    auto u = [&](size_t i) { return (unsigned char)head[i]; };
    unsigned long long skip = 0;
    if (headN >= 3 && u(0) == 0xEF && u(1) == 0xBB && u(2) == 0xBF) { enc = Enc::Utf8Bom; skip = 3; }
    else if (headN >= 2 && u(0) == 0xFF && u(1) == 0xFE) { enc = Enc::Utf16LE; skip = 2; }
    else if (headN >= 2 && u(0) == 0xFE && u(1) == 0xFF) { enc = Enc::Utf16BE; skip = 2; }
    else if (validUtf8(head.substr(0, utf8Complete(head)))) enc = Enc::Utf8;
    else enc = Enc::Ansi;

    // Line endings from the same sample; Scintilla then stores one canonical EOL
    // per line and writes it back on save.
    int eol = sc::EOL_CRLF;
    for (size_t i = (size_t)skip; i < head.size(); ++i) {
        if (head[i] == '\n') { eol = sc::EOL_LF; break; }
        if (head[i] == '\r') { eol = (i + 1 < head.size() && head[i + 1] == '\n') ? sc::EOL_CRLF : sc::EOL_CR; break; }
    }
    S(h, sc::SETEOLMODE, eol);
    LARGE_INTEGER from{};
    from.QuadPart = (LONGLONG)skip;
    if (!SetFilePointerEx(f, from, nullptr, FILE_BEGIN)) { err = lastErr(); CloseHandle(f); return false; }

    S(h, sc::SETUNDOCOLLECTION, 0);   // no undo history for a file being loaded
    std::vector<char> buf(4u << 20);
    std::string carry, out;
    unsigned long long remaining = (unsigned long long)sz.QuadPart - skip;
    bool ok = true;
    while (remaining > 0) {
        DWORD want = (DWORD)std::min<unsigned long long>(remaining, buf.size());
        DWORD got = 0;
        if (!ReadFile(f, buf.data(), want, &got, nullptr)) { err = lastErr(); ok = false; break; }
        if (!got) break;
        remaining -= got;
        out.clear();
        std::string piece(buf.data(), got);
        if (!carry.empty()) {
            piece.insert(0, carry);
            carry.clear();
        }
        if (enc == Enc::Utf8 || enc == Enc::Utf8Bom) {
            // Scintilla converts EOLs in inserted text to the document mode, so a
            // CRLF pair split across two chunks would come back as two line breaks
            // (a blank line gained on every 4 MB boundary, and a file that no
            // longer round-trips).  Hold a trailing CR for the next chunk.
            if (!piece.empty() && piece.back() == '\r') {
                carry = "\r";
                piece.pop_back();
            }
            out = std::move(piece);
        } else {
            // Never split a UTF-16 unit or a double-byte character at a chunk edge.
            size_t keep = piece.size();
            if (enc == Enc::Utf16LE || enc == Enc::Utf16BE) keep = piece.size() & ~(size_t)1;
            else if (piece.size() && IsDBCSLeadByteEx(CP_ACP, (BYTE)piece.back())) keep = piece.size() - 1;
            carry.assign(piece.begin() + (ptrdiff_t)keep, piece.end());
            if (keep) out = (enc == Enc::Ansi) ? toUtf8(toWide(piece.substr(0, keep), CP_ACP))
                                               : utf16ToUtf8(piece.data(), keep, enc == Enc::Utf16LE);
        }
        if (!out.empty()) S(h, sc::APPENDTEXT, (WPARAM)out.size(), (LPARAM)out.data());
    }
    if (ok && !carry.empty()) {
        std::string tail;
        if (enc == Enc::Utf8 || enc == Enc::Utf8Bom) tail = carry;
        else if (enc == Enc::Ansi) tail = toUtf8(toWide(carry, CP_ACP));
        else tail = utf16ToUtf8(carry.data(), carry.size() & ~(size_t)1, enc == Enc::Utf16LE);
        if (!tail.empty()) S(h, sc::APPENDTEXT, (WPARAM)tail.size(), (LPARAM)tail.data());
    }
    CloseHandle(f);
    S(h, sc::SETUNDOCOLLECTION, 1);
    return ok;
}

static bool validUtf8(const std::string& s) {
    size_t i = 0, n = s.size();
    while (i < n) {
        unsigned char c = (unsigned char)s[i];
        int len = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
        if (!len || i + len > n) return false;
        for (int k = 1; k < len; ++k)
            if (((unsigned char)s[i + k] >> 6) != 2) return false;
        i += len;
    }
    return true;
}

struct FileWriter {
    HANDLE f = INVALID_HANDLE_VALUE;
    std::wstring err;
    bool put(const char* p, size_t n) {
        size_t off = 0;
        while (off < n) {
            DWORD wrote = 0;
            if (!WriteFile(f, p + off, (DWORD)std::min<size_t>(n - off, 1u << 22), &wrote, nullptr)) {
                err = lastErr();
                return false;
            }
            off += wrote;
        }
        return true;
    }
};

// Encodes one UTF-8 chunk into the document encoding; *lossy is set when the
// ANSI code page cannot represent a character.
static bool writeChunk(FileWriter& w, Enc enc, const std::string& text, bool* lossy) {
    if (text.empty()) return true;
    switch (enc) {
    case Enc::Utf8:
    case Enc::Utf8Bom: return w.put(text.data(), text.size());
    case Enc::Utf16LE:
    case Enc::Utf16BE: {
        std::wstring wide = toWide(text);
        bool le = enc == Enc::Utf16LE;
        std::string out(wide.size() * 2, 0);
        for (size_t i = 0; i < wide.size(); ++i) {
            out[2 * i] = (char)(le ? (wide[i] & 0xFF) : (wide[i] >> 8));
            out[2 * i + 1] = (char)(le ? (wide[i] >> 8) : (wide[i] & 0xFF));
        }
        return w.put(out.data(), out.size());
    }
    case Enc::Ansi: {
        std::wstring wide = toWide(text);
        BOOL used = FALSE;
        int n = WideCharToMultiByte(CP_ACP, 0, wide.data(), (int)wide.size(), nullptr, 0, "?", &used);
        if (n <= 0) return true;
        std::string out((size_t)n, 0);
        WideCharToMultiByte(CP_ACP, 0, wide.data(), (int)wide.size(), out.data(), n, "?", &used);
        if (used && lossy) *lossy = true;
        return w.put(out.data(), out.size());
    }
    }
    return true;
}

// Writes the document to path through a temp file, keeping its encoding, its
// EOLs and - where a text editor usually loses data - its exact bytes.
static bool saveTo(Doc& d, const std::wstring& path, std::wstring& err) {
    HWND h = d.hwnd;
    long long len = S(h, sc::GETLENGTH);
    // A fresh, unpredictable name for every write.  CREATE_NEW neither replaces
    // nor follows an existing file, so a stale temp file - or a reparse point
    // planted at the old predictable name - can never be written through.
    static unsigned s_tmpSeq = 0;
    wchar_t suffix[48];
    _snwprintf(suffix, 47, L".~sntmp%lx-%lx-%x", GetCurrentProcessId(), GetTickCount(), ++s_tmpSeq);
    suffix[47] = 0;
    std::wstring tmp = path + suffix;
    for (int attempt = 0; attempt < 2; ++attempt) {
        FileWriter w;
        w.f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (w.f == INVALID_HANDLE_VALUE) { err = lastErr(); return false; }
        bool lossy = false, ok = true;
        if (d.enc == Enc::Utf8Bom) ok = w.put("\xEF\xBB\xBF", 3);
        else if (d.enc == Enc::Utf16LE) ok = w.put("\xFF\xFE", 2);
        else if (d.enc == Enc::Utf16BE) ok = w.put("\xFE\xFF", 2);
        std::string carry;
        for (long long pos = 0; ok && pos < len;) {
            size_t n = (size_t)std::min<long long>((long long)(4u << 20), len - pos);
            std::string chunk(n, 0);
            sc::SciTextRange tr{{
                (int32_t)pos, (int32_t)(pos + (long long)n)}, chunk.data()};
            S(h, sc::GETTEXTRANGE, 0, (LPARAM)&tr);
            pos += (long long)n;
            std::string text = carry + chunk;
            carry.clear();
            if (d.enc != Enc::Utf8 && d.enc != Enc::Utf8Bom) {
                size_t keep = utf8Complete(text);
                carry.assign(text.begin() + (ptrdiff_t)keep, text.end());
                text.resize(keep);
            }
            ok = writeChunk(w, d.enc, text, &lossy);
        }
        if (ok && !carry.empty()) ok = writeChunk(w, d.enc, carry, &lossy);
        if (ok) ok = FlushFileBuffers(w.f) != 0;
        if (!ok && w.err.empty()) w.err = lastErr();
        CloseHandle(w.f);
        if (lossy) {
            // Keep the text intact rather than writing '?': switch this document
            // to UTF-8 and write it again.
            DeleteFileW(tmp.c_str());
            d.enc = Enc::Utf8;
            msgBox(L"Some characters cannot be represented in ANSI.\nThis file will be saved as UTF-8 instead.",
                   L"Notepad", MB_OK | MB_ICONINFORMATION);
            continue;
        }
        if (!ok) { err = w.err.empty() ? L"The file could not be written." : w.err; DeleteFileW(tmp.c_str()); return false; }
        // Keep the original file's attributes (hidden, system, ...) on the result.
        DWORD attrs = GetFileAttributesW(path.c_str());
        if (attrs != INVALID_FILE_ATTRIBUTES)
            SetFileAttributesW(tmp.c_str(), attrs & ~(FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_DIRECTORY));
        if (!MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            DWORD e = GetLastError();
            err = lastErr(e) + L"\n\nYour text is safe in:\n" + tmp;
            return false;
        }
        return true;
    }
    err = L"The document could not be encoded.";
    DeleteFileW(tmp.c_str());
    return false;
}

// ----------------------------------------------------------------------------
//  Recent files, settings
// ----------------------------------------------------------------------------
static void rebuildRecentMenu() {
    while (GetMenuItemCount(g.recentMenu) > 0) DeleteMenu(g.recentMenu, 0, MF_BYPOSITION);
    if (g.recent.empty()) AppendMenuW(g.recentMenu, MF_STRING | MF_GRAYED, 0, L"(Empty)");
    for (size_t i = 0; i < g.recent.size(); ++i)
        AppendMenuW(g.recentMenu, MF_STRING, IDM_RECENT0 + i, (L"&" + std::to_wstring((i + 1) % 10) + L"  " + g.recent[i]).c_str());
    AppendMenuW(g.recentMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(g.recentMenu, MF_STRING | (g.recent.empty() ? MF_GRAYED : 0), IDM_CLEAR_RECENT,
                L"&Clear Recent Files");
}
static void addRecent(const std::wstring& p) {
    g.recent.erase(std::remove_if(g.recent.begin(), g.recent.end(), [&](auto& x) { return _wcsicmp(x.c_str(), p.c_str()) == 0; }), g.recent.end());
    g.recent.insert(g.recent.begin(), p);
    if (g.recent.size() > 10) g.recent.resize(10);
    rebuildRecentMenu();
}

static std::wstring getIni(const wchar_t* sec, const wchar_t* key, const wchar_t* def = L"") {
    wchar_t buf[2048];
    GetPrivateProfileStringW(sec, key, def, buf, 2048, g.settings.c_str());
    return buf;
}
static int getIniInt(const wchar_t* sec, const wchar_t* key, int def) {
    return (int)GetPrivateProfileIntW(sec, key, def, g.settings.c_str());
}
static void putIni(const wchar_t* sec, const wchar_t* key, const std::wstring& v) {
    WritePrivateProfileStringW(sec, key, v.c_str(), g.settings.c_str());
}
static void putIniInt(const wchar_t* sec, const wchar_t* key, int v) { putIni(sec, key, std::to_wstring(v)); }

static void loadSettings() {
    // A theme id written by an older build (for a palette that no longer exists)
    // falls back to System instead of landing on an unrelated theme.
    int savedTheme = getIniInt(L"ui", L"theme", 2);
    g.themeId = (savedTheme >= 0 && savedTheme < themeCount()) ? savedTheme : 2;
    g.lineNumbers = getIniInt(L"ui", L"lines", 1);
    g.wordWrap = getIniInt(L"ui", L"wrap", 0);
    g.whitespace = getIniInt(L"ui", L"whitespace", 0);
    g.tabWidth = std::clamp(getIniInt(L"ui", L"tabwidth", 4), 1, 16);
    g.fontSize = std::clamp(getIniInt(L"ui", L"fontsize", 11), 6, 72);
    g.autoPair = getIniInt(L"ui", L"autopair", 1) != 0;
    g.mdPreview = getIniInt(L"ui", L"mdpreview", 1) != 0;
    g.detectLang = getIniInt(L"ui", L"detect", 1) != 0;
    std::wstring f = getIni(L"ui", L"font", L"Consolas");
    if (!f.empty()) g.fontName = f;
    for (int i = 0; i < 10; ++i) {
        std::wstring r = getIni(L"recent", (L"r" + std::to_wstring(i)).c_str());
        if (!r.empty()) g.recent.push_back(r);
    }
}

static void saveSettings() {
    putIniInt(L"ui", L"theme", g.themeId);
    putIniInt(L"ui", L"lines", g.lineNumbers);
    putIniInt(L"ui", L"wrap", g.wordWrap);
    putIniInt(L"ui", L"whitespace", g.whitespace);
    putIniInt(L"ui", L"tabwidth", g.tabWidth);
    putIniInt(L"ui", L"fontsize", g.fontSize);
    putIniInt(L"ui", L"autopair", g.autoPair);
    putIniInt(L"ui", L"mdpreview", g.mdPreview);
    putIniInt(L"ui", L"detect", g.detectLang);
    putIni(L"ui", L"font", g.fontName);
    for (int i = 0; i < 10; ++i)
        putIni(L"recent", (L"r" + std::to_wstring(i)).c_str(), i < (int)g.recent.size() ? g.recent[i] : L"");
    WINDOWPLACEMENT wp{};
    wp.length = sizeof wp;
    if (GetWindowPlacement(g.main, &wp)) {
        putIniInt(L"win", L"l", wp.rcNormalPosition.left);
        putIniInt(L"win", L"t", wp.rcNormalPosition.top);
        putIniInt(L"win", L"r", wp.rcNormalPosition.right);
        putIniInt(L"win", L"b", wp.rcNormalPosition.bottom);
        // Remember the scale factor the pixels were written at (see restoreWindowRect).
        putIniInt(L"win", L"dpi", g.dpi);
        putIniInt(L"win", L"max", wp.showCmd == SW_SHOWMAXIMIZED);
    }
    // Only documents with a path come back after a restart, so the active tab
    // has to be stored as an index into that subset - not into all tabs, which
    // also contain unsaved untitled documents that will not be restored.
    int n = 0, activeSaved = 0;
    for (int i = 0; i < (int)g.docs.size(); ++i) {
        Doc& d = *g.docs[i];
        if (d.path.empty()) continue;
        if (i == g.active) activeSaved = n;
        putIni(L"session", (L"p" + std::to_wstring(n++)).c_str(), d.path);
    }
    for (int i = n; i < 64; ++i) putIni(L"session", (L"p" + std::to_wstring(i)).c_str(), L"");
    putIniInt(L"session", L"count", n);
    putIniInt(L"session", L"active", n ? activeSaved : 0);
}

// ----------------------------------------------------------------------------
//  Status / title / tabs
// ----------------------------------------------------------------------------
static void invalidateTabs() { if (g.tabs) InvalidateRect(g.tabs, nullptr, FALSE); }

// ----------------------------------------------------------------------------
//  Custom title bar
//
//  Windows 10 has no supported way to tint a window caption (DWMWA_CAPTION_COLOR
//  only exists from Windows 11), so the app paints its own title bar.  That also
//  makes the caption follow every theme.
// ----------------------------------------------------------------------------
static int titleH() { return D(32); }
static int s_titleHot = -1;
static HWND g_title = nullptr;

static RECT titleButtonRect(int i) {
    RECT rc{};
    GetClientRect(g_title ? g_title : g.main, &rc);
    int w = D(46);
    return RECT{rc.right - w * (3 - i), 0, rc.right - w * (2 - i), titleH()};
}
static int titleButtonAt(POINT p) {
    for (int i = 0; i < 3; ++i) {
        RECT b = titleButtonRect(i);
        if (PtInRect(&b, p)) return i;
    }
    return -1;
}
static void invalidateTitle() {
    if (g_title) { InvalidateRect(g_title, nullptr, FALSE); return; }
    if (!g.main) return;
    RECT rc;
    GetClientRect(g.main, &rc);
    RECT strip{0, 0, rc.right, titleH()};
    InvalidateRect(g.main, &strip, FALSE);
}

static void paintTitle(HWND h) {
    PAINTSTRUCT ps;
    HDC wdc = BeginPaint(h, &ps);
    RECT rc;
    GetClientRect(h, &rc);
    int tb = titleH();
    if (rc.right < 1 || tb < 1) { EndPaint(h, &ps); return; }
    // Drawn into its own buffer, then blitted: keeps the caption flicker-free.
    HDC dc = CreateCompatibleDC(wdc);
    HBITMAP bmp = CreateCompatibleBitmap(wdc, rc.right, tb);
    HGDIOBJ obmp = SelectObject(dc, bmp);
    HBRUSH bg = CreateSolidBrush(g.theme.titleBg);
    FillRect(dc, &rc, bg);
    DeleteObject(bg);
    if (g.iconSmall) DrawIconEx(dc, D(10), (tb - D(16)) / 2, g.iconSmall, D(16), D(16), 0, nullptr, DI_NORMAL);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, g.theme.uiFg);
    SelectObject(dc, g.uiFont);
    RECT tr{D(34), 0, rc.right - D(3 * 46 + 10), tb};
    DrawTextW(dc, g.windowTitle.c_str(), -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    for (int i = 0; i < 3; ++i) {
        RECT b = titleButtonRect(i);
        if (s_titleHot == i) {
            HBRUSH hb = CreateSolidBrush(i == 2 ? RGB(232, 17, 35) : g.theme.hot);
            FillRect(dc, &b, hb);
            DeleteObject(hb);
        }
        COLORREF gc = (s_titleHot == i && i == 2) ? RGB(255, 255, 255) : g.theme.uiFg;
        HPEN pen = CreatePen(PS_SOLID, 1, gc);
        HGDIOBJ op = SelectObject(dc, pen);
        HGDIOBJ ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
        int cx = (b.left + b.right) / 2, cy = (b.top + b.bottom) / 2, s = D(5);
        if (i == 0) {
            MoveToEx(dc, cx - s, cy, nullptr);
            LineTo(dc, cx + s + 1, cy);
        } else if (i == 1) {
            if (IsZoomed(g.main)) {
                Rectangle(dc, cx - s, cy - s + 2, cx + s - 1, cy + s + 1);
                Rectangle(dc, cx - s + 2, cy - s, cx + s + 1, cy + s - 1);
            } else {
                Rectangle(dc, cx - s, cy - s, cx + s + 1, cy + s + 1);
            }
        } else {
            MoveToEx(dc, cx - s, cy - s, nullptr);
            LineTo(dc, cx + s + 1, cy + s + 1);
            MoveToEx(dc, cx + s, cy - s, nullptr);
            LineTo(dc, cx - s - 1, cy + s + 1);
        }
        SelectObject(dc, ob);
        SelectObject(dc, op);
        DeleteObject(pen);
    }
    HBRUSH lb = CreateSolidBrush(g.theme.border);
    RECT line{0, tb - 1, rc.right, tb};
    FillRect(dc, &line, lb);
    DeleteObject(lb);
    BitBlt(wdc, 0, 0, rc.right, tb, dc, 0, 0, SRCCOPY);
    SelectObject(dc, obmp);
    DeleteObject(bmp);
    DeleteDC(dc);
    EndPaint(h, &ps);
}

// The caption is a child window like the menu bar and the tab strip, so the
// frame itself never paints.  Mouse input stays with the frame
// (WS_EX_TRANSPARENT), which keeps the caption drag and the caption buttons
// working exactly as before.
static LRESULT CALLBACK TitleProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_SETCURSOR: if (frameResizeCursor()) return TRUE; break;
    case WM_PAINT: paintTitle(h); return 0;
    case WM_NCHITTEST: return HTTRANSPARENT;
    }
    return DefWindowProcW(h, m, w, l);
}

static void updateTitle() {
    Doc* d = cur();
    std::wstring t = d ? (isModified(*d) ? L"*" : L"") + docName(*d) : L"";
    g.windowTitle = (t.empty() ? std::wstring(L"Notepad") : t + L" - Notepad");
    SetWindowTextW(g.main, g.windowTitle.c_str());
    invalidateTitle();
}

static void updateStatus() {
    Doc* d = cur();
    if (!d) return;
    HWND h = d->hwnd;
    long long pos = S(h, sc::GETCURRENTPOS);
    long long line = S(h, sc::LINEFROMPOSITION, pos) + 1;
    long long col = S(h, sc::GETCOLUMN, pos) + 1;
    long long lines = S(h, sc::GETLINECOUNT);
    long long len = S(h, sc::GETLENGTH);
    // The character count only changes when the byte length does, so the cached
    // value stays valid until then.  Re-walking a multi-megabyte buffer once a
    // second during a scroll was a periodic hitch.
    long long chars;
    if (len < 5000000) {
        if (d->charLen == len) chars = d->charVal;
        else {
            chars = S(h, sc::COUNTCHARACTERS, 0, len);
            d->charLen = len;
            d->charVal = chars;
        }
    } else chars = len;
    bool ovr = S(h, sc::GETOVERTYPE) != 0;
    int m = (int)S(h, sc::GETEOLMODE);
    std::wstring eol = m == sc::EOL_CRLF ? L"CRLF" : m == sc::EOL_LF ? L"LF" : L"CR";
    const wchar_t* encs[] = {L"UTF-8", L"UTF-8 BOM", L"UTF-16 LE", L"UTF-16 BE", L"ANSI"};
    std::wstring type = d->lang ? d->lang->name : L"Plain Text";
    g.statusL = L"Ln " + std::to_wstring(line) + L", Col " + std::to_wstring(col) + L"     Lines " +
                std::to_wstring(lines) + L"     Chars " + std::to_wstring(chars);
    g.statusR = std::wstring(encs[(int)d->enc]) + L"     " + eol + L"     " + type + (ovr ? L"     OVR" : L"     INS");
    InvalidateRect(g.status, nullptr, FALSE);
}

// ----------------------------------------------------------------------------
//  Frame band, resize border and layout
//
//  WM_NCCALCSIZE gives the whole window to the client so the custom title bar
//  can reach the top edge.  That also means there is no non-client frame left
//  for Windows to hit-test, and the panes (tab strip, editor, status bar) were
//  laid out flush with the window edge, so the frame never received the point
//  that turns the pointer into a resize arrow.  Only the top edge worked,
//  because the caption is a transparent child and passes the hit test down.
//
//  A standard window keeps a few pixels of frame outside the client for exactly
//  this reason.  So a thin band of the window itself is left free around the
//  panes, and the panes hand hit tests near the edge back to the frame
//  (HTTRANSPARENT), which turns them into HTLEFT/HTBOTTOMRIGHT/... and starts
//  the normal modal resize loop. Maximized windows keep a small DPI-scaled
//  client area itself follows the monitor work area, and the system metrics
//  preserve the resize target without adding a visible custom border.
static bool s_sizing = false;   // inside a modal move/size loop
static bool s_resizeComposited = false;
static void setResizeComposition(bool enabled) {
    if (!g.main || s_resizeComposited == enabled) return;
    LONG_PTR ex = GetWindowLongPtrW(g.main, GWL_EXSTYLE);
    LONG_PTR next = enabled ? (ex | WS_EX_COMPOSITED) : (ex & ~((LONG_PTR)WS_EX_COMPOSITED));
    if (next != ex) {
        SetWindowLongPtrW(g.main, GWL_EXSTYLE, next);
        SetWindowPos(g.main, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
    s_resizeComposited = enabled;
}
static int frameBand() {
    // Native DWM owns the outside edge. The child UI fills the client area;
    // resize hit testing still uses the system's normal frame metrics.
    return 0;
}
static int resizeGrab() {
    if (!g.main || IsZoomed(g.main)) return 0;
    // A standard window reserves SM_CXSIZEFRAME + SM_CXPADDEDBORDER (~8 px at
    // 100%, more with scaling) as the draggable edge; match it so the border
    // feels like every other window instead of a 2 px target.
    int band = 0;
    static auto metrics = (int(WINAPI*)(int, UINT))(void*)GetProcAddress(
        GetModuleHandleW(L"user32.dll"), "GetSystemMetricsForDpi");
    if (metrics) band = metrics(SM_CXSIZEFRAME, g.dpi) + metrics(SM_CXPADDEDBORDER, g.dpi);
    if (band <= 0) band = D(8);
    return std::max(band, frameBand());
}
// WM_NCHITTEST coordinates are screen coordinates.
static bool inResizeBand(LPARAM l) {
    if (!g.main || IsZoomed(g.main)) return false;
    RECT wr{};
    if (!GetWindowRect(g.main, &wr)) return false;
    int x = GET_X_LPARAM(l), y = GET_Y_LPARAM(l), b = resizeGrab();
    if (x < wr.left || x >= wr.right || y < wr.top || y >= wr.bottom) return false;
    return x < wr.left + b || x >= wr.right - b || y < wr.top + b || y >= wr.bottom - b;
}

// The sizing arrow is drawn by the window that answers WM_SETCURSOR - that is
// whichever pane sits under the pointer, not the frame.  DefWindowProc only
// picks an arrow for a window whose own hit test returned an edge code, and the
// panes return HTTRANSPARENT so the frame can start the resize; the pointer
// therefore kept the I-beam over the editor.  Every pane asks this instead and
// shows the arrow for the grab area it covers.
static bool frameResizeCursor() {
    if (!g.main || IsZoomed(g.main)) return false;
    POINT p{};
    RECT wr{};
    if (!GetCursorPos(&p) || !GetWindowRect(g.main, &wr)) return false;
    int b = resizeGrab();
    bool lf = p.x < wr.left + b, rt = p.x >= wr.right - b;
    bool tp = p.y < wr.top + b, bt = p.y >= wr.bottom - b;
    LPCWSTR id = nullptr;
    if ((tp && lf) || (bt && rt)) id = IDC_SIZENWSE;
    else if ((tp && rt) || (bt && lf)) id = IDC_SIZENESW;
    else if (lf || rt) id = IDC_SIZEWE;
    else if (tp || bt) id = IDC_SIZENS;
    if (!id) return false;
    SetCursor(LoadCursorW(nullptr, id));
    return true;
}

static void layout() {
    if (!g.main || !g_menubar || !g.tabs || !g.status) return;
    RECT rc;
    GetClientRect(g.main, &rc);
    int b = frameBand();
    int w = std::max(1, (int)rc.right - 2 * b), h = std::max(1, (int)rc.bottom - 2 * b);
    int th = D(40), sh = D(24), mh = D(26), tb = titleH();
    // The fixed bars must never run past the bottom at a small size.
    sh = std::min(sh, std::max(0, h - tb - mh - th));
    int eh = std::max(1, h - tb - mh - th - sh);
    // Scrolling the strip on every mouse move made the tabs jump around while
    // the window was being dragged; settle them once the drag ends instead.
    if (!s_sizing) ensureVisible(g.tabs);   // keep the active tab on screen when the window shrinks
    // Move every pane in one operation.  Moving them one at a time with
    // MoveWindow(..., TRUE) repainted each pane immediately, and that half
    // finished layout is what flashed while the frame was dragged.
    HDWP dp = BeginDeferWindowPos(6);
    auto place = [&](HWND c, int x, int y, int cw, int ch) {
        if (!c) return;
        // Mid-drag the panes are only repositioned; the single invalidation at
        // the end paints each of them once at its final size, so no half moved
        // pane ever reaches the screen.
        // Preserve overlapping client pixels while Windows resizes the panes;
        // discarding them on every WM_SIZE caused visible blank flashes.
        UINT f = SWP_NOZORDER | SWP_NOACTIVATE;
        if (s_sizing) f |= SWP_NOREDRAW;
        if (dp) dp = DeferWindowPos(dp, c, nullptr, x, y, std::max(1, cw), std::max(1, ch), f);
        else SetWindowPos(c, nullptr, x, y, std::max(1, cw), std::max(1, ch), f);
    };
    place(g_title, b, b, w, tb);
    place(g_menubar, b, b + tb, w, mh);
    place(g.tabs, b, b + tb + mh, w, th);
    place(g.status, b, b + h - sh, w, sh);
    if (Doc* d = cur()) place(d->hwnd, b, b + tb + mh + th, w, eh);
    if (dp) EndDeferWindowPos(dp);
    // The panes were moved without asking for an immediate repaint each time;
    // one invalidation now covers them all in a single paint pass.
    RedrawWindow(g.main, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
}

static void activate(int i) {
    if (i < 0 || i >= (int)g.docs.size()) return;
    const int oldIndex = g.active;
    if (Doc* old = cur()) if (g.active != i) ShowWindow(old->hwnd, SW_HIDE);
    g.active = i;
    Doc* d = cur();
    layout();
    ShowWindow(d->hwnd, SW_SHOW);
    SetFocus(d->hwnd);
    if (isMarkdown(*d)) styleMarkdown(*d);
    updateStatus();
    updateTitle();
    ensureVisible(g.tabs);   // only on a tab change; wheel scrolling must persist
    startTabSwitchMotion(oldIndex, i);
}

// ----------------------------------------------------------------------------
//  Document lifecycle
// ----------------------------------------------------------------------------
static Doc* newDoc() {
    auto d = std::make_unique<Doc>();
    ++g.untitledCount;
    d->untitled = g.untitledCount == 1 ? L"Untitled" : L"Untitled " + std::to_wstring(g.untitledCount);
    createView(*d);
    if (!d->hwnd) { errBox(L"Could not create the editor window (is Scintilla.dll valid?)."); return nullptr; }
    g.docs.push_back(std::move(d));
    activate((int)g.docs.size() - 1);
    return cur();
}

static bool openFile(const std::wstring& pathIn) {
    std::wstring path = pathIn;
    for (int i = 0; i < (int)g.docs.size(); ++i)
        if (!g.docs[i]->path.empty() && _wcsicmp(g.docs[i]->path.c_str(), path.c_str()) == 0) { activate(i); return true; }
    // reuse a pristine empty untitled tab
    if (g.docs.size() == 1) {
        Doc& d0 = *g.docs[0];
        if (d0.path.empty() && !isModified(d0) && S(d0.hwnd, sc::GETLENGTH) == 0) {
            DestroyWindow(d0.hwnd);
            g.docs.clear();
            g.active = -1;
        }
    }
    auto d = std::make_unique<Doc>();
    d->path = path;
    d->lang = findLang(path);
    createView(*d);
    if (!d->hwnd) { errBox(L"Could not create the editor window."); return false; }
    ULONGLONG t0 = GetTickCount64();
    long long bytes = 0;
    std::wstring err;
    crumb(L"opening %s", path.c_str());
    if (!loadFileInto(d->hwnd, path, d->enc, err, bytes)) {
        DestroyWindow(d->hwnd);
        crumb(L"open failed: %s", path.c_str());
        logf(L"open failed: %s (%s)", path.c_str(), err.c_str());
        errBox(L"Cannot open:\n" + path + L"\n\n" + err);
        return false;
    }
    S(d->hwnd, sc::EMPTYUNDOBUFFER);
    S(d->hwnd, sc::SETSAVEPOINT);
    S(d->hwnd, sc::GOTOPOS, 0);
    if (d->lang && bytes > kMaxSyntaxBytes) {
        logf(L"highlighting off for %s: %lld bytes is above the %lld byte limit", path.c_str(), bytes, kMaxSyntaxBytes);
        d->lang = nullptr;
        applyLexer(*d);
    }
    // Restyle now that there is text in the buffer.
    applyStyles(*d);
    updateGutter(*d, true);
    if (!d->lang) autoDetect(*d);
    g.docs.push_back(std::move(d));
    activate((int)g.docs.size() - 1);
    addRecent(path);
    logf(L"opened %s: %lld bytes, %lld lines, %llu ms", path.c_str(), bytes,
         (long long)S(cur()->hwnd, sc::GETLINECOUNT), GetTickCount64() - t0);
    return true;
}

static bool closeDoc(int i) {
    if (i < 0 || i >= (int)g.docs.size()) return true;
    if (isModified(*g.docs[i])) {
        activate(i);
        int r = askSave(docName(*g.docs[i]));
        if (r == IDCANCEL) return false;
        if (r == IDYES && !saveDoc(i, false)) return false;
    }
    bool wasActive = (i == g.active);
    DestroyWindow(g.docs[i]->hwnd);
    g.docs.erase(g.docs.begin() + i);
    if (g.docs.empty()) {
        // Closing the last tab closes the window (the only file left is gone).
        g.active = -1;
        PostMessageW(g.main, WM_CLOSE, 0, 0);
        return true;
    }
    if (wasActive) {
        g.active = -1;
        activate(std::min(i, (int)g.docs.size() - 1));
    } else {
        // Closing a background tab must not move the user off the document they
        // are editing; only the index bookkeeping (and the strip) changes.
        if (i < g.active) --g.active;
        invalidateTabs();
        updateStatus();
    }
    return true;
}

static bool pickSavePath(Doc& d, std::wstring& out) {
    wchar_t buf[2048] = {};
    std::wstring initial = d.path.empty() ? L"Document.txt" : d.path;
    wcsncpy(buf, initial.c_str(), 2047);
    OPENFILENAMEW o{};
    o.lStructSize = sizeof o;
    o.hwndOwner = g.main;
    o.lpstrFile = buf;
    o.nMaxFile = 2048;
    o.lpstrFilter = L"Text Documents (*.txt)\0*.txt\0Markdown (*.md)\0*.md\0All Files (*.*)\0*.*\0\0";
    o.lpstrDefExt = L"txt";
    o.Flags = OFN_EXPLORER | OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    if (!GetSaveFileNameW(&o)) return false;
    out = buf;
    return true;
}

static bool saveDoc(int idx, bool saveAs) {
    if (idx < 0 || idx >= (int)g.docs.size()) return false;
    Doc& d = *g.docs[idx];
    std::wstring path = d.path;
    if (!saveAs && !path.empty()) {
        DWORD a = GetFileAttributesW(path.c_str());
        if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_READONLY)) {
            if (msgBox(L"This file is read-only.\nSave a copy under a different name?", L"Notepad",
                            MB_YESNO | MB_ICONWARNING) != IDYES) return false;
            saveAs = true;
        }
    }
    if (saveAs || path.empty()) {
        if (!pickSavePath(d, path)) return false;
    }
    const bool wasPlainTxt = isPlainTxt(d);
    ULONGLONG t0 = GetTickCount64();
    std::wstring err;
    crumb(L"saving %s", path.c_str());
    if (!saveTo(d, path, err)) {
        crumb(L"save failed: %s", path.c_str());
        logf(L"save failed: %s (%s)", path.c_str(), err.c_str());
        errBox(L"Cannot save:\n" + path + L"\n\n" + err);
        return false;
    }
    logf(L"saved %s: %lld bytes, %llu ms", path.c_str(), (long long)S(d.hwnd, sc::GETLENGTH), GetTickCount64() - t0);
    d.path = path;
    S(d.hwnd, sc::SETSAVEPOINT);
    const Lang* nl = findLang(path);
    if (S(d.hwnd, sc::GETLENGTH) > kMaxSyntaxBytes) nl = nullptr;
    if (nl != d.lang) {
        d.lang = nl;
        d.langAuto = false;
        d.mdLines.clear();
        d.mdChecks.clear();
        d.mdValid = d.mdDirty = 0;
        applyLexer(d);
    } else if (wasPlainTxt != isPlainTxt(d)) {
        // A Save As can switch between themed text and fixed-color .txt text
        // without changing the language lexer.
        applyStyles(d);
    }
    if (!d.lang) autoDetect(d);
    addRecent(path);
    updateTitle();
    updateStatus();
    invalidateTabs();
    return true;
}

static void chooseFont() {
    LOGFONTW lf{};
    wcsncpy(lf.lfFaceName, g.fontName.c_str(), LF_FACESIZE - 1);
    HDC dc = GetDC(nullptr);
    lf.lfHeight = -MulDiv(g.fontSize, GetDeviceCaps(dc, LOGPIXELSY), 72);
    ReleaseDC(nullptr, dc);
    CHOOSEFONTW cf{};
    cf.lStructSize = sizeof cf;
    cf.hwndOwner = g.main;
    cf.lpLogFont = &lf;
    cf.Flags = CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT;
    if (!ChooseFontW(&cf)) return;
    g.fontName = lf.lfFaceName;
    g.fontSize = std::clamp((int)cf.iPointSize / 10, 6, 72);
    restyleAll();
    putIni(L"ui", L"font", g.fontName);
    putIniInt(L"ui", L"fontsize", g.fontSize);
}

// ----------------------------------------------------------------------------
//  Edit commands
// ----------------------------------------------------------------------------
static bool hasSelection(Doc& d) {
    return S(d.hwnd, sc::GETSELSTART) != S(d.hwnd, sc::GETSELEND);
}

static void editCmd(int id) {
    Doc* d = cur();
    if (!d) return;
    HWND h = d->hwnd;
    switch (id) {
    case IDM_UNDO: (void)S(h, sc::UNDO); break;
    case IDM_REDO: (void)S(h, sc::REDO); break;
    case IDM_CUT: (void)S(h, sc::CUT); break;
    case IDM_COPY: (void)S(h, sc::COPY); break;
    case IDM_PASTE: (void)S(h, sc::PASTE); break;
    case IDM_DELETE: (void)S(h, sc::CLEAR); break;
    case IDM_SELALL: (void)S(h, sc::SELECTALL); break;
    }
    SetFocus(h);
}

static void setFontSize(int px) {
    int v = std::clamp(px, 6, 72);
    if (v == g.fontSize) return;
    g.fontSize = v;
    restyleAll();
    putIniInt(L"ui", L"fontsize", g.fontSize);  // remembered even after a crash
}

static void zoom(int dir) {
    if (!cur()) return;
    setFontSize(dir > 0 ? g.fontSize + 1 : dir < 0 ? g.fontSize - 1 : 11);
}

// ----------------------------------------------------------------------------
//  Find / Replace
// ----------------------------------------------------------------------------
enum { ID_FIND_EDIT = 201, ID_REPL_EDIT = 202, ID_CASE = 203, ID_FINDPREV = 211, ID_REPLACE = 212, ID_REPLALL = 213 };
static HWND g_findEdit, g_replEdit;
static bool g_matchCase = false;

static std::wstring editText(HWND e) {
    int n = GetWindowTextLengthW(e);
    std::wstring s(n + 1, 0);
    GetWindowTextW(e, s.data(), n + 1);
    s.resize(n);
    return s;
}

static void findNext(bool forward) {
    Doc* d = cur();
    if (!d || !g_findEdit) return;
    std::wstring ws = editText(g_findEdit);
    if (ws.empty()) { showFind(false); return; }
    HWND h = d->hwnd;
    std::string s = toUtf8(ws);
    S(h, sc::SETSEARCHFLAGS, g_matchCase ? sc::FIND_MATCHCASE : 0);
    long long ss = S(h, sc::GETSELSTART), se = S(h, sc::GETSELEND), len = S(h, sc::GETLENGTH);
    auto run = [&](long long a, long long b) {
        S(h, sc::SETTARGETSTART, a);
        S(h, sc::SETTARGETEND, b);
        return (long long)S(h, sc::SEARCHINTARGET, s.size(), (LPARAM)s.c_str());
    };
    long long pos = forward ? run(se, len) : run(ss, 0);
    if (pos < 0) pos = forward ? run(0, len) : run(len, 0);
    if (pos >= 0) {
        long long e = S(h, sc::GETTARGETEND);
        S(h, sc::SETSEL, pos, e);
        S(h, sc::SCROLLCARET);
    } else MessageBeep(MB_ICONINFORMATION);
}

static void doReplace(bool all) {
    Doc* d = cur();
    if (!d || !g_findEdit) return;
    std::wstring wf = editText(g_findEdit), wr = editText(g_replEdit);
    if (wf.empty()) return;
    int count = 0;
    {
        HWND h = d->hwnd;
        std::string f = toUtf8(wf), r = toUtf8(wr);
        S(h, sc::SETSEARCHFLAGS, g_matchCase ? sc::FIND_MATCHCASE : 0);
        if (!all) {
            long long ss = S(h, sc::GETSELSTART), se = S(h, sc::GETSELEND);
            S(h, sc::SETTARGETSTART, ss);
            S(h, sc::SETTARGETEND, se);
            if (S(h, sc::SEARCHINTARGET, f.size(), (LPARAM)f.c_str()) == ss && S(h, sc::GETTARGETEND) == se)
                S(h, sc::REPLACESEL, 0, (LPARAM)r.c_str());
            findNext(true);
            return;
        }
        S(h, sc::BEGINUNDO);
        long long pos = 0;
        for (;;) {
            long long len = S(h, sc::GETLENGTH);
            S(h, sc::SETTARGETSTART, pos);
            S(h, sc::SETTARGETEND, len);
            long long f0 = S(h, sc::SEARCHINTARGET, f.size(), (LPARAM)f.c_str());
            if (f0 < 0) break;
            S(h, sc::REPLACETARGET, r.size(), (LPARAM)r.c_str());
            pos = f0 + (long long)r.size();
            ++count;
        }
        S(h, sc::ENDUNDO);
    }
    msgBox((std::to_wstring(count) + L" replacement(s) made.").c_str(), L"Replace All", MB_OK | MB_ICONINFORMATION);
}

static void drawOwnerButton(const DRAWITEMSTRUCT* di) {
    const Theme& t = g.theme;
    HDC dc = di->hDC;
    RECT rc = di->rcItem;
    wchar_t text[128];
    GetWindowTextW(di->hwndItem, text, 128);
    SelectObject(dc, g.uiFont);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, t.uiFg);
    if (di->CtlID == ID_CASE) {
        FillRect(dc, &rc, g.brUi);
        int s = D(14);
        RECT box{rc.left + 1, (rc.top + rc.bottom - s) / 2, rc.left + 1 + s, (rc.top + rc.bottom - s) / 2 + s};
        HBRUSH b = CreateSolidBrush(t.border);
        FillRect(dc, &box, g.brEdit);
        FrameRect(dc, &box, b);
        DeleteObject(b);
        if (g_matchCase) {
            HPEN p = CreatePen(PS_SOLID, std::max(2, D(2)), t.accent);
            HGDIOBJ o = SelectObject(dc, p);
            MoveToEx(dc, box.left + D(3), box.top + s / 2, nullptr);
            LineTo(dc, box.left + s / 2 - 1, box.bottom - D(4));
            LineTo(dc, box.right - D(3), box.top + D(3));
            SelectObject(dc, o);
            DeleteObject(p);
        }
        RECT tr{box.right + D(6), rc.top, rc.right, rc.bottom};
        DrawTextW(dc, text, -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
        if (di->itemState & ODS_FOCUS) { RECT fr = rc; DrawFocusRect(dc, &fr); }
        return;
    }
    bool pressed = di->itemState & ODS_SELECTED;
    HBRUSH bg = CreateSolidBrush(pressed ? t.border : t.hot);
    FillRect(dc, &rc, bg);
    DeleteObject(bg);
    HBRUSH fb = CreateSolidBrush((di->itemState & ODS_FOCUS) ? t.accent : t.border);
    FrameRect(dc, &rc, fb);
    DeleteObject(fb);
    DrawTextW(dc, text, -1, &rc, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
}

static WNDPROC s_findEditOldProc = nullptr;
static LRESULT CALLBACK FindEditProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    // The multiline edit formatting rectangle is the supported way to add
    // vertical text padding. Keep the Find/Replace inputs single-line in use.
    if ((m == WM_KEYDOWN && w == VK_RETURN) || (m == WM_CHAR && (w == L'\r' || w == L'\n'))) return 0;
    if (m == WM_PASTE && OpenClipboard(h)) {
        bool handled = false;
        if (HANDLE data = GetClipboardData(CF_UNICODETEXT)) {
            if (const wchar_t* p = (const wchar_t*)GlobalLock(data)) {
                std::wstring oneLine(p);
                GlobalUnlock(data);
                oneLine.erase(std::remove_if(oneLine.begin(), oneLine.end(), [](wchar_t c) {
                                  return c == L'\r' || c == L'\n';
                              }),
                              oneLine.end());
                CloseClipboard();
                SendMessageW(h, EM_REPLACESEL, TRUE, (LPARAM)oneLine.c_str());
                handled = true;
            } else CloseClipboard();
        } else CloseClipboard();
        if (handled) return 0;
    }
    return CallWindowProcW(s_findEditOldProc, h, m, w, l);
}

static LRESULT CALLBACK FindProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_CREATE: {
        auto mk = [&](const wchar_t* cls, const wchar_t* txt, DWORD st, int x, int y, int ww, int hh, int id, DWORD ex = 0) {
            HWND c = CreateWindowExW(ex, cls, txt, WS_CHILD | WS_VISIBLE | st, D(x), D(y), D(ww), D(hh), h,
                                     (HMENU)(INT_PTR)id, g.inst, nullptr);
            SendMessageW(c, WM_SETFONT, (WPARAM)g.uiFont, TRUE);
            if (_wcsicmp(cls, L"EDIT") == 0) {
                WNDPROC old = (WNDPROC)SetWindowLongPtrW(c, GWLP_WNDPROC, (LONG_PTR)FindEditProc);
                if (!s_findEditOldProc) s_findEditOldProc = old;
                RECT format{};
                GetClientRect(c, &format);
                format.left += D(5);
                format.right -= D(5);
                format.top += D(4);
                format.bottom -= D(1);
                SendMessageW(c, EM_SETRECTNP, 0, (LPARAM)&format);
            }
            return c;
        };
        mk(L"STATIC", L"Find what:", 0, 12, 16, 90, 20, -1);
        // No WS_EX_CLIENTEDGE: that draws the classic white/grey 3D edge, which
        // is wrong on every dark theme.  The dialog paints a 1 px themed outline
        // around each box instead (see WM_PAINT).
        // ES_MULTILINE lets EM_SETRECTNP add a small top text inset while the
        // subclass keeps behavior single-line. Keep the original field size.
        g_findEdit = mk(L"EDIT", L"", WS_TABSTOP | ES_MULTILINE | ES_AUTOHSCROLL | ES_WANTRETURN, 106, 12, 220, 24, ID_FIND_EDIT);
        mk(L"STATIC", L"Replace with:", 0, 12, 50, 90, 20, -1);
        g_replEdit = mk(L"EDIT", L"", WS_TABSTOP | ES_MULTILINE | ES_AUTOHSCROLL | ES_WANTRETURN, 106, 46, 220, 24, ID_REPL_EDIT);
        mk(L"BUTTON", L"Match case", WS_TABSTOP | BS_OWNERDRAW, 12, 84, 120, 22, ID_CASE);
        mk(L"BUTTON", L"Find Next", WS_TABSTOP | BS_OWNERDRAW, 338, 11, 96, 26, IDOK);
        mk(L"BUTTON", L"Find Previous", WS_TABSTOP | BS_OWNERDRAW, 338, 43, 96, 26, ID_FINDPREV);
        mk(L"BUTTON", L"Replace", WS_TABSTOP | BS_OWNERDRAW, 338, 75, 96, 26, ID_REPLACE);
        mk(L"BUTTON", L"Replace All", WS_TABSTOP | BS_OWNERDRAW, 338, 107, 96, 26, ID_REPLALL);
        mk(L"BUTTON", L"Close", WS_TABSTOP | BS_OWNERDRAW, 338, 139, 96, 26, IDCANCEL);
        return 0;
    }
    case WM_COMMAND:
        switch (LOWORD(w)) {
        case IDOK: findNext(true); return 0;
        case ID_FINDPREV: findNext(false); return 0;
        case ID_REPLACE: doReplace(false); return 0;
        case ID_REPLALL: doReplace(true); return 0;
        case ID_CASE: g_matchCase = !g_matchCase; InvalidateRect((HWND)l, nullptr, FALSE); return 0;
        case IDCANCEL: ShowWindow(h, SW_HIDE); if (Doc* d = cur()) SetFocus(d->hwnd); return 0;
        }
        // The outline takes the accent colour while a box has focus.
        if (HIWORD(w) == EN_SETFOCUS || HIWORD(w) == EN_KILLFOCUS) InvalidateRect(h, nullptr, FALSE);
        break;
    case WM_DRAWITEM: drawOwnerButton((DRAWITEMSTRUCT*)l); return TRUE;
    case WM_CTLCOLORSTATIC:
        SetTextColor((HDC)w, g.theme.uiFg);
        SetBkColor((HDC)w, g.theme.uiBg);
        return (LRESULT)g.brUi;
    case WM_CTLCOLOREDIT:
        SetTextColor((HDC)w, g.theme.editorFg);
        SetBkColor((HDC)w, g.theme.editorBg);
        return (LRESULT)g.brEdit;
    case WM_ERASEBKGND: { RECT rc; GetClientRect(h, &rc); FillRect((HDC)w, &rc, g.brUi); return 1; }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc;
        GetClientRect(h, &rc);
        FillRect(dc, &rc, g.brUi);
        // One thin outline hugging each input box, in the theme colour: the flat
        // equivalent of a control border, instead of the 3D client edge.
        HWND fields[2] = {g_findEdit, g_replEdit};
        for (HWND f : fields) {
            if (!f) continue;
            RECT r{};
            GetWindowRect(f, &r);
            MapWindowPoints(nullptr, h, (POINT*)&r, 2);
            InflateRect(&r, 1, 1);
            HBRUSH b = CreateSolidBrush(GetFocus() == f ? g.theme.accent : g.theme.border);
            FrameRect(dc, &r, b);
            DeleteObject(b);
        }
        EndPaint(h, &ps);
        return 0;
    }
    case WM_CLOSE: ShowWindow(h, SW_HIDE); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static void themeFindDlg() {
    if (!g.findDlg) return;
    darkTitle(g.findDlg);
    InvalidateRect(g.findDlg, nullptr, TRUE);
    for (HWND c = GetWindow(g.findDlg, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) InvalidateRect(c, nullptr, TRUE);
}

static void showFind(bool replace) {
    (void)replace;
    if (!g.findDlg) {
        RECT r{0, 0, D(446), D(176)};
        // WS_CLIPCHILDREN so the dialog's own paint (background and the input
        // outlines) never draws over the edit controls.
        DWORD st = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN;
        AdjustWindowRectEx(&r, st, FALSE, WS_EX_CONTROLPARENT | WS_EX_TOOLWINDOW);
        RECT mr;
        GetWindowRect(g.main, &mr);
        g.findDlg = CreateWindowExW(WS_EX_CONTROLPARENT | WS_EX_TOOLWINDOW, L"SNFind", L"Find and Replace", st,
                                    mr.right - (r.right - r.left) - D(40), mr.top + D(90), r.right - r.left,
                                    r.bottom - r.top, g.main, nullptr, g.inst, nullptr);
        themeFindDlg();
    }
    Doc* d = cur();
    if (d) {
        long long n = S(d->hwnd, sc::GETSELTEXT);
        if (n > 1 && n < 256) {
            std::string s((size_t)n, 0);
            S(d->hwnd, sc::GETSELTEXT, 0, (LPARAM)s.data());
            s.resize(strlen(s.c_str()));
            if (s.find('\n') == std::string::npos && s.find('\r') == std::string::npos)
                SetWindowTextW(g_findEdit, toWide(s).c_str());
        }
    }
    ShowWindow(g.findDlg, SW_SHOW);
    SetForegroundWindow(g.findDlg);
    SetFocus(g_findEdit);
    SendMessageW(g_findEdit, EM_SETSEL, 0, -1);
}

// ----------------------------------------------------------------------------
//  Theme handling
// ----------------------------------------------------------------------------
static bool systemIsDark() {
    DWORD v = 1, sz = sizeof v;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &v, &sz) != ERROR_SUCCESS) return false;
    return v == 0;
}

static bool systemIsDark();

static Theme themeFor(int id) {
    if (id == 0) return makeTheme(false);
    if (id == 1) return makeTheme(true);
    if (id == 2) return makeTheme(systemIsDark());
    if (id > 2 && id < themeCount()) return themeList()[id].theme;
    return makeTheme(systemIsDark());
}

static void applyTheme() {
    g.theme = themeFor(g.themeId);
    g.dark = g.theme.dark;
    for (HBRUSH* b : {&g.brUi, &g.brEdit, &g.brBar, &g.brHot}) if (*b) DeleteObject(*b);
    g.brUi = CreateSolidBrush(g.theme.uiBg);
    g.brEdit = CreateSolidBrush(g.theme.editorBg);
    g.brBar = CreateSolidBrush(g.theme.uiBg);
    g.brHot = CreateSolidBrush(g.theme.hot);

    HMODULE ux = loadSystemDll(L"uxtheme.dll");
    if (ux) {
        auto setMode = (int(WINAPI*)(int))(void*)GetProcAddress(ux, MAKEINTRESOURCEA(135));
        auto flush = (void(WINAPI*)())(void*)GetProcAddress(ux, MAKEINTRESOURCEA(136));
        if (setMode) setMode(g.dark ? 2 : 3);
        if (flush) flush();
        FreeLibrary(ux);
    }
    darkTitle(g.main);
    restyleAll();
    invalidateTitle();
    InvalidateRect(g_menubar, nullptr, TRUE);
    themeFindDlg();
    invalidateTabs();
    InvalidateRect(g.status, nullptr, TRUE);
    RedrawWindow(g.main, nullptr, nullptr, RDW_FRAME | RDW_INVALIDATE | RDW_ALLCHILDREN);
}

// ----------------------------------------------------------------------------
//  Custom-drawn tab bar
// ----------------------------------------------------------------------------
static int s_scroll = 0, s_hover = -1;
static bool s_hoverClose = false, s_hoverPlus = false, s_tracking = false;
static int s_tabSwitchFrom = -1, s_tabSwitchTo = -1;
static ULONGLONG s_tabSwitchStart = 0;
static constexpr ULONGLONG TAB_SWITCH_MS = 72;
// The strip glides toward a target offset instead of jumping a whole wheel notch
// in one repaint.  The step runs one frame per display refresh (see
// tabFrameMs), which is what makes it look smooth on 60 Hz and on 144 Hz alike.
static int s_scrollTarget = 0, s_scrollStep = 1;
static int s_tabWheelRemainder = 0;
static HWND s_tabAnimHwnd = nullptr;
static constexpr UINT TIMER_TABS = 3, TIMER_TAB_SWITCH = 4;
static constexpr UINT ANIM_TIMER_TAB_SCROLL = 1u, ANIM_TIMER_TAB_SWITCH = 2u;
static UINT s_activeAnimationTimers = 0;
static bool s_animationTimerResolutionRaised = false;
static int tabFrameMs(HWND h);   // defined with the display refresh helpers
static void retimeActiveTabScroll();
static void beginAnimationTimer(UINT owner);
static void endAnimationTimer(UINT owner);
static int tabW();

static void invalidateTabSwitchFrame() {
    if (!g.tabs) return;
    RECT client{};
    GetClientRect(g.tabs, &client);
    const int width = tabW();
    const int indices[2] = {s_tabSwitchFrom, s_tabSwitchTo};
    for (int index : indices) {
        if (index < 0 || index >= (int)g.docs.size()) continue;
        RECT dirty{index * width - s_scroll, 0, (index + 1) * width - s_scroll, client.bottom};
        if (dirty.right > 0 && dirty.left < client.right) InvalidateRect(g.tabs, &dirty, FALSE);
    }
}

static float tabSwitchProgress() {
    if (!s_tabSwitchStart) return 1.0f;
    const ULONGLONG elapsed = GetTickCount64() - s_tabSwitchStart;
    return std::clamp((float)elapsed / (float)TAB_SWITCH_MS, 0.0f, 1.0f);
}

static void cancelTabSwitchMotion() {
    if (g.main) KillTimer(g.main, TIMER_TAB_SWITCH);
    endAnimationTimer(ANIM_TIMER_TAB_SWITCH);
    s_tabSwitchFrom = s_tabSwitchTo = -1;
    s_tabSwitchStart = 0;
}

static void startTabSwitchMotion(int oldIndex, int newIndex) {
    cancelTabSwitchMotion();
    if (!g.tabs || oldIndex < 0 || oldIndex >= (int)g.docs.size() ||
        newIndex < 0 || newIndex >= (int)g.docs.size() || oldIndex == newIndex) {
        invalidateTabs();
        return;
    }
    BOOL animationsEnabled = TRUE;
    if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animationsEnabled, 0) && !animationsEnabled) {
        invalidateTabs();
        return;
    }
    s_tabSwitchFrom = oldIndex;
    s_tabSwitchTo = newIndex;
    s_tabSwitchStart = GetTickCount64();
    beginAnimationTimer(ANIM_TIMER_TAB_SWITCH);
    if (!SetTimer(g.main, TIMER_TAB_SWITCH, (UINT)tabFrameMs(g.tabs), nullptr)) {
        cancelTabSwitchMotion();
        invalidateTabs();
    } else {
        invalidateTabSwitchFrame();
    }
}

static void tabSwitchMotionTick() {
    if (!s_tabSwitchStart || s_tabSwitchFrom < 0 || s_tabSwitchTo < 0) {
        cancelTabSwitchMotion();
        invalidateTabs();
        return;
    }
    if (tabSwitchProgress() >= 1.0f) {
        invalidateTabSwitchFrame();
        cancelTabSwitchMotion();
        return;
    }
    invalidateTabSwitchFrame();
}

// Ask Windows for a 1 ms timer only while the tab strip is scrolling.
// This lets 120/144/240 Hz displays receive frames near their actual cadence,
// without keeping a high timer resolution (and its power cost) while idle.
static void beginAnimationTimer(UINT owner) {
    if (s_activeAnimationTimers & owner) return;
    if (!s_activeAnimationTimers) s_animationTimerResolutionRaised = timeBeginPeriod(1) == TIMERR_NOERROR;
    s_activeAnimationTimers |= owner;
}
static void endAnimationTimer(UINT owner) {
    if (!(s_activeAnimationTimers & owner)) return;
    s_activeAnimationTimers &= ~owner;
    if (!s_activeAnimationTimers && s_animationTimerResolutionRaised) {
        timeEndPeriod(1);
        s_animationTimerResolutionRaised = false;
    }
}

// Tab width follows the strip: comfortable while a few documents are open, then
// narrowing as they multiply.  Below the minimum the strip scrolls instead of
// squeezing names into unreadable slivers, and it never wraps to a second row.
static int tabMinW() { return D(156); }
static int tabMaxW() { return D(216); }
static int plusW() { return D(30); }
static int tabW() {
    int n = (int)g.docs.size();
    if (n <= 0) return tabMaxW();
    RECT rc{};
    if (g.tabs) GetClientRect(g.tabs, &rc);
    int avail = std::max(0, (int)rc.right - plusW());
    return std::clamp(avail / n, tabMinW(), tabMaxW());
}
static int stripEnd() { return (int)g.docs.size() * tabW() - s_scroll; }
// The last plusW() pixels belong to the "+" button; when the strip overflows the
// button is pinned there, so tabs are clipped and hit-tested against this edge
// instead of running underneath it.
static int tabsRight(HWND h) {
    RECT rc;
    GetClientRect(h, &rc);
    return std::max(0, (int)rc.right - plusW());
}
// The "+" button sits directly after the last tab (Chrome style) and scrolls with the strip.
static RECT plusRect(HWND h) {
    RECT rc;
    GetClientRect(h, &rc);
    int x = std::min(stripEnd(), std::max(0, (int)rc.right - plusW()));
    x = std::max(0, x);
    return RECT{x, 0, x + plusW(), rc.bottom};
}
static RECT closeRect(int tabLeft, int barH) {
    int s = D(24);
    return RECT{tabLeft + tabW() - D(30), (barH - s) / 2, tabLeft + tabW() - D(30) + s, (barH - s) / 2 + s};
}
static int maxTabScroll(HWND h) {
    RECT rc;
    GetClientRect(h, &rc);
    return std::max(0, (int)g.docs.size() * tabW() + plusW() - (int)rc.right);
}
static void tabScrollStop() {
    if (s_tabAnimHwnd) {
        KillTimer(g.main, TIMER_TABS);
        endAnimationTimer(ANIM_TIMER_TAB_SCROLL);
    }
    s_tabAnimHwnd = nullptr;
}
// One animation frame: a notch is covered in at most three equal steps, never
// less than a pixel, so the strip glides instead of jumping.
static void tabScrollTick() {
    HWND h = s_tabAnimHwnd;
    if (!h || !IsWindow(h)) { tabScrollStop(); return; }
    int remaining = s_scrollTarget - s_scroll;
    if (!remaining) { tabScrollStop(); return; }
    int dist = std::abs(remaining);
    int step = std::min(dist, std::max(1, s_scrollStep));
    s_scroll += remaining > 0 ? step : -step;
    InvalidateRect(h, nullptr, FALSE);
    if (s_scroll == s_scrollTarget) tabScrollStop();
}
static void tabScrollBy(HWND h, int px) {
    int maxS = maxTabScroll(h);
    s_scrollTarget = std::clamp(s_scrollTarget + px, 0, maxS);
    s_scroll = std::clamp(s_scroll, 0, maxS);
    if (s_scroll == s_scrollTarget) { tabScrollStop(); return; }
    // Keep a notch quick: respond immediately, then finish in at most two more
    // refreshes. Repeated wheel events retarget from the current position.
    s_scrollStep = std::max(1, (std::abs(s_scrollTarget - s_scroll) + 2) / 3);
    s_tabAnimHwnd = h;
    beginAnimationTimer(ANIM_TIMER_TAB_SCROLL);
    if (!SetTimer(g.main, TIMER_TABS, tabFrameMs(h), nullptr)) {
        tabScrollStop();
        s_scroll = s_scrollTarget;
        InvalidateRect(h, nullptr, FALSE);
        return;
    }
    tabScrollTick();   // answer the gesture now, then keep going on the timer
}
static void tabScrollWheel(HWND h, int delta) {
    if (std::abs(delta) < WHEEL_DELTA) {
        // Precision touchpads deliver sub-notch deltas. Apply those as small
        // immediate pixel movements instead of rounding them away or queuing
        // a timer animation after the finger has stopped.
        int accumulated = s_tabWheelRemainder - delta;
        int px = accumulated / 2;
        s_tabWheelRemainder = accumulated % 2;
        tabScrollStop();
        int maxS = maxTabScroll(h);
        s_scroll = std::clamp(s_scroll + px, 0, maxS);
        s_scrollTarget = s_scroll;
        InvalidateRect(h, nullptr, FALSE);
        return;
    }
    s_tabWheelRemainder = 0;
    tabScrollBy(h, -delta / 2);
}
static void clampScroll(HWND h) {
    int maxS = maxTabScroll(h);
    s_scroll = std::clamp(s_scroll, 0, maxS);
    s_scrollTarget = std::clamp(s_scrollTarget, 0, maxS);
}
static void ensureVisible(HWND h) {
    if (g.active < 0) return;
    RECT rc;
    GetClientRect(h, &rc);
    int a = std::max(0, (int)rc.right - plusW());
    int l = g.active * tabW();
    if (l < s_scroll) s_scroll = l;
    else if (l + tabW() > s_scroll + a) s_scroll = l + tabW() - a;
    clampScroll(h);
    // Switching or opening a tab snaps the strip: the active tab must be fully
    // visible immediately, not after a glide.
    s_scrollTarget = s_scroll;
    tabScrollStop();
}

// Keep the tab strip's compatible bitmap between paints. Recreating a memory
// DC and bitmap at every animation frame added avoidable GDI work and jitter.
static HDC s_tabBufferDC = nullptr;
static HBITMAP s_tabBufferBitmap = nullptr;
static HGDIOBJ s_tabBufferStockBitmap = nullptr;
static int s_tabBufferWidth = 0, s_tabBufferHeight = 0;

static HDC tabBufferFor(HDC reference, int width, int height) {
    if (width <= 0 || height <= 0) return nullptr;
    if (!s_tabBufferDC) s_tabBufferDC = CreateCompatibleDC(reference);
    if (!s_tabBufferDC) return nullptr;
    if (s_tabBufferBitmap && s_tabBufferWidth == width && s_tabBufferHeight == height) return s_tabBufferDC;

    HBITMAP next = CreateCompatibleBitmap(reference, width, height);
    if (!next) return nullptr;
    HGDIOBJ previous = SelectObject(s_tabBufferDC, next);
    if (!previous || previous == HGDI_ERROR) {
        DeleteObject(next);
        return nullptr;
    }
    if (s_tabBufferBitmap) DeleteObject(s_tabBufferBitmap);
    else s_tabBufferStockBitmap = previous;
    s_tabBufferBitmap = next;
    s_tabBufferWidth = width;
    s_tabBufferHeight = height;
    return s_tabBufferDC;
}

static void destroyTabBuffer() {
    if (s_tabBufferDC) {
        if (s_tabBufferStockBitmap) SelectObject(s_tabBufferDC, s_tabBufferStockBitmap);
        if (s_tabBufferBitmap) DeleteObject(s_tabBufferBitmap);
        DeleteDC(s_tabBufferDC);
    }
    s_tabBufferDC = nullptr;
    s_tabBufferBitmap = nullptr;
    s_tabBufferStockBitmap = nullptr;
    s_tabBufferWidth = s_tabBufferHeight = 0;
}

static void drawBadge(HDC dc, int x, int y, int sz, const wchar_t* text, COLORREF col) {
    HBRUSH b = CreateSolidBrush(col);
    HGDIOBJ ob = SelectObject(dc, b), op = SelectObject(dc, GetStockObject(NULL_PEN));
    RoundRect(dc, x, y, x + sz + 1, y + sz + 1, D(4), D(4));
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(b);
    int lum = (GetRValue(col) * 299 + GetGValue(col) * 587 + GetBValue(col) * 114) / 1000;
    SetTextColor(dc, lum > 170 ? RGB(30, 30, 30) : RGB(255, 255, 255));
    HGDIOBJ of = SelectObject(dc, g.badgeFont);
    RECT r{x, y, x + sz, y + sz};
    DrawTextW(dc, text, -1, &r, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
    SelectObject(dc, of);
}

// Tab caption: the document's real file name.  When two open documents share a
// name - the same file in two folders - the containing folder is appended so
// the tabs stay distinguishable.
static std::wstring tabLabel(const Doc& d) {
    std::wstring name = docName(d);
    if (d.path.empty()) return name;
    int same = 0;
    for (auto& x : g.docs)
        if (!x->path.empty() && baseName(x->path) == name) ++same;
    if (same < 2) return name;
    std::wstring parent = std::filesystem::path(d.path).parent_path().filename().wstring();
    return parent.empty() ? name : name + L"  \\  " + parent;
}

static void paintTabs(HWND h) {
    PAINTSTRUCT ps;
    HDC wdc = BeginPaint(h, &ps);
    RECT rc;
    GetClientRect(h, &rc);
    HDC dc = tabBufferFor(wdc, rc.right, rc.bottom);
    const bool buffered = dc != nullptr;
    if (!dc) dc = wdc; // Keep the strip usable if a backbuffer allocation fails.
    const Theme& t = g.theme;
    HBRUSH bg = CreateSolidBrush(t.tabBg);
    FillRect(dc, &rc, bg);
    DeleteObject(bg);
    SetBkMode(dc, TRANSPARENT);
    HGDIOBJ oldFont = SelectObject(dc, g.uiFont);
    IntersectClipRect(dc, ps.rcPaint.left, ps.rcPaint.top, ps.rcPaint.right, ps.rcPaint.bottom);
    IntersectClipRect(dc, 0, 0, tabsRight(h), rc.bottom);
    for (int i = 0; i < (int)g.docs.size(); ++i) {
        int x = i * tabW() - s_scroll;
        if (x + tabW() < 0 || x > rc.right) continue;
        Doc& d = *g.docs[i];
        bool act = i == g.active, hov = i == s_hover;
        const float motion = tabSwitchProgress();
        int tabTop = D(2);
        if (i == s_tabSwitchTo) tabTop = (int)std::lround(D(2) * (1.0f - motion));
        else if (i == s_tabSwitchFrom) tabTop = (int)std::lround(D(2) * motion);
        else if (act) tabTop = 0;
        RECT tr{x, tabTop, x + tabW(), rc.bottom};
        COLORREF tabBack = act ? t.editorBg : hov ? t.hot : t.tabBg;
        HBRUSH tb = CreateSolidBrush(tabBack);
        FillRect(dc, &tr, tb);
        DeleteObject(tb);
        RECT sep{x + tabW() - 1, D(6), x + tabW(), rc.bottom - D(6)};
        HBRUSH sb = CreateSolidBrush(t.border);
        if (!act) FillRect(dc, &sep, sb);
        DeleteObject(sb);
        const wchar_t* bt = d.lang ? d.lang->badge : L"TXT";
        COLORREF bc = d.lang ? d.lang->badgeCol : RGB(130, 130, 130);
        int bs = D(19);
        drawBadge(dc, x + D(10), (rc.bottom - bs) / 2, bs, bt, bc);
        RECT txt{x + D(36), 0, x + tabW() - D(38), rc.bottom};
        SetTextColor(dc, act ? t.uiFg : t.uiDim);
        std::wstring name = tabLabel(d);
        DrawTextW(dc, name.c_str(), -1, &txt, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        RECT cr = closeRect(x, rc.bottom);
        bool mod = isModified(d);
        bool hotClose = hov && s_hoverClose;
        if (hotClose) {
            // Big, round hover target so the 24 px button is easy to hit.
            HBRUSH hb = CreateSolidBrush(t.border);
            HGDIOBJ ob = SelectObject(dc, hb), op = SelectObject(dc, GetStockObject(NULL_PEN));
            RoundRect(dc, cr.left, cr.top, cr.right + 1, cr.bottom + 1, D(6), D(6));
            SelectObject(dc, ob);
            SelectObject(dc, op);
            DeleteObject(hb);
        }
        if (mod && !hotClose) {
            // Unsaved marker: a crisp filled dot instead of a glyph.
            int mx = (cr.left + cr.right) / 2, my = (cr.top + cr.bottom) / 2, r = D(3);
            HBRUSH dot = CreateSolidBrush(act ? t.uiFg : t.uiDim);
            HGDIOBJ ob = SelectObject(dc, dot), op = SelectObject(dc, GetStockObject(NULL_PEN));
            Ellipse(dc, mx - r, my - r, mx + r + 1, my + r + 1);
            SelectObject(dc, ob);
            SelectObject(dc, op);
            DeleteObject(dot);
        } else if (act || hov) {
            int mx = (cr.left + cr.right) / 2, my = (cr.top + cr.bottom) / 2, q = D(5);
            HPEN pen = CreatePen(PS_SOLID, std::max(1, D(1)), hotClose ? t.uiFg : t.uiDim);
            HGDIOBJ op = SelectObject(dc, pen);
            MoveToEx(dc, mx - q, my - q, nullptr);
            LineTo(dc, mx + q + 1, my + q + 1);
            MoveToEx(dc, mx + q, my - q, nullptr);
            LineTo(dc, mx - q - 1, my + q + 1);
            SelectObject(dc, op);
            DeleteObject(pen);
        }
    }
    int indicatorCenter = -1;
    int indicatorWidth = tabW();
    if (s_tabSwitchStart && s_tabSwitchFrom >= 0 && s_tabSwitchFrom < (int)g.docs.size() &&
        s_tabSwitchTo >= 0 && s_tabSwitchTo < (int)g.docs.size()) {
        const float progress = tabSwitchProgress();
        const int toCenter = s_tabSwitchTo * tabW() - s_scroll + tabW() / 2;
        indicatorCenter = toCenter;
        const int startWidth = std::min(tabW(), D(8));
        indicatorWidth = startWidth + (int)std::lround((tabW() - startWidth) * progress);
    } else if (g.active >= 0 && g.active < (int)g.docs.size()) {
        indicatorCenter = g.active * tabW() - s_scroll + tabW() / 2;
    }
    if (indicatorCenter >= 0) {
        RECT ar{indicatorCenter - indicatorWidth / 2, 0,
                indicatorCenter + (indicatorWidth + 1) / 2, D(2)};
        HBRUSH accent = CreateSolidBrush(t.accent);
        FillRect(dc, &ar, accent);
        DeleteObject(accent);
    }
    SelectClipRgn(dc, nullptr);
    RECT pr = plusRect(h);
    HBRUSH pb = CreateSolidBrush(s_hoverPlus ? t.hot : t.tabBg);
    HGDIOBJ ob = SelectObject(dc, pb), op = SelectObject(dc, GetStockObject(NULL_PEN));
    if (s_hoverPlus) RoundRect(dc, pr.left + D(5), pr.top + D(5), pr.right - D(4), pr.bottom - D(5), D(8), D(8));
    else FillRect(dc, &pr, pb);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(pb);
    {
        // Drawn from solid rectangles, not a pen stroke: a stroked line sits on
        // half pixels, so the vertical arm came out a pixel longer and heavier
        // than the horizontal one.  Both bars now use the same integer length
        // and a hairline weight at any DPI.
        int cx = (pr.left + pr.right) / 2, cy = (pr.top + pr.bottom) / 2;
        int arm = D(4);                      // half-length of each arm
        int thick = std::max(1, D(1));       // thin, never bold
        int t0 = (thick - 1) / 2;
        RECT hbar{cx - arm, cy - t0, cx + arm + 1, cy - t0 + thick};
        RECT vbar{cx - t0, cy - arm, cx - t0 + thick, cy + arm + 1};
        HBRUSH gb = CreateSolidBrush(s_hoverPlus ? t.uiFg : t.uiDim);
        FillRect(dc, &hbar, gb);
        FillRect(dc, &vbar, gb);
        DeleteObject(gb);
    }
    HBRUSH lb = CreateSolidBrush(t.border);
    const int seamY = rc.bottom - std::max(1, D(1));
    const bool hasActiveTab = g.active >= 0 && g.active < (int)g.docs.size();
    if (hasActiveTab) {
        const int activeLeft = g.active * tabW() - s_scroll;
        const int activeRight = activeLeft + tabW();
        RECT leftLine{0, seamY, std::clamp(activeLeft, 0, (int)rc.right), rc.bottom};
        RECT rightLine{std::clamp(activeRight, 0, (int)rc.right), seamY, rc.right, rc.bottom};
        if (leftLine.right > leftLine.left) FillRect(dc, &leftLine, lb);
        if (rightLine.right > rightLine.left) FillRect(dc, &rightLine, lb);
    } else {
        RECT line{0, seamY, rc.right, rc.bottom};
        FillRect(dc, &line, lb);
    }
    DeleteObject(lb);
    SelectObject(dc, oldFont);
    if (buffered) {
        int x = ps.rcPaint.left, y = ps.rcPaint.top;
        BitBlt(wdc, x, y, ps.rcPaint.right - x, ps.rcPaint.bottom - y, dc, x, y, SRCCOPY);
    }
    EndPaint(h, &ps);
}

static LRESULT CALLBACK TabProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_NCDESTROY:
        destroyTabBuffer();
        break;
    case WM_NCHITTEST:
        // Near the window edge the frame owns the point: HTTRANSPARENT lets the
        // hit test continue with the parent, which answers with a resize code.
        // Without this the panes swallowed the border, so only the top edge
        // (a transparent child) resized and no arrow appeared at the corners.
        if (inResizeBand(l)) return HTTRANSPARENT;
        break;
    case WM_PAINT: paintTabs(h); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_SETCURSOR: if (frameResizeCursor()) return TRUE; break;
    case WM_MOUSEMOVE: {
        int x = GET_X_LPARAM(l), y = GET_Y_LPARAM(l), hv = -1;
        bool hc = false;
        POINT p{x, y};
        RECT pl = plusRect(h);
        bool hp = PtInRect(&pl, p) != 0;
        if (!hp && x < tabsRight(h) && x < stripEnd()) {
            int i = (x + s_scroll) / tabW();
            if (i < (int)g.docs.size()) {
                hv = i;
                RECT cr = closeRect(i * tabW() - s_scroll, D(40));
                hc = PtInRect(&cr, p) != 0;
            }
        }
        if (hv != s_hover || hc != s_hoverClose || hp != s_hoverPlus) {
            s_hover = hv;
            s_hoverClose = hc;
            s_hoverPlus = hp;
            InvalidateRect(h, nullptr, FALSE);
        }
        if (!s_tracking) {
            TRACKMOUSEEVENT te{sizeof te, TME_LEAVE, h, 0};
            TrackMouseEvent(&te);
            s_tracking = true;
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        s_tracking = false;
        s_hover = -1;
        s_hoverClose = false;
        s_hoverPlus = false;
        InvalidateRect(h, nullptr, FALSE);
        return 0;
    case WM_LBUTTONDOWN: {
        int x = GET_X_LPARAM(l), y = GET_Y_LPARAM(l);
        POINT pt{x, y};
        RECT pl = plusRect(h);
        if (PtInRect(&pl, pt)) { newDoc(); return 0; }
        if (x >= tabsRight(h)) return 0;
        int i = (x + s_scroll) / tabW();
        if (i >= (int)g.docs.size()) return 0;
        RECT cr = closeRect(i * tabW() - s_scroll, D(40));
        POINT p{x, y};
        if (PtInRect(&cr, p)) closeDoc(i);
        else activate(i);
        return 0;
    }
    case WM_MBUTTONUP: {
        int x = GET_X_LPARAM(l);
        if (x < tabsRight(h) && x < stripEnd()) { int i = (x + s_scroll) / tabW(); if (i < (int)g.docs.size()) closeDoc(i); }
        return 0;
    }
    case WM_MOUSEWHEEL:
        tabScrollWheel(h, GET_WHEEL_DELTA_WPARAM(w));
        return 0;
    case WM_MOUSEHWHEEL:
        // Tilt wheels and horizontal touchpad gestures scroll the strip too.
        tabScrollBy(h, GET_WHEEL_DELTA_WPARAM(w) / 2);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

// The panes repaint on every step of a resize, and painting straight to the
// window DC showed the background fill before the text (and before the other
// panes had moved).  Drawing into an offscreen bitmap and blitting once is what
// the title bar and tab strip already did; the status and menu bars now do it
// too, which removes the flashing those two added while dragging the frame.
template <class F>
static void paintBuffered(HWND h, F draw) {
    PAINTSTRUCT ps;
    HDC wdc = BeginPaint(h, &ps);
    RECT rc;
    GetClientRect(h, &rc);
    if (rc.right > 0 && rc.bottom > 0) {
        HDC dc = CreateCompatibleDC(wdc);
        HBITMAP bmp = CreateCompatibleBitmap(wdc, rc.right, rc.bottom);
        HGDIOBJ obmp = SelectObject(dc, bmp);
        draw(dc, rc);
        BitBlt(wdc, 0, 0, rc.right, rc.bottom, dc, 0, 0, SRCCOPY);
        SelectObject(dc, obmp);
        DeleteObject(bmp);
        DeleteDC(dc);
    }
    EndPaint(h, &ps);
}

static LRESULT CALLBACK StatusProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_ERASEBKGND) return 1;
    if (m == WM_SETCURSOR && frameResizeCursor()) return TRUE;
    if (m == WM_NCHITTEST) {
        if (inResizeBand(l)) return HTTRANSPARENT;
        return DefWindowProcW(h, m, w, l);
    }
    if (m == WM_PAINT) {
        paintBuffered(h, [](HDC dc, RECT rc) {
            HBRUSH bb = CreateSolidBrush(g.theme.statusBg);
            FillRect(dc, &rc, bb);
            DeleteObject(bb);
            HBRUSH lb = CreateSolidBrush(g.theme.border);
            RECT top{0, 0, rc.right, 1};
            FillRect(dc, &top, lb);
            DeleteObject(lb);
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, g.theme.uiDim);
            SelectObject(dc, g.uiFont);
            RECT a{D(10), 0, rc.right - D(10), rc.bottom};
            DrawTextW(dc, g.statusL.c_str(), -1, &a, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX);
            DrawTextW(dc, g.statusR.c_str(), -1, &a, DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_NOPREFIX);
        });
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

// ----------------------------------------------------------------------------
//  Dark menu-bar painting (undocumented UAH messages)
// ----------------------------------------------------------------------------
static int s_mbHot = -1;
static int menuBarH() { return D(26); }
static RECT menuItemRect(int i) {
    HDC dc = GetDC(g_menubar);
    SelectObject(dc, g.uiFont);
    int x = D(4);
    RECT r{0, 0, 0, menuBarH()};
    for (int k = 0; k <= i; ++k) {
        wchar_t t[64];
        GetMenuStringW(g.menu, k, t, 64, MF_BYPOSITION);
        std::wstring plain;
        for (wchar_t* c = t; *c; ++c) if (*c != L'&') plain += *c;
        SIZE sz;
        GetTextExtentPoint32W(dc, plain.c_str(), (int)plain.size(), &sz);
        r.left = x; r.right = x + sz.cx + D(20);
        x = r.right;
    }
    ReleaseDC(g_menubar, dc);
    return r;
}
static void openMenuIndex(int i) {
    if (i < 0 || i >= GetMenuItemCount(g.menu)) return;
    RECT r = menuItemRect(i);
    POINT p{r.left, r.bottom};
    ClientToScreen(g_menubar, &p);
    s_mbHot = i;
    InvalidateRect(g_menubar, nullptr, FALSE);
    UpdateWindow(g_menubar);
    SetForegroundWindow(g.main);
    TrackPopupMenu(GetSubMenu(g.menu, i), TPM_LEFTALIGN | TPM_TOPALIGN, p.x, p.y, 0, g.main, nullptr);
    s_mbHot = -1;
    InvalidateRect(g_menubar, nullptr, FALSE);
    if (Doc* d = cur()) SetFocus(d->hwnd);
}
static LRESULT CALLBACK MenuBarProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_SETCURSOR: if (frameResizeCursor()) return TRUE; break;
    case WM_NCHITTEST:
        if (inResizeBand(l)) return HTTRANSPARENT;
        break;
    case WM_PAINT: {
        paintBuffered(h, [](HDC dc, RECT rc) {
            HBRUSH bb = CreateSolidBrush(g.theme.menuBg);
            FillRect(dc, &rc, bb);
            DeleteObject(bb);
            SetBkMode(dc, TRANSPARENT);
            SelectObject(dc, g.uiFont);
            SetTextColor(dc, g.theme.uiFg);
            for (int i = 0; i < GetMenuItemCount(g.menu); ++i) {
                RECT r = menuItemRect(i);
                if (i == s_mbHot) FillRect(dc, &r, g.brHot);
                wchar_t t[64];
                GetMenuStringW(g.menu, i, t, 64, MF_BYPOSITION);
                DrawTextW(dc, t, -1, &r, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_HIDEPREFIX);
            }
            HBRUSH lb = CreateSolidBrush(g.theme.border);
            RECT edge{0, rc.bottom - 1, rc.right, rc.bottom};
            FillRect(dc, &edge, lb);
            DeleteObject(lb);
        });
        return 0;
    }
    case WM_MOUSEMOVE: {
        POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        int hot = -1;
        for (int i = 0; i < GetMenuItemCount(g.menu); ++i) { RECT r = menuItemRect(i); if (PtInRect(&r, p)) hot = i; }
        if (hot != s_mbHot) { s_mbHot = hot; InvalidateRect(h, nullptr, FALSE); }
        TRACKMOUSEEVENT te{sizeof te, TME_LEAVE, h, 0};
        TrackMouseEvent(&te);
        return 0;
    }
    case WM_MOUSELEAVE: s_mbHot = -1; InvalidateRect(h, nullptr, FALSE); return 0;
    case WM_LBUTTONDOWN: {
        POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        for (int i = 0; i < GetMenuItemCount(g.menu); ++i) { RECT r = menuItemRect(i); if (PtInRect(&r, p)) { openMenuIndex(i); break; } }
        return 0;
    }
    }
    return DefWindowProcW(h, m, w, l);
}

// ----------------------------------------------------------------------------
//  Menus
// ----------------------------------------------------------------------------
static HMENU buildMenu() {
    HMENU mb = CreateMenu(), f = CreatePopupMenu(), e = CreatePopupMenu(), v = CreatePopupMenu(),
          s = CreatePopupMenu(), th = CreatePopupMenu(), tw = CreatePopupMenu(), fs = CreatePopupMenu();
    g.recentMenu = CreatePopupMenu();
    rebuildRecentMenu();
    auto A = [](HMENU m, UINT id, const wchar_t* str) { AppendMenuW(m, MF_STRING, id, str); };
    auto Sep = [](HMENU m) { AppendMenuW(m, MF_SEPARATOR, 0, nullptr); };
    A(f, IDM_NEW, L"&New Tab\tCtrl+N");
    A(f, IDM_OPEN, L"&Open...\tCtrl+O");
    AppendMenuW(f, MF_POPUP, (UINT_PTR)g.recentMenu, L"Recent &Files");
    Sep(f);
    A(f, IDM_SAVE, L"&Save\tCtrl+S");
    A(f, IDM_SAVEAS, L"Save &As...\tCtrl+Shift+S");
    Sep(f);
    A(f, IDM_CLOSE, L"&Close Tab\tCtrl+W");
    A(f, IDM_EXIT, L"E&xit\tAlt+F4");
    A(e, IDM_UNDO, L"&Undo\tCtrl+Z");
    A(e, IDM_REDO, L"&Redo\tCtrl+Y");
    Sep(e);
    A(e, IDM_CUT, L"Cu&t\tCtrl+X");
    A(e, IDM_COPY, L"&Copy\tCtrl+C");
    A(e, IDM_PASTE, L"&Paste\tCtrl+V");
    A(e, IDM_PASTEPLAIN, L"Paste and Remove &Formatting\tCtrl+Shift+V");
    A(e, IDM_DELETE, L"De&lete\tDel");
    Sep(e);
    A(e, IDM_FIND, L"&Find...\tCtrl+F");
    A(e, IDM_FINDNEXT, L"Find &Next\tF3");
    A(e, IDM_FINDPREV, L"Find Pre&vious\tShift+F3");
    A(e, IDM_REPLACE, L"R&eplace...\tCtrl+H");
    Sep(e);
    A(e, IDM_SELALL, L"Select &All\tCtrl+A");
    A(v, IDM_LINES, L"Show &Line Numbers");
    A(v, IDM_WS, L"Show &Whitespace");
    A(v, IDM_WRAP, L"&Word Wrap");
    Sep(v);
    A(v, IDM_ZOOMIN, L"Zoom &In\tCtrl++");
    A(v, IDM_ZOOMOUT, L"Zoom &Out\tCtrl+-");
    A(v, IDM_ZOOMRESET, L"&Reset Zoom\tCtrl+0");
    for (int i = 0, n = themeCount(); i < n; ++i) {
        if (i == 3 || i == 20) Sep(th);
        AppendMenuW(th, MF_STRING, IDM_THEME0 + i, themeList()[i].name.c_str());
    }
    AppendMenuW(s, MF_POPUP, (UINT_PTR)th, L"&Theme");
    Sep(s);
    A(s, IDM_MDPREVIEW, L"Markdown &Live Preview");
    A(s, IDM_FONT, L"Editor &Font...");
    A(fs, IDM_FONTINC, L"&Increase");
    A(fs, IDM_FONTDEC, L"&Decrease");
    A(fs, IDM_FONTRESET, L"&Reset");
    AppendMenuW(s, MF_POPUP, (UINT_PTR)fs, L"Font &Size");
    A(tw, IDM_TAB2, L"2 spaces");
    A(tw, IDM_TAB4, L"4 spaces");
    A(tw, IDM_TAB8, L"8 spaces");
    AppendMenuW(s, MF_POPUP, (UINT_PTR)tw, L"Ta&b Width");
    Sep(s);
    A(s, IDM_AUTOPAIR, L"Auto-close &Brackets");
    A(s, IDM_AUTODETECT, L"&Detect Language in Text Files");
    AppendMenuW(mb, MF_POPUP, (UINT_PTR)f, L"&File");
    AppendMenuW(mb, MF_POPUP, (UINT_PTR)e, L"&Edit");
    AppendMenuW(mb, MF_POPUP, (UINT_PTR)v, L"&View");
    AppendMenuW(mb, MF_POPUP, (UINT_PTR)s, L"&Settings");
    return mb;
}

static void updateMenus() {
    Doc* d = cur();
    auto en = [&](UINT id, bool on) { EnableMenuItem(g.menu, id, MF_BYCOMMAND | (on ? MF_ENABLED : MF_GRAYED)); };
    auto ck = [&](UINT id, bool on) { CheckMenuItem(g.menu, id, MF_BYCOMMAND | (on ? MF_CHECKED : MF_UNCHECKED)); };
    bool sel = d && hasSelection(*d);
    en(IDM_UNDO, d && S(d->hwnd, sc::CANUNDO));
    en(IDM_REDO, d && S(d->hwnd, sc::CANREDO));
    en(IDM_CUT, sel);
    en(IDM_COPY, sel);
    en(IDM_DELETE, sel);
    en(IDM_PASTE, d && S(d->hwnd, sc::CANPASTE));
    en(IDM_PASTEPLAIN, d && S(d->hwnd, sc::CANPASTE));
    ck(IDM_WRAP, g.wordWrap);
    ck(IDM_MDPREVIEW, g.mdPreview);
    ck(IDM_LINES, g.lineNumbers);
    ck(IDM_WS, g.whitespace);
    ck(IDM_AUTOPAIR, g.autoPair);
    ck(IDM_AUTODETECT, g.detectLang);
    CheckMenuRadioItem(g.menu, IDM_TAB2, IDM_TAB8, g.tabWidth == 2 ? IDM_TAB2 : g.tabWidth == 8 ? IDM_TAB8 : IDM_TAB4, MF_BYCOMMAND);
    CheckMenuRadioItem(g.menu, IDM_THEME0, IDM_THEME0 + themeCount() - 1, IDM_THEME0 + g.themeId, MF_BYCOMMAND);
}

static void switchTab(int delta) {
    int n = (int)g.docs.size();
    if (n > 1) activate(((g.active + delta) % n + n) % n);
}

static void onCommand(int id) {
    if (id >= IDM_RECENT0 && id < IDM_RECENT0 + 10) {
        size_t i = id - IDM_RECENT0;
        if (i < g.recent.size()) { std::wstring p = g.recent[i]; openFile(p); }
        return;
    }
    switch (id) {
    case IDM_NEW: newDoc(); break;
    case IDM_OPEN: {
        std::vector<wchar_t> buf(32768, 0);
        OPENFILENAMEW o{};
        o.lStructSize = sizeof o;
        o.hwndOwner = g.main;
        o.lpstrFile = buf.data();
        o.nMaxFile = (DWORD)buf.size();
        o.lpstrFilter = L"All Files (*.*)\0*.*\0Text Documents (*.txt)\0*.txt\0\0";
        o.Flags = OFN_EXPLORER | OFN_ALLOWMULTISELECT | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
        if (!GetOpenFileNameW(&o)) break;
        std::wstring first = buf.data();
        wchar_t* p = buf.data() + first.size() + 1;
        if (!*p) openFile(first);
        else {
            if (first.back() != L'\\') first += L'\\';
            while (*p) { std::wstring f = p; p += f.size() + 1; openFile(first + f); }
        }
        break;
    }
    case IDM_SAVE: saveDoc(g.active, false); break;
    case IDM_SAVEAS: saveDoc(g.active, true); break;
    case IDM_CLOSE: closeDoc(g.active); break;
    case IDM_EXIT: PostMessageW(g.main, WM_CLOSE, 0, 0); break;
    case IDM_CLEAR_RECENT:
        g.recent.clear();
        for (int i = 0; i < 10; ++i)
            putIni(L"recent", (L"r" + std::to_wstring(i)).c_str(), L"");
        rebuildRecentMenu();
        break;
    case IDM_PASTEPLAIN:
        if (Doc* d = cur()) {
            pastePlain(*d);
            SetFocus(d->hwnd);
        }
        break;
    case IDM_UNDO: case IDM_REDO: case IDM_CUT: case IDM_COPY: case IDM_PASTE: case IDM_DELETE: case IDM_SELALL:
        editCmd(id); break;
    case IDM_FIND: showFind(false); break;
    case IDM_REPLACE: showFind(true); break;
    case IDM_FINDNEXT: findNext(true); break;
    case IDM_FINDPREV: findNext(false); break;
    case IDM_WRAP: g.wordWrap = !g.wordWrap; for (auto& d : g.docs) applyViewSettings(*d); break;
    case IDM_MDPREVIEW:
        g.mdPreview = !g.mdPreview;
        for (auto& d : g.docs)
            if (isMarkdown(*d)) styleMarkdown(*d);
        break;
    case IDM_FONT: chooseFont(); break;
    case IDM_FONTINC: setFontSize(g.fontSize + 1); break;
    case IDM_FONTDEC: setFontSize(g.fontSize - 1); break;
    case IDM_FONTRESET: setFontSize(11); break;
    case IDM_AUTOPAIR:
        g.autoPair = !g.autoPair;
        putIniInt(L"ui", L"autopair", g.autoPair);
        break;
    case IDM_AUTODETECT:
        g.detectLang = !g.detectLang;
        putIniInt(L"ui", L"detect", g.detectLang);
        if (g.detectLang) { if (Doc* dd = cur()) autoDetect(*dd); }
        break;
    case IDM_TAB2: case IDM_TAB4: case IDM_TAB8:
        g.tabWidth = id == IDM_TAB2 ? 2 : id == IDM_TAB8 ? 8 : 4;
        for (auto& d : g.docs) applyViewSettings(*d);
        break;
    case IDM_LINES: g.lineNumbers = !g.lineNumbers; for (auto& d : g.docs) updateGutter(*d, true); break;
    case IDM_WS: g.whitespace = !g.whitespace; for (auto& d : g.docs) applyViewSettings(*d); break;
    case IDM_ZOOMIN: zoom(1); break;
    case IDM_ZOOMOUT: zoom(-1); break;
    case IDM_ZOOMRESET: zoom(0); break;
    case IDM_NEXTTAB: switchTab(1); break;
    case IDM_PREVTAB: switchTab(-1); break;
    default:
        if (id >= IDM_THEME0 && id < IDM_THEME0 + themeCount()) {
            g.themeId = id - IDM_THEME0;
            applyTheme();
            putIniInt(L"ui", L"theme", g.themeId);
        }
        break;
    }
}

// ----------------------------------------------------------------------------
//  Main window
// ----------------------------------------------------------------------------
// ----------------------------------------------------------------------------
//  Editor right-click menu
// ----------------------------------------------------------------------------
static void showEditorMenu(Doc& d) {
    HWND h = d.hwnd;
    bool sel = hasSelection(d);
    bool canUndo = S(h, sc::CANUNDO) != 0, canRedo = S(h, sc::CANREDO) != 0, canPaste = S(h, sc::CANPASTE) != 0;
    HMENU m = CreatePopupMenu();
    auto item = [&](UINT id, const wchar_t* text, bool on) {
        AppendMenuW(m, MF_STRING | (on ? MF_ENABLED : MF_GRAYED), id, text);
    };
    item(IDM_UNDO, L"Undo\tCtrl+Z", canUndo);
    item(IDM_REDO, L"Redo\tCtrl+Y", canRedo);
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    item(IDM_CUT, L"Cut\tCtrl+X", sel);
    item(IDM_COPY, L"Copy\tCtrl+C", sel);
    item(IDM_PASTE, L"Paste\tCtrl+V", canPaste);
    item(IDM_PASTEPLAIN, L"Paste and Remove Formatting\tCtrl+Shift+V", canPaste);
    item(IDM_DELETE, L"Delete\tDel", sel);
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    item(IDM_SELALL, L"Select All\tCtrl+A", true);
    POINT p;
    GetCursorPos(&p);
    SetForegroundWindow(g.main);
    TrackPopupMenu(m, TPM_RIGHTBUTTON | TPM_LEFTALIGN | TPM_TOPALIGN, p.x, p.y, 0, g.main, nullptr);
    DestroyMenu(m);
    SetFocus(h);
}

// ----------------------------------------------------------------------------
//  Tab-scroll timing
// ----------------------------------------------------------------------------
static double s_animationHz = 0.0;

// Prefer DWM's per-window rational refresh rate (which also preserves fractional
// modes such as 59.94 Hz).  Older or non-composited systems fall back to the
// active mode for the monitor nearest the app window.
static double displayRefreshHz(HWND h) {
    using GetTimingInfoFn = HRESULT(WINAPI*)(HWND, DWM_TIMING_INFO*);
    static GetTimingInfoFn getTimingInfo = []() -> GetTimingInfoFn {
        HMODULE dwm = loadSystemDll(L"dwmapi.dll");
        return dwm ? (GetTimingInfoFn)(void*)GetProcAddress(dwm, "DwmGetCompositionTimingInfo") : nullptr;
    }();
    HWND root = h ? GetAncestor(h, GA_ROOT) : nullptr;
    if (getTimingInfo && root) {
        DWM_TIMING_INFO timing{};
        timing.cbSize = sizeof timing;
        if (SUCCEEDED(getTimingInfo(root, &timing)) && timing.rateRefresh.uiNumerator && timing.rateRefresh.uiDenominator) {
            double hz = (double)timing.rateRefresh.uiNumerator / (double)timing.rateRefresh.uiDenominator;
            if (std::isfinite(hz) && hz >= 1.0 && hz <= 1000.0) return hz;
        }
    }

    MONITORINFOEXW mi{};
    mi.cbSize = sizeof mi;
    HMONITOR mon = MonitorFromWindow(root ? root : h, MONITOR_DEFAULTTONEAREST);
    double hz = 0.0;
    if (mon && GetMonitorInfoW(mon, (MONITORINFO*)&mi)) {
        DEVMODEW dm{};
        dm.dmSize = sizeof dm;
        if (EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm)) hz = (double)dm.dmDisplayFrequency;
    }
    if (!std::isfinite(hz) || hz < 1.0 || hz > 1000.0) hz = 60.0;
    return hz;
}

static int animationFrameMs(double hz) {
    // No 30–142 Hz clamp: use the detected rate for low refresh panels as well
    // as high-refresh displays.  One millisecond is the timer's practical floor.
    return std::clamp((int)std::lround(1000.0 / hz), 1, 1000);
}

// Tab-strip scrolling follows the current output's refresh cadence. The rate is
// sampled when scrolling starts and re-read on display changes. Clicking a tab
// switches immediately; normal window animations remain owned by Windows/DWM.
static int tabFrameMs(HWND h) {
    double hz = displayRefreshHz(h);
    int frameMs = animationFrameMs(hz);
    if (std::abs(hz - s_animationHz) >= 0.05) {
        s_animationHz = hz;
        logf(L"tab scroll: %.3f Hz display, %d ms target frame", hz, frameMs);
    }
    return frameMs;
}

static void retimeActiveTabScroll() {
    if (s_tabAnimHwnd) {
        if (!SetTimer(g.main, TIMER_TABS, (UINT)tabFrameMs(s_tabAnimHwnd), nullptr)) {
            tabScrollStop();
            s_scroll = s_scrollTarget;
            InvalidateRect(g.tabs, nullptr, FALSE);
        }
    }
    if (s_tabSwitchStart) {
        if (!SetTimer(g.main, TIMER_TAB_SWITCH, (UINT)tabFrameMs(g.tabs), nullptr)) {
            cancelTabSwitchMotion();
            invalidateTabs();
        }
    }
}

// Windows may deliver a wheel message to the focused Scintilla child even when
// the pointer is over the tab strip. Route those events to the tabs based on the
// screen coordinates carried by WM_MOUSEWHEEL/WM_MOUSEHWHEEL.
static bool forwardWheelToTabStrip(HWND source, UINT message, WPARAM w, LPARAM l) {
    if (!g.tabs || source == g.tabs || (message != WM_MOUSEWHEEL && message != WM_MOUSEHWHEEL)) return false;
    POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
    RECT tabsRect{};
    if (!GetWindowRect(g.tabs, &tabsRect) || !PtInRect(&tabsRect, p)) return false;
    SendMessageW(g.tabs, message, w, l);
    return true;
}

static HWND s_gutterSelectionView = nullptr;

static bool isNumberMarginPoint(HWND h, LPARAM l) {
    if (!h || !g.lineNumbers) return false;
    const int x = GET_X_LPARAM(l);
    const int marginLeft = (int)S(h, sc::GETMARGINLEFT);
    const int numberWidth = (int)S(h, sc::GETMARGINWIDTHN, 0);
    return x >= 0 && x < marginLeft + numberWidth;
}

static void settleGutterSelection(HWND h) {
    const long long anchor = S(h, sc::GETANCHOR);
    const long long caret = S(h, sc::GETCURRENTPOS);
    if (caret <= anchor) return; // Upward drags already leave the caret on the selected line.

    long long lastLine = S(h, sc::LINEFROMPOSITION, caret);
    const long long lineStart = S(h, sc::POSITIONFROMLINE, lastLine);
    if (lastLine > 0 && caret == lineStart) --lastLine; // Scintilla includes the following line boundary.
    const long long lineEnd = S(h, sc::GETLINEENDPOSITION, lastLine);
    if (lineEnd > anchor) {
        // Keep the range on the selected rows and put the active caret on the
        // final selected row instead of at column 1 of the following row.
        S(h, sc::SETSEL, anchor, lineEnd);
    } else if (lineEnd == anchor) {
        // A selected blank row has no text to use as its end point; retain its
        // line break while leaving the caret on the blank row itself.
        S(h, sc::SETSEL, caret, anchor);
    }
}

static LRESULT CALLBACK SciSubclass(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (forwardWheelToTabStrip(h, m, w, l)) return 0;
    // Scintilla must not paint its class background when the editor is resized:
    // that flash is what made a size drag flicker on a dark theme.
    if (m == WM_ERASEBKGND) return 1;
    if (m == WM_SETCURSOR && frameResizeCursor()) return TRUE;
    // The editor covers most of the window, including the middle of every edge;
    // hand the edge band back to the frame so the resize arrows work there too.
    if (m == WM_NCHITTEST && inResizeBand(l)) return HTTRANSPARENT;
    // Alt+F / Alt+E / Alt+V / Alt+S belong to the frame that owns the menu bar,
    // but the keys arrive in the focused editor window, so hand them over.
    if ((m == WM_SYSKEYDOWN || m == WM_SYSCHAR) && (l & (1 << 29))) {
        SendMessageW(g.main, m, w, l);
        return 0;
    }
    if (m == WM_CONTEXTMENU) {
        for (auto& d : g.docs)
            if (d->hwnd == h) {
                showEditorMenu(*d);
                return 0;
            }
        return 0;
    }
    if (m == WM_LBUTTONDOWN && isNumberMarginPoint(h, l)) {
        s_gutterSelectionView = h;
        SetFocus(h);
        return CallWindowProcW(g_sciOldProc, h, m, w, l);
    }
    if (m == WM_LBUTTONUP && s_gutterSelectionView == h) {
        LRESULT result = CallWindowProcW(g_sciOldProc, h, m, w, l);
        settleGutterSelection(h);
        SetFocus(h);
        s_gutterSelectionView = nullptr;
        return result;
    }
    if (m == WM_CAPTURECHANGED && s_gutterSelectionView == h)
        s_gutterSelectionView = nullptr;
    return CallWindowProcW(g_sciOldProc, h, m, w, l);
}

static void autoIndent(Doc& d) {
    HWND h = d.hwnd;
    long long pos = S(h, sc::GETCURRENTPOS);
    long long line = S(h, sc::LINEFROMPOSITION, pos);
    if (line <= 0) return;
    long long ind = S(h, sc::GETLINEINDENTATION, line - 1);
    if (ind > 0) {
        S(h, sc::SETLINEINDENTATION, line, ind);
        long long np = S(h, sc::GETLINEINDENTPOS, line);
        S(h, sc::SETSEL, np, np);
    }
}

static std::wstring uriToPath(const char* u) {
    std::string s = u ? u : "";
    if (s.rfind("file:///", 0) == 0) {
        s = s.substr(8);
        std::string o;
        for (size_t i = 0; i < s.size(); ++i) {
            if (s[i] == '%' && i + 2 < s.size()) { o += (char)strtol(s.substr(i + 1, 2).c_str(), nullptr, 16); i += 2; }
            else o += (s[i] == '/' ? '\\' : s[i]);
        }
        s = o;
    }
    return toWide(s);
}

static DWORD s_uiTick = 0;   // last coalesced status/gutter rebuild during a scroll

static LRESULT CALLBACK MainProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_MOUSEWHEEL: case WM_MOUSEHWHEEL:
        if (forwardWheelToTabStrip(h, m, w, l)) return 0;
        break;
    case WM_MOVE:
        // A restored window can cross onto a monitor with another refresh rate
        // without a DPI transition. Retarget any in-flight animation at once.
        retimeActiveTabScroll();
        break;
    case WM_SIZE:
        if (w == SIZE_MINIMIZED) return 0;   // panes keep their size while hidden
        // Resize drags update several child windows at once. Ask Windows to
        // compose the subtree as one buffered frame for the duration of that
        // drag, preventing the title and status bars from flashing separately.
        if (s_sizing) setResizeComposition(true);
        updateLegacySquareRegion(h, !s_sizing);
        layout();
        return 0;
    case WM_ENTERSIZEMOVE: s_sizing = true; return 0;
    case WM_EXITSIZEMOVE:
        // Drag finished: settle the tab strip and repaint every pane once
        // instead of relaying it out on each mouse move.
        s_sizing = false;
        layout();
        setResizeComposition(false);
        return 0;
    case WM_ERASEBKGND: return 1;
    case WM_SETCURSOR: if (frameResizeCursor()) return TRUE; break;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc;
        GetClientRect(h, &rc);
        if (rc.right > 0 && rc.bottom > 0) {
            HBRUSH bg = CreateSolidBrush(g.theme.uiBg);
            FillRect(dc, &rc, bg);
            DeleteObject(bg);
        }
        EndPaint(h, &ps);
        return 0;
    }
    case WM_NCPAINT:
        // The client area covers the whole window, so there is no non-client
        // frame to paint.  Letting DefWindowProc draw one put a grey classic
        // frame (dark outer line + light inner band of a few pixels) inside the
        // app on every theme - that was the light border around the window.
        return 0;
    case WM_NCACTIVATE:
        // Same reason: suppress the default frame repaint on activation.
        return TRUE;
    case WM_NCCALCSIZE:
        // Keep the frameless design for restored windows. Windows chooses the
        // maximized outer bounds; map the custom client to that monitor's work
        // area so invisible resize borders cannot push content past its edge.
        // The monitor work area is live and accounts for taskbars and rotation.
        if (w) {
            auto* nc = (NCCALCSIZE_PARAMS*)l;
            if (nc && ((GetWindowLongPtrW(h, GWL_STYLE) & WS_MAXIMIZE) || IsZoomed(h))) {
                HMONITOR mon = MonitorFromRect(&nc->rgrc[0], MONITOR_DEFAULTTONEAREST);
                MONITORINFO mi{};
                mi.cbSize = sizeof mi;
                if (mon && GetMonitorInfoW(mon, &mi)) nc->rgrc[0] = mi.rcWork;
            }
            return 0;
        }
        break;
    case WM_NCHITTEST: {
        POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        int band = frameBand();
        if (!IsZoomed(h)) {
            RECT wr{};
            GetWindowRect(h, &wr);
            int b = resizeGrab();
            bool lf = p.x < wr.left + b, rt = p.x >= wr.right - b;
            bool tp = p.y < wr.top + b, bt = p.y >= wr.bottom - b;
            if (tp && lf) return HTTOPLEFT;
            if (tp && rt) return HTTOPRIGHT;
            if (bt && lf) return HTBOTTOMLEFT;
            if (bt && rt) return HTBOTTOMRIGHT;
            if (tp) return HTTOP;
            if (bt) return HTBOTTOM;
            if (lf) return HTLEFT;
            if (rt) return HTRIGHT;
        }
        POINT c = p;
        ScreenToClient(h, &c);
        // The caption is a child inside the frame band, so its own coordinates
        // start at the band - the same offset the buttons are drawn with.
        c.x -= band;
        c.y -= band;
        if (c.y >= 0 && c.y < titleH()) return titleButtonAt(c) >= 0 ? HTCLIENT : HTCAPTION;
        return HTCLIENT;
    }
    case WM_MOUSEMOVE: {
        POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        int band = frameBand();
        p.x -= band;
        p.y -= band;
        int hot = (p.y >= 0 && p.y < titleH()) ? titleButtonAt(p) : -1;
        if (hot != s_titleHot) {
            s_titleHot = hot;
            invalidateTitle();
        }
        TRACKMOUSEEVENT te{sizeof te, TME_LEAVE, h, 0};
        TrackMouseEvent(&te);
        return 0;
    }
    case WM_MOUSELEAVE:
        if (s_titleHot != -1) {
            s_titleHot = -1;
            invalidateTitle();
        }
        return 0;
    case WM_LBUTTONDOWN: {
        POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        int band = frameBand();
        p.x -= band;
        p.y -= band;
        if (p.y >= 0 && p.y < titleH()) {
            int b = titleButtonAt(p);
            if (b == 0) SendMessageW(h, WM_SYSCOMMAND, SC_MINIMIZE, 0);
            else if (b == 1) SendMessageW(h, WM_SYSCOMMAND, IsZoomed(h) ? SC_RESTORE : SC_MAXIMIZE, 0);
            else if (b == 2) PostMessageW(h, WM_CLOSE, 0, 0);
            if (b >= 0) return 0;
        }
        break;
    }
    case WM_DPICHANGED: {
        logf(L"dpi change: %d -> %d", g.dpi, HIWORD(w));
        // Per-monitor v2: Windows suggests the rect that keeps the window's
        // logical size on the new monitor.  Everything measured with D() has to
        // be rebuilt from the new g.dpi afterwards - fonts, tab strip, status
        // bar, frame band and the Scintilla margins.
        g.dpi = HIWORD(w);
        recreateUiFonts();
        for (auto& d : g.docs) SendMessageW(d->hwnd, WM_DPICHANGED, w, l);
        RECT* pr = (RECT*)l;
        // Windows owns maximized placement. For restored windows, use its
        // suggested rectangle so moving between monitors preserves logical size.
        if (!IsZoomed(h))
            SetWindowPos(h, nullptr, pr->left, pr->top, pr->right - pr->left, pr->bottom - pr->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
        restyleAll();
        layout();
        RedrawWindow(h, nullptr, nullptr, RDW_FRAME | RDW_INVALIDATE | RDW_ALLCHILDREN);
        invalidateTabs();
        invalidateTitle();
        InvalidateRect(g_menubar, nullptr, TRUE);
        InvalidateRect(g.status, nullptr, TRUE);
        retimeActiveTabScroll();
        return 0;
    }
    case WM_ACTIVATE:
        if (LOWORD(w) != WA_INACTIVE) {
            if (Doc* d = cur()) SetFocus(d->hwnd);
            darkTitle(h);  // keep the caption in sync with the active theme
        }
        return 0;
    case WM_SETFOCUS: if (Doc* d = cur()) SetFocus(d->hwnd); return 0;
    case WM_INITMENUPOPUP: updateMenus(); return 0;
    case WM_COMMAND:
        if (l && HIWORD(w) != 0) return 0;
        onCommand(LOWORD(w));
        return 0;
    case WM_NOTIFY: {
        auto* n = (SciNotify*)l;
        Doc* d = nullptr;
        for (auto& x : g.docs) if (x->hwnd == n->nmhdr.hwndFrom) d = x.get();
        if (!d) return 0;
        switch (n->nmhdr.code) {
        case sc::N_UPDATEUI:
            if (d == cur()) {
                // SCN_UPDATEUI arrives for every scroll frame - and again after
                // every repaint it triggers.  Rebuilding the status line, the
                // gutter, the markdown styles and the function markers on each
                // one of those kept the UI thread busy for the whole glide, so
                // the animation could never hold a frame: that was the stutter.
                // Content and caret changes are still handled immediately;
                // pure scrolling is coalesced and settled when it stops.
                bool contentChanged = (n->updated & 1) != 0;
                bool selChanged = (n->updated & 2) != 0;
                DWORD now = GetTickCount();
                if (contentChanged || selChanged) {
                    updateStatus();
                    updateGutter(*d);
                    if (isMarkdown(*d)) styleMarkdown(*d);
                    else highlightFuncs(*d);
                    s_uiTick = now;
                } else if (now - s_uiTick >= 100) {
                    s_uiTick = now;
                    updateStatus();
                    updateGutter(*d);
                    if (isMarkdown(*d)) styleMarkdown(*d);
                }
            }
            break;
        case sc::N_SAVEPOINTREACHED: case sc::N_SAVEPOINTLEFT: updateTitle(); invalidateTabs(); break;
        case sc::N_CHARADDED:
            if (n->ch == '\n' || (n->ch == '\r' && S(d->hwnd, sc::GETEOLMODE) == sc::EOL_CR)) autoIndent(*d);
            else {
                autoPair(*d, n->ch);
            }
            // Look for a language once the user pauses typing in a plain file.
            if (!d->lang && g.detectLang) SetTimer(g.main, TIMER_DETECT, 900, nullptr);
            break;
        case sc::N_MODIFIED:
            if (n->modificationType & 3) {   // insert/delete: block structure may change
                long long chLine = S(d->hwnd, sc::LINEFROMPOSITION, (long long)n->position);
                if (chLine < 0) chLine = 0;
                if (chLine < d->mdDirty) d->mdDirty = chLine;
            }
            break;
        case sc::N_URIDROPPED: { std::wstring p = uriToPath(n->text); if (!p.empty()) openFile(p); break; }
        }
        return 0;
    }
    case WM_TIMER:
        if (w == TIMER_TABS) {
            tabScrollTick();
            return 0;
        }
        if (w == TIMER_TAB_SWITCH) {
            tabSwitchMotionTick();
            return 0;
        }
        if (w == TIMER_DETECT) {
            KillTimer(h, TIMER_DETECT);
            if (Doc* d = cur()) if (!d->lang) autoDetect(*d);
            return 0;
        }
        if (w == TIMER_CRASH_TEST) {
            // --crash-test: prove crash reporting works, end to end.
            KillTimer(h, TIMER_CRASH_TEST);
            crumb(L"crash test (--crash-test)");
            logf(L"crash test: raising a test access violation");
            RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
            return 0;
        }
        break;
    case WM_APP + 1: {
        auto* v = (std::vector<std::wstring>*)l;
        for (auto& f : *v) if (!(GetFileAttributesW(f.c_str()) & FILE_ATTRIBUTE_DIRECTORY)) openFile(f);
        delete v;
        return 0;
    }
    case WM_DROPFILES: {
        HDROP hd = (HDROP)w;
        UINT n = DragQueryFileW(hd, 0xFFFFFFFF, nullptr, 0);
        for (UINT i = 0; i < n; ++i) {
            wchar_t p[MAX_PATH * 2];
            DragQueryFileW(hd, i, p, MAX_PATH * 2);
            if (!(GetFileAttributesW(p) & FILE_ATTRIBUTE_DIRECTORY)) openFile(p);
        }
        DragFinish(hd);
        return 0;
    }
    case WM_GETMINMAXINFO: {
        // Keep Windows' native maximized position and size. MINMAXINFO's default
        // maximized values are adjusted by Windows for secondary monitors; writing
        // coordinates from one monitor here can break other monitor layouts.
        // Only cap the normal minimum size on compact or portrait work areas.
        auto* mm = (MINMAXINFO*)l;
        HMONITOR mon = MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{};
        mi.cbSize = sizeof mi;
        LONG minTrackW = D(420), minTrackH = D(280);
        if (mon && GetMonitorInfoW(mon, &mi)) {
            const LONG workW = std::max<LONG>(1, mi.rcWork.right - mi.rcWork.left);
            const LONG workH = std::max<LONG>(1, mi.rcWork.bottom - mi.rcWork.top);
            minTrackW = std::min(minTrackW, workW);
            minTrackH = std::min(minTrackH, workH);
        }
        // Values are physical pixels under PMv2.
        mm->ptMinTrackSize.x = minTrackW;
        mm->ptMinTrackSize.y = minTrackH;
        return 0;
    }
    case WM_DISPLAYCHANGE:
        retimeActiveTabScroll();
        break;
    case WM_SETTINGCHANGE:
        if (g.themeId == 2 && l && wcscmp((const wchar_t*)l, L"ImmersiveColorSet") == 0) applyTheme();
        break;
    case WM_SYSCHAR: case WM_SYSKEYDOWN: {
        int idx = -1;
        if (w == 'F') idx = 0; else if (w == 'E') idx = 1; else if (w == 'V') idx = 2; else if (w == 'S') idx = 3;
        if (idx >= 0 && (l & (1 << 29))) { if (m == WM_SYSKEYDOWN) openMenuIndex(idx); return 0; }
        break;
    }
    case WM_CLOSE: {
        for (int i = 0; i < (int)g.docs.size(); ++i) {
            if (!isModified(*g.docs[i])) continue;
            activate(i);
            int r = askSave(docName(*g.docs[i]));
            if (r == IDCANCEL) return 0;
            if (r == IDYES && !saveDoc(i, false)) return 0;
        }
        saveSettings();
        DestroyWindow(h);
        return 0;
    }
    case WM_DESTROY:
        tabScrollStop();
        cancelTabSwitchMotion();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

// ----------------------------------------------------------------------------
//  Application icon loaded from the multi-resolution ICO resource
// ----------------------------------------------------------------------------
static HICON loadAppIcon(int size) {
    return (HICON)LoadImageW(g.inst, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON,
                             size, size, LR_DEFAULTCOLOR);
}

static void registerOpenWith(bool reg) {
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring name = baseName(exe);
    std::wstring base = L"Software\\Classes\\Applications\\" + name;
    if (!reg) {
        RegDeleteTreeW(HKEY_CURRENT_USER, base.c_str());
        MessageBoxW(nullptr, L"Open-with entry removed.", L"Notepad", MB_OK);
        return;
    }
    std::wstring cmd = L"\"" + std::wstring(exe) + L"\" \"%1\"";
    RegSetKeyValueW(HKEY_CURRENT_USER, (base + L"\\shell\\open\\command").c_str(), nullptr, REG_SZ, cmd.c_str(), (DWORD)((cmd.size() + 1) * 2));
    std::wstring fn = L"Notepad";
    RegSetKeyValueW(HKEY_CURRENT_USER, base.c_str(), L"FriendlyAppName", REG_SZ, fn.c_str(), (DWORD)((fn.size() + 1) * 2));
    std::vector<std::wstring> exts = {L"txt", L"log", L"ini", L"cfg", L"conf"};
    for (auto& l : langs()) {
        std::wstring s = l.exts, tok;
        for (wchar_t c : s + L" ") { if (c == L' ') { if (!tok.empty()) exts.push_back(tok); tok.clear(); } else tok += c; }
    }
    for (auto& e : exts)
        RegSetKeyValueW(HKEY_CURRENT_USER, (base + L"\\SupportedTypes").c_str(), (L"." + e).c_str(), REG_SZ, L"", 2);
    MessageBoxW(nullptr, L"Registered as an \"Open with\" option for supported file types.\nYour existing default apps were not changed.\nTo make it the default, use Windows Settings > Apps > Default apps.",
                L"Notepad", MB_OK | MB_ICONINFORMATION);
}

// ----------------------------------------------------------------------------
//  Per-monitor DPI
// ----------------------------------------------------------------------------
static void enableDpiAwareness() {
    HMODULE user = GetModuleHandleW(L"user32.dll");
    if (user) {
        auto ctx = (BOOL(WINAPI*)(HANDLE))(void*)GetProcAddress(user, "SetProcessDpiAwarenessContext");
        // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 = (HANDLE)-4
        if (ctx && ctx((HANDLE)(intptr_t)-4)) return;
    }
    SetProcessDPIAware();
}

static int windowDpi(HWND h) {
    HMODULE user = GetModuleHandleW(L"user32.dll");
    if (user) {
        auto fn = (UINT(WINAPI*)(HWND))(void*)GetProcAddress(user, "GetDpiForWindow");
        if (fn && h) {
            UINT d = fn(h);
            if (d) return (int)d;
        }
    }
    HDC dc = GetDC(nullptr);
    int d = GetDeviceCaps(dc, LOGPIXELSX);
    ReleaseDC(nullptr, dc);
    return d ? d : 96;
}

static void recreateUiFonts() {
    if (g.uiFont) DeleteObject(g.uiFont);
    if (g.badgeFont) DeleteObject(g.badgeFont);
    g.uiFont = CreateFontW(-MulDiv(9, g.dpi, 72), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY,
                           0, L"Segoe UI");
    g.badgeFont = CreateFontW(-D(8), 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
}

// ----------------------------------------------------------------------------
//  Saved window placement across displays and scale factors
// ----------------------------------------------------------------------------
// DPI of the monitor a point lands on before the main window exists. Use a
// temporary hidden top-level window so GetDpiForWindow reports the actual
// per-monitor DPI; GetDpiForMonitor is not supported on a per-monitor-aware
// calling thread.
static int dpiAtPoint(POINT p) {
    HMODULE user = GetModuleHandleW(L"user32.dll");
    auto getDpi = user ? (UINT(WINAPI*)(HWND))(void*)GetProcAddress(user, "GetDpiForWindow") : nullptr;
    if (getDpi) {
        HWND probe = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, p.x, p.y, 1, 1,
                                     nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (probe) {
            UINT dpi = getDpi(probe);
            DestroyWindow(probe);
            if (dpi) return (int)dpi;
        }
    }
    return g.dpi;
}

struct StartRect { int x, y, w, h; };

// The rectangle is stored in pixels, so a window closed on a 125% display used
// to reopen 25% larger on a 100% one (and smaller on a 150% one).  It is scaled
// from the DPI it was saved at, kept at a usable minimum, and pulled back onto
// a monitor: unplugging the display it was last closed on left the window
// completely off-screen and unreachable.
static StartRect restoreWindowRect() {
    int l = getIniInt(L"win", L"l", CW_USEDEFAULT), t = getIniInt(L"win", L"t", CW_USEDEFAULT);
    int r = getIniInt(L"win", L"r", 0), b = getIniInt(L"win", L"b", 0);
    if (l == CW_USEDEFAULT || r <= l || b <= t) return StartRect{CW_USEDEFAULT, CW_USEDEFAULT, D(1000), D(700)};
    int w = r - l, h = b - t;
    int target = dpiAtPoint(POINT{l + w / 2, t + h / 2});
    int savedDpi = getIniInt(L"win", L"dpi", target);
    if (savedDpi >= 72 && savedDpi <= 480 && savedDpi != target) {
        w = MulDiv(w, target, savedDpi);
        h = MulDiv(h, target, savedDpi);
    }
    auto S = [&](int v) { return MulDiv(v, target, 96); };
    w = std::max(w, S(420));
    h = std::max(h, S(280));
    RECT rc{l, t, l + w, t + h};
    HMONITOR mon = MonitorFromRect(&rc, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof mi;
    logf(L"start rect: %d,%d %dx%d (saved dpi %d, monitor dpi %d)", l, t, w, h, savedDpi, target);
    if (mon && GetMonitorInfoW(mon, &mi)) {
        const RECT& wa = mi.rcWork;
        w = std::min(w, (int)(wa.right - wa.left));
        h = std::min(h, (int)(wa.bottom - wa.top));
        l = std::clamp(l, (int)wa.left, (int)std::max(wa.left, wa.right - w));
        t = std::clamp(t, (int)wa.top, (int)std::max(wa.top, wa.bottom - h));
    }
    return StartRect{l, t, w, h};
}

// ----------------------------------------------------------------------------
//  Entry point
// ----------------------------------------------------------------------------
int WINAPI wWinMain(HINSTANCE hi, HINSTANCE, PWSTR, int nShow) {
    g.inst = hi;
    OleInitialize(nullptr);
    enableDpiAwareness();
    g.dpi = windowDpi(nullptr);

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::wstring> args, files;
    bool crashTest = false;
    for (int i = 1; i < argc; ++i) args.push_back(argv[i]);
    LocalFree(argv);
    if (!args.empty() && (args[0] == L"--register" || args[0] == L"--unregister")) {
        registerOpenWith(args[0] == L"--register");
        return 0;
    }
    for (auto& a : args) {
        if (a == L"--gpu" || a == L"--no-gpu") { /* legacy text-rendering switches; GDI is fixed */ }
        else if (a == L"--crash-test") crashTest = true;
        else if (a == L"--gpu=high") g.gpuMode = 2;
        else if (a == L"--gpu=default") g.gpuMode = 3;
        else if (a == L"--gpu=power") g.gpuMode = 1;
        else files.push_back(a);
    }

    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring dir = std::filesystem::path(exe).parent_path().wstring();
    SetDllDirectoryW(dir.c_str());
    const std::wstring sciPath = dir + L"\\Scintilla.dll";
    const std::wstring lexPath = dir + L"\\Lexilla.dll";
    HMODULE sci = LoadLibraryW(sciPath.c_str());
    DWORD sciError = sci ? ERROR_SUCCESS : GetLastError();
    HMODULE lex = LoadLibraryW(lexPath.c_str());
    DWORD lexError = lex ? ERROR_SUCCESS : GetLastError();
    if (!sci || !lex) {
        std::wstring detail = L"Could not load the editor components from:\n" + dir + L"\n\n";
        if (!sci) detail += L"Scintilla.dll: " + lastErr(sciError) + L" (error " + std::to_wstring(sciError) + L")\n";
        if (!lex) detail += L"Lexilla.dll: " + lastErr(lexError) + L" (error " + std::to_wstring(lexError) + L")\n";
        detail += L"\nKeep both component DLLs and these 64-bit MinGW runtime DLLs beside the EXE:\n"
                  L"libstdc++-6.dll, libgcc_s_seh-1.dll and libwinpthread-1.dll.\n"
                  L"All files must have matching 64-bit builds.";
        MessageBoxW(nullptr, detail.c_str(), L"Notepad", MB_OK | MB_ICONERROR);
        return 1;
    }
    g.createLexer = (FnCreateLexer)(void*)GetProcAddress(lex, "CreateLexer");
    if (!g.createLexer) g.createLexer = (FnCreateLexer)(void*)GetProcAddress(lex, "_CreateLexer@4");
    WNDCLASSEXW probe{};
    probe.cbSize = sizeof probe;
    if (!GetClassInfoExW(hi, L"Scintilla", &probe) && !GetClassInfoExW(sci, L"Scintilla", &probe)) {
        auto reg = (BOOL(__cdecl*)(HINSTANCE))(void*)GetProcAddress(sci, "Scintilla_RegisterClasses");
        if (reg) reg(sci);
    }

    wchar_t appdata[MAX_PATH];
    GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH);
    std::wstring sdir = std::wstring(appdata) + L"\\SimpleNotepad";
    CreateDirectoryW(sdir.c_str(), nullptr);
    g.settings = sdir + L"\\settings.ini";
    // Diagnostics come up before settings and windows, so an early failure is
    // reported too.  The log lives beside settings.ini.
    std::wstring ldir = sdir + L"\\logs";
    CreateDirectoryW(ldir.c_str(), nullptr);
    diagBegin(ldir);
    logf(L"modules: Scintilla.dll=%s, Lexilla.dll=%s", sci ? L"loaded" : L"missing", lex ? L"loaded" : L"missing");
    logf(L"text path: GDI on CPU; window animation frames are composed by DWM");
    setGpuPreference(g.gpuMode);
    logGpuAdapters();
    loadSettings();

    recreateUiFonts();
    // Keep the full-resolution handle: Windows and our custom title bar scale
    // it down per surface/DPI, avoiding a 16 px source icon on high-DPI screens.
    g.iconBig = loadAppIcon(256);
    g.iconSmall = loadAppIcon(256);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof wc;
    wc.hInstance = hi;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpfnWndProc = MainProc;
    wc.lpszClassName = L"SNMain";
    wc.hIcon = g.iconBig;
    wc.hIconSm = g.iconSmall;
    RegisterClassExW(&wc);
    WNDCLASSEXW tc{};
    tc.cbSize = sizeof tc;
    tc.hInstance = hi; tc.hCursor = wc.hCursor; tc.lpfnWndProc = TabProc; tc.lpszClassName = L"SNTabs";
    RegisterClassExW(&tc);
    WNDCLASSEXW sc2{};
    sc2.cbSize = sizeof sc2;
    sc2.hInstance = hi; sc2.hCursor = wc.hCursor; sc2.lpfnWndProc = StatusProc; sc2.lpszClassName = L"SNStatus";
    RegisterClassExW(&sc2);
    WNDCLASSEXW fc{};
    fc.cbSize = sizeof fc;
    fc.hInstance = hi; fc.hCursor = wc.hCursor; fc.lpfnWndProc = FindProc; fc.lpszClassName = L"SNFind"; fc.hIcon = g.iconSmall;
    RegisterClassExW(&fc);
    WNDCLASSEXW mc{};
    mc.cbSize = sizeof mc;
    mc.hInstance = hi; mc.hCursor = wc.hCursor; mc.lpfnWndProc = MsgProc; mc.lpszClassName = L"SNMsg"; mc.hIcon = g.iconSmall;
    RegisterClassExW(&mc);
    WNDCLASSEXW bc{};
    bc.cbSize = sizeof bc;
    bc.hInstance = hi; bc.hCursor = wc.hCursor; bc.lpfnWndProc = MenuBarProc; bc.lpszClassName = L"SNMenuBar";
    RegisterClassExW(&bc);
    WNDCLASSEXW tbc{};
    tbc.cbSize = sizeof tbc;
    tbc.hInstance = hi; tbc.hCursor = wc.hCursor; tbc.lpfnWndProc = TitleProc; tbc.lpszClassName = L"SNTitle";
    RegisterClassExW(&tbc);

    g.dark = false;
    g.brUi = CreateSolidBrush(g.theme.uiBg);   // temporary until applyTheme()
    g.menu = buildMenu();

    StartRect sr = restoreWindowRect();
    // Keep the standard caption style bit even though WM_NCCALCSIZE makes the
    // whole window client-drawn. Windows needs a regular overlapped caption
    // window to apply its normal minimize/restore transition to our custom bar.
    g.main = CreateWindowExW(WS_EX_ACCEPTFILES | WS_EX_APPWINDOW, L"SNMain", L"Notepad",
                             WS_CAPTION | WS_THICKFRAME | WS_CLIPCHILDREN | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX,
                             sr.x, sr.y, sr.w, sr.h, nullptr, nullptr, hi, nullptr);
    g.dpi = windowDpi(g.main);
    applyWindowCorners(g.main);
    recreateUiFonts();
    g_title = CreateWindowExW(WS_EX_TRANSPARENT, L"SNTitle", L"", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10,
                              g.main, nullptr, hi, nullptr);
    g_menubar = CreateWindowExW(0, L"SNMenuBar", L"", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, g.main, nullptr, hi, nullptr);
    g.tabs = CreateWindowExW(0, L"SNTabs", L"", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, g.main, nullptr, hi, nullptr);
    g.status = CreateWindowExW(0, L"SNStatus", L"", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, g.main, nullptr, hi, nullptr);
    layout();
    applyTheme();

    ACCEL acc[] = {
        {FVIRTKEY | FCONTROL, 'N', IDM_NEW}, {FVIRTKEY | FCONTROL, 'O', IDM_OPEN}, {FVIRTKEY | FCONTROL, 'S', IDM_SAVE},
        {FVIRTKEY | FCONTROL | FSHIFT, 'S', IDM_SAVEAS}, {FVIRTKEY | FCONTROL, 'W', IDM_CLOSE},
        {FVIRTKEY | FCONTROL, 'Z', IDM_UNDO}, {FVIRTKEY | FCONTROL, 'Y', IDM_REDO}, {FVIRTKEY | FCONTROL, 'X', IDM_CUT},
        {FVIRTKEY | FCONTROL, 'C', IDM_COPY}, {FVIRTKEY | FCONTROL, 'V', IDM_PASTE}, {FVIRTKEY | FCONTROL, 'A', IDM_SELALL},
        {FVIRTKEY | FCONTROL | FSHIFT, 'V', IDM_PASTEPLAIN},
        {FVIRTKEY | FCONTROL, 'F', IDM_FIND}, {FVIRTKEY | FCONTROL, 'H', IDM_REPLACE},
        {FVIRTKEY, VK_F3, IDM_FINDNEXT}, {FVIRTKEY | FSHIFT, VK_F3, IDM_FINDPREV},
        {FVIRTKEY | FCONTROL, VK_OEM_PLUS, IDM_ZOOMIN}, {FVIRTKEY | FCONTROL, VK_ADD, IDM_ZOOMIN},
        {FVIRTKEY | FCONTROL, VK_OEM_MINUS, IDM_ZOOMOUT}, {FVIRTKEY | FCONTROL, VK_SUBTRACT, IDM_ZOOMOUT},
        {FVIRTKEY | FCONTROL, '0', IDM_ZOOMRESET}, {FVIRTKEY | FCONTROL, VK_NUMPAD0, IDM_ZOOMRESET},
        {FVIRTKEY | FCONTROL, VK_TAB, IDM_NEXTTAB}, {FVIRTKEY | FCONTROL | FSHIFT, VK_TAB, IDM_PREVTAB}};
    g.accel = CreateAcceleratorTableW(acc, (int)(sizeof acc / sizeof acc[0]));

    if (getIniInt(L"win", L"max", 0)) nShow = SW_SHOWMAXIMIZED;
    ShowWindow(g.main, nShow);
    UpdateWindow(g.main);
    logf(L"window shown: theme=%d dpi=%d", g.themeId, g.dpi);
    if (crashTest) SetTimer(g.main, TIMER_CRASH_TEST, 1500, nullptr);

    if (!files.empty()) {
        for (auto& a : files) openFile(a);
    } else {
        int n = getIniInt(L"session", L"count", 0);
        for (int i = 0; i < n; ++i) {
            std::wstring p = getIni(L"session", (L"p" + std::to_wstring(i)).c_str());
            if (!p.empty() && GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES) openFile(p);
        }
        int act = getIniInt(L"session", L"active", 0);
        if (!g.docs.empty() && act >= 0 && act < (int)g.docs.size()) activate(act);
    }
    if (g.docs.empty()) newDoc();

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        bool inFind = g.findDlg && (msg.hwnd == g.findDlg || IsChild(g.findDlg, msg.hwnd));
        if (inFind) {
            if (IsDialogMessageW(g.findDlg, &msg)) continue;
        } else if (TranslateAcceleratorW(g.main, g.accel, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    logf(L"---- clean exit");
    return (int)msg.wParam;
}
