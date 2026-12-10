#include "px/platform_sdl/GpuRenderer2D.hpp"

#include "px/assets/Mipmaps.hpp"
#include "px/core/Log.hpp"
#include "px/render/NormalLighting.hpp"
#include "px/shading/Shader.hpp"

#include "shaders/GpuShaders.inc"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <format>
#include <tuple>
#include <utility>

#if PX_GPU_DXBC
// Direct3D 12's byte code, compiled from the HLSL beside GpuShaders.inc by the
// Windows SDK's fxc while building (engine/platform_sdl/CMakeLists.txt).
namespace px::platform::shaders {
using BYTE = unsigned char;
#include "effects_frag_dxbc.h"
#include "halve_frag_dxbc.h"
#include "material_frag_dxbc.h"
#include "pixelart_frag_dxbc.h"
#include "sprite_frag_dxbc.h"
#include "sprite_vert_dxbc.h"
} // namespace px::platform::shaders
#endif

namespace px::platform {

namespace {

// Said once, the first time each is drawn; the phone checks read these lines
// (docs/lighting.md#on-phones).
void sayShadows() {
    static bool said = false;
    if (said) return;
    said = true;
    log::info("Shadows: drawn (lights with shadows in a picture of their own, added to the light map)");
}

void sayLitLayers() {
    static bool said = false;
    if (said) return;
    said = true;
    log::info("Layers the darkness does not cover: drawn (the lit layers in a picture of their own)");
}

void sayNormals() {
    static bool said = false;
    if (said) return;
    said = true;
    log::info("Normal maps: shaded on the graphics chip");
}

// The shader forms this build carries, best first for each interface.
SDL_GPUShaderFormat ourFormats() {
    SDL_GPUShaderFormat formats = SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_MSL;
#if PX_GPU_DXBC
    formats |= SDL_GPU_SHADERFORMAT_DXBC;
#endif
    return formats;
}

enum class Shader { Vertex, Sprite, PixelArt, Material, Halve, Effects };

template <std::size_t V, std::size_t S, std::size_t P, std::size_t M, std::size_t H, std::size_t E>
std::pair<const unsigned char*, std::size_t> pick(Shader shader, const unsigned char (&vertex)[V],
                                                  const unsigned char (&sprite)[S], const unsigned char (&pixelArt)[P],
                                                  const unsigned char (&material)[M], const unsigned char (&halve)[H],
                                                  const unsigned char (&effects)[E]) {
    switch (shader) {
    case Shader::Vertex: return {vertex, V};
    case Shader::Sprite: return {sprite, S};
    case Shader::PixelArt: return {pixelArt, P};
    case Shader::Material: return {material, M};
    case Shader::Halve: return {halve, H};
    case Shader::Effects: break;
    }
    return {effects, E};
}

SDL_GPUShader* makeShader(SDL_GPUDevice* device, Shader shader) {
    const SDL_GPUShaderFormat formats = SDL_GetGPUShaderFormats(device) & ourFormats();
    const bool vertex = shader == Shader::Vertex;
    SDL_GPUShaderCreateInfo info{};
    info.stage = vertex ? SDL_GPU_SHADERSTAGE_VERTEX : SDL_GPU_SHADERSTAGE_FRAGMENT;
    info.num_samplers = vertex ? 0 : shader == Shader::Effects ? 3 : 1;
    // The vertex shader's drawing area; the pixel-art shader's picture size;
    // the material shader's steps and settings; the halving shader's sizes;
    // the screen effects' pass.
    info.num_uniform_buffers = shader == Shader::Sprite ? 0 : shader == Shader::Material ? 3 : 1;
    if ((formats & SDL_GPU_SHADERFORMAT_SPIRV) != 0) {
        info.format = SDL_GPU_SHADERFORMAT_SPIRV;
        std::tie(info.code, info.code_size) =
            pick(shader, shaders::kSpriteVertSpirv, shaders::kSpriteFragSpirv, shaders::kPixelArtFragSpirv,
                 shaders::kMaterialFragSpirv, shaders::kHalveFragSpirv, shaders::kEffectsFragSpirv);
        info.entrypoint = "main";
#if PX_GPU_DXBC
    } else if ((formats & SDL_GPU_SHADERFORMAT_DXBC) != 0) {
        info.format = SDL_GPU_SHADERFORMAT_DXBC;
        std::tie(info.code, info.code_size) =
            pick(shader, shaders::kSpriteVertDxbc, shaders::kSpriteFragDxbc, shaders::kPixelArtFragDxbc,
                 shaders::kMaterialFragDxbc, shaders::kHalveFragDxbc, shaders::kEffectsFragDxbc);
        info.entrypoint = "main";
#endif
    } else if ((formats & SDL_GPU_SHADERFORMAT_MSL) != 0) {
        info.format = SDL_GPU_SHADERFORMAT_MSL;
        const char* text = vertex                       ? shaders::kSpriteVertMsl
                           : shader == Shader::Sprite   ? shaders::kSpriteFragMsl
                           : shader == Shader::PixelArt ? shaders::kPixelArtFragMsl
                           : shader == Shader::Material ? shaders::kMaterialFragMsl
                           : shader == Shader::Halve    ? shaders::kHalveFragMsl
                                                        : shaders::kEffectsFragMsl;
        info.code = reinterpret_cast<const Uint8*>(text);
        info.code_size = std::strlen(text);
        info.entrypoint = "main0"; // spirv-cross names Metal's entry point so
    } else {
        SDL_SetError("no shaders for this GPU interface");
        return nullptr;
    }
    return SDL_CreateGPUShader(device, &info);
}

SDL_GPUColorTargetBlendState blendState(GpuRenderer2D::Blend blend) {
    // The same as SDL's blend modes (SDL_BLENDMODE_BLEND, _ADD, _MOD, _NONE),
    // so both renderers lay pictures over each other the same way.
    SDL_GPUColorTargetBlendState s{};
    s.color_write_mask =
        SDL_GPU_COLORCOMPONENT_R | SDL_GPU_COLORCOMPONENT_G | SDL_GPU_COLORCOMPONENT_B | SDL_GPU_COLORCOMPONENT_A;
    s.enable_color_write_mask = true;
    s.color_blend_op = SDL_GPU_BLENDOP_ADD;
    s.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
    switch (blend) {
    case GpuRenderer2D::Blend::Blend:
        s.enable_blend = true;
        s.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
        s.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        s.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        s.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        break;
    case GpuRenderer2D::Blend::Add:
        s.enable_blend = true;
        s.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
        s.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        s.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
        s.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        break;
    case GpuRenderer2D::Blend::Mod:
        s.enable_blend = true;
        s.src_color_blendfactor = SDL_GPU_BLENDFACTOR_DST_COLOR;
        s.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
        s.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
        s.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        break;
    case GpuRenderer2D::Blend::Mul:
        s.enable_blend = true;
        s.src_color_blendfactor = SDL_GPU_BLENDFACTOR_DST_COLOR;
        s.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        s.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
        s.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        break;
    case GpuRenderer2D::Blend::None: s.enable_blend = false; break;
    case GpuRenderer2D::Blend::Premultiplied:
        s.enable_blend = true;
        s.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        s.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        s.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        s.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        break;
    }
    return s;
}

constexpr SDL_GPUTextureFormat kFormat = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
constexpr int kGlyphCells = 257; // code points 0 to 255, then one for every other
constexpr int kFirstGlyph = 32;  // the scaled font: ' ' to '~', as SdlRenderer2D's
constexpr int kGlyphCount = 95;
constexpr int kLightSize = 128;

Vec2 rotate(Vec2 p, Vec2 centre, float s, float c) {
    // SDL_RenderTextureRotated's own arithmetic, so rotated sprites land on
    // the same pixels as with the classic renderer.
    const float sx = s * (p.x - centre.x);
    const float sy = s * (p.y - centre.y);
    const float cx = c * (p.x - centre.x);
    const float cy = c * (p.y - centre.y);
    return {(cx - sy) + centre.x, (sx + cy) + centre.y};
}

} // namespace

SDL_GPUDevice* GpuRenderer2D::createDevice(std::string& why) {
    const SDL_GPUShaderFormat formats = ourFormats();
    const SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_SPIRV_BOOLEAN, true);
    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_MSL_BOOLEAN, true);
    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_DXBC_BOOLEAN,
                           (formats & SDL_GPU_SHADERFORMAT_DXBC) != 0);
    // 3D features a 2D renderer never uses, not asked for, so that phones
    // whose graphics chips lack them can run it too (as SDL's own GPU renderer does).
    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_FEATURE_CLIP_DISTANCE_BOOLEAN, false);
    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_FEATURE_DEPTH_CLAMPING_BOOLEAN, false);
    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_FEATURE_INDIRECT_DRAW_FIRST_INSTANCE_BOOLEAN, false);
    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_FEATURE_ANISOTROPY_BOOLEAN, false);
    // The graphics interface's own checks, slow: only when asked (docs/gpu-renderer.md).
    const char* debug = SDL_getenv("PX_GPU_DEBUG");
    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_DEBUGMODE_BOOLEAN, debug != nullptr && debug[0] == '1');
    SDL_GPUDevice* device = SDL_CreateGPUDeviceWithProperties(props);
    SDL_DestroyProperties(props);
    if (device == nullptr) {
        why = std::format("no Vulkan, Direct3D 12 or Metal graphics here that it can use ({})", SDL_GetError());
    }
    return device;
}

std::unique_ptr<GpuRenderer2D> GpuRenderer2D::create(SDL_GPUDevice* device, SDL_Renderer* renderer, bool present,
                                                     std::string& why) {
    std::unique_ptr<GpuRenderer2D> r(new GpuRenderer2D());
    if (!r->init(device, renderer, present, why)) return nullptr;
    return r;
}

