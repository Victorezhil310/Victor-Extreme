#pragma once

#if defined(__ANDROID__)
#include <GLES3/gl32.h>
namespace vx::gl {
inline bool initFunctions() { return true; }
inline const char* vsHeader() { return "#version 300 es\n"; }
inline const char* fsHeader() { return "#version 300 es\nprecision highp float;\nprecision highp int;\n"; }
} // namespace vx::gl
#else
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <GL/gl.h>
#include <cstddef>
#include <cstdint>

#ifndef APIENTRY
#define APIENTRY
#endif
#ifndef APIENTRYP
#define APIENTRYP APIENTRY *
#endif

typedef ptrdiff_t GLsizeiptr;
typedef ptrdiff_t GLintptr;
typedef char GLchar;

// Core OpenGL 1.2 - 3.3 constants used by our engine
#define GL_FRAGMENT_SHADER                0x8B30
#define GL_VERTEX_SHADER                  0x8B31
#define GL_COMPILE_STATUS                 0x8B81
#define GL_LINK_STATUS                    0x8B82
#define GL_INFO_LOG_LENGTH                0x8B84
#define GL_ARRAY_BUFFER                   0x8892
#define GL_ELEMENT_ARRAY_BUFFER           0x8893
#define GL_STATIC_DRAW                    0x88E4
#define GL_DYNAMIC_DRAW                   0x88E8
#define GL_STREAM_DRAW                    0x88E0
#define GL_TEXTURE0                       0x84C0
#define GL_TEXTURE1                       0x84C1
#define GL_TEXTURE2                       0x84C2
#define GL_TEXTURE3                       0x84C3
#define GL_CLAMP_TO_EDGE                  0x812F
#define GL_SRGB8_ALPHA8                   0x8C43
#define GL_RGBA16F                        0x881A
#define GL_HALF_FLOAT                     0x140B
#define GL_DEPTH_COMPONENT24              0x81A6
#define GL_FRAMEBUFFER                    0x8D40
#define GL_COLOR_ATTACHMENT0              0x8CE0
#define GL_DEPTH_ATTACHMENT               0x8D00
#define GL_FRAMEBUFFER_COMPLETE           0x8CD5
#define GL_FRAMEBUFFER_SRGB               0x8DB9
#define GL_TEXTURE_COMPARE_MODE           0x884C
#define GL_TEXTURE_COMPARE_FUNC           0x884D
#define GL_COMPARE_REF_TO_TEXTURE         0x884E
#define GL_MULTISAMPLE                    0x809D
#define GL_TEXTURE_MAX_ANISOTROPY_EXT     0x84FE

