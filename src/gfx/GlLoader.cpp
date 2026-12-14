#include "gfx/GlLoader.hpp"

#include <SDL.h>

namespace nd::gfx {

namespace {

GLProcs g_procs;
bool g_loaded = false;

template <typename Fn>
bool load_proc(Fn& out, const char* name) {
    out = reinterpret_cast<Fn>(SDL_GL_GetProcAddress(name));
    return out != nullptr;
}

}  // namespace

GLProcs& gl() {
    return g_procs;
}

bool is_gl_loaded() {
    return g_loaded;
}

bool load_gl_functions() {
    bool ok = true;
    ok &= load_proc(g_procs.gen_vertex_arrays, "glGenVertexArrays");
    ok &= load_proc(g_procs.bind_vertex_array, "glBindVertexArray");
    ok &= load_proc(g_procs.delete_vertex_arrays, "glDeleteVertexArrays");

    ok &= load_proc(g_procs.gen_buffers, "glGenBuffers");
    ok &= load_proc(g_procs.bind_buffer, "glBindBuffer");
    ok &= load_proc(g_procs.buffer_data, "glBufferData");
    ok &= load_proc(g_procs.buffer_sub_data, "glBufferSubData");
    ok &= load_proc(g_procs.delete_buffers, "glDeleteBuffers");

    ok &= load_proc(g_procs.enable_vertex_attrib_array, "glEnableVertexAttribArray");
    ok &= load_proc(g_procs.vertex_attrib_pointer, "glVertexAttribPointer");

    ok &= load_proc(g_procs.create_shader, "glCreateShader");
    ok &= load_proc(g_procs.shader_source, "glShaderSource");
    ok &= load_proc(g_procs.compile_shader, "glCompileShader");
    ok &= load_proc(g_procs.get_shader_iv, "glGetShaderiv");
    ok &= load_proc(g_procs.get_shader_info_log, "glGetShaderInfoLog");
    ok &= load_proc(g_procs.delete_shader, "glDeleteShader");

    ok &= load_proc(g_procs.create_program, "glCreateProgram");
    ok &= load_proc(g_procs.attach_shader, "glAttachShader");
    ok &= load_proc(g_procs.link_program, "glLinkProgram");
    ok &= load_proc(g_procs.get_program_iv, "glGetProgramiv");
    ok &= load_proc(g_procs.get_program_info_log, "glGetProgramInfoLog");
    ok &= load_proc(g_procs.use_program, "glUseProgram");
    ok &= load_proc(g_procs.delete_program, "glDeleteProgram");

    ok &= load_proc(g_procs.get_uniform_location, "glGetUniformLocation");
    ok &= load_proc(g_procs.uniform_1i, "glUniform1i");
    ok &= load_proc(g_procs.uniform_1f, "glUniform1f");
    ok &= load_proc(g_procs.uniform_2f, "glUniform2f");
    ok &= load_proc(g_procs.uniform_3f, "glUniform3f");
    ok &= load_proc(g_procs.uniform_4f, "glUniform4f");
    ok &= load_proc(g_procs.uniform_matrix_4fv, "glUniformMatrix4fv");

    ok &= load_proc(g_procs.gen_framebuffers, "glGenFramebuffers");
    ok &= load_proc(g_procs.bind_framebuffer, "glBindFramebuffer");
    ok &= load_proc(g_procs.framebuffer_texture_2d, "glFramebufferTexture2D");
    ok &= load_proc(g_procs.check_framebuffer_status, "glCheckFramebufferStatus");
    ok &= load_proc(g_procs.delete_framebuffers, "glDeleteFramebuffers");

    ok &= load_proc(g_procs.active_texture, "glActiveTexture");
    ok &= load_proc(g_procs.blend_func_separate, "glBlendFuncSeparate");

    g_loaded = ok;
    return ok;
}

}  // namespace nd::gfx