bool GpuRenderer2D::init(SDL_GPUDevice* device, SDL_Renderer* renderer, bool present, std::string& why) {
    m_device = device;
    m_renderer = renderer;
    m_present = present;
    m_vertexShader = makeShader(device, Shader::Vertex);
    m_fragmentShader = makeShader(device, Shader::Sprite);
    m_pixelArtShader = makeShader(device, Shader::PixelArt);
    m_materialShader = makeShader(device, Shader::Material);
    m_halveShader = makeShader(device, Shader::Halve);
    m_effectsShader = makeShader(device, Shader::Effects);
    if (m_vertexShader == nullptr || m_fragmentShader == nullptr || m_pixelArtShader == nullptr) {
        why = std::format("shaders: {}", SDL_GetError());
        return false;
    }
    SDL_GPUVertexBufferDescription buffer{};
    buffer.slot = 0;
    buffer.pitch = sizeof(Vertex);
    buffer.input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;
    SDL_GPUVertexAttribute attributes[3]{};
    attributes[0] = {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, 0};
    attributes[1] = {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, 8};
    attributes[2] = {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 16};
    for (std::size_t i = 0; i <= m_pipelines.size() + 1; ++i) {
        // The last two: the shader machine and the smaller copies of its
        // pictures, each writing its pixels as they are.
        const bool halve = i == m_pipelines.size() + 1;
        const bool material = i == m_pipelines.size();
        const auto blend = material || halve ? Blend::None : static_cast<Blend>(i % kBlends);
        SDL_GPUColorTargetDescription target{};
        target.format = kFormat;
        target.blend_state = blendState(blend);
        SDL_GPUGraphicsPipelineCreateInfo info{};
        info.vertex_shader = m_vertexShader;
        info.fragment_shader = halve      ? m_halveShader
                               : material ? m_materialShader
                                          : (i < kBlends ? m_fragmentShader : m_pixelArtShader);
        if (info.fragment_shader == nullptr) {
            log::warn("GPU renderer: shaders (materials) run on the processor: no material shader ({})",
                      SDL_GetError());
            break;
        }
        info.vertex_input_state.vertex_buffer_descriptions = &buffer;
        info.vertex_input_state.num_vertex_buffers = 1;
        info.vertex_input_state.vertex_attributes = attributes;
        info.vertex_input_state.num_vertex_attributes = 3;
        info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        info.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
        info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
        info.rasterizer_state.front_face = SDL_GPU_FRONTFACE_COUNTER_CLOCKWISE;
        info.rasterizer_state.enable_depth_clip = true; // no depth clamping asked for (createDevice)
        info.target_info.color_target_descriptions = &target;
        info.target_info.num_color_targets = 1;
        SDL_GPUGraphicsPipeline* made = SDL_CreateGPUGraphicsPipeline(device, &info);
        if (material || halve) {
            // Without them, shaders run on the processor as in the classic renderer.
            if (made == nullptr) {
                log::warn("GPU renderer: shaders (materials) run on the processor: {}", SDL_GetError());
                break;
            }
            (halve ? m_halvePipeline : m_materialPipeline) = made;
            continue;
        }
        m_pipelines[i] = made;
        if (m_pipelines[i] == nullptr) {
            why = std::format("pipeline: {}", SDL_GetError());
            return false;
        }
    }
    if (m_effectsShader != nullptr) {
        // Screen effects (effects.frag.glsl): each pass writes its pixels as they are.
        SDL_GPUColorTargetDescription target{};
        target.format = kFormat;
        target.blend_state = blendState(Blend::None);
        SDL_GPUGraphicsPipelineCreateInfo info{};
        info.vertex_shader = m_vertexShader;
        info.fragment_shader = m_effectsShader;
        info.vertex_input_state.vertex_buffer_descriptions = &buffer;
        info.vertex_input_state.num_vertex_buffers = 1;
        info.vertex_input_state.vertex_attributes = attributes;
        info.vertex_input_state.num_vertex_attributes = 3;
        info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        info.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
        info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
        info.rasterizer_state.front_face = SDL_GPU_FRONTFACE_COUNTER_CLOCKWISE;
        info.rasterizer_state.enable_depth_clip = true;
        info.target_info.color_target_descriptions = &target;
        info.target_info.num_color_targets = 1;
        m_effectsPipeline = SDL_CreateGPUGraphicsPipeline(device, &info);
    }
    if (m_effectsPipeline == nullptr) log::warn("GPU renderer: no screen effects: {}", SDL_GetError());
    for (const bool nearest : {true, false}) {
        SDL_GPUSamplerCreateInfo info{};
        info.min_filter = nearest ? SDL_GPU_FILTER_NEAREST : SDL_GPU_FILTER_LINEAR;
        info.mag_filter = info.min_filter;
        info.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
        info.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        info.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        info.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        info.max_lod = 1000.0f; // as SDL's renderers set it (the chip may sample differently with 0)
        (nearest ? m_nearest : m_linear) = SDL_CreateGPUSampler(device, &info);
    }
    if (m_nearest == nullptr || m_linear == nullptr) {
        why = std::format("samplers: {}", SDL_GetError());
        return false;
    }
    const std::uint8_t white[4] = {255, 255, 255, 255};
    m_white = makeTexture({1, 1}, false, "white");
    if (m_white == nullptr || !upload(m_white, {1, 1}, white)) {
        why = std::format("textures: {}", SDL_GetError());
        return false;
    }
    m_target = windowTarget();
    return true;
}

GpuRenderer2D::~GpuRenderer2D() {
    if (m_device == nullptr) return;
    flush();
    SDL_WaitForGPUIdle(m_device);
    for (Texture& t : m_textures) {
        if (t.wrapper != nullptr) SDL_DestroyTexture(t.wrapper);
        if (t.gpu != nullptr) SDL_ReleaseGPUTexture(m_device, t.gpu);
        for (SDL_GPUTexture* level : t.levels)
            SDL_ReleaseGPUTexture(m_device, level);
    }
    if (m_frameWrapper != nullptr) SDL_DestroyTexture(m_frameWrapper);
    for (SDL_GPUTexture* t : {m_frame, m_white, m_glyphs, m_lightMap, m_lightTexture, m_lightCells, m_normals}) {
        if (t != nullptr) SDL_ReleaseGPUTexture(m_device, t);
    }
    for (SDL_GPUTexture* t : m_releaseAfterFlush)
        SDL_ReleaseGPUTexture(m_device, t);
    if (m_vertexBuffer != nullptr) SDL_ReleaseGPUBuffer(m_device, m_vertexBuffer);
    if (m_indexBuffer != nullptr) SDL_ReleaseGPUBuffer(m_device, m_indexBuffer);
    for (SDL_GPUGraphicsPipeline* p : m_pipelines) {
        if (p != nullptr) SDL_ReleaseGPUGraphicsPipeline(m_device, p);
    }
    if (m_materialPipeline != nullptr) SDL_ReleaseGPUGraphicsPipeline(m_device, m_materialPipeline);
    if (m_materialShader != nullptr) SDL_ReleaseGPUShader(m_device, m_materialShader);
    if (m_halvePipeline != nullptr) SDL_ReleaseGPUGraphicsPipeline(m_device, m_halvePipeline);
    if (m_halveShader != nullptr) SDL_ReleaseGPUShader(m_device, m_halveShader);
    if (m_effectsPipeline != nullptr) SDL_ReleaseGPUGraphicsPipeline(m_device, m_effectsPipeline);
    if (m_effectsShader != nullptr) SDL_ReleaseGPUShader(m_device, m_effectsShader);
    for (const PooledTexture& p : m_effectPool)
        SDL_ReleaseGPUTexture(m_device, p.gpu);
    if (m_nearest != nullptr) SDL_ReleaseGPUSampler(m_device, m_nearest);
    if (m_linear != nullptr) SDL_ReleaseGPUSampler(m_device, m_linear);
    if (m_vertexShader != nullptr) SDL_ReleaseGPUShader(m_device, m_vertexShader);
    if (m_fragmentShader != nullptr) SDL_ReleaseGPUShader(m_device, m_fragmentShader);
    if (m_pixelArtShader != nullptr) SDL_ReleaseGPUShader(m_device, m_pixelArtShader);
}

std::string GpuRenderer2D::driver() const {
    const char* name = SDL_GetGPUDeviceDriver(m_device);
    return name != nullptr ? name : "?";
}

std::string GpuRenderer2D::name() const {
    std::string text = std::format("GPU ({}", driver());
    const SDL_PropertiesID props = SDL_GetGPUDeviceProperties(m_device);
    if (const char* device = SDL_GetStringProperty(props, SDL_PROP_GPU_DEVICE_NAME_STRING, nullptr)) {
        text += std::format(", {}", device);
    }
    text += m_present ? ")" : ", off the screen)";
    return text;
}

SDL_GPUTexture* GpuRenderer2D::makeTexture(Vec2i size, bool target, const char* label) {
    SDL_GPUTextureCreateInfo info{};
    info.type = SDL_GPU_TEXTURETYPE_2D;
    info.format = kFormat;
    info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | (target ? SDL_GPU_TEXTUREUSAGE_COLOR_TARGET : 0);
    info.width = static_cast<Uint32>(std::max(1, size.x));
    info.height = static_cast<Uint32>(std::max(1, size.y));
    info.layer_count_or_depth = 1;
    info.num_levels = 1;
    info.sample_count = SDL_GPU_SAMPLECOUNT_1;
    info.props = SDL_CreateProperties();
    SDL_SetStringProperty(info.props, SDL_PROP_GPU_TEXTURE_CREATE_NAME_STRING, label);
    SDL_GPUTexture* texture = SDL_CreateGPUTexture(m_device, &info);
    SDL_DestroyProperties(info.props);
    if (texture == nullptr) log::error("GPU texture {}x{} ({}) failed: {}", size.x, size.y, label, SDL_GetError());
    return texture;
}

bool GpuRenderer2D::upload(SDL_GPUTexture* texture, Vec2i size, const std::uint8_t* rgba) {
    const auto bytes = static_cast<Uint32>(size.x * size.y * 4);
    SDL_GPUTransferBufferCreateInfo info{};
    info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    info.size = bytes;
    SDL_GPUTransferBuffer* transfer = SDL_CreateGPUTransferBuffer(m_device, &info);
    if (transfer == nullptr) return false;
    void* mapped = SDL_MapGPUTransferBuffer(m_device, transfer, false);
    if (mapped == nullptr) {
        SDL_ReleaseGPUTransferBuffer(m_device, transfer);
        return false;
    }
    std::memcpy(mapped, rgba, bytes);
    SDL_UnmapGPUTransferBuffer(m_device, transfer);
    // Its own command buffer, sent now: it reaches the GPU before the frame
    // that draws the texture.
    SDL_GPUCommandBuffer* commands = SDL_AcquireGPUCommandBuffer(m_device);
    if (commands == nullptr) {
        SDL_ReleaseGPUTransferBuffer(m_device, transfer);
        return false;
    }
    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(commands);
    SDL_GPUTextureTransferInfo source{};
    source.transfer_buffer = transfer;
    source.pixels_per_row = static_cast<Uint32>(size.x);
    source.rows_per_layer = static_cast<Uint32>(size.y);
    SDL_GPUTextureRegion region{};
    region.texture = texture;
    region.w = static_cast<Uint32>(size.x);
    region.h = static_cast<Uint32>(size.y);
    region.d = 1;
    SDL_UploadToGPUTexture(copy, &source, &region, false);
    SDL_EndGPUCopyPass(copy);
    const bool sent = SDL_SubmitGPUCommandBuffer(commands);
    SDL_ReleaseGPUTransferBuffer(m_device, transfer); // SDL frees it once the GPU is done
    return sent;
}

render::TextureHandle GpuRenderer2D::store(const Texture& texture) {
    for (std::size_t i = 0; i < m_textures.size(); ++i) {
        if (m_textures[i].gpu == nullptr) {
            m_textures[i] = texture;
            return static_cast<render::TextureHandle>(i + 1);
        }
    }
    m_textures.push_back(texture);
    return static_cast<render::TextureHandle>(m_textures.size());
}

const GpuRenderer2D::Texture* GpuRenderer2D::lookup(render::TextureHandle texture) const {
    if (texture == render::kNoTexture || texture > m_textures.size()) return nullptr;
    const Texture& t = m_textures[texture - 1];
    return t.gpu != nullptr ? &t : nullptr;
}

render::TextureHandle GpuRenderer2D::createTexture(const assets::Image& image, assets::TextureFilter filter) {
    if (image.width <= 0 || image.height <= 0 ||
        image.pixels.size() < static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height) * 4) {
        log::error("GPU texture: an empty or broken picture ({}x{})", image.width, image.height);
        return render::kNoTexture;
    }
    const Vec2i size{image.width, image.height};
    SDL_GPUTexture* gpu = makeTexture(size, false, "picture");
    if (gpu == nullptr) return render::kNoTexture;
    if (!upload(gpu, size, image.pixels.data())) {
        log::error("GPU texture upload ({}x{}) failed: {}", size.x, size.y, SDL_GetError());
        SDL_ReleaseGPUTexture(m_device, gpu);
        return render::kNoTexture;
    }
    Texture t;
    t.gpu = gpu;
    t.size = size;
    t.nearest = filter == assets::TextureFilter::Nearest;
    // Smooth pictures get their smaller copies (mipmaps), made like the classic renderer's.
    if (!t.nearest) {
        for (const assets::Image& level : assets::makeMipLevels(image)) {
            const Vec2i levelSize{level.width, level.height};
            SDL_GPUTexture* copy = makeTexture(levelSize, false, "picture (smaller copy)");
            if (copy == nullptr) break; // drawn from the copies made so far
            if (!upload(copy, levelSize, level.pixels.data())) {
                log::error("GPU texture upload ({}x{}) failed: {}", levelSize.x, levelSize.y, SDL_GetError());
                SDL_ReleaseGPUTexture(m_device, copy);
                break;
            }
            t.levels.push_back(copy);
            t.levelSizes.push_back(levelSize);
        }
    }
    return store(t);
}

