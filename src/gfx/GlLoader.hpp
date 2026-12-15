#pragma once

#include <cstddef>
#include <cstdint>

#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#  define ND_APIENTRY APIENTRY
#else
#  define ND_APIENTRY
#endif

#include <GL/gl.h>

namespace nd::gfx {

// OpenGL 3.3 Core types not present in Windows' legacy <GL/gl.h>
using GLchar = char;
using GLsizeiptr = std::ptrdiff_t;
using GLintptr = std::ptrdiff_t;

// Constants (OpenGL 1.2 - 3.3 Core)
#ifndef GL_CLAMP_TO_EDGE
#  define GL_CLAMP_TO_EDGE 0x812F
#endif
#ifndef GL_TEXTURE0
#  define GL_TEXTURE0 0x84C0
#endif
#ifndef GL_TEXTURE1
#  define GL_TEXTURE1 0x84C1
#endif
#ifndef GL_TEXTURE2
#  define GL_TEXTURE2 0x84C2
#endif
#ifndef GL_TEXTURE3
#  define GL_TEXTURE3 0x84C3
#endif
#ifndef GL_ARRAY_BUFFER
#  define GL_ARRAY_BUFFER 0x8892
#endif
#ifndef GL_ELEMENT_ARRAY_BUFFER
#  define GL_ELEMENT_ARRAY_BUFFER 0x8893
#endif
#ifndef GL_STATIC_DRAW
#  define GL_STATIC_DRAW 0x88E4
#endif
#ifndef GL_DYNAMIC_DRAW
#  define GL_DYNAMIC_DRAW 0x88E8
#endif
#ifndef GL_STREAM_DRAW
#  define GL_STREAM_DRAW 0x88E0
#endif
#ifndef GL_FRAGMENT_SHADER
#  define GL_FRAGMENT_SHADER 0x8B30
#endif
#ifndef GL_VERTEX_SHADER
#  define GL_VERTEX_SHADER 0x8B31
#endif
#ifndef GL_COMPILE_STATUS
#  define GL_COMPILE_STATUS 0x8B81
#endif
#ifndef GL_LINK_STATUS
#  define GL_LINK_STATUS 0x8B82
#endif
#ifndef GL_INFO_LOG_LENGTH
#  define GL_INFO_LOG_LENGTH 0x8B84
#endif
#ifndef GL_RGBA16F
#  define GL_RGBA16F 0x881A
#endif
#ifndef GL_RGBA8
#  define GL_RGBA8 0x8058
#endif
#ifndef GL_FRAMEBUFFER
#  define GL_FRAMEBUFFER 0x8D40
#endif
#ifndef GL_READ_FRAMEBUFFER
#  define GL_READ_FRAMEBUFFER 0x8CA8
#endif
#ifndef GL_DRAW_FRAMEBUFFER
#  define GL_DRAW_FRAMEBUFFER 0x8CA9
#endif
#ifndef GL_COLOR_ATTACHMENT0
#  define GL_COLOR_ATTACHMENT0 0x8CE0
#endif
#ifndef GL_FRAMEBUFFER_COMPLETE
#  define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#endif
#ifndef GL_MULTISAMPLE
#  define GL_MULTISAMPLE 0x809D
#endif
#ifndef GL_FUNC_ADD
#  define GL_FUNC_ADD 0x8006
#endif
#ifndef GL_MAX
#  define GL_MAX 0x8008
#endif

// Function pointer typedefs
using PFNGLGENVERTEXARRAYSPROC = void(ND_APIENTRY*)(GLsizei, GLuint*);
using PFNGLBINDVERTEXARRAYPROC = void(ND_APIENTRY*)(GLuint);
using PFNGLDELETEVERTEXARRAYSPROC = void(ND_APIENTRY*)(GLsizei, const GLuint*);

using PFNGLGENBUFFERSPROC = void(ND_APIENTRY*)(GLsizei, GLuint*);
using PFNGLBINDBUFFERPROC = void(ND_APIENTRY*)(GLenum, GLuint);
using PFNGLBUFFERDATAPROC = void(ND_APIENTRY*)(GLenum, GLsizeiptr, const void*, GLenum);
using PFNGLBUFFERSUBDATAPROC = void(ND_APIENTRY*)(GLenum, GLintptr, GLsizeiptr, const void*);
using PFNGLDELETEBUFFERSPROC = void(ND_APIENTRY*)(GLsizei, const GLuint*);

using PFNGLENABLEVERTEXATTRIBARRAYPROC = void(ND_APIENTRY*)(GLuint);
using PFNGLVERTEXATTRIBPOINTERPROC = void(ND_APIENTRY*)(GLuint, GLint, GLenum, GLboolean, GLsizei, const void*);

using PFNGLCREATESHADERPROC = GLuint(ND_APIENTRY*)(GLenum);
using PFNGLSHADERSOURCEPROC = void(ND_APIENTRY*)(GLuint, GLsizei, const GLchar* const*, const GLint*);
using PFNGLCOMPILESHADERPROC = void(ND_APIENTRY*)(GLuint);
using PFNGLGETSHADERIVPROC = void(ND_APIENTRY*)(GLuint, GLenum, GLint*);
using PFNGLGETSHADERINFOLOGPROC = void(ND_APIENTRY*)(GLuint, GLsizei, GLsizei*, GLchar*);
using PFNGLDELETESHADERPROC = void(ND_APIENTRY*)(GLuint);

using PFNGLCREATEPROGRAMPROC = GLuint(ND_APIENTRY*)();
using PFNGLATTACHSHADERPROC = void(ND_APIENTRY*)(GLuint, GLuint);
using PFNGLLINKPROGRAMPROC = void(ND_APIENTRY*)(GLuint);
using PFNGLGETPROGRAMIVPROC = void(ND_APIENTRY*)(GLuint, GLenum, GLint*);
using PFNGLGETPROGRAMINFOLOGPROC = void(ND_APIENTRY*)(GLuint, GLsizei, GLsizei*, GLchar*);
using PFNGLUSEPROGRAMPROC = void(ND_APIENTRY*)(GLuint);
using PFNGLDELETEPROGRAMPROC = void(ND_APIENTRY*)(GLuint);

using PFNGLGETUNIFORMLOCATIONPROC = GLint(ND_APIENTRY*)(GLuint, const GLchar*);
using PFNGLUNIFORM1IPROC = void(ND_APIENTRY*)(GLint, GLint);
using PFNGLUNIFORM1FPROC = void(ND_APIENTRY*)(GLint, GLfloat);
using PFNGLUNIFORM2FPROC = void(ND_APIENTRY*)(GLint, GLfloat, GLfloat);
using PFNGLUNIFORM3FPROC = void(ND_APIENTRY*)(GLint, GLfloat, GLfloat, GLfloat);
using PFNGLUNIFORM4FPROC = void(ND_APIENTRY*)(GLint, GLfloat, GLfloat, GLfloat, GLfloat);
using PFNGLUNIFORMMATRIX4FVPROC = void(ND_APIENTRY*)(GLint, GLsizei, GLboolean, const GLfloat*);

using PFNGLGENFRAMEBUFFERSPROC = void(ND_APIENTRY*)(GLsizei, GLuint*);
using PFNGLBINDFRAMEBUFFERPROC = void(ND_APIENTRY*)(GLenum, GLuint);
using PFNGLFRAMEBUFFERTEXTURE2DPROC = void(ND_APIENTRY*)(GLenum, GLenum, GLenum, GLuint, GLint);
using PFNGLCHECKFRAMEBUFFERSTATUSPROC = GLenum(ND_APIENTRY*)(GLenum);
using PFNGLDELETEFRAMEBUFFERSPROC = void(ND_APIENTRY*)(GLsizei, const GLuint*);

using PFNGLACTIVETEXTUREPROC = void(ND_APIENTRY*)(GLenum);
using PFNGLBLENDFUNCSEPARATEPROC = void(ND_APIENTRY*)(GLenum, GLenum, GLenum, GLenum);

struct GLProcs {
    PFNGLGENVERTEXARRAYSPROC gen_vertex_arrays = nullptr;
    PFNGLBINDVERTEXARRAYPROC bind_vertex_array = nullptr;
    PFNGLDELETEVERTEXARRAYSPROC delete_vertex_arrays = nullptr;

