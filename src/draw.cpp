#include "draw.h"
#include "hud.h"
#include <windows.h>
#include <wincodec.h>
#include <GL/gl.h>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <cstdlib>
#include <algorithm>
#include <vector>

#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE 0x812F
#endif

namespace {
// GoldSrc names its textures with its own counter, not glGenTextures; stay far above it.
const GLuint kTexBase = 50000;

const int kFirst = 0x20, kLast = 0x17F;  // Basic Latin, Latin-1, Latin Extended-A (č ć š ž đ)
const int kGlyphs = kLast - kFirst + 1;

struct Glyph { float u0, v0, u1, v1; int adv, cellW; };
struct Font {
    int px = 0;
    bool bold = false, dirty = true;
    int height = 0, pad = 0, cellH = 0;
    Glyph g[kGlyphs];
};
Font gFonts[FONT_COUNT];
GLint gPrevTex;

struct ImageSlot {
    char path[MAX_PATH] = "";
    bool dirty = false, ok = false, key = false;
    UINT w = 0, h = 0;
    float content[4] = { 0, 0, 1, 1 };  // u0, v0, u1, v1 of the non-background pixels
};

// Pixels close to the top-left corner colour become fully transparent.
void KeyBackground(std::vector<unsigned char> &rgba) {
    const unsigned char bg[3] = { rgba[0], rgba[1], rgba[2] };
    for (size_t i = 0; i + 3 < rgba.size(); i += 4)
        if (abs(rgba[i] - bg[0]) + abs(rgba[i + 1] - bg[1]) + abs(rgba[i + 2] - bg[2]) <= 24)
            rgba[i] = rgba[i + 1] = rgba[i + 2] = rgba[i + 3] = 0;  // black, so filtering leaves no green fringe
}

// Bounding box of pixels whose colour differs from the top-left corner (overview images have flat margins).
void ContentBox(const std::vector<unsigned char> &rgba, UINT w, UINT h, float box[4]) {
    const unsigned char *bg = rgba.data();
    UINT x0 = w, y0 = h, x1 = 0, y1 = 0;
    for (UINT y = 0; y < h; y++)
        for (UINT x = 0; x < w; x++) {
            const unsigned char *p = &rgba[((size_t)y * w + x) * 4];
            if (abs(p[0] - bg[0]) + abs(p[1] - bg[1]) + abs(p[2] - bg[2]) <= 24) continue;
            x0 = std::min(x0, x); y0 = std::min(y0, y); x1 = std::max(x1, x); y1 = std::max(y1, y);
        }
    if (x0 > x1 || y0 > y1) { box[0] = box[1] = 0; box[2] = box[3] = 1; return; }
    box[0] = (float)x0 / w; box[1] = (float)y0 / h; box[2] = (float)(x1 + 1) / w; box[3] = (float)(y1 + 1) / h;
}
ImageSlot gImages[IMAGE_COUNT];
const GLuint kImageTexBase = kTexBase + 16;

// Decodes any WIC-supported file (PNG, JPG, BMP...) to non-premultiplied RGBA.
bool DecodeImage(const char *path, std::vector<unsigned char> &rgba, UINT &w, UINT &h) {
    wchar_t wpath[MAX_PATH];
    if (!MultiByteToWideChar(CP_ACP, 0, path, -1, wpath, MAX_PATH)) return false;
    HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IWICImagingFactory *factory = nullptr;
    IWICBitmapDecoder *decoder = nullptr;
    IWICBitmapFrameDecode *frame = nullptr;
    IWICFormatConverter *conv = nullptr;
    bool ok = SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) &&
              SUCCEEDED(factory->CreateDecoderFromFilename(wpath, nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder)) &&
              SUCCEEDED(decoder->GetFrame(0, &frame)) &&
              SUCCEEDED(factory->CreateFormatConverter(&conv)) &&
              SUCCEEDED(conv->Initialize(frame, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) &&
              SUCCEEDED(conv->GetSize(&w, &h)) && w > 0 && h > 0 && w <= 4096 && h <= 4096;
    if (ok) {
        rgba.resize((size_t)w * h * 4);
        ok = SUCCEEDED(conv->CopyPixels(nullptr, w * 4, (UINT)rgba.size(), rgba.data()));
    }
    if (conv) conv->Release();
    if (frame) frame->Release();
    if (decoder) decoder->Release();
    if (factory) factory->Release();
    if (SUCCEEDED(init)) CoUninitialize();
    return ok;
}

void ApplyState() {
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_ALPHA_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glTexEnvf(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
}

void TexturedQuad(float x, float y, float w, float h, float u0, float v0, float u1, float v1) {
    glTexCoord2f(u0, v0); glVertex2f(x, y);
    glTexCoord2f(u1, v0); glVertex2f(x + w, y);
    glTexCoord2f(u1, v1); glVertex2f(x + w, y + h);
    glTexCoord2f(u0, v1); glVertex2f(x, y + h);
}

// Next code point from UTF-8; bytes that are not valid UTF-8 are taken as Latin-1 (old cp1252 names).
int NextCodepoint(const unsigned char *&s) {
    int c = *s++;
    if (c >= 0xC0 && c < 0xE0 && (s[0] & 0xC0) == 0x80) return ((c & 0x1F) << 6) | (*s++ & 0x3F);
    if (c >= 0xE0 && c < 0xF0 && (s[0] & 0xC0) == 0x80 && (s[1] & 0xC0) == 0x80) {
        c = ((c & 0x0F) << 12) | ((s[0] & 0x3F) << 6) | (s[1] & 0x3F);
        s += 2;
    }
    return c;
}
int GlyphIndex(int cp) { return (cp >= kFirst && cp <= kLast) ? cp - kFirst : '?' - kFirst; }

void Build(FontId id) {
    Font &f = gFonts[id];
    HDC dc = CreateCompatibleDC(nullptr);
    HFONT hf = CreateFontW(-f.px, 0, 0, 0, f.bold ? FW_BOLD : FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS,
                           CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Verdana");
    HGDIOBJ oldFont = SelectObject(dc, hf);
    TEXTMETRICW tm;
    GetTextMetricsW(dc, &tm);
    f.height = tm.tmHeight;
    f.pad = std::max(1, f.px / 6);  // room for antialiasing and overhang
    f.cellH = f.height + 2 * f.pad;

    const int W = 1024;
    int x = 0, y = 0, cx[kGlyphs], cy[kGlyphs];
    for (int i = 0; i < kGlyphs; i++) {
        wchar_t wc = (wchar_t)(kFirst + i);
        SIZE s;
        GetTextExtentPoint32W(dc, &wc, 1, &s);
        f.g[i].adv = s.cx;
        f.g[i].cellW = s.cx + 2 * f.pad;
        if (x + f.g[i].cellW > W) { x = 0; y += f.cellH; }
        cx[i] = x; cy[i] = y;
        x += f.g[i].cellW;
    }
    int H = 64;
    while (H < y + f.cellH) H *= 2;

    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = W;
    bi.bmiHeader.biHeight = -H;  // top-down
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void *bits = nullptr;
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ oldBmp = SelectObject(dc, bmp);
    memset(bits, 0, (size_t)W * H * 4);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    for (int i = 0; i < kGlyphs; i++) {
        wchar_t wc = (wchar_t)(kFirst + i);
        TextOutW(dc, cx[i] + f.pad, cy[i] + f.pad, &wc, 1);
        f.g[i].u0 = (float)cx[i] / W;
        f.g[i].v0 = (float)cy[i] / H;
        f.g[i].u1 = (float)(cx[i] + f.g[i].cellW) / W;
        f.g[i].v1 = (float)(cy[i] + f.cellH) / H;
    }
    GdiFlush();
    // white glyphs on black: coverage becomes alpha, colour stays white so glColor tints it
    uint32_t *p = (uint32_t *)bits;
    for (int i = 0; i < W * H; i++) {
        uint32_t v = p[i];
        uint32_t a = std::max({ v & 0xFF, (v >> 8) & 0xFF, (v >> 16) & 0xFF });
        p[i] = 0x00FFFFFF | (a << 24);
    }
    glBindTexture(GL_TEXTURE_2D, kTexBase + id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, W, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, bits);

    SelectObject(dc, oldBmp);
    SelectObject(dc, oldFont);
    DeleteObject(bmp);
    DeleteObject(hf);
    DeleteDC(dc);
    f.dirty = false;
}

Font &Ready(FontId id) {
    if (gFonts[id].dirty) Build(id);
    return gFonts[id];
}
}  // namespace

namespace draw {
void Begin() {
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &gPrevTex);
    glPushAttrib(GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_CURRENT_BIT | GL_TEXTURE_BIT);
    ApplyState();
}

void End() {
    glPopAttrib();
    glBindTexture(GL_TEXTURE_2D, gPrevTex);  // the engine caches its current binding
}

void Rect(float x, float y, float w, float h, Color c) {
    if (w <= 0 || h <= 0) return;
    glDisable(GL_TEXTURE_2D);
    glColor4ub(c.r, c.g, c.b, c.a);
    glBegin(GL_QUADS);
    glVertex2f(x, y);
    glVertex2f(x + w, y);
    glVertex2f(x + w, y + h);
    glVertex2f(x, y + h);
    glEnd();
}

void Frame(float x, float y, float w, float h, float t, Color c) {
    Rect(x, y, w, t, c);
    Rect(x, y + h - t, w, t, c);
    Rect(x, y + t, t, h - 2 * t, c);
    Rect(x + w - t, y + t, t, h - 2 * t, c);
}

void SetFontSize(FontId f, int px, bool bold) {
    if (gFonts[f].px != px || gFonts[f].bold != bold) {
        gFonts[f].px = px;
        gFonts[f].bold = bold;
        gFonts[f].dirty = true;
    }
}

void Invalidate() {
    for (Font &f : gFonts) f.dirty = true;
    for (ImageSlot &i : gImages) i.dirty = i.path[0] != 0;
}

void Sprite(int hspr, const wrect_t &rc, float x, float y, float scale, Color c) {
    // the engine skips glBindTexture when its cache says the sprite is already bound: make that true
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, gPrevTex);
    glPushMatrix();
    glTranslatef(x, y, 0);
    glScalef(scale, scale, 1);
    gEngfuncs->pfnSPR_Set(hspr, c.r, c.g, c.b);
    gEngfuncs->pfnSPR_DrawAdditive(0, 0, 0, &rc);
    glPopMatrix();
    // the engine bound the sprite through its own cache: that binding is what End() must leave behind
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &gPrevTex);
    ApplyState();
}

