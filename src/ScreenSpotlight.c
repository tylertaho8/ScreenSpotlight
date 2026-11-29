/*
 * ScreenSpotlight - Lightweight Windows Screen Presentation Spotlight & Highlighter
 *
 * Features:
 * - Smart Right-Click vs Drag: click (< 10px) transparently replays native right-click menu;
 *   drag (>= 10px) suppresses context menu and renders live presentation highlight.
 * - Dual Mask Modes:
 *     1) Spotlight (Dim Surroundings): 40% dark translucent mask outside selection + clear cutout
 *     2) Frame Only (No Dim): fully transparent background with vivid highlight outline only
 * - Shapes: Rectangle, Rounded Rectangle, Ellipse, Circle (smooth SDF anti-aliasing)
 * - Customizable Color (6 presets + native Windows color picker) & Border Width (4 presets + custom 1-32px dialog)
 * - Linger & Smooth GPU-Composited Fade-Out after release (0s / 0.8s / 1.5s / 3.0s)
 * - Multi-language UI (Auto System Locale / Simplified Chinese / English), persisted in ScreenSpotlight.ini
 * - Multi-monitor VirtualScreen + Per-Monitor DPI Aware v2 + NonRudeHWND/1px inset (prevents Win11 DND trigger)
 */

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif

#include <windows.h>
#include <shellapi.h>
#include <commdlg.h>
#include <stdint.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

/* ============================================================================
 * Core Constants & Defaults
 * ============================================================================ */
#define DRAG_THRESHOLD_PX      10
#define MASK_COLOR_ARGB        0x66000000u  /* 40% translucent black (0x66/255) */
#define DEFAULT_BORDER_RGB     0xFFD700u    /* Gold #FFD700 */
#define DEFAULT_BORDER_WIDTH   3
#define BORDER_WIDTH_MIN       1
#define BORDER_WIDTH_MAX       32
#define TIP_DURATION_MS        1600

#define HOTKEY_MOD             (MOD_CONTROL | MOD_ALT | MOD_NOREPEAT)
#define HOTKEY_ID_TOGGLE       3001         /* Ctrl + Alt + H: Enable / Pause */
#define HOTKEY_ID_MODE         3002         /* Ctrl + Alt + M: Spotlight / Frame Only */
#define HOTKEY_ID_SHAPE        3003         /* Ctrl + Alt + S: Cycle Shapes */

/* ============================================================================
 * Resource, Menu, Timer & Internal Message IDs
 * ============================================================================ */
#define IDI_APP_ACTIVE         1
#define IDI_APP_PAUSED         2

#define ID_TRAY_ICON           1001
#define TIMER_HIDE_TOAST       4001
#define TIMER_FADE_OVERLAY     4002

#define IDM_TOGGLE             2001
#define IDM_EXIT               2002

#define IDM_MODE_DIM           2101
#define IDM_MODE_NODIM         2102

#define IDM_SHAPE_RECT         2201
#define IDM_SHAPE_ROUNDRECT    2202
#define IDM_SHAPE_ELLIPSE      2203
#define IDM_SHAPE_CIRCLE       2204

#define IDM_COLOR_BASE         2301
#define IDM_COLOR_CUSTOM       2399

#define IDM_WIDTH_BASE         2401
#define IDM_WIDTH_CUSTOM       2499

#define IDM_FADE_BASE          2501

#define IDM_LANG_AUTO          2601
#define IDM_LANG_ZH            2602
#define IDM_LANG_EN            2603

#define IDC_WIDTH_EDIT         5001

#define WM_APP_TRAY            (WM_APP + 1)
#define WM_APP_BEGIN_DRAG      (WM_APP + 2)
#define WM_APP_UPDATE_DRAG     (WM_APP + 3)
#define WM_APP_END_DRAG        (WM_APP + 4)
#define WM_APP_REPLAY_RCLK     (WM_APP + 5)
#define WM_APP_SHOW_STATUS     (WM_APP + 6)

#define SPOTLIGHT_EXTRA_INFO   ((ULONG_PTR)0x53504C54u)

typedef enum ShapeType {
    SHAPE_RECT      = 0,
    SHAPE_ROUNDRECT = 1,
    SHAPE_ELLIPSE   = 2,
    SHAPE_CIRCLE    = 3,
    SHAPE_COUNT     = 4
} ShapeType;

typedef enum LangMode {
    LANG_AUTO  = 0,
    LANG_ZH_CN = 1,
    LANG_EN_US = 2,
    LANG_COUNT = 3
} LangMode;

typedef enum DragState {
    STATE_IDLE = 0,
    STATE_PENDING,
    STATE_DRAGGING,
    STATE_SUPPRESS_UP
} DragState;

typedef struct FadePreset {
    DWORD holdMs;
    DWORD fadeMs;
} FadePreset;

static const uint32_t kColorPresetRGBs[] = {
    0xFFD700u, /* Gold */
    0x00BFFFu, /* Cyan */
    0xFF3B30u, /* Red */
    0x00E676u, /* Green */
    0xFF9500u, /* Orange */
    0xFFFFFFu  /* White */
};
#define COLOR_PRESET_COUNT ((int)(sizeof(kColorPresetRGBs) / sizeof(kColorPresetRGBs[0])))

static const int kWidthPresetPx[] = { 2, 3, 5, 8 };
#define WIDTH_PRESET_COUNT ((int)(sizeof(kWidthPresetPx) / sizeof(kWidthPresetPx[0])))

static const FadePreset kFadePresets[] = {
    { 0,    0    }, /* Instant */
    { 250,  550  }, /* Fast 0.8s */
    { 500,  1000 }, /* Smooth 1.5s */
    { 1200, 1800 }  /* Slow 3.0s */
};
#define FADE_PRESET_COUNT   ((int)(sizeof(kFadePresets) / sizeof(kFadePresets[0])))
#define DEFAULT_FADE_PRESET 2

/* ============================================================================
 * Internationalization (i18n) String Table
 * ============================================================================ */
typedef struct LangStrings {
    const wchar_t *appTitle;
    const wchar_t *fontName;
    const wchar_t *stateOn;
    const wchar_t *stateOff;
    const wchar_t *stateRunning;
    const wchar_t *trayTipFmt;

    const wchar_t *menuToggle;
    const wchar_t *menuMode;
    const wchar_t *menuShape;
    const wchar_t *menuColor;
    const wchar_t *menuWidth;
    const wchar_t *menuFade;
    const wchar_t *menuLang;
    const wchar_t *menuExit;

    const wchar_t *modeDimShort;
    const wchar_t *modeNoDimShort;
    const wchar_t *modeDimMenu;
    const wchar_t *modeNoDimMenu;

    const wchar_t *shapeNames[SHAPE_COUNT];
    const wchar_t *colorNames[COLOR_PRESET_COUNT];
    const wchar_t *colorCustom;
    const wchar_t *colorCustomFmt;

    const wchar_t *widthNames[WIDTH_PRESET_COUNT];
    const wchar_t *widthCustom;
    const wchar_t *widthCustomFmt;

    const wchar_t *fadeNames[FADE_PRESET_COUNT];

    const wchar_t *langAutoMenu;
    const wchar_t *langZhMenu;
    const wchar_t *langEnMenu;
    const wchar_t *langDisplayName;

    const wchar_t *toastEnabled;
    const wchar_t *toastPaused;
    const wchar_t *toastModeDim;
    const wchar_t *toastModeNoDim;
    const wchar_t *toastShapeFmt;
    const wchar_t *toastColorFmt;
    const wchar_t *toastColorHexFmt;
    const wchar_t *toastWidthFmt;
    const wchar_t *toastFadeFmt;
    const wchar_t *toastLangFmt;
    const wchar_t *toastStatusFmt;

    const wchar_t *dlgWidthTitle;
    const wchar_t *dlgWidthPrompt;
    const wchar_t *dlgWidthRangeErr;
    const wchar_t *dlgOK;
    const wchar_t *dlgCancel;

    const wchar_t *errHook;
} LangStrings;

static const LangStrings kLangZh = {
    L"ScreenSpotlight",
    L"Microsoft YaHei UI",
    L"已开启",
    L"已暂停",
    L"运行中",
    L"演示高亮：%ls | %ls | %ls | %dpx",

    L"开启/暂停 (Ctrl+Alt+H)",
    L"遮罩模式",
    L"高亮图形 (Ctrl+Alt+S)",
    L"边框颜色",
    L"边框粗细",
    L"停留淡出",
    L"语言 / Language",
    L"退出",

    L"聚光灯",
    L"纯框选",
    L"聚光灯（周围变灰）  Ctrl+Alt+M",
    L"纯框选（不变灰）",

    { L"矩形", L"圆角矩形", L"椭圆", L"正圆" },
    {
        L"亮黄色 (#FFD700)",
        L"科技蓝 (#00BFFF)",
        L"醒目红 (#FF3B30)",
        L"荧光绿 (#00E676)",
        L"活力橙 (#FF9500)",
        L"纯白色 (#FFFFFF)"
    },
    L"自定义颜色...",
    L"自定义颜色 (#%06X)...",

    { L"细 (2 px)", L"标准 (3 px)", L"粗 (5 px)", L"特粗 (8 px)" },
    L"自定义粗细...",
    L"自定义粗细 (%d px)...",

    { L"松手立刻消失", L"轻快淡出 (0.8 秒)", L"优雅淡出 (1.5 秒)", L"慢速淡出 (3.0 秒)" },

    L"跟随系统 (Auto)",
    L"简体中文",
    L"English",
    L"简体中文",

    L"演示高亮：已开启",
    L"演示高亮：已暂停",
    L"模式：聚光灯（周围变灰）",
    L"模式：纯框选（不变灰）",
    L"图形：%ls",
    L"颜色：%ls",
    L"颜色：#%06X",
    L"边框粗细：%d px",
    L"停留淡出：%ls",
    L"界面语言：%ls",
    L"演示高亮%ls：%ls · %ls · %dpx",

    L"自定义边框粗细",
    L"请输入边框粗细（1 - 32 像素）：",
    L"请输入 1 到 32 之间的整数。",
    L"确定",
    L"取消",

    L"安装全局鼠标钩子失败，请尝试以管理员身份运行。"
};

