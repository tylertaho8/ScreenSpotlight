#Requires AutoHotkey v2.0
#SingleInstance Force
ListLines(false)
SendMode("Input")
ProcessSetPriority("AboveNormal")

; ==============================================================================
; 启用 Per-Monitor DPI Aware v2
; 确保 2K/4K 及多显示器不同缩放比例下，VirtualScreen 与鼠标均为真实物理像素坐标
; ==============================================================================
if !DllCall("user32\SetProcessDpiAwarenessContext", "Ptr", -4, "Int") {
    DllCall("shcore\SetProcessDpiAwareness", "Int", 2, "Int")
}

; ==============================================================================
; 基础配置（按需调整颜色与阈值）
; ==============================================================================
CONFIG := {
    DragThreshold: 10,          ; 区分普通点击与拖拽的移动阈值（物理像素）
    MaskColor:     0x66000000,  ; 40% 透明度黑色遮罩 (ARGB: 0x66 = 102/255 ≈ 40%)
    BorderColor:   0xFFFFD700,  ; 高亮边框颜色 (ARGB: 亮黄 #FFD700；科技蓝可改 0xFF00BFFF)
    BorderWidth:   3,           ; 高亮边框宽度（像素）
    PollInterval:  4,           ; 拖拽期间轮询间隔（毫秒）
    ToggleHotkey:  "^!h",       ; 全局开关快捷键 (Ctrl + Alt + H)
    TipDuration:   1500         ; ToolTip 状态提示停留时长（毫秒）
}

; ==============================================================================
; 全局状态初始化
; ==============================================================================
g_Enabled := true
g_Overlay := SpotlightOverlay(CONFIG)

SetupTrayMenu()
Hotkey(CONFIG.ToggleHotkey, (*) => ToggleEnabled())
OnExit((*) => g_Overlay.Dispose())

#HotIf g_Enabled && !GetKeyState("LButton", "P")
$RButton::HandleRightButton()
#HotIf

HandleRightButton() {
    global g_Enabled, g_Overlay

    GetCursorPos(&startX, &startY)
    lastX := startX
    lastY := startY
    isDragging := false
    timerBoosted := false
    thresholdSq := CONFIG.DragThreshold * CONFIG.DragThreshold

    try {
        while g_Enabled && GetKeyState("RButton", "P") {
            GetCursorPos(&curX, &curY)

            if !isDragging {
                dx := curX - startX
                dy := curY - startY
                if (dx * dx + dy * dy >= thresholdSq) {
                    if !g_Overlay.Begin(startX, startY, curX, curY) {
                        return
                    }
                    isDragging := true
                    lastX := curX
                    lastY := curY
                    DllCall("winmm\timeBeginPeriod", "UInt", 1)
                    timerBoosted := true
                }
            } else if (curX != lastX || curY != lastY) {
                g_Overlay.Update(startX, startY, curX, curY)
                lastX := curX
                lastY := curY
            }

            Sleep(isDragging ? CONFIG.PollInterval : 10)
        }
    } finally {
        if isDragging {
            g_Overlay.End()
        }
        if timerBoosted {
            DllCall("winmm\timeEndPeriod", "UInt", 1)
        }
    }

    if (!isDragging && g_Enabled) {
        Send("{Blind}{RButton}")
    }
}

SetupTrayMenu() {
    tray := A_TrayMenu
    tray.Delete()
    tray.Add("开启/暂停 (Ctrl+Alt+H)", (*) => ToggleEnabled())
    tray.Add()
    tray.Add("退出", (*) => ExitApp())
    tray.Default := "开启/暂停 (Ctrl+Alt+H)"
    UpdateTrayState()
}

ToggleEnabled() {
    global g_Enabled
    g_Enabled := !g_Enabled
    UpdateTrayState()
    ToolTip(g_Enabled ? "演示高亮：已开启" : "演示高亮：已暂停")
    SetTimer(HideToolTip, -CONFIG.TipDuration)
}

UpdateTrayState() {
    global g_Enabled
    tray := A_TrayMenu
    if g_Enabled {
        tray.Check("开启/暂停 (Ctrl+Alt+H)")
        A_IconTip := "演示高亮：已开启 (Ctrl+Alt+H 切换)"
    } else {
        tray.Uncheck("开启/暂停 (Ctrl+Alt+H)")
        A_IconTip := "演示高亮：已暂停 (Ctrl+Alt+H 切换)"
    }
}

HideToolTip() => ToolTip()

GetCursorPos(&x, &y) {
    static pt := Buffer(8, 0)
    DllCall("user32\GetCursorPos", "Ptr", pt.Ptr, "Int")
    x := NumGet(pt, 0, "Int")
    y := NumGet(pt, 4, "Int")
}

class SpotlightOverlay {
    __New(cfg) {
        this.maskColor   := cfg.MaskColor
        this.borderColor := cfg.BorderColor
        this.borderWidth := cfg.BorderWidth

        this.hGdipModule := 0
        this.pToken      := 0
        this.pMaskBrush  := 0
        this.pClearBrush := 0
        this.pBorderPen  := 0

        this.hMemDC      := 0
        this.hBitmap     := 0
        this.hOldBitmap  := 0
        this.pGraphics   := 0

        this.vx := 0, this.vy := 0, this.vw := 0, this.vh := 0
        this.hasPrevBox := false
        this.prevL := 0, this.prevT := 0, this.prevR := 0, this.prevB := 0
        this.disposed := false

        this.ptDst   := Buffer(8, 0)
        this.ptSrc   := Buffer(8, 0)
        this.sz      := Buffer(8, 0)
        this.blend   := Buffer(4, 0)
        NumPut("UChar", 0, "UChar", 0, "UChar", 255, "UChar", 1, this.blend, 0)

        this.InitGdiPlus()

        this.gui := Gui("-Caption -DPIScale +ToolWindow +AlwaysOnTop +E0x08080020")
        this.hwnd := this.gui.Hwnd
        DllCall("user32\SetPropW", "Ptr", this.hwnd, "Str", "NonRudeHWND", "Ptr", 1, "Int")
    }

    InitGdiPlus() {
        this.hGdipModule := DllCall("kernel32\LoadLibrary", "Str", "gdiplus", "Ptr")
        if !this.hGdipModule {
            throw Error("无法加载 gdiplus.dll")
        }

        si := Buffer(A_PtrSize = 8 ? 24 : 16, 0)
        NumPut("UInt", 1, si, 0)
        status := DllCall("gdiplus\GdiplusStartup", "Ptr*", &pToken := 0, "Ptr", si.Ptr, "Ptr", 0, "Int")
        if (status != 0 || !pToken) {
            this.Dispose()
            throw Error("GDI+ 初始化失败，状态码：" status)
        }
        this.pToken := pToken

        DllCall("gdiplus\GdipCreateSolidFill", "UInt", this.maskColor, "Ptr*", &pMask := 0, "Int")
        DllCall("gdiplus\GdipCreateSolidFill", "UInt", 0x00000000, "Ptr*", &pClear := 0, "Int")
        DllCall("gdiplus\GdipCreatePen1", "UInt", this.borderColor, "Float", this.borderWidth, "Int", 2, "Ptr*", &pPen := 0, "Int")

        this.pMaskBrush  := pMask
        this.pClearBrush := pClear
        this.pBorderPen  := pPen
        if (!this.pMaskBrush || !this.pClearBrush || !this.pBorderPen) {
            this.Dispose()
            throw Error("创建 GDI+ 画刷或画笔失败")
        }
    }

    Begin(startX, startY, curX, curY) {
        if !this.CreateSurface() {
            return false
        }

        DllCall("gdiplus\GdipGraphicsClear", "Ptr", this.pGraphics, "UInt", this.maskColor, "Int")
        this.hasPrevBox := false

        this.DrawSelection(startX, startY, curX, curY)
        this.Present()

        DllCall("user32\SetWindowPos", "Ptr", this.hwnd, "Ptr", -1, "Int", 0, "Int", 0, "Int", 0, "Int", 0, "UInt", 0x0053)
        return true
    }

    Update(startX, startY, curX, curY) {
        if !this.pGraphics {
            return
        }
        this.DrawSelection(startX, startY, curX, curY)
        this.Present()
    }

    End() {
        if this.hwnd {
            DllCall("user32\ShowWindow", "Ptr", this.hwnd, "Int", 0)
        }
        this.ReleaseSurface()
    }

    CreateSurface() {
        this.ReleaseSurface()

        this.vx := DllCall("user32\GetSystemMetrics", "Int", 76, "Int")
        this.vy := DllCall("user32\GetSystemMetrics", "Int", 77, "Int")
        this.vw := DllCall("user32\GetSystemMetrics", "Int", 78, "Int")
        this.vh := DllCall("user32\GetSystemMetrics", "Int", 79, "Int")
        if (this.vh > 4) {
            this.vy += 1
            this.vh -= 2
        }
        if (this.vw <= 0 || this.vh <= 0) {
            return false
        }

        hScreenDC := DllCall("user32\GetDC", "Ptr", 0, "Ptr")
        if !hScreenDC {
            return false
        }

        try {
            this.hMemDC := DllCall("gdi32\CreateCompatibleDC", "Ptr", hScreenDC, "Ptr")
            if !this.hMemDC {
                return false
            }

            bi := Buffer(44, 0)
            NumPut("UInt", 40, "Int", this.vw, "Int", -this.vh, "UShort", 1, "UShort", 32, "UInt", 0, bi, 0)
            this.hBitmap := DllCall("gdi32\CreateDIBSection"
                , "Ptr", hScreenDC
                , "Ptr", bi.Ptr
                , "UInt", 0
                , "Ptr*", &pBits := 0
                , "Ptr", 0
                , "UInt", 0
                , "Ptr")
        } finally {
            DllCall("user32\ReleaseDC", "Ptr", 0, "Ptr", hScreenDC)
        }

        if !this.hBitmap {
            this.ReleaseSurface()
            return false
        }

        this.hOldBitmap := DllCall("gdi32\SelectObject", "Ptr", this.hMemDC, "Ptr", this.hBitmap, "Ptr")
        status := DllCall("gdiplus\GdipCreateFromHDC", "Ptr", this.hMemDC, "Ptr*", &pGraphics := 0, "Int")
        if (status != 0 || !pGraphics) {
            this.ReleaseSurface()
            return false
        }
        this.pGraphics := pGraphics

        DllCall("gdiplus\GdipSetSmoothingMode", "Ptr", this.pGraphics, "Int", 3, "Int")
        return true
    }

    DrawSelection(startX, startY, curX, curY) {
        x1 := Max(0, Min(this.vw, Min(startX, curX) - this.vx))
        y1 := Max(0, Min(this.vh, Min(startY, curY) - this.vy))
        x2 := Max(0, Min(this.vw, Max(startX, curX) - this.vx))
        y2 := Max(0, Min(this.vh, Max(startY, curY) - this.vy))
        rx := x1, ry := y1, rw := x2 - x1, rh := y2 - y1

        bw := this.borderWidth
        outerL := Max(0, rx - bw)
        outerT := Max(0, ry - bw)
        outerR := Min(this.vw, rx + rw + bw)
        outerB := Min(this.vh, ry + rh + bw)

        currL := Max(0, outerL - 2)
        currT := Max(0, outerT - 2)
        currR := Min(this.vw, outerR + 2)
        currB := Min(this.vh, outerB + 2)

        DllCall("gdiplus\GdipSetCompositingMode", "Ptr", this.pGraphics, "Int", 1, "Int")

        if this.hasPrevBox {
            DllCall("gdiplus\GdipFillRectangleI"
                , "Ptr", this.pGraphics
                , "Ptr", this.pMaskBrush
                , "Int", this.prevL
                , "Int", this.prevT
                , "Int", this.prevR - this.prevL
                , "Int", this.prevB - this.prevT
                , "Int")
        }

        if (rw > 0 && rh > 0) {
            DllCall("gdiplus\GdipFillRectangleI"
                , "Ptr", this.pGraphics
                , "Ptr", this.pClearBrush
                , "Int", rx
                , "Int", ry
                , "Int", rw
                , "Int", rh
                , "Int")
        }

        outerW := outerR - outerL
        outerH := outerB - outerT
        if (outerW >= bw && outerH >= bw) {
            DllCall("gdiplus\GdipSetCompositingMode", "Ptr", this.pGraphics, "Int", 0, "Int")
            bx := outerL - 0.5 + bw / 2.0
            by := outerT - 0.5 + bw / 2.0
            DllCall("gdiplus\GdipDrawRectangle"
                , "Ptr", this.pGraphics
                , "Ptr", this.pBorderPen
                , "Float", bx
                , "Float", by
                , "Float", outerW - bw
                , "Float", outerH - bw
                , "Int")
        }

        this.prevL := currL, this.prevT := currT, this.prevR := currR, this.prevB := currB
        this.hasPrevBox := true
    }

    Present() {
        NumPut("Int", this.vx, "Int", this.vy, this.ptDst, 0)
        NumPut("Int", this.vw, "Int", this.vh, this.sz, 0)
        DllCall("user32\UpdateLayeredWindow"
            , "Ptr", this.hwnd
            , "Ptr", 0
            , "Ptr", this.ptDst.Ptr
            , "Ptr", this.sz.Ptr
            , "Ptr", this.hMemDC
            , "Ptr", this.ptSrc.Ptr
            , "UInt", 0
            , "Ptr", this.blend.Ptr
            , "UInt", 2
            , "Int")
    }

    ReleaseSurface() {
        if this.pGraphics {
            DllCall("gdiplus\GdipDeleteGraphics", "Ptr", this.pGraphics, "Int")
            this.pGraphics := 0
        }
        if (this.hMemDC && this.hOldBitmap) {
            DllCall("gdi32\SelectObject", "Ptr", this.hMemDC, "Ptr", this.hOldBitmap, "Ptr")
            this.hOldBitmap := 0
        }
        if this.hBitmap {
            DllCall("gdi32\DeleteObject", "Ptr", this.hBitmap, "Ptr")
            this.hBitmap := 0
        }
        if this.hMemDC {
            DllCall("gdi32\DeleteDC", "Ptr", this.hMemDC, "Ptr")
            this.hMemDC := 0
        }
        this.hasPrevBox := false
    }

    Dispose() {
        if this.disposed {
            return
        }
        this.disposed := true

        this.End()

        if this.pBorderPen {
            DllCall("gdiplus\GdipDeletePen", "Ptr", this.pBorderPen, "Int")
            this.pBorderPen := 0
        }
        if this.pClearBrush {
            DllCall("gdiplus\GdipDeleteBrush", "Ptr", this.pClearBrush, "Int")
            this.pClearBrush := 0
        }
        if this.pMaskBrush {
            DllCall("gdiplus\GdipDeleteBrush", "Ptr", this.pMaskBrush, "Int")
            this.pMaskBrush := 0
        }
        if this.gui {
            this.gui.Destroy()
            this.gui := 0
            this.hwnd := 0
        }
        if this.pToken {
            DllCall("gdiplus\GdiplusShutdown", "Ptr", this.pToken)
            this.pToken := 0
        }
        if this.hGdipModule {
            DllCall("kernel32\FreeLibrary", "Ptr", this.hGdipModule, "Int")
            this.hGdipModule := 0
        }
    }

    __Delete() => this.Dispose()
}
