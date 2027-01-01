// SPDX-License-Identifier: GPL-3.0-or-later
#include "storage.hpp"
#include "decode.hpp"

namespace {
constexpr char test_record[] = "image-svg\n";
struct Reader { bool busy; Picture image; };
Reader readers[8]{};

int identify(const InfiltratrFileSourceV1 *source, bool &demo) {
    if (!source || !source->read_at) return INVALID;
    const size_t n = smaller<u64>(source->size_bytes, probe_bytes);
    if (!n) return MISS;
    u8 head[probe_bytes];
    const int status = source->read_at(source->context, 0, head, n);
    if (status != OK) return status;
    demo = source->size_bytes == sizeof test_record + 1;
    for (size_t i = 0; demo && i < sizeof test_record - 1; ++i) demo = head[i] == test_record[i];
    return demo || matches(head, n) ? OK : MISS;
}
int32_t probe(const InfiltratrFileSourceV1 *source) {
    bool demo = false;
    return identify(source, demo);
}
void close_reader(void *handle) {
    if (!handle) return;
    auto &r = *static_cast<Reader *>(handle);
    auto &im = r.image;
    release(im.pixels, size_t(im.w) * im.h * 4);
    release(const_cast<u8 *>(im.vector), im.length);
    im = {};
    __atomic_clear(&r.busy, __ATOMIC_RELEASE);
}
int32_t open_reader(const InfiltratrFileSourceV1 *source, void **out, InfiltratrImageInfoV1 *info) {
    if (!out) return INVALID;
    *out = nullptr;
    if (!info) return INVALID;
    bool demo = false;
    int status = identify(source, demo);
    if (status != OK) return status;
    const size_t length = source->size_bytes;
    if (length > format_limit) return LIMIT;
    Reader *r = nullptr;
    for (auto &slot : readers)
        if (!__atomic_test_and_set(&slot.busy, __ATOMIC_ACQUIRE)) { r = &slot; break; }
    if (!r) return LIMIT;
    auto &im = r->image;
    Temp input(length);
    if (!input.p) { close_reader(r); return NOMEM; }
    auto *data = static_cast<u8 *>(input.p);
    for (size_t pos = 0; pos < length;) {
        const size_t count = smaller<size_t>(length - pos, 65536);
        status = source->read_at(source->context, pos, data + pos, count);
        if (status != OK) break;
        pos += count;
        if (source->progress && source->progress(source->context, pos, length)) {
            status = INFILTRATR_FILE_CANCELLED; break;
        }
    }
    if (status == OK && demo) {
        status = im.allocate(2, 1);
        if (status == OK) {
            im.depth = 8;
            for (int i = 0; i < 2; ++i) im.pixels[i] = 0xff000000u | (data[length - 2 + i] * 0x010101u);
        }
    } else if (status == OK) {
        status = decode(data, length, im);
        if (im.vector) input.p = nullptr; // SVG retains its source for each requested resolution.
    }
    if (status != OK) { close_reader(r); return status; }
    *info = {{im.w, im.h}, 1, im.depth, im.alpha};
    *out = r;
    return OK;
}
static bool valid(const InfiltratrSurface *s) {
    return s && s->pixels && s->width && s->height && s->width <= s->pixel_count / s->height
        && s->width <= max_pixels / s->height;
}
struct Axis { size_t lo, hi; u32 t; };
static Axis position(size_t x, size_t dst, size_t src) {
    const size_t mid = (2*x + 1) * src * 128 / dst;
    if (mid <= 128) return {0, 0, 0};
    const size_t a = (mid - 128) >> 8;
    return {a, smaller(a+1, src-1), u32((mid - 128) & 255)};
}
static u32 filtered(const Picture &im, Axis x, Axis y) {
    const auto *a = im.pixels + y.lo*im.w, *b = im.pixels + y.hi*im.w;
    const u32 colors[] = {a[x.lo], a[x.hi], b[x.lo], b[x.hi]};
    const u32 weights[] = {(256-x.t)*(256-y.t), x.t*(256-y.t), (256-x.t)*y.t, x.t*y.t};
    u32 alpha = 0, r = 0, g = 0, blue = 0;
    for (int i=0; i<4; ++i) {
        const u32 v = colors[i], weight = (v >> 24) * weights[i];
        alpha += weight;
        r += ((v >> 16) & 255) * weight;
        g += ((v >> 8) & 255) * weight;
        blue += (v & 255) * weight;
    }
    if (!alpha) return 0;
    return argb((alpha+32768)/65536, (r+alpha/2)/alpha, (g+alpha/2)/alpha, (blue+alpha/2)/alpha);
}
int32_t render(void *handle, InfiltratrSurface *surface) {
    if (!handle || !valid(surface)) return INVALID;
    const auto &im = static_cast<Reader *>(handle)->image;
    if (im.vector) return draw_svg(im, *surface);
    const size_t w = surface->width, h = surface->height;
    if (w == im.w && h == im.h) {
        for (size_t i=0; i<w*h; ++i) surface->pixels[i] = im.pixels[i];
        return OK;
    }
    for (size_t y=0; y<h; ++y) {
        const auto row = position(y,h,im.h);
        for (size_t x=0; x<w; ++x) surface->pixels[y*w+x] = filtered(im,position(x,w,im.w),row);
    }
    return OK;
}
#include "encode.hpp"
constexpr InfiltratrImageProviderV1 make_table() {
    InfiltratrImageProviderV1 api{};
    api.struct_size = sizeof api;
    api.abi_version = INFILTRATR_IMAGE_PROVIDER_ABI;
    api.id = "image-svg";
    api.name = "SVG";
    api.extensions = "svg";
    api.probe = probe;
    api.open = open_reader;
    api.render = render;
    api.thumbnail = render;
    api.close = close_reader;
    api.write = encode;
    return api;
}
constexpr auto table = make_table();
} // namespace

extern "C" __attribute__((visibility("default")))
const InfiltratrImageProviderV1 *infiltratr_image_provider_v1(void) { return &table; }
