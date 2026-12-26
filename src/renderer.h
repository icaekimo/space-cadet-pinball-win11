#pragma once

#include "physics.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace pinball {

class PinballRenderer {
public:
    PinballRenderer();
    ~PinballRenderer();

    bool init(HWND hwnd);
    void shutdown();

    void render(HDC targetDc, int clientW, int clientH, const PinballGame& game, bool muted);

    // Map client pixel coordinates to logical canvas coordinates (for mouse plunger dragging)
    bool clientToLogical(int clientX, int clientY, int clientW, int clientH, Vec2& outLogical) const;

private:
    void buildStaticBackground();
    void drawDynamicPlayfield(void* gfxPtr, const PinballGame& game);
    void drawHudPanel(void* gfxPtr, const PinballGame& game, bool muted);
    void drawOverlays(void* gfxPtr, const PinballGame& game);

    ULONG_PTR gdiplusToken_ = 0;
    bool gdiplusStarted_ = false;

    HDC bgDc_ = nullptr;
    HBITMAP bgBmp_ = nullptr;
    HBITMAP bgOldBmp_ = nullptr;

    HDC frameDc_ = nullptr;
    HBITMAP frameBmp_ = nullptr;
    HBITMAP frameOldBmp_ = nullptr;

    int canvasW_ = static_cast<int>(CANVAS_W);
    int canvasH_ = static_cast<int>(CANVAS_H);
};

} // namespace pinball
