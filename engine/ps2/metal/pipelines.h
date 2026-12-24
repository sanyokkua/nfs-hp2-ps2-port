// SPDX-License-Identifier: MIT
// Copyright (c) 2026 sanyokkua and contributors
//
// The Metal device, the shaders and their pipelines: every kind of draw is one, made from picture.metal by function constants.
#pragma once
#import <Metal/Metal.h>
#include <cstdint>

namespace gpu {
constexpr MTLPixelFormat COLOUR = MTLPixelFormatBGRA8Unorm, DEPTH = MTLPixelFormatDepth32Float;

enum Texel { NO_TEXTURE, GPU_FILTER, GS_SUMS, ANISOTROPIC };
enum Factor { WHOLE, BY_ALPHA, FIXED, BY_TARGET, KEEP_COLOUR };
enum Shape { STRIPS, PARTICLES, SPRITES };

// what a strip's pipeline is made for; equal kinds share one
union Kind {
    struct {
        uint32_t pass : 2, texel : 2, function : 2, alpha_test : 1, factor : 3, bits16 : 1, lit : 1, road : 1, gloss : 1, shape : 2, ball : 1, own_map : 1;
        uint32_t blend : 3;             // NativeBlend
        uint32_t alpha_only : 1;        // the target's alpha alone
        uint32_t samples : 3;           // 1, 2, 4
    };
    uint32_t bits = 0;
};

enum Over { FOG, FOG_DARKEN, GREY, BLUR, RESTORE, RESTORE_ALONE, OCCLUSION, OCCLUSION_OVER, PATCH, PATCH_EDGES, OUTLINE, OUTLINE_EDGES, SMAA_EDGES, SMAA_WEIGHTS, SMAA_BLEND, BOXES, FOLD, SHADOW_CASTER, OVER_COUNT };

bool start();                                       // false: no device, or the shaders do not compile (said in the log)
id<MTLDevice> device();
id<MTLCommandQueue> queue();
id<MTLRenderPipelineState> strip(Kind kind);        // waits for it the first time; nil: it could not be made
id<MTLRenderPipelineState> over(Over which, int samples = 1);
id<MTLRenderPipelineState> finish(bool scaled, bool graded, bool dithered);
void smaa_size(int w, int h, bool ultra);           // what SMAA's pipelines are made for
id<MTLDepthStencilState> depth_state(bool write, bool test);
id<MTLSamplerState> sampler(unsigned how, int anisotropy);      // how: SAMPLE_* (picture.metal)
id<MTLTexture> smaa_area();
id<MTLTexture> smaa_search();
}   // namespace gpu