extern "C" {
using PFNGLCREATESHADERPROC = GLuint (APIENTRYP)(GLenum);
using PFNGLSHADERSOURCEPROC = void (APIENTRYP)(GLuint, GLsizei, const GLchar* const*, const GLint*);
using PFNGLCOMPILESHADERPROC = void (APIENTRYP)(GLuint);
using PFNGLGETSHADERIVPROC = void (APIENTRYP)(GLuint, GLenum, GLint*);
using PFNGLGETSHADERINFOLOGPROC = void (APIENTRYP)(GLuint, GLsizei, GLsizei*, GLchar*);
using PFNGLDELETESHADERPROC = void (APIENTRYP)(GLuint);
using PFNGLCREATEPROGRAMPROC = GLuint (APIENTRYP)(void);
using PFNGLATTACHSHADERPROC = void (APIENTRYP)(GLuint, GLuint);
using PFNGLLINKPROGRAMPROC = void (APIENTRYP)(GLuint);
using PFNGLGETPROGRAMIVPROC = void (APIENTRYP)(GLuint, GLenum, GLint*);
using PFNGLGETPROGRAMINFOLOGPROC = void (APIENTRYP)(GLuint, GLsizei, GLsizei*, GLchar*);
using PFNGLUSEPROGRAMPROC = void (APIENTRYP)(GLuint);
using PFNGLDELETEPROGRAMPROC = void (APIENTRYP)(GLuint);
using PFNGLGETUNIFORMLOCATIONPROC = GLint (APIENTRYP)(GLuint, const GLchar*);
using PFNGLUNIFORM1IPROC = void (APIENTRYP)(GLint, GLint);
using PFNGLUNIFORM1FPROC = void (APIENTRYP)(GLint, GLfloat);
using PFNGLUNIFORM2FPROC = void (APIENTRYP)(GLint, GLfloat, GLfloat);
using PFNGLUNIFORM3FPROC = void (APIENTRYP)(GLint, GLfloat, GLfloat, GLfloat);
using PFNGLUNIFORM4FPROC = void (APIENTRYP)(GLint, GLfloat, GLfloat, GLfloat, GLfloat);
using PFNGLUNIFORMMATRIX4FVPROC = void (APIENTRYP)(GLint, GLsizei, GLboolean, const GLfloat*);
using PFNGLGENVERTEXARRAYSPROC = void (APIENTRYP)(GLsizei, GLuint*);
using PFNGLBINDVERTEXARRAYPROC = void (APIENTRYP)(GLuint);
using PFNGLDELETEVERTEXARRAYSPROC = void (APIENTRYP)(GLsizei, const GLuint*);
using PFNGLGENBUFFERSPROC = void (APIENTRYP)(GLsizei, GLuint*);
using PFNGLBINDBUFFERPROC = void (APIENTRYP)(GLenum, GLuint);
using PFNGLBUFFERDATAPROC = void (APIENTRYP)(GLenum, GLsizeiptr, const void*, GLenum);
using PFNGLBUFFERSUBDATAPROC = void (APIENTRYP)(GLenum, GLintptr, GLsizeiptr, const void*);
using PFNGLDELETEBUFFERSPROC = void (APIENTRYP)(GLsizei, const GLuint*);
using PFNGLENABLEVERTEXATTRIBARRAYPROC = void (APIENTRYP)(GLuint);
using PFNGLVERTEXATTRIBPOINTERPROC = void (APIENTRYP)(GLuint, GLint, GLenum, GLboolean, GLsizei, const void*);
using PFNGLACTIVETEXTUREPROC = void (APIENTRYP)(GLenum);
using PFNGLGENERATEMIPMAPPROC = void (APIENTRYP)(GLenum);
using PFNGLGENFRAMEBUFFERSPROC = void (APIENTRYP)(GLsizei, GLuint*);
using PFNGLBINDFRAMEBUFFERPROC = void (APIENTRYP)(GLenum, GLuint);
using PFNGLFRAMEBUFFERTEXTURE2DPROC = void (APIENTRYP)(GLenum, GLenum, GLenum, GLuint, GLint);
using PFNGLCHECKFRAMEBUFFERSTATUSPROC = GLenum (APIENTRYP)(GLenum);
using PFNGLDELETEFRAMEBUFFERSPROC = void (APIENTRYP)(GLsizei, const GLuint*);
using PFNGLDRAWBUFFERSPROC = void (APIENTRYP)(GLsizei, const GLenum*);
}

