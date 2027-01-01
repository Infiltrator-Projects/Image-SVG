// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
struct Output {
    const InfiltratrFileSinkV1 &dest;
    int status=OK;
    size_t offset=0, n=0;
    u8 buf[16384];
    explicit Output(const InfiltratrFileSinkV1 &out):dest(out) {}
    int flush() {
        if (!status && n) {
            if (n>format_limit-offset) status=LIMIT;
            else status=dest.write_at(dest.context,offset,buf,n);
            if (!status) offset+=n;
            n=0;
        }
        return status;
    }
    void put(u8 b) {
        if (status) return;
        buf[n++]=b;
        if (n==sizeof buf) flush();
    }
    void le16(u32 v) { put(u8(v)); put(u8(v>>8)); }
    void le32(u32 v) { le16(v); le16(v>>16); }
    void text(const char *s) { while (*s) put(*s++); }
    void progress(u64 pos,u64 total) {
        if (!status && dest.progress && dest.progress(dest.context,pos,total)) status=INFILTRATR_FILE_CANCELLED;
    }
};
