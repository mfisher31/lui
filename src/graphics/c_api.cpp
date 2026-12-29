// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#include <lui/graphics/graphics.h>

#include <string_view>

#include <lui/graphics/graphics.hpp>
#include <lui/graphics/image.hpp>
#include <lui/graphics/path.hpp>

using namespace lui::graphics;

namespace {

Graphics& graphics_of (LuiGraphics* g) { return *reinterpret_cast<Graphics*> (g); }
Path& path_of (LuiPath* path) { return *reinterpret_cast<Path*> (path); }
const Image& image_of (const LuiImage* image) { return *reinterpret_cast<const Image*> (image); }
const Path& path_of (const LuiPath* path) { return *reinterpret_cast<const Path*> (path); }

Rectangle<float> rect_of (double x, double y, double width, double height) {
    return { float (x), float (y), float (width), float (height) };
}

} // namespace

extern "C" {

void lui_graphics_set_color (LuiGraphics* g, uint32_t argb) {
    if (g != nullptr)
        graphics_of (g).set_color (Color (argb));
}
void lui_graphics_set_font_size (LuiGraphics* g, double height) {
    if (g != nullptr)
        graphics_of (g).set_font (height);
}
void lui_graphics_set_line_width (LuiGraphics* g, double width) {
    if (g != nullptr)
        graphics_of (g).context().set_line_width (width);
}

void lui_graphics_save (LuiGraphics* g) {
    if (g != nullptr)
        graphics_of (g).save();
}
void lui_graphics_restore (LuiGraphics* g) {
    if (g != nullptr)
        graphics_of (g).restore();
}
void lui_graphics_translate (LuiGraphics* g, double dx, double dy) {
    if (g != nullptr)
        graphics_of (g).context().translate (dx, dy);
}
void lui_graphics_rotate (LuiGraphics* g, double radians) {
    if (g != nullptr)
        graphics_of (g).context().transform (Transform::rotation (radians));
}

void lui_graphics_clip (LuiGraphics* g, double x, double y, double width, double height) {
    if (g != nullptr)
        graphics_of (g).clip (rect_of (x, y, width, height).as<int>());
}

void lui_graphics_fill_rect (LuiGraphics* g, double x, double y, double width, double height) {
    if (g != nullptr)
        graphics_of (g).fill_rect (rect_of (x, y, width, height));
}

void lui_graphics_draw_rect (LuiGraphics* g, double x, double y, double width, double height) {
    if (g != nullptr)
        graphics_of (g).draw_rect (rect_of (x, y, width, height));
}

void lui_graphics_fill_rounded_rect (LuiGraphics* g, double x, double y, double width, double height, double corner) {
    if (g != nullptr)
        graphics_of (g).fill_rounded_rect (rect_of (x, y, width, height), float (corner));
}

void lui_graphics_draw_rounded_rect (LuiGraphics* g, double x, double y, double width, double height, double corner) {
    if (g != nullptr)
        graphics_of (g).draw_rounded_rect (rect_of (x, y, width, height), float (corner));
}

void lui_graphics_draw_text (LuiGraphics* g, const char* text, double x, double y, double width, double height, uint32_t justify) {
    if (g != nullptr)
        graphics_of (g).draw_text (text != nullptr ? text : "", rect_of (x, y, width, height), Justify (static_cast<uint8_t> (justify)));
}

double lui_graphics_text_width (LuiGraphics* g, const char* text) {
    return g != nullptr && text != nullptr && *text != '\0' ? graphics_of (g).context().text_metrics (text).x_stride : 0.0;
}

double lui_graphics_text_height (LuiGraphics* g) { return g != nullptr ? graphics_of (g).context().font_metrics().height : 0.0; }

void lui_graphics_fill_path (LuiGraphics* g, const LuiPath* path) {
    if (g != nullptr)
        graphics_of (g).fill_path (path_of (path));
}
void lui_graphics_stroke_path (LuiGraphics* g, const LuiPath* path) {
    if (g != nullptr)
        graphics_of (g).stroke_path (path_of (path));
}

void lui_graphics_draw_image (LuiGraphics* g, const LuiImage* image, double x, double y, double width, double height, int32_t fitment) {
    if (g != nullptr)
        graphics_of (g).draw_image (image_of (image), { x, y, width, height }, Fitment (fitment));
}

LuiImage* lui_image_load (const char* path) {
    Image image = path != nullptr ? Image::load (std::string_view (path)) : Image();
    return image.valid() ? reinterpret_cast<LuiImage*> (new Image (image)) : nullptr;
}

void lui_image_free (LuiImage* image) { delete reinterpret_cast<Image*> (image); }
int32_t lui_image_width (const LuiImage* image) { return image_of (image).width(); }
int32_t lui_image_height (const LuiImage* image) { return image_of (image).height(); }

LuiPath* lui_path_new (void) { return reinterpret_cast<LuiPath*> (new Path()); }
void lui_path_free (LuiPath* path) { delete reinterpret_cast<Path*> (path); }
void lui_path_clear (LuiPath* path) { path_of (path).clear(); }
int32_t lui_path_size (const LuiPath* path) { return static_cast<int32_t> (path_of (path).data().size()); }
void lui_path_move_to (LuiPath* path, double x, double y) { path_of (path).move_to (float (x), float (y)); }
void lui_path_line_to (LuiPath* path, double x, double y) { path_of (path).line_to (float (x), float (y)); }
void lui_path_quad_to (LuiPath* path, double x1, double y1, double x2, double y2) { path_of (path).quad_to (float (x1), float (y1), float (x2), float (y2)); }
void lui_path_close (LuiPath* path) { path_of (path).close_path(); }
void lui_path_add_ellipse (LuiPath* path, double x, double y, double width, double height) { path_of (path).add_ellipse (float (x), float (y), float (width), float (height)); }

} // extern "C"