void RequestImage(ImageId id, const char *path, bool keyBackground) {
    strncpy_s(gImages[id].path, path, _TRUNCATE);
    gImages[id].key = keyBackground;
    gImages[id].dirty = true;
}

// Decodes and uploads a requested image on first use; false if none is loaded.
static bool EnsureImage(ImageId id) {
    ImageSlot &img = gImages[id];
    if (img.dirty) {
        img.dirty = false;
        std::vector<unsigned char> rgba;
        img.ok = img.path[0] && DecodeImage(img.path, rgba, img.w, img.h);
        if (img.ok) {
            ContentBox(rgba, img.w, img.h, img.content);
            if (img.key) KeyBackground(rgba);
            glBindTexture(GL_TEXTURE_2D, kImageTexBase + id);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, img.w, img.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
        } else if (img.path[0]) {
            gEngfuncs->Con_Printf("csphud: cannot load image %s\n", img.path);
        }
    }
    return img.ok;
}

float ImageAspect(ImageId id) {
    return EnsureImage(id) ? (float)gImages[id].w / gImages[id].h : 0;
}

bool ImageContentBox(ImageId id, float box[4]) {
    if (!EnsureImage(id)) return false;
    memcpy(box, gImages[id].content, sizeof gImages[id].content);
    return true;
}