static const LangStrings kLangEn = {
    L"ScreenSpotlight",
    L"Segoe UI",
    L"On",
    L"Paused",
    L"Running",
    L"ScreenSpotlight: %ls | %ls | %ls | %dpx",

    L"Enable / Pause (Ctrl+Alt+H)",
    L"Mask Mode",
    L"Shape (Ctrl+Alt+S)",
    L"Border Color",
    L"Border Width",
    L"Fade-Out",
    L"Language / 语言",
    L"Exit",

    L"Spotlight",
    L"Frame Only",
    L"Spotlight (Dim Surroundings)  Ctrl+Alt+M",
    L"Frame Only (No Dim)",

    { L"Rectangle", L"Rounded Rect", L"Ellipse", L"Circle" },
    {
        L"Gold (#FFD700)",
        L"Cyan (#00BFFF)",
        L"Red (#FF3B30)",
        L"Green (#00E676)",
        L"Orange (#FF9500)",
        L"White (#FFFFFF)"
    },
    L"Custom Color...",
    L"Custom Color (#%06X)...",

    { L"Thin (2 px)", L"Normal (3 px)", L"Thick (5 px)", L"Extra Thick (8 px)" },
    L"Custom Width...",
    L"Custom Width (%d px)...",

    { L"Instant Hide", L"Fast Fade (0.8s)", L"Smooth Fade (1.5s)", L"Slow Fade (3.0s)" },

    L"Follow System (Auto)",
    L"简体中文",
    L"English",
    L"English",

    L"ScreenSpotlight: Enabled",
    L"ScreenSpotlight: Paused",
    L"Mode: Spotlight (Dim Surroundings)",
    L"Mode: Frame Only (No Dim)",
    L"Shape: %ls",
    L"Color: %ls",
    L"Color: #%06X",
    L"Border Width: %d px",
    L"Fade-Out: %ls",
    L"Language: %ls",
    L"ScreenSpotlight %ls: %ls · %ls · %dpx",

    L"Custom Border Width",
    L"Enter border width (1 - 32 px):",
    L"Please enter an integer between 1 and 32.",
    L"OK",
    L"Cancel",

    L"Failed to install global mouse hook. Please try running as Administrator."
};

typedef struct AppConfig {
    BOOL      dimBackground;
    ShapeType shape;
    uint32_t  borderRGB;
    int       borderWidth;
    int       fadePreset;
    LangMode  langMode;
} AppConfig;

typedef struct OverlaySurface {
    HDC      hMemDC;
    HBITMAP  hBitmap;
    HBITMAP  hOldBitmap;
    uint32_t *pixels;
    int      vx, vy, vw, vh;
    BOOL     active;
    BOOL     hasPrevBox;
    int      prevL, prevT, prevR, prevB;
    uint32_t bgPARGB;
} OverlaySurface;

typedef struct WidthDialogState {
    HWND hEdit;
    int  value;
    BOOL confirmed;
    BOOL done;
} WidthDialogState;

/* ============================================================================
 * Global State (Single UI/Message-Loop Thread -> Zero Lock Contention)
 * ============================================================================ */
static HINSTANCE      g_hInst            = NULL;
static HWND           g_hwndMain         = NULL;
static HWND           g_hwndOverlay      = NULL;
static HWND           g_hwndToast        = NULL;
static HHOOK          g_hMouseHook       = NULL;
static HICON          g_hIconActive      = NULL;
static HICON          g_hIconPaused      = NULL;
static UINT           g_wmTaskbarCreated = 0;

static BOOL           g_enabled          = TRUE;
static BOOL           g_modalDialogOpen  = FALSE;
static DragState      g_state            = STATE_IDLE;
static POINT          g_startPt          = {0, 0};
static POINT          g_curPt            = {0, 0};
static BOOL           g_updatePosted     = FALSE;

static AppConfig      g_cfg              = {
    TRUE, SHAPE_RECT, DEFAULT_BORDER_RGB, DEFAULT_BORDER_WIDTH, DEFAULT_FADE_PRESET, LANG_AUTO
};
static uint32_t       g_maskPARGB        = 0;
static COLORREF       g_customColors[16] = {0};
static wchar_t        g_iniPath[MAX_PATH]= L"";

static OverlaySurface g_surf             = {0};
static BOOL           g_fading           = FALSE;
static ULONGLONG      g_fadeStartTick    = 0;

static wchar_t        g_toastText[128]   = L"";
static BOOL           g_toastAccentOn    = TRUE;
static UINT           g_toastDpi         = 96;

/* ============================================================================
 * Helpers: i18n, DPI Awareness, Color Math, INI Persistence
 * ============================================================================ */
static BOOL ResolveIsChinese(LangMode mode) {
    if (mode == LANG_ZH_CN) return TRUE;
    if (mode == LANG_EN_US) return FALSE;
    LANGID langId = GetUserDefaultUILanguage();
    return (PRIMARYLANGID(langId) == LANG_CHINESE);
}

static const LangStrings *GetStrings(void) {
    return ResolveIsChinese(g_cfg.langMode) ? &kLangZh : &kLangEn;
}

static void EnablePerMonitorDpiAwareness(void) {
    typedef BOOL (WINAPI *SetProcessDpiAwarenessContextFn)(DPI_AWARENESS_CONTEXT);
    HMODULE hUser32 = GetModuleHandleW(L"user32.dll");
    if (hUser32) {
        SetProcessDpiAwarenessContextFn fn =
            (SetProcessDpiAwarenessContextFn)(void *)GetProcAddress(hUser32, "SetProcessDpiAwarenessContext");
        if (fn && fn((DPI_AWARENESS_CONTEXT)-4)) {
            return;
        }
    }

    typedef HRESULT (WINAPI *SetProcessDpiAwarenessFn)(int);
    HMODULE hShcore = LoadLibraryW(L"shcore.dll");
    if (hShcore) {
        SetProcessDpiAwarenessFn fn =
            (SetProcessDpiAwarenessFn)(void *)GetProcAddress(hShcore, "SetProcessDpiAwareness");
        if (fn) {
            fn(2); /* PROCESS_PER_MONITOR_DPI_AWARE */
        }
        FreeLibrary(hShcore);
    }
}

static UINT GetMonitorDpiAtPoint(POINT pt) {
    typedef HRESULT (WINAPI *GetDpiForMonitorFn)(HMONITOR, int, UINT *, UINT *);
    static GetDpiForMonitorFn s_fn = NULL;
    static BOOL s_resolved = FALSE;

    if (!s_resolved) {
        s_resolved = TRUE;
        HMODULE hShcore = LoadLibraryW(L"shcore.dll");
        if (hShcore) {
            s_fn = (GetDpiForMonitorFn)(void *)GetProcAddress(hShcore, "GetDpiForMonitor");
        }
    }
    if (s_fn) {
        HMONITOR hMon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
        UINT dpiX = 96, dpiY = 96;
        if (hMon && SUCCEEDED(s_fn(hMon, 0, &dpiX, &dpiY)) && dpiX > 0) {
            return dpiX;
        }
    }
    return 96;
}

static uint32_t PremultiplyARGB(uint32_t argb) {
    uint32_t a = (argb >> 24) & 0xFFu;
    uint32_t r = (((argb >> 16) & 0xFFu) * a + 127u) / 255u;
    uint32_t g = (((argb >>  8) & 0xFFu) * a + 127u) / 255u;
    uint32_t b = ((argb & 0xFFu)         * a + 127u) / 255u;
    return (a << 24) | (r << 16) | (g << 8) | b;
}

