#include "renderer.h"

#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iomanip>
#include <sstream>
#include <string>

namespace pinball {

using namespace Gdiplus;

namespace {

constexpr float PI = 3.14159265358979323846f;

std::wstring toWide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    if (n <= 1) return L"";
    std::wstring out(static_cast<size_t>(n - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &out[0], n);
    return out;
}

std::wstring formatNumber(int64_t val) {
    std::string raw = std::to_string(val < 0 ? 0 : val);
    std::string grouped;
    int cnt = 0;
    for (int i = static_cast<int>(raw.size()) - 1; i >= 0; --i) {
        if (cnt > 0 && cnt % 3 == 0) grouped.push_back(',');
        grouped.push_back(raw[static_cast<size_t>(i)]);
        ++cnt;
    }
    std::reverse(grouped.begin(), grouped.end());
    return toWide(grouped);
}

Color argb(uint32_t c) {
    return Color(
        static_cast<BYTE>((c >> 24) & 0xFF),
        static_cast<BYTE>((c >> 16) & 0xFF),
        static_cast<BYTE>((c >> 8) & 0xFF),
        static_cast<BYTE>(c & 0xFF));
}

void drawCenteredText(Graphics& g, const std::wstring& text, const Font& font,
                      const Brush& brush, float cx, float cy) {
    StringFormat fmt;
    fmt.SetAlignment(StringAlignmentCenter);
    fmt.SetLineAlignment(StringAlignmentCenter);
    PointF pt(cx, cy);
    g.DrawString(text.c_str(), -1, &font, pt, &fmt, &brush);
}

void drawLeftText(Graphics& g, const std::wstring& text, const Font& font,
                  const Brush& brush, float x, float y) {
    StringFormat fmt;
    fmt.SetAlignment(StringAlignmentNear);
    fmt.SetLineAlignment(StringAlignmentNear);
    PointF pt(x, y);
    g.DrawString(text.c_str(), -1, &font, pt, &fmt, &brush);
}

void drawRightText(Graphics& g, const std::wstring& text, const Font& font,
                   const Brush& brush, float rx, float cy) {
    StringFormat fmt;
    fmt.SetAlignment(StringAlignmentFar);
    fmt.SetLineAlignment(StringAlignmentCenter);
    PointF pt(rx, cy);
    g.DrawString(text.c_str(), -1, &font, pt, &fmt, &brush);
}

void fillRoundedRect(Graphics& g, const Brush& brush, float x, float y, float w, float h, float r) {
    GraphicsPath path;
    float d = r * 2.0f;
    path.AddArc(x, y, d, d, 180, 90);
    path.AddArc(x + w - d, y, d, d, 270, 90);
    path.AddArc(x + w - d, y + h - d, d, d, 0, 90);
    path.AddArc(x, y + h - d, d, d, 90, 90);
    path.CloseFigure();
    g.FillPath(&brush, &path);
}

void drawRoundedRect(Graphics& g, const Pen& pen, float x, float y, float w, float h, float r) {
    GraphicsPath path;
    float d = r * 2.0f;
    path.AddArc(x, y, d, d, 180, 90);
    path.AddArc(x + w - d, y, d, d, 270, 90);
    path.AddArc(x + w - d, y + h - d, d, d, 0, 90);
    path.AddArc(x, y + h - d, d, d, 90, 90);
    path.CloseFigure();
    g.DrawPath(&pen, &path);
}

} // namespace

PinballRenderer::PinballRenderer() = default;

PinballRenderer::~PinballRenderer() {
    shutdown();
}

bool PinballRenderer::init(HWND hwnd) {
    GdiplusStartupInput gsi;
    if (GdiplusStartup(&gdiplusToken_, &gsi, nullptr) != Ok) {
        return false;
    }
    gdiplusStarted_ = true;

    HDC winDc = GetDC(hwnd);
    if (!winDc) return false;

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = canvasW_;
    bmi.bmiHeader.biHeight = -canvasH_; // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bitsBg = nullptr;
    void* bitsFrame = nullptr;

    bgDc_ = CreateCompatibleDC(winDc);
    bgBmp_ = CreateDIBSection(winDc, &bmi, DIB_RGB_COLORS, &bitsBg, nullptr, 0);
    bgOldBmp_ = static_cast<HBITMAP>(SelectObject(bgDc_, bgBmp_));

    frameDc_ = CreateCompatibleDC(winDc);
    frameBmp_ = CreateDIBSection(winDc, &bmi, DIB_RGB_COLORS, &bitsFrame, nullptr, 0);
    frameOldBmp_ = static_cast<HBITMAP>(SelectObject(frameDc_, frameBmp_));

    ReleaseDC(hwnd, winDc);

    if (!bgDc_ || !bgBmp_ || !frameDc_ || !frameBmp_) {
        shutdown();
        return false;
    }

    buildStaticBackground();
    return true;
}

void PinballRenderer::shutdown() {
    if (bgDc_) {
        if (bgOldBmp_) SelectObject(bgDc_, bgOldBmp_);
        if (bgBmp_) DeleteObject(bgBmp_);
        DeleteDC(bgDc_);
        bgDc_ = nullptr;
        bgBmp_ = nullptr;
        bgOldBmp_ = nullptr;
    }
    if (frameDc_) {
        if (frameOldBmp_) SelectObject(frameDc_, frameOldBmp_);
        if (frameBmp_) DeleteObject(frameBmp_);
        DeleteDC(frameDc_);
        frameDc_ = nullptr;
        frameBmp_ = nullptr;
        frameOldBmp_ = nullptr;
    }
    if (gdiplusStarted_) {
        GdiplusShutdown(gdiplusToken_);
        gdiplusStarted_ = false;
    }
}

void PinballRenderer::buildStaticBackground() {
    Graphics g(bgDc_);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAlias);

    // 1. Deep space cosmic playfield gradient (Space Cadet dark indigo/purple/navy)
    LinearGradientBrush spaceGrad(
        PointF(0.0f, 0.0f), PointF(PLAYFIELD_W, PLAYFIELD_H),
        Color(255, 8, 12, 34), Color(255, 18, 9, 44));
    g.FillRectangle(&spaceGrad, 0.0f, 0.0f, PLAYFIELD_W, PLAYFIELD_H);

    // Subtle cosmic nebula glows
    {
        GraphicsPath p1;
        p1.AddEllipse(40.0f, 110.0f, 420.0f, 380.0f);
        PathGradientBrush nb1(&p1);
        nb1.SetCenterColor(Color(70, 56, 32, 130));
        Color sur1[] = {Color(0, 10, 12, 34)};
        INT c1 = 1;
        nb1.SetSurroundColors(sur1, &c1);
        g.FillPath(&nb1, &p1);

        GraphicsPath p2;
        p2.AddEllipse(110.0f, 430.0f, 310.0f, 290.0f);
        PathGradientBrush nb2(&p2);
        nb2.SetCenterColor(Color(55, 0, 140, 210));
        Color sur2[] = {Color(0, 10, 12, 34)};
        INT c2 = 1;
        nb2.SetSurroundColors(sur2, &c2);
        g.FillPath(&nb2, &p2);
    }

