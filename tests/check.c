// SPDX-License-Identifier: GPL-3.0-or-later
#include <infiltratr/file_providers_v1.h>
#include <infiltratr/graphics.h>
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "line %d failed: %s\n", __LINE__, #condition); return 1; \
} } while (0)

static const uint8_t record[] = "sample-image-svg\n\x20\xe0";

static int32_t read_bytes(void *context, uint64_t offset, void *data, size_t count)
{
    if (!context) return INFILTRATR_FILE_IO_ERROR;
    if (offset >= sizeof record || count > (sizeof record - 1) - offset)
        return INFILTRATR_FILE_LIMIT;
    memcpy(data, (const uint8_t *)context + offset, count);
    return INFILTRATR_FILE_OK;
}

struct input {
    uint8_t bytes[131072];
    size_t length;
};

static int32_t from_file(void *context, uint64_t offset, void *data, size_t count)
{
    const struct input *in = context;
    if (offset > in->length || count > in->length-offset) return INFILTRATR_FILE_LIMIT;
    memcpy(data, in->bytes + offset, count);
    return INFILTRATR_FILE_OK;
}

static int32_t stop(void *context, uint64_t position, uint64_t total)
{
    (void)context;
    return position && position <= total;
}

static int near(uint32_t value, uint32_t expected)
{
    for (int shift=0; shift<32; shift+=8) {
        const int d = (int)((value>>shift)&255) - (int)((expected>>shift)&255);
        if (d < -6 || d > 6) return 0;
    }
    return 1;
}

static int picture(const InfiltratrImageProviderV1 *api)
{
    static struct input in;
    static uint32_t pixels[640*360];
    FILE *file = fopen("tests/coast.svg", "rb");
    CHECK(file);
    in.length = fread(in.bytes,1,sizeof in.bytes,file);
    CHECK(in.length && feof(file) && !ferror(file));
    fclose(file);
    InfiltratrFileSourceV1 source = {&in,in.length,from_file,NULL};
    InfiltratrImageInfoV1 info = {0};
    void *reader = NULL;
    CHECK(!strcmp(api->name,"SVG"));
    CHECK(api->probe(&source)==INFILTRATR_FILE_OK);
    source.progress = stop;
    CHECK(api->open(&source,&reader,&info)==INFILTRATR_FILE_CANCELLED && !reader);
    source.progress = NULL;
    source.size_bytes = in.length/2;
    CHECK(api->open(&source,&reader,&info)!=INFILTRATR_FILE_OK && !reader);
    source.size_bytes = in.length;
    in.bytes[in.length-4] ^= 1;
    CHECK(api->open(&source,&reader,&info)==INFILTRATR_FILE_DAMAGED && !reader);
    in.bytes[in.length-4] ^= 1;
    CHECK(api->open(&source,&reader,&info)==INFILTRATR_FILE_OK && reader);
    CHECK(info.size.width==640 && info.size.height==360 && info.frame_count==1);
    InfiltratrSurface out = {640,360,640*360-1,pixels};
    CHECK(api->render(reader,&out)==INFILTRATR_FILE_INVALID);
    ++out.pixel_count;
    CHECK(api->render(reader,&out)==INFILTRATR_FILE_OK);
    CHECK(near(pixels[50*640+50],0xff8b7b9a));
    CHECK(near(pixels[100*640+445],0xffffea94));
    CHECK(near(pixels[280*640+50],0xff166883));
    CHECK(near(pixels[280*640+570],0xff192a46));
    CHECK(near(pixels[145*640+494],0xffcf4945));
    out.width=320; out.height=180; out.pixel_count=320*180;
    CHECK(!api->render(reader,&out));
    CHECK(near(pixels[50*320+222],0xffffea94));
    CHECK(near(pixels[140*320+25],0xff166883));
    api->close(reader);
    file = fopen("tests/shapes.svg", "rb");
    CHECK(file);
    in.length = fread(in.bytes,1,sizeof in.bytes,file);
    CHECK(in.length && feof(file) && !ferror(file));
    fclose(file);
    source.size_bytes = in.length;
    CHECK(!api->open(&source,&reader,&info) && reader);
    CHECK(info.size.width==80 && info.size.height==40);
    out.width=80; out.height=40; out.pixel_count=3200;
    CHECK(!api->render(reader,&out));
    CHECK(info.has_alpha && pixels[20*80+20]==0x80e84028);
    CHECK(pixels[20*80+60]==0 && pixels[20*80+48]==0xff2ea5db);
    api->close(reader);
    puts("PASS actual SVG at 640x360 and 320x180, cancellation and malformed input");
    return 0;
}


int main(int argc, char **argv)
{
    CHECK(argc == 2);
    void *module = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!module) { fprintf(stderr, "%s\n", dlerror()); return 1; }
    void *symbol = dlsym(module, INFILTRATR_IMAGE_PROVIDER_SYMBOL);
    InfiltratrImageProviderEntryV1 entry = NULL;
    CHECK(symbol && sizeof symbol == sizeof entry);
    memcpy(&entry, &symbol, sizeof entry);
    const InfiltratrImageProviderV1 *api = entry();
    CHECK(api == entry() && infiltratr_image_provider_v1_valid(api));
    CHECK(!strcmp(api->id, "sample-image-svg") && api->extensions[0]);
    CHECK(!api->repair && !api->check);

    uint8_t data[sizeof record];
    memcpy(data, record, sizeof data);
    InfiltratrFileSourceV1 source = {data, sizeof data - 1, read_bytes, NULL};
    CHECK(api->probe(NULL) == INFILTRATR_FILE_INVALID);
    CHECK(api->probe(&source) == INFILTRATR_FILE_OK);
    --source.size_bytes;
    CHECK(api->probe(&source) == INFILTRATR_FILE_NO_MATCH);
    ++source.size_bytes;
    InfiltratrImageInfoV1 info;
    void *reader = data;
    source.context = NULL;
    CHECK(api->open(&source, &reader, &info) == INFILTRATR_FILE_IO_ERROR && !reader);
    source.context = data;
    data[0] ^= 1;
    CHECK(api->open(&source, &reader, &info) == INFILTRATR_FILE_NO_MATCH && !reader);
    data[0] ^= 1;
    CHECK(api->open(&source, &reader, &info) == INFILTRATR_FILE_OK && reader);
    void *other = NULL;
    CHECK(api->open(&source, &other, &info) == INFILTRATR_FILE_OK && other && reader != other);
    uint32_t pixels[2] = {0};
    InfiltratrSurface surface = {2, 1, 1, pixels};
    CHECK(info.size.width == 2 && info.size.height == 1 && info.frame_count == 1);
    CHECK(api->render(reader, &surface) == INFILTRATR_FILE_INVALID);
    surface.pixel_count = 2;
    CHECK(!api->render(reader, &surface));
    CHECK(pixels[0] == 0xff202020u && pixels[1] == 0xffe0e0e0u);
    api->close(other);
    api->close(reader);

    void *batch[9] = {0};
    for (size_t i = 0; i < 8; ++i)
        CHECK(api->open(&source, &batch[i], &info) == INFILTRATR_FILE_OK);
    CHECK(api->open(&source, &batch[8], &info) == INFILTRATR_FILE_LIMIT && !batch[8]);
    for (size_t i = 0; i < 8; ++i) api->close(batch[i]);
    CHECK(api->open(&source, &reader, &info) == INFILTRATR_FILE_OK);
    api->close(reader);
    CHECK(picture(api)==0);
    CHECK(!dlclose(module));
    puts("PASS Image-SVG using Image v1");
    return 0;
}
