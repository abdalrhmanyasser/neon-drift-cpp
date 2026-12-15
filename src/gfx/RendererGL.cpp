#include "gfx/RendererGL.hpp"
#include "core/Config.hpp"

#include <SDL.h>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <vector>

namespace nd::gfx {

namespace {

constexpr size_t kMaxBatchVertices = 262144;

constexpr const char* kBatchVertSrc = R"GLSL(
#version 330 core
layout (location = 0) in vec2 aPos;
layout (location = 1) in vec2 aUV;
layout (location = 2) in vec4 aColor;
uniform mat4 uProj;
out vec2 vUV;
out vec4 vColor;
void main() {
    gl_Position = uProj * vec4(aPos, 0.0, 1.0);
    vUV = aUV;
    vColor = aColor;
}
)GLSL";

constexpr const char* kBatchFragSrc = R"GLSL(
#version 330 core
in vec2 vUV;
in vec4 vColor;
uniform sampler2D uTex;
out vec4 FragColor;
void main() {
    FragColor = vColor * texture(uTex, vUV);
}
)GLSL";

constexpr const char* kQuadVertSrc = R"GLSL(
#version 330 core
layout (location = 0) in vec2 aPos;
layout (location = 1) in vec2 aUV;
out vec2 vUV;
void main() {
    gl_Position = vec4(aPos, 0.0, 1.0);
    vUV = aUV;
}
)GLSL";

constexpr const char* kBrightFragSrc = R"GLSL(
#version 330 core
in vec2 vUV;
uniform sampler2D uSceneTex;
uniform float uThreshold;
out vec4 FragColor;
void main() {
    vec3 col = texture(uSceneTex, vUV).rgb;
    float lum = dot(col, vec3(0.2126, 0.7152, 0.0722));
    float knee = 0.25;
    float soft = clamp(lum - uThreshold + knee, 0.0, 2.0 * knee);
    soft = (soft * soft) / (4.0 * knee + 1e-5);
    float contrib = max(soft, lum - uThreshold) / max(lum, 1e-5);
    FragColor = vec4(col * max(contrib, 0.0), 1.0);
}
)GLSL";

constexpr const char* kBlurFragSrc = R"GLSL(
#version 330 core
in vec2 vUV;
uniform sampler2D uImage;
uniform vec2 uDirection;
out vec4 FragColor;
void main() {
    const float weights[5] = float[](0.227027, 0.1945946, 0.1216216, 0.054054, 0.016216);
    vec3 result = texture(uImage, vUV).rgb * weights[0];
    for (int i = 1; i < 5; ++i) {
        vec2 off = uDirection * float(i) * 1.35;
        result += texture(uImage, vUV + off).rgb * weights[i];
        result += texture(uImage, vUV - off).rgb * weights[i];
    }
    FragColor = vec4(result, 1.0);
}
)GLSL";

constexpr const char* kCompositeFragSrc = R"GLSL(
#version 330 core
in vec2 vUV;
uniform sampler2D uSceneTex;
uniform sampler2D uBloomTex;
uniform float uBloomIntensity;
uniform float uChromatic;
uniform float uVignette;
uniform float uScanlines;
uniform float uLogicalHeight;
out vec4 FragColor;
void main() {
    vec3 scene;
    if (uChromatic > 0.0005) {
        vec2 dir = vUV - vec2(0.5);
        vec2 offset = dir * uChromatic;
        scene.r = texture(uSceneTex, vUV + offset).r;
        scene.g = texture(uSceneTex, vUV).g;
        scene.b = texture(uSceneTex, vUV - offset).b;
    } else {
        scene = texture(uSceneTex, vUV).rgb;
    }

    vec3 bloom = texture(uBloomTex, vUV).rgb * uBloomIntensity;
    vec3 col = scene + bloom;

    // Gentle HDR highlight compression to keep neon cores vivid without harsh clipping
    col = col / (vec3(1.0) + max(col - vec3(0.85), vec3(0.0)) * 0.35);

    if (uVignette > 0.5) {
        vec2 d = (vUV - vec2(0.5)) * 2.0;
        float r = length(d);
        float vig = clamp((r - 0.68) / 0.74, 0.0, 1.0);
        col *= 1.0 - pow(vig, 1.7) * 0.38;
    }

    if (uScanlines > 0.5) {
        float scan = 0.5 + 0.5 * sin(vUV.y * uLogicalHeight * 3.14159265);
        col *= 1.0 - 0.11 * (1.0 - scan);
    }

    FragColor = vec4(clamp(col, 0.0, 1.0), 1.0);
}
)GLSL";

inline float u8_to_f(uint8_t v) {
    return static_cast<float>(v) / 255.0f;
}

inline uint8_t clamp_u8(float v) {
    int iv = static_cast<int>(std::lround(v));
    return static_cast<uint8_t>(iv < 0 ? 0 : (iv > 255 ? 255 : iv));
}