    // 2. Deterministic crisp starfield
    uint32_t s = 0x9E3779B9u;
    auto nextRand = [&s]() -> float {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return static_cast<float>(s & 0xFFFFu) / 65536.0f;
    };
    for (int i = 0; i < 140; ++i) {
        float sx = 24.0f + nextRand() * 485.0f;
        float sy = 28.0f + nextRand() * 830.0f;
        float sz = 1.0f + nextRand() * 2.2f;
        BYTE alpha = static_cast<BYTE>(80 + nextRand() * 170);
        Color starCol = (i % 7 == 0) ? Color(alpha, 120, 230, 255)
                      : (i % 11 == 0) ? Color(alpha, 255, 215, 140)
                                      : Color(alpha, 225, 235, 255);
        SolidBrush sb(starCol);
        g.FillEllipse(&sb, sx, sy, sz, sz);
    }

    // 3. Space Cadet retro perspective deck grid & starship emblem in center deck
    {
        Pen gridPen(Color(28, 80, 190, 255), 1.0f);
        for (float y = 200.0f; y <= 760.0f; y += 44.0f) {
            g.DrawLine(&gridPen, 28.0f, y, 476.0f, y);
        }
        for (int i = -4; i <= 4; ++i) {
            float topX = 252.0f + i * 42.0f;
            float botX = 252.0f + i * 62.0f;
            g.DrawLine(&gridPen, topX, 180.0f, botX, 780.0f);
        }

        // Painted Space Cadet Starfleet Starship insignia in lower-center playfield
        PointF hull[] = {
            PointF(252.0f, 430.0f),
            PointF(302.0f, 520.0f),
            PointF(345.0f, 575.0f),
            PointF(286.0f, 565.0f),
            PointF(252.0f, 615.0f),
            PointF(218.0f, 565.0f),
            PointF(159.0f, 575.0f),
            PointF(202.0f, 520.0f)
        };
        LinearGradientBrush shipFill(
            PointF(252.0f, 430.0f), PointF(252.0f, 615.0f),
            Color(46, 0, 215, 255), Color(26, 170, 40, 255));
        Pen shipEdge(Color(85, 0, 225, 255), 1.8f);
        g.FillPolygon(&shipFill, hull, 8);
        g.DrawPolygon(&shipEdge, hull, 8);

        // Inner cockpit stripe
        Pen cockpitPen(Color(90, 255, 200, 70), 2.0f);
        g.DrawEllipse(&cockpitPen, 236.0f, 488.0f, 32.0f, 58.0f);

        // Decorative deck callouts
        FontFamily ff(L"Segoe UI");
        Font deckFont(&ff, 11.0f, FontStyleBold, UnitPixel);
        SolidBrush deckTxt(Color(95, 130, 225, 255));
        drawCenteredText(g, L"SPACE CADET", deckFont, deckTxt, 252.0f, 636.0f);
        Font subDeckFont(&ff, 9.0f, FontStyleBold, UnitPixel);
        SolidBrush subTxt(Color(80, 255, 195, 70));
        drawCenteredText(g, L"WIN11 64-BIT EDITION", subDeckFont, subTxt, 252.0f, 651.0f);
    }

    // 4. Shooter lane metallic floor channel
    {
        LinearGradientBrush laneGrad(
            PointF(482.0f, 0.0f), PointF(518.0f, 0.0f),
            Color(255, 20, 26, 48), Color(255, 38, 46, 72));
        g.FillRectangle(&laneGrad, 482.0f, 195.0f, 36.0f, 643.0f);

        // Launch chevrons inside shooter lane
        Pen chevPen(Color(75, 0, 225, 255), 2.0f);
        for (int i = 0; i < 6; ++i) {
            float cy = 720.0f - i * 80.0f;
            g.DrawLine(&chevPen, 490.0f, cy + 8.0f, 500.0f, cy);
            g.DrawLine(&chevPen, 510.0f, cy + 8.0f, 500.0f, cy);
        }
    }

    // 5. Right-side Space Cadet Command Console metallic cabinet background
    {
        LinearGradientBrush hudBg(
            PointF(PLAYFIELD_W, 0.0f), PointF(CANVAS_W, CANVAS_H),
            Color(255, 28, 32, 46), Color(255, 14, 17, 28));
        g.FillRectangle(&hudBg, PLAYFIELD_W, 0.0f, HUD_W, CANVAS_H);

        // Metallic left bezel divider
        LinearGradientBrush bezel(
            PointF(PLAYFIELD_W - 2.0f, 0.0f), PointF(PLAYFIELD_W + 8.0f, 0.0f),
            Color(255, 95, 115, 145), Color(255, 32, 38, 56));
        g.FillRectangle(&bezel, PLAYFIELD_W, 0.0f, 7.0f, CANVAS_H);

        // Outer metallic trim
        Pen outerTrim(Color(160, 110, 140, 185), 2.0f);
        g.DrawRectangle(&outerTrim, 2.0f, 2.0f, CANVAS_W - 4.0f, CANVAS_H - 4.0f);

        // Corner rivets on HUD console
        SolidBrush rivetBrush(Color(255, 88, 102, 128));
        Pen rivetEdge(Color(255, 150, 170, 200), 1.0f);
        float rx[2] = {PLAYFIELD_W + 18.0f, CANVAS_W - 18.0f};
        float ry[2] = {18.0f, CANVAS_H - 18.0f};
        for (float x : rx) {
            for (float y : ry) {
                g.FillEllipse(&rivetBrush, x - 4.5f, y - 4.5f, 9.0f, 9.0f);
                g.DrawEllipse(&rivetEdge, x - 4.5f, y - 4.5f, 9.0f, 9.0f);
            }
        }
    }
}

