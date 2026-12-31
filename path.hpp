// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "numbers.hpp"
namespace {
constexpr int vertex_cap = 131072;
struct Vertex { Point p; bool move; };
struct Path {
    Vertex *vertices;
    Matrix map;
    int count=0;
    double min_x=1e30,min_y=1e30,max_x=-1e30,max_y=-1e30;
    bool add(Point p,bool move=false) {
        if (count==vertex_cap || !(absolute(p.x)<=1e12 && absolute(p.y)<=1e12)) return false;
        min_x=smaller(min_x,p.x); max_x=bigger(max_x,p.x);
        min_y=smaller(min_y,p.y); max_y=bigger(max_y,p.y);
        const Point t=map.map(p);
        if (!(absolute(t.x)<=1e9 && absolute(t.y)<=1e9)) return false;
        vertices[count++]={t,move};
        return true;
    }
    bool cubic(Point a,Point b,Point c,Point d,int depth=0) {
        const Point v=map.map(b)-map.map(a)*.666666666666667-map.map(d)*.333333333333333;
        const Point u=map.map(c)-map.map(d)*.666666666666667-map.map(a)*.333333333333333;
        if (depth>=14 || (v.norm()<=.2 && u.norm()<=.2)) return add(d);
        const Point ab=(a+b)*.5,bc=(b+c)*.5,cd=(c+d)*.5;
        const Point left=(ab+bc)*.5,right=(bc+cd)*.5,mid=(left+right)*.5;
        return cubic(a,ab,left,mid,depth+1) && cubic(mid,right,cd,d,depth+1);
    }
    bool arc(Point a,double rx,double ry,double rotation,bool large,bool sweep,Point b) {
        rx=absolute(rx); ry=absolute(ry);
        if (rx<1e-10 || ry<1e-10 || (a-b).norm()<1e-10) return add(b);
        const double rad=rotation*pi/180, cs=cosine(rad), sn=sine(rad);
        const Point delta=(a-b)*.5;
        const double dx=cs*delta.x+sn*delta.y, dy=cs*delta.y-sn*delta.x;
        const double ratio=root(dx*dx/(rx*rx)+dy*dy/(ry*ry));
        if (ratio>1) { rx*=ratio; ry*=ratio; }
        const double x=dx/rx,y=dy/ry, q=x*x+y*y;
        if (q<1e-25) return add(b);
        const double k=(large==sweep ? -1 : 1)*root((1-q)/q);
        const double cx=y*k,cy=-x*k;
        const Point centre=(a+b)*.5+Point{cs*rx*cx-sn*ry*cy,sn*rx*cx+cs*ry*cy};
        const double start=angle(y-cy,x-cx);
        double range=angle(-y-cy,-x-cx)-start;
        if (range<0 && sweep) range+=2*pi;
        if (range>0 && !sweep) range-=2*pi;
        const double radius=bigger(rx,ry)*bigger(absolute(map.a)+absolute(map.b),absolute(map.c)+absolute(map.d));
        const int steps=1+int(smaller(4095.,absolute(range)*root(radius+1)));
        for (int i=1;i<steps;++i) {
            const double theta=start+range*i/steps;
            const double ux=rx*cosine(theta),uy=ry*sine(theta);
            if (!add(centre+Point{cs*ux-sn*uy,sn*ux+cs*uy})) return false;
        }
        return add(b);
    }
    bool commands(Text s) {
        Point pen{},first{},control{};
        char cmd=0,previous=0;
        while (true) {
            s.sep();
            if (!s.n) return true;
            if (letter(s[0])) { cmd=s[0]; s.drop(); }
            const bool relative=cmd>='a' && cmd<='z';
            const char op=relative ? char(cmd-'a'+'A') : cmd;
            if (!count && op!='M') return false;
            const Point base=relative ? pen : Point{};
            auto pair=[&](Point &p) {
                if (!number(s,p.x) || !number(s,p.y)) return false;
                p=p+base;
                return true;
            };
            Point next=pen,one{},two{};
            if (op=='M' || op=='L') {
                if (!pair(next) || !add(next,op=='M')) return false;
                if (op=='M') { first=next; cmd=relative?'l':'L'; }
            } else if (op=='H' || op=='V') {
                double v;
                if (!number(s,v)) return false;
                if (op=='H') next.x=base.x+v; else next.y=base.y+v;
                if (!add(next)) return false;
            } else if (op=='C' || op=='S') {
                if (op=='C') { if (!pair(one)) return false; }
                else one=(previous=='C' || previous=='S') ? pen*2-control : pen;
                if (!pair(two) || !pair(next) || !cubic(pen,one,two,next)) return false;
                control=two;
            } else if (op=='Q' || op=='T') {
                if (op=='Q') { if (!pair(one)) return false; }
                else one=(previous=='Q' || previous=='T') ? pen*2-control : pen;
                if (!pair(next) || !cubic(pen,(pen+one*2)*(1./3),(next+one*2)*(1./3),next)) return false;
                control=one;
            } else if (op=='A') {
                double rx,ry,rot;
                if (!number(s,rx) || !number(s,ry) || !number(s,rot)) return false;
                s.sep(); const bool large=s.pop('1'); if (!large && !s.pop('0')) return false;
                s.sep(); const bool sweep=s.pop('1'); if (!sweep && !s.pop('0')) return false;
                if (!pair(next) || !arc(pen,rx,ry,rot,large,sweep,next)) return false;
            } else if (op=='Z') {
                next=first; cmd=0;
                if (!add(first)) return false;
            } else return false;
            previous=op; pen=next;
        }
    }
    bool shape(const Tag &t, const View &view) {
        auto kind=local_name(t.name);
        auto x=[&](const char *k){ return length_of(t.get(k),view.w); };
        auto y=[&](const char *k){ return length_of(t.get(k),view.h); };
        if (kind=="path") return commands(t.get("d"));
        if (kind=="line") return add({x("x1"),y("y1")},true) && add({x("x2"),y("y2")});
        if (kind=="polyline" || kind=="polygon") {
            Text points=t.get("points");
            Point first{};
            while (points.n) {
                Point p;
                if (!number(points,p.x) || !number(points,p.y)) return false;
                if (!count) first=p;
                if (!add(p,!count)) return false;
                points.ws();
            }
            return !(kind=="polygon") || !count || add(first);
        }
        if (kind=="rect") {
            double l=x("x"),top=y("y"),w=x("width"),h=y("height"),rx=x("rx"),ry=y("ry");
            if (w<=0 || h<=0) return w>=0 && h>=0;
            if (!t.get("ry").n) ry=rx;
            if (!t.get("rx").n) rx=ry;
            rx=clamp(rx,0,w/2); ry=clamp(ry,0,h/2);
            const double r=l+w,b=top+h;
            if (!rx || !ry)
                return add({l,top},true) && add({r,top}) && add({r,b}) && add({l,b}) && add({l,top});
            return add({l+rx,top},true) && add({r-rx,top}) &&
                arc({r-rx,top},rx,ry,0,false,true,{r,top+ry}) && add({r,b-ry}) &&
                arc({r,b-ry},rx,ry,0,false,true,{r-rx,b}) && add({l+rx,b}) &&
                arc({l+rx,b},rx,ry,0,false,true,{l,b-ry}) && add({l,top+ry}) &&
                arc({l,top+ry},rx,ry,0,false,true,{l+rx,top});
        }
        if (kind=="circle" || kind=="ellipse") {
            const double cx=x("cx"),cy=y("cy");
            const double rx=kind=="circle"?length_of(t.get("r"),root((view.w*view.w+view.h*view.h)*.5)):x("rx");
            const double ry=kind=="circle"?rx:y("ry");
            if (rx<=0 || ry<=0) return rx>=0 && ry>=0;
            const Point a{cx+rx,cy},b{cx-rx,cy};
            return add(a,true) && arc(a,rx,ry,0,false,true,b) && arc(b,rx,ry,0,false,true,a);
        }
        return true;
    }
};
} // namespace