render::TextureHandle GpuRenderer2D::createMaterialTexture(Vec2i size, assets::TextureFilter filter) {
    // A shader's picture (docs/shaders.md): drawn into by the material shader,
    // then drawn like any picture. A smooth one has its smaller copies
    // (mipmaps) too, made from it each time, as the classic renderer makes them.
    const Vec2i real{std::max(1, size.x), std::max(1, size.y)};
    SDL_GPUTexture* gpu = makeTexture(real, true, "material");
    if (gpu == nullptr) return render::kNoTexture;
    Texture t;
    t.gpu = gpu;
    t.size = real;
    t.nearest = filter == assets::TextureFilter::Nearest;
    t.material = true;
    if (!t.nearest) {
        for (const Vec2i levelSize : assets::mipLevelSizes(real)) {
            SDL_GPUTexture* copy = makeTexture(levelSize, true, "material (smaller copy)");
            if (copy == nullptr) break; // drawn from the copies made so far
            t.levels.push_back(copy);
            t.levelSizes.push_back(levelSize);
        }
    }
    return store(t);
}

void GpuRenderer2D::updateTexture(render::TextureHandle texture, const assets::Image& image) {
    const Texture* t = lookup(texture);
    if (t == nullptr || t->size != Vec2i{image.width, image.height} ||
        image.pixels.size() < static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height) * 4) {
        return;
    }
    // Drawing already recorded with the old pixels is sent first.
    if (m_drawnMaterials.contains(t->gpu)) flush();
    if (!upload(t->gpu, t->size, image.pixels.data())) {
        log::error("GPU texture update ({}x{}) failed: {}", image.width, image.height, SDL_GetError());
    }
    if (t->levels.empty()) return;
    const std::vector<assets::Image> copies = assets::makeMipLevels(image, static_cast<int>(t->levels.size()) + 1);
    for (std::size_t i = 0; i < t->levels.size() && i < copies.size(); ++i) {
        upload(t->levels[i], t->levelSizes[i], copies[i].pixels.data());
    }
}

std::unique_ptr<GpuRenderer2D::MaterialUniforms> GpuRenderer2D::materialUniforms(const shading::Program& program,
                                                                                 const shading::BakeSettings& s,
                                                                                 Vec2i sourceSize) const {
    auto u = std::make_unique<MaterialUniforms>();
    std::memset(u.get(), 0, sizeof(MaterialUniforms));
    for (std::size_t i = 0; i < program.code.size(); ++i) {
        for (std::size_t j = 0; j < 4; ++j)
            u->code[i][j] = program.code[i][j];
    }
    for (std::size_t i = 0; i < program.constants.size(); ++i) {
        for (std::size_t j = 0; j < 4; ++j)
            u->constants[i][j] = program.constants[i][j];
    }
    for (std::size_t i = 0; i < 8; ++i) {
        for (std::size_t j = 0; j < 4; ++j)
            u->params[i][j] = s.params[i * 4 + j];
    }
    u->frame[0] = static_cast<float>(s.frame.x);
    u->frame[1] = static_cast<float>(s.frame.y);
    u->frame[2] = static_cast<float>(s.frame.w);
    u->frame[3] = static_cast<float>(s.frame.h);
    u->info[0] = s.time;
    u->info[1] = static_cast<float>(program.margin);
    u->info[2] = static_cast<float>(program.code.size());
    // 4: the normal maps' shading program, which the shader runs by a path
    // of its own (the same steps, without reading them one by one).
    const bool normalShade = &program == render::normalShadeProgram().get();
    u->info[3] = static_cast<float>((s.smooth ? 1 : 0) | (s.premultiply ? 2 : 0) | (normalShade ? 4 : 0));
    // As the processor works them out (shading::bake): 1 / size in floats.
    u->extent[0] = 1.0f / static_cast<float>(s.frame.w);
    u->extent[1] = 1.0f / static_cast<float>(s.frame.h);
    u->extent[2] = static_cast<float>(sourceSize.x);
    u->extent[3] = static_cast<float>(sourceSize.y);

    return u;
}

void GpuRenderer2D::bakeMaterial(const render::MaterialBake& bake) {
    if (!bakesOnGpu()) {
        render::IRenderer2D::bakeMaterial(bake); // on the processor (needs the picture's pixels)
        return;
    }
    const Texture* target = lookup(bake.target);
    const Texture* source = lookup(bake.source);
    if (target == nullptr || source == nullptr || !target->material || bake.program == nullptr) return;
    const shading::Program& program = *bake.program;
    const shading::BakeSettings& s = bake.settings;
    if (program.code.size() > 256 || program.constants.size() > 64 || s.frame.w <= 0 || s.frame.h <= 0) return;
    auto u = materialUniforms(program, s, source->size);
    Bake b;
    b.target = target->gpu;
    b.size = target->size;
    b.source = source->gpu;
    b.uniforms = std::move(u);
    // One quad over the whole texture; its picture coordinates are the
    // texture's own pixels, so each pixel knows which one it is.
    b.firstQuad = static_cast<std::uint32_t>(m_vertices.size() / 4);
    const float w = static_cast<float>(target->size.x);
    const float h = static_cast<float>(target->size.y);
    m_vertices.push_back({0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f});
    m_vertices.push_back({w, 0.0f, w, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f});
    m_vertices.push_back({w, h, w, h, 1.0f, 1.0f, 1.0f, 1.0f});
    m_vertices.push_back({0.0f, h, 0.0f, h, 1.0f, 1.0f, 1.0f, 1.0f});
    // And one over each smaller copy, in its own pixels.
    b.levels = target->levels;
    b.levelSizes = target->levelSizes;
    for (const Vec2i levelSize : target->levelSizes) {
        const float lw = static_cast<float>(levelSize.x);
        const float lh = static_cast<float>(levelSize.y);
        m_vertices.push_back({0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f});
        m_vertices.push_back({lw, 0.0f, lw, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f});
        m_vertices.push_back({lw, lh, lw, lh, 1.0f, 1.0f, 1.0f, 1.0f});
        m_vertices.push_back({0.0f, lh, 0.0f, lh, 1.0f, 1.0f, 1.0f, 1.0f});
    }
    const int index = static_cast<int>(m_bakes.size());
    const bool drawnAlready = m_drawnMaterials.contains(target->gpu);
    m_bakes.push_back(std::move(b));
    if (!drawnAlready) {
        // Nothing drawn so far this frame uses the texture: made before all
        // of it, so the frame's drawing stays in one pass (phones' graphics
        // chips are slow to stop and start one).
        m_bakesFirst.push_back(index);
        return;
    }
    // Drawing before this used the old picture: made here, in order.
    Pass pass;
    pass.target = target->gpu;
    pass.size = target->size;
    pass.bake = index;
    m_passes.push_back(std::move(pass));
}

void GpuRenderer2D::runBake(SDL_GPUCommandBuffer* commands, const Bake& bake) {
    SDL_GPUColorTargetInfo target{};
    target.texture = bake.target;
    target.load_op = SDL_GPU_LOADOP_CLEAR;
    target.store_op = SDL_GPU_STOREOP_STORE;
    target.clear_color = {0.0f, 0.0f, 0.0f, 0.0f};
    SDL_GPURenderPass* render = SDL_BeginGPURenderPass(commands, &target, 1, nullptr);
    if (render == nullptr) return;
    const SDL_GPUBufferBinding vertices{m_vertexBuffer, 0};
    SDL_BindGPUVertexBuffers(render, 0, &vertices, 1);
    const SDL_GPUBufferBinding indices{m_indexBuffer, 0};
    SDL_BindGPUIndexBuffer(render, &indices, SDL_GPU_INDEXELEMENTSIZE_32BIT);
    SDL_BindGPUGraphicsPipeline(render, m_materialPipeline);
    const SDL_GPUViewport viewport{0.0f, 0.0f, static_cast<float>(bake.size.x), static_cast<float>(bake.size.y),
                                   0.0f, 1.0f};
    SDL_SetGPUViewport(render, &viewport);
    const SDL_Rect scissor{0, 0, bake.size.x, bake.size.y};
    SDL_SetGPUScissor(render, &scissor);
    const float transform[4] = {2.0f / static_cast<float>(std::max(1, bake.size.x)),
                                -2.0f / static_cast<float>(std::max(1, bake.size.y)), -1.0f, 1.0f};
    SDL_PushGPUVertexUniformData(commands, 0, transform, sizeof(transform));
    static_assert(sizeof(MaterialUniforms::code) == 4096, "the steps fill one block");
    SDL_PushGPUFragmentUniformData(commands, 0, bake.uniforms->code, sizeof(MaterialUniforms::code));
    SDL_PushGPUFragmentUniformData(commands, 1, bake.uniforms->constants,
                                   sizeof(MaterialUniforms) - sizeof(MaterialUniforms::code));
    // Each byte as the processor reads it (material.frag.glsl's Bytes block).
    static const std::array<float, 256> kByteValues = [] {
        std::array<float, 256> values{};
        for (int b = 0; b < 256; ++b)
            values[static_cast<std::size_t>(b)] = static_cast<float>(b) / 255.0f;
        return values;
    }();
    SDL_PushGPUFragmentUniformData(commands, 2, kByteValues.data(), sizeof(kByteValues));
    const SDL_GPUTextureSamplerBinding picture{bake.source, m_nearest};
    SDL_BindGPUFragmentSamplers(render, 0, &picture, 1);
    SDL_DrawGPUIndexedPrimitives(render, 6, 1, bake.firstQuad * 6, 0, 0);
    ++m_drawCalls;
    SDL_EndGPURenderPass(render);

    // The smaller copies, each from the one before (halve.frag.glsl).
    SDL_GPUTexture* larger = bake.target;
    Vec2i largerSize = bake.size;
    for (std::size_t i = 0; i < bake.levels.size(); ++i) {
        const Vec2i size = bake.levelSizes[i];
        SDL_GPUColorTargetInfo level{};
        level.texture = bake.levels[i];
        level.load_op = SDL_GPU_LOADOP_CLEAR;
        level.store_op = SDL_GPU_STOREOP_STORE;
        level.clear_color = {0.0f, 0.0f, 0.0f, 0.0f};
        SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(commands, &level, 1, nullptr);
        if (pass == nullptr) return;
        SDL_BindGPUVertexBuffers(pass, 0, &vertices, 1);
        SDL_BindGPUIndexBuffer(pass, &indices, SDL_GPU_INDEXELEMENTSIZE_32BIT);
        SDL_BindGPUGraphicsPipeline(pass, m_halvePipeline);
        const SDL_GPUViewport levelView{0.0f, 0.0f, static_cast<float>(size.x), static_cast<float>(size.y), 0.0f, 1.0f};
        SDL_SetGPUViewport(pass, &levelView);
        const SDL_Rect levelScissor{0, 0, size.x, size.y};
        SDL_SetGPUScissor(pass, &levelScissor);
        const float levelTransform[4] = {2.0f / static_cast<float>(size.x), -2.0f / static_cast<float>(size.y), -1.0f,
                                         1.0f};
        SDL_PushGPUVertexUniformData(commands, 0, levelTransform, sizeof(levelTransform));
        const std::int32_t sizes[4] = {largerSize.x, largerSize.y, size.x, size.y};
        SDL_PushGPUFragmentUniformData(commands, 0, sizes, sizeof(sizes));
        const SDL_GPUTextureSamplerBinding from{larger, m_nearest};
        SDL_BindGPUFragmentSamplers(pass, 0, &from, 1);
        SDL_DrawGPUIndexedPrimitives(pass, 6, 1, (bake.firstQuad + 1 + static_cast<std::uint32_t>(i)) * 6, 0, 0);
        ++m_drawCalls;
        SDL_EndGPURenderPass(pass);
        larger = bake.levels[i];
        largerSize = size;
    }
}