bool create_fbo_target(GLuint& out_fbo, GLuint& out_tex, int w, int h, GLenum internal_fmt) {
    auto& g = gl();
    glGenTextures(1, &out_tex);
    glBindTexture(GL_TEXTURE_2D, out_tex);
    glTexImage2D(GL_TEXTURE_2D, 0, static_cast<GLint>(internal_fmt), w, h, 0, GL_RGBA, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    g.gen_framebuffers(1, &out_fbo);
    g.bind_framebuffer(GL_FRAMEBUFFER, out_fbo);
    g.framebuffer_texture_2d(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, out_tex, 0);

    GLenum status = g.check_framebuffer_status(GL_FRAMEBUFFER);
    g.bind_framebuffer(GL_FRAMEBUFFER, 0);
    return status == GL_FRAMEBUFFER_COMPLETE;
}

}  // namespace

RendererGL::~RendererGL() {
    shutdown();
}

bool RendererGL::init(const RendererOptions& opts) {
    shutdown();

    windowed_w_ = std::max(64, opts.window_width);
    windowed_h_ = std::max(64, opts.window_height);
    logical_w_ = std::max(64, opts.logical_width);
    logical_h_ = std::max(64, opts.logical_height);
    vsync_ = opts.vsync;
    set_quality(opts.quality);

    vertices_.reserve(8192);
    glow_vertices_.reserve(4096);
    vbo_vertex_offset_ = 0;

    if (!opts.init_gl) {
        initialized_ = true;
        gl_active_ = false;
        return true;
    }

    if ((SDL_WasInit(SDL_INIT_VIDEO) & SDL_INIT_VIDEO) == 0) {
        if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) {
            return false;
        }
    }

    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);

    uint32_t flags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE;
    if (opts.hidden) {
        flags |= SDL_WINDOW_HIDDEN;
    }

    window_ = SDL_CreateWindow(
        opts.title.c_str(),
        SDL_WINDOWPOS_CENTERED,
        SDL_WINDOWPOS_CENTERED,
        windowed_w_,
        windowed_h_,
        flags);
    if (!window_) {
        return false;
    }

    gl_context_ = SDL_GL_CreateContext(window_);
    if (!gl_context_) {
        shutdown();
        return false;
    }

    if (SDL_GL_MakeCurrent(window_, gl_context_) != 0) {
        shutdown();
        return false;
    }

    SDL_GL_SetSwapInterval(vsync_ ? 1 : 0);

    if (!load_gl_functions()) {
        shutdown();
        return false;
    }

    if (!init_gl_resources()) {
        shutdown();
        return false;
    }

    initialized_ = true;
    gl_active_ = true;
    return true;
}

void RendererGL::shutdown() {
    if (gl_active_) {
        auto& g = gl();
        destroy_framebuffers();

        GLuint textures[] = {white_tex_, glow_tex_, disc_tex_, ring_tex_};
        for (GLuint t : textures) {
            if (t != 0) glDeleteTextures(1, &t);
        }
        white_tex_ = glow_tex_ = disc_tex_ = ring_tex_ = 0;

        if (batch_vbo_ != 0) g.delete_buffers(1, &batch_vbo_);
        if (batch_vao_ != 0) g.delete_vertex_arrays(1, &batch_vao_);
        if (quad_vbo_ != 0) g.delete_buffers(1, &quad_vbo_);
        if (quad_vao_ != 0) g.delete_vertex_arrays(1, &quad_vao_);
        batch_vbo_ = batch_vao_ = quad_vbo_ = quad_vao_ = 0;

        batch_shader_.destroy();
        bright_shader_.destroy();
        blur_shader_.destroy();
        composite_shader_.destroy();
    }

    if (gl_context_) {
        SDL_GL_DeleteContext(gl_context_);
        gl_context_ = nullptr;
    }
    if (window_) {
        SDL_DestroyWindow(window_);
        window_ = nullptr;
    }

    vertices_.clear();
    glow_vertices_.clear();
    vbo_vertex_offset_ = 0;
    initialized_ = false;
    gl_active_ = false;
}