static inline int ClampInt(int v, int lo, int hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static inline float Clamp01(float v) {
    if (v < 0.0f) return 0.0f;
    if (v > 1.0f) return 1.0f;
    return v;
}

static inline COLORREF Rgb24ToColorRef(uint32_t rgb) {
    return RGB((rgb >> 16) & 0xFFu, (rgb >> 8) & 0xFFu, rgb & 0xFFu);
}

static inline uint32_t ColorRefToRgb24(COLORREF cr) {
    return ((uint32_t)GetRValue(cr) << 16) | ((uint32_t)GetGValue(cr) << 8) | (uint32_t)GetBValue(cr);
}

static const wchar_t *LangModeToCode(LangMode mode) {
    switch (mode) {
    case LANG_ZH_CN: return L"zh-CN";
    case LANG_EN_US: return L"en-US";
    default:         return L"auto";
    }
}

static LangMode ParseLangCode(const wchar_t *code) {
    if (!code) return LANG_AUTO;
    if (lstrcmpiW(code, L"zh-CN") == 0 || lstrcmpiW(code, L"zh") == 0) return LANG_ZH_CN;
    if (lstrcmpiW(code, L"en-US") == 0 || lstrcmpiW(code, L"en") == 0) return LANG_EN_US;
    return LANG_AUTO;
}

static void InitIniPath(void) {
    DWORD len = GetModuleFileNameW(NULL, g_iniPath, MAX_PATH);
    if (len == 0 || len >= MAX_PATH - 5) {
        g_iniPath[0] = L'\0';
        return;
    }
    wchar_t *dot = NULL;
    for (wchar_t *p = g_iniPath; *p; ++p) {
        if (*p == L'.') dot = p;
        else if (*p == L'\\' || *p == L'/') dot = NULL;
    }
    if (dot) {
        lstrcpyW(dot, L".ini");
    } else {
        lstrcatW(g_iniPath, L".ini");
    }
}

static void ConfigLoad(void) {
    if (!g_iniPath[0]) return;

    int dim   = (int)GetPrivateProfileIntW(L"Settings", L"DimBackground", 1, g_iniPath);
    int shape = (int)GetPrivateProfileIntW(L"Settings", L"Shape", (int)SHAPE_RECT, g_iniPath);
    int width = (int)GetPrivateProfileIntW(L"Settings", L"BorderWidth", DEFAULT_BORDER_WIDTH, g_iniPath);
    int fade  = (int)GetPrivateProfileIntW(L"Settings", L"FadePreset", DEFAULT_FADE_PRESET, g_iniPath);

    wchar_t colorBuf[32] = L"";
    GetPrivateProfileStringW(L"Settings", L"BorderColor", L"FFD700", colorBuf, 32, g_iniPath);
    unsigned int parsedRgb = DEFAULT_BORDER_RGB;
    if (swscanf(colorBuf, L"%x", &parsedRgb) != 1) {
        parsedRgb = DEFAULT_BORDER_RGB;
    }

    wchar_t langBuf[32] = L"";
    GetPrivateProfileStringW(L"Settings", L"Language", L"auto", langBuf, 32, g_iniPath);

    g_cfg.dimBackground = (dim != 0);
    g_cfg.shape         = (shape >= 0 && shape < SHAPE_COUNT) ? (ShapeType)shape : SHAPE_RECT;
    g_cfg.borderRGB     = (uint32_t)(parsedRgb & 0xFFFFFFu);
    g_cfg.borderWidth   = ClampInt(width, BORDER_WIDTH_MIN, BORDER_WIDTH_MAX);
    g_cfg.fadePreset    = ClampInt(fade, 0, FADE_PRESET_COUNT - 1);
    g_cfg.langMode      = ParseLangCode(langBuf);
}

static void ConfigSave(void) {
    if (!g_iniPath[0]) return;

    wchar_t buf[32];
    swprintf(buf, 32, L"%d", g_cfg.dimBackground ? 1 : 0);
    WritePrivateProfileStringW(L"Settings", L"DimBackground", buf, g_iniPath);

    swprintf(buf, 32, L"%d", (int)g_cfg.shape);
    WritePrivateProfileStringW(L"Settings", L"Shape", buf, g_iniPath);

    swprintf(buf, 32, L"%06X", (unsigned int)(g_cfg.borderRGB & 0xFFFFFFu));
    WritePrivateProfileStringW(L"Settings", L"BorderColor", buf, g_iniPath);

    swprintf(buf, 32, L"%d", g_cfg.borderWidth);
    WritePrivateProfileStringW(L"Settings", L"BorderWidth", buf, g_iniPath);

    swprintf(buf, 32, L"%d", g_cfg.fadePreset);
    WritePrivateProfileStringW(L"Settings", L"FadePreset", buf, g_iniPath);

    WritePrivateProfileStringW(L"Settings", L"Language", LangModeToCode(g_cfg.langMode), g_iniPath);
}

/* ============================================================================
 * 32bpp Offscreen DIB Renderer (Pixel-Exact Rect + Anti-Aliased SDF Shapes)
 * ============================================================================ */
static void FillRect32(uint32_t *pixels, int vw, int vh, int x1, int y1, int x2, int y2, uint32_t color) {
    x1 = ClampInt(x1, 0, vw);
    y1 = ClampInt(y1, 0, vh);
    x2 = ClampInt(x2, 0, vw);
    y2 = ClampInt(y2, 0, vh);
    if (x1 >= x2 || y1 >= y2) {
        return;
    }

    int count = x2 - x1;
    for (int y = y1; y < y2; ++y) {
        uint32_t *row = pixels + (size_t)y * (size_t)vw + x1;
        for (int i = 0; i < count; ++i) {
            row[i] = color;
        }
    }
}

static inline uint32_t ShadeSdfPixel(float d, float bw,
                                     uint32_t borderARGB, float bR, float bG, float bB,
                                     uint32_t bgPARGB, float bgA, float bgR, float bgG, float bgB) {
    if (d <= -0.5f) {
        return 0x00000000u;
    }
    if (d >= bw + 0.5f) {
        return bgPARGB;
    }
    if (d >= 0.5f && d <= bw - 0.5f) {
        return borderARGB;
    }

    float cInner  = Clamp01(d + 0.5f);
    float cOuter  = Clamp01(bw - d + 0.5f);
    float wBorder = cInner * cOuter;
    float wBg     = 1.0f - cOuter;

    uint32_t a = (uint32_t)(wBorder * 255.0f + wBg * bgA + 0.5f);
    uint32_t r = (uint32_t)(wBorder * bR     + wBg * bgR + 0.5f);
    uint32_t g = (uint32_t)(wBorder * bG     + wBg * bgG + 0.5f);
    uint32_t b = (uint32_t)(wBorder * bB     + wBg * bgB + 0.5f);
    if (a > 255u) a = 255u;
    if (r > a) r = a;
    if (g > a) g = a;
    if (b > a) b = a;
    return (a << 24) | (r << 16) | (g << 8) | b;
}

static void DrawShapeSdf(int oL, int oT, int oR, int oB,
                         ShapeType shape, float cx, float cy, float hx, float hy,
                         float radius, float bw) {
    uint32_t *pixels    = g_surf.pixels;
    int       vw        = g_surf.vw;
    uint32_t  borderArg = 0xFF000000u | (g_cfg.borderRGB & 0xFFFFFFu);
    float     bR        = (float)((borderArg >> 16) & 0xFFu);
    float     bG        = (float)((borderArg >>  8) & 0xFFu);
    float     bB        = (float)(borderArg & 0xFFu);

    uint32_t  bgPARGB   = g_surf.bgPARGB;
    float     bgA       = (float)((bgPARGB >> 24) & 0xFFu);
    float     bgR       = (float)((bgPARGB >> 16) & 0xFFu);
    float     bgG       = (float)((bgPARGB >>  8) & 0xFFu);
    float     bgB       = (float)(bgPARGB & 0xFFu);

    if (shape == SHAPE_CIRCLE) {
        float rOuterSq = (hx + bw + 1.0f) * (hx + bw + 1.0f);
        float rInner   = (hx > 1.0f) ? (hx - 1.0f) : 0.0f;
        float rInnerSq = rInner * rInner;

        for (int y = oT; y < oB; ++y) {
            float dy  = ((float)y + 0.5f) - cy;
            float dy2 = dy * dy;
            uint32_t *row = pixels + (size_t)y * (size_t)vw;

            for (int x = oL; x < oR; ++x) {
                float dx = ((float)x + 0.5f) - cx;
                float d2 = dx * dx + dy2;
                if (d2 <= rInnerSq) {
                    row[x] = 0x00000000u;
                } else if (d2 >= rOuterSq) {
                    row[x] = bgPARGB;
                } else {
                    float d = sqrtf(d2) - hx;
                    row[x] = ShadeSdfPixel(d, bw, borderArg, bR, bG, bB, bgPARGB, bgA, bgR, bgG, bgB);
                }
            }
        }
        return;
    }

    if (shape == SHAPE_ELLIPSE) {
        float a    = (hx > 1.0f) ? hx : 1.0f;
        float b    = (hy > 1.0f) ? hy : 1.0f;
        float invA  = 1.0f / a;
        float invB  = 1.0f / b;
        float invA2 = invA * invA;
        float invB2 = invB * invB;

        float inA = a - 1.5f;
        float inB = b - 1.5f;
        BOOL  hasInnerFast = (inA > 1.0f && inB > 1.0f);
        float invInA2 = hasInnerFast ? (1.0f / (inA * inA)) : 0.0f;
        float invInB2 = hasInnerFast ? (1.0f / (inB * inB)) : 0.0f;

        float outA = a + bw + 1.5f;
        float outB = b + bw + 1.5f;
        float invOutA2 = 1.0f / (outA * outA);
        float invOutB2 = 1.0f / (outB * outB);

        for (int y = oT; y < oB; ++y) {
            float py  = ((float)y + 0.5f) - cy;
            float py2 = py * py;
            uint32_t *row = pixels + (size_t)y * (size_t)vw;

            for (int x = oL; x < oR; ++x) {
                float px  = ((float)x + 0.5f) - cx;
                float px2 = px * px;

                if (hasInnerFast && (px2 * invInA2 + py2 * invInB2) <= 1.0f) {
                    row[x] = 0x00000000u;
                    continue;
                }
                if ((px2 * invOutA2 + py2 * invOutB2) >= 1.0f) {
                    row[x] = bgPARGB;
                    continue;
                }

                float k0 = sqrtf(px2 * invA2 + py2 * invB2);
                float k1 = sqrtf(px2 * invA2 * invA2 + py2 * invB2 * invB2);
                float d  = (k0 > 1e-6f && k1 > 1e-6f) ? (k0 * (k0 - 1.0f) / k1) : -(a < b ? a : b);
                row[x]   = ShadeSdfPixel(d, bw, borderArg, bR, bG, bB, bgPARGB, bgA, bgR, bgG, bgB);
            }
        }
        return;
    }

    float bx = (hx > radius) ? (hx - radius) : 0.0f;
    float by = (hy > radius) ? (hy - radius) : 0.0f;

    for (int y = oT; y < oB; ++y) {
        float qy = fabsf(((float)y + 0.5f) - cy) - by;
        float qyPos = (qy > 0.0f) ? qy : 0.0f;
        float qyPos2 = qyPos * qyPos;
        uint32_t *row = pixels + (size_t)y * (size_t)vw;

        for (int x = oL; x < oR; ++x) {
            float qx = fabsf(((float)x + 0.5f) - cx) - bx;
            float qxPos = (qx > 0.0f) ? qx : 0.0f;
            float maxQ  = (qx > qy) ? qx : qy;
            float d     = sqrtf(qxPos * qxPos + qyPos2) + ((maxQ < 0.0f) ? maxQ : 0.0f) - radius;
            row[x]      = ShadeSdfPixel(d, bw, borderArg, bR, bG, bB, bgPARGB, bgA, bgR, bgG, bgB);
        }
    }
}

static void OverlayReleaseSurface(void) {
    if (g_surf.hMemDC && g_surf.hOldBitmap) {
        SelectObject(g_surf.hMemDC, g_surf.hOldBitmap);
        g_surf.hOldBitmap = NULL;
    }
    if (g_surf.hBitmap) {
        DeleteObject(g_surf.hBitmap);
        g_surf.hBitmap = NULL;
    }
    if (g_surf.hMemDC) {
        DeleteDC(g_surf.hMemDC);
        g_surf.hMemDC = NULL;
    }
    g_surf.pixels     = NULL;
    g_surf.active     = FALSE;
    g_surf.hasPrevBox = FALSE;
}

static BOOL OverlayCreateSurface(void) {
    OverlayReleaseSurface();

    g_surf.vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    g_surf.vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    g_surf.vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    g_surf.vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    /* Inset 1 physical pixel top & bottom + NonRudeHWND property to prevent Windows 10/11
     * from misclassifying this overlay as a fullscreen app and triggering Do Not Disturb. */
    if (g_surf.vh > 4) {
        g_surf.vy += 1;
        g_surf.vh -= 2;
    }
    if (g_surf.vw <= 0 || g_surf.vh <= 0) {
        return FALSE;
    }

    HDC hScreenDC = GetDC(NULL);
    if (!hScreenDC) {
        return FALSE;
    }

    g_surf.hMemDC = CreateCompatibleDC(hScreenDC);
    if (g_surf.hMemDC) {
        BITMAPINFO bi;
        ZeroMemory(&bi, sizeof(bi));
        bi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth       = g_surf.vw;
        bi.bmiHeader.biHeight      = -g_surf.vh;
        bi.bmiHeader.biPlanes      = 1;
        bi.bmiHeader.biBitCount    = 32;
        bi.bmiHeader.biCompression = BI_RGB;

        void *pBits = NULL;
        g_surf.hBitmap = CreateDIBSection(hScreenDC, &bi, DIB_RGB_COLORS, &pBits, NULL, 0);
        g_surf.pixels  = (uint32_t *)pBits;
    }
    ReleaseDC(NULL, hScreenDC);

    if (!g_surf.hMemDC || !g_surf.hBitmap || !g_surf.pixels) {
        OverlayReleaseSurface();
        return FALSE;
    }

    g_surf.hOldBitmap = (HBITMAP)SelectObject(g_surf.hMemDC, g_surf.hBitmap);
    g_surf.bgPARGB    = g_cfg.dimBackground ? g_maskPARGB : 0x00000000u;
    g_surf.active     = TRUE;
    return TRUE;
}

static void OverlayPresent(void) {
    if (!g_surf.active || !g_hwndOverlay) {
        return;
    }

    POINT ptDst = {g_surf.vx, g_surf.vy};
    SIZE  sz    = {g_surf.vw, g_surf.vh};
    POINT ptSrc = {0, 0};
    BLENDFUNCTION bf;
    bf.BlendOp             = AC_SRC_OVER;
    bf.BlendFlags          = 0;
    bf.SourceConstantAlpha = 255;
    bf.AlphaFormat         = AC_SRC_ALPHA;

    UpdateLayeredWindow(g_hwndOverlay, NULL, &ptDst, &sz, g_surf.hMemDC, &ptSrc, 0, &bf, ULW_ALPHA);
}

static void OverlaySetAlpha(BYTE alpha) {
    if (!g_surf.active || !g_hwndOverlay) {
        return;
    }

    BLENDFUNCTION bf;
    bf.BlendOp             = AC_SRC_OVER;
    bf.BlendFlags          = 0;
    bf.SourceConstantAlpha = alpha;
    bf.AlphaFormat         = AC_SRC_ALPHA;

    if (!UpdateLayeredWindow(g_hwndOverlay, NULL, NULL, NULL, NULL, NULL, 0, &bf, ULW_ALPHA)) {
        POINT ptDst = {g_surf.vx, g_surf.vy};
        SIZE  sz    = {g_surf.vw, g_surf.vh};
        POINT ptSrc = {0, 0};
        UpdateLayeredWindow(g_hwndOverlay, NULL, &ptDst, &sz, g_surf.hMemDC, &ptSrc, 0, &bf, ULW_ALPHA);
    }
}

static void OverlayDrawShape(POINT p0, POINT p1) {
    int vw = g_surf.vw;
    int vh = g_surf.vh;
    int bw = g_cfg.borderWidth;

    if (g_surf.hasPrevBox) {
        FillRect32(g_surf.pixels, vw, vh, g_surf.prevL, g_surf.prevT, g_surf.prevR, g_surf.prevB, g_surf.bgPARGB);
    }

    int rawX1, rawY1, rawX2, rawY2;
    if (g_cfg.shape == SHAPE_CIRCLE) {
        int dx   = p1.x - p0.x;
        int dy   = p1.y - p0.y;
        int adx  = (dx >= 0) ? dx : -dx;
        int ady  = (dy >= 0) ? dy : -dy;
        int side = (adx > ady) ? adx : ady;
        rawX1 = (dx >= 0) ? p0.x : (p0.x - side);
        rawY1 = (dy >= 0) ? p0.y : (p0.y - side);
        rawX2 = rawX1 + side;
        rawY2 = rawY1 + side;
    } else {
        rawX1 = (p0.x < p1.x) ? p0.x : p1.x;
        rawY1 = (p0.y < p1.y) ? p0.y : p1.y;
        rawX2 = (p0.x > p1.x) ? p0.x : p1.x;
        rawY2 = (p0.y > p1.y) ? p0.y : p1.y;
    }

    int pad = bw + 2;
    int oL  = ClampInt(rawX1 - g_surf.vx - pad, 0, vw);
    int oT  = ClampInt(rawY1 - g_surf.vy - pad, 0, vh);
    int oR  = ClampInt(rawX2 - g_surf.vx + pad, 0, vw);
    int oB  = ClampInt(rawY2 - g_surf.vy + pad, 0, vh);

    if (g_cfg.shape == SHAPE_RECT) {
        uint32_t borderARGB = 0xFF000000u | (g_cfg.borderRGB & 0xFFFFFFu);
        int rx1 = ClampInt(rawX1 - g_surf.vx, 0, vw);
        int ry1 = ClampInt(rawY1 - g_surf.vy, 0, vh);
        int rx2 = ClampInt(rawX2 - g_surf.vx, 0, vw);
        int ry2 = ClampInt(rawY2 - g_surf.vy, 0, vh);

        int bL = ClampInt(rx1 - bw, 0, vw);
        int bT = ClampInt(ry1 - bw, 0, vh);
        int bR = ClampInt(rx2 + bw, 0, vw);
        int bB = ClampInt(ry2 + bw, 0, vh);

        if (g_cfg.dimBackground && rx2 > rx1 && ry2 > ry1) {
            FillRect32(g_surf.pixels, vw, vh, rx1, ry1, rx2, ry2, 0x00000000u);
        }
        if (bR > bL && bB > bT) {
            FillRect32(g_surf.pixels, vw, vh, bL,      bT,      bR,      bT + bw, borderARGB);
            FillRect32(g_surf.pixels, vw, vh, bL,      bB - bw, bR,      bB,      borderARGB);
            FillRect32(g_surf.pixels, vw, vh, bL,      bT + bw, bL + bw, bB - bw, borderARGB);
            FillRect32(g_surf.pixels, vw, vh, bR - bw, bT + bw, bR,      bB - bw, borderARGB);
        }
        oL = bL; oT = bT; oR = bR; oB = bB;
    } else if (oR > oL && oB > oT) {
        float lx1 = (float)(rawX1 - g_surf.vx);
        float ly1 = (float)(rawY1 - g_surf.vy);
        float lx2 = (float)(rawX2 - g_surf.vx);
        float ly2 = (float)(rawY2 - g_surf.vy);
        float cx  = (lx1 + lx2) * 0.5f;
        float cy  = (ly1 + ly2) * 0.5f;
        float hx  = (lx2 - lx1) * 0.5f;
        float hy  = (ly2 - ly1) * 0.5f;
        float minHalf = (hx < hy) ? hx : hy;
        float cornerR = (minHalf * 0.35f < 18.0f) ? (minHalf * 0.35f) : 18.0f;
        if (cornerR < 2.0f) cornerR = (minHalf > 0.5f) ? minHalf : 0.5f;

        DrawShapeSdf(oL, oT, oR, oB, g_cfg.shape, cx, cy, hx, hy, cornerR, (float)bw);
    }

    g_surf.prevL      = oL;
    g_surf.prevT      = oT;
    g_surf.prevR      = oR;
    g_surf.prevB      = oB;
    g_surf.hasPrevBox = TRUE;
}

static void OverlayStopFadeTimer(void) {
    if (g_fading) {
        g_fading = FALSE;
        if (g_hwndMain) {
            KillTimer(g_hwndMain, TIMER_FADE_OVERLAY);
        }
    }
}

static void OverlayBegin(POINT p0, POINT p1) {
    OverlayStopFadeTimer();

    if (!OverlayCreateSurface()) {
        return;
    }

    if (g_surf.bgPARGB != 0u) {
        FillRect32(g_surf.pixels, g_surf.vw, g_surf.vh, 0, 0, g_surf.vw, g_surf.vh, g_surf.bgPARGB);
    }
    OverlayDrawShape(p0, p1);
    OverlayPresent();

    SetWindowPos(g_hwndOverlay, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

static void OverlayUpdate(POINT p0, POINT p1) {
    if (!g_surf.active) {
        return;
    }
    OverlayDrawShape(p0, p1);
    OverlayPresent();
}

static void OverlayEnd(void) {
    OverlayStopFadeTimer();
    if (g_hwndOverlay) {
        ShowWindow(g_hwndOverlay, SW_HIDE);
    }
    OverlayReleaseSurface();
}

static void OverlayStartFadeOrEnd(void) {
    if (!g_surf.active) {
        return;
    }
    int idx = ClampInt(g_cfg.fadePreset, 0, FADE_PRESET_COUNT - 1);
    DWORD holdMs = kFadePresets[idx].holdMs;
    DWORD fadeMs = kFadePresets[idx].fadeMs;
    if (holdMs == 0 && fadeMs == 0) {
        OverlayEnd();
        return;
    }

    g_fading        = TRUE;
    g_fadeStartTick = GetTickCount64();
    SetTimer(g_hwndMain, TIMER_FADE_OVERLAY, 16, NULL);
}

static void OverlayTickFade(void) {
    if (!g_fading || !g_surf.active) {
        OverlayStopFadeTimer();
        return;
    }

    int idx = ClampInt(g_cfg.fadePreset, 0, FADE_PRESET_COUNT - 1);
    ULONGLONG holdMs  = kFadePresets[idx].holdMs;
    ULONGLONG fadeMs  = kFadePresets[idx].fadeMs;
    ULONGLONG elapsed = GetTickCount64() - g_fadeStartTick;

    if (elapsed < holdMs) {
        return;
    }
    if (fadeMs == 0 || elapsed >= holdMs + fadeMs) {
        OverlayEnd();
        return;
    }

    float t      = (float)(elapsed - holdMs) / (float)fadeMs;
    float remain = 1.0f - t;
    float eased  = remain * remain;
    int   alpha  = (int)(eased * 255.0f + 0.5f);
    if (alpha <= 0) {
        OverlayEnd();
        return;
    }
    OverlaySetAlpha((BYTE)alpha);
}

/* ============================================================================
 * Cursor-Adjacent Non-Activating Status Toast
 * ============================================================================ */
static LRESULT CALLBACK ToastWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);

        const LangStrings *L = GetStrings();
        COLORREF accent      = Rgb24ToColorRef(g_cfg.borderRGB);
        COLORREF bgColor     = RGB(28, 28, 30);
        COLORREF borderColor = g_toastAccentOn ? accent : RGB(130, 130, 136);
        COLORREF dotColor    = g_toastAccentOn ? accent : RGB(145, 145, 152);
        COLORREF textColor   = RGB(245, 245, 247);

        HBRUSH hBg = CreateSolidBrush(bgColor);
        FillRect(hdc, &rc, hBg);
        DeleteObject(hBg);

        HBRUSH hBorder = CreateSolidBrush(borderColor);
        FrameRect(hdc, &rc, hBorder);
        DeleteObject(hBorder);

        int padX  = MulDiv(12, (int)g_toastDpi, 96);
        int dotSz = MulDiv(8,  (int)g_toastDpi, 96);
        int gap   = MulDiv(8,  (int)g_toastDpi, 96);
        int dotY  = (rc.bottom - dotSz) / 2;

        HBRUSH hDotBrush = CreateSolidBrush(dotColor);
        HPEN   hDotPen   = CreatePen(PS_SOLID, 1, dotColor);
        HGDIOBJ hOldB    = SelectObject(hdc, hDotBrush);
        HGDIOBJ hOldP    = SelectObject(hdc, hDotPen);
        Ellipse(hdc, padX, dotY, padX + dotSz, dotY + dotSz);
        SelectObject(hdc, hOldP);
        SelectObject(hdc, hOldB);
        DeleteObject(hDotPen);
        DeleteObject(hDotBrush);

        int fontH = -MulDiv(10, (int)g_toastDpi, 72);
        HFONT hFont = CreateFontW(fontH, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                  DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                  CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L->fontName);
        HGDIOBJ hOldF = SelectObject(hdc, hFont);
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, textColor);

        RECT rcText = rc;
        rcText.left = padX + dotSz + gap;
        DrawTextW(hdc, g_toastText, -1, &rcText, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        SelectObject(hdc, hOldF);
        DeleteObject(hFont);
        EndPaint(hwnd, &ps);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static void ShowStatusToast(const wchar_t *text, BOOL accentOn) {
    const LangStrings *L = GetStrings();
    lstrcpynW(g_toastText, text, (int)(sizeof(g_toastText) / sizeof(g_toastText[0])));
    g_toastAccentOn = accentOn;

    POINT pt;
    GetCursorPos(&pt);
    g_toastDpi = GetMonitorDpiAtPoint(pt);

    HDC hdc = GetDC(g_hwndToast);
    int fontH = -MulDiv(10, (int)g_toastDpi, 72);
    HFONT hFont = CreateFontW(fontH, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                              DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                              CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L->fontName);
    HGDIOBJ hOldF = SelectObject(hdc, hFont);
    SIZE textSz = {0, 0};
    GetTextExtentPoint32W(hdc, g_toastText, lstrlenW(g_toastText), &textSz);
    SelectObject(hdc, hOldF);
    DeleteObject(hFont);
    ReleaseDC(g_hwndToast, hdc);

    int padX  = MulDiv(12, (int)g_toastDpi, 96);
    int padY  = MulDiv(8,  (int)g_toastDpi, 96);
    int dotSz = MulDiv(8,  (int)g_toastDpi, 96);
    int gap   = MulDiv(8,  (int)g_toastDpi, 96);
    int w     = padX + dotSz + gap + textSz.cx + padX;
    int h     = textSz.cy + padY * 2;

    int x = pt.x + MulDiv(16, (int)g_toastDpi, 96);
    int y = pt.y + MulDiv(20, (int)g_toastDpi, 96);

    HMONITOR hMon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi;
    mi.cbSize = sizeof(mi);
    if (hMon && GetMonitorInfoW(hMon, &mi)) {
        if (x + w > mi.rcWork.right - 8)  x = pt.x - w - 12;
        if (y + h > mi.rcWork.bottom - 8) y = pt.y - h - 12;
        x = ClampInt(x, mi.rcWork.left + 8, mi.rcWork.right - w - 8);
        y = ClampInt(y, mi.rcWork.top + 8,  mi.rcWork.bottom - h - 8);
    }

    SetWindowPos(g_hwndToast, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(g_hwndToast, NULL, TRUE);
    UpdateWindow(g_hwndToast);
    SetTimer(g_hwndMain, TIMER_HIDE_TOAST, TIP_DURATION_MS, NULL);
}

/* ============================================================================
 * Native DPI-Aware Custom Border Width Input Dialog (1 - 32 px)
 * ============================================================================ */
static LRESULT CALLBACK WidthDlgWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    WidthDialogState *st = (WidthDialogState *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);

    switch (msg) {
    case WM_COMMAND: {
        UINT id = LOWORD(wParam);
        if (id == IDOK && st) {
            wchar_t buf[32] = L"";
            GetWindowTextW(st->hEdit, buf, 32);
            wchar_t *endp = NULL;
            long val = wcstol(buf, &endp, 10);
            if (!buf[0] || (endp && *endp != L'\0') || val < BORDER_WIDTH_MIN || val > BORDER_WIDTH_MAX) {
                const LangStrings *L = GetStrings();
                MessageBoxW(hwnd, L->dlgWidthRangeErr, L->dlgWidthTitle, MB_OK | MB_ICONWARNING);
                SetFocus(st->hEdit);
                SendMessageW(st->hEdit, EM_SETSEL, 0, -1);
                return 0;
            }
            st->value     = (int)val;
            st->confirmed = TRUE;
            st->done      = TRUE;
            return 0;
        }
        if (id == IDCANCEL && st) {
            st->done = TRUE;
            return 0;
        }
        break;
    }

    case WM_CLOSE:
        if (st) {
            st->done = TRUE;
        }
        return 0;

    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static BOOL ShowCustomWidthDialog(int initialPx, int *outPx) {
    static BOOL s_classRegistered = FALSE;
    if (!s_classRegistered) {
        WNDCLASSEXW wc;
        ZeroMemory(&wc, sizeof(wc));
        wc.cbSize        = sizeof(wc);
        wc.hInstance     = g_hInst;
        wc.lpfnWndProc   = WidthDlgWndProc;
        wc.hCursor       = LoadCursorW(NULL, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = L"ScreenSpotlightWidthDlgClass";
        if (RegisterClassExW(&wc)) {
            s_classRegistered = TRUE;
        }
    }

    const LangStrings *L = GetStrings();
    POINT pt;
    GetCursorPos(&pt);
    int dpi = (int)GetMonitorDpiAtPoint(pt);

    int cw = MulDiv(290, dpi, 96);
    int ch = MulDiv(124, dpi, 96);
    DWORD style   = WS_POPUP | WS_CAPTION | WS_SYSMENU;
    DWORD exStyle = WS_EX_DLGMODALFRAME | WS_EX_TOPMOST;

    RECT wr = {0, 0, cw, ch};
    AdjustWindowRectEx(&wr, style, FALSE, exStyle);
    int winW = wr.right - wr.left;
    int winH = wr.bottom - wr.top;

    int wx = 100, wy = 100;
    HMONITOR hMon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi;
    mi.cbSize = sizeof(mi);
    if (hMon && GetMonitorInfoW(hMon, &mi)) {
        wx = mi.rcWork.left + ((mi.rcWork.right - mi.rcWork.left) - winW) / 2;
        wy = mi.rcWork.top  + ((mi.rcWork.bottom - mi.rcWork.top) - winH) / 2;
    }

    HWND hDlg = CreateWindowExW(exStyle, L"ScreenSpotlightWidthDlgClass", L->dlgWidthTitle,
                                style, wx, wy, winW, winH, g_hwndMain, NULL, g_hInst, NULL);
    if (!hDlg) {
        return FALSE;
    }

    WidthDialogState st;
    ZeroMemory(&st, sizeof(st));
    st.value = ClampInt(initialPx, BORDER_WIDTH_MIN, BORDER_WIDTH_MAX);
    SetWindowLongPtrW(hDlg, GWLP_USERDATA, (LONG_PTR)&st);

    HFONT hFont = CreateFontW(-MulDiv(9, dpi, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                              DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                              CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L->fontName);

    int m    = MulDiv(14, dpi, 96);
    int lblH = MulDiv(20, dpi, 96);
    int edtH = MulDiv(24, dpi, 96);
    int btnW = MulDiv(82, dpi, 96);
    int btnH = MulDiv(28, dpi, 96);
    int gap  = MulDiv(10, dpi, 96);

    HWND hLabel = CreateWindowExW(0, L"STATIC", L->dlgWidthPrompt,
                                  WS_CHILD | WS_VISIBLE | SS_LEFT,
                                  m, m, cw - m * 2, lblH, hDlg, NULL, g_hInst, NULL);

    wchar_t initBuf[16];
    swprintf(initBuf, 16, L"%d", st.value);
    st.hEdit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", initBuf,
                               WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_NUMBER | ES_AUTOHSCROLL,
                               m, m + lblH + MulDiv(6, dpi, 96), cw - m * 2, edtH,
                               hDlg, (HMENU)(INT_PTR)IDC_WIDTH_EDIT, g_hInst, NULL);

    int btnY = ch - m - btnH;
    HWND hBtnCancel = CreateWindowExW(0, L"BUTTON", L->dlgCancel,
                                      WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                      cw - m - btnW, btnY, btnW, btnH,
                                      hDlg, (HMENU)(INT_PTR)IDCANCEL, g_hInst, NULL);
    HWND hBtnOk = CreateWindowExW(0, L"BUTTON", L->dlgOK,
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                                  cw - m - btnW * 2 - gap, btnY, btnW, btnH,
                                  hDlg, (HMENU)(INT_PTR)IDOK, g_hInst, NULL);

    if (hFont) {
        SendMessageW(hLabel,     WM_SETFONT, (WPARAM)hFont, FALSE);
        SendMessageW(st.hEdit,   WM_SETFONT, (WPARAM)hFont, FALSE);
        SendMessageW(hBtnOk,     WM_SETFONT, (WPARAM)hFont, FALSE);
        SendMessageW(hBtnCancel, WM_SETFONT, (WPARAM)hFont, FALSE);
    }
    SendMessageW(st.hEdit, EM_SETLIMITTEXT, 2, 0);

    ShowWindow(hDlg, SW_SHOW);
    SetForegroundWindow(hDlg);
    SetFocus(st.hEdit);
    SendMessageW(st.hEdit, EM_SETSEL, 0, -1);

    MSG msg;
    while (!st.done && GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (!IsDialogMessageW(hDlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    DestroyWindow(hDlg);
    if (hFont) {
        DeleteObject(hFont);
    }

    if (st.confirmed && outPx) {
        *outPx = st.value;
    }
    return st.confirmed;
}

/* ============================================================================
 * Tray Icon, Context Menu & Setting Mutators
 * ============================================================================ */
static void TrayApply(DWORD action) {
    const LangStrings *L = GetStrings();
    NOTIFYICONDATAW nid;
    ZeroMemory(&nid, sizeof(nid));
    nid.cbSize           = sizeof(nid);
    nid.hWnd             = g_hwndMain;
    nid.uID              = ID_TRAY_ICON;
    nid.uFlags           = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid.uCallbackMessage = WM_APP_TRAY;
    nid.hIcon            = g_enabled ? g_hIconActive : g_hIconPaused;

    swprintf(nid.szTip, sizeof(nid.szTip) / sizeof(nid.szTip[0]),
             L->trayTipFmt,
             g_enabled ? L->stateOn : L->stateOff,
             g_cfg.dimBackground ? L->modeDimShort : L->modeNoDimShort,
             L->shapeNames[ClampInt((int)g_cfg.shape, 0, SHAPE_COUNT - 1)],
             g_cfg.borderWidth);
    Shell_NotifyIconW(action, &nid);
}

static void TrayRemove(void) {
    NOTIFYICONDATAW nid;
    ZeroMemory(&nid, sizeof(nid));
    nid.cbSize = sizeof(nid);
    nid.hWnd   = g_hwndMain;
    nid.uID    = ID_TRAY_ICON;
    Shell_NotifyIconW(NIM_DELETE, &nid);
}

static void ToggleEnabled(void) {
    const LangStrings *L = GetStrings();
    g_enabled = !g_enabled;

    if (!g_enabled) {
        if (g_state == STATE_DRAGGING || g_state == STATE_PENDING) {
            if (g_state == STATE_DRAGGING) {
                OverlayEnd();
            }
            g_updatePosted = FALSE;
            g_state = STATE_SUPPRESS_UP;
        } else if (g_fading) {
            OverlayEnd();
        }
    }

    TrayApply(NIM_MODIFY);
    ShowStatusToast(g_enabled ? L->toastEnabled : L->toastPaused, g_enabled);
}

static void SetDimMode(BOOL dim) {
    const LangStrings *L = GetStrings();
    g_cfg.dimBackground = dim;
    ConfigSave();
    TrayApply(NIM_MODIFY);
    ShowStatusToast(dim ? L->toastModeDim : L->toastModeNoDim, g_enabled);
}

static void SetShape(ShapeType shape) {
    const LangStrings *L = GetStrings();
    g_cfg.shape = (shape >= 0 && shape < SHAPE_COUNT) ? shape : SHAPE_RECT;
    ConfigSave();
    TrayApply(NIM_MODIFY);

    wchar_t msg[96];
    swprintf(msg, 96, L->toastShapeFmt, L->shapeNames[g_cfg.shape]);
    ShowStatusToast(msg, g_enabled);
}

static void SetBorderColor(uint32_t rgb, const wchar_t *label) {
    const LangStrings *L = GetStrings();
    g_cfg.borderRGB = rgb & 0xFFFFFFu;
    ConfigSave();
    TrayApply(NIM_MODIFY);

    wchar_t msg[96];
    if (label) {
        swprintf(msg, 96, L->toastColorFmt, label);
    } else {
        swprintf(msg, 96, L->toastColorHexFmt, (unsigned int)g_cfg.borderRGB);
    }
    ShowStatusToast(msg, g_enabled);
}

static void SetBorderWidth(int px) {
    const LangStrings *L = GetStrings();
    g_cfg.borderWidth = ClampInt(px, BORDER_WIDTH_MIN, BORDER_WIDTH_MAX);
    ConfigSave();
    TrayApply(NIM_MODIFY);

    wchar_t msg[96];
    swprintf(msg, 96, L->toastWidthFmt, g_cfg.borderWidth);
    ShowStatusToast(msg, g_enabled);
}

static void SetFadePreset(int idx) {
    const LangStrings *L = GetStrings();
    g_cfg.fadePreset = ClampInt(idx, 0, FADE_PRESET_COUNT - 1);
    ConfigSave();
    TrayApply(NIM_MODIFY);

    wchar_t msg[96];
    swprintf(msg, 96, L->toastFadeFmt, L->fadeNames[g_cfg.fadePreset]);
    ShowStatusToast(msg, g_enabled);
}

static void SetLanguage(LangMode mode) {
    g_cfg.langMode = (mode >= 0 && mode < LANG_COUNT) ? mode : LANG_AUTO;
    ConfigSave();
    TrayApply(NIM_MODIFY);

    const LangStrings *L = GetStrings();
    wchar_t msg[96];
    swprintf(msg, 96, L->toastLangFmt,
             (g_cfg.langMode == LANG_AUTO) ? L->langAutoMenu : L->langDisplayName);
    ShowStatusToast(msg, g_enabled);
}

static void PickCustomColor(void) {
    if (g_modalDialogOpen) return;
    g_modalDialogOpen = TRUE;

    CHOOSECOLORW cc;
    ZeroMemory(&cc, sizeof(cc));
    cc.lStructSize  = sizeof(cc);
    cc.hwndOwner    = g_hwndMain;
    cc.rgbResult    = Rgb24ToColorRef(g_cfg.borderRGB);
    cc.lpCustColors = g_customColors;
    cc.Flags        = CC_FULLOPEN | CC_RGBINIT;

    SetForegroundWindow(g_hwndMain);
    BOOL picked = ChooseColorW(&cc);
    g_modalDialogOpen = FALSE;

    if (picked) {
        SetBorderColor(ColorRefToRgb24(cc.rgbResult), NULL);
    }
}

static void PickCustomWidth(void) {
    if (g_modalDialogOpen) return;
    g_modalDialogOpen = TRUE;

    int chosenPx = g_cfg.borderWidth;
    BOOL ok = ShowCustomWidthDialog(g_cfg.borderWidth, &chosenPx);
    g_modalDialogOpen = FALSE;

    if (ok) {
        SetBorderWidth(chosenPx);
    }
}

static void ShowTrayMenu(void) {
    const LangStrings *L = GetStrings();
    POINT pt;
    GetCursorPos(&pt);

    HMENU hMenu      = CreatePopupMenu();
    HMENU hModeMenu  = CreatePopupMenu();
    HMENU hShapeMenu = CreatePopupMenu();
    HMENU hColorMenu = CreatePopupMenu();
    HMENU hWidthMenu = CreatePopupMenu();
    HMENU hFadeMenu  = CreatePopupMenu();
    HMENU hLangMenu  = CreatePopupMenu();
    if (!hMenu || !hModeMenu || !hShapeMenu || !hColorMenu || !hWidthMenu || !hFadeMenu || !hLangMenu) {
        if (hMenu)      DestroyMenu(hMenu);
        if (hModeMenu)  DestroyMenu(hModeMenu);
        if (hShapeMenu) DestroyMenu(hShapeMenu);
        if (hColorMenu) DestroyMenu(hColorMenu);
        if (hWidthMenu) DestroyMenu(hWidthMenu);
        if (hFadeMenu)  DestroyMenu(hFadeMenu);
        if (hLangMenu)  DestroyMenu(hLangMenu);
        return;
    }

    /* Mask Mode */
    AppendMenuW(hModeMenu, MF_STRING, IDM_MODE_DIM,   L->modeDimMenu);
    AppendMenuW(hModeMenu, MF_STRING, IDM_MODE_NODIM, L->modeNoDimMenu);
    CheckMenuRadioItem(hModeMenu, IDM_MODE_DIM, IDM_MODE_NODIM,
                       g_cfg.dimBackground ? IDM_MODE_DIM : IDM_MODE_NODIM, MF_BYCOMMAND);

    /* Shape */
    for (int i = 0; i < SHAPE_COUNT; ++i) {
        AppendMenuW(hShapeMenu, MF_STRING, (UINT)(IDM_SHAPE_RECT + i), L->shapeNames[i]);
    }
    CheckMenuRadioItem(hShapeMenu, IDM_SHAPE_RECT, IDM_SHAPE_CIRCLE,
                       (UINT)(IDM_SHAPE_RECT + ClampInt((int)g_cfg.shape, 0, SHAPE_COUNT - 1)), MF_BYCOMMAND);

    /* Border Color */
    UINT matchedColorCmd = IDM_COLOR_CUSTOM;
    for (int i = 0; i < COLOR_PRESET_COUNT; ++i) {
        UINT cmd = (UINT)(IDM_COLOR_BASE + i);
        AppendMenuW(hColorMenu, MF_STRING, cmd, L->colorNames[i]);
        if (g_cfg.borderRGB == kColorPresetRGBs[i]) {
            matchedColorCmd = cmd;
        }
    }
    AppendMenuW(hColorMenu, MF_SEPARATOR, 0, NULL);
    wchar_t customColorLabel[64];
    if (matchedColorCmd == IDM_COLOR_CUSTOM) {
        swprintf(customColorLabel, 64, L->colorCustomFmt, (unsigned int)g_cfg.borderRGB);
    } else {
        lstrcpynW(customColorLabel, L->colorCustom, 64);
    }
    AppendMenuW(hColorMenu, MF_STRING, IDM_COLOR_CUSTOM, customColorLabel);
    CheckMenuRadioItem(hColorMenu, IDM_COLOR_BASE, IDM_COLOR_CUSTOM, matchedColorCmd, MF_BYCOMMAND);

    /* Border Width */
    UINT matchedWidthCmd = IDM_WIDTH_CUSTOM;
    for (int i = 0; i < WIDTH_PRESET_COUNT; ++i) {
        UINT cmd = (UINT)(IDM_WIDTH_BASE + i);
        AppendMenuW(hWidthMenu, MF_STRING, cmd, L->widthNames[i]);
        if (g_cfg.borderWidth == kWidthPresetPx[i]) {
            matchedWidthCmd = cmd;
        }
    }
    AppendMenuW(hWidthMenu, MF_SEPARATOR, 0, NULL);
    wchar_t customWidthLabel[64];
    if (matchedWidthCmd == IDM_WIDTH_CUSTOM) {
        swprintf(customWidthLabel, 64, L->widthCustomFmt, g_cfg.borderWidth);
    } else {
        lstrcpynW(customWidthLabel, L->widthCustom, 64);
    }
    AppendMenuW(hWidthMenu, MF_STRING, IDM_WIDTH_CUSTOM, customWidthLabel);
    CheckMenuRadioItem(hWidthMenu, IDM_WIDTH_BASE, IDM_WIDTH_CUSTOM, matchedWidthCmd, MF_BYCOMMAND);

    /* Fade-Out */
    for (int i = 0; i < FADE_PRESET_COUNT; ++i) {
        AppendMenuW(hFadeMenu, MF_STRING, (UINT)(IDM_FADE_BASE + i), L->fadeNames[i]);
    }
    CheckMenuRadioItem(hFadeMenu, IDM_FADE_BASE, (UINT)(IDM_FADE_BASE + FADE_PRESET_COUNT - 1),
                       (UINT)(IDM_FADE_BASE + ClampInt(g_cfg.fadePreset, 0, FADE_PRESET_COUNT - 1)),
                       MF_BYCOMMAND);

    /* Language */
    AppendMenuW(hLangMenu, MF_STRING, IDM_LANG_AUTO, L->langAutoMenu);
    AppendMenuW(hLangMenu, MF_STRING, IDM_LANG_ZH,   L->langZhMenu);
    AppendMenuW(hLangMenu, MF_STRING, IDM_LANG_EN,   L->langEnMenu);
    CheckMenuRadioItem(hLangMenu, IDM_LANG_AUTO, IDM_LANG_EN,
                       (UINT)(IDM_LANG_AUTO + ClampInt((int)g_cfg.langMode, 0, LANG_COUNT - 1)),
                       MF_BYCOMMAND);

    /* Root Menu */
    AppendMenuW(hMenu, MF_STRING | (g_enabled ? MF_CHECKED : MF_UNCHECKED), IDM_TOGGLE, L->menuToggle);
    AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)hModeMenu,  L->menuMode);
    AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)hShapeMenu, L->menuShape);
    AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)hColorMenu, L->menuColor);
    AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)hWidthMenu, L->menuWidth);
    AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)hFadeMenu,  L->menuFade);
    AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)hLangMenu,  L->menuLang);
    AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(hMenu, MF_STRING, IDM_EXIT, L->menuExit);
    SetMenuDefaultItem(hMenu, IDM_TOGGLE, FALSE);

    SetForegroundWindow(g_hwndMain);
    TrackPopupMenuEx(hMenu, TPM_RIGHTBUTTON | TPM_LEFTALIGN | TPM_BOTTOMALIGN,
                     pt.x, pt.y, g_hwndMain, NULL);
    PostMessageW(g_hwndMain, WM_NULL, 0, 0);
    DestroyMenu(hMenu);
}