    PFNGLGENBUFFERSPROC gen_buffers = nullptr;
    PFNGLBINDBUFFERPROC bind_buffer = nullptr;
    PFNGLBUFFERDATAPROC buffer_data = nullptr;
    PFNGLBUFFERSUBDATAPROC buffer_sub_data = nullptr;
    PFNGLDELETEBUFFERSPROC delete_buffers = nullptr;

    PFNGLENABLEVERTEXATTRIBARRAYPROC enable_vertex_attrib_array = nullptr;
    PFNGLVERTEXATTRIBPOINTERPROC vertex_attrib_pointer = nullptr;

    PFNGLCREATESHADERPROC create_shader = nullptr;
    PFNGLSHADERSOURCEPROC shader_source = nullptr;
    PFNGLCOMPILESHADERPROC compile_shader = nullptr;
    PFNGLGETSHADERIVPROC get_shader_iv = nullptr;
    PFNGLGETSHADERINFOLOGPROC get_shader_info_log = nullptr;
    PFNGLDELETESHADERPROC delete_shader = nullptr;

    PFNGLCREATEPROGRAMPROC create_program = nullptr;
    PFNGLATTACHSHADERPROC attach_shader = nullptr;
    PFNGLLINKPROGRAMPROC link_program = nullptr;
    PFNGLGETPROGRAMIVPROC get_program_iv = nullptr;
    PFNGLGETPROGRAMINFOLOGPROC get_program_info_log = nullptr;
    PFNGLUSEPROGRAMPROC use_program = nullptr;
    PFNGLDELETEPROGRAMPROC delete_program = nullptr;

