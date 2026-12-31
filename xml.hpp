// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "storage.hpp"
namespace {
constexpr size_t probe_bytes = 8192, format_limit = max_input / 16;
constexpr int node_cap = 32768;
static bool space(char c) { return c==' ' || c=='\t' || c=='\r' || c=='\n'; }
static bool digit(char c) { return c>='0' && c<='9'; }
static bool letter(char c) { return (c>='A' && c<='Z') || (c>='a' && c<='z'); }
struct Text {
    const char *p = nullptr;
    size_t n = 0;
    char operator[](size_t i) const { return i < n ? p[i] : 0; }
    void drop(size_t count=1) { count = smaller(count,n); if (count) p+=count; n-=count; }
    bool pop(char c) { if (n && *p==c) { drop(); return true; } return false; }
    void ws() { while (n && space(*p)) drop(); }
    void sep() { ws(); if (pop(',')) ws(); }
    Text trimmed() const {
        auto t = *this; t.ws();
        while (t.n && space(t[t.n-1])) --t.n;
        return t;
    }
    bool starts(const char *s) const {
        for (size_t i=0; s[i]; ++i) if (i==n || p[i]!=s[i]) return false;
        return true;
    }
    bool operator==(const char *s) const { for (size_t i=0; i<n; ++i) if (!s[i] || p[i]!=s[i]) return false; return !s[n]; }
    bool operator==(Text s) const {
        if (s.n!=n) return false;
        for (size_t i=0; i<n; ++i) if (p[i]!=s.p[i]) return false;
        return true;
    }
    Text name() {
        Text part{p,0};
        while (n && (letter(*p) || digit(*p) || *p=='-' || *p==':' || *p=='_' || *p=='.')) {
            drop(); ++part.n;
        }
        return part;
    }
    Text until(char end) {
        Text part{p,0};
        while (n && *p!=end) { drop(); ++part.n; }
        return part;
    }
    bool through(const char *end,size_t length) {
        while (n && !starts(end)) drop();
        if (n < length) return false;
        drop(length); return true;
    }
};
static Text local_name(Text tag) {
    if (tag.starts("svg:")) tag.drop(4);
    return tag;
}
static Text input(const u8 *p, size_t len) {
    Text t{reinterpret_cast<const char *>(p),len};
    if (t.starts("\xef\xbb\xbf")) t.drop(3);
    return t;
}
struct Attr { Text key,value; };
struct Tag {
    Text name;
    Attr attrs[80];
    int count = 0;
    bool close = false, single = false;
    Text get(const char *key) const {
        for (int i=0; i<count; ++i) if (attrs[i].key==key) return attrs[i].value;
        return {};
    }
    bool parse(Text &s) {
        if (!s.pop('<')) return false;
        close = s.pop('/');
        name = s.name();
        if (!name.n) return false;
        for (;;) {
            s.ws();
            if (s.pop('>')) return true;
            if (close) return false;
            if (s.pop('/')) { single = true; return s.pop('>'); }
            if (count >= 80) return false;
            Text key = s.name();
            s.ws();
            if (!key.n || !s.pop('=')) return false;
            s.ws();
            const char q = s[0];
            if (q!='\'' && q!='"') return false;
            s.drop();
            const Text value = s.until(q);
            if (!s.pop(q)) return false;
            attrs[count++] = {key,value.trimmed()};
        }
    }
};
static bool special(Text &s) {
    if (s.starts("<?")) return s.through("?>",2);
    if (s.starts("<!--")) return s.through("-->",3);
    if (s.starts("<![CDATA[")) return s.through("]]>",3);
    // Skip a plain external doctype without resolving it. No entity declarations.
    if (s.starts("<!DOCTYPE")) {
        while (s.n && s[0]!='>' && s[0]!='[') s.drop();
        return s.pop('>');
    }
    return false;
}
static bool matches(const u8 *p,size_t n) {
    Text s = input(p,n);
    s.ws();
    while (s.starts("<?") || s.starts("<!")) {
        if (!special(s)) return false;
        s.ws();
    }
    if (!s.pop('<')) return false;
    return local_name(s.name())=="svg" && (space(s[0]) || s[0]=='>' || s[0]=='/');
}
struct Node {
    Text tag, id;
    int end;
};
struct Document {
    Temp memory{sizeof(Node)*node_cap};
    Node *nodes = static_cast<Node *>(memory.p);
    int count = 0;
    Text styles[32];
    int style_count = 0;
    size_t budget = 64000000;
    int parse(Text s) {
        if (!nodes) return NOMEM;
        int open[64], depth = 0;
        Text names[64];
        while (s.n) {
            s.ws();
            if (!s.n) break;
            if (s[0]!='<') {
                if (!depth) return BAD;
                s.until('<'); continue;
            }
            if (s.starts("<?") || s.starts("<!")) {
                if (!special(s)) return BAD;
                continue;
            }
            Tag element;
            const auto before = s;
            if (!element.parse(s)) return BAD;
            if (element.close) {
                if (!depth || !(names[depth-1]==element.name)) return BAD;
                auto &node = nodes[open[--depth]];
                node.end = count;
                if (local_name(element.name)=="style") {
                    if (style_count==32) return LIMIT;
                    const char *start=node.tag.p+node.tag.n;
                    Text css=Text{start,size_t(before.p-start)}.trimmed();
                    if (css.starts("<![CDATA[") && css.n>=12) {
                        css.drop(9); css.n-=3;
                    }
                    styles[style_count++]=css;
                }
            } else {
                if (!depth && (count || !(local_name(element.name)=="svg"))) return BAD;
                if (depth>=64 || count>=node_cap) return LIMIT;
                if (!element.single) { open[depth]=count; names[depth++]=element.name; }
                nodes[count] = {{before.p,before.n-s.n},element.get("id"),count+1};
                ++count;
            }
        }
        return !count || depth ? BAD : OK;
    }
    bool read(int i, Tag &tag) {
        auto t = nodes[i].tag;
        if (t.n>budget) return false;
        budget -= t.n;
        return tag.parse(t);
    }
    int find(Text id) {
        if (!id.n) return -1;
        for (int i=0; i<count; ++i) {
            if (budget <= nodes[i].id.n) { budget=0; break; }
            budget -= nodes[i].id.n+1;
            if (nodes[i].id==id) return i;
        }
        return -1;
    }
};
} // namespace