bool RendererGL::init_gl_resources() {
    auto& g = gl();

    if (!batch_shader_.compile(kBatchVertSrc, kBatchFragSrc)) return false;
    if (!bright_shader_.compile(kQuadVertSrc, kBrightFragSrc)) return false;
    if (!blur_shader_.compile(kQuadVertSrc, kBlurFragSrc)) return false;
    if (!composite_shader_.compile(kQuadVertSrc, kCompositeFragSrc)) return false;

    // Dynamic 2D batch VAO/VBO (ring-buffer streaming with GL_STREAM_DRAW)
    g.gen_vertex_arrays(1, &batch_vao_);
    g.gen_buffers(1, &batch_vbo_);
    g.bind_vertex_array(batch_vao_);
    g.bind_buffer(GL_ARRAY_BUFFER, batch_vbo_);
    g.buffer_data(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(kMaxBatchVertices * sizeof(Vertex2D)), nullptr, GL_STREAM_DRAW);
    vbo_vertex_offset_ = 0;

    g.enable_vertex_attrib_array(0);
    g.vertex_attrib_pointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex2D), reinterpret_cast<const void*>(offsetof(Vertex2D, x)));
    g.enable_vertex_attrib_array(1);
    g.vertex_attrib_pointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex2D), reinterpret_cast<const void*>(offsetof(Vertex2D, u)));
    g.enable_vertex_attrib_array(2);
    g.vertex_attrib_pointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex2D), reinterpret_cast<const void*>(offsetof(Vertex2D, r)));
    g.bind_vertex_array(0);

    // Fullscreen quad VAO/VBO for post-processing
    const float quad_verts[] = {
        -1.0f, -1.0f, 0.0f, 0.0f,
         1.0f, -1.0f, 1.0f, 0.0f,
         1.0f,  1.0f, 1.0f, 1.0f,
        -1.0f, -1.0f, 0.0f, 0.0f,
         1.0f,  1.0f, 1.0f, 1.0f,
        -1.0f,  1.0f, 0.0f, 1.0f,
    };
    g.gen_vertex_arrays(1, &quad_vao_);
    g.gen_buffers(1, &quad_vbo_);
    g.bind_vertex_array(quad_vao_);
    g.bind_buffer(GL_ARRAY_BUFFER, quad_vbo_);
    g.buffer_data(GL_ARRAY_BUFFER, sizeof(quad_verts), quad_verts, GL_STATIC_DRAW);
    g.enable_vertex_attrib_array(0);
    g.vertex_attrib_pointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), nullptr);
    g.enable_vertex_attrib_array(1);
    g.vertex_attrib_pointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), reinterpret_cast<const void*>(2 * sizeof(float)));
    g.bind_vertex_array(0);

    if (!create_framebuffers()) {
        return false;
    }

    create_procedural_textures();
    return true;
}

bool RendererGL::create_framebuffers() {
    destroy_framebuffers();

    bloom_w_ = std::max(64, logical_w_ / 2);
    bloom_h_ = std::max(64, logical_h_ / 2);

    if (!create_fbo_target(scene_fbo_, scene_tex_, logical_w_, logical_h_, GL_RGBA16F)) {
        destroy_framebuffers();
        if (!create_fbo_target(scene_fbo_, scene_tex_, logical_w_, logical_h_, GL_RGBA8)) {
            return false;
        }
    }

    for (int i = 0; i < 2; ++i) {
        if (!create_fbo_target(bloom_fbo_[i], bloom_tex_[i], bloom_w_, bloom_h_, GL_RGBA16F)) {
            if (!create_fbo_target(bloom_fbo_[i], bloom_tex_[i], bloom_w_, bloom_h_, GL_RGBA8)) {
                return false;
            }
        }
    }
    return true;
}

void RendererGL::destroy_framebuffers() {
    if (!is_gl_loaded()) return;
    auto& g = gl();
    if (scene_fbo_ != 0) g.delete_framebuffers(1, &scene_fbo_);
    if (scene_tex_ != 0) glDeleteTextures(1, &scene_tex_);
    scene_fbo_ = scene_tex_ = 0;
    for (int i = 0; i < 2; ++i) {
        if (bloom_fbo_[i] != 0) g.delete_framebuffers(1, &bloom_fbo_[i]);
        if (bloom_tex_[i] != 0) glDeleteTextures(1, &bloom_tex_[i]);
        bloom_fbo_[i] = bloom_tex_[i] = 0;
    }
}

void RendererGL::create_procedural_textures() {
    const uint8_t white_px[4] = {255, 255, 255, 255};
    white_tex_ = create_rgba_texture(1, 1, white_px, false);

    constexpr int kSize = 64;
    constexpr float kHalf = kSize * 0.5f;
    std::vector<uint8_t> pixels(kSize * kSize * 4, 255);

    // Glow texture
    for (int y = 0; y < kSize; ++y) {
        for (int x = 0; x < kSize; ++x) {
            float dx = (static_cast<float>(x) + 0.5f - kHalf) / kHalf;
            float dy = (static_cast<float>(y) + 0.5f - kHalf) / kHalf;
            float dist = std::sqrt(dx * dx + dy * dy);
            float falloff = std::clamp(1.0f - dist, 0.0f, 1.0f);
            float a = std::pow(falloff, 2.2f);
            size_t idx = static_cast<size_t>((y * kSize + x) * 4);
            pixels[idx + 0] = 255;
            pixels[idx + 1] = 255;
            pixels[idx + 2] = 255;
            pixels[idx + 3] = clamp_u8(a * 255.0f);
        }
    }
    glow_tex_ = create_rgba_texture(kSize, kSize, pixels.data(), true);

    // Anti-aliased disc texture
    for (int y = 0; y < kSize; ++y) {
        for (int x = 0; x < kSize; ++x) {
            float dx = static_cast<float>(x) + 0.5f - kHalf;
            float dy = static_cast<float>(y) + 0.5f - kHalf;
            float dist = std::sqrt(dx * dx + dy * dy);
            float edge = std::clamp(kHalf - 1.0f - dist, 0.0f, 1.5f) / 1.5f;
            size_t idx = static_cast<size_t>((y * kSize + x) * 4);
            pixels[idx + 3] = clamp_u8(edge * 255.0f);
        }
    }
    disc_tex_ = create_rgba_texture(kSize, kSize, pixels.data(), true);

    // Anti-aliased ring texture
    const float ring_r = kHalf - 3.5f;
    for (int y = 0; y < kSize; ++y) {
        for (int x = 0; x < kSize; ++x) {
            float dx = static_cast<float>(x) + 0.5f - kHalf;
            float dy = static_cast<float>(y) + 0.5f - kHalf;
            float dist = std::abs(std::sqrt(dx * dx + dy * dy) - ring_r);
            float a = std::clamp(1.0f - dist / 2.2f, 0.0f, 1.0f);
            size_t idx = static_cast<size_t>((y * kSize + x) * 4);
            pixels[idx + 3] = clamp_u8(a * 255.0f);
        }
    }
    ring_tex_ = create_rgba_texture(kSize, kSize, pixels.data(), true);
}