namespace vx::gl {
extern PFNGLCREATESHADERPROC glCreateShader;
extern PFNGLSHADERSOURCEPROC glShaderSource;
extern PFNGLCOMPILESHADERPROC glCompileShader;
extern PFNGLGETSHADERIVPROC glGetShaderiv;
extern PFNGLGETSHADERINFOLOGPROC glGetShaderInfoLog;
extern PFNGLDELETESHADERPROC glDeleteShader;
extern PFNGLCREATEPROGRAMPROC glCreateProgram;
extern PFNGLATTACHSHADERPROC glAttachShader;
extern PFNGLLINKPROGRAMPROC glLinkProgram;
extern PFNGLGETPROGRAMIVPROC glGetProgramiv;
extern PFNGLGETPROGRAMINFOLOGPROC glGetProgramInfoLog;
extern PFNGLUSEPROGRAMPROC glUseProgram;
extern PFNGLDELETEPROGRAMPROC glDeleteProgram;
extern PFNGLGETUNIFORMLOCATIONPROC glGetUniformLocation;
extern PFNGLUNIFORM1IPROC glUniform1i;
extern PFNGLUNIFORM1FPROC glUniform1f;
extern PFNGLUNIFORM2FPROC glUniform2f;
extern PFNGLUNIFORM3FPROC glUniform3f;
extern PFNGLUNIFORM4FPROC glUniform4f;
extern PFNGLUNIFORMMATRIX4FVPROC glUniformMatrix4fv;
extern PFNGLGENVERTEXARRAYSPROC glGenVertexArrays;
extern PFNGLBINDVERTEXARRAYPROC glBindVertexArray;
extern PFNGLDELETEVERTEXARRAYSPROC glDeleteVertexArrays;
extern PFNGLGENBUFFERSPROC glGenBuffers;
extern PFNGLBINDBUFFERPROC glBindBuffer;
extern PFNGLBUFFERDATAPROC glBufferData;
extern PFNGLBUFFERSUBDATAPROC glBufferSubData;
extern PFNGLDELETEBUFFERSPROC glDeleteBuffers;
extern PFNGLENABLEVERTEXATTRIBARRAYPROC glEnableVertexAttribArray;
extern PFNGLVERTEXATTRIBPOINTERPROC glVertexAttribPointer;
extern PFNGLACTIVETEXTUREPROC glActiveTexture;
extern PFNGLGENERATEMIPMAPPROC glGenerateMipmap;
extern PFNGLGENFRAMEBUFFERSPROC glGenFramebuffers;
extern PFNGLBINDFRAMEBUFFERPROC glBindFramebuffer;
extern PFNGLFRAMEBUFFERTEXTURE2DPROC glFramebufferTexture2D;
extern PFNGLCHECKFRAMEBUFFERSTATUSPROC glCheckFramebufferStatus;
extern PFNGLDELETEFRAMEBUFFERSPROC glDeleteFramebuffers;
extern PFNGLDRAWBUFFERSPROC glDrawBuffers;

bool initFunctions();
inline const char* vsHeader() { return "#version 330 core\n"; }
inline const char* fsHeader() { return "#version 330 core\n"; }
} // namespace vx::gl

using vx::gl::glCreateShader;
using vx::gl::glShaderSource;
using vx::gl::glCompileShader;
using vx::gl::glGetShaderiv;
using vx::gl::glGetShaderInfoLog;
using vx::gl::glDeleteShader;
using vx::gl::glCreateProgram;
using vx::gl::glAttachShader;
using vx::gl::glLinkProgram;
using vx::gl::glGetProgramiv;
using vx::gl::glGetProgramInfoLog;
using vx::gl::glUseProgram;
using vx::gl::glDeleteProgram;
using vx::gl::glGetUniformLocation;
using vx::gl::glUniform1i;
using vx::gl::glUniform1f;
using vx::gl::glUniform2f;
using vx::gl::glUniform3f;
using vx::gl::glUniform4f;
using vx::gl::glUniformMatrix4fv;
using vx::gl::glGenVertexArrays;
using vx::gl::glBindVertexArray;
using vx::gl::glDeleteVertexArrays;
using vx::gl::glGenBuffers;
using vx::gl::glBindBuffer;
using vx::gl::glBufferData;
using vx::gl::glBufferSubData;
using vx::gl::glDeleteBuffers;
using vx::gl::glEnableVertexAttribArray;
using vx::gl::glVertexAttribPointer;
using vx::gl::glActiveTexture;
using vx::gl::glGenerateMipmap;
using vx::gl::glGenFramebuffers;
using vx::gl::glBindFramebuffer;
using vx::gl::glFramebufferTexture2D;
using vx::gl::glCheckFramebufferStatus;
using vx::gl::glDeleteFramebuffers;
using vx::gl::glDrawBuffers;
#endif
