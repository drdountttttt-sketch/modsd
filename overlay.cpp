#include "overlay.hpp"
#include "offsets.hpp"
#include "version.hpp"
#include <gdiplus.h>
#include <malloc.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cwchar>
#include <vector>

namespace au {

namespace {

constexpr wchar_t kOverlayClass[] = L"AuCheatOverlayWnd";

// GDI+ surface: every frame is drawn into a straight-alpha ARGB bitmap, then
// premultiplied into a top-down DIB and pushed with UpdateLayeredWindow(ULW_ALPHA).
// Per-pixel alpha: translucent fills, soft shadows, antialiased text, glows.
struct Surface {
    int w = 0, h = 0;
    uint32_t* argb = nullptr;
    Gdiplus::Bitmap* bmp = nullptr;
    Gdiplus::Graphics* gfx = nullptr;
    HDC memDc = nullptr;
    HBITMAP dib = nullptr;
    HBITMAP oldBmp = nullptr;
    void* dibBits = nullptr;
    Gdiplus::FontFamily* family = nullptr;
    Gdiplus::Font* fBold = nullptr;
    Gdiplus::Font* fSemi = nullptr;
    Gdiplus::Font* fSmall = nullptr;
    Gdiplus::Font* fTiny = nullptr;
    Gdiplus::Font* fName = nullptr;      // dynamic Name Text Size font
    float namePx = 0.0f;
};
Surface g_s;
ULONG_PTR g_gdipToken = 0;
bool g_gdipUp = false;

void freeSurface() {
    delete g_s.gfx; g_s.gfx = nullptr;
    delete g_s.bmp; g_s.bmp = nullptr;
    if (g_s.argb) { _aligned_free(g_s.argb); g_s.argb = nullptr; }
    if (g_s.memDc) {
        if (g_s.oldBmp) SelectObject(g_s.memDc, g_s.oldBmp);
        DeleteDC(g_s.memDc);
    }
    if (g_s.dib) DeleteObject(g_s.dib);
    g_s.memDc = nullptr; g_s.dib = nullptr; g_s.oldBmp = nullptr; g_s.dibBits = nullptr;
    g_s.w = g_s.h = 0;
}

void freeFonts() {
    delete g_s.fBold; delete g_s.fSemi; delete g_s.fSmall; delete g_s.fTiny;
    delete g_s.fName;
    delete g_s.family;
    g_s.fBold = g_s.fSemi = g_s.fSmall = g_s.fTiny = g_s.fName = nullptr;
    g_s.namePx = 0.0f;
    g_s.family = nullptr;
}

// Name Text Size slider: rebuild the bold name font only when the px changes.
Gdiplus::Font* ensureNameFont(float px) {
    px = std::clamp(px, 8.0f, 24.0f);
    if (g_s.fName && std::fabs(g_s.namePx - px) < 0.24f) return g_s.fName;
    delete g_s.fName;
    g_s.fName = new Gdiplus::Font(g_s.family, px, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    g_s.namePx = px;
    return g_s.fName;
}

bool ensureFonts() {
    if (g_s.fBold) return true;
    g_s.family = new Gdiplus::FontFamily(L"Segoe UI");
    if (g_s.family->GetLastStatus() != Gdiplus::Ok) {
        delete g_s.family;
        g_s.family = new Gdiplus::FontFamily(L"Arial");
    }
    g_s.fBold  = new Gdiplus::Font(g_s.family, 14.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    g_s.fSemi  = new Gdiplus::Font(g_s.family, 13.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    g_s.fSmall = new Gdiplus::Font(g_s.family, 11.5f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    g_s.fTiny  = new Gdiplus::Font(g_s.family, 10.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    return g_s.fBold && g_s.fSemi && g_s.fSmall && g_s.fTiny;
}

bool ensureSurface(int w, int h) {
    if (w <= 0 || h <= 0) return false;
    if (g_s.gfx && g_s.w == w && g_s.h == h) return true;
    freeSurface();
    if (!ensureFonts()) return false;

    g_s.argb = static_cast<uint32_t*>(_aligned_malloc(static_cast<size_t>(w) * h * 4, 16));
    if (!g_s.argb) return false;
    std::memset(g_s.argb, 0, static_cast<size_t>(w) * h * 4);

    g_s.bmp = new Gdiplus::Bitmap(w, h, w * 4, PixelFormat32bppARGB, reinterpret_cast<BYTE*>(g_s.argb));
    g_s.gfx = new Gdiplus::Graphics(g_s.bmp);
    g_s.gfx->SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g_s.gfx->SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    g_s.gfx->SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
    g_s.gfx->SetCompositingQuality(Gdiplus::CompositingQualityHighQuality);

    HDC screen = GetDC(nullptr);
    g_s.memDc = CreateCompatibleDC(screen);
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    g_s.dib = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &g_s.dibBits, nullptr, 0);
    ReleaseDC(nullptr, screen);
    if (!g_s.memDc || !g_s.dib || !g_s.dibBits) { freeSurface(); return false; }
    g_s.oldBmp = static_cast<HBITMAP>(SelectObject(g_s.memDc, g_s.dib));
    g_s.w = w;
    g_s.h = h;
    return true;
}

// --- GDI+ helpers ----------------------------------------------------------------

Gdiplus::Color col(uint32_t rgb, BYTE a = 255) {
    return Gdiplus::Color(a, (rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);
}

uint32_t dimRgb(uint32_t c, float f) {
    uint32_t r = static_cast<uint32_t>(((c >> 16) & 0xFF) * f);
    uint32_t g = static_cast<uint32_t>(((c >> 8) & 0xFF) * f);
    uint32_t b = static_cast<uint32_t>((c & 0xFF) * f);
    return (r << 16) | (g << 8) | b;
}

void addRound(Gdiplus::GraphicsPath& p, const Gdiplus::RectF& r, float rad) {
    const float d = std::min({rad * 2.0f, r.Width, r.Height});
    if (d <= 0.5f) { p.AddRectangle(r); return; }
    p.AddArc(r.X, r.Y, d, d, 180.0f, 90.0f);
    p.AddArc(r.GetRight() - d, r.Y, d, d, 270.0f, 90.0f);
    p.AddArc(r.GetRight() - d, r.GetBottom() - d, d, d, 0.0f, 90.0f);
    p.AddArc(r.X, r.GetBottom() - d, d, d, 90.0f, 90.0f);
    p.CloseFigure();
}

void fillRound(Gdiplus::Graphics& g, const Gdiplus::RectF& r, float rad, const Gdiplus::Color& c) {
    Gdiplus::GraphicsPath p;
    addRound(p, r, rad);
    Gdiplus::SolidBrush b(c);
    g.FillPath(&b, &p);
}

void strokeRound(Gdiplus::Graphics& g, const Gdiplus::RectF& r, float rad, const Gdiplus::Color& c, float width) {
    Gdiplus::GraphicsPath p;
    addRound(p, r, rad);
    Gdiplus::Pen pen(c, width);
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    g.DrawPath(&pen, &p);
}

Gdiplus::SizeF measure(Gdiplus::Graphics& g, Gdiplus::Font* f, const std::wstring& s) {
    Gdiplus::RectF box;
    g.MeasureString(s.c_str(), static_cast<INT>(s.size()), f, Gdiplus::PointF(0, 0), &box);
    return Gdiplus::SizeF(box.Width, box.Height);
}

void drawText(Gdiplus::Graphics& g, Gdiplus::Font* f, const std::wstring& s, const Gdiplus::RectF& r,
              const Gdiplus::Color& c, Gdiplus::StringAlignment hAlign = Gdiplus::StringAlignmentCenter,
              Gdiplus::StringAlignment vAlign = Gdiplus::StringAlignmentCenter, bool shadow = true) {
    Gdiplus::StringFormat fmt;
    fmt.SetAlignment(hAlign);
    fmt.SetLineAlignment(vAlign);
    fmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
    Gdiplus::SolidBrush br(c);
    if (shadow) {
        Gdiplus::SolidBrush sh(Gdiplus::Color(150, 0, 0, 0));
        Gdiplus::RectF off(r.X + 1.0f, r.Y + 1.0f, r.Width, r.Height);
        g.DrawString(s.c_str(), static_cast<INT>(s.size()), f, off, &fmt, &sh);
    }
    g.DrawString(s.c_str(), static_cast<INT>(s.size()), f, r, &fmt, &br);
}

void drawPanel(Gdiplus::Graphics& g, const Gdiplus::RectF& panel, const Gdiplus::Color& fill) {
    fillRound(g, Gdiplus::RectF(panel.X + 1, panel.Y + 2, panel.Width, panel.Height), 9.0f, Gdiplus::Color(90, 0, 0, 0));
    fillRound(g, panel, 9.0f, fill);
    strokeRound(g, panel, 9.0f, Gdiplus::Color(180, 70, 78, 92), 1.0f);
}

// Dark translucent plate with a coloured caption, bottom-anchored on centerX.
// Returns the plate top Y so callers can stack another plate above it.
float drawPlate(Gdiplus::Graphics& g, Gdiplus::Font* f, const std::wstring& s, float centerX, float bottomY,
                const Gdiplus::Color& bg, const Gdiplus::Color& border, const Gdiplus::Color& fg, bool plates) {
    const Gdiplus::SizeF sz = measure(g, f, s);
    const float padX = 7.0f, padY = 2.0f;
    const float pw = sz.Width + padX * 2, ph = sz.Height + padY * 2;
    Gdiplus::RectF r(centerX - pw * 0.5f, bottomY - ph, pw, ph);
    if (plates) {
        fillRound(g, r, ph * 0.35f, bg);
        strokeRound(g, r, ph * 0.35f, border, 1.0f);
    }
    drawText(g, f, s, r, fg);
    return r.Y;
}

bool isFriendName(const Config& cfg, const std::wstring& name) {
    if (!cfg.friendMarkers || name.empty()) return false;
    for (const auto& f : cfg.friends) {
        if (_wcsicmp(f.c_str(), name.c_str()) == 0) return true;
    }
    return false;
}

const CustomLabel* findLabel(const Config& cfg, const std::wstring& name) {
    if (!cfg.customLabels) return nullptr;
    for (const auto& l : cfg.labels) {
        if (_wcsicmp(l.name.c_str(), name.c_str()) == 0) return &l;
    }
    return nullptr;
}

struct ScreenPt { float x = 0, y = 0; };

ScreenPt worldToScreen(Vec2 world, Vec2 cam, float ortho, int W, int H) {
    const float scale = (static_cast<float>(H) * 0.5f) / std::max(ortho, 0.1f);
    ScreenPt p;
    p.x = (world.x - cam.x) * scale + static_cast<float>(W) * 0.5f;
    p.y = static_cast<float>(H) * 0.5f - (world.y - cam.y) * scale;
    return p;
}

uint32_t playerColor(const PlayerEsp& p, const Config& cfg) {
    if (p.local) return 0x35D07F;
    if (p.dead) return 0x9AA0A6;
    if (roleIsImpostor(p.role)) return 0xFF3B30;
    if (!cfg.playerColors) return 0xD8DEE9;
    return colorRgb(p.colorId);
}

// Custom tracer styles: 0 Line (gradient), 1 Beam (glow stack), 2 Arrow
// (line + head at the player), 3 Dashed.
void drawTracer(Gdiplus::Graphics& g, int W, int H, const ScreenPt& sp, uint32_t rgb, const Config& cfg) {
    const float sx = static_cast<float>(W) * 0.5f, sy = static_cast<float>(H);
    const float ex = sp.x, ey = sp.y;
    const float dx = ex - sx, dy = ey - sy;
    if (std::fabs(dx) < 1.0f && std::fabs(dy) < 1.0f) return;
    const float th = std::clamp(cfg.tracerThickness, 0.5f, 6.0f);
    const Gdiplus::Color head(216, (rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);
    const Gdiplus::Color tail(8, (rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);

    auto gradient = [&]() {
        auto* br = new Gdiplus::LinearGradientBrush(Gdiplus::PointF(sx, sy), Gdiplus::PointF(ex, ey), tail, head);
        br->SetWrapMode(Gdiplus::WrapModeTileFlipXY);
        return br;
    };

    const int style = std::clamp(cfg.tracerStyle, 0, 3);
    if (style == 0) {
        auto* br = gradient();
        Gdiplus::Pen pen(br, th);
        pen.SetStartCap(Gdiplus::LineCapRound);
        pen.SetEndCap(Gdiplus::LineCapRound);
        g.DrawLine(&pen, sx, sy, ex, ey);
        delete br;
    } else if (style == 1) {
        auto* br = gradient();
        Gdiplus::Pen outer(Gdiplus::Color(46, (rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF), th * 3.4f);
        outer.SetStartCap(Gdiplus::LineCapRound);
        outer.SetEndCap(Gdiplus::LineCapRound);
        g.DrawLine(&outer, sx, sy, ex, ey);
        Gdiplus::Pen mid(Gdiplus::Color(110, (rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF), th * 1.9f);
        mid.SetStartCap(Gdiplus::LineCapRound);
        mid.SetEndCap(Gdiplus::LineCapRound);
        g.DrawLine(&mid, sx, sy, ex, ey);
        Gdiplus::Pen core(br, std::max(0.8f, th * 0.9f));
        core.SetStartCap(Gdiplus::LineCapRound);
        core.SetEndCap(Gdiplus::LineCapRound);
        g.DrawLine(&core, sx, sy, ex, ey);
        delete br;
    } else if (style == 2) {
        auto* br = gradient();
        Gdiplus::Pen pen(br, th);
        pen.SetStartCap(Gdiplus::LineCapRound);
        g.DrawLine(&pen, sx, sy, ex, ey);
        delete br;
        const float len = std::sqrt(dx * dx + dy * dy);
        const float ux = dx / len, uy = dy / len;
        const float hs = 7.0f + th * 2.4f;
        Gdiplus::PointF headPts[3] = {
            Gdiplus::PointF(ex, ey),
            Gdiplus::PointF(ex - ux * hs - uy * hs * 0.55f, ey - uy * hs + ux * hs * 0.55f),
            Gdiplus::PointF(ex - ux * hs + uy * hs * 0.55f, ey - uy * hs - ux * hs * 0.55f),
        };
        Gdiplus::SolidBrush hb(Gdiplus::Color(235, (rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF));
        g.FillPolygon(&hb, headPts, 3);
    } else {
        auto* br = gradient();
        Gdiplus::Pen pen(br, th);
        pen.SetDashStyle(Gdiplus::DashStyleDash);
        pen.SetStartCap(Gdiplus::LineCapRound);
        pen.SetEndCap(Gdiplus::LineCapRound);
        g.DrawLine(&pen, sx, sy, ex, ey);
        delete br;
    }
}

void drawArrow(Gdiplus::Graphics& g, int W, int H, const ScreenPt& sp, uint32_t rgb, const std::wstring& label) {
    float dx = sp.x - static_cast<float>(W) * 0.5f;
    float dy = sp.y - static_cast<float>(H) * 0.5f;
    const float len = std::sqrt(dx * dx + dy * dy);
    if (len < 1.0f) return;
    dx /= len; dy /= len;
    const float margin = 34.0f;
    const float hx = static_cast<float>(W) * 0.5f - margin;
    const float hy = static_cast<float>(H) * 0.5f - margin;
    float t = 1e9f;
    if (std::fabs(dx) > 1e-4f) t = std::min(t, hx / std::fabs(dx));
    if (std::fabs(dy) > 1e-4f) t = std::min(t, hy / std::fabs(dy));
    if (t < 0 || t > 1e8f) return;
    const float px = static_cast<float>(W) * 0.5f + dx * t;
    const float py = static_cast<float>(H) * 0.5f + dy * t;
    const float ang = std::atan2(dy, dx);
    const float ca = std::cos(ang), sa = std::sin(ang);
    auto rot = [&](float x, float y) -> Gdiplus::PointF {
        return Gdiplus::PointF(px + x * ca - y * sa, py + x * sa + y * ca);
    };
    Gdiplus::PointF pts[3] = { rot(15, 0), rot(-9, -8), rot(-9, 8) };
    Gdiplus::SolidBrush fill(col(rgb, 235));
    Gdiplus::Pen edge(Gdiplus::Color(200, 10, 10, 12), 1.5f);
    g.FillPolygon(&fill, pts, 3);
    g.DrawPolygon(&edge, pts, 3);

    const Gdiplus::SizeF sz = measure(g, g_s.fTiny, label);
    Gdiplus::RectF plate(px - sz.Width * 0.5f - 4, py + 13, sz.Width + 8, sz.Height + 2);
    fillRound(g, plate, 5.0f, Gdiplus::Color(170, 14, 16, 20));
    drawText(g, g_s.fTiny, label, plate, col(rgb, 255));
}

void renderPlayer(Gdiplus::Graphics& g, int H, const Config& cfg, const Snapshot& snap, const PlayerEsp& p,
                  const ScreenPt& sp, float dist, float ortho) {
    const float scale = (static_cast<float>(H) * 0.5f) / std::max(ortho, 0.1f);
    // Camera Zoom scales only the ESP geometry around the player's centre; the
    // projected position is fixed to the live orthographic size so the box can
    // never drift off the player.
    const float zoom = std::clamp(cfg.cameraZoom, 0.5f, 3.0f);
    const float halfW = off::kPlayerHalfWidth * scale * zoom;
    const float halfH = off::kPlayerHalfHeight * scale * zoom;
    const float left = sp.x - halfW, right = sp.x + halfW;
    const float top = sp.y - halfH, bottom = sp.y + halfH;
    const float bw = halfW * 2.0f, bh = halfH * 2.0f;
    const Gdiplus::RectF box(left, top, bw, bh);

    const bool impostor = roleIsImpostor(p.role) && !p.local && !p.dead;
    const bool friendFlag = isFriendName(cfg, p.name);
    const bool hostFlag = cfg.hostIndicator && !p.local && snap.hostId >= 0 && p.pid == snap.hostId;
    const uint32_t rgb = playerColor(p, cfg);
    const float pulse = 0.5f + 0.5f * std::sin(static_cast<float>(GetTickCount64() % 100000) / 190.0f);
    const float th = std::clamp(cfg.boxThickness, 1.0f, 6.0f);
    const BYTE boxAlpha = static_cast<BYTE>(std::clamp(cfg.boxOpacity, 0.0f, 100.0f) * 2.55f + 0.5f);
    const Gdiplus::Color boxCol = col(rgb, p.dead ? static_cast<BYTE>(boxAlpha * 0.75f) : boxAlpha);

    // Player Outlines: soft outer halo plus crisp outer stroke around the body.
    if (cfg.outlines) {
        strokeRound(g, Gdiplus::RectF(left - 4.0f, top - 4.0f, bw + 8.0f, bh + 8.0f), 8.0f,
                    col(rgb, 62), th * 2.6f);
        strokeRound(g, Gdiplus::RectF(left - 1.5f, top - 1.5f, bw + 3.0f, bh + 3.0f), 6.0f,
                    col(rgb, 232), 1.2f);
    }

    // Impostor glow (Adjustable Glow): pulse scaled by glowStrength.
    if (cfg.glow && impostor && cfg.glowStrength > 0.01f) {
        const float gs = std::clamp(cfg.glowStrength, 0.0f, 2.0f);
        const BYTE ga = static_cast<BYTE>(std::clamp((45.0f + 115.0f * pulse) * gs, 0.0f, 255.0f));
        strokeRound(g, Gdiplus::RectF(box.X - 3.0f, box.Y - 3.0f, bw + 6.0f, bh + 6.0f),
                    7.0f, Gdiplus::Color(ga, 255, 59, 48), 4.6f + gs * 2.2f);
        strokeRound(g, Gdiplus::RectF(box.X - 1.5f, box.Y - 1.5f, bw + 3.0f, bh + 3.0f),
                    5.0f, Gdiplus::Color(static_cast<BYTE>(ga / 2), 255, 120, 100), 2.0f);
    }

    // Translucent body fill (Box Fill).
    if (cfg.fill) {
        const BYTE fa = static_cast<BYTE>((p.dead ? 22 : 48) * boxAlpha / 255);
        fillRound(g, box, 4.0f, col(dimRgb(rgb, 0.85f), fa));
    }

    // 2D Boxes: drop shadow plus solid (dashed when dead) rounded outline.
    if (cfg.boxes) {
        strokeRound(g, Gdiplus::RectF(box.X + 1.5f, box.Y + 2.0f, bw, bh), 4.0f,
                    Gdiplus::Color(110, 0, 0, 0), std::min(th + 0.6f, 7.0f));
        Gdiplus::GraphicsPath path;
        addRound(path, box, 4.0f);
        Gdiplus::Pen pen(boxCol, th);
        if (p.dead) pen.SetDashStyle(Gdiplus::DashStyleDash);
        pen.SetLineJoin(Gdiplus::LineJoinRound);
        g.DrawPath(&pen, &path);
    }

    // Corner Boxes: corner brackets only.
    if (cfg.cornerBoxes) {
        const float bx = std::max(8.0f, bw * 0.22f);
        const float by = std::max(8.0f, bh * 0.22f);
        Gdiplus::Pen pen(boxCol, th);
        pen.SetLineJoin(Gdiplus::LineJoinMiter);
        g.DrawLine(&pen, left, top + by, left, top);
        g.DrawLine(&pen, left, top, left + bx, top);
        g.DrawLine(&pen, right - bx, top, right, top);
        g.DrawLine(&pen, right, top, right, top + by);
        g.DrawLine(&pen, right, bottom - by, right, bottom);
        g.DrawLine(&pen, right, bottom, right - bx, bottom);
        g.DrawLine(&pen, left + bx, bottom, left, bottom);
        g.DrawLine(&pen, left, bottom, left, bottom - by);
    }

    // 3D Boxes: wireframe cuboid. Back face shifted up-right, edges connect.
    if (cfg.box3d) {
        const float dx = bw * 0.26f, dy = -bh * 0.28f;
        const float r = right + dx, l = left + dx, t = top + dy, b = bottom + dy;
        Gdiplus::Pen backPen(col(rgb, static_cast<BYTE>(boxAlpha * 0.55f)), std::max(1.0f, th * 0.7f));
        backPen.SetDashStyle(Gdiplus::DashStyleDash);
        Gdiplus::Pen edgePen(col(rgb, boxAlpha), std::max(1.0f, th * 0.8f));
        g.DrawRectangle(&backPen, l, t, bw, bh);
        g.DrawLine(&edgePen, left, top, l, t);
        g.DrawLine(&edgePen, right, top, r, t);
        g.DrawLine(&edgePen, right, bottom, r, b);
        g.DrawLine(&edgePen, left, bottom, l, b);
        Gdiplus::PointF topFace[4] = {{left, top}, {right, top}, {r, t}, {l, t}};
        Gdiplus::PointF sideFace[4] = {{right, top}, {r, t}, {r, b}, {right, bottom}};
        Gdiplus::SolidBrush tf(col(rgb, static_cast<BYTE>(boxAlpha * 0.16f)));
        Gdiplus::SolidBrush sf(col(rgb, static_cast<BYTE>(boxAlpha * 0.10f)));
        g.FillPolygon(&tf, topFace, 4);
        g.FillPolygon(&sf, sideFace, 4);
        g.DrawPolygon(&edgePen, topFace, 4);
        g.DrawPolygon(&edgePen, sideFace, 4);
        if (!cfg.boxes) {
            Gdiplus::Pen frontPen(boxCol, std::max(1.0f, th * 0.8f));
            g.DrawRectangle(&frontPen, left, top, bw, bh);
        }
    }

    // Skeleton Display: stick figure anchored to the tracked player position.
    if (cfg.skeleton) {
        const float cx = sp.x;
        const float headR = bh * 0.11f;
        const float shoulderY = top + bh * 0.31f;
        const float hipY = top + bh * 0.64f;
        const float shoulderSpan = bw * 0.34f;
        const float hipSpan = bw * 0.21f;
        Gdiplus::Pen bone(col(rgb, 245), std::max(1.2f, th * 0.75f));
        bone.SetLineJoin(Gdiplus::LineJoinRound);
        bone.SetStartCap(Gdiplus::LineCapRound);
        bone.SetEndCap(Gdiplus::LineCapRound);
        if (p.dead) bone.SetDashStyle(Gdiplus::DashStyleDash);
        g.DrawEllipse(&bone, cx - headR, top + bh * 0.03f, headR * 2.0f, headR * 2.0f);
        g.DrawLine(&bone, cx, top + bh * 0.03f + headR * 2.0f, cx, hipY);
        g.DrawLine(&bone, cx - shoulderSpan, shoulderY, cx + shoulderSpan, shoulderY);
        g.DrawLine(&bone, cx - hipSpan, hipY, cx + hipSpan, hipY);
        Gdiplus::SolidBrush joint(col(rgb, 248));
        for (int side = -1; side <= 1; side += 2) {
            const float sx2 = cx + side * shoulderSpan;
            const float ex = cx + side * bw * 0.50f;
            const float ey = top + bh * 0.48f;
            const float hx = cx + side * bw * 0.46f;
            const float hy = top + bh * 0.61f;
            g.DrawLine(&bone, sx2, shoulderY, ex, ey);
            g.DrawLine(&bone, ex, ey, hx, hy);
            g.FillEllipse(&joint, ex - 2.0f, ey - 2.0f, 4.0f, 4.0f);
            const float lx = cx + side * hipSpan;
            const float kx = cx + side * bw * 0.25f;
            const float ky = top + bh * 0.82f;
            const float fx = cx + side * bw * 0.27f;
            g.DrawLine(&bone, lx, hipY, kx, ky);
            g.DrawLine(&bone, kx, ky, fx, bottom);
            g.FillEllipse(&joint, kx - 2.0f, ky - 2.0f, 4.0f, 4.0f);
            g.FillEllipse(&joint, sx2 - 1.8f, shoulderY - 1.8f, 3.6f, 3.6f);
        }
        g.FillEllipse(&joint, cx - 2.2f, hipY - 2.2f, 4.4f, 4.4f);
    }

    // Health / Status bar directly under the box.
    float underY = bottom + 4.0f;
    if (cfg.healthStatus) {
        const float barH = 4.5f;
        const Gdiplus::RectF bar(left, bottom + 4.0f, bw, barH);
        fillRound(g, bar, 2.0f, Gdiplus::Color(185, 10, 12, 16));
        float frac = 1.0f;
        uint32_t fillRgb = 0x35D07F;
        if (p.dead) { frac = 0.0f; fillRgb = 0x7A4040; }
        else if (p.disconnected) { frac = 0.25f; fillRgb = 0x8A90A0; }
        else if (p.inVent) { frac = 0.5f + 0.3f * pulse; fillRgb = 0x76D0FF; }
        else if (impostor) { fillRgb = 0xFF5C54; }
        if (frac > 0.01f) {
            fillRound(g, Gdiplus::RectF(bar.X, bar.Y, bar.Width * std::clamp(frac, 0.0f, 1.0f), barH),
                      2.0f, col(fillRgb, 245));
        }
        Gdiplus::Pen edge(Gdiplus::Color(140, 70, 78, 92), 1.0f);
        g.DrawRectangle(&edge, bar.X, bar.Y, bar.Width, bar.Height);
        underY = bar.GetBottom() + 4.0f;
    }

    // --- Stacked labels above the box (name, role, custom label) -------------------
    const Gdiplus::Color ink(255, 242, 244, 247);
    const Gdiplus::Color plateBg(176, 12, 14, 18);
    const Gdiplus::Color plateBorder = friendFlag ? Gdiplus::Color(235, 107, 232, 255)
                                                  : Gdiplus::Color(190, 70, 78, 92);

    const float stackBottom = top - 5.0f;
    if (cfg.names || cfg.roles || p.dead || p.inVent || friendFlag || hostFlag) {
        float cursor = stackBottom;
        const bool roleShown = cfg.roles && !p.dead && !p.local;
        if (roleShown) {
            const wchar_t* rn = roleName(p.role);
            if (p.role == 0) {
                cursor = drawPlate(g, g_s.fSmall, rn, sp.x, cursor + 1.0f,
                                   Gdiplus::Color(150, 12, 14, 18), Gdiplus::Color(110, 120, 132, 148),
                                   Gdiplus::Color(205, 165, 180, 196), cfg.plates) - 1.0f;
            } else if (impostor) {
                cursor = drawPlate(g, g_s.fTiny, L"IMPOSTOR", sp.x, cursor + 1.0f,
                                   Gdiplus::Color(225, 198, 38, 32), Gdiplus::Color(255, 255, 96, 84),
                                   Gdiplus::Color(255, 255, 255, 255), cfg.plates) - 1.0f;
                if (p.role != 1) {
                    cursor = drawPlate(g, g_s.fTiny, rn, sp.x, cursor + 1.0f,
                                       Gdiplus::Color(185, 70, 16, 16), Gdiplus::Color(170, 255, 110, 100),
                                       Gdiplus::Color(255, 255, 190, 180), cfg.plates) - 1.0f;
                }
            } else {
                cursor = drawPlate(g, g_s.fTiny, rn, sp.x, cursor + 1.0f,
                                   Gdiplus::Color(200, 14, 70, 96), Gdiplus::Color(230, 89, 216, 255),
                                   Gdiplus::Color(255, 190, 240, 255), cfg.plates) - 1.0f;
            }
        }
        const CustomLabel* cl = findLabel(cfg, p.name);
        if (cl) {
            cursor = drawPlate(g, g_s.fTiny, cl->label, sp.x, cursor + 1.0f,
                               Gdiplus::Color(205, 48, 30, 76), Gdiplus::Color(235, 190, 140, 255),
                               Gdiplus::Color(255, 236, 216, 255), cfg.plates) - 1.0f;
        }
        if (cfg.names || p.dead || p.inVent || friendFlag || hostFlag) {
            std::wstring title;
            if (friendFlag) title += L"\x2605 ";
            title += p.name.empty() ? L"???" : p.name;
            if (p.local) title += L" (you)";
            if (cfg.playerStatus) {
                if (p.dead) title += L"  [DEAD]";
                else if (p.inVent) title += L"  [VENT]";
                if (p.disconnected) title += L"  [OFFLINE]";
            }
            if (hostFlag) title += L"  [HOST]";
            const Gdiplus::Color fg = p.dead ? Gdiplus::Color(230, 196, 202, 210)
                                             : (friendFlag ? Gdiplus::Color(255, 170, 240, 255) : ink);
            Gdiplus::Font* nameFont = ensureNameFont(cfg.nameSize);
            drawPlate(g, nameFont, title, sp.x, cursor + 1.0f, plateBg,
                      p.local ? Gdiplus::Color(230, 80, 220, 150) : plateBorder, fg, cfg.plates);
        }
    }

    // --- Distance Labels under the box (below the health bar when present) --------
    if (cfg.distance) {
        wchar_t buf[48]{};
        swprintf(buf, 48, L"%.1f m", dist);
        const Gdiplus::SizeF sz = measure(g, g_s.fSmall, buf);
        const Gdiplus::RectF r(sp.x - sz.Width * 0.5f - 5, underY, sz.Width + 10, sz.Height + 3);
        if (cfg.plates) {
            fillRound(g, r, 5.0f, Gdiplus::Color(160, 12, 14, 18));
            strokeRound(g, r, 5.0f, Gdiplus::Color(140, 70, 78, 92), 1.0f);
        }
        drawText(g, g_s.fSmall, buf, r, Gdiplus::Color(235, 214, 220, 228));
    }

    // Small colour chip riding the top-left corner of the box for quick colour read.
    if (cfg.boxes || cfg.cornerBoxes || cfg.box3d) {
        fillRound(g, Gdiplus::RectF(left - 3, top - 3, 8, 8), 2.0f, col(rgb, 255));
    }
}

void drawHud(Gdiplus::Graphics& g, int W, const Config& cfg, const Snapshot& snap) {
    int impostors = 0, dead = 0;
    const PlayerEsp* local = nullptr;
    for (const auto& p : snap.players) {
        if (p.local) local = &p;
        if (p.dead) { ++dead; }
        else if (roleIsImpostor(p.role)) { ++impostors; }
    }

    struct Seg { std::wstring text; Gdiplus::Color color; };
    std::vector<Seg> segs;
    if (cfg.playerCount) {
        segs.push_back({std::to_wstring(snap.players.size()) + L" players", Gdiplus::Color(255, 234, 238, 244)});
    }
    segs.push_back({std::to_wstring(impostors) + (impostors == 1 ? L" impostor" : L" impostors"),
                    impostors > 0 ? Gdiplus::Color(255, 255, 96, 84) : Gdiplus::Color(180, 160, 170, 182)});
    segs.push_back({std::to_wstring(dead) + L" dead", Gdiplus::Color(220, 176, 184, 196)});
    if (local) {
        const wchar_t* rn = roleName(local->role);
        segs.push_back({std::wstring(L"you: ") + rn,
                        local->dead ? Gdiplus::Color(210, 176, 184, 196)
                                    : (roleIsImpostor(local->role) ? Gdiplus::Color(255, 255, 96, 84)
                                                                   : Gdiplus::Color(255, 109, 224, 164))});
    }
    int taskPct = -1;
    if (snap.hasTasks && snap.totalTasks > 0) {
        taskPct = std::clamp(static_cast<int>(100.0f * snap.completedTasks / snap.totalTasks + 0.5f), 0, 100);
        segs.push_back({std::to_wstring(taskPct) + L"% tasks", Gdiplus::Color(255, 118, 208, 255)});
    }

    const Gdiplus::SizeF gap(16.0f, 0);
    float totalW = 0;
    std::vector<Gdiplus::SizeF> sizes;
    for (const auto& s : segs) {
        const Gdiplus::SizeF sz = measure(g, g_s.fSemi, s.text);
        sizes.push_back(sz);
        totalW += sz.Width;
    }
    totalW += gap.Width * static_cast<float>(segs.size() - 1);
    const float maxTextH = measure(g, g_s.fSemi, L"Ag").Height;
    const float pillW = totalW + 26.0f, pillH = maxTextH + 8.0f;
    Gdiplus::RectF pill((W - pillW) * 0.5f, 10.0f, pillW, pillH);

    fillRound(g, Gdiplus::RectF(pill.X + 1, pill.Y + 2, pill.Width, pill.Height), 8.0f, Gdiplus::Color(90, 0, 0, 0));
    fillRound(g, pill, 8.0f, Gdiplus::Color(172, 12, 14, 18));
    strokeRound(g, pill, 8.0f, Gdiplus::Color(190, 70, 78, 92), 1.0f);

    float x = pill.X + 13.0f;
    for (size_t i = 0; i < segs.size(); ++i) {
        Gdiplus::RectF r(x, pill.Y, sizes[i].Width, pill.Height);
        drawText(g, g_s.fSemi, segs[i].text, r, segs[i].color, Gdiplus::StringAlignmentNear);
        x += sizes[i].Width + gap.Width;
    }

    // Task progress bar hugging the bottom of the HUD pill.
    if (taskPct >= 0) {
        const float bx = pill.X + 13.0f, bw = pill.Width - 26.0f, by = pill.GetBottom() - 4.5f;
        fillRound(g, Gdiplus::RectF(bx, by, bw, 2.5f), 1.2f, Gdiplus::Color(120, 60, 70, 84));
        if (taskPct > 0) {
            fillRound(g, Gdiplus::RectF(bx, by, bw * (taskPct / 100.0f), 2.5f), 1.2f,
                      Gdiplus::Color(255, 118, 208, 255));
        }
    }
}

void drawPlayerList(Gdiplus::Graphics& g, int W, const Config& cfg, const Snapshot& snap) {
    struct Row { const PlayerEsp* p; float dist; };
    std::vector<Row> rows;
    rows.reserve(snap.players.size());
    for (const auto& p : snap.players) {
        if (p.local && !cfg.showLocal && !cfg.localHighlight) continue;
        if (p.local && !cfg.showLocal && cfg.localHighlight) {
            // localHighlight keeps "you" visible even when Show Local Player is off in 3D
        }
        if (p.dead && !cfg.dead && !p.local) continue;
        const float dx = p.pos.x - snap.cam.x, dy = p.pos.y - snap.cam.y;
        rows.push_back({&p, std::sqrt(dx * dx + dy * dy)});
    }
    if (rows.empty()) return;

    const int sortMode = std::clamp(cfg.playerSort, 0, 2);
    std::sort(rows.begin(), rows.end(), [&](const Row& a, const Row& b) {
        if (a.p->local != b.p->local) return a.p->local;
        if (sortMode == 1) {
            const int c = _wcsicmp(a.p->name.c_str(), b.p->name.c_str());
            if (c != 0) return c < 0;
        } else if (sortMode == 2) {
            const bool ai = roleIsImpostor(a.p->role) && !a.p->dead;
            const bool bi = roleIsImpostor(b.p->role) && !b.p->dead;
            if (ai != bi) return ai;
            if (a.p->role != b.p->role) return a.p->role < b.p->role;
        }
        return a.dist < b.dist;
    });

    const float rowH = 22.0f, padX = 10.0f;
    const float panelW = 262.0f;
    const int maxRows = std::min<int>(static_cast<int>(rows.size()), 16);
    const float headerH = 24.0f;
    const float panelH = headerH + rowH * maxRows + 8.0f;
    Gdiplus::RectF panel(static_cast<float>(W) - panelW - 12.0f, 46.0f, panelW, panelH);

    drawPanel(g, panel, Gdiplus::Color(170, 12, 14, 18));

    std::wstring hdr = L"PLAYERS";
    if (cfg.playerCount) hdr += L"  " + std::to_wstring(rows.size());
    drawText(g, g_s.fTiny, hdr, Gdiplus::RectF(panel.X + padX, panel.Y + 3, panel.Width - padX * 2, headerH - 3),
             Gdiplus::Color(220, 160, 170, 186), Gdiplus::StringAlignmentNear);
    Gdiplus::Pen line(Gdiplus::Color(120, 70, 78, 92), 1.0f);
    g.DrawLine(&line, panel.X + padX, panel.Y + headerH + 1, panel.GetRight() - padX, panel.Y + headerH + 1);

    for (int i = 0; i < maxRows; ++i) {
        const PlayerEsp& p = *rows[i].p;
        const float y = panel.Y + headerH + 5.0f + rowH * i;
        const uint32_t rgb = playerColor(p, cfg);
        const bool imp = roleIsImpostor(p.role) && !p.dead;
        const bool friendFlag = isFriendName(cfg, p.name);
        const bool hostFlag = cfg.hostIndicator && snap.hostId >= 0 && p.pid == snap.hostId;
        const CustomLabel* cl = findLabel(cfg, p.name);

        if (p.local && cfg.localHighlight) {
            fillRound(g, Gdiplus::RectF(panel.X + padX - 4, y + 1, panel.Width - padX * 2 + 8, rowH - 2), 6.0f,
                      Gdiplus::Color(46, 53, 208, 127));
            fillRound(g, Gdiplus::RectF(panel.X + padX - 4, y + 3, 3, rowH - 6), 1.5f,
                      Gdiplus::Color(235, 53, 208, 127));
        }

        // Colour chip.
        fillRound(g, Gdiplus::RectF(panel.X + padX, y + 5, 11, 11), 3.0f, col(rgb, 255));

        // Name.
        std::wstring name;
        if (friendFlag) name += L"\x2605 ";
        name += p.name.empty() ? L"???" : p.name;
        if (p.local) name += L" (you)";
        const Gdiplus::Color ncol = p.dead ? Gdiplus::Color(190, 176, 184, 196)
                                           : (friendFlag ? Gdiplus::Color(255, 170, 240, 255)
                                           : (imp ? Gdiplus::Color(255, 255, 150, 140) : Gdiplus::Color(240, 238, 242, 248)));
        drawText(g, g_s.fSmall, name, Gdiplus::RectF(panel.X + padX + 17, y, 134, rowH), ncol,
                 Gdiplus::StringAlignmentNear);

        // Right side: role/status/label + distance.
        std::wstring right;
        Gdiplus::Color rcol(210, 190, 198, 210);
        if (cl) {
            right = cl->label;
            rcol = Gdiplus::Color(235, 205, 170, 255);
        } else if (cfg.playerStatus) {
            if (p.dead) { right = L"DEAD"; rcol = Gdiplus::Color(200, 160, 168, 180); }
            else if (p.inVent) { right = L"VENT"; rcol = Gdiplus::Color(230, 118, 208, 255); }
            else if (imp) {
                right = p.role == 1 ? L"IMPOSTOR" : roleName(p.role);
                rcol = Gdiplus::Color(255, 255, 96, 84);
            } else if (p.role != 0) {
                right = roleName(p.role);
                rcol = Gdiplus::Color(240, 109, 216, 255);
            }
        }
        if (hostFlag) {
            right = right.empty() ? L"HOST" : (L"HOST " + right);
            rcol = Gdiplus::Color(255, 246, 200, 96);
        }
        wchar_t dist[32]{};
        swprintf(dist, 32, L"%.0fm", rows[i].dist);
        if (!right.empty()) {
            drawText(g, g_s.fTiny, right, Gdiplus::RectF(panel.GetRight() - padX - 132, y + 1, 94, rowH), rcol,
                     Gdiplus::StringAlignmentFar);
        }
        drawText(g, g_s.fTiny, dist, Gdiplus::RectF(panel.GetRight() - padX - 34, y + 1, 34, rowH),
                 Gdiplus::Color(200, 160, 170, 186), Gdiplus::StringAlignmentFar);
    }
}

void drawDashboard(Gdiplus::Graphics& g, const Snapshot& snap, const Config& cfg) {
    int total = 0, dead = 0, impostors = 0;
    const PlayerEsp* local = nullptr;
    for (const auto& p : snap.players) {
        ++total;
        if (p.local) local = &p;
        if (p.dead) ++dead;
        else if (roleIsImpostor(p.role)) ++impostors;
        (void)cfg;
    }
    const int alive = total - dead;
    int taskPct = -1;
    if (snap.hasTasks && snap.totalTasks > 0) {
        taskPct = std::clamp(static_cast<int>(100.0f * snap.completedTasks / snap.totalTasks + 0.5f), 0, 100);
    }

    const Gdiplus::RectF panel(12.0f, 46.0f, 224.0f, 160.0f);
    drawPanel(g, panel, Gdiplus::Color(172, 12, 14, 18));

    drawText(g, g_s.fTiny, L"LIVE MATCH DASHBOARD", Gdiplus::RectF(panel.X + 12, panel.Y + 4, 140, 22),
             Gdiplus::Color(220, 160, 170, 186), Gdiplus::StringAlignmentNear);
    if (snap.inMeeting) {
        drawText(g, g_s.fTiny, L"MEETING", Gdiplus::RectF(panel.GetRight() - 74, panel.Y + 4, 62, 22),
                 Gdiplus::Color(255, 255, 196, 84), Gdiplus::StringAlignmentFar);
    } else {
        drawText(g, g_s.fTiny, L"ACTIVE", Gdiplus::RectF(panel.GetRight() - 74, panel.Y + 4, 62, 22),
                 Gdiplus::Color(255, 109, 224, 164), Gdiplus::StringAlignmentFar);
    }
    Gdiplus::Pen line(Gdiplus::Color(120, 70, 78, 92), 1.0f);
    g.DrawLine(&line, panel.X + 12, panel.Y + 27, panel.GetRight() - 12, panel.Y + 27);

    const float lx = panel.X + 12, rx = panel.GetRight() - 12;
    const float y0 = panel.Y + 31;
    auto row = [&](float y, const wchar_t* label, const std::wstring& val, const Gdiplus::Color& vc) {
        drawText(g, g_s.fSmall, label, Gdiplus::RectF(lx, y, 100, 20), Gdiplus::Color(205, 176, 184, 198),
                 Gdiplus::StringAlignmentNear);
        drawText(g, g_s.fSemi, val, Gdiplus::RectF(rx - 120, y, 120, 20), vc, Gdiplus::StringAlignmentFar);
    };

    wchar_t buf[64]{};
    swprintf(buf, 64, L"%d alive / %d", alive, total);
    row(y0 + 2, L"Players", buf, Gdiplus::Color(255, 234, 238, 244));
    swprintf(buf, 64, L"%d", impostors);
    row(y0 + 23, L"Impostors", buf, impostors > 0 ? Gdiplus::Color(255, 255, 96, 84) : Gdiplus::Color(180, 160, 170, 182));
    if (local) {
        std::wstring who = roleName(local->role);
        if (local->dead) who += L" (dead)";
        const Gdiplus::Color wc = local->dead ? Gdiplus::Color(205, 176, 184, 196)
                                              : (roleIsImpostor(local->role) ? Gdiplus::Color(255, 255, 96, 84)
                                                                             : Gdiplus::Color(255, 109, 224, 164));
        row(y0 + 44, L"You", who, wc);
    } else {
        row(y0 + 44, L"You", L"-", Gdiplus::Color(180, 160, 170, 182));
    }
    if (taskPct >= 0) {
        swprintf(buf, 64, L"%d%%  (%d/%d)", taskPct, snap.completedTasks, snap.totalTasks);
        row(y0 + 65, L"Tasks", buf, Gdiplus::Color(255, 118, 208, 255));
    } else {
        row(y0 + 65, L"Tasks", L"-", Gdiplus::Color(180, 160, 170, 182));
    }

    const float bx = lx, bw = rx - lx, by = y0 + 91;
    fillRound(g, Gdiplus::RectF(bx, by, bw, 5.0f), 2.5f, Gdiplus::Color(140, 56, 66, 82));
    if (taskPct > 0) {
        fillRound(g, Gdiplus::RectF(bx, by, bw * (taskPct / 100.0f), 5.0f), 2.5f, Gdiplus::Color(255, 118, 208, 255));
    }
    drawText(g, g_s.fTiny, std::wstring(L"STALE ") + kModVersion, Gdiplus::RectF(lx, panel.GetBottom() - 26, 120, 18),
             Gdiplus::Color(150, 150, 160, 178), Gdiplus::StringAlignmentNear);
    const wchar_t* stateTxt = snap.inMeeting ? L"MEETING" : (snap.gameState == 2 ? L"ROUND" : L"LOBBY");
    drawText(g, g_s.fTiny, stateTxt, Gdiplus::RectF(rx - 90, panel.GetBottom() - 26, 90, 18),
             Gdiplus::Color(190, 190, 200, 216), Gdiplus::StringAlignmentFar);
}

void drawPerfMonitor(Gdiplus::Graphics& g, int W, int H, const RuntimeStats& stats) {
    const Gdiplus::RectF panel(static_cast<float>(W) - 12.0f - 190.0f, static_cast<float>(H) - 12.0f - 92.0f, 190.0f, 92.0f);
    drawPanel(g, panel, Gdiplus::Color(172, 12, 14, 18));
    drawText(g, g_s.fTiny, L"PERFORMANCE", Gdiplus::RectF(panel.X + 11, panel.Y + 4, 140, 20),
             Gdiplus::Color(220, 160, 170, 186), Gdiplus::StringAlignmentNear);
    Gdiplus::Pen line(Gdiplus::Color(120, 70, 78, 92), 1.0f);
    g.DrawLine(&line, panel.X + 11, panel.Y + 24, panel.GetRight() - 11, panel.Y + 24);

    const float lx = panel.X + 11, rx = panel.GetRight() - 11;
    auto row = [&](int i, const wchar_t* label, const std::wstring& val, const Gdiplus::Color& vc) {
        const float y = panel.Y + 27.0f + 15.5f * static_cast<float>(i);
        drawText(g, g_s.fTiny, label, Gdiplus::RectF(lx, y, 90, 15), Gdiplus::Color(195, 176, 184, 198),
                 Gdiplus::StringAlignmentNear, Gdiplus::StringAlignmentCenter, false);
        drawText(g, g_s.fTiny, val, Gdiplus::RectF(rx - 90, y, 90, 15), vc,
                 Gdiplus::StringAlignmentFar, Gdiplus::StringAlignmentCenter, false);
    };
    wchar_t buf[48]{};
    swprintf(buf, 48, L"%.0f", stats.fps);
    row(0, L"FPS", buf, Gdiplus::Color(255, 109, 224, 164));
    swprintf(buf, 48, L"%.2f ms", stats.frameMs);
    row(1, L"Frame", buf, Gdiplus::Color(240, 234, 238, 244));
    swprintf(buf, 48, L"%.2f ms", stats.overlayMs);
    row(2, L"Overlay", buf, Gdiplus::Color(240, 118, 208, 255));
    swprintf(buf, 48, L"%u MB", stats.memMb);
    row(3, L"Memory", buf, Gdiplus::Color(230, 234, 238, 244));
}

void drawDebugInfo(Gdiplus::Graphics& g, int W, int H, const Snapshot& snap, const RuntimeStats& stats) {
    (void)W;
    const Gdiplus::RectF panel(12.0f, static_cast<float>(H) - 12.0f - 118.0f, 300.0f, 118.0f);
    drawPanel(g, panel, Gdiplus::Color(176, 12, 14, 18));
    drawText(g, g_s.fTiny, L"DEBUG INFORMATION", Gdiplus::RectF(panel.X + 11, panel.Y + 4, 160, 20),
             Gdiplus::Color(220, 160, 170, 186), Gdiplus::StringAlignmentNear);
    Gdiplus::Pen line(Gdiplus::Color(120, 70, 78, 92), 1.0f);
    g.DrawLine(&line, panel.X + 11, panel.Y + 24, panel.GetRight() - 11, panel.Y + 24);

    wchar_t buf[160]{};
    const float lx = panel.X + 11;
    float y = panel.Y + 27;
    auto ln = [&](const wchar_t* text, const Gdiplus::Color& c) {
        drawText(g, g_s.fTiny, text, Gdiplus::RectF(lx, y, panel.Width - 22, 16), c,
                 Gdiplus::StringAlignmentNear, Gdiplus::StringAlignmentCenter, false);
        y += 16.0f;
    };
    swprintf(buf, 160, L"stale %ls   pid %lu   up %02lu:%02lu", kModVersion, stats.pid,
             stats.uptimeSec / 60, stats.uptimeSec % 60);
    ln(buf, Gdiplus::Color(235, 234, 238, 244));
    swprintf(buf, 160, L"state %u   hostId %d   clientId %d   %ls", static_cast<unsigned>(snap.gameState),
             snap.hostId, snap.clientId, snap.isHost ? L"HOST" : L"CLIENT");
    ln(buf, Gdiplus::Color(215, 176, 184, 198));
    swprintf(buf, 160, L"localPc 0x%llX   players %zu   resolvable %ls",
             static_cast<unsigned long long>(snap.localPc), snap.players.size(),
             snap.ready ? L"yes" : L"no");
    ln(buf, Gdiplus::Color(215, 176, 184, 198));
    swprintf(buf, 160, L"cam %.2f, %.2f   inGame %ls   meeting %ls", snap.cam.x, snap.cam.y,
             snap.inGame ? L"yes" : L"no", snap.inMeeting ? L"yes" : L"no");
    ln(buf, Gdiplus::Color(215, 176, 184, 198));
    swprintf(buf, 160, L"fps %.0f   frame %.2f ms   overlay %.2f ms", stats.fps, stats.frameMs, stats.overlayMs);
    ln(buf, Gdiplus::Color(215, 118, 208, 255));
    swprintf(buf, 160, L"status: %ls", snap.status.c_str());
    ln(buf, Gdiplus::Color(205, 240, 200, 120));
}

// FPS + Ping counters chip, top-right. Reads RuntimeStats::fps and
// Snapshot::pingMs (from UdpConnection._pingMs; -1 when offline).
void drawCounters(Gdiplus::Graphics& g, int W, const Config& cfg, const Snapshot& snap, const RuntimeStats& stats) {
    if (!cfg.fpsCounter && !cfg.pingCounter) return;
    std::wstring text;
    Gdiplus::Color fg(235, 234, 238, 244);
    if (cfg.fpsCounter) {
        wchar_t buf[48]{};
        swprintf(buf, 48, L"FPS %.0f", stats.fps);
        text = buf;
    }
    if (cfg.pingCounter) {
        wchar_t buf[48]{};
        if (snap.pingMs >= 0) swprintf(buf, 48, L"PING %d ms", snap.pingMs);
        else swprintf(buf, 48, L"PING --");
        if (!text.empty()) text += L"   ";
        text += buf;
    }
    const Gdiplus::SizeF sz = measure(g, g_s.fTiny, text);
    Gdiplus::RectF r(static_cast<float>(W) - sz.Width - 26.0f, 12.0f, sz.Width + 14.0f, 22.0f);
    fillRound(g, r, 7.0f, Gdiplus::Color(150, 12, 14, 18));
    strokeRound(g, r, 7.0f, Gdiplus::Color(140, 70, 78, 92), 1.0f);
    drawText(g, g_s.fTiny, text, r, fg);
}

// Screen effects: edge vignette plus faint scanline banding. Drawn last so it
// reads as a screen-level treatment over the whole overlay.
void drawScreenEffects(Gdiplus::Graphics& g, int W, int H) {
    const float fw = static_cast<float>(W), fh = static_cast<float>(H);
    Gdiplus::GraphicsPath path;
    path.AddEllipse(-fw * 0.18f, -fh * 0.18f, fw * 1.36f, fh * 1.36f);
    Gdiplus::PathGradientBrush br(&path);
    br.SetCenterColor(Gdiplus::Color(0, 0, 0, 0));
    Gdiplus::Color edge(140, 4, 6, 12);
    INT cnt = 1;
    br.SetSurroundColors(&edge, &cnt);
    Gdiplus::SolidBrush clear(Gdiplus::Color(0, 0, 0, 0));
    g.FillRectangle(&clear, 0.0f, 0.0f, fw, fh);
    g.FillPath(&br, &path);

    Gdiplus::Pen band(Gdiplus::Color(16, 160, 200, 255), 1.0f);
    for (float y = 0.0f; y < fh; y += 4.0f) {
        g.DrawLine(&band, 0.0f, y, fw, y);
    }
}

void drawWatermark(Gdiplus::Graphics& g) {
    wchar_t buf[48]{};
    swprintf(buf, 48, L"%ls %ls", kModName, kModVersion);
    const Gdiplus::SizeF sz = measure(g, g_s.fTiny, buf);
    Gdiplus::RectF r(12, 12, sz.Width + 14, 22);
    fillRound(g, r, 7.0f, Gdiplus::Color(150, 12, 14, 18));
    strokeRound(g, r, 7.0f, Gdiplus::Color(140, 70, 78, 92), 1.0f);
    drawText(g, g_s.fTiny, buf, r, Gdiplus::Color(220, 190, 198, 212));
}

void drawNotifications(Gdiplus::Graphics& g, int W, int H, const std::vector<OverlayEvent>& events) {
    const uint64_t now = GetTickCount64();
    float bottom = static_cast<float>(H) - 18.0f;
    int shown = 0;
    for (int i = static_cast<int>(events.size()) - 1; i >= 0 && shown < 5; --i) {
        const OverlayEvent& ev = events[static_cast<size_t>(i)];
        if (ev.until <= now) continue;
        const float remain = static_cast<float>(ev.until - now);
        const float fade = std::clamp(remain / 450.0f, 0.0f, 1.0f);
        const BYTE aBg = static_cast<BYTE>(205 * fade);
        const BYTE aFg = static_cast<BYTE>(255 * fade);
        const Gdiplus::SizeF sz = measure(g, g_s.fSmall, ev.text);
        const float w = sz.Width + 36.0f, h = 27.0f;
        const Gdiplus::RectF r((static_cast<float>(W) - w) * 0.5f, bottom - h, w, h);
        fillRound(g, r, 10.0f, Gdiplus::Color(aBg, 14, 16, 22));
        strokeRound(g, r, 10.0f, Gdiplus::Color(static_cast<BYTE>(230 * fade), (ev.rgb >> 16) & 0xFF,
                                                (ev.rgb >> 8) & 0xFF, ev.rgb & 0xFF), 1.2f);
        Gdiplus::SolidBrush dot(col(ev.rgb, aFg));
        g.FillEllipse(&dot, r.X + 11.0f, r.Y + h * 0.5f - 4.0f, 8.0f, 8.0f);
        drawText(g, g_s.fSmall, ev.text, Gdiplus::RectF(r.X + 25.0f, r.Y, w - 32.0f, h),
                 Gdiplus::Color(aFg, 242, 244, 250), Gdiplus::StringAlignmentNear);
        bottom = r.Y - 6.0f;
        ++shown;
    }
}

void present(HWND hwnd) {
    if (!g_s.argb || !g_s.dibBits || g_s.w <= 0 || g_s.h <= 0) return;
    const size_t n = static_cast<size_t>(g_s.w) * static_cast<size_t>(g_s.h);
    const uint32_t* src = g_s.argb;
    uint32_t* dst = static_cast<uint32_t*>(g_s.dibBits);
    for (size_t i = 0; i < n; ++i) {
        const uint32_t c = src[i];
        const uint32_t a = c >> 24;
        if (a == 0) { dst[i] = 0; continue; }
        const uint32_t r = (c >> 16) & 0xFF, gg = (c >> 8) & 0xFF, b = c & 0xFF;
        dst[i] = (a << 24) | ((((r * a + 127) / 255)) << 16) | ((((gg * a + 127) / 255)) << 8) | ((b * a + 127) / 255);
    }

    HDC screen = GetDC(nullptr);
    SIZE size{g_s.w, g_s.h};
    POINT srcPt{0, 0};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    UpdateLayeredWindow(hwnd, screen, nullptr, &size, g_s.memDc, &srcPt, 0, &blend, ULW_ALPHA);
    ReleaseDC(nullptr, screen);
}

LRESULT CALLBACK overlayProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_ERASEBKGND: return 1;
        case WM_NCHITTEST: return HTTRANSPARENT;
        default: return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

} // namespace

HWND createOverlayWindow(HINSTANCE inst) {
    if (!g_gdipUp) {
        Gdiplus::GdiplusStartupInput input;
        if (Gdiplus::GdiplusStartup(&g_gdipToken, &input, nullptr) != Gdiplus::Ok) return nullptr;
        g_gdipUp = true;
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = overlayProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = kOverlayClass;
    RegisterClassExW(&wc);

    HWND hwnd = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        kOverlayClass, L"", WS_POPUP,
        0, 0, 640, 360, nullptr, nullptr, inst, nullptr);
    if (!hwnd) return nullptr;
    return hwnd;
}

void destroyOverlayWindow(HWND hwnd) {
    freeSurface();
    freeFonts();
    if (hwnd) DestroyWindow(hwnd);
    if (g_gdipUp) {
        Gdiplus::GdiplusShutdown(g_gdipToken);
        g_gdipUp = false;
    }
}

void moveOverlay(HWND hwnd, int x, int y, int w, int h) {
    if (!hwnd || w <= 0 || h <= 0) return;
    RECT cur{};
    GetWindowRect(hwnd, &cur);
    if (cur.left != x || cur.top != y || (cur.right - cur.left) != w || (cur.bottom - cur.top) != h) {
        SetWindowPos(hwnd, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE);
    }
}

void renderOverlay(HWND hwnd, const Snapshot& snap, const Config& cfg, const RuntimeStats& stats,
                   const std::vector<OverlayEvent>& events, bool espOn) {
    if (!hwnd) return;
    RECT rc{};
    if (!GetClientRect(hwnd, &rc)) return;
    const int W = rc.right - rc.left;
    const int H = rc.bottom - rc.top;
    if (!ensureSurface(W, H)) return;

    Gdiplus::Graphics& g = *g_s.gfx;
    g.Clear(Gdiplus::Color(0, 0, 0, 0));

    if (espOn && snap.ready && snap.inGame && !snap.inMeeting) {
        // Wall Visibility (private testing): ignore the distance clip so every
        // player keeps drawing through geometry at full strength.
        const float maxD = cfg.wallVisibility ? 1e9f : cfg.maxDistance;
        struct Draw { const PlayerEsp* p; ScreenPt sp; float dist; };
        std::vector<Draw> onscreen, offscreen;
        onscreen.reserve(snap.players.size());
        offscreen.reserve(snap.players.size());

        // Projection always uses the live Camera.main.orthographicSize; the
        // config ORTHO value is only the fallback when that read is unavailable.
        const float ortho = snap.orthoValid
                                ? snap.ortho
                                : std::clamp(cfg.orthoSize, off::kMinOrthoSize, off::kMaxOrthoSize);
        for (const auto& p : snap.players) {
            if (p.local && !cfg.showLocal) continue;
            if (p.dead && !cfg.dead && !p.local) continue;
            const float dx = p.pos.x - snap.cam.x, dy = p.pos.y - snap.cam.y;
            const float dist = std::sqrt(dx * dx + dy * dy);
            if (!p.local && dist > maxD) continue;
            const ScreenPt sp = worldToScreen(p.pos, snap.cam, ortho, W, H);
            const bool off = sp.x < -8 || sp.x > W + 8 || sp.y < -8 || sp.y > H + 8;
            if (off) offscreen.push_back({&p, sp, dist});
            else onscreen.push_back({&p, sp, dist});
        }

        // Pass 1: tracers under everything.
        if (cfg.tracers) {
            for (const auto& d : onscreen) {
                if (d.p->local) continue;
                const uint32_t rgb = cfg.tracerCustomColor ? cfg.tracerColor : playerColor(*d.p, cfg);
                drawTracer(g, W, H, d.sp, rgb, cfg);
            }
        }
        // Pass 2: boxes + labels.
        for (const auto& d : onscreen) {
            renderPlayer(g, H, cfg, snap, *d.p, d.sp, d.dist, ortho);
        }
        // Pass 3: off-screen arrows.
        if (cfg.arrows) {
            for (const auto& d : offscreen) {
                const uint32_t rgb = playerColor(*d.p, cfg);
                const wchar_t* rn = roleName(d.p->role);
                wchar_t label[96]{};
                if (!d.p->dead && roleIsImpostor(d.p->role)) swprintf(label, 96, L"%ls  %.0fm", rn, d.dist);
                else swprintf(label, 96, L"%.0fm", d.dist);
                drawArrow(g, W, H, d.sp, rgb, label);
            }
        }
        // Pass 4: HUD and roster.
        if (cfg.hud) {
            const float hs = std::clamp(cfg.hudScale, 0.6f, 1.6f);
            if (std::fabs(hs - 1.0f) > 0.002f) {
                g.TranslateTransform(static_cast<float>(W) * 0.5f, 10.0f);
                g.ScaleTransform(hs, hs);
                g.TranslateTransform(-static_cast<float>(W) * 0.5f, -10.0f);
                drawHud(g, W, cfg, snap);
                g.ResetTransform();
            } else {
                drawHud(g, W, cfg, snap);
            }
        }
        if (cfg.playerList) drawPlayerList(g, W, cfg, snap);
    }

    if (cfg.dashboard && espOn && snap.ready && snap.inGame) drawDashboard(g, snap, cfg);
    if (cfg.perfMonitor) drawPerfMonitor(g, W, H, stats);
    if (cfg.debugInfo) drawDebugInfo(g, W, H, snap, stats);
    if (cfg.showVersion) drawWatermark(g);
    if (cfg.fpsCounter || cfg.pingCounter) drawCounters(g, W, cfg, snap, stats);
    if (cfg.screenEffects) drawScreenEffects(g, W, H);
    if (cfg.notifications && !events.empty()) drawNotifications(g, W, H, events);

    present(hwnd);
}

} // namespace au