GLuint RendererGL::create_rgba_texture(int width, int height, const uint8_t* rgba_pixels, bool linear) {
    if (!gl_active_ && !is_gl_loaded()) return 0;
    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba_pixels);
    GLint filter = linear ? GL_LINEAR : GL_NEAREST;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
    return tex;
}

void RendererGL::destroy_texture(GLuint tex_id) {
    if (tex_id != 0 && gl_active_) {
        glDeleteTextures(1, &tex_id);
    }
}

void RendererGL::begin_frame(Color3 void_color) {
    cur_stats_ = {};
    vertices_.clear();
    glow_vertices_.clear();
    cur_prim_ = PrimType::Triangles;
    cur_tex_ = white_tex_;
    cur_additive_ = false;

    if (!gl_active_) return;

    auto& g = gl();
    g.bind_framebuffer(GL_FRAMEBUFFER, scene_fbo_);
    glViewport(0, 0, logical_w_, logical_h_);
    glClearColor(void_color.rf(), void_color.gf(), void_color.bf(), 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

void RendererGL::submit_vertices(const Vertex2D* data, size_t count, PrimType prim, GLuint tex_id, bool additive) {
    if (count == 0) return;

    const auto t0 = std::chrono::steady_clock::now();
    cur_stats_.draw_calls++;
    cur_stats_.flushes++;
    cur_stats_.vertices_submitted += static_cast<uint32_t>(count);

    if (!gl_active_) {
        return;
    }

    auto& g = gl();
    const float w = static_cast<float>(logical_w_);
    const float h = static_cast<float>(logical_h_);
    // Orthographic projection mapping (0..w, 0..h) top-left origin -> NDC (-1..1)
    const float proj[16] = {
        2.0f / w,  0.0f,      0.0f, 0.0f,
        0.0f,     -2.0f / h,  0.0f, 0.0f,
        0.0f,      0.0f,     -1.0f, 0.0f,
       -1.0f,      1.0f,      0.0f, 1.0f,
    };

    batch_shader_.use();
    batch_shader_.set_mat4("uProj", proj);
    batch_shader_.set_int("uTex", 0);

    g.active_texture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex_id != 0 ? tex_id : white_tex_);

    if (additive) {
        glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    } else {
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    }

    g.bind_vertex_array(batch_vao_);
    g.bind_buffer(GL_ARRAY_BUFFER, batch_vbo_);

    const GLenum gl_mode = (prim == PrimType::Lines) ? GL_LINES : GL_TRIANGLES;
    size_t offset = 0;
    while (offset < count) {
        size_t chunk = std::min(count - offset, kMaxBatchVertices);
        if (prim == PrimType::Triangles && chunk == kMaxBatchVertices) {
            chunk -= chunk % 3;
        } else if (prim == PrimType::Lines && chunk == kMaxBatchVertices) {
            chunk -= chunk % 2;
        }

        // Ring-buffer streaming: orphan VBO only when wrapping around the end
        if (vbo_vertex_offset_ + chunk > kMaxBatchVertices) {
            g.buffer_data(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(kMaxBatchVertices * sizeof(Vertex2D)), nullptr, GL_STREAM_DRAW);
            vbo_vertex_offset_ = 0;
        }

        g.buffer_sub_data(
            GL_ARRAY_BUFFER,
            static_cast<GLintptr>(vbo_vertex_offset_ * sizeof(Vertex2D)),
            static_cast<GLsizeiptr>(chunk * sizeof(Vertex2D)),
            data + offset);
        glDrawArrays(gl_mode, static_cast<GLint>(vbo_vertex_offset_), static_cast<GLsizei>(chunk));
        vbo_vertex_offset_ += chunk;
        offset += chunk;
    }

    g.bind_vertex_array(0);
    const auto t1 = std::chrono::steady_clock::now();
    cur_stats_.flush_ms += std::chrono::duration<float, std::milli>(t1 - t0).count();
}

void RendererGL::flush() {
    if (vertices_.empty()) return;
    submit_vertices(vertices_.data(), vertices_.size(), cur_prim_, cur_tex_, cur_additive_);
    vertices_.clear();
}

void RendererGL::flush_glows() {
    if (glow_vertices_.empty()) return;
    flush();
    submit_vertices(glow_vertices_.data(), glow_vertices_.size(), PrimType::Triangles, glow_tex_, true);
    glow_vertices_.clear();
}

void RendererGL::end_frame() {
    flush();
    flush_glows();

    if (!gl_active_) {
        last_stats_ = cur_stats_;
        return;
    }

    auto& g = gl();
    glDisable(GL_BLEND);

    // 1. Multi-pass HDR Gaussian Bloom
    const auto bloom_t0 = std::chrono::steady_clock::now();
    GLuint active_bloom_tex = bloom_tex_[0];
    int executed_passes = 0;
    if (bloom_enabled_ && bloom_passes_ > 0) {
        g.bind_vertex_array(quad_vao_);

        // Bright-pass extract into bloom_fbo_[0]
        g.bind_framebuffer(GL_FRAMEBUFFER, bloom_fbo_[0]);
        glViewport(0, 0, bloom_w_, bloom_h_);
        bright_shader_.use();
        bright_shader_.set_int("uSceneTex", 0);
        bright_shader_.set_float("uThreshold", bloom_threshold_);
        g.active_texture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, scene_tex_);
        glDrawArrays(GL_TRIANGLES, 0, 6);

        // Separable H/V Gaussian blur ping-pong
        blur_shader_.use();
        blur_shader_.set_int("uImage", 0);
        const float inv_w = 1.0f / static_cast<float>(bloom_w_);
        const float inv_h = 1.0f / static_cast<float>(bloom_h_);

        for (int p = 0; p < bloom_passes_; ++p) {
            // Horizontal: [0] -> [1]
            g.bind_framebuffer(GL_FRAMEBUFFER, bloom_fbo_[1]);
            blur_shader_.set_vec2("uDirection", inv_w, 0.0f);
            glBindTexture(GL_TEXTURE_2D, bloom_tex_[0]);
            glDrawArrays(GL_TRIANGLES, 0, 6);

            // Vertical: [1] -> [0]
            g.bind_framebuffer(GL_FRAMEBUFFER, bloom_fbo_[0]);
            blur_shader_.set_vec2("uDirection", 0.0f, inv_h);
            glBindTexture(GL_TEXTURE_2D, bloom_tex_[1]);
            glDrawArrays(GL_TRIANGLES, 0, 6);
            ++executed_passes;
        }
        active_bloom_tex = bloom_tex_[0];
    } else {
        // Clear bloom buffer to black so composite shader adds 0
        g.bind_framebuffer(GL_FRAMEBUFFER, bloom_fbo_[0]);
        glViewport(0, 0, bloom_w_, bloom_h_);
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
    }
    const auto bloom_t1 = std::chrono::steady_clock::now();
    cur_stats_.bloom_ms = std::chrono::duration<float, std::milli>(bloom_t1 - bloom_t0).count();
    cur_stats_.bloom_passes = static_cast<uint32_t>(executed_passes);

    // 2. Post-Process Composite to Default Framebuffer with aspect-preserving letterboxing
    const auto swap_t0 = std::chrono::steady_clock::now();
    int win_w = logical_w_;
    int win_h = logical_h_;
    window_size(win_w, win_h);

    g.bind_framebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, win_w, win_h);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    Rect vp = compute_letterbox_viewport(win_w, win_h);
    glViewport(
        static_cast<GLint>(std::lround(vp.x)),
        static_cast<GLint>(std::lround(vp.y)),
        static_cast<GLsizei>(std::lround(vp.w)),
        static_cast<GLsizei>(std::lround(vp.h)));

    composite_shader_.use();
    composite_shader_.set_int("uSceneTex", 0);
    composite_shader_.set_int("uBloomTex", 1);
    composite_shader_.set_float("uBloomIntensity", bloom_enabled_ ? bloom_intensity_ : 0.0f);
    composite_shader_.set_float("uChromatic", chromatic_aberration_);
    composite_shader_.set_float("uVignette", vignette_enabled_ ? 1.0f : 0.0f);
    composite_shader_.set_float("uScanlines", scanlines_enabled_ ? 1.0f : 0.0f);
    composite_shader_.set_float("uLogicalHeight", static_cast<float>(logical_h_));

    g.active_texture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, scene_tex_);
    g.active_texture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, active_bloom_tex);

    g.bind_vertex_array(quad_vao_);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    g.bind_vertex_array(0);
    g.active_texture(GL_TEXTURE0);

    if (!pending_screenshot_path_.empty() && win_w > 0 && win_h > 0) {
        std::vector<uint8_t> rgba(static_cast<size_t>(win_w) * static_cast<size_t>(win_h) * 4);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, win_w, win_h, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
        std::vector<uint8_t> flipped(rgba.size());
        const size_t stride = static_cast<size_t>(win_w) * 4;
        for (int y = 0; y < win_h; ++y) {
            std::memcpy(
                flipped.data() + static_cast<size_t>(y) * stride,
                rgba.data() + static_cast<size_t>(win_h - 1 - y) * stride,
                stride);
        }
        stbi_write_png(pending_screenshot_path_.c_str(), win_w, win_h, 4, flipped.data(), static_cast<int>(stride));
        pending_screenshot_path_.clear();
    }

    SDL_GL_SwapWindow(window_);
    const auto swap_t1 = std::chrono::steady_clock::now();
    cur_stats_.swap_ms = std::chrono::duration<float, std::milli>(swap_t1 - swap_t0).count();
    last_stats_ = cur_stats_;
}