void PinballRenderer::drawDynamicPlayfield(void* gfxPtr, const PinballGame& game) {
    Graphics& g = *static_cast<Graphics*>(gfxPtr);
    const float t = game.elapsedTime();

    // Apply subtle screen-shake transform when nudged
    g.TranslateTransform(game.shakeOffsetX(), game.shakeOffsetY());

    // 1. Hyperspace Elevated Ramp Rails (translucent glowing cyan/violet sci-fi track)
    {
        constexpr int SAMPLES = 44;
        PointF pts[SAMPLES + 1];
        for (int i = 0; i <= SAMPLES; ++i) {
            Vec2 p = PinballGame::rampPointAt(static_cast<float>(i) / static_cast<float>(SAMPLES));
            pts[i] = PointF(p.x, p.y);
        }
        bool glowing = game.rampGlowTimer() > 0.0f || game.ball().onRamp;
        BYTE glowA = glowing ? 170 : 60;
        Pen rampOuter(Color(glowA, 0, 220, 255), glowing ? 22.0f : 18.0f);
        rampOuter.SetLineJoin(LineJoinRound);
        rampOuter.SetStartCap(LineCapRound);
        rampOuter.SetEndCap(LineCapRound);
        g.DrawLines(&rampOuter, pts, SAMPLES + 1);

        Pen rampCore(Color(glowing ? 235 : 95, 190, 250, 255), glowing ? 5.0f : 3.0f);
        rampCore.SetLineJoin(LineJoinRound);
        g.DrawLines(&rampCore, pts, SAMPLES + 1);

        // Ramp Entry glowing arrow sign at (72, 345)
        Vec2 entry = PinballGame::rampEntryPos();
        float pulse = 0.55f + 0.45f * std::sin(t * 6.0f);
        BYTE a = static_cast<BYTE>(110 + pulse * 135);
        PointF arrow[3] = {
            PointF(entry.x, entry.y - 16.0f),
            PointF(entry.x - 12.0f, entry.y + 8.0f),
            PointF(entry.x + 12.0f, entry.y + 8.0f)
        };
        SolidBrush arrowBrush(Color(a, 0, 235, 255));
        g.FillPolygon(&arrowBrush, arrow, 3);
    }

    // 2. Right Wormhole / Ejector Saucer Vortex
    {
        Vec2 wh = PinballGame::wormholePos();
        float r = PinballGame::wormholeRadius();
        bool active = game.wormholeFlash() > 0.0f || game.ball().inWormhole;

        // Outer nebula ring
        Pen outerRing(Color(active ? 255 : 170, 213, 0, 249), active ? 4.0f : 2.5f);
        g.DrawEllipse(&outerRing, wh.x - r - 6.0f, wh.y - r - 6.0f, (r + 6.0f) * 2.0f, (r + 6.0f) * 2.0f);

        // Dark vortex center
        SolidBrush holeBrush(Color(245, 12, 4, 28));
        g.FillEllipse(&holeBrush, wh.x - r, wh.y - r, r * 2.0f, r * 2.0f);

        // Rotating spiral arms
        Pen spiralPen(Color(active ? 255 : 185, 0, 229, 255), 2.0f);
        for (int arm = 0; arm < 3; ++arm) {
            float baseAng = t * (active ? 9.0f : 3.2f) + arm * (2.0f * PI / 3.0f);
            float x1 = wh.x + std::cos(baseAng) * (r * 0.25f);
            float y1 = wh.y + std::sin(baseAng) * (r * 0.25f);
            float x2 = wh.x + std::cos(baseAng + 0.9f) * (r * 0.92f);
            float y2 = wh.y + std::sin(baseAng + 0.9f) * (r * 0.92f);
            g.DrawLine(&spiralPen, x1, y1, x2, y2);
        }
    }

    // 3. Upper Rollover Lamps
    {
        FontFamily ff(L"Segoe UI");
        Font lampFont(&ff, 10.0f, FontStyleBold, UnitPixel);
        const wchar_t* labels[3] = {L"A", L"B", L"C"};
        const auto& rollovers = game.rollovers();
        for (int i = 0; i < 3; ++i) {
            const auto& r = rollovers[static_cast<size_t>(i)];
            bool lit = r.lit || r.flashTimer > 0.0f;
            SolidBrush bg(lit ? Color(240, 255, 224, 60) : Color(120, 28, 44, 78));
            Pen edge(lit ? Color(255, 255, 255, 190) : Color(160, 75, 145, 220), 2.0f);
            g.FillEllipse(&bg, r.pos.x - 13.0f, r.pos.y - 13.0f, 26.0f, 26.0f);
            g.DrawEllipse(&edge, r.pos.x - 13.0f, r.pos.y - 13.0f, 26.0f, 26.0f);

            SolidBrush txt(lit ? Color(255, 20, 20, 30) : Color(200, 150, 220, 255));
            drawCenteredText(g, labels[i], lampFont, txt, r.pos.x, r.pos.y);
        }
    }

    // 4. Center Re-Entry Shield Indicator & Retractable Gravity Post
    {
        Vec2 gp = PinballGame::gravityPostPos();
        // Re-Entry Ball Save light triangle above drain
        bool saveActive = game.ballSaveTimer() > 0.0f;
        bool blinkOn = (!saveActive) ? false
                      : (game.ballSaveTimer() > 3.5f ? (std::sin(t * 6.0f) > -0.3f)
                                                     : (std::sin(t * 20.0f) > 0.0f));
        Color shieldCol = blinkOn ? Color(245, 0, 255, 145) : Color(80, 35, 65, 80);
        SolidBrush shBrush(shieldCol);
        Pen shPen(blinkOn ? Color(255, 180, 255, 220) : Color(120, 65, 110, 125), 2.0f);
        fillRoundedRect(g, shBrush, 208.0f, 848.0f, 88.0f, 20.0f, 6.0f);
        drawRoundedRect(g, shPen, 208.0f, 848.0f, 88.0f, 20.0f, 6.0f);

        FontFamily ff(L"Segoe UI");
        Font tinyFont(&ff, 9.0f, FontStyleBold, UnitPixel);
        SolidBrush shTxt(blinkOn ? Color(255, 10, 26, 20) : Color(150, 130, 170, 180));
        drawCenteredText(g, L"RE-ENTRY SHIELD", tinyFont, shTxt, 252.0f, 858.0f);

        // Retractable Center Gravity Post (when active from clearing drop targets)
        if (game.gravityPostTimer() > 0.0f) {
            float pr = PinballGame::gravityPostRadius();
            SolidBrush glow(Color(110, 0, 255, 150));
            g.FillEllipse(&glow, gp.x - pr - 6.0f, gp.y - pr - 6.0f, (pr + 6.0f) * 2.0f, (pr + 6.0f) * 2.0f);
            SolidBrush postBrush(Color(255, 80, 255, 180));
            Pen postEdge(Color(255, 235, 255, 245), 2.0f);
            g.FillEllipse(&postBrush, gp.x - pr, gp.y - pr, pr * 2.0f, pr * 2.0f);
            g.DrawEllipse(&postEdge, gp.x - pr, gp.y - pr, pr * 2.0f, pr * 2.0f);
        } else {
            // Recessed socket outline
            Pen sock(Color(70, 80, 120, 150), 1.5f);
            g.DrawEllipse(&sock, gp.x - 6.0f, gp.y - 6.0f, 12.0f, 12.0f);
        }
    }

    // 5. Left Outlane Kickback Laser Emitter
    {
        Vec2 kb = PinballGame::kickbackPos();
        bool armed = game.kickbackArmed();
        bool firing = game.kickbackFlash() > 0.0f;
        if (armed || firing) {
            BYTE a = firing ? 255 : static_cast<BYTE>(155 + 90 * std::sin(t * 7.5f));
            Pen laserGlow(Color(a / 2, 0, 255, 140), firing ? 14.0f : 8.0f);
            g.DrawLine(&laserGlow, 24.0f, kb.y, 56.0f, kb.y);
            Pen laserCore(Color(a, 180, 255, 220), 3.0f);
            g.DrawLine(&laserCore, 24.0f, kb.y, 56.0f, kb.y);

            if (firing) {
                Pen beam(Color(220, 0, 255, 160), 6.0f);
                g.DrawLine(&beam, kb.x, kb.y, kb.x, kb.y - 120.0f);
            }
        } else {
            Pen offPen(Color(90, 90, 100, 120), 2.0f);
            g.DrawLine(&offPen, 26.0f, kb.y, 54.0f, kb.y);
        }
    }

    // 6. Slingshot Filled Metallic Housings
    {
        PointF leftSling[3] = {PointF(96.0f, 592.0f), PointF(96.0f, 682.0f), PointF(156.0f, 712.0f)};
        PointF rightSling[3] = {PointF(408.0f, 592.0f), PointF(408.0f, 682.0f), PointF(348.0f, 712.0f)};

        bool lFlash = game.slingshotFlash(0) > 0.0f;
        bool rFlash = game.slingshotFlash(1) > 0.0f;

        SolidBrush lFill(lFlash ? Color(235, 0, 229, 255) : Color(220, 26, 42, 82));
        SolidBrush rFill(rFlash ? Color(235, 0, 229, 255) : Color(220, 26, 42, 82));
        g.FillPolygon(&lFill, leftSling, 3);
        g.FillPolygon(&rFill, rightSling, 3);
    }

    // 7. Playfield Metallic Walls & One-Way Gate
    {
        Pen wallGlow(Color(75, 0, 185, 255), 7.0f);
        wallGlow.SetStartCap(LineCapRound);
        wallGlow.SetEndCap(LineCapRound);

        Pen wallMetal(Color(255, 175, 210, 245), 3.2f);
        wallMetal.SetStartCap(LineCapRound);
        wallMetal.SetEndCap(LineCapRound);

        Pen slingActivePen(Color(255, 255, 196, 45), 4.2f);
        slingActivePen.SetStartCap(LineCapRound);
        slingActivePen.SetEndCap(LineCapRound);

        Pen gatePen(Color(200, 255, 110, 180), 2.5f);
        gatePen.SetDashStyle(DashStyleDash);

        for (const auto& w : game.walls()) {
            if (!w.visible) continue;
            if (w.isOneWay) {
                g.DrawLine(&gatePen, w.a.x, w.a.y, w.b.x, w.b.y);
            } else if (w.isSlingshot) {
                bool flash = game.slingshotFlash(w.slingshotId) > 0.0f;
                Pen glow(flash ? Color(220, 255, 255, 180) : Color(120, 255, 170, 0), flash ? 10.0f : 6.0f);
                glow.SetStartCap(LineCapRound);
                glow.SetEndCap(LineCapRound);
                g.DrawLine(&glow, w.a.x, w.a.y, w.b.x, w.b.y);
                g.DrawLine(&slingActivePen, w.a.x, w.a.y, w.b.x, w.b.y);
            } else {
                g.DrawLine(&wallGlow, w.a.x, w.a.y, w.b.x, w.b.y);
                g.DrawLine(&wallMetal, w.a.x, w.a.y, w.b.x, w.b.y);
            }
        }
    }

    // 8. Drop Targets (3 Glowing Amber/Orange Energy Cells on Mid-Left Wall)
    {
        for (const auto& dt : game.dropTargets()) {
            if (dt.down) {
                Pen slotPen(Color(110, 75, 85, 105), 3.0f);
                g.DrawLine(&slotPen, dt.a.x, dt.a.y, dt.b.x, dt.b.y);
            } else {
                bool flash = dt.flashTimer > 0.0f;
                Pen glow(flash ? Color(220, 255, 255, 150) : Color(130, 255, 160, 0), 10.0f);
                glow.SetStartCap(LineCapRound);
                glow.SetEndCap(LineCapRound);
                g.DrawLine(&glow, dt.a.x, dt.a.y, dt.b.x, dt.b.y);

                Pen bar(Color(255, 255, 215, 65), 5.0f);
                bar.SetStartCap(LineCapRound);
                bar.SetEndCap(LineCapRound);
                g.DrawLine(&bar, dt.a.x, dt.a.y, dt.b.x, dt.b.y);
            }
        }
    }

    // 9. Plasma Reactor Bumpers (Space Cadet multi-ring illuminated domes)
    {
        static const Color kCoreCols[4] = {
            Color(255, 0, 229, 255),   // Cyan
            Color(255, 255, 46, 147),  // Magenta
            Color(255, 255, 202, 40),  // Gold
            Color(255, 0, 230, 118)    // Emerald
        };
        for (const auto& b : game.bumpers()) {
            bool lit = b.flashTimer > 0.0f;
            float scale = lit ? (1.0f + 0.14f * (b.flashTimer / 0.24f)) : 1.0f;
            float r = b.radius * scale;
            Color baseCol = kCoreCols[b.colorIndex % 4];

            // Expanding shockwave ring on hit
            if (lit) {
                float waveR = b.radius + (1.0f - b.flashTimer / 0.24f) * 24.0f;
                BYTE waveA = static_cast<BYTE>(220 * (b.flashTimer / 0.24f));
                Pen wavePen(Color(waveA, baseCol.GetR(), baseCol.GetG(), baseCol.GetB()), 3.5f);
                g.DrawEllipse(&wavePen, b.pos.x - waveR, b.pos.y - waveR, waveR * 2.0f, waveR * 2.0f);
            }

            // Outer ambient glow
            SolidBrush halo(Color(lit ? 130 : 52, baseCol.GetR(), baseCol.GetG(), baseCol.GetB()));
            g.FillEllipse(&halo, b.pos.x - r - 6.0f, b.pos.y - r - 6.0f, (r + 6.0f) * 2.0f, (r + 6.0f) * 2.0f);

            // Metallic outer bumper skirt
            SolidBrush skirt(Color(255, 36, 44, 68));
            Pen rim(lit ? Color(255, 255, 255, 255) : baseCol, 3.0f);
            g.FillEllipse(&skirt, b.pos.x - r, b.pos.y - r, r * 2.0f, r * 2.0f);
            g.DrawEllipse(&rim, b.pos.x - r, b.pos.y - r, r * 2.0f, r * 2.0f);

            // Glowing energy cap
            float ir = r * 0.66f;
            SolidBrush cap(lit ? Color(255, 255, 255, 240) : baseCol);
            g.FillEllipse(&cap, b.pos.x - ir, b.pos.y - ir, ir * 2.0f, ir * 2.0f);

            // Inner star core highlight
            float cr = r * 0.28f;
            SolidBrush hi(Color(230, 255, 255, 255));
            g.FillEllipse(&hi, b.pos.x - cr - 2.0f, b.pos.y - cr - 2.0f, cr * 2.0f, cr * 2.0f);
        }
    }

    // 10. Mechanical Plunger Spring & Power Gauge in Shooter Lane
    {
        float charge = game.plungerCharge();
        float topY = 820.0f + charge * 14.0f;
        float bottomY = 838.0f;

        // Coiled spring zig-zag
        Pen springPen(Color(255, 190, 205, 225), 2.5f);
        int coils = 5;
        float prevX = 500.0f;
        float prevY = topY + 5.0f;
        for (int i = 1; i <= coils; ++i) {
            float cy = topY + 5.0f + (bottomY - topY - 6.0f) * (static_cast<float>(i) / static_cast<float>(coils));
            float cx = (i == coils) ? 500.0f : ((i % 2 == 1) ? 491.0f : 509.0f);
            g.DrawLine(&springPen, prevX, prevY, cx, cy);
            prevX = cx;
            prevY = cy;
        }

        // Plunger striker plate
        SolidBrush headBrush(Color(255, 255, 175, 45));
        Pen headEdge(Color(255, 255, 240, 190), 1.5f);
        g.FillRectangle(&headBrush, 487.0f, topY, 26.0f, 6.0f);
        g.DrawRectangle(&headEdge, 487.0f, topY, 26.0f, 6.0f);

        // Visual Launch Power Bar beside shooter lane (when charging)
        if (charge > 0.01f) {
            float barH = 110.0f;
            float fillH = barH * charge;
            SolidBrush bg(Color(160, 15, 20, 35));
            g.FillRectangle(&bg, 522.0f, 725.0f, 10.0f, barH);
            Color c = (charge > 0.85f) ? Color(255, 255, 70, 70)
                    : (charge > 0.55f) ? Color(255, 0, 255, 160)
                                       : Color(255, 0, 210, 255);
            SolidBrush fg(c);
            g.FillRectangle(&fg, 523.0f, 725.0f + (barH - fillH), 8.0f, fillH);
        }
    }

    // 11. Tapered Mechanical Flippers (brushed steel + glowing amber rubber sleeves)
    {
        for (const auto& f : game.flippers()) {
            float c = std::cos(f.angle);
            float s = std::sin(f.angle);
            float nx = -s;
            float ny = c;

            Vec2 p0 = f.pivot;
            Vec2 p1{f.pivot.x + c * f.length, f.pivot.y + s * f.length};

            PointF poly[4] = {
                PointF(p0.x + nx * f.baseRadius, p0.y + ny * f.baseRadius),
                PointF(p1.x + nx * f.tipRadius, p1.y + ny * f.tipRadius),
                PointF(p1.x - nx * f.tipRadius, p1.y - ny * f.tipRadius),
                PointF(p0.x - nx * f.baseRadius, p0.y - ny * f.baseRadius)
            };

            // Shadow
            SolidBrush shadow(Color(115, 0, 0, 0));
            g.FillEllipse(&shadow, p0.x - f.baseRadius + 3.0f, p0.y - f.baseRadius + 5.0f,
                          f.baseRadius * 2.0f, f.baseRadius * 2.0f);

            // Outer rubber body (amber-orange when active, silver-cyan tint when idle, muted when tilted)
            Color bodyCol = game.isTilted() ? Color(255, 95, 95, 110)
                                            : Color(255, 255, 185, 40);
            SolidBrush rubber(bodyCol);
            g.FillPolygon(&rubber, poly, 4);
            g.FillEllipse(&rubber, p0.x - f.baseRadius, p0.y - f.baseRadius,
                          f.baseRadius * 2.0f, f.baseRadius * 2.0f);
            g.FillEllipse(&rubber, p1.x - f.tipRadius, p1.y - f.tipRadius,
                          f.tipRadius * 2.0f, f.tipRadius * 2.0f);

            // Inner brushed-steel spine
            Pen spine(Color(255, 230, 240, 255), 5.0f);
            spine.SetStartCap(LineCapRound);
            spine.SetEndCap(LineCapRound);
            g.DrawLine(&spine, p0.x, p0.y, p1.x, p1.y);

            // Pivot hub bolt
            SolidBrush hub(Color(255, 40, 50, 75));
            Pen hubRing(Color(255, 0, 229, 255), 2.0f);
            g.FillEllipse(&hub, p0.x - 5.0f, p0.y - 5.0f, 10.0f, 10.0f);
            g.DrawEllipse(&hubRing, p0.x - 5.0f, p0.y - 5.0f, 10.0f, 10.0f);
        }
    }

    // 12. Particles
    {
        for (const auto& p : game.particles()) {
            float frac = p.life / (std::max)(p.maxLife, 1e-4f);
            Color base = argb(p.color);
            SolidBrush pb(Color(static_cast<BYTE>(frac * 245), base.GetR(), base.GetG(), base.GetB()));
            float sz = p.size * (0.4f + 0.6f * frac);
            g.FillEllipse(&pb, p.pos.x - sz, p.pos.y - sz, sz * 2.0f, sz * 2.0f);
        }
    }

    // 13. Chrome Steel Pinball + Motion Streak Trail
    const Ball& b = game.ball();
    if (b.active) {
        // Motion streak
        for (int i = 0; i < b.trailCount; ++i) {
            float frac = static_cast<float>(i + 1) / static_cast<float>(b.trailCount + 1);
            float tr = BALL_RADIUS * (0.28f + 0.55f * frac);
            BYTE ta = static_cast<BYTE>(frac * (b.onRamp ? 140.0f : 65.0f));
            SolidBrush tb(b.onRamp ? Color(ta, 0, 240, 255) : Color(ta, 140, 210, 255));
            g.FillEllipse(&tb, b.trail[static_cast<size_t>(i)].x - tr,
                          b.trail[static_cast<size_t>(i)].y - tr, tr * 2.0f, tr * 2.0f);
        }

        // Slightly enlarged scale when gliding on elevated ramp
        float r = b.onRamp ? (BALL_RADIUS * 1.18f) : BALL_RADIUS;

        // Drop shadow
        SolidBrush drop(Color(125, 0, 0, 0));
        float shOff = b.onRamp ? 9.0f : 4.0f;
        g.FillEllipse(&drop, b.pos.x - r + shOff, b.pos.y - r + shOff + 2.0f, r * 2.0f, r * 2.0f);

        // Chrome metallic radial gradient
        GraphicsPath bp;
        bp.AddEllipse(b.pos.x - r, b.pos.y - r, r * 2.0f, r * 2.0f);
        PathGradientBrush chrome(&bp);
        chrome.SetCenterPoint(PointF(b.pos.x - r * 0.35f, b.pos.y - r * 0.35f));
        chrome.SetCenterColor(Color(255, 255, 255, 255));
        Color sur[] = {Color(255, 82, 102, 134)};
        INT cnt = 1;
        chrome.SetSurroundColors(sur, &cnt);
        g.FillPath(&chrome, &bp);

        // Rim reflection
        Pen rim(Color(180, 195, 230, 255), 1.3f);
        g.DrawEllipse(&rim, b.pos.x - r, b.pos.y - r, r * 2.0f, r * 2.0f);

        // Crisp specular dot
        SolidBrush spec(Color(245, 255, 255, 255));
        g.FillEllipse(&spec, b.pos.x - r * 0.52f, b.pos.y - r * 0.56f, r * 0.45f, r * 0.40f);
    }

    // 14. Floating Score Popups
    {
        FontFamily ff(L"Consolas");
        Font scorePopFont(&ff, 14.0f, FontStyleBold, UnitPixel);
        for (const auto& fs : game.floatingScores()) {
            float frac = fs.life / (std::max)(fs.maxLife, 1e-4f);
            Color base = argb(fs.color);
            SolidBrush shadowB(Color(static_cast<BYTE>(frac * 200), 0, 0, 0));
            SolidBrush txtB(Color(static_cast<BYTE>(frac * 255), base.GetR(), base.GetG(), base.GetB()));
            std::wstring wtxt = toWide(fs.text);
            drawCenteredText(g, wtxt, scorePopFont, shadowB, fs.pos.x + 1.5f, fs.pos.y + 1.5f);
            drawCenteredText(g, wtxt, scorePopFont, txtB, fs.pos.x, fs.pos.y);
        }
    }

    // Reset shake transform before drawing HUD
    g.ResetTransform();
}

