// 2D drawing inside HUD_Redraw: GL quads in screen pixels (engine's HUD ortho projection)
// and antialiased text from a GDI-rendered font atlas.
#pragma once

struct Color { unsigned char r, g, b, a; };

enum FontId { FONT_NAME, FONT_HP, FONT_TEAM, FONT_SCORE, FONT_TIMER, FONT_RADAR, FONT_ICON, FONT_COUNT };
enum ImageId { IMAGE_FLAG_1, IMAGE_FLAG_2, IMAGE_SPONSOR, IMAGE_RADAR, IMAGE_COUNT };
struct wrect_t;

namespace draw {
// Wrap every frame's drawing: saves and restores the GL state the engine caches.
void Begin();
void End();

void Rect(float x, float y, float w, float h, Color c);
void Frame(float x, float y, float w, float h, float t, Color c);  // outline of thickness t
void Circle(float cx, float cy, float r, Color c);                 // filled
void Diamond(float cx, float cy, float r, Color c);                // filled square turned 45 degrees, r = half diagonal
void Ring(float cx, float cy, float r, float t, Color c);           // outline of thickness t
void Line(float x0, float y0, float x1, float y1, float t, Color c);

// Fonts are rebuilt when the pixel size changes (or after Invalidate, e.g. on VidInit).
void SetFontSize(FontId f, int px, bool bold);
void Invalidate();
int TextWidth(FontId f, const char *utf8);
int FontHeight(FontId f);
// Draws utf8 text with its top-left at (x, y); maxW > 0 clips at a glyph boundary.
void Text(FontId f, float x, float y, const char *utf8, Color c, int maxW = 0);

// Engine HUD sprite (additive), top-left at (x, y), scaled through the modelview matrix.
void Sprite(int hspr, const wrect_t &rc, float x, float y, float scale, Color c);

// PNG/JPG/BMP via WIC. Request from any engine callback; the texture is (re)built on the next frame.
// keyBackground: pixels of the top-left corner colour become transparent (overview images use flat green).
void RequestImage(ImageId id, const char *path, bool keyBackground = false);
// Draws the image fitted into the box (aspect kept, centred). False if no image is loaded.
bool Image(ImageId id, float x, float y, float w, float h);
float ImageAspect(ImageId id);  // width / height, 0 if no image is loaded
// Draws the part u0..u1, v0..v1 (0..1) of the image stretched over the box.
bool ImageRegion(ImageId id, float x, float y, float w, float h, float u0, float v0, float u1, float v1, unsigned char alpha);
// Bounding box (0..1) of the pixels that differ from the top-left corner colour; false if no image.
bool ImageContentBox(ImageId id, float box[4]);
}
