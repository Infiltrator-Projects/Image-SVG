// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "xml.hpp"
namespace {
static double absolute(double x) { return x<0 ? -x : x; }
static double clamp(double x, double lo=0, double hi=1) { return x<lo ? lo : x>hi ? hi : x; }
static bool number(Text &s,double &out) {
    s.sep();
    const bool minus = s.pop('-');
    if (!minus) s.pop('+');
    bool any = false;
    double v = 0;
    while (digit(s[0])) {
        v = v*10 + (s[0]-'0'); s.drop(); any = true;
        if (v>1e18) return false;
    }
    if (s.pop('.')) {
        double factor = .1;
        while (digit(s[0])) {
            v += (s[0]-'0')*factor; factor *= .1;
            s.drop(); any = true;
        }
    }
    if (!any) return false;
    if ((s[0]=='e'||s[0]=='E') && (digit(s[1]) || s[1]=='-' || s[1]=='+')) {
        s.drop();
        const bool neg = s.pop('-');
        if (!neg) s.pop('+');
        if (!digit(s[0])) return false;
        int exp = 0;
        while (digit(s[0])) {
            exp = 10*exp + (s[0]-'0'); s.drop();
            if (exp>40) return false;
        }
        while (exp--) v *= neg ? .1 : 10;
    }
    if (v>1e9) return false;
    out = minus ? -v : v;
    return true;
}
static double length_of(Text s, double scale, double fallback=0) {
    double result = 0;
    if (!number(s,result)) return fallback;
    s.ws();
    if (s=="%") return result*scale/100;
    if (s=="pt") return result*96/72;
    if (s=="in") return result*96;
    if (s=="cm") return result*96/2.54;
    if (s=="mm") return result*96/25.4;
    if (s=="pc" || s=="em") return result*16;
    return result;
}
constexpr double pi = 3.14159265358979323846;
static double root(double x) { return x>0 ? __builtin_sqrt(x) : 0; }
static double sine(double x) {
    x -= i64(x/(2*pi)) * (2*pi);
    if (x > pi) x -= 2*pi;
    if (x < -pi) x += 2*pi;
    if (x > pi/2) x = pi-x;
    if (x < -pi/2) x = -pi-x;
    const double q = x*x;
    double sum = 1, term = 1;
    for (int i=2; i<=16; i+=2) { term *= -q/(i*(i+1)); sum += term; }
    return x*sum;
}
static double cosine(double x) { return sine(x+pi/2); }
static double angle(double y,double x) {
    const double a = absolute(x), b = absolute(y);
    if (!a && !b) return 0;
    double v = smaller(a,b)/bigger(a,b);
    const bool shift = v>.414213562373095;
    if (shift) v = (v-1)/(v+1);
    double result=v,term=v;
    for (int i=3;i<=21;i+=2) { term *= -v*v; result += term/i; }
    if (shift) result+=pi/4;
    if (b>a) result=pi/2-result;
    if (x<0) result=pi-result;
    return y<0 ? -result : result;
}
struct Point {
    double x,y;
    Point operator+(Point q) const { return {x+q.x,y+q.y}; }
    Point operator-(Point q) const { return {x-q.x,y-q.y}; }
    Point operator*(double f) const { return {x*f,y*f}; }
    double norm() const { return root(x*x+y*y); }
};
struct Matrix {
    double a=1,b=0,c=0,d=1,e=0,f=0;
    Point map(Point p) const { return {a*p.x+c*p.y+e,b*p.x+d*p.y+f}; }
    Matrix operator*(Matrix m) const {
        return {a*m.a+c*m.b,b*m.a+d*m.b,a*m.c+c*m.d,b*m.c+d*m.d,
                a*m.e+c*m.f+e,b*m.e+d*m.f+f};
    }
    bool valid() const {
        return absolute(a)<=1e9 && absolute(b)<=1e9 && absolute(c)<=1e9 &&
               absolute(d)<=1e9 && absolute(e)<=1e12 && absolute(f)<=1e12;
    }
    bool inverse(Matrix &out) const {
        const double v=a*d-b*c;
        if (absolute(v)<1e-18) return false;
        out={d/v,-b/v,-c/v,a/v,(c*f-e*d)/v,(b*e-a*f)/v};
        return out.valid();
    }
    static Matrix translate(double x,double y) { return {1,0,0,1,x,y}; }
    bool transform(Text s) {
        s.ws();
        while (s.n) {
            Text op=s.name(); s.ws();
            if (!s.pop('(')) return false;
            double t[6]{};
            int n=0;
            s.ws();
            while (!s.pop(')')) {
                if (n==6 || !number(s,t[n])) return false;
                ++n; s.ws();
            }
            Matrix m;
            if (op=="matrix" && n==6) m={t[0],t[1],t[2],t[3],t[4],t[5]};
            else if (op=="translate" && (n==1 || n==2)) m=translate(t[0],t[1]);
            else if (op=="scale" && (n==1 || n==2)) { m.a=t[0]; m.d=n==1?t[0]:t[1]; }
            else if (op=="rotate" && (n==1 || n==3)) {
                double r=t[0]*pi/180, co=cosine(r), sn=sine(r);
                m=translate(t[1],t[2])*Matrix{co,sn,-sn,co,0,0}*translate(-t[1],-t[2]);
            } else if ((op=="skewX" || op=="skewY") && n==1) {
                const double r=t[0]*pi/180;
                if (absolute(cosine(r))<1e-12) return false;
                (op=="skewX" ? m.c : m.b)=sine(r)/cosine(r);
            } else return false;
            *this = *this*m;
            if (!valid()) return false;
            s.sep();
        }
        return true;
    }
};
struct View {
    double x=0, y=0, w=0, h=0, width=0, height=0;
    bool read(const Tag &svg) {
        auto box=svg.get("viewBox");
        if (box.n) {
            if (!number(box,x) || !number(box,y) || !number(box,w) || !number(box,h)
                || box.trimmed().n || !(w>0 && h>0)) return false;
        }
        width = length_of(svg.get("width"),w?w:300,w?w:300);
        height = length_of(svg.get("height"),h?h:150,h?h:150);
        if (!w) { w=width; h=height; }
        return width>0 && height>0 && w>0 && h>0 && width<=1e7 && height<=1e7;
    }
    Matrix fit(double dest_w,double dest_h,Text aspect) const {
        double sx=dest_w/w,sy=dest_h/h,ax=.5,ay=.5;
        if (!aspect.starts("none")) {
            Text align=aspect.name(); aspect.ws();
            sx=sy=aspect=="slice"?bigger(sx,sy):smaller(sx,sy);
            if (align.starts("xMin")) ax=0;
            if (align.starts("xMax")) ax=1;
            align.drop(4);
            if (align=="YMin") ay=0;
            if (align=="YMax") ay=1;
        }
        return {sx,0,0,sy,ax*(dest_w-w*sx)-x*sx,ay*(dest_h-h*sy)-y*sy};
    }
};
} // namespace
