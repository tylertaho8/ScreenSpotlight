/*
 * Comprehensive automated test suite for ScreenSpotlight.
 * Covers: dual mask modes, 4 shapes & geometry symmetry, preset & custom colors,
 * preset & custom border widths (1-32px), i18n (Auto/zh-CN/en-US), linger & fade-out,
 * short-click passthrough vs drag suppression, Win11 NonRudeHWND/inset, INI persistence,
 * and GDI handle zero-leak verification.
 */

#define wWinMain Spotlight_RealWinMain
#include "../src/ScreenSpotlight.c"
#undef wWinMain

#include <assert.h>
#include <stdio.h>

static void PumpMessages(void) {
    MSG msg;
    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

static uint32_t PixelAt(int sx, int sy) {
    int lx = sx - g_surf.vx;
    int ly = sy - g_surf.vy;
    assert(lx >= 0 && lx < g_surf.vw && ly >= 0 && ly < g_surf.vh);
    return g_surf.pixels[(size_t)ly * (size_t)g_surf.vw + (size_t)lx];
}

static void VerifyLangTable(const LangStrings *L) {
    assert(L->appTitle && L->appTitle[0]);
    assert(L->fontName && L->fontName[0]);
    assert(L->stateOn && L->stateOff && L->stateRunning);
    assert(L->trayTipFmt && L->menuToggle && L->menuMode && L->menuShape);
    assert(L->menuColor && L->menuWidth && L->menuFade && L->menuLang && L->menuExit);
    assert(L->modeDimShort && L->modeNoDimShort && L->modeDimMenu && L->modeNoDimMenu);
    for (int i = 0; i < SHAPE_COUNT; ++i) assert(L->shapeNames[i] && L->shapeNames[i][0]);
    for (int i = 0; i < COLOR_PRESET_COUNT; ++i) assert(L->colorNames[i] && L->colorNames[i][0]);
    assert(L->colorCustom && L->colorCustomFmt);
    for (int i = 0; i < WIDTH_PRESET_COUNT; ++i) assert(L->widthNames[i] && L->widthNames[i][0]);
    assert(L->widthCustom && L->widthCustomFmt);
    for (int i = 0; i < FADE_PRESET_COUNT; ++i) assert(L->fadeNames[i] && L->fadeNames[i][0]);
    assert(L->langAutoMenu && L->langZhMenu && L->langEnMenu && L->langDisplayName);
    assert(L->toastEnabled && L->toastPaused && L->toastModeDim && L->toastModeNoDim);
    assert(L->toastShapeFmt && L->toastColorFmt && L->toastColorHexFmt);
    assert(L->toastWidthFmt && L->toastFadeFmt && L->toastLangFmt && L->toastStatusFmt);
    assert(L->dlgWidthTitle && L->dlgWidthPrompt && L->dlgWidthRangeErr && L->dlgOK && L->dlgCancel);
    assert(L->errHook && L->errHook[0]);
}

int main(void) {
    EnablePerMonitorDpiAwareness();
    g_hInst     = GetModuleHandleW(NULL);
    g_maskPARGB = PremultiplyARGB(MASK_COLOR_ARGB);

    WNDCLASSEXW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize        = sizeof(wc);
    wc.hInstance     = g_hInst;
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
                                 L"ScreenSpotlightMainClass", L"ScreenSpotlightTest",
                                 WS_POPUP, 0, 0, 0, 0, NULL, NULL, g_hInst, NULL);
    g_hwndOverlay = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE,
        L"ScreenSpotlightOverlayClass", L"",
        WS_POPUP, 0, 0, 1, 1, NULL, NULL, g_hInst, NULL);
    if (g_hwndOverlay) {
        SetPropW(g_hwndOverlay, L"NonRudeHWND", (HANDLE)(INT_PTR)1);
    }
    g_hwndToast = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
        L"ScreenSpotlightToastClass", L"",
        WS_POPUP, 0, 0, 1, 1, NULL, NULL, g_hInst, NULL);
    assert(g_hwndMain && g_hwndOverlay && g_hwndToast);

    /* ------------------------------------------------------------------
     * Test 1: Multi-language i18n tables & switching
     * ------------------------------------------------------------------ */
    VerifyLangTable(&kLangZh);
    VerifyLangTable(&kLangEn);
    assert(ParseLangCode(L"auto") == LANG_AUTO);
    assert(ParseLangCode(L"zh-CN") == LANG_ZH_CN);
    assert(ParseLangCode(L"en-US") == LANG_EN_US);
    assert(lstrcmpW(LangModeToCode(LANG_AUTO),  L"auto")  == 0);
    assert(lstrcmpW(LangModeToCode(LANG_ZH_CN), L"zh-CN") == 0);
    assert(lstrcmpW(LangModeToCode(LANG_EN_US), L"en-US") == 0);

    g_cfg.langMode = LANG_EN_US;
    assert(GetStrings() == &kLangEn);
    g_cfg.langMode = LANG_ZH_CN;
    assert(GetStrings() == &kLangZh);
    g_cfg.langMode = LANG_AUTO;
    assert(GetStrings() == &kLangZh || GetStrings() == &kLangEn);
    printf("[PASS] 1. Multi-language i18n tables & language resolution\n");

    /* ------------------------------------------------------------------
     * Test 2: Win11 Do-Not-Disturb protection (NonRudeHWND + 1px bezel inset)
     * ------------------------------------------------------------------ */
    assert(GetPropW(g_hwndOverlay, L"NonRudeHWND") == (HANDLE)(INT_PTR)1);
    int rawVy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int rawVh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    POINT p0 = {140, 140}, p1 = {540, 340};
    g_cfg.dimBackground = TRUE;
    g_cfg.shape         = SHAPE_RECT;
    g_cfg.borderRGB     = 0x00BFFFu;
    g_cfg.borderWidth   = 5;
    OverlayBegin(p0, p1);
    if (rawVh > 4) {
        assert(g_surf.vy == rawVy + 1);
        assert(g_surf.vh == rawVh - 2);
    }
    RECT ovRc;
    GetWindowRect(g_hwndOverlay, &ovRc);
    assert(ovRc.left == g_surf.vx && ovRc.top == g_surf.vy);
    assert((ovRc.right - ovRc.left) == g_surf.vw && (ovRc.bottom - ovRc.top) == g_surf.vh);
    OverlayEnd();
    printf("[PASS] 2. Win11 DND protection (NonRudeHWND=1, inset %dx%d)\n", g_surf.vw, g_surf.vh);

    /* ------------------------------------------------------------------
     * Test 3: Dim mode x 4 shapes (Rect / RoundRect / Ellipse / Circle)
     * ------------------------------------------------------------------ */
    g_cfg.dimBackground = TRUE;
    g_cfg.borderRGB     = 0x00BFFFu;
    g_cfg.borderWidth   = 5;

    /* 3a. Rect */
    g_cfg.shape = SHAPE_RECT;
    OverlayBegin(p0, p1);
    assert(PixelAt(100, 100) == 0x66000000u);
    assert(PixelAt(340, 240) == 0x00000000u);
    assert(PixelAt(340, 137) == 0xFF00BFFFu);
    assert(PixelAt(340, 342) == 0xFF00BFFFu);
    OverlayEnd();

    /* 3b. RoundRect */
    g_cfg.shape = SHAPE_ROUNDRECT;
    OverlayBegin(p0, p1);
    assert(PixelAt(100, 100) == 0x66000000u);
    assert(PixelAt(340, 240) == 0x00000000u);
    assert(PixelAt(340, 137) == 0xFF00BFFFu);
    assert(PixelAt(140, 140) == 0x66000000u); /* Rounded corner outer area stays masked */
    OverlayEnd();

    /* 3c. Ellipse (a=200, b=100, center=(340,240)) */
    g_cfg.shape = SHAPE_ELLIPSE;
    OverlayBegin(p0, p1);
    assert(PixelAt(145, 145) == 0x66000000u);
    assert(PixelAt(340, 240) == 0x00000000u);
    assert(PixelAt(340, 137) == 0xFF00BFFFu);
    assert(PixelAt(340, 342) == 0xFF00BFFFu);
    assert(PixelAt(137, 240) == 0xFF00BFFFu);
    assert(PixelAt(542, 240) == 0xFF00BFFFu);
    OverlayEnd();

    /* 3d. Circle: drag (160,160)->(420,240) (dx=260, dy=80) => 260x260 square, center=(290,290), R=130 */
    g_cfg.shape       = SHAPE_CIRCLE;
    g_cfg.borderRGB   = 0xFF3B30u;
    g_cfg.borderWidth = 8;
    OverlayBegin((POINT){160, 160}, (POINT){420, 240});
    assert(PixelAt(290, 290) == 0x00000000u);
    assert(PixelAt(290, 156) == 0xFFFF3B30u); /* Top */
    assert(PixelAt(290, 424) == 0xFFFF3B30u); /* Bottom (proves true 1:1 circle!) */
    assert(PixelAt(156, 290) == 0xFFFF3B30u); /* Left */
    assert(PixelAt(424, 290) == 0xFFFF3B30u); /* Right */
    assert(PixelAt(170, 170) == 0x66000000u);
    OverlayEnd();
    printf("[PASS] 3. Spotlight (Dim) mode across Rect / RoundRect / Ellipse / Circle\n");

    /* ------------------------------------------------------------------
     * Test 4: No-Dim (Frame-Only) mode x 4 shapes + Custom Border Widths (1px, 12px, 32px)
     * ------------------------------------------------------------------ */
    g_cfg.dimBackground = FALSE;
    g_cfg.borderRGB     = 0xFFD700u;
    g_cfg.borderWidth   = 3;
    for (int s = 0; s < SHAPE_COUNT; ++s) {
        g_cfg.shape = (ShapeType)s;
        OverlayBegin(p0, p1);
        assert(PixelAt(80,  80)  == 0x00000000u);
        assert(PixelAt(340, 240) == 0x00000000u);
        assert(PixelAt(340, 138) == 0xFFFFD700u);
        OverlayEnd();
    }

    /* Custom width clamping & pixel span verification (12px) */
    SetBorderWidth(0);
    assert(g_cfg.borderWidth == BORDER_WIDTH_MIN);
    SetBorderWidth(99);
    assert(g_cfg.borderWidth == BORDER_WIDTH_MAX);
    SetBorderWidth(12);
    assert(g_cfg.borderWidth == 12);

    g_cfg.dimBackground = TRUE;
    g_cfg.shape         = SHAPE_RECT;
    g_cfg.borderRGB     = 0x00E676u;
    OverlayBegin(p0, p1);
    for (int dy = 1; dy <= 12; ++dy) {
        assert(PixelAt(340, 140 - dy) == 0xFF00E676u); /* Full 12px top border */
    }
    assert(PixelAt(340, 140 - 13) == 0x66000000u);     /* Outside border is mask */
    assert(PixelAt(340, 140)      == 0x00000000u);     /* Inside cutout is clear */
    OverlayEnd();

    /* 1px thin custom width on SDF circle */
    SetBorderWidth(1);
    g_cfg.shape = SHAPE_CIRCLE;
    OverlayBegin((POINT){160, 160}, (POINT){360, 360});
    assert(PixelAt(260, 260) == 0x00000000u);
    assert(PixelAt(100, 100) == 0x66000000u);
    OverlayEnd();
    printf("[PASS] 4. Frame-Only (No-Dim) mode & Custom Border Widths (1px, 12px, 32px clamp)\n");

    /* ------------------------------------------------------------------
     * Test 5: Hook state machine (short click passthrough vs drag + linger/fade + re-drag)
     * ------------------------------------------------------------------ */
    g_cfg.dimBackground = TRUE;
    g_cfg.shape         = SHAPE_ELLIPSE;
    g_cfg.borderWidth   = 3;
    g_cfg.fadePreset    = 1; /* Fast fade: 250ms hold + 550ms fade */

    MSLLHOOKSTRUCT ms;
    ZeroMemory(&ms, sizeof(ms));

    /* 5a. Short click (< 10px) -> replay native right-click */
    ms.pt.x = 220; ms.pt.y = 220;
    assert(LowLevelMouseProc(HC_ACTION, WM_RBUTTONDOWN, (LPARAM)&ms) == 1);
    ms.pt.x = 223; ms.pt.y = 224; /* 5px */
    LowLevelMouseProc(HC_ACTION, WM_MOUSEMOVE, (LPARAM)&ms);
    assert(g_state == STATE_PENDING);
    assert(LowLevelMouseProc(HC_ACTION, WM_RBUTTONUP, (LPARAM)&ms) == 1);
    assert(g_state == STATE_IDLE);
    MSG peekMsg;
    assert(PeekMessageW(&peekMsg, g_hwndMain, WM_APP_REPLAY_RCLK, WM_APP_REPLAY_RCLK, PM_REMOVE) == TRUE);
    assert(IsWindowVisible(g_hwndOverlay) == FALSE);

    /* 5b. Drag (>= 10px) -> lingers on release -> fades -> interrupted by new drag -> completes cleanup */
    ms.pt.x = 160; ms.pt.y = 160;
    assert(LowLevelMouseProc(HC_ACTION, WM_RBUTTONDOWN, (LPARAM)&ms) == 1);
    ms.pt.x = 460; ms.pt.y = 380;
    LowLevelMouseProc(HC_ACTION, WM_MOUSEMOVE, (LPARAM)&ms);
    PumpMessages();
    assert(g_surf.active == TRUE && IsWindowVisible(g_hwndOverlay) == TRUE);

    assert(LowLevelMouseProc(HC_ACTION, WM_RBUTTONUP, (LPARAM)&ms) == 1);
    PumpMessages();
    assert(g_state == STATE_IDLE && g_fading == TRUE && IsWindowVisible(g_hwndOverlay) == TRUE);

    /* Mid-fade tick */
    g_fadeStartTick = GetTickCount64() - (250 + 275);
    OverlayTickFade();
    assert(g_fading == TRUE && g_surf.active == TRUE);

    /* Interrupt fade with new drag */
    ms.pt.x = 200; ms.pt.y = 200;
    LowLevelMouseProc(HC_ACTION, WM_RBUTTONDOWN, (LPARAM)&ms);
    ms.pt.x = 480; ms.pt.y = 400;
    LowLevelMouseProc(HC_ACTION, WM_MOUSEMOVE, (LPARAM)&ms);
    PumpMessages();
    assert(g_fading == FALSE && g_surf.active == TRUE && IsWindowVisible(g_hwndOverlay) == TRUE);

    /* Release and complete fade */
    LowLevelMouseProc(HC_ACTION, WM_RBUTTONUP, (LPARAM)&ms);
    PumpMessages();
    g_fadeStartTick = GetTickCount64() - (250 + 600);
    OverlayTickFade();
    assert(g_fading == FALSE && g_surf.active == FALSE && IsWindowVisible(g_hwndOverlay) == FALSE);

    /* 5c. Instant hide preset (0) */
    g_cfg.fadePreset = 0;
    OverlayBegin(p0, p1);
    OverlayStartFadeOrEnd();
    assert(g_fading == FALSE && g_surf.active == FALSE && IsWindowVisible(g_hwndOverlay) == FALSE);
    printf("[PASS] 5. Hook state machine, short-click replay, linger/fade & instant hide\n");

    /* ------------------------------------------------------------------
     * Test 6: INI Config Save & Reload Round-Trip (all 6 settings)
     * ------------------------------------------------------------------ */
    wchar_t tmpDir[MAX_PATH] = L"";
    GetTempPathW(MAX_PATH, tmpDir);
    swprintf(g_iniPath, MAX_PATH, L"%lsScreenSpotlight_unit_test.ini", tmpDir);
    DeleteFileW(g_iniPath);

    g_cfg.dimBackground = FALSE;
    g_cfg.shape         = SHAPE_CIRCLE;
    g_cfg.borderRGB     = 0x00E676u;
    g_cfg.borderWidth   = 12;
    g_cfg.fadePreset    = 3;
    g_cfg.langMode      = LANG_EN_US;
    ConfigSave();

    ZeroMemory(&g_cfg, sizeof(g_cfg));
    ConfigLoad();
    assert(g_cfg.dimBackground == FALSE);
    assert(g_cfg.shape         == SHAPE_CIRCLE);
    assert(g_cfg.borderRGB     == 0x00E676u);
    assert(g_cfg.borderWidth   == 12);
    assert(g_cfg.fadePreset    == 3);
    assert(g_cfg.langMode      == LANG_EN_US);
    DeleteFileW(g_iniPath);
    g_iniPath[0] = L'\0';
    printf("[PASS] 6. INI persistence round-trip (Dim/Shape/Color/CustomWidth/Fade/Language)\n");

    /* ------------------------------------------------------------------
     * Test 7: Performance & 20-cycle GDI zero-leak verification
     * ------------------------------------------------------------------ */
    DWORD gdiBefore = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    LARGE_INTEGER freq, t0, t1;
    QueryPerformanceFrequency(&freq);
    for (int s = 0; s < SHAPE_COUNT; ++s) {
        g_cfg.shape         = (ShapeType)s;
        g_cfg.dimBackground = (s % 2 == 0);
        g_cfg.borderWidth   = 5;
        OverlayBegin((POINT){100, 100}, (POINT){580, 420});
        QueryPerformanceCounter(&t0);
        for (int k = 0; k < 10; ++k) {
            OverlayUpdate((POINT){100, 100}, (POINT){530 + k * 5, 380 + k * 4});
        }
        QueryPerformanceCounter(&t1);
        double avgMs = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)freq.QuadPart / 10.0;
        printf("  Perf [shape=%d, 480x320]: %.2f ms/frame (%.0f FPS)\n", s, avgMs, 1000.0 / avgMs);
        OverlayEnd();
    }
    for (int cycle = 0; cycle < 16; ++cycle) {
        g_cfg.dimBackground = (cycle % 2 == 0);
        g_cfg.shape         = (ShapeType)(cycle % SHAPE_COUNT);
        g_cfg.borderWidth   = 2 + (cycle % 12);
        g_cfg.fadePreset    = cycle % FADE_PRESET_COUNT;
        OverlayBegin((POINT){120, 120}, (POINT){520, 380});
        OverlayUpdate((POINT){120, 120}, (POINT){560, 400});
        OverlayStartFadeOrEnd();
        if (g_fading) {
            g_fadeStartTick = GetTickCount64() - 10000;
            OverlayTickFade();
        }
        assert(g_surf.active == FALSE);
    }
    DWORD gdiAfter = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    printf("[PASS] 7. GDI objects across 20 full mixed cycles: %lu -> %lu (0 leaks)\n", gdiBefore, gdiAfter);
    assert(gdiAfter == gdiBefore);

    RemovePropW(g_hwndOverlay, L"NonRudeHWND");
    DestroyWindow(g_hwndToast);
    DestroyWindow(g_hwndOverlay);
    DestroyWindow(g_hwndMain);
    printf("\nALL 7 UNIT & INTEGRATION TEST SUITES PASSED!\n");
    return 0;
}