render::TextureHandle GpuRenderer2D::createRenderTarget(Vec2i size) {
    const Vec2i real{std::max(1, size.x), std::max(1, size.y)};
    SDL_GPUTexture* gpu = makeTexture(real, true, "render target");
    if (gpu == nullptr) return render::kNoTexture;
    Texture t;
    t.gpu = gpu;
    t.size = real;
    t.nearest = true;
    t.target = true;
    return store(t);
}

void GpuRenderer2D::releaseLater(SDL_GPUTexture* texture) {
    // Drawing already recorded may still use it: let go after the next flush.
    if (texture != nullptr) m_releaseAfterFlush.push_back(texture);
}

void GpuRenderer2D::destroyTexture(render::TextureHandle texture) {
    if (lookup(texture) == nullptr) return;
    Texture& t = m_textures[texture - 1];
    if (t.wrapper != nullptr) SDL_DestroyTexture(t.wrapper);
    releaseLater(t.gpu);
    for (SDL_GPUTexture* level : t.levels)
        releaseLater(level);
    if (m_targetHandle == texture) setRenderTarget(render::kNoTexture);
    t = Texture{};
}

Vec2i GpuRenderer2D::textureSize(render::TextureHandle texture) const {
    const Texture* t = lookup(texture);
    return t != nullptr ? t->size : Vec2i{};
}

SDL_Texture* GpuRenderer2D::sdlTexture(render::TextureHandle texture) {
    if (lookup(texture) == nullptr) return nullptr;
    Texture& t = m_textures[texture - 1];
    if (t.wrapper == nullptr) {
        // The same GPU texture as an SDL texture, so Dear ImGui (which draws
        // with the SDL renderer on this device) can show it.
        const SDL_PropertiesID props = SDL_CreateProperties();
        SDL_SetPointerProperty(props, SDL_PROP_TEXTURE_CREATE_GPU_TEXTURE_POINTER, t.gpu);
        SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_FORMAT_NUMBER, SDL_PIXELFORMAT_RGBA32);
        SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_ACCESS_NUMBER, SDL_TEXTUREACCESS_STATIC);
        SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_WIDTH_NUMBER, t.size.x);
        SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_HEIGHT_NUMBER, t.size.y);
        t.wrapper = m_present ? SDL_CreateTextureWithProperties(m_renderer, props) : nullptr;
        SDL_DestroyProperties(props);
        if (t.wrapper != nullptr) {
            SDL_SetTextureBlendMode(t.wrapper, SDL_BLENDMODE_BLEND);
            SDL_SetTextureScaleMode(t.wrapper, t.nearest ? SDL_SCALEMODE_NEAREST : SDL_SCALEMODE_LINEAR);
        }
    }
    return t.wrapper;
}

GpuRenderer2D::Target GpuRenderer2D::windowTarget() {
    // The window's frame, as big as the window in its pixels.
    int w = 0;
    int h = 0;
    if (!SDL_GetRenderOutputSize(m_renderer, &w, &h) || w <= 0 || h <= 0) {
        w = std::max(1, m_frameSize.x);
        h = std::max(1, m_frameSize.y);
    }
    if (m_frame == nullptr || m_frameSize != Vec2i{w, h}) {
        releaseLater(m_frame);
        if (m_frameWrapper != nullptr) SDL_DestroyTexture(m_frameWrapper);
        m_frameWrapper = nullptr;
        m_frame = makeTexture({w, h}, true, "frame");
        m_frameSize = {w, h};
    }
    Target t;
    t.gpu = m_frame;
    t.size = m_frameSize;
    t.window = true;
    // The scale and game area SdlPlatform gave the SDL renderer, worked out to
    // pixels the way SDL does it (UpdatePixelViewport in SDL_render.c).
    float sx = 1.0f;
    float sy = 1.0f;
    SDL_GetRenderScale(m_renderer, &sx, &sy);
    SDL_Rect viewport{0, 0, static_cast<int>(std::lround(static_cast<float>(w) / sx)),
                      static_cast<int>(std::lround(static_cast<float>(h) / sy))};
    SDL_Rect pixels{0, 0, w, h};
    if (SDL_RenderViewportSet(m_renderer) && SDL_GetRenderViewport(m_renderer, &viewport)) {
        pixels.x = static_cast<int>(std::floor(static_cast<float>(viewport.x) * sx));
        pixels.y = static_cast<int>(std::floor(static_cast<float>(viewport.y) * sy));
        pixels.w = static_cast<int>(std::ceil(static_cast<float>(viewport.w) * sx));
        pixels.h = static_cast<int>(std::ceil(static_cast<float>(viewport.h) * sy));
    }
    t.scale = {sx, sy};
    t.view = {static_cast<float>(viewport.w), static_cast<float>(viewport.h)};
    t.area = {pixels.x, pixels.y, pixels.w, pixels.h};
    const SDL_Rect whole{0, 0, w, h};
    SDL_Rect clip{};
    if (SDL_GetRectIntersection(&pixels, &whole, &clip)) t.clip = {clip.x, clip.y, clip.w, clip.h};
    t.whole = t.clip;
    return t;
}

void GpuRenderer2D::useTarget(const Target& target) {
    m_target = target;
    if (!m_passes.empty() && m_passes.back().target == target.gpu) return;
    Pass pass;
    pass.target = target.gpu;
    pass.size = target.size;
    m_passes.push_back(std::move(pass));
}

bool GpuRenderer2D::setRenderTarget(render::TextureHandle target) {
    if (target == render::kNoTexture) {
        const bool fromTexture = m_targetHandle != render::kNoTexture;
        m_targetHandle = render::kNoTexture;
        useTarget(windowTarget());
        // A texture drawn into is then shown by Dear ImGui: send its drawing first.
        if (fromTexture) flush();
        return true;
    }
    const Texture* t = lookup(target);
    if (t == nullptr || !t->target) return false;
    Target next;
    next.gpu = t->gpu;
    next.size = t->size;
    next.clip = {0, 0, t->size.x, t->size.y};
    next.area = next.clip;
    next.whole = next.clip;
    m_targetHandle = target;
    useTarget(next);
    return true;
}

void GpuRenderer2D::clear(Color color) {
    // A clear starts a new pass on the same texture: whatever was drawn on it
    // before the clear is no longer needed.
    if (!m_passes.empty() && m_passes.back().target == m_target.gpu && m_passes.back().draws.empty()) {
        m_passes.back().clear = color;
        return;
    }
    Pass pass;
    pass.target = m_target.gpu;
    pass.size = m_target.size;
    pass.clear = color;
    m_passes.push_back(std::move(pass));
}

void GpuRenderer2D::beginFrame(Color c) {
    // Effects begun and never ended (a bug elsewhere) do not carry over.
    while (!m_effectStack.empty()) {
        m_target = m_effectStack.front().previous;
        m_effectStack.clear();
    }
    if (!m_litStack.empty()) {
        m_target = m_litStack.front().previous;
        m_litStack.clear();
    }
    m_lightsKept = false;
    if (m_targetHandle == render::kNoTexture) {
        m_target = windowTarget();
        const PixelRect& clip = m_target.clip;
        if (clip.x == 0 && clip.y == 0 && clip.w == m_target.size.x && clip.h == m_target.size.y) {
            clear(c);
            return;
        }
        // Like the classic renderer: black borders around the game, and the
        // game's own background colour only in its area.
        clear(Color{0, 0, 0, 255});
        rect({0.0f, 0.0f, m_target.view.x, m_target.view.y}, c, Blend::Blend);
        return;
    }
    clear(c);
}

void GpuRenderer2D::quad(SDL_GPUTexture* texture, Sampling sampling, Blend blend, const std::array<Vec2, 4>& corners,
                         const std::array<Vec2, 4>& uvs, Color color, Vec2i size) {
    quad(texture, sampling, blend, corners, uvs, std::array<Color, 4>{color, color, color, color}, size);
}

void GpuRenderer2D::quad(SDL_GPUTexture* texture, Sampling sampling, Blend blend, const std::array<Vec2, 4>& corners,
                         const std::array<Vec2, 4>& uvs, const std::array<Color, 4>& colors, Vec2i size) {
    if (texture == nullptr || m_target.gpu == nullptr || m_target.clip.w <= 0 || m_target.clip.h <= 0) return;
    if (m_passes.empty() || m_passes.back().target != m_target.gpu) useTarget(m_target);
    Pass& pass = m_passes.back();
    const auto quadIndex = static_cast<std::uint32_t>(m_vertices.size() / 4);
    for (int i = 0; i < 4; ++i) {
        const Vec2 p = corners[static_cast<std::size_t>(i)];
        const Vec2 uv = uvs[static_cast<std::size_t>(i)];
        const Color color = colors[static_cast<std::size_t>(i)];
        // Colours as SDL works them out (c / 255 in floats), not as 8-bit
        // numbers the graphics chip divides: its division can be a hair off,
        // enough to change a pixel's colour by one step.
        m_vertices.push_back({p.x * m_target.scale.x, p.y * m_target.scale.y, uv.x, uv.y,
                              static_cast<float>(color.r) / 255.0f, static_cast<float>(color.g) / 255.0f,
                              static_cast<float>(color.b) / 255.0f, static_cast<float>(color.a) / 255.0f});
    }
    if (!pass.draws.empty()) {
        Draw& last = pass.draws.back();
        if (last.texture == texture && last.sampling == sampling && last.blend == blend && last.clip == m_target.clip &&
            last.area == m_target.area && last.firstQuad + last.quads == quadIndex) {
            ++last.quads;
            return;
        }
    }
    Draw d;
    d.texture = texture;
    d.sampling = sampling;
    d.size = size;
    d.blend = blend;
    d.clip = m_target.clip;
    d.area = m_target.area;
    d.firstQuad = quadIndex;
    d.quads = 1;
    pass.draws.push_back(d);
}

void GpuRenderer2D::rect(const Rect& r, Color color, Blend blend) {
    if (r.w <= 0.0f || r.h <= 0.0f) return;
    const std::array<Vec2, 4> corners{Vec2{r.x, r.y}, Vec2{r.x + r.w, r.y}, Vec2{r.x + r.w, r.y + r.h},
                                      Vec2{r.x, r.y + r.h}};
    const std::array<Vec2, 4> uvs{Vec2{0.0f, 0.0f}, Vec2{1.0f, 0.0f}, Vec2{1.0f, 1.0f}, Vec2{0.0f, 1.0f}};
    quad(m_white, Sampling::Nearest, blend, corners, uvs, color);
}

