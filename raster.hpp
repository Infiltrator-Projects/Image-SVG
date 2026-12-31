// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "paint.hpp"
namespace {
static u32 over(u32 background, u32 foreground, unsigned coverage) {
    const unsigned alpha=((foreground>>24)*coverage+8)/16;
    if (!alpha) return background;
    if (alpha==255) return foreground;
    const unsigned old=((background>>24)*(255-alpha)+127)/255;
    const unsigned weight=alpha+old;
    auto channel=[&](int k) {
        return (((foreground>>k)&255)*alpha + ((background>>k)&255)*old + weight/2)/weight;
    };
    return argb(weight,channel(16),channel(8),channel(0));
}

// Active edge scan conversion at 4x4 subpixel centres. Coverage needs one
// row of storage regardless of the output height.
struct Raster {
    static constexpr int cap=vertex_cap*2;
    struct Edge { double x,step; int end,direction,next; };
    struct Hit { double x; int direction; };
    int w,h;
    u32 *pixels;
    Temp edges{sizeof(Edge)*cap}, crossings{sizeof(Hit)*cap};
    Temp buckets,coverage;
    Edge *e=static_cast<Edge *>(edges.p);
    Hit *hits=static_cast<Hit *>(crossings.p);
    int *head;
    u8 *row;
    int used=0,first=0,last=0;
    i64 budget=256000000;
    explicit Raster(InfiltratrSurface &s) : w(int(s.width)),h(int(s.height)),pixels(s.pixels),
        buckets(sizeof(int)*4*h), coverage(w), head(static_cast<int *>(buckets.p)),row(static_cast<u8 *>(coverage.p)) {}
    bool valid() const { return e && hits && head && row; }
    void begin() {
        first=4*h; last=used=0;
        for (int i=0;i<4*h;++i) head[i]=-1;
        budget -= 4*h;
    }
    static int location(double t,int bound) {
        return int(clamp(t*4+.5,0,4*bound));
    }
    bool edge(Point a, Point b) {
        if (used>=cap || --budget<0) return false;
        int sign=1;
        if (a.y>b.y) { const Point tmp=a; a=b; b=tmp; sign=-1; }
        int lo=location(a.y,h),hi=location(b.y,h);
        if (lo>=hi) return true;
        const double slope=(b.x-a.x)/(b.y-a.y);
        e[used]={a.x+((lo+.5)*.25-a.y)*slope,slope*.25,hi,sign,head[lo]};
        head[lo]=used++;
        first=smaller(first,lo); last=bigger(last,hi);
        return true;
    }
    bool fill(const Path &path) {
        Point start{},prev{};
        for (int i=0;i<path.count;++i) {
            const Vertex &v=path.vertices[i];
            if (v.move) {
                if (i && !edge(prev,start)) return false;
                start=v.p;
            } else if (!edge(prev,v.p)) return false;
            prev=v.p;
        }
        return edge(prev,start);
    }
    bool disk(Point centre,double radius) {
        const int n=smaller(96,8+int(5*root(radius)));
        Point first_point=centre+Point{radius,0},prev=first_point;
        for (int i=1;i<n;++i) {
            const double t=2*pi*i/n;
            const Point next=centre+Point{radius*cosine(t),radius*sine(t)};
            if (!edge(prev,next)) return false;
            prev=next;
        }
        return edge(prev,first_point);
    }
    bool stroke(const Path &path,const Style &style) {
        const auto &m=path.map;
        double r=style.width*.5*root(absolute(m.a*m.d-m.b*m.c));
        if (!(r>0)) return true;
        if (r>1e7) return false;
        const auto *points=path.vertices;
        for (int i=1;i<path.count;++i) {
            if (points[i].move) continue;
            Point a=points[i-1].p,b=points[i].p;
            const double len=(b-a).norm();
            if (len<1e-10) continue;
            const bool start=points[i-1].move,finish=i+1==path.count || points[i+1].move;
            const Point tangent=(b-a)*(r/len),n{-tangent.y,tangent.x};
            if (style.cap==2) {
                if (start) a=a-tangent;
                if (finish) b=b+tangent;
            }
            if (!edge(a-n,b-n) || !edge(b-n,b+n) || !edge(b+n,a+n) || !edge(a+n,a-n)) return false;
            if (start && style.cap==1 && !disk(a,r)) return false;
            if (finish && style.cap==1 && !disk(b,r)) return false;
            if (!finish) {
                if (style.round_join) { if (!disk(b,r)) return false; }
                else {
                    const auto next=points[i+1].p-b;
                    const double span=next.norm();
                    if (span<1e-10) continue;
                    const Point nn=Point{-next.y,next.x}*(r/span);
                    const double turn=n.x*nn.y-n.y*nn.x;
                    const Point left=turn>0 ? b-n : b+nn;
                    const Point right=turn>0 ? b-nn : b+n;
                    if (!edge(left,right) || !edge(right,b) || !edge(b,left)) return false;
                }
            }
        }
        return true;
    }
    bool paint(const Brush &brush,bool even) {
        if (!used) return budget>=0;
        int active=-1,left=w,right=0;
        for (int y=first&~3;y<((last+3)&~3);++y) {
            if (!(y&3)) {
                left=w; right=0;
                for (int x=0;x<w;++x) row[x]=0;
                budget-=w;
            }
            for (int i=head[y];i!=-1;) {
                const int next=e[i].next;
                e[i].next=active; active=i; i=next;
            }
            int count=0;
            for (int *link=&active;*link!=-1;) {
                auto &v=e[*link];
                if (v.end<=y) { *link=v.next; continue; }
                int j=count++;
                while (j && hits[j-1].x>v.x) {
                    if (--budget<0) return false;
                    hits[j]=hits[j-1]; --j;
                }
                hits[j]={v.x,v.direction}; v.x+=v.step;
                link=&v.next;
            }
            budget-=count;
            if (budget<0) return false;
            int winding=0,prev=0;
            for (int i=0;i<count;++i) {
                const int end=location(hits[i].x,w);
                if ((even ? (winding&1) : winding) && prev<end) {
                    left=smaller(left,prev/4); right=bigger(right,(end+3)/4);
                    while (prev<end) {
                        const int step=smaller(end-prev,4-(prev&3));
                        row[prev/4]+=u8(step);
                        prev+=step;
                    }
                }
                winding+=hits[i].direction;
                prev=end;
            }
            if ((y&3)==3) {
                u32 *line=pixels+size_t(y/4)*w;
                for (int x=left;x<right;++x)
                    if (row[x]) line[x]=over(line[x],brush.at(x,y/4),row[x]);
            }
        }
        return true;
    }
};
} // namespace