void PinballRenderer::drawHudPanel(void* gfxPtr, const PinballGame& game, bool muted) {
    Graphics& g = *static_cast<Graphics*>(gfxPtr);

    const float px = PLAYFIELD_W + 20.0f;
    const float pw = HUD_W - 36.0f; // 264

    FontFamily uiFontFam(L"Segoe UI");
    FontFamily monoFam(L"Consolas");

    Font titleFont(&uiFontFam, 20.0f, FontStyleBold, UnitPixel);
    Font subtitleFont(&uiFontFam, 11.0f, FontStyleBold, UnitPixel);
    Font labelFont(&uiFontFam, 11.0f, FontStyleBold, UnitPixel);
    Font ledBigFont(&monoFam, 28.0f, FontStyleBold, UnitPixel);
    Font ledMedFont(&monoFam, 18.0f, FontStyleBold, UnitPixel);
    Font bannerFont(&monoFam, 12.0f, FontStyleBold, UnitPixel);
    Font smallFont(&uiFontFam, 11.5f, FontStyleRegular, UnitPixel);

    // 1. Header Logo Plate
    {
        LinearGradientBrush plate(
            PointF(px, 24.0f), PointF(px + pw, 92.0f),
            Color(255, 20, 32, 66), Color(255, 42, 20, 74));
        Pen edge(Color(220, 0, 210, 255), 1.8f);
        fillRoundedRect(g, plate, px, 24.0f, pw, 68.0f, 10.0f);
        drawRoundedRect(g, edge, px, 24.0f, pw, 68.0f, 10.0f);

        SolidBrush titleCol(Color(255, 255, 224, 90));
        SolidBrush subCol(Color(255, 0, 229, 255));
        drawCenteredText(g, L"3D SPACE CADET", titleFont, titleCol, px + pw * 0.5f, 47.0f);
        drawCenteredText(g, L"PINBALL  //  WIN11 x64", subtitleFont, subCol, px + pw * 0.5f, 72.0f);
    }

    // 2. Primary LED Score Display
    {
        SolidBrush screenBg(Color(255, 7, 12, 22));
        Pen bezel(Color(220, 85, 115, 155), 2.0f);
        fillRoundedRect(g, screenBg, px, 110.0f, pw, 84.0f, 8.0f);
        drawRoundedRect(g, bezel, px, 110.0f, pw, 84.0f, 8.0f);

        SolidBrush lbl(Color(255, 125, 180, 230));
        drawLeftText(g, L"SCORE", labelFont, lbl, px + 12.0f, 118.0f);

        SolidBrush ledAmber(Color(255, 255, 198, 42));
        drawRightText(g, formatNumber(game.score()), ledBigFont, ledAmber, px + pw - 12.0f, 162.0f);
    }

    // 3. High Score & Rank Display
    {
        SolidBrush screenBg(Color(255, 10, 15, 28));
        Pen bezel(Color(180, 70, 95, 130), 1.5f);
        fillRoundedRect(g, screenBg, px, 208.0f, pw, 98.0f, 8.0f);
        drawRoundedRect(g, bezel, px, 208.0f, pw, 98.0f, 8.0f);

        SolidBrush lbl(Color(255, 130, 175, 215));
        drawLeftText(g, L"HIGH SCORE", labelFont, lbl, px + 12.0f, 216.0f);

        SolidBrush hiCol(Color(255, 0, 235, 255));
        drawRightText(g, formatNumber(game.highScore()), ledMedFont, hiCol, px + pw - 12.0f, 246.0f);

        Pen sep(Color(80, 100, 140, 180), 1.0f);
        g.DrawLine(&sep, px + 10.0f, 266.0f, px + pw - 10.0f, 266.0f);

        drawLeftText(g, L"RANK", labelFont, lbl, px + 12.0f, 276.0f);
        SolidBrush rankCol(Color(255, 255, 215, 80));
        drawRightText(g, toWide(game.rankTitle()), labelFont, rankCol, px + pw - 12.0f, 284.0f);
    }

    // 4. Ball / Multiplier / Bumper Level Telemetry Strip
    {
        SolidBrush boxBg(Color(255, 14, 20, 36));
        Pen boxEdge(Color(160, 70, 95, 130), 1.5f);
        fillRoundedRect(g, boxBg, px, 320.0f, pw, 86.0f, 8.0f);
        drawRoundedRect(g, boxEdge, px, 320.0f, pw, 86.0f, 8.0f);

        SolidBrush lbl(Color(255, 135, 175, 215));
        SolidBrush valCyan(Color(255, 0, 235, 255));
        SolidBrush valGold(Color(255, 255, 210, 60));

        // Ball LEDs
        drawLeftText(g, L"BALL", labelFont, lbl, px + 12.0f, 330.0f);
        for (int i = 1; i <= game.maxBalls(); ++i) {
            bool active = (i >= game.ballNumber()) && (game.mode() != GameMode::GameOver);
            SolidBrush orb(active ? Color(255, 210, 235, 255) : Color(90, 45, 55, 75));
            Pen ring(active ? Color(255, 0, 229, 255) : Color(90, 70, 85, 110), 1.5f);
            float ox = px + pw - 18.0f - (game.maxBalls() - i) * 24.0f;
            g.FillEllipse(&orb, ox - 8.0f, 330.0f, 16.0f, 16.0f);
            g.DrawEllipse(&ring, ox - 8.0f, 330.0f, 16.0f, 16.0f);
        }

        drawLeftText(g, L"BONUS MULTIPLIER", labelFont, lbl, px + 12.0f, 358.0f);
        drawRightText(g, std::to_wstring(game.multiplier()) + L"X", labelFont, valGold, px + pw - 12.0f, 365.0f);

        drawLeftText(g, L"BUMPER REACTOR", labelFont, lbl, px + 12.0f, 382.0f);
        drawRightText(g, L"LV." + std::to_wstring(game.bumperLevel()), labelFont, valCyan, px + pw - 12.0f, 389.0f);
    }

    // 5. Dot-Matrix LCD Mission Status Banner
    {
        SolidBrush lcdBg(Color(255, 8, 20, 16));
        Pen lcdEdge(Color(220, 0, 220, 140), 1.8f);
        fillRoundedRect(g, lcdBg, px, 420.0f, pw, 54.0f, 8.0f);
        drawRoundedRect(g, lcdEdge, px, 420.0f, pw, 54.0f, 8.0f);

        std::wstring msg = (game.bannerTimer() > 0.0f || game.mode() != GameMode::Playing)
                         ? toWide(game.bannerText())
                         : (game.ball().inShooterLane ? L"HOLD SPACE TO LAUNCH"
                                                      : L"SYSTEMS NOMINAL");
        Color msgCol = game.isTilted() ? Color(255, 255, 85, 85) : Color(255, 65, 255, 165);
        SolidBrush txtB(msgCol);
        RectF r(px + 8.0f, 424.0f, pw - 16.0f, 46.0f);
        StringFormat fmt;
        fmt.SetAlignment(StringAlignmentCenter);
        fmt.SetLineAlignment(StringAlignmentCenter);
        g.DrawString(msg.c_str(), -1, &bannerFont, r, &fmt, &txtB);
    }

    // 6. Active Ship Systems / Anti-Drain Defense Lamps
    {
        SolidBrush boxBg(Color(255, 14, 20, 36));
        Pen boxEdge(Color(160, 70, 95, 130), 1.5f);
        fillRoundedRect(g, boxBg, px, 488.0f, pw, 138.0f, 8.0f);
        drawRoundedRect(g, boxEdge, px, 488.0f, pw, 138.0f, 8.0f);

        SolidBrush header(Color(255, 130, 185, 235));
        drawLeftText(g, L"SHIP DEFENSE & SYSTEMS", labelFont, header, px + 12.0f, 496.0f);

        auto drawLamp = [&](float y, const wchar_t* name, bool on, const std::wstring& statusText, Color onColor) {
            SolidBrush dot(on ? onColor : Color(100, 60, 70, 90));
            g.FillEllipse(&dot, px + 14.0f, y + 3.0f, 10.0f, 10.0f);
            SolidBrush nBrush(Color(235, 215, 225, 240));
            drawLeftText(g, name, smallFont, nBrush, px + 32.0f, y);
            SolidBrush sBrush(on ? onColor : Color(140, 120, 135, 160));
            drawRightText(g, statusText, labelFont, sBrush, px + pw - 12.0f, y + 8.0f);
        };

        drawLamp(522.0f, L"Left Kickback", game.kickbackArmed(),
                 game.kickbackArmed() ? L"ARMED" : L"OFF", Color(255, 0, 255, 145));

        bool saveOn = game.ballSaveTimer() > 0.0f;
        std::wstring saveTxt = saveOn ? (std::to_wstring(static_cast<int>(std::ceil(game.ballSaveTimer()))) + L"s")
                                      : L"OFF";
        drawLamp(546.0f, L"Re-Entry Shield", saveOn, saveTxt, Color(255, 0, 235, 255));

        bool postOn = game.gravityPostTimer() > 0.0f;
        std::wstring postTxt = postOn ? (std::to_wstring(static_cast<int>(std::ceil(game.gravityPostTimer()))) + L"s")
                                      : L"RETRACTED";
        drawLamp(570.0f, L"Gravity Post", postOn, postTxt, Color(255, 255, 210, 60));

        bool comboOn = game.comboCount() > 0;
        std::wstring comboTxt = comboOn ? (L"x" + std::to_wstring(game.comboCount()))
                                        : (std::to_wstring(game.rampShots()) + L" SHOTS");
        drawLamp(594.0f, L"Hyperspace Ramp", comboOn, comboTxt, Color(255, 213, 90, 255));
    }

    // 7. Controls Legend Card
    {
        SolidBrush boxBg(Color(255, 12, 16, 28));
        Pen boxEdge(Color(140, 65, 88, 120), 1.5f);
        fillRoundedRect(g, boxBg, px, 640.0f, pw, 224.0f, 8.0f);
        drawRoundedRect(g, boxEdge, px, 640.0f, pw, 224.0f, 8.0f);

        SolidBrush header(Color(255, 255, 210, 80));
        drawLeftText(g, L"CONTROLS", labelFont, header, px + 12.0f, 650.0f);

        struct CtrlRow { const wchar_t* key; const wchar_t* desc; };
        const CtrlRow rows[] = {
            {L"Z / Left",    L"Left Flipper"},
            {L"/ / Right",   L"Right Flipper"},
            {L"Space / Down",L"Hold & Launch"},
            {L"X / . / Up",  L"Nudge Table"},
            {L"P",           L"Pause / Resume"},
            {L"M",           muted ? L"Audio: MUTED" : L"Audio: ON"},
            {L"F2 / R",      L"New Game"},
            {L"F11",         L"Fullscreen"}
        };
        SolidBrush keyCol(Color(255, 0, 229, 255));
        SolidBrush descCol(Color(235, 210, 220, 238));
        float y = 674.0f;
        for (const auto& row : rows) {
            drawLeftText(g, row.key, labelFont, keyCol, px + 12.0f, y);
            drawRightText(g, row.desc, smallFont, descCol, px + pw - 12.0f, y + 7.0f);
            y += 22.5f;
        }
    }
}