void GpuRenderer2D::drawSprite(const render::SpriteDraw& draw) {
    const Texture* t = lookup(draw.texture);
    if (t == nullptr) return;
    SDL_GPUTexture* gpu = t->gpu;
    Vec2i size = t->size;
    Rect source = draw.source;
    if (!t->levels.empty()) {
        // Drawn much smaller than it is: from the copy nearest its size on
        // the screen (the same choice as the classic renderer's).
        const int level =
            assets::mipLevelFor(source, size, draw.dest, m_target.scale, static_cast<int>(t->levels.size()));
        if (level > 0) {
            gpu = t->levels[static_cast<std::size_t>(level - 1)];
            const Vec2i levelSize = t->levelSizes[static_cast<std::size_t>(level - 1)];
            source = assets::mipSource(source, size, levelSize);
            size = levelSize;
        }
    }
    // The part of the picture, kept inside it (as SDL_RenderTexture does).
    Rect src{0.0f, 0.0f, static_cast<float>(size.x), static_cast<float>(size.y)};
    if (!source.empty()) {
        const float x0 = std::max(source.x, 0.0f);
        const float y0 = std::max(source.y, 0.0f);
        const float x1 = std::min(source.x + source.w, src.w);
        const float y1 = std::min(source.y + source.h, src.h);
        if (x1 <= x0 || y1 <= y0) return;
        src = {x0, y0, x1 - x0, y1 - y0};
    }
    const Rect& d = draw.dest;
    const float tw = static_cast<float>(size.x);
    const float th = static_cast<float>(size.y);
    const float u0 = src.x / tw;
    const float v0 = src.y / th;
    const float u1 = (src.x + src.w) / tw;
    const float v1 = (src.y + src.h) / th;
    const std::array<Vec2, 4> uvs{Vec2{u0, v0}, Vec2{u1, v0}, Vec2{u1, v1}, Vec2{u0, v1}};
    const Blend blend = draw.blend == render::BlendMode::Add        ? Blend::Add
                        : draw.blend == render::BlendMode::Multiply ? Blend::Mul
                                                                    : Blend::Blend;
    if (t->material) m_drawnMaterials.insert(t->gpu);
    // Pixel art drawn between screen pixels, turned or scaled: SDL's pixel-art
    // mode, as the classic renderer does it (SdlRenderer2D::drawSprite).
    const Sampling sampling = !t->nearest         ? Sampling::Linear
                              : draw.smoothPixels ? Sampling::PixelArt
                                                  : Sampling::Nearest;
    // SDL_RenderTextureRotated treats whole turns without flips as no turn.
    const double turns = static_cast<double>(draw.rotation) / 360.0;
    if (!draw.flipX && !draw.flipY && static_cast<double>(static_cast<int>(turns)) == turns) {
        const std::array<Vec2, 4> corners{Vec2{d.x, d.y}, Vec2{d.x + d.w, d.y}, Vec2{d.x + d.w, d.y + d.h},
                                          Vec2{d.x, d.y + d.h}};
        quad(gpu, sampling, blend, corners, uvs, draw.tint, size);
        return;
    }
    const float minx = draw.flipX ? d.x + d.w : d.x;
    const float maxx = draw.flipX ? d.x : d.x + d.w;
    const float miny = draw.flipY ? d.y + d.h : d.y;
    const float maxy = draw.flipY ? d.y : d.y + d.h;
    const Vec2 centre{d.w * draw.pivot.x + d.x, d.h * draw.pivot.y + d.y};
    const auto radians = static_cast<float>((3.14159265358979323846 * static_cast<double>(draw.rotation)) / 180.0);
    const float s = std::sin(radians);
    const float c = std::cos(radians);
    const std::array<Vec2, 4> corners{rotate({minx, miny}, centre, s, c), rotate({maxx, miny}, centre, s, c),
                                      rotate({maxx, maxy}, centre, s, c), rotate({minx, maxy}, centre, s, c)};
    quad(gpu, sampling, blend, corners, uvs, draw.tint, size);
}

void GpuRenderer2D::fillRect(const Rect& r, Color color) { rect(r, color, Blend::Blend); }

void GpuRenderer2D::fillRectAdditive(const Rect& r, Color color) { rect(r, color, Blend::Add); }

void GpuRenderer2D::drawRect(const Rect& r, Color color) {
    // A one-pixel outline, each pixel covered once (SDL_RenderRect's lines:
    // top, right, bottom, left, none drawing its last point).
    if (r.w <= 0.0f || r.h <= 0.0f) return;
    if (r.w <= 1.0f || r.h <= 1.0f) {
        rect(r, color, Blend::Blend);
        return;
    }
    rect({r.x, r.y, r.w - 1.0f, 1.0f}, color, Blend::Blend);
    rect({r.x + r.w - 1.0f, r.y, 1.0f, r.h - 1.0f}, color, Blend::Blend);
    rect({r.x + 1.0f, r.y + r.h - 1.0f, r.w - 1.0f, 1.0f}, color, Blend::Blend);
    rect({r.x, r.y + 1.0f, 1.0f, r.h - 1.0f}, color, Blend::Blend);
}

bool GpuRenderer2D::makeGlyphs() {
    if (m_glyphs != nullptr) return true;
    if (m_glyphsBroken) return false;
    // SDL keeps its debug font to itself: draw every letter with SDL's own
    // software renderer into a picture, and use that.
    constexpr int kWidth = kGlyphCells * 8;
    SDL_Surface* surface = SDL_CreateSurface(kWidth, 8, SDL_PIXELFORMAT_RGBA32);
    SDL_Renderer* software = surface != nullptr ? SDL_CreateSoftwareRenderer(surface) : nullptr;
    bool made = false;
    if (software != nullptr) {
        SDL_SetRenderDrawBlendMode(software, SDL_BLENDMODE_NONE);
        SDL_SetRenderDrawColor(software, 255, 255, 255, 0);
        SDL_RenderClear(software);
        SDL_SetRenderDrawColor(software, 255, 255, 255, 255);
        for (int cell = 1; cell < kGlyphCells; ++cell) {
            const char32_t code = cell < 256 ? static_cast<char32_t>(cell) : U'Ā';
            char text[4] = {};
            if (code < 0x80) {
                text[0] = static_cast<char>(code);
            } else {
                text[0] = static_cast<char>(0xC0 | (code >> 6));
                text[1] = static_cast<char>(0x80 | (code & 0x3F));
            }
            SDL_RenderDebugText(software, static_cast<float>(cell * 8), 0.0f, text);
        }
        SDL_RenderPresent(software);
        SDL_DestroyRenderer(software);
        SDL_Surface* rgba = SDL_ConvertSurface(surface, SDL_PIXELFORMAT_RGBA32);
        if (rgba != nullptr) {
            std::vector<std::uint8_t> pixels(static_cast<std::size_t>(kWidth * 8 * 4));
            for (int y = 0; y < 8; ++y) {
                std::memcpy(&pixels[static_cast<std::size_t>(y * kWidth * 4)],
                            static_cast<const std::uint8_t*>(rgba->pixels) + y * rgba->pitch,
                            static_cast<std::size_t>(kWidth * 4));
            }
            SDL_DestroySurface(rgba);
            m_glyphs = makeTexture({kWidth, 8}, false, "debug font");
            made = m_glyphs != nullptr && upload(m_glyphs, {kWidth, 8}, pixels.data());
        }
    }
    if (surface != nullptr) SDL_DestroySurface(surface);
    if (!made) {
        log::warn("GPU renderer: no letters ({})", SDL_GetError());
        m_glyphsBroken = true;
    }
    return made;
}

void GpuRenderer2D::glyphs(Vec2 position, std::string_view text, Color color, float size, bool latin1) {
    if (!makeGlyphs()) return;
    constexpr float kCell = 1.0f / static_cast<float>(kGlyphCells);
    float x = position.x;
    const auto letter = [&](int cell) {
        const std::array<Vec2, 4> corners{Vec2{x, position.y}, Vec2{x + size, position.y},
                                          Vec2{x + size, position.y + size}, Vec2{x, position.y + size}};
        const float u0 = static_cast<float>(cell) * kCell;
        const float u1 = static_cast<float>(cell + 1) * kCell;
        const std::array<Vec2, 4> uvs{Vec2{u0, 0.0f}, Vec2{u1, 0.0f}, Vec2{u1, 1.0f}, Vec2{u0, 1.0f}};
        quad(m_glyphs, Sampling::Nearest, Blend::Blend, corners, uvs, color);
    };
    if (latin1) {
        // SDL_RenderDebugText: one letter for each UTF-8 code point.
        const std::string copy(text);
        const char* s = copy.c_str();
        Uint32 code = 0;
        while ((code = SDL_StepUTF8(&s, nullptr)) != 0) {
            if (code > 32 && !(code >= 127 && code <= 160)) letter(code < 256 ? static_cast<int>(code) : 256);
            x += size;
        }
        return;
    }
    // SdlRenderer2D::drawDebugTextScaled: plain ASCII, '?' for anything else.
    for (const char ch : text) {
        const int code = static_cast<unsigned char>(ch);
        if ((code & 0xC0) == 0x80) continue; // the rest of a UTF-8 letter: one '?' for it
        const int shown = code >= kFirstGlyph && code < kFirstGlyph + kGlyphCount ? code : '?';
        if (code != ' ') letter(shown);
        x += size;
    }
}

void GpuRenderer2D::drawDebugText(Vec2 position, std::string_view text, Color color) {
    glyphs(position, text, color, kDebugGlyphSize, true);
}

void GpuRenderer2D::drawDebugTextScaled(Vec2 position, std::string_view text, Color color, float scale) {
    if (std::fabs(scale - 1.0f) < 0.001f || !(scale > 0.0f)) {
        drawDebugText(position, text, color);
        return;
    }
    glyphs(position, text, color, kDebugGlyphSize * scale, false);
}

bool GpuRenderer2D::makeLightTexture() {
    if (m_lightTexture != nullptr) return true;
    // A soft round light: bright in the middle, fading to nothing at the edge
    // (the classic renderer's own picture, so lights look the same).
    std::vector<std::uint8_t> pixels(static_cast<std::size_t>(kLightSize * kLightSize * 4));
    for (int y = 0; y < kLightSize; ++y) {
        for (int x = 0; x < kLightSize; ++x) {
            const float dx = (static_cast<float>(x) + 0.5f) / (kLightSize * 0.5f) - 1.0f;
            const float dy = (static_cast<float>(y) + 0.5f) / (kLightSize * 0.5f) - 1.0f;
            const float d = std::min(1.0f, std::sqrt(dx * dx + dy * dy));
            const float v = (1.0f - d) * (1.0f - d) * (1.0f + 2.0f * d);
            const auto b = static_cast<std::uint8_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f));
            std::uint8_t* p = &pixels[static_cast<std::size_t>((y * kLightSize + x) * 4)];
            p[0] = b;
            p[1] = b;
            p[2] = b;
            p[3] = 255;
        }
    }
    m_lightTexture = makeTexture({kLightSize, kLightSize}, false, "light");
    if (m_lightTexture == nullptr || !upload(m_lightTexture, {kLightSize, kLightSize}, pixels.data())) return false;
    return true;
}

void GpuRenderer2D::setClip(std::optional<Rect> area) {
    if (!area) {
        m_target.clip = m_target.whole;
        return;
    }
    // As SDL's renderers do it (SDL_SetRenderClipRect, UpdatePixelClipRect):
    // whole game pixels, the corner rounded down and the size up to the
    // screen's pixels, from the game's area; never outside the target.
    const SDL_Rect r{static_cast<int>(std::lround(area->x)), static_cast<int>(std::lround(area->y)),
                     static_cast<int>(std::lround(area->w)), static_cast<int>(std::lround(area->h))};
    const SDL_Rect pixels{m_target.area.x + static_cast<int>(std::floor(static_cast<float>(r.x) * m_target.scale.x)),
                          m_target.area.y + static_cast<int>(std::floor(static_cast<float>(r.y) * m_target.scale.y)),
                          static_cast<int>(std::ceil(static_cast<float>(r.w) * m_target.scale.x)),
                          static_cast<int>(std::ceil(static_cast<float>(r.h) * m_target.scale.y))};
    const SDL_Rect whole{m_target.whole.x, m_target.whole.y, m_target.whole.w, m_target.whole.h};
    SDL_Rect inside{};
    if (!SDL_GetRectIntersection(&pixels, &whole, &inside)) inside = {0, 0, 0, 0};
    m_target.clip = {inside.x, inside.y, inside.w, inside.h};
}

bool GpuRenderer2D::beginLights(Vec2 size, Color ambient, float detail) {
    if (m_lightingBroken || m_lighting || size.x < 1.0f || size.y < 1.0f) return false;
    detail = std::clamp(detail, 1.0f, 4.0f);
    const Vec2i pixels{static_cast<int>(std::ceil(size.x * detail)), static_cast<int>(std::ceil(size.y * detail))};
    if (m_lightMap == nullptr || pixels != m_lightMapSize) {
        releaseLater(m_lightMap);
        m_lightMap = makeTexture(pixels, true, "light map");
        m_lightMapSize = pixels;
    }
    if (m_lightMap == nullptr || !makeLightTexture()) {
        log::warn("Lighting is off: no light map ({})", SDL_GetError());
        m_lightingBroken = true;
        return false;
    }
    m_lightsKept = false;
    m_lightPrevious = m_target;
    Target map;
    map.gpu = m_lightMap;
    map.size = pixels;
    map.clip = {0, 0, pixels.x, pixels.y};
    map.area = map.clip;
    map.whole = map.clip;
    m_lightTarget = map;
    useTarget(map);
    clear(Color{ambient.r, ambient.g, ambient.b, 255});
    m_lightSize = size;
    m_lightDetail = detail;
    m_lighting = true;
    return true;
}