bool ImageRegion(ImageId id, float x, float y, float w, float h, float u0, float v0, float u1, float v1, unsigned char alpha) {
    if (!EnsureImage(id)) return false;
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, kImageTexBase + id);
    glColor4ub(255, 255, 255, alpha);
    glBegin(GL_QUADS);
    TexturedQuad(x, y, w, h, u0, v0, u1, v1);
    glEnd();
    return true;
}

void Circle(float cx, float cy, float r, Color c) {
    const int n = 20;
    glDisable(GL_TEXTURE_2D);
    glColor4ub(c.r, c.g, c.b, c.a);
    glBegin(GL_TRIANGLE_FAN);
    glVertex2f(cx, cy);
    for (int i = 0; i <= n; i++) {
        const float a = i * 6.2831853f / n;
        glVertex2f(cx + r * cosf(a), cy + r * sinf(a));
    }
    glEnd();
}

void Diamond(float cx, float cy, float r, Color c) {
    glDisable(GL_TEXTURE_2D);
    glColor4ub(c.r, c.g, c.b, c.a);
    glBegin(GL_QUADS);
    glVertex2f(cx, cy - r);
    glVertex2f(cx + r, cy);
    glVertex2f(cx, cy + r);
    glVertex2f(cx - r, cy);
    glEnd();
}

