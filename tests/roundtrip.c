// SPDX-License-Identifier: GPL-3.0-or-later
#include <infiltratr/file_providers_v1.h>
#include <infiltratr/graphics.h>
#include <assert.h>
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned char bytes[2*1024*1024];
static size_t size;
static int32_t save(void *ctx, uint64_t at, const void *p, size_t n) {
    if (!ctx) return INFILTRATR_FILE_IO_ERROR;
    assert(at==size && n<=sizeof bytes-size);
    memcpy(bytes+at,p,n);
    size+=n;
    return 0;
}
static int32_t load(void *ctx, uint64_t at, void *p, size_t n) {
    (void)ctx;
    assert(at<=size && n<=size-at);
    memcpy(p,bytes+at,n);
    return 0;
}
static int32_t cancel(void *ctx, uint64_t done, uint64_t total) {
    (void)ctx;
    assert(done && done<=total);
    return 1;
}
static void roundtrip(const InfiltratrImageProviderV1 *api, unsigned w, unsigned h) {
    const int lossy = !strcmp(api->name,"JPEG");
    const size_t n=(size_t)w*h;
    uint32_t *src=calloc(n,4), *dst=calloc(n,4);
    assert(src && dst);
    for (unsigned y=0;y<h;++y) for (unsigned x=0;x<w;++x) {
        unsigned a=lossy?255:((x*61+y*13)&255u);
        src[y*w+x]=(a<<24)|((x*255/w)<<16)|((y*255/h)<<8)|((x+y)*255/(w+h));
    }
    InfiltratrSurface image={w,h,n,src}, target={w,h,n,dst};
    InfiltratrFileSinkV1 sink={NULL,save,NULL};
    assert(api->write && api->write(NULL,&sink)==INFILTRATR_FILE_INVALID);
    assert(api->write(&image,NULL)==INFILTRATR_FILE_INVALID);
    size=0;
    assert(api->write(&image,&sink)==INFILTRATR_FILE_IO_ERROR);
    sink.context=bytes;
    sink.progress=cancel;
    assert(api->write(&image,&sink)==INFILTRATR_FILE_CANCELLED);
    size=0;
    sink.progress=NULL;
    assert(!api->write(&image,&sink) && size);
    InfiltratrFileSourceV1 file={bytes,size,load,NULL};
    InfiltratrImageInfoV1 info;
    void *handle=NULL;
    assert(!api->probe(&file) && !api->open(&file,&handle,&info) && handle);
    assert(info.size.width==w && info.size.height==h && !api->render(handle,&target));
    api->close(handle);
    if (!lossy) assert(!memcmp(src,dst,4*n));
    else {
        uint64_t delta=0;
        for (size_t i=0;i<n;++i) for (unsigned shift=0;shift<24;shift+=8)
            delta+=abs((int)((src[i]>>shift)&255)-(int)((dst[i]>>shift)&255));
        assert(delta<4*3*n);
    }
    if (w==513) {
        FILE *f=fopen("build/roundtrip.img","wb");
        assert(f && fwrite(bytes,1,size,f)==size && !fclose(f));
    }
    free(src); free(dst);
}
int main(int argc, char **argv) {
    assert(argc==2);
    void *module=dlopen(argv[1],RTLD_LOCAL|RTLD_NOW);
    assert(module);
    void *symbol=dlsym(module,INFILTRATR_IMAGE_PROVIDER_SYMBOL);
    InfiltratrImageProviderEntryV1 entry;
    assert(symbol && sizeof entry==sizeof symbol);
    memcpy(&entry,&symbol,sizeof entry);
    const InfiltratrImageProviderV1 *api=entry();
    roundtrip(api,1,1);
    roundtrip(api,7,9);
    roundtrip(api,513,271);
    roundtrip(api,1,127);
    printf("%s write, readback, dimensions, colours, failed writes and cancellation passed\n",api->name);
    dlclose(module);
}