void GpuRenderer2D::drawLight(Vec2 centre, float radius, Color color) {
    if (!m_lighting || radius <= 0.0f) return;
    const Rect d{centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f};
    const std::array<Vec2, 4> corners{Vec2{d.x, d.y}, Vec2{d.x + d.w, d.y}, Vec2{d.x + d.w, d.y + d.h},
                                      Vec2{d.x, d.y + d.h}};
    const std::array<Vec2, 4> uvs{Vec2{0.0f, 0.0f}, Vec2{1.0f, 0.0f}, Vec2{1.0f, 1.0f}, Vec2{0.0f, 1.0f}};
    quad(m_lightTexture, Sampling::Linear, Blend::Add, corners, uvs, color);
}

void GpuRenderer2D::endLights() {
    if (!m_lighting) return;
    keepLights();
    applyLights();
    m_lightsKept = false;
}

void GpuRenderer2D::keepLights() {
    if (!m_lighting) return;
    if (m_inCells) endLightCells();
    m_lighting = false;
    useTarget(m_lightPrevious);
    m_lightsKept = true;
}

void GpuRenderer2D::drawTriangles(render::TextureHandle texture, std::span<const render::GeometryVertex> corners,
                                  render::BlendMode blend) {
    SDL_GPUTexture* picture = m_white;
    Sampling sampling = Sampling::Nearest;
    Vec2i size{};
    if (texture != render::kNoTexture) {
        const Texture* t = lookup(texture);
        if (t == nullptr) return;
        picture = t->gpu;
        sampling = t->nearest ? Sampling::Nearest : Sampling::Linear;
        size = t->size;
    }
    const Blend mode = blend == render::BlendMode::Add        ? Blend::Add
                       : blend == render::BlendMode::Multiply ? Blend::Mul
                                                              : Blend::Blend;
    // Each triangle as a quad whose last corner is its third again (the
    // second triangle, 0-2-3, covers nothing): SDL draws the same three.
    for (std::size_t i = 0; i + 2 < corners.size(); i += 3) {
        const render::GeometryVertex& a = corners[i];
        const render::GeometryVertex& b = corners[i + 1];
        const render::GeometryVertex& c = corners[i + 2];
        quad(picture, sampling, mode, {a.position, b.position, c.position, c.position}, {a.uv, b.uv, c.uv, c.uv},
             std::array<Color, 4>{a.color, b.color, c.color, c.color}, size);
    }
}

bool GpuRenderer2D::beginLightCells(Vec2 size) {
    if (!m_lighting || m_inCells || size.x < 1.0f || size.y < 1.0f) return false;
    const Vec2i pixels{static_cast<int>(std::ceil(size.x)), static_cast<int>(std::ceil(size.y))};
    if (m_lightCells == nullptr || pixels.x > m_lightCellsSize.x || pixels.y > m_lightCellsSize.y) {
        // Only ever grown, as the classic renderer's (the same sizes in both).
        const Vec2i grown{std::max(pixels.x, m_lightCellsSize.x), std::max(pixels.y, m_lightCellsSize.y)};
        releaseLater(m_lightCells);
        m_lightCells = makeTexture(grown, true, "light cells");
        m_lightCellsSize = grown;
        if (m_lightCells == nullptr) {
            log::warn("Shadows are off: no picture for lights with shadows ({})", SDL_GetError());
            m_lightCellsSize = {};
            return false;
        }
    }
    Target cells;
    cells.gpu = m_lightCells;
    cells.size = m_lightCellsSize;
    cells.clip = {0, 0, m_lightCellsSize.x, m_lightCellsSize.y};
    cells.area = cells.clip;
    cells.whole = cells.clip;
    useTarget(cells);
    clear(Color{0, 0, 0, 255});
    m_inCells = true;
    sayShadows();
    return true;
}

void GpuRenderer2D::endLightCells() {
    if (!m_inCells) return;
    m_inCells = false;
    useTarget(m_lightTarget);
}

bool GpuRenderer2D::beginNormals() {
    if (!m_lighting || m_inCells || m_inNormals || m_materialPipeline == nullptr ||
        render::normalShadeProgram() == nullptr)
        return false;
    if (m_normals == nullptr || m_normalsSize != m_lightMapSize) {
        releaseLater(m_normals);
        m_normals = makeTexture(m_lightMapSize, true, "normal picture");
        m_normalsSize = m_lightMapSize;
        if (m_normals == nullptr) {
            log::warn("Normal maps are off: no normal picture ({})", SDL_GetError());
            m_normalsSize = {};
            return false;
        }
    }
    // Drawn in game pixels, at the light map's detail (as SDL's render scale).
    Target normals;
    normals.gpu = m_normals;
    normals.size = m_normalsSize;
    normals.scale = {m_lightDetail, m_lightDetail};
    normals.clip = {0, 0, m_normalsSize.x, m_normalsSize.y};
    normals.area = normals.clip;
    normals.whole = normals.clip;
    useTarget(normals);
    clear(Color{0, 0, 0, 255});
    m_inNormals = true;
    sayNormals();
    return true;
}

void GpuRenderer2D::endNormals() {
    if (!m_inNormals) return;
    m_inNormals = false;
    useTarget(m_lightTarget);
}

void GpuRenderer2D::shadeLightCell(const Rect& cell, Vec2 at, const render::LightShade& shade) {
    const auto& program = render::normalShadeProgram();
    if (!m_inCells || m_normals == nullptr || program == nullptr || m_materialPipeline == nullptr) return;
    const int w = static_cast<int>(std::lround(cell.w));
    const int h = static_cast<int>(std::lround(cell.h));
    const int x = static_cast<int>(std::lround(at.x));
    const int y = static_cast<int>(std::lround(at.y));
    if (w <= 0 || h <= 0 || x < 0 || y < 0 || x + w > m_normalsSize.x || y + h > m_normalsSize.y) return;
    if (program->code.size() > 256 || program->constants.size() > 64) return;
    // The light's share for each pixel (the program the processor runs for
    // the classic renderer), then the cell multiplied by it.
    const Vec2i size{w, h};
    SDL_GPUTexture* factor = effectTexture(size);
    if (factor == nullptr) return;
    const Target cells = m_target;
    Bake b;
    b.target = factor;
    b.size = size;
    b.source = m_normals;
    b.uniforms = materialUniforms(*program, render::shadeSettings(shade, {x, y, w, h}), m_normalsSize);
    b.firstQuad = wholeQuad(size);
    Pass pass;
    pass.target = factor;
    pass.size = size;
    pass.bake = static_cast<int>(m_bakes.size());
    m_bakes.push_back(std::move(b));
    m_passes.push_back(std::move(pass));
    useTarget(cells);
    const auto fw = static_cast<float>(w);
    const auto fh = static_cast<float>(h);
    const std::array<Vec2, 4> corners{Vec2{cell.x, cell.y}, Vec2{cell.x + fw, cell.y}, Vec2{cell.x + fw, cell.y + fh},
                                      Vec2{cell.x, cell.y + fh}};
    const std::array<Vec2, 4> uvs{Vec2{0.0f, 0.0f}, Vec2{1.0f, 0.0f}, Vec2{1.0f, 1.0f}, Vec2{0.0f, 1.0f}};
    quad(factor, Sampling::Nearest, Blend::Mul, corners, uvs, colors::white, size);
}

void GpuRenderer2D::addLightCell(const Rect& cell, Vec2 at) {
    if (!m_lighting || m_inCells || m_lightCells == nullptr) return;
    // As SDL_RenderTexture works out a source rectangle's picture coordinates.
    const auto w = static_cast<float>(m_lightCellsSize.x);
    const auto h = static_cast<float>(m_lightCellsSize.y);
    const float u0 = cell.x / w;
    const float v0 = cell.y / h;
    const float u1 = (cell.x + cell.w) / w;
    const float v1 = (cell.y + cell.h) / h;
    const std::array<Vec2, 4> corners{Vec2{at.x, at.y}, Vec2{at.x + cell.w, at.y}, Vec2{at.x + cell.w, at.y + cell.h},
                                      Vec2{at.x, at.y + cell.h}};
    const std::array<Vec2, 4> uvs{Vec2{u0, v0}, Vec2{u1, v0}, Vec2{u1, v1}, Vec2{u0, v1}};
    quad(m_lightCells, Sampling::Nearest, Blend::Add, corners, uvs, colors::white, m_lightCellsSize);
}

bool GpuRenderer2D::beginLitLayers() {
    if (!m_lightsKept || m_lighting || m_target.gpu == nullptr || m_litStack.size() >= 4) return false;
    // A see-through picture of the game's area, pixel for pixel, as beginEffects makes.
    const PixelRect area = m_target.area;
    if (area.w <= 0 || area.h <= 0 || area.w > 16384 || area.h > 16384) return false;
    const Vec2i size{area.w, area.h};
    SDL_GPUTexture* texture = effectTexture(size);
    if (texture == nullptr) return false;
    m_litStack.push_back({m_target, texture, size});
    Target capture;
    capture.gpu = texture;
    capture.size = size;
    capture.scale = m_target.scale;
    capture.area = {0, 0, size.x, size.y};
    capture.view = m_target.view;
    capture.whole = capture.area;
    const SDL_Rect clip{m_target.clip.x - area.x, m_target.clip.y - area.y, m_target.clip.w, m_target.clip.h};
    const SDL_Rect whole{0, 0, size.x, size.y};
    SDL_Rect inside{};
    if (!SDL_GetRectIntersection(&clip, &whole, &inside)) inside = {0, 0, 0, 0};
    capture.clip = {inside.x, inside.y, inside.w, inside.h};
    useTarget(capture);
    clear(Color{0, 0, 0, 0});
    sayLitLayers();
    return true;
}

void GpuRenderer2D::endLitLayers() {
    if (m_litStack.empty()) return;
    const EffectCapture capture = m_litStack.back();
    m_litStack.pop_back();
    // The light map over the lit layers (see-through parts stay see-through),
    // then they over what was drawn before, pixel for pixel.
    applyLights();
    Target pixels = capture.previous;
    pixels.scale = {1.0f, 1.0f};
    m_target = pixels;
    const auto w = static_cast<float>(capture.size.x);
    const auto h = static_cast<float>(capture.size.y);
    const std::array<Vec2, 4> corners{Vec2{0.0f, 0.0f}, Vec2{w, 0.0f}, Vec2{w, h}, Vec2{0.0f, h}};
    const std::array<Vec2, 4> uvs{Vec2{0.0f, 0.0f}, Vec2{1.0f, 0.0f}, Vec2{1.0f, 1.0f}, Vec2{0.0f, 1.0f}};
    quad(capture.texture, Sampling::Nearest, Blend::Premultiplied, corners, uvs, colors::white, capture.size);
    m_target = capture.previous;
}

void GpuRenderer2D::applyLights() {
    if (!m_lightsKept) return;
    // The light map multiplies what was drawn (smoothly scaled up to the screen).
    const float u1 = m_lightSize.x * m_lightDetail / static_cast<float>(m_lightMapSize.x);
    const float v1 = m_lightSize.y * m_lightDetail / static_cast<float>(m_lightMapSize.y);
    const std::array<Vec2, 4> corners{Vec2{0.0f, 0.0f}, Vec2{m_lightSize.x, 0.0f}, Vec2{m_lightSize.x, m_lightSize.y},
                                      Vec2{0.0f, m_lightSize.y}};
    const std::array<Vec2, 4> uvs{Vec2{0.0f, 0.0f}, Vec2{u1, 0.0f}, Vec2{u1, v1}, Vec2{0.0f, v1}};
    quad(m_lightMap, Sampling::Linear, Blend::Mod, corners, uvs, colors::white);
}