void Ring(float cx, float cy, float r, float t, Color c) {
    const int n = 24;
    glDisable(GL_TEXTURE_2D);
    glColor4ub(c.r, c.g, c.b, c.a);
    glBegin(GL_TRIANGLE_STRIP);
    for (int i = 0; i <= n; i++) {
        const float a = i * 6.2831853f / n, ca = cosf(a), sa = sinf(a);
        glVertex2f(cx + r * ca, cy + r * sa);
        glVertex2f(cx + (r - t) * ca, cy + (r - t) * sa);
    }
    glEnd();
}

void Line(float x0, float y0, float x1, float y1, float t, Color c) {
    const float dx = x1 - x0, dy = y1 - y0, len = sqrtf(dx * dx + dy * dy);
    if (len < 0.001f) return;
    const float nx = -dy / len * t / 2, ny = dx / len * t / 2;
    glDisable(GL_TEXTURE_2D);
    glColor4ub(c.r, c.g, c.b, c.a);
    glBegin(GL_QUADS);
    glVertex2f(x0 + nx, y0 + ny);
    glVertex2f(x1 + nx, y1 + ny);
    glVertex2f(x1 - nx, y1 - ny);
    glVertex2f(x0 - nx, y0 - ny);
    glEnd();
}

bool Image(ImageId id, float x, float y, float w, float h) {
    if (!EnsureImage(id)) return false;
    const ImageSlot &img = gImages[id];
    float k =std::min(w / img.w, h / img.h), dw = img.w * k, dh = img.h * k;
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, kImageTexBase + id);
    glColor4ub(255, 255, 255, 255);
    glBegin(GL_QUADS);
    TexturedQuad(x + (w - dw) / 2, y + (h - dh) / 2, dw, dh, 0, 0, 1, 1);
    glEnd();
    return true;
}

int FontHeight(FontId f) { return Ready(f).height; }

int TextWidth(FontId id, const char *utf8) {
    Font &f = Ready(id);
    int w = 0;
    for (const unsigned char *s = (const unsigned char *)utf8; *s;) w += f.g[GlyphIndex(NextCodepoint(s))].adv;
    return w;
}

void Text(FontId id, float x, float y, const char *utf8, Color c, int maxW) {
    Font &f = Ready(id);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, kTexBase + id);
    glColor4ub(c.r, c.g, c.b, c.a);
    glBegin(GL_QUADS);
    float pen = x;
    for (const unsigned char *s = (const unsigned char *)utf8; *s;) {
        const Glyph &g = f.g[GlyphIndex(NextCodepoint(s))];
        if (maxW > 0 && pen + g.adv > x + maxW) break;
        TexturedQuad(pen - f.pad, y - f.pad, (float)g.cellW, (float)f.cellH, g.u0, g.v0, g.u1, g.v1);
        pen += g.adv;
    }
    glEnd();
}
}  // namespace draw