void RendererGL::ensure_batch(PrimType prim, GLuint tex_id, bool additive) {
    GLuint resolved = tex_id != 0 ? tex_id : white_tex_;
    if (!vertices_.empty() && (cur_prim_ != prim || cur_tex_ != resolved || cur_additive_ != additive)) {
        flush();
    }
    cur_prim_ = prim;
    cur_tex_ = resolved;
    cur_additive_ = additive;
}

void RendererGL::push_quad(float x0, float y0, float x1, float y1,
                           float u0, float v0, float u1, float v1,
                           float r, float g, float b, float a) {
    vertices_.push_back({x0, y0, u0, v0, r, g, b, a});
    vertices_.push_back({x1, y0, u1, v0, r, g, b, a});
    vertices_.push_back({x1, y1, u1, v1, r, g, b, a});
    vertices_.push_back({x0, y0, u0, v0, r, g, b, a});
    vertices_.push_back({x1, y1, u1, v1, r, g, b, a});
    vertices_.push_back({x0, y1, u0, v1, r, g, b, a});
}

void RendererGL::draw_point(Vec2 pos, Color3 col, float alpha, bool additive) {
    if (alpha <= 0.5f) return;
    fill_rect({pos.x - 0.5f, pos.y - 0.5f, 1.0f, 1.0f}, col, alpha, additive);
}