std::uint32_t GpuRenderer2D::wholeQuad(Vec2i size) {
    const auto first = static_cast<std::uint32_t>(m_vertices.size() / 4);
    const auto w = static_cast<float>(size.x);
    const auto h = static_cast<float>(size.y);
    m_vertices.push_back({0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f});
    m_vertices.push_back({w, 0.0f, w, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f});
    m_vertices.push_back({w, h, w, h, 1.0f, 1.0f, 1.0f, 1.0f});
    m_vertices.push_back({0.0f, h, 0.0f, h, 1.0f, 1.0f, 1.0f, 1.0f});
    return first;
}

SDL_GPUTexture* GpuRenderer2D::effectTexture(Vec2i size) {
    for (PooledTexture& p : m_effectPool) {
        if (!p.busy && p.size == size) {
            p.busy = true;
            p.idle = 0;
            return p.gpu;
        }
    }
    SDL_GPUTexture* texture = makeTexture(size, true, "screen effect");
    if (texture == nullptr) return nullptr;
    m_effectPool.push_back({texture, size, true, 0});
    return texture;
}

bool GpuRenderer2D::beginEffects(Color clearColor) {
    if (!canDrawEffects() || m_target.gpu == nullptr || m_effectStack.size() >= 4) return false;
    // A picture of the game's area, pixel for pixel; drawing goes there with
    // the same scale, so it lands on the same pixels.
    const PixelRect area = m_target.area;
    if (area.w <= 0 || area.h <= 0 || area.w > 16384 || area.h > 16384) return false;
    const Vec2i size{area.w, area.h};
    SDL_GPUTexture* texture = effectTexture(size);
    if (texture == nullptr) return false;
    m_effectStack.push_back({m_target, texture, size});
    Target capture;
    capture.gpu = texture;
    capture.size = size;
    capture.scale = m_target.scale;
    capture.area = {0, 0, size.x, size.y};
    capture.view = m_target.view;
    capture.whole = capture.area;
    // What drawing was kept inside, moved with the area.
    const SDL_Rect clip{m_target.clip.x - area.x, m_target.clip.y - area.y, m_target.clip.w, m_target.clip.h};
    const SDL_Rect whole{0, 0, size.x, size.y};
    SDL_Rect inside{};
    if (!SDL_GetRectIntersection(&clip, &whole, &inside)) inside = {0, 0, 0, 0};
    capture.clip = {inside.x, inside.y, inside.w, inside.h};
    useTarget(capture);
    clear(clearColor);
    return true;
}

void GpuRenderer2D::endEffects(const render::EffectChain& chain) {
    if (m_effectStack.empty()) return;
    const EffectCapture capture = m_effectStack.back();
    m_effectStack.pop_back();
    const Target& previous = capture.previous;
    const render::EffectPlan plan = render::planEffects(chain, capture.size, previous.scale.x);
    std::vector<SDL_GPUTexture*> pictures(plan.pictures.size(), nullptr);
    pictures[0] = capture.texture;
    for (const render::EffectPass& step : plan.passes) {
        SDL_GPUTexture* input = pictures[static_cast<std::size_t>(step.input)];
        const Vec2i size = plan.pictures[static_cast<std::size_t>(step.output)];
        const bool shader = step.mode == render::EffectPassMode::Shader;
        // A shader the GPU cannot run here passes the picture on unchanged.
        const bool skip = shader && (step.program == nullptr || m_materialPipeline == nullptr ||
                                     step.program->code.size() > 256 || step.program->constants.size() > 64);
        SDL_GPUTexture* output = skip ? nullptr : effectTexture(size);
        if (output == nullptr) {
            pictures[static_cast<std::size_t>(step.output)] = input;
            continue;
        }
        pictures[static_cast<std::size_t>(step.output)] = output;
        Pass pass;
        pass.target = output;
        pass.size = size;
        if (shader) {
            Bake b;
            b.target = output;
            b.size = size;
            b.source = input;
            b.uniforms =
                materialUniforms(*step.program, step.settings, plan.pictures[static_cast<std::size_t>(step.input)]);
            b.firstQuad = wholeQuad(size);
            pass.bake = static_cast<int>(m_bakes.size());
            m_bakes.push_back(std::move(b));
        } else {
            EffectRun run;
            run.output = output;
            run.size = size;
            run.input = input;
            run.second = step.second >= 0 ? pictures[static_cast<std::size_t>(step.second)] : input;
            const Texture* table = step.lookup != render::kNoTexture ? lookup(step.lookup) : nullptr;
            run.lookup = table != nullptr ? table->gpu : m_white;
            run.firstQuad = wholeQuad(size);
            run.uniforms.info[0] = static_cast<std::int32_t>(step.mode);
            std::memcpy(run.uniforms.params, step.params.data(), sizeof(run.uniforms.params));
            pass.effect = static_cast<int>(m_effectRuns.size());
            m_effectRuns.push_back(run);
        }
        m_passes.push_back(std::move(pass));
    }
    // The result where the drawing would have gone, pixel for pixel, as it is.
    SDL_GPUTexture* result = pictures[static_cast<std::size_t>(plan.result)];
    Target pixels = previous;
    pixels.scale = {1.0f, 1.0f};
    m_target = pixels;
    const auto w = static_cast<float>(capture.size.x);
    const auto h = static_cast<float>(capture.size.y);
    const std::array<Vec2, 4> corners{Vec2{0.0f, 0.0f}, Vec2{w, 0.0f}, Vec2{w, h}, Vec2{0.0f, h}};
    const std::array<Vec2, 4> uvs{Vec2{0.0f, 0.0f}, Vec2{1.0f, 0.0f}, Vec2{1.0f, 1.0f}, Vec2{0.0f, 1.0f}};
    quad(result, Sampling::Nearest, Blend::None, corners, uvs, colors::white, capture.size);
    m_target = previous;
}

void GpuRenderer2D::runEffect(SDL_GPUCommandBuffer* commands, const EffectRun& run) {
    SDL_GPUColorTargetInfo target{};
    target.texture = run.output;
    target.load_op = SDL_GPU_LOADOP_DONT_CARE; // every pixel is written
    target.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPURenderPass* render = SDL_BeginGPURenderPass(commands, &target, 1, nullptr);
    if (render == nullptr) return;
    const SDL_GPUBufferBinding vertices{m_vertexBuffer, 0};
    SDL_BindGPUVertexBuffers(render, 0, &vertices, 1);
    const SDL_GPUBufferBinding indices{m_indexBuffer, 0};
    SDL_BindGPUIndexBuffer(render, &indices, SDL_GPU_INDEXELEMENTSIZE_32BIT);
    SDL_BindGPUGraphicsPipeline(render, m_effectsPipeline);
    const SDL_GPUViewport viewport{0.0f, 0.0f, static_cast<float>(run.size.x), static_cast<float>(run.size.y),
                                   0.0f, 1.0f};
    SDL_SetGPUViewport(render, &viewport);
    const SDL_Rect scissor{0, 0, run.size.x, run.size.y};
    SDL_SetGPUScissor(render, &scissor);
    const float transform[4] = {2.0f / static_cast<float>(std::max(1, run.size.x)),
                                -2.0f / static_cast<float>(std::max(1, run.size.y)), -1.0f, 1.0f};
    SDL_PushGPUVertexUniformData(commands, 0, transform, sizeof(transform));
    SDL_PushGPUFragmentUniformData(commands, 0, &run.uniforms, sizeof(EffectUniforms));
    const SDL_GPUTextureSamplerBinding pictures[3] = {
        {run.input, m_nearest}, {run.second, m_nearest}, {run.lookup, m_nearest}};
    SDL_BindGPUFragmentSamplers(render, 0, pictures, 3);
    SDL_DrawGPUIndexedPrimitives(render, 6, 1, run.firstQuad * 6, 0, 0);
    ++m_drawCalls;
    SDL_EndGPURenderPass(render);
}

