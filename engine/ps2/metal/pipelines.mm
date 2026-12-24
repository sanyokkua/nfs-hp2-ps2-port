// SPDX-License-Identifier: MIT
// Copyright (c) 2026 sanyokkua and contributors
#import "pipelines.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

#include "frame.h"
#include "smaa/AreaTex.h"
#include "smaa/SearchTex.h"

// the shaders' text, in the program (players' Macs compile it when the game starts)
#define TEXT_FILE(name, file)                                                                                                         \
    asm(".section __TEXT,__const\n.globl _" #name "\n.p2align 4\n_" #name ":\n.incbin \"" file "\"\n.byte 0\n.text\n");               \
    extern "C" const char name[];
TEXT_FILE(picture_metal, "picture.metal")
TEXT_FILE(smaa_metal, "smaa/smaa.metal")

namespace gpu {
namespace {
id<MTLDevice> dev;
id<MTLCommandQueue> commands;
id<MTLLibrary> picture_library, smaa_library;
std::unordered_map<uint32_t, id<MTLRenderPipelineState>> strips;
id<MTLRenderPipelineState> overs[OVER_COUNT][5], finishes[8];
id<MTLDepthStencilState> depths[2][2];
std::unordered_map<unsigned, id<MTLSamplerState>> samplers;
id<MTLTexture> area, search;
float metrics[4];
bool ultra_edges;

id<MTLLibrary> library(const char *text, const char *name)
{
    MTLCompileOptions *o = [MTLCompileOptions new];
    o.mathMode = MTLMathModeRelaxed;                // the shaders ask for NaN and infinity by name
    o.preserveInvariance = YES;                     // a strip's passes are tested for equal depth
    NSError *error = nil;
    id<MTLLibrary> l = [dev newLibraryWithSource:@(text) options:o error:&error];
    if (!l) fprintf(stderr, "metal: %s does not compile: %s\n", name, error.localizedDescription.UTF8String);
    return l;
}

MTLFunctionConstantValues *constants_of(Kind k)
{
    MTLFunctionConstantValues *c = [MTLFunctionConstantValues new];
    const int pass = k.pass, texel = k.texel, function = k.function, factor = k.factor, shape = k.shape;
    const bool flags[] = {(bool)k.alpha_test, (bool)k.bits16, (bool)k.lit, (bool)k.road, (bool)k.gloss, (bool)k.ball, (bool)k.own_map};
    const int flag_at[] = {3, 5, 6, 7, 8, 10, 11};
    [c setConstantValue:&pass type:MTLDataTypeInt atIndex:0];
    [c setConstantValue:&texel type:MTLDataTypeInt atIndex:1];
    [c setConstantValue:&function type:MTLDataTypeInt atIndex:2];
    [c setConstantValue:&factor type:MTLDataTypeInt atIndex:4];
    [c setConstantValue:&shape type:MTLDataTypeInt atIndex:9];
    for (int i = 0; i < 7; i++) [c setConstantValue:&flags[i] type:MTLDataTypeBool atIndex:flag_at[i]];
    return c;
}

id<MTLRenderPipelineState> make(id<MTLLibrary> lib, NSString *vertex, NSString *fragment, MTLFunctionConstantValues *c, MTLRenderPipelineDescriptor *d)
{
    NSError *error = nil;
    if (!c) c = [MTLFunctionConstantValues new];
    d.vertexFunction = [lib newFunctionWithName:vertex constantValues:c error:&error];
    if (d.vertexFunction && fragment) d.fragmentFunction = [lib newFunctionWithName:fragment constantValues:c error:&error];
    id<MTLRenderPipelineState> p = d.vertexFunction && (d.fragmentFunction || !fragment) ? [dev newRenderPipelineStateWithDescriptor:d error:&error] : nil;
    if (!p) fprintf(stderr, "metal: no pipeline %s / %s: %s\n", vertex.UTF8String, fragment ? fragment.UTF8String : "-", error.localizedDescription.UTF8String);
    return p;
}

void blending(MTLRenderPipelineColorAttachmentDescriptor *a, MTLBlendFactor source, MTLBlendFactor target, MTLBlendOperation op, bool keeps_alpha)
{
    a.blendingEnabled = YES;
    a.sourceRGBBlendFactor = source, a.destinationRGBBlendFactor = target, a.rgbBlendOperation = op;
    a.sourceAlphaBlendFactor = keeps_alpha ? MTLBlendFactorZero : MTLBlendFactorOne;
    a.destinationAlphaBlendFactor = keeps_alpha ? MTLBlendFactorOne : MTLBlendFactorZero;
}

id<MTLTexture> table(const unsigned char *bytes, int w, int h, int texel, MTLPixelFormat format)
{
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format width:w height:h mipmapped:NO];
    d.storageMode = MTLStorageModeShared;
    id<MTLTexture> t = [dev newTextureWithDescriptor:d];
    [t replaceRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:0 withBytes:bytes bytesPerRow:w * texel];
    return t;
}
}   // namespace

bool start()
{
    if (picture_library) return true;
    dev = MTLCreateSystemDefaultDevice();
    if (!dev) return fprintf(stderr, "metal: no device\n"), false;
    commands = [dev newCommandQueue];
    picture_library = library(picture_metal, "picture.metal");
    return picture_library != nil;
}
id<MTLDevice> device() { return dev; }
id<MTLCommandQueue> queue() { return commands; }

id<MTLRenderPipelineState> strip(Kind k)
{
    const auto known = strips.find(k.bits);
    if (known != strips.end()) return known->second;
    MTLRenderPipelineDescriptor *d = [MTLRenderPipelineDescriptor new];
    d.colorAttachments[0].pixelFormat = COLOUR;
    d.depthAttachmentPixelFormat = DEPTH;
    d.rasterSampleCount = std::max(1u, (unsigned)k.samples);
    MTLRenderPipelineColorAttachmentDescriptor *a = d.colorAttachments[0];
    if (k.alpha_only) {
        a.writeMask = MTLColorWriteMaskAlpha;
    } else {
        const MTLBlendFactor one = MTLBlendFactorOne;
        switch (k.blend) {                          // the shader has multiplied the colour by its factor
        case draw::BLEND_ALPHA: blending(a, one, MTLBlendFactorOneMinusSourceAlpha, MTLBlendOperationAdd, false); break;
        case draw::BLEND_ADD: blending(a, one, one, MTLBlendOperationAdd, false); break;
        case draw::BLEND_SUBTRACT: blending(a, one, one, MTLBlendOperationReverseSubtract, false); break;
        case draw::BLEND_ADD_BY_TARGET: blending(a, MTLBlendFactorDestinationAlpha, one, MTLBlendOperationAdd, true); break;
        case draw::BLEND_OVER_BY_TARGET: blending(a, MTLBlendFactorDestinationAlpha, MTLBlendFactorOneMinusDestinationAlpha, MTLBlendOperationAdd, true); break;
        case draw::BLEND_KEEP: a.writeMask = MTLColorWriteMaskAlpha; break;
        }
    }
    id<MTLRenderPipelineState> p = make(picture_library, @"strip_vertex", @"strip_fragment", constants_of(k), d);
    strips[k.bits] = p;
    if (getenv("HP2_NATIVELOG")) fprintf(stderr, "metal: pipeline %zu, kind %08x\n", strips.size(), k.bits);
    return p;
}

id<MTLRenderPipelineState> over(Over which, int samples)
{
    id<MTLRenderPipelineState> __strong &p = overs[which][samples];
    if (p) return p;
    static NSString *const pixels[OVER_COUNT] = {@"fog_fragment", @"fog_fragment", @"grey_fragment", @"blur_fragment", @"restore_fragment", @"restore_fragment", @"occlusion_fragment",
                                                 @"occlusion_over_fragment", @"patch_fragment", @"patch_fragment", @"outline_fragment", @"outline_fragment", @"smaa_edges_fragment", @"smaa_weights_fragment",
                                                 @"smaa_blend_fragment", @"box_fragment", @"fold_fragment", nil};
    MTLRenderPipelineDescriptor *d = [MTLRenderPipelineDescriptor new];
    MTLRenderPipelineColorAttachmentDescriptor *a = d.colorAttachments[0];
    a.pixelFormat = COLOUR;
    d.rasterSampleCount = samples;
    MTLFunctionConstantValues *c = nil;
    NSString *corners = @"whole_vertex";
    id<MTLLibrary> lib = picture_library;
    const MTLBlendFactor one = MTLBlendFactorOne, rest = MTLBlendFactorOneMinusSourceAlpha;
    switch (which) {
    case FOG:
    case BLUR:
    case OCCLUSION_OVER: blending(a, one, rest, MTLBlendOperationAdd, true); break;
    case FOG_DARKEN: blending(a, MTLBlendFactorZero, MTLBlendFactorSourceAlpha, MTLBlendOperationAdd, true); break;
    case PATCH:
    case PATCH_EDGES:
    case OUTLINE:
    case OUTLINE_EDGES: {
        blending(a, one, rest, MTLBlendOperationAdd, true);
        c = [MTLFunctionConstantValues new];
        const bool by_samples = samples > 1, edges = which == PATCH_EDGES || which == OUTLINE_EDGES;
        [c setConstantValue:&by_samples type:MTLDataTypeBool atIndex:12];
        [c setConstantValue:&edges type:MTLDataTypeBool atIndex:13];
        break;
    }
    case RESTORE: d.depthAttachmentPixelFormat = DEPTH; break;
    case OCCLUSION: a.pixelFormat = MTLPixelFormatR8Unorm; break;
    case SMAA_EDGES:
    case SMAA_WEIGHTS:
    case SMAA_BLEND: {
        if (!smaa_library) smaa_library = library(smaa_metal, "smaa.metal");
        lib = smaa_library;
        corners = which == SMAA_EDGES ? @"smaa_edges_vertex" : which == SMAA_WEIGHTS ? @"smaa_weights_vertex" : @"smaa_blend_vertex";
        if (which == SMAA_EDGES) a.pixelFormat = MTLPixelFormatRG8Unorm;
        if (which == SMAA_WEIGHTS) a.pixelFormat = MTLPixelFormatRGBA8Unorm;
        // the reference's HIGH and ULTRA
        const float threshold = ultra_edges ? 0.05f : 0.1f;
        const int steps = ultra_edges ? 32 : 16, diagonal = ultra_edges ? 16 : 8;
        c = [MTLFunctionConstantValues new];
        [c setConstantValue:metrics type:MTLDataTypeFloat4 atIndex:0];
        [c setConstantValue:&threshold type:MTLDataTypeFloat atIndex:1];
        [c setConstantValue:&steps type:MTLDataTypeInt atIndex:2];
        [c setConstantValue:&diagonal type:MTLDataTypeInt atIndex:3];
        break;
    }
    case BOXES: corners = @"box_vertex"; break;
    case FOLD: corners = @"fold_vertex"; break;
    case SHADOW_CASTER:
        corners = @"strip_vertex";
        c = constants_of(Kind());
        a.pixelFormat = MTLPixelFormatInvalid;
        d.depthAttachmentPixelFormat = DEPTH;
        break;
    default: break;
    }
    return p = make(lib, corners, pixels[which], c, d);
}

id<MTLRenderPipelineState> finish(bool scaled, bool graded, bool dithered)
{
    id<MTLRenderPipelineState> __strong &p = finishes[scaled | graded << 1 | dithered << 2];
    if (p) return p;
    MTLRenderPipelineDescriptor *d = [MTLRenderPipelineDescriptor new];
    d.colorAttachments[0].pixelFormat = COLOUR;
    MTLFunctionConstantValues *c = [MTLFunctionConstantValues new];
    [c setConstantValue:&scaled type:MTLDataTypeBool atIndex:20];
    [c setConstantValue:&graded type:MTLDataTypeBool atIndex:21];
    [c setConstantValue:&dithered type:MTLDataTypeBool atIndex:22];
    return p = make(picture_library, @"whole_vertex", @"finish_fragment", c, d);
}

void smaa_size(int w, int h, bool ultra)
{
    if (metrics[2] == (float)w && metrics[3] == (float)h && ultra == ultra_edges) return;
    metrics[0] = 1.0f / w, metrics[1] = 1.0f / h, metrics[2] = (float)w, metrics[3] = (float)h;
    ultra_edges = ultra;
    for (Over o : {SMAA_EDGES, SMAA_WEIGHTS, SMAA_BLEND}) overs[o][1] = nil;
}

id<MTLDepthStencilState> depth_state(bool write, bool test)
{
    id<MTLDepthStencilState> __strong &s = depths[write][test];
    if (!s) {
        MTLDepthStencilDescriptor *d = [MTLDepthStencilDescriptor new];
        d.depthWriteEnabled = write;
        d.depthCompareFunction = test ? MTLCompareFunctionGreaterEqual : MTLCompareFunctionAlways;      // larger is nearer on the GS
        s = [dev newDepthStencilStateWithDescriptor:d];
    }
    return s;
}

id<MTLSamplerState> sampler(unsigned how, int anisotropy)
{
    id<MTLSamplerState> __strong &s = samplers[how | (unsigned)anisotropy << 8];
    if (!s) {
        MTLSamplerDescriptor *d = [MTLSamplerDescriptor new];
        d.sAddressMode = how & 1 ? MTLSamplerAddressModeRepeat : MTLSamplerAddressModeClampToEdge;
        d.tAddressMode = how & 2 ? MTLSamplerAddressModeRepeat : MTLSamplerAddressModeClampToEdge;
        d.magFilter = how & 4 ? MTLSamplerMinMagFilterLinear : MTLSamplerMinMagFilterNearest;
        // the anisotropic filter needs both, whatever the game saved on
        d.minFilter = how & 8 || anisotropy ? MTLSamplerMinMagFilterLinear : MTLSamplerMinMagFilterNearest;
        d.mipFilter = how & 16 || anisotropy ? MTLSamplerMipFilterLinear : MTLSamplerMipFilterNearest;
        d.maxAnisotropy = std::max(anisotropy, 1);
        s = [dev newSamplerStateWithDescriptor:d];
    }
    return s;
}

id<MTLTexture> smaa_area()
{
    if (!area) area = table(areaTexBytes, AREATEX_WIDTH, AREATEX_HEIGHT, 2, MTLPixelFormatRG8Unorm);
    return area;
}
id<MTLTexture> smaa_search()
{
    if (!search) search = table(searchTexBytes, SEARCHTEX_WIDTH, SEARCHTEX_HEIGHT, 1, MTLPixelFormatR8Unorm);
    return search;
}
}   // namespace gpu