void RendererGL::draw_line(Vec2 p1, Vec2 p2, Color3 col, float width, float alpha,
                           bool additive, float hdr_scale, bool force_line) {
    if (alpha <= 0.5f) return;
    const float r = col.rf() * hdr_scale;
    const float g = col.gf() * hdr_scale;
    const float b = col.bf() * hdr_scale;
    const float a = std::clamp(u8_to_f(clamp_u8(alpha)), 0.0f, 1.0f);

    if (force_line) {
        ensure_batch(PrimType::Lines, white_tex_, additive);
        vertices_.push_back({p1.x, p1.y, 0.5f, 0.5f, r, g, b, a});
        vertices_.push_back({p2.x, p2.y, 0.5f, 0.5f, r, g, b, a});
        return;
    }

    const float dx = p2.x - p1.x;
    const float dy = p2.y - p1.y;
    const float len = std::sqrt(dx * dx + dy * dy);
    if (len < 1e-4f) return;

    const float hw = std::max(1.0f, width) * 0.5f;
    const float nx = (-dy / len) * hw;
    const float ny = (dx / len) * hw;

    ensure_batch(PrimType::Triangles, white_tex_, additive);
    vertices_.push_back({p1.x + nx, p1.y + ny, 0.5f, 0.5f, r, g, b, a});
    vertices_.push_back({p2.x + nx, p2.y + ny, 0.5f, 0.5f, r, g, b, a});
    vertices_.push_back({p2.x - nx, p2.y - ny, 0.5f, 0.5f, r, g, b, a});
    vertices_.push_back({p1.x + nx, p1.y + ny, 0.5f, 0.5f, r, g, b, a});
    vertices_.push_back({p2.x - nx, p2.y - ny, 0.5f, 0.5f, r, g, b, a});
    vertices_.push_back({p1.x - nx, p1.y - ny, 0.5f, 0.5f, r, g, b, a});
}

void RendererGL::draw_lines(std::span<const Vec2> pts, Color3 col, bool closed,
                            float width, float alpha, bool additive, float hdr_scale) {
    const size_t n = pts.size();
    if (n < 2 || alpha <= 0.5f) return;
    const size_t count = (closed && n >= 3) ? n : (n - 1);
    for (size_t i = 0; i < count; ++i) {
        draw_line(pts[i], pts[(i + 1) % n], col, width, alpha, additive, hdr_scale);
    }
}

void RendererGL::draw_poly(std::span<const Vec2> pts, Color3 col, float width,
                           float alpha, bool additive, float hdr_scale) {
    draw_lines(pts, col, true, width, alpha, additive, hdr_scale);
}

