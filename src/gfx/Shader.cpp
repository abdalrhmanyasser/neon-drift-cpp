#include "gfx/Shader.hpp"

#include <utility>
#include <vector>

namespace nd::gfx {

namespace {

GLuint compile_stage(GLenum type, const char* src, std::string* out_error) {
    auto& g = gl();
    GLuint shader = g.create_shader(type);
    if (shader == 0) {
        if (out_error) *out_error = "glCreateShader returned 0";
        return 0;
    }
    g.shader_source(shader, 1, &src, nullptr);
    g.compile_shader(shader);

    GLint status = 0;
    g.get_shader_iv(shader, GL_COMPILE_STATUS, &status);
    if (!status) {
        GLint len = 0;
        g.get_shader_iv(shader, GL_INFO_LOG_LENGTH, &len);
        std::string log(len > 1 ? static_cast<size_t>(len) : 1, '\0');
        if (len > 1) {
            g.get_shader_info_log(shader, len, nullptr, log.data());
        }
        if (out_error) {
            *out_error = (type == GL_VERTEX_SHADER ? "Vertex shader error: " : "Fragment shader error: ") + log;
        }
        g.delete_shader(shader);
        return 0;
    }
    return shader;
}

}  // namespace

Shader::~Shader() {
    destroy();
}

Shader::Shader(Shader&& other) noexcept
    : program_(std::exchange(other.program_, 0))
    , uniform_cache_(std::move(other.uniform_cache_)) {}

Shader& Shader::operator=(Shader&& other) noexcept {
    if (this != &other) {
        destroy();
        program_ = std::exchange(other.program_, 0);
        uniform_cache_ = std::move(other.uniform_cache_);
    }
    return *this;
}

bool Shader::compile(const char* vertex_src, const char* fragment_src, std::string* out_error) {
    destroy();
    if (!is_gl_loaded()) {
        if (out_error) *out_error = "OpenGL functions not loaded";
        return false;
    }

    GLuint vs = compile_stage(GL_VERTEX_SHADER, vertex_src, out_error);
    if (vs == 0) return false;

    GLuint fs = compile_stage(GL_FRAGMENT_SHADER, fragment_src, out_error);
    if (fs == 0) {
        gl().delete_shader(vs);
        return false;
    }

    auto& g = gl();
    GLuint prog = g.create_program();
    g.attach_shader(prog, vs);
    g.attach_shader(prog, fs);
    g.link_program(prog);

    g.delete_shader(vs);
    g.delete_shader(fs);

    GLint status = 0;
    g.get_program_iv(prog, GL_LINK_STATUS, &status);
    if (!status) {
        GLint len = 0;
        g.get_program_iv(prog, GL_INFO_LOG_LENGTH, &len);
        std::string log(len > 1 ? static_cast<size_t>(len) : 1, '\0');
        if (len > 1) {
            g.get_program_info_log(prog, len, nullptr, log.data());
        }
        if (out_error) *out_error = "Shader link error: " + log;
        g.delete_program(prog);
        return false;
    }

    program_ = prog;
    return true;
}

void Shader::destroy() {
    if (program_ != 0 && is_gl_loaded() && gl().delete_program) {
        gl().delete_program(program_);
    }
    program_ = 0;
    uniform_cache_.clear();
}

void Shader::use() const {
    if (program_ != 0 && is_gl_loaded()) {
        gl().use_program(program_);
    }
}

GLint Shader::uniform_location(const char* name) const {
    if (program_ == 0 || !name) return -1;
    auto it = uniform_cache_.find(name);
    if (it != uniform_cache_.end()) {
        return it->second;
    }
    GLint loc = gl().get_uniform_location(program_, name);
    uniform_cache_.emplace(name, loc);
    return loc;
}

void Shader::set_int(const char* name, int value) const {
    GLint loc = uniform_location(name);
    if (loc >= 0) gl().uniform_1i(loc, value);
}

void Shader::set_float(const char* name, float value) const {
    GLint loc = uniform_location(name);
    if (loc >= 0) gl().uniform_1f(loc, value);
}

void Shader::set_vec2(const char* name, float x, float y) const {
    GLint loc = uniform_location(name);
    if (loc >= 0) gl().uniform_2f(loc, x, y);
}

void Shader::set_vec3(const char* name, float x, float y, float z) const {
    GLint loc = uniform_location(name);
    if (loc >= 0) gl().uniform_3f(loc, x, y, z);
}

void Shader::set_vec4(const char* name, float x, float y, float z, float w) const {
    GLint loc = uniform_location(name);
    if (loc >= 0) gl().uniform_4f(loc, x, y, z, w);
}

void Shader::set_mat4(const char* name, const float* mat4x4) const {
    GLint loc = uniform_location(name);
    if (loc >= 0) gl().uniform_matrix_4fv(loc, 1, GL_FALSE, mat4x4);
}

}  // namespace nd::gfx