/* ============================================================================
 * Global Low-Level Mouse Hook (< 1 us state machine, never blocks cursor)
 * ============================================================================ */
static LRESULT CALLBACK LowLevelMouseProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode < 0) {
        return CallNextHookEx(NULL, nCode, wParam, lParam);
    }

    const MSLLHOOKSTRUCT *ms = (const MSLLHOOKSTRUCT *)lParam;
    if (ms->dwExtraInfo == SPOTLIGHT_EXTRA_INFO) {
        return CallNextHookEx(NULL, nCode, wParam, lParam);
    }

    if (wParam == WM_RBUTTONUP && g_state == STATE_SUPPRESS_UP) {
        g_state = STATE_IDLE;
        return 1;
    }

    if (!g_enabled || g_modalDialogOpen) {
        return CallNextHookEx(NULL, nCode, wParam, lParam);
    }

    switch (wParam) {
    case WM_RBUTTONDOWN: {
        if ((GetAsyncKeyState(VK_LBUTTON) & 0x8000) ||
            (GetAsyncKeyState(VK_SHIFT)   & 0x8000) ||
            (GetAsyncKeyState(VK_CONTROL) & 0x8000) ||
            (GetAsyncKeyState(VK_MENU)    & 0x8000) ||
            (GetAsyncKeyState(VK_LWIN)    & 0x8000) ||
            (GetAsyncKeyState(VK_RWIN)    & 0x8000)) {
            return CallNextHookEx(NULL, nCode, wParam, lParam);
        }
        if (g_state == STATE_DRAGGING) {
            PostMessageW(g_hwndMain, WM_APP_END_DRAG, 0, 0);
        }
        g_startPt      = ms->pt;
        g_curPt        = ms->pt;
        g_updatePosted = FALSE;
        g_state        = STATE_PENDING;
        return 1;
    }

    case WM_MOUSEMOVE: {
        if (g_state == STATE_PENDING) {
            int dx = ms->pt.x - g_startPt.x;
            int dy = ms->pt.y - g_startPt.y;
            if (dx * dx + dy * dy >= DRAG_THRESHOLD_PX * DRAG_THRESHOLD_PX) {
                g_state        = STATE_DRAGGING;
                g_curPt        = ms->pt;
                g_updatePosted = FALSE;
                PostMessageW(g_hwndMain, WM_APP_BEGIN_DRAG, 0, 0);
            }
        } else if (g_state == STATE_DRAGGING) {
            g_curPt = ms->pt;
            if (!g_updatePosted) {
                g_updatePosted = TRUE;
                PostMessageW(g_hwndMain, WM_APP_UPDATE_DRAG, 0, 0);
            }
        }
        return CallNextHookEx(NULL, nCode, wParam, lParam);
    }

    case WM_RBUTTONUP: {
        if (g_state == STATE_PENDING) {
            g_state = STATE_IDLE;
            PostMessageW(g_hwndMain, WM_APP_REPLAY_RCLK, 0, 0);
            return 1;
        }
        if (g_state == STATE_DRAGGING) {
            g_state        = STATE_IDLE;
            g_updatePosted = FALSE;
            PostMessageW(g_hwndMain, WM_APP_END_DRAG, 0, 0);
            return 1;
        }
        return CallNextHookEx(NULL, nCode, wParam, lParam);
    }

    default:
        return CallNextHookEx(NULL, nCode, wParam, lParam);
    }
}