void RendererGL::fill_poly(std::span<const Vec2> pts, Color3 col, float alpha,
                           bool additive, float hdr_scale) {
    const size_t n = pts.size();
    if (n < 3 || alpha <= 0.5f) return;

    float cx = 0.0f;
    float cy = 0.0f;
    for (const auto& p : pts) {
        cx += p.x;
        cy += p.y;
    }
    cx /= static_cast<float>(n);
    cy /= static_cast<float>(n);

    const float r = col.rf() * hdr_scale;
    const float g = col.gf() * hdr_scale;
    const float b = col.bf() * hdr_scale;
    const float a = std::clamp(u8_to_f(clamp_u8(alpha)), 0.0f, 1.0f);

    ensure_batch(PrimType::Triangles, white_tex_, additive);
    for (size_t i = 0; i < n; ++i) {
        const Vec2& p1 = pts[i];
        const Vec2& p2 = pts[(i + 1) % n];
        vertices_.push_back({cx, cy, 0.5f, 0.5f, r, g, b, a});
        vertices_.push_back({p1.x, p1.y, 0.5f, 0.5f, r, g, b, a});
        vertices_.push_back({p2.x, p2.y, 0.5f, 0.5f, r, g, b, a});
    }
}

void RendererGL::draw_circle(Vec2 pos, float radius, Color3 col, float width,
                             float alpha, bool additive, float hdr_scale) {
    if (radius <= 0.5f || alpha <= 0.5f) return;
    if (radius <= 3.0f) {
        fill_circle(pos, radius, col, alpha, additive, hdr_scale);
        return;
    }

    // Always emit white_tex_ Triangles so circles never break active geometry batches
    const int segs = radius < 16.0f ? 14 : (radius < 40.0f ? 20 : (radius < 110.0f ? 28 : 36));
    Vec2 ring_pts[36];
    for (int i = 0; i < segs; ++i) {
        const float ang = kTwoPi * static_cast<float>(i) / static_cast<float>(segs);
        ring_pts[i] = {pos.x + std::cos(ang) * radius, pos.y + std::sin(ang) * radius};
    }
    draw_lines(std::span<const Vec2>(ring_pts, static_cast<size_t>(segs)), col, true, width, alpha, additive, hdr_scale);
}

void RendererGL::fill_circle(Vec2 pos, float radius, Color3 col, float alpha,
                             bool additive, float hdr_scale) {
    if (radius <= 0.5f || alpha <= 0.5f) return;

    // Emit white_tex_ Triangles fan so filled circles batch seamlessly with all geometry
    const int segs = radius < 6.0f ? 10 : (radius < 20.0f ? 14 : 20);
    Vec2 pts[20];
    for (int i = 0; i < segs; ++i) {
        const float ang = kTwoPi * static_cast<float>(i) / static_cast<float>(segs);
        pts[i] = {pos.x + std::cos(ang) * radius, pos.y + std::sin(ang) * radius};
    }
    fill_poly(std::span<const Vec2>(pts, static_cast<size_t>(segs)), col, alpha, additive, hdr_scale);
}

void RendererGL::draw_rect(Rect rect, Color3 col, float width, float alpha,
                           bool additive, float hdr_scale) {
    const Vec2 pts[4] = {
        {rect.x, rect.y},
        {rect.x + rect.w, rect.y},
        {rect.x + rect.w, rect.y + rect.h},
        {rect.x, rect.y + rect.h},
    };
    draw_poly(pts, col, width, alpha, additive, hdr_scale);
}

void RendererGL::fill_rect(Rect rect, Color3 col, float alpha,
                           bool additive, float hdr_scale) {
    if (alpha <= 0.5f || rect.w <= 0.0f || rect.h <= 0.0f) return;
    const float r = col.rf() * hdr_scale;
    const float g = col.gf() * hdr_scale;
    const float b = col.bf() * hdr_scale;
    const float a = std::clamp(u8_to_f(clamp_u8(alpha)), 0.0f, 1.0f);

    ensure_batch(PrimType::Triangles, white_tex_, additive);
    push_quad(rect.x, rect.y, rect.x + rect.w, rect.y + rect.h,
              0.5f, 0.5f, 0.5f, 0.5f, r, g, b, a);
}

void RendererGL::draw_textured_quad(GLuint tex_id, Rect dst_rect, Rect uv_rect,
                                    Color3 tint, float alpha, bool additive, float hdr_scale) {
    if (alpha <= 0.5f || dst_rect.w <= 0.0f || dst_rect.h <= 0.0f) return;
    const float r = tint.rf() * hdr_scale;
    const float g = tint.gf() * hdr_scale;
    const float b = tint.bf() * hdr_scale;
    const float a = std::clamp(u8_to_f(clamp_u8(alpha)), 0.0f, 1.0f);

    ensure_batch(PrimType::Triangles, tex_id != 0 ? tex_id : white_tex_, additive);
    push_quad(dst_rect.x, dst_rect.y, dst_rect.x + dst_rect.w, dst_rect.y + dst_rect.h,
              uv_rect.x, uv_rect.y, uv_rect.x + uv_rect.w, uv_rect.y + uv_rect.h,
              r, g, b, a);
}

