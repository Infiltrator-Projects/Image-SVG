// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "raster.hpp"
#include "embedded.hpp"
namespace {
struct Scene {
    Document &doc;
    View viewport;
    Raster &raster;
    Vertex *points;
    unsigned calls=0,drawn=0;
    bool unsupported=false;

    int element(int at,Matrix m,Style style,unsigned depth) {
        if (depth>64 || ++calls>65536 || raster.budget<0) return LIMIT;
        Tag tag;
        if (!doc.read(at,tag)) return LIMIT;
        const auto name=local_name(tag.name);
        if (!style.apply(tag,doc)) return LIMIT;
        if (style.hidden || !style.alpha) return OK;
        if (!m.transform(tag.get("transform"))) return BAD;
        if (name=="svg" || name=="g" || name=="a" || name=="symbol" || name=="switch") {
            for (int j=at+1;j<doc.nodes[at].end;j=doc.nodes[j].end) {
                const int status=element(j,m,style,depth+1);
                if (status) return status;
            }
            return OK;
        }
        if (name=="use") {
            const int id=doc.find(reference(tag));
            if (id<0) { unsupported=true; return OK; }
            Matrix shift=Matrix::translate(length_of(tag.get("x"),viewport.w),length_of(tag.get("y"),viewport.h));
            return element(id,m*shift,style,depth+1);
        }
        if (name=="image") {
            int rc=embedded::paint(tag,m,viewport,style.alpha,raster);
            if (rc==UNAVAILABLE) { unsupported=true; return OK; }
            if (!rc) ++drawn;
            return rc;
        }
        if (name=="text" || name=="foreignObject" || name=="script") {
            unsupported=true; return OK;
        }
        Path path{points,m};
        if (!path.shape(tag,viewport)) return path.count==vertex_cap ? LIMIT : BAD;
        if (!path.count) return OK;
        raster.budget-=path.count;
        for (int i=0; i<2; ++i) {
            const auto &paint=i ? style.stroke : style.fill;
            const double factor=style.alpha*(i ? style.stroke_alpha : style.fill_alpha);
            if (!paint.enabled || factor<=0 || (i && style.width<=0)) continue;
            Brush brush;
            if (!brush.load(paint,factor,doc,path,viewport)) { unsupported=true; continue; }
            raster.begin();
            if (!(i ? raster.stroke(path,style) : raster.fill(path))) return LIMIT;
            if (!raster.paint(brush,!i && style.even)) return LIMIT;
            ++drawn;
        }
        return OK;
    }
};
static int decode(const u8 *data,size_t len,Picture &im) {
    Document doc;
    int result=doc.parse(input(data,len));
    if (result) return result;
    Tag svg;
    View view;
    if (!doc.read(0,svg) || !view.read(svg)) return BAD;
    im.w=bigger(1u,u32(view.width+.5)); im.h=bigger(1u,u32(view.height+.5));
    im.depth=8; im.alpha=1;
    im.vector=data; im.length=len;
    return OK;
}
static int draw_svg(const Picture &im, InfiltratrSurface &surface) {
    if (surface.width>16384 || surface.height>16384 || surface.width*surface.height>max_pixels) return LIMIT;
    Document doc;
    int status=doc.parse(input(im.vector,im.length));
    if (status) return status;
    Tag svg;
    View view;
    if (!doc.read(0,svg) || !view.read(svg)) return BAD;
    const Matrix map=view.fit(surface.width,surface.height,svg.get("preserveAspectRatio"));
    if (!map.valid()) return LIMIT;
    Raster raster(surface);
    Temp buffer(vertex_cap*sizeof(Vertex));
    if (!raster.valid() || !buffer.p) return NOMEM;
    for (size_t i=0;i<surface.width*surface.height;++i) surface.pixels[i]=0;
    Scene scene{doc,view,raster,static_cast<Vertex *>(buffer.p)};
    status=scene.element(0,map,{},0);
    if (status) return status;
    return !scene.drawn && scene.unsupported ? UNAVAILABLE : OK;
}
} // namespace
