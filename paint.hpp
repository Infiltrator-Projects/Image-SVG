// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "path.hpp"
namespace {
static u32 opacity(u32 color,double factor) {
    return (color & 0xffffffu) | (u32((color>>24)*clamp(factor)+.5)<<24);
}
static bool color_value(Text text,u32 &out) {
    if (text.pop('#')) {
        if (text.n!=3 && text.n!=4 && text.n!=6 && text.n!=8) return false;
        u32 value=0;
        for (size_t i=0;i<text.n;++i) {
            const int ch=text[i]|32;
            if (!digit(text[i]) && (ch<'a'||ch>'f')) return false;
            const int code=digit(text[i]) ? text[i]-'0' : ch-'a'+10;
            value=text.n<=4 ? (value<<8)+code*17 : (value<<4)+code;
        }
        out=text.n==3 || text.n==6 ? 0xff000000u|value : (value>>8)|(value<<24);
        return true;
    }
    if (text.starts("rgb(") || text.starts("rgba(")) {
        text.drop(text[3]=='(' ? 4 : 5);
        u32 values[4]={0,0,0,255};
        for (int i=0;i<4;++i) {
            text.ws();
            if (i==3 && text[0]==')') break;
            if (i==3) text.pop('/');
            double v;
            if (!number(text,v)) return false;
            if (text.pop('%')) v*=2.55;
            else if (i==3) v*=255;
            values[i]=u32(clamp(v,0,255)+.5);
        }
        out=argb(values[3],values[0],values[1],values[2]);
        return text.trimmed()==")";
    }
    static constexpr struct { const char *key; u32 rgb; } palette[]={
        {"black",0},{"white",0xffffff},{"red",0xff0000},{"green",0x008000},{"blue",0x0000ff},
        {"lime",0x00ff00},{"yellow",0xffff00},{"cyan",0x00ffff},{"aqua",0x00ffff},
        {"magenta",0xff00ff},{"fuchsia",0xff00ff},{"purple",0x800080},{"gray",0x808080},
        {"grey",0x808080},{"silver",0xc0c0c0},{"teal",0x008080},{"olive",0x808000},
        {"navy",0x000080},{"maroon",0x800000},{"orange",0xffa500},{"gold",0xffd700},
        {"pink",0xffc0cb},{"brown",0xa52a2a},{"violet",0xee82ee},{"indigo",0x4b0082},
        {"coral",0xff7f50},{"tomato",0xff6347},{"salmon",0xfa8072},{"steelblue",0x4682b4},
        {"skyblue",0x87ceeb},{"lightblue",0xadd8e6},{"darkblue",0x00008b},{"goldenrod",0xdaa520},
        {"lightgrey",0xd3d3d3},{"lightgray",0xd3d3d3},{"darkgrey",0xa9a9a9},{"darkgray",0xa9a9a9},
        {"darkgreen",0x006400},{"darkred",0x8b0000},{"crimson",0xdc143c},{"rebeccapurple",0x663399}
    };
    if (text=="transparent") { out=0; return true; }
    if (text.n>24) return false;
    char lower[25];
    for (size_t j=0;j<text.n;++j) lower[j]=char(text[j]|32);
    for (auto &named:palette) if (Text{lower,text.n}==named.key) {
        out=0xff000000u | named.rgb;
        return true;
    }
    return false;
}
struct Paint {
    u32 color=0xff000000u;
    Text id{};
    bool enabled=true;
    void parse(Text value,u32 current) {
        // Invalid paint declarations leave the inherited paint in effect.
        if (value.starts("param(")) {
            value.until(')'); value.pop(')'); value.ws();
        }
        if (value=="none") { enabled=false; id={}; }
        else if (value=="currentColor") { color=current; enabled=true; id={}; }
        else if (value.starts("url(#")) {
            value.drop(5);
            const Text ref=value.until(')');
            if (value.pop(')') && ref.n) { id=ref; enabled=true; }
        } else if (color_value(value,color)) { enabled=true; id={}; }
    }
};
struct Style {
    Paint fill{},stroke{0,{},false};
    double width=1, alpha=1, fill_alpha=1, stroke_alpha=1;
    u32 current=0xff000000u;
    bool even=false,hidden=false,round_join=false;
    int cap=0;
    void property(Text name,Text value) {
        if (name=="fill") fill.parse(value,current);
        else if (name=="stroke") stroke.parse(value,current);
        else if (name=="stroke-width") width=length_of(value,1);
        else if (name=="opacity") alpha*=clamp(length_of(value,1,1));
        else if (name=="fill-opacity") fill_alpha=clamp(length_of(value,1,1));
        else if (name=="stroke-opacity") stroke_alpha=clamp(length_of(value,1,1));
        else if (name=="fill-rule") even=value=="evenodd";
        else if (name=="stroke-linecap") cap=value=="round"?1:value=="square"?2:0;
        else if (name=="stroke-linejoin") round_join=value=="round";
        else if (name=="color") color_value(value,current);
        else if ((name=="display" && value=="none") || (name=="visibility" && value=="hidden")) hidden=true;
    }
    void properties(Text css) {
        while (css.n) {
            Text key=css.until(':').trimmed();
            if (!css.pop(':')) break;
            Text value=css.until(';').trimmed(); css.pop(';');
            property(key,value);
        }
    }
    static bool selected(Text rule,const Tag &tag) {
        if (rule=="*") return true;
        if (rule.pop('#')) return rule.n && rule==tag.get("id");
        if (!rule.pop('.')) return rule==local_name(tag.name);
        Text classes=tag.get("class");
        while (classes.n) {
            classes.ws();
            const auto token=classes.name();
            if (!token.n) break;
            if (token==rule) return true;
        }
        return false;
    }
    bool apply(const Tag &tag,Document &doc) {
        if (tag.get("color").n) color_value(tag.get("color"),current);
        for (int i=0;i<tag.count;++i) property(tag.attrs[i].key,tag.attrs[i].value);
        for (int i=0;i<doc.style_count;++i) {
            Text css=doc.styles[i];
            if (css.n>doc.budget) return false;
            doc.budget-=css.n;
            while (css.n) {
                css.ws();
                if (css.starts("/*")) { if (!css.through("*/",2)) break; continue; }
                Text list=css.until('{');
                if (!css.pop('{')) break;
                const auto declarations=css.until('}'); css.pop('}');
                while (list.n) {
                    auto selector=list.until(',').trimmed(); list.pop(',');
                    const size_t cost=tag.get("class").n+tag.count+1;
                    if (cost>doc.budget) return false;
                    doc.budget-=cost;
                    if (selected(selector,tag)) { properties(declarations); break; }
                }
            }
        }
        properties(tag.get("style"));
        return true;
    }
};
static u32 mix(u32 a,u32 b,double t) {
    u32 result=0;
    for (int k=0;k<=24;k+=8) {
        const int l=(a>>k)&255,r=(b>>k)&255;
        result|=u32(l+(r-l)*t+.5)<<k;
    }
    return result;
}
static Text reference(const Tag &tag) {
    auto link=tag.get("href"); if (!link.n) link=tag.get("xlink:href");
    return link.pop('#') ? link : Text{};
}
struct Brush {
    struct Stop { double at; u32 color; };
    Stop stops[64];
    int count=0;
    bool radial=false;
    u32 solid=0;
    Matrix inverse;
    Point a{},delta{};
    double divisor=1;
    bool load(const Paint &paint,double alpha,Document &doc,const Path &path,const View &view) {
        if (!paint.id.n) { solid=opacity(paint.color,alpha); return true; }
        const int index=doc.find(paint.id);
        Tag t;
        if (index<0 || !doc.read(index,t)) return false;
        const Text type=local_name(t.name);
        radial=type=="radialGradient";
        if (!radial && !(type=="linearGradient")) return false;
        const bool units=t.get("gradientUnits")=="userSpaceOnUse";
        Matrix m=path.map;
        if (!units) m=m*Matrix{path.max_x-path.min_x,0,0,path.max_y-path.min_y,path.min_x,path.min_y};
        if (!m.transform(t.get("gradientTransform")) || !m.inverse(inverse)) return false;
        const double w=units?view.w:1,h=units?view.h:1;
        if (radial) {
            a={length_of(t.get("cx"),w,w/2),length_of(t.get("cy"),h,h/2)};
            divisor=length_of(t.get("r"),w,w/2);
        } else {
            a={length_of(t.get("x1"),w),length_of(t.get("y1"),h)};
            delta=Point{length_of(t.get("x2"),w,w),length_of(t.get("y2"),h)}-a;
            divisor=delta.x*delta.x+delta.y*delta.y;
        }
        int source=index;
        for (int depth=0;depth<8 && !count;++depth) {
            for (int j=source+1;j<doc.nodes[source].end;j=doc.nodes[j].end) {
                Tag node;
                if (!doc.read(j,node)) return false;
                if (!(local_name(node.name)=="stop")) continue;
                if (count>=64) return false;
                u32 color=0xff000000u;
                color_value(node.get("stop-color"),color);
                double level=length_of(node.get("stop-opacity"),1,1);
                Text css=node.get("style");
                while (css.n) {
                    const auto key=css.until(':').trimmed(); if (!css.pop(':')) break;
                    const auto value=css.until(';').trimmed(); css.pop(';');
                    if (key=="stop-color") color_value(value,color);
                    if (key=="stop-opacity") level=length_of(value,1,1);
                }
                const double at=clamp(length_of(node.get("offset"),1),count?stops[count-1].at:0);
                stops[count++]={at,opacity(color,alpha*level)};
            }
            if (!count) {
                Tag parent;
                if (!doc.read(source,parent)) return false;
                source=doc.find(reference(parent));
                if (source<0) break;
            }
        }
        return count!=0;
    }
    u32 at(int x,int y) const {
        if (!count) return solid;
        Point p=inverse.map({x+.5,y+.5})-a;
        double t=divisor>1e-20 ? (radial?p.norm():p.x*delta.x+p.y*delta.y)/divisor : 1;
        if (t<=stops[0].at) return stops[0].color;
        for (int i=1;i<count;++i) if (t<stops[i].at) {
            const auto &prev=stops[i-1];
            return mix(prev.color,stops[i].color,(t-prev.at)/(stops[i].at-prev.at));
        }
        return stops[count-1].color;
    }
};
} // namespace