    PFNGLGETUNIFORMLOCATIONPROC get_uniform_location = nullptr;
    PFNGLUNIFORM1IPROC uniform_1i = nullptr;
    PFNGLUNIFORM1FPROC uniform_1f = nullptr;
    PFNGLUNIFORM2FPROC uniform_2f = nullptr;
    PFNGLUNIFORM3FPROC uniform_3f = nullptr;
    PFNGLUNIFORM4FPROC uniform_4f = nullptr;
    PFNGLUNIFORMMATRIX4FVPROC uniform_matrix_4fv = nullptr;

    PFNGLGENFRAMEBUFFERSPROC gen_framebuffers = nullptr;
    PFNGLBINDFRAMEBUFFERPROC bind_framebuffer = nullptr;
    PFNGLFRAMEBUFFERTEXTURE2DPROC framebuffer_texture_2d = nullptr;
    PFNGLCHECKFRAMEBUFFERSTATUSPROC check_framebuffer_status = nullptr;
    PFNGLDELETEFRAMEBUFFERSPROC delete_framebuffers = nullptr;

    PFNGLACTIVETEXTUREPROC active_texture = nullptr;
    PFNGLBLENDFUNCSEPARATEPROC blend_func_separate = nullptr;
};

/// Global table of loaded OpenGL 3.3 Core function pointers.
GLProcs& gl();

/// Load all OpenGL 3.3 Core functions via SDL_GL_GetProcAddress.
/// Returns true if all required entry points were resolved.
bool load_gl_functions();

/// Returns true if load_gl_functions() has succeeded.
bool is_gl_loaded();

}  // namespace nd::gfx
