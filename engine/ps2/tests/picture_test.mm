// SPDX-License-Identifier: MIT
// Copyright (c) 2026 sanyokkua and contributors
//
// The picture's sums without a GPU, and that every shader compiles into its pipelines where there is one.
#import "pipelines.h"
#include "frame.h"
#include "picture.h"
#include <cstdio>

static int g_failed;
#define CHECK(x) do { if (!(x)) { printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #x); g_failed++; } } while (0)
static bool near(double a, double b) { return std::fabs(a - b) < 1e-6; }

static void sizes()
{
    CHECK(picture::lines_for(3456, 2234, 100) == 2234);
    CHECK(picture::lines_for(640, 960, 100) == 480);            // a tall window: by its width
    CHECK(picture::lines_for(3456, 2234, 50) == 1117);
    CHECK(picture::lines_for(320, 200, 20) == 224 && picture::lines_for(9000, 6000, 200) == 4320);
    const picture::Size s = picture::size_for(444, 1);
    CHECK(s.h == 448 && s.w43 == 592 && s.w == 592);
    CHECK(picture::size_for(1080, 0.75f).w == 1920 && picture::size_for(1080, 0.75f).w43 == 1440);
    // whole where it fits, in the middle where it does not
    const picture::Rect wide = picture::box_in(1920, 1080, 1440, 1080, 4.0f / 3);
    CHECK(wide.x == 240 && wide.y == 0 && wide.w == 1440 && wide.h == 1080);
    const picture::Rect tall = picture::box_in(3456, 2234, 3456, 1944, 16.0f / 9);
    CHECK(tall.x == 0 && tall.y == 145 && tall.w == 3456 && tall.h == 1944);
}

static void places()
{
    picture::Places p;
    CHECK(p.next(120).size() == 2 && near(p.next(120)[0], 0.5) && near(p.next(120)[1], 1));
    p.reset();
    // 90 a second: three pictures in two frames, evenly
    std::vector<double> all;
    for (int frame = 0; frame < 4; frame++)
        for (double at : p.next(90)) all.push_back(frame + at);
    CHECK(all.size() == 6);
    for (size_t i = 0; i < all.size(); i++) CHECK(near(all[i], (i + 1) * 2.0 / 3));
    {   // unlimited: the pictures of a frame go on till its sixtieth is over; the game brings a frame each sixtieth, and is 14 ms late from the sixth on
        picture::Spans spans;
        double now = 5, due = 5;
        int made = 0;
        for (int frame = 0; frame < 60; frame++, due += 1.0 / 60) {
            if (frame == 5) due += 0.014;
            now = std::max(now, due);
            const double begin = spans.begin(now);
            do now += 0.004, made++;
            while (now + 0.002 < begin + 1.0 / 60);
            spans.end(now);
        }
        CHECK(made >= 200);
        CHECK(now < due + 0.02);                 // and the game is not held back
    }
    CHECK(picture::rate_for(1000, 120, true) == 120 && picture::rate_for(1000, 120, false) == 1000 && picture::rate_for(1000, 0, true) == 1000);
    CHECK(picture::rate_for(240, 120, true) == 120 && picture::rate_for(240, 120, false) == 240);
    CHECK(picture::rate_for(120, 60, true) == 0 && picture::rate_for(60, 120, true) == 0 && picture::rate_for(1000, 60, true) == 0);
}

static void levels()
{
    std::vector<uint32_t> even(64, 0x80402010);
    CHECK(picture::add_levels(even, 8, 8, 1) == 4 && even.size() == 85);
    for (uint32_t t : even) CHECK(t == 0x80402010);
    CHECK(picture::add_levels(even, 8, 8, 4) == 4 && even.size() == 85);        // nothing missing
    std::vector<uint32_t> odd(10);
    CHECK(picture::add_levels(odd, 8, 8, 1) == 1 && odd.size() == 10);          // not laid out as it says
    std::vector<uint32_t> line(8, 0x80ffffff);
    CHECK(picture::add_levels(line, 8, 1, 1) == 4 && line.size() == 15 && line.back() == 0x80ffffff);
    // a cut-out: one column in four stays, and as much of it in the smaller level; what is cut away does not darken it
    std::vector<uint32_t> fence(64 * 64);
    for (int i = 0; i < 64 * 64; i++) fence[i] = i % 4 == 0 ? 0x80ffffff : 0;
    CHECK(picture::add_levels(fence, 64, 64, 1) == 7);
    int pass = 0;
    for (int i = 0; i < 32 * 32; i++) {
        const uint32_t t = fence[64 * 64 + i];
        pass += (t >> 24) > 48;
        if (t >> 24) CHECK((t & 0xffffff) == 0xffffff);
    }
    CHECK(pass > 0);
}

static void shaders()
{
    @autoreleasepool {
        if (!MTLCreateSystemDefaultDevice()) return (void)printf("no GPU here: the shaders are not checked\n");
        CHECK(gpu::start());
        for (int blend = draw::OPAQUE; blend <= draw::BLEND_KEEP; blend++)
            for (int texel = 0; texel < 4; texel++)
                for (int shape = 0; shape < 2; shape++) {
                    gpu::Kind k;
                    k.blend = blend, k.texel = texel, k.shape = shape, k.samples = 1, k.ball = shape != 0;
                    k.factor = blend == draw::OPAQUE ? gpu::WHOLE : blend == draw::BLEND_KEEP ? gpu::KEEP_COLOUR : blend >= draw::BLEND_ADD_BY_TARGET ? gpu::BY_TARGET : gpu::BY_ALPHA;
                    CHECK(gpu::strip(k) != nil);
                }
        for (int pass = 0; pass < 3; pass++)
            for (int samples : {1, 2, 4}) {
                gpu::Kind k;
                k.pass = pass, k.texel = pass == 2 ? gpu::GS_SUMS : gpu::GPU_FILTER, k.samples = samples, k.lit = 1, k.gloss = 1, k.road = pass == 1, k.alpha_test = 1;
                CHECK(gpu::strip(k) != nil);
            }
        gpu::smaa_size(1280, 720, true);
        for (int o = 0; o < gpu::OVER_COUNT; o++) CHECK(gpu::over((gpu::Over)o) != nil);
        for (gpu::Over o : {gpu::PATCH, gpu::PATCH_EDGES, gpu::OUTLINE, gpu::OUTLINE_EDGES, gpu::RESTORE, gpu::RESTORE_ALONE}) CHECK(gpu::over(o, 4) != nil);
        for (int i = 0; i < 8; i++) CHECK(gpu::finish(i & 1, i & 2, i & 4) != nil);
    }
}

int main()
{
    sizes(), places(), levels(), shaders();
    printf("picture_test: %s\n", g_failed ? "FAILED" : "ok");
    return g_failed != 0;
}