void GpuRenderer2D::flush() {
    if (m_passes.empty() && m_bakesFirst.empty()) {
        for (SDL_GPUTexture* t : m_releaseAfterFlush)
            SDL_ReleaseGPUTexture(m_device, t);
        m_releaseAfterFlush.clear();
        return;
    }
    SDL_GPUCommandBuffer* commands = SDL_AcquireGPUCommandBuffer(m_device);
    if (commands == nullptr) {
        log::error("GPU renderer: no command buffer ({})", SDL_GetError());
        m_passes.clear();
        m_vertices.clear();
        m_bakes.clear();
        m_bakesFirst.clear();
        m_effectRuns.clear();
        m_drawnMaterials.clear();
        return;
    }
    const auto quads = static_cast<std::uint32_t>(m_vertices.size() / 4);
    if (quads > 0) {
        // Room for this frame's corners, and the order each quad's two
        // triangles take them in (0 1 2, 0 2 3: as SDL's renderers do).
        if (quads > m_vertexCapacity) {
            if (m_vertexBuffer != nullptr) SDL_ReleaseGPUBuffer(m_device, m_vertexBuffer);
            m_vertexCapacity = std::max(quads, m_vertexCapacity * 2);
            SDL_GPUBufferCreateInfo info{};
            info.usage = SDL_GPU_BUFFERUSAGE_VERTEX;
            info.size = m_vertexCapacity * 4 * static_cast<Uint32>(sizeof(Vertex));
            m_vertexBuffer = SDL_CreateGPUBuffer(m_device, &info);
        }
        const bool newIndices = quads > m_indexCapacity;
        if (newIndices) {
            if (m_indexBuffer != nullptr) SDL_ReleaseGPUBuffer(m_device, m_indexBuffer);
            m_indexCapacity = std::max(quads, m_indexCapacity * 2);
            SDL_GPUBufferCreateInfo info{};
            info.usage = SDL_GPU_BUFFERUSAGE_INDEX;
            info.size = m_indexCapacity * 6 * static_cast<Uint32>(sizeof(Uint32));
            m_indexBuffer = SDL_CreateGPUBuffer(m_device, &info);
        }
        if (m_vertexBuffer == nullptr || m_indexBuffer == nullptr) {
            log::error("GPU renderer: no vertex buffer ({})", SDL_GetError());
            SDL_CancelGPUCommandBuffer(commands);
            m_vertexCapacity = 0;
            m_indexCapacity = 0;
            m_passes.clear();
            m_vertices.clear();
            m_bakes.clear();
            m_bakesFirst.clear();
            m_effectRuns.clear();
            m_drawnMaterials.clear();
            return;
        }
        const auto vertexBytes = static_cast<Uint32>(m_vertices.size() * sizeof(Vertex));
        const Uint32 indexBytes = newIndices ? m_indexCapacity * 6 * static_cast<Uint32>(sizeof(Uint32)) : 0;
        SDL_GPUTransferBufferCreateInfo info{};
        info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
        info.size = vertexBytes + indexBytes;
        SDL_GPUTransferBuffer* transfer = SDL_CreateGPUTransferBuffer(m_device, &info);
        auto* mapped = transfer != nullptr
                           ? static_cast<std::uint8_t*>(SDL_MapGPUTransferBuffer(m_device, transfer, false))
                           : nullptr;
        if (mapped == nullptr) {
            log::error("GPU renderer: no transfer buffer ({})", SDL_GetError());
            if (transfer != nullptr) SDL_ReleaseGPUTransferBuffer(m_device, transfer);
            SDL_CancelGPUCommandBuffer(commands);
            m_passes.clear();
            m_vertices.clear();
            m_bakes.clear();
            m_bakesFirst.clear();
            m_effectRuns.clear();
            m_drawnMaterials.clear();
            return;
        }
        std::memcpy(mapped, m_vertices.data(), vertexBytes);
        if (newIndices) {
            auto* indices = reinterpret_cast<Uint32*>(mapped + vertexBytes);
            for (Uint32 q = 0; q < m_indexCapacity; ++q) {
                const Uint32 v = q * 4;
                Uint32* i = indices + static_cast<std::size_t>(q) * 6;
                i[0] = v;
                i[1] = v + 1;
                i[2] = v + 2;
                i[3] = v;
                i[4] = v + 2;
                i[5] = v + 3;
            }
        }
        SDL_UnmapGPUTransferBuffer(m_device, transfer);
        SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(commands);
        SDL_GPUTransferBufferLocation from{transfer, 0};
        SDL_GPUBufferRegion to{m_vertexBuffer, 0, vertexBytes};
        SDL_UploadToGPUBuffer(copy, &from, &to, true);
        if (newIndices) {
            SDL_GPUTransferBufferLocation indexFrom{transfer, vertexBytes};
            SDL_GPUBufferRegion indexTo{m_indexBuffer, 0, indexBytes};
            SDL_UploadToGPUBuffer(copy, &indexFrom, &indexTo, false);
        }
        SDL_EndGPUCopyPass(copy);
        SDL_ReleaseGPUTransferBuffer(m_device, transfer);
    }
    // Shaders' pictures first (docs/shaders.md), then the drawing in order.
    for (const int index : m_bakesFirst)
        runBake(commands, m_bakes[static_cast<std::size_t>(index)]);
    for (const Pass& pass : m_passes) {
        if (pass.effect >= 0) {
            runEffect(commands, m_effectRuns[static_cast<std::size_t>(pass.effect)]);
            continue;
        }
        if (pass.bake >= 0) {
            runBake(commands, m_bakes[static_cast<std::size_t>(pass.bake)]);
            continue;
        }
        if (pass.target == nullptr || (pass.draws.empty() && !pass.clear)) continue;
        SDL_GPUColorTargetInfo target{};
        target.texture = pass.target;
        target.load_op = pass.clear ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD;
        target.store_op = SDL_GPU_STOREOP_STORE;
        if (pass.clear) {
            target.clear_color = {
                static_cast<float>(pass.clear->r) / 255.0f, static_cast<float>(pass.clear->g) / 255.0f,
                static_cast<float>(pass.clear->b) / 255.0f, static_cast<float>(pass.clear->a) / 255.0f};
        }
        SDL_GPURenderPass* render = SDL_BeginGPURenderPass(commands, &target, 1, nullptr);
        if (render == nullptr) continue;
        if (!pass.draws.empty()) {
            const SDL_GPUBufferBinding vertices{m_vertexBuffer, 0};
            SDL_BindGPUVertexBuffers(render, 0, &vertices, 1);
            const SDL_GPUBufferBinding indices{m_indexBuffer, 0};
            SDL_BindGPUIndexBuffer(render, &indices, SDL_GPU_INDEXELEMENTSIZE_32BIT);
            std::optional<std::pair<Blend, bool>> bound;
            std::optional<PixelRect> area;
            Vec2i texelSize{}; // the pixel-art shader's picture size, as last sent
            for (const Draw& d : pass.draws) {
                if (!area || !(*area == d.area)) {
                    // Drawing coordinates start at the area's corner (SDL's viewport).
                    const SDL_GPUViewport viewport{static_cast<float>(d.area.x),
                                                   static_cast<float>(d.area.y),
                                                   static_cast<float>(d.area.w),
                                                   static_cast<float>(d.area.h),
                                                   0.0f,
                                                   1.0f};
                    SDL_SetGPUViewport(render, &viewport);
                    const float transform[4] = {2.0f / static_cast<float>(std::max(1, d.area.w)),
                                                -2.0f / static_cast<float>(std::max(1, d.area.h)), -1.0f, 1.0f};
                    SDL_PushGPUVertexUniformData(commands, 0, transform, sizeof(transform));
                    area = d.area;
                }
                const bool pixelArt = d.sampling == Sampling::PixelArt;
                if (!bound || *bound != std::pair{d.blend, pixelArt}) {
                    SDL_BindGPUGraphicsPipeline(render, pipeline(d.blend, pixelArt));
                    bound = std::pair{d.blend, pixelArt};
                }
                if (pixelArt && !(texelSize == d.size)) {
                    // As SDL's renderers work it out: 1 / size and size, in floats.
                    const float w = static_cast<float>(d.size.x);
                    const float h = static_cast<float>(d.size.y);
                    const float texel[4] = {1.0f / w, 1.0f / h, w, h};
                    SDL_PushGPUFragmentUniformData(commands, 0, texel, sizeof(texel));
                    texelSize = d.size;
                }
                const SDL_Rect scissor{d.clip.x, d.clip.y, d.clip.w, d.clip.h};
                SDL_SetGPUScissor(render, &scissor);
                // Pixel art reads between pixels, so with the smooth sampler (as SDL's).
                const SDL_GPUTextureSamplerBinding picture{d.texture,
                                                           d.sampling == Sampling::Nearest ? m_nearest : m_linear};
                SDL_BindGPUFragmentSamplers(render, 0, &picture, 1);
                SDL_DrawGPUIndexedPrimitives(render, d.quads * 6, 1, d.firstQuad * 6, 0, 0);
                ++m_drawCalls;
            }
        }
        SDL_EndGPURenderPass(render);
    }
    if (!SDL_SubmitGPUCommandBuffer(commands)) log::error("GPU renderer: drawing not sent ({})", SDL_GetError());
    m_passes.clear();
    m_vertices.clear();
    m_bakes.clear();
    m_bakesFirst.clear();
    m_effectRuns.clear();
    m_drawnMaterials.clear();
    for (SDL_GPUTexture* t : m_releaseAfterFlush)
        SDL_ReleaseGPUTexture(m_device, t);
    m_releaseAfterFlush.clear();
    // Effects' pictures can be used again, except where effects are still being drawn.
    for (PooledTexture& p : m_effectPool) {
        p.busy = std::any_of(m_effectStack.begin(), m_effectStack.end(),
                             [&](const EffectCapture& c) { return c.texture == p.gpu; });
    }
    // Drawing goes on where it was (a pass with no clear keeps what is there).
    if (m_target.gpu != nullptr) useTarget(m_target);
}

SDL_Surface* GpuRenderer2D::readPixels() {
    // The current render target, or the game's area of the window.
    const PixelRect area = m_target.clip;
    if (m_target.gpu == nullptr || area.w <= 0 || area.h <= 0) {
        log::warn("Could not read back the picture: nothing to read");
        return nullptr;
    }
    flush();
    SDL_GPUTransferBufferCreateInfo info{};
    info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    info.size = static_cast<Uint32>(area.w * area.h * 4);
    SDL_GPUTransferBuffer* transfer = SDL_CreateGPUTransferBuffer(m_device, &info);
    SDL_GPUCommandBuffer* commands = transfer != nullptr ? SDL_AcquireGPUCommandBuffer(m_device) : nullptr;
    if (commands == nullptr) {
        log::warn("Could not read back the picture: {}", SDL_GetError());
        if (transfer != nullptr) SDL_ReleaseGPUTransferBuffer(m_device, transfer);
        return nullptr;
    }
    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(commands);
    SDL_GPUTextureRegion region{};
    region.texture = m_target.gpu;
    region.x = static_cast<Uint32>(area.x);
    region.y = static_cast<Uint32>(area.y);
    region.w = static_cast<Uint32>(area.w);
    region.h = static_cast<Uint32>(area.h);
    region.d = 1;
    SDL_GPUTextureTransferInfo destination{};
    destination.transfer_buffer = transfer;
    destination.pixels_per_row = static_cast<Uint32>(area.w);
    destination.rows_per_layer = static_cast<Uint32>(area.h);
    SDL_DownloadFromGPUTexture(copy, &region, &destination);
    SDL_EndGPUCopyPass(copy);
    SDL_GPUFence* fence = SDL_SubmitGPUCommandBufferAndAcquireFence(commands);
    SDL_Surface* surface = nullptr;
    if (fence != nullptr && SDL_WaitForGPUFences(m_device, true, &fence, 1)) {
        const auto* pixels = static_cast<const std::uint8_t*>(SDL_MapGPUTransferBuffer(m_device, transfer, false));
        surface = pixels != nullptr ? SDL_CreateSurface(area.w, area.h, SDL_PIXELFORMAT_RGBA32) : nullptr;
        if (surface != nullptr) {
            for (int y = 0; y < area.h; ++y) {
                auto* row = static_cast<std::uint8_t*>(surface->pixels) + y * surface->pitch;
                std::memcpy(row, pixels + static_cast<std::size_t>(y) * static_cast<std::size_t>(area.w) * 4,
                            static_cast<std::size_t>(area.w) * 4);
                // A window has no see-through parts (SDL reads it back opaque).
                if (m_target.window) {
                    for (int x = 0; x < area.w; ++x)
                        row[x * 4 + 3] = 255;
                }
            }
        }
        if (pixels != nullptr) SDL_UnmapGPUTransferBuffer(m_device, transfer);
    }
    if (fence != nullptr) SDL_ReleaseGPUFence(m_device, fence);
    SDL_ReleaseGPUTransferBuffer(m_device, transfer);
    if (surface == nullptr) log::warn("Could not read back the picture: {}", SDL_GetError());
    return surface;
}

void GpuRenderer2D::endFrame() {
    flush();
    m_lastDrawCalls = m_drawCalls;
    m_drawCalls = 0;
    // Pictures for effects not used for two seconds or so are let go (the
    // window changed size, or the effects were turned off).
    for (PooledTexture& p : m_effectPool) {
        if (m_effectStack.empty()) p.busy = false;
        if (!p.busy && ++p.idle > 120) {
            releaseLater(p.gpu);
            p.gpu = nullptr;
        }
    }
    std::erase_if(m_effectPool, [](const PooledTexture& p) { return p.gpu == nullptr; });
    if (!m_present || m_frame == nullptr) return;
    if (m_frameWrapper == nullptr) {
        const SDL_PropertiesID props = SDL_CreateProperties();
        SDL_SetPointerProperty(props, SDL_PROP_TEXTURE_CREATE_GPU_TEXTURE_POINTER, m_frame);
        SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_FORMAT_NUMBER, SDL_PIXELFORMAT_RGBA32);
        SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_ACCESS_NUMBER, SDL_TEXTUREACCESS_STATIC);
        SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_WIDTH_NUMBER, m_frameSize.x);
        SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_HEIGHT_NUMBER, m_frameSize.y);
        m_frameWrapper = SDL_CreateTextureWithProperties(m_renderer, props);
        SDL_DestroyProperties(props);
        if (m_frameWrapper == nullptr) {
            log::error("GPU renderer: cannot show the frame ({})", SDL_GetError());
            return;
        }
        SDL_SetTextureBlendMode(m_frameWrapper, SDL_BLENDMODE_NONE);
        SDL_SetTextureScaleMode(m_frameWrapper, SDL_SCALEMODE_NEAREST);
    }
    // The frame covers the whole window, pixel for pixel: draw it without the
    // game's scale and area, then put them back (input reads them).
    float sx = 1.0f;
    float sy = 1.0f;
    SDL_GetRenderScale(m_renderer, &sx, &sy);
    SDL_Rect viewport{};
    const bool viewportSet = SDL_RenderViewportSet(m_renderer) && SDL_GetRenderViewport(m_renderer, &viewport);
    SDL_SetRenderViewport(m_renderer, nullptr);
    SDL_SetRenderScale(m_renderer, 1.0f, 1.0f);
    SDL_RenderTexture(m_renderer, m_frameWrapper, nullptr, nullptr);
    SDL_SetRenderScale(m_renderer, sx, sy);
    if (viewportSet) SDL_SetRenderViewport(m_renderer, &viewport);
    SDL_RenderPresent(m_renderer);
}

} // namespace px::platform