void PinballRenderer::drawOverlays(void* gfxPtr, const PinballGame& game) {
    if (game.mode() == GameMode::Playing) return;

    Graphics& g = *static_cast<Graphics*>(gfxPtr);
    const float cx = PLAYFIELD_W * 0.5f;
    const float cy = PLAYFIELD_H * 0.48f;

    SolidBrush dim(Color(150, 6, 8, 22));
    g.FillRectangle(&dim, 16.0f, 16.0f, PLAYFIELD_W - 32.0f, PLAYFIELD_H - 32.0f);

    LinearGradientBrush cardBg(
        PointF(cx - 195.0f, cy - 115.0f), PointF(cx + 195.0f, cy + 125.0f),
        Color(245, 16, 26, 56), Color(245, 26, 14, 52));
    Pen cardEdge(Color(255, 0, 225, 255), 2.5f);
    fillRoundedRect(g, cardBg, cx - 195.0f, cy - 115.0f, 390.0f, 235.0f, 14.0f);
    drawRoundedRect(g, cardEdge, cx - 195.0f, cy - 115.0f, 390.0f, 235.0f, 14.0f);

    FontFamily ff(L"Segoe UI");
    Font bigFont(&ff, 28.0f, FontStyleBold, UnitPixel);
    Font medFont(&ff, 16.0f, FontStyleBold, UnitPixel);
    Font subFont(&ff, 13.5f, FontStyleRegular, UnitPixel);

    SolidBrush gold(Color(255, 255, 215, 70));
    SolidBrush cyan(Color(255, 0, 235, 255));
    SolidBrush white(Color(255, 235, 242, 255));

    float pulse = 0.6f + 0.4f * std::sin(game.elapsedTime() * 5.0f);
    SolidBrush pulseCyan(Color(static_cast<BYTE>(150 + pulse * 105), 0, 240, 255));

    if (game.mode() == GameMode::Attract) {
        drawCenteredText(g, L"SPACE CADET PINBALL", bigFont, gold, cx, cy - 68.0f);
        drawCenteredText(g, L"Windows 11 64-Bit Native Edition", subFont, cyan, cx, cy - 32.0f);
        drawCenteredText(g, L"Hit Bumpers, Drop Targets, Wormhole &", subFont, white, cx, cy + 8.0f);
        drawCenteredText(g, L"Hyperspace Ramp to climb the Space Ranks!", subFont, white, cx, cy + 30.0f);
        drawCenteredText(g, L"[ PRESS SPACE OR ENTER TO START ]", medFont, pulseCyan, cx, cy + 80.0f);
    } else if (game.mode() == GameMode::Paused) {
        drawCenteredText(g, L"MISSION PAUSED", bigFont, gold, cx, cy - 45.0f);
        drawCenteredText(g, L"Press P to Resume", medFont, pulseCyan, cx, cy + 16.0f);
        drawCenteredText(g, L"Press F2 / R for New Game", subFont, white, cx, cy + 56.0f);
    } else if (game.mode() == GameMode::GameOver) {
        drawCenteredText(g, L"MISSION COMPLETE", bigFont, gold, cx, cy - 72.0f);
        drawCenteredText(g, L"FINAL SCORE: " + formatNumber(game.score()), medFont, cyan, cx, cy - 22.0f);
        drawCenteredText(g, L"RANK: " + toWide(game.rankTitle()), medFont, white, cx, cy + 14.0f);
        if (game.score() >= game.highScore() && game.score() > 0) {
            drawCenteredText(g, L"NEW HIGH SCORE RECORD!", subFont, gold, cx, cy + 48.0f);
        }
        drawCenteredText(g, L"[ PRESS SPACE / ENTER TO PLAY AGAIN ]", medFont, pulseCyan, cx, cy + 86.0f);
    }
}