void RendererGL::blit_glow(Vec2 pos, Color3 col, float radius, float alpha) {
    if (radius <= 1.0f || alpha <= 0.5f) return;
    const float r = col.rf();
    const float g = col.gf();
    const float b = col.bf();
    const float a = std::clamp(u8_to_f(clamp_u8(alpha)), 0.0f, 1.0f);

    // Queue into deferred glow_vertices_ so glows never break active white_tex_ geometry batches
    const float x0 = pos.x - radius;
    const float y0 = pos.y - radius;
    const float x1 = pos.x + radius;
    const float y1 = pos.y + radius;
    glow_vertices_.push_back({x0, y0, 0.0f, 0.0f, r, g, b, a});
    glow_vertices_.push_back({x1, y0, 1.0f, 0.0f, r, g, b, a});
    glow_vertices_.push_back({x1, y1, 1.0f, 1.0f, r, g, b, a});
    glow_vertices_.push_back({x0, y0, 0.0f, 0.0f, r, g, b, a});
    glow_vertices_.push_back({x1, y1, 1.0f, 1.0f, r, g, b, a});
    glow_vertices_.push_back({x0, y1, 0.0f, 1.0f, r, g, b, a});
}

void RendererGL::set_quality(std::string_view quality_id) {
    const QualityPreset& preset = get_quality_preset(quality_id);
    bloom_enabled_ = preset.glow_enabled;
    vignette_enabled_ = preset.vignette;
    scanlines_enabled_ = preset.scanlines;
    if (preset.id == "low") {
        bloom_passes_ = 0;
        bloom_intensity_ = 0.0f;
    } else if (preset.id == "medium") {
        bloom_passes_ = 1;
        bloom_intensity_ = 0.55f;
    } else if (preset.id == "ultra") {
        bloom_passes_ = 3;
        bloom_intensity_ = 0.85f;
    } else {
        bloom_passes_ = 2;
        bloom_intensity_ = 0.72f;
    }
}

void RendererGL::set_bloom_passes(int passes) {
    bloom_passes_ = std::clamp(passes, 0, 4);
}

void RendererGL::set_vsync(bool vsync) {
    vsync_ = vsync;
    if (gl_active_) {
        SDL_GL_SetSwapInterval(vsync_ ? 1 : 0);
    }
}

bool RendererGL::toggle_fullscreen() {
    fullscreen_ = !fullscreen_;
    if (window_) {
        if (fullscreen_) {
            SDL_GetWindowSize(window_, &windowed_w_, &windowed_h_);
            SDL_SetWindowFullscreen(window_, SDL_WINDOW_FULLSCREEN_DESKTOP);
        } else {
            SDL_SetWindowFullscreen(window_, 0);
            SDL_SetWindowSize(window_, windowed_w_, windowed_h_);
        }
    }
    return fullscreen_;
}

void RendererGL::window_size(int& out_w, int& out_h) const {
    if (window_) {
        SDL_GL_GetDrawableSize(window_, &out_w, &out_h);
        out_w = std::max(1, out_w);
        out_h = std::max(1, out_h);
    } else {
        out_w = windowed_w_;
        out_h = windowed_h_;
    }
}

Rect RendererGL::compute_letterbox_viewport(int win_w, int win_h) const {
    const float target_aspect = static_cast<float>(logical_w_) / static_cast<float>(logical_h_);
    const float win_aspect = static_cast<float>(win_w) / static_cast<float>(win_h);
    float vp_w = static_cast<float>(win_w);
    float vp_h = static_cast<float>(win_h);
    float vp_x = 0.0f;
    float vp_y = 0.0f;

    if (win_aspect > target_aspect) {
        vp_w = vp_h * target_aspect;
        vp_x = (static_cast<float>(win_w) - vp_w) * 0.5f;
    } else if (win_aspect < target_aspect) {
        vp_h = vp_w / target_aspect;
        vp_y = (static_cast<float>(win_h) - vp_h) * 0.5f;
    }
    return {vp_x, vp_y, vp_w, vp_h};
}

Vec2 RendererGL::map_window_pos(Vec2 raw_pos) const {
    int win_w = logical_w_;
    int win_h = logical_h_;
    if (window_) {
        SDL_GetWindowSize(window_, &win_w, &win_h);
        win_w = std::max(1, win_w);
        win_h = std::max(1, win_h);
    }
    const Rect vp = compute_letterbox_viewport(win_w, win_h);
    // Note: vp.y is in GL bottom-up coords, which has the same top/bottom margin symmetry as top-down window coords
    const float lx = ((raw_pos.x - vp.x) / std::max(1.0f, vp.w)) * static_cast<float>(logical_w_);
    const float ly = ((raw_pos.y - vp.y) / std::max(1.0f, vp.h)) * static_cast<float>(logical_h_);
    return {
        std::clamp(lx, 0.0f, static_cast<float>(logical_w_)),
        std::clamp(ly, 0.0f, static_cast<float>(logical_h_)),
    };
}

}  // namespace nd::gfx