static void ReplayNativeRightClick(void) {
    INPUT inputs[2];
    ZeroMemory(inputs, sizeof(inputs));

    inputs[0].type           = INPUT_MOUSE;
    inputs[0].mi.dwFlags     = MOUSEEVENTF_RIGHTDOWN;
    inputs[0].mi.dwExtraInfo = SPOTLIGHT_EXTRA_INFO;

    inputs[1].type           = INPUT_MOUSE;
    inputs[1].mi.dwFlags     = MOUSEEVENTF_RIGHTUP;
    inputs[1].mi.dwExtraInfo = SPOTLIGHT_EXTRA_INFO;

    SendInput(2, inputs, sizeof(INPUT));
}

/* ============================================================================
 * Main Hidden Window Procedure
 * ============================================================================ */
static LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == g_wmTaskbarCreated && g_wmTaskbarCreated != 0) {
        TrayApply(NIM_ADD);
        return 0;
    }

    switch (msg) {
    case WM_APP_BEGIN_DRAG:
        if (g_state == STATE_DRAGGING) {
            OverlayBegin(g_startPt, g_curPt);
        }
        return 0;

    case WM_APP_UPDATE_DRAG:
        g_updatePosted = FALSE;
        if (g_state == STATE_DRAGGING) {
            OverlayUpdate(g_startPt, g_curPt);
        }
        return 0;

    case WM_APP_END_DRAG:
        OverlayStartFadeOrEnd();
        return 0;

    case WM_APP_REPLAY_RCLK:
        ReplayNativeRightClick();
        return 0;

    case WM_APP_SHOW_STATUS: {
        const LangStrings *L = GetStrings();
        wchar_t buf[128];
        swprintf(buf, 128, L->toastStatusFmt,
                 g_enabled ? L->stateRunning : L->stateOff,
                 g_cfg.dimBackground ? L->modeDimShort : L->modeNoDimShort,
                 L->shapeNames[ClampInt((int)g_cfg.shape, 0, SHAPE_COUNT - 1)],
                 g_cfg.borderWidth);
        ShowStatusToast(buf, g_enabled);
        return 0;
    }

    case WM_HOTKEY:
        if (wParam == HOTKEY_ID_TOGGLE) {
            ToggleEnabled();
        } else if (wParam == HOTKEY_ID_MODE) {
            SetDimMode(!g_cfg.dimBackground);
        } else if (wParam == HOTKEY_ID_SHAPE) {
            SetShape((ShapeType)(((int)g_cfg.shape + 1) % (int)SHAPE_COUNT));
        }
        return 0;

    case WM_TIMER:
        if (wParam == TIMER_HIDE_TOAST) {
            KillTimer(hwnd, TIMER_HIDE_TOAST);
            ShowWindow(g_hwndToast, SW_HIDE);
        } else if (wParam == TIMER_FADE_OVERLAY) {
            OverlayTickFade();
        }
        return 0;

    case WM_APP_TRAY:
        if (LOWORD(lParam) == WM_RBUTTONUP || LOWORD(lParam) == WM_CONTEXTMENU) {
            ShowTrayMenu();
        } else if (LOWORD(lParam) == WM_LBUTTONDBLCLK) {
            ToggleEnabled();
        }
        return 0;

    case WM_COMMAND: {
        UINT cmd = LOWORD(wParam);
        const LangStrings *L = GetStrings();
        if (cmd == IDM_TOGGLE) {
            ToggleEnabled();
        } else if (cmd == IDM_EXIT) {
            DestroyWindow(hwnd);
        } else if (cmd == IDM_MODE_DIM) {
            SetDimMode(TRUE);
        } else if (cmd == IDM_MODE_NODIM) {
            SetDimMode(FALSE);
        } else if (cmd >= IDM_SHAPE_RECT && cmd <= IDM_SHAPE_CIRCLE) {
            SetShape((ShapeType)(cmd - IDM_SHAPE_RECT));
        } else if (cmd >= IDM_COLOR_BASE && cmd < (UINT)(IDM_COLOR_BASE + COLOR_PRESET_COUNT)) {
            int idx = (int)(cmd - IDM_COLOR_BASE);
            SetBorderColor(kColorPresetRGBs[idx], L->colorNames[idx]);
        } else if (cmd == IDM_COLOR_CUSTOM) {
            PickCustomColor();
        } else if (cmd >= IDM_WIDTH_BASE && cmd < (UINT)(IDM_WIDTH_BASE + WIDTH_PRESET_COUNT)) {
            int idx = (int)(cmd - IDM_WIDTH_BASE);
            SetBorderWidth(kWidthPresetPx[idx]);
        } else if (cmd == IDM_WIDTH_CUSTOM) {
            PickCustomWidth();
        } else if (cmd >= IDM_FADE_BASE && cmd < (UINT)(IDM_FADE_BASE + FADE_PRESET_COUNT)) {
            int idx = (int)(cmd - IDM_FADE_BASE);
            SetFadePreset(idx);
        } else if (cmd >= IDM_LANG_AUTO && cmd <= IDM_LANG_EN) {
            SetLanguage((LangMode)(cmd - IDM_LANG_AUTO));
        }
        return 0;
    }

    case WM_DESTROY:
        KillTimer(hwnd, TIMER_HIDE_TOAST);
        UnregisterHotKey(hwnd, HOTKEY_ID_TOGGLE);
        UnregisterHotKey(hwnd, HOTKEY_ID_MODE);
        UnregisterHotKey(hwnd, HOTKEY_ID_SHAPE);
        OverlayEnd();
        TrayRemove();
        PostQuitMessage(0);
        return 0;

    default:
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

/* ============================================================================
 * Entry Point
 * ============================================================================ */
int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, PWSTR lpCmdLine, int nCmdShow) {
    (void)hPrevInstance;
    (void)lpCmdLine;
    (void)nCmdShow;

    EnablePerMonitorDpiAwareness();

    HANDLE hMutex = CreateMutexW(NULL, TRUE, L"Local\\ScreenSpotlight_SingleInstance_v1");
    if (!hMutex || GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND hwndExisting = FindWindowW(L"ScreenSpotlightMainClass", L"ScreenSpotlight");
        if (hwndExisting) {
            PostMessageW(hwndExisting, WM_APP_SHOW_STATUS, 0, 0);
        }
        if (hMutex) CloseHandle(hMutex);
        return 0;
    }

    g_hInst     = hInstance;
    g_maskPARGB = PremultiplyARGB(MASK_COLOR_ARGB);
    for (int i = 0; i < COLOR_PRESET_COUNT && i < 16; ++i) {
        g_customColors[i] = Rgb24ToColorRef(kColorPresetRGBs[i]);
    }

    InitIniPath();
    ConfigLoad();

    SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS);

    g_hIconActive = (HICON)LoadImageW(hInstance, MAKEINTRESOURCEW(IDI_APP_ACTIVE), IMAGE_ICON,
                                      GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR);
    g_hIconPaused = (HICON)LoadImageW(hInstance, MAKEINTRESOURCEW(IDI_APP_PAUSED), IMAGE_ICON,
                                      GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR);

    WNDCLASSEXW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize        = sizeof(wc);
    wc.hInstance     = hInstance;
    wc.lpfnWndProc   = MainWndProc;
    wc.lpszClassName = L"ScreenSpotlightMainClass";
    RegisterClassExW(&wc);

    wc.lpfnWndProc   = DefWindowProcW;
    wc.lpszClassName = L"ScreenSpotlightOverlayClass";
    RegisterClassExW(&wc);

    wc.lpfnWndProc   = ToastWndProc;
    wc.lpszClassName = L"ScreenSpotlightToastClass";
    RegisterClassExW(&wc);

    g_hwndMain = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                                 L"ScreenSpotlightMainClass", L"ScreenSpotlight",
                                 WS_POPUP, 0, 0, 0, 0, NULL, NULL, hInstance, NULL);

    g_hwndOverlay = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE,
        L"ScreenSpotlightOverlayClass", L"",
        WS_POPUP, 0, 0, 1, 1, NULL, NULL, hInstance, NULL);
    if (g_hwndOverlay) {
        SetPropW(g_hwndOverlay, L"NonRudeHWND", (HANDLE)(INT_PTR)1);
    }

    g_hwndToast = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
        L"ScreenSpotlightToastClass", L"",
        WS_POPUP, 0, 0, 1, 1, NULL, NULL, hInstance, NULL);

    if (!g_hwndMain || !g_hwndOverlay || !g_hwndToast) {
        goto cleanup;
    }

    g_wmTaskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    TrayApply(NIM_ADD);
    RegisterHotKey(g_hwndMain, HOTKEY_ID_TOGGLE, HOTKEY_MOD, 'H');
    RegisterHotKey(g_hwndMain, HOTKEY_ID_MODE,   HOTKEY_MOD, 'M');
    RegisterHotKey(g_hwndMain, HOTKEY_ID_SHAPE,  HOTKEY_MOD, 'S');

    g_hMouseHook = SetWindowsHookExW(WH_MOUSE_LL, LowLevelMouseProc, hInstance, 0);
    if (!g_hMouseHook) {
        const LangStrings *L = GetStrings();
        MessageBoxW(NULL, L->errHook, L->appTitle, MB_OK | MB_ICONERROR);
        goto cleanup;
    }

    PostMessageW(g_hwndMain, WM_APP_SHOW_STATUS, 0, 0);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

cleanup:
    if (g_hMouseHook) {
        UnhookWindowsHookEx(g_hMouseHook);
        g_hMouseHook = NULL;
    }
    OverlayEnd();
    TrayRemove();
    if (g_hwndToast)   DestroyWindow(g_hwndToast);
    if (g_hwndOverlay) {
        RemovePropW(g_hwndOverlay, L"NonRudeHWND");
        DestroyWindow(g_hwndOverlay);
    }
    if (g_hwndMain && IsWindow(g_hwndMain)) DestroyWindow(g_hwndMain);
    if (g_hIconActive) DestroyIcon(g_hIconActive);
    if (g_hIconPaused) DestroyIcon(g_hIconPaused);
    ReleaseMutex(hMutex);
    CloseHandle(hMutex);
    return 0;
}