void PinballRenderer::render(HDC targetDc, int clientW, int clientH, const PinballGame& game, bool muted) {
    if (!frameDc_ || !bgDc_ || clientW <= 0 || clientH <= 0) return;

    // 1. Copy pre-rendered static background into frame buffer
    BitBlt(frameDc_, 0, 0, canvasW_, canvasH_, bgDc_, 0, 0, SRCCOPY);

    // 2. Render dynamic playfield, HUD, and overlays via GDI+
    {
        Graphics g(frameDc_);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAlias);

        drawDynamicPlayfield(&g, game);
        drawHudPanel(&g, game, muted);
        drawOverlays(&g, game);
    }

    // 3. Aspect-ratio preserving letterboxed blit to the window client area
    float scaleX = static_cast<float>(clientW) / static_cast<float>(canvasW_);
    float scaleY = static_cast<float>(clientH) / static_cast<float>(canvasH_);
    float scale = (std::min)(scaleX, scaleY);

    int dstW = (std::max)(1, static_cast<int>(std::round(canvasW_ * scale)));
    int dstH = (std::max)(1, static_cast<int>(std::round(canvasH_ * scale)));
    int dstX = (clientW - dstW) / 2;
    int dstY = (clientH - dstH) / 2;

    // Fill letterbox margins with deep space dark background
    HBRUSH marginBrush = CreateSolidBrush(RGB(6, 8, 18));
    if (dstX > 0) {
        RECT leftR{0, 0, dstX, clientH};
        RECT rightR{dstX + dstW, 0, clientW, clientH};
        FillRect(targetDc, &leftR, marginBrush);
        FillRect(targetDc, &rightR, marginBrush);
    }
    if (dstY > 0) {
        RECT topR{0, 0, clientW, dstY};
        RECT botR{0, dstY + dstH, clientW, clientH};
        FillRect(targetDc, &topR, marginBrush);
        FillRect(targetDc, &botR, marginBrush);
    }
    DeleteObject(marginBrush);

    SetStretchBltMode(targetDc, HALFTONE);
    SetBrushOrgEx(targetDc, 0, 0, nullptr);
    StretchBlt(targetDc, dstX, dstY, dstW, dstH,
               frameDc_, 0, 0, canvasW_, canvasH_, SRCCOPY);
}

bool PinballRenderer::clientToLogical(int clientX, int clientY, int clientW, int clientH, Vec2& outLogical) const {
    if (clientW <= 0 || clientH <= 0) return false;
    float scaleX = static_cast<float>(clientW) / static_cast<float>(canvasW_);
    float scaleY = static_cast<float>(clientH) / static_cast<float>(canvasH_);
    float scale = (std::min)(scaleX, scaleY);
    if (scale <= 1e-4f) return false;

    float dstW = canvasW_ * scale;
    float dstH = canvasH_ * scale;
    float dstX = (clientW - dstW) * 0.5f;
    float dstY = (clientH - dstH) * 0.5f;

    outLogical.x = (clientX - dstX) / scale;
    outLogical.y = (clientY - dstY) / scale;
    return outLogical.x >= 0.0f && outLogical.x <= CANVAS_W &&
           outLogical.y >= 0.0f && outLogical.y <= CANVAS_H;
}

} // namespace pinball
