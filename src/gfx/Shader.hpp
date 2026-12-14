#pragma once

#include "gfx/GlLoader.hpp"

#include <string>
#include <unordered_map>

namespace nd::gfx {

/// RAII OpenGL 3.3 Core GLSL shader program wrapper with cached uniform lookups.
class Shader {
public:
    Shader() = default;
    ~Shader();

    Shader(const Shader&) = delete;
    Shader& operator=(const Shader&) = delete;
    Shader(Shader&& other) noexcept;
    Shader& operator=(Shader&& other) noexcept;

    /// Compile and link vertex + fragment shader sources.
    /// Returns false on error and populates `out_error` if non-null.
    bool compile(const char* vertex_src, const char* fragment_src, std::string* out_error = nullptr);

    void destroy();
    void use() const;

    bool is_valid() const { return program_ != 0; }
    GLuint id() const { return program_; }

    GLint uniform_location(const char* name) const;

    void set_int(const char* name, int value) const;
    void set_float(const char* name, float value) const;
    void set_vec2(const char* name, float x, float y) const;
    void set_vec3(const char* name, float x, float y, float z) const;
    void set_vec4(const char* name, float x, float y, float z, float w) const;
    void set_mat4(const char* name, const float* mat4x4) const;

private:
    GLuint program_ = 0;
    mutable std::unordered_map<std::string, GLint> uniform_cache_;
};

}  // namespace nd::gfx
