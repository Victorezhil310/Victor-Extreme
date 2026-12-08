#include "gl_api.hpp"

#if !defined(__ANDROID__)
namespace vx::gl {

PFNGLCREATESHADERPROC glCreateShader = nullptr;
PFNGLSHADERSOURCEPROC glShaderSource = nullptr;
PFNGLCOMPILESHADERPROC glCompileShader = nullptr;
PFNGLGETSHADERIVPROC glGetShaderiv = nullptr;
PFNGLGETSHADERINFOLOGPROC glGetShaderInfoLog = nullptr;
PFNGLDELETESHADERPROC glDeleteShader = nullptr;
PFNGLCREATEPROGRAMPROC glCreateProgram = nullptr;
PFNGLATTACHSHADERPROC glAttachShader = nullptr;
PFNGLLINKPROGRAMPROC glLinkProgram = nullptr;
PFNGLGETPROGRAMIVPROC glGetProgramiv = nullptr;
PFNGLGETPROGRAMINFOLOGPROC glGetProgramInfoLog = nullptr;
PFNGLUSEPROGRAMPROC glUseProgram = nullptr;
PFNGLDELETEPROGRAMPROC glDeleteProgram = nullptr;
PFNGLGETUNIFORMLOCATIONPROC glGetUniformLocation = nullptr;
PFNGLUNIFORM1IPROC glUniform1i = nullptr;
PFNGLUNIFORM1FPROC glUniform1f = nullptr;
PFNGLUNIFORM2FPROC glUniform2f = nullptr;
PFNGLUNIFORM3FPROC glUniform3f = nullptr;
PFNGLUNIFORM4FPROC glUniform4f = nullptr;
PFNGLUNIFORMMATRIX4FVPROC glUniformMatrix4fv = nullptr;
PFNGLGENVERTEXARRAYSPROC glGenVertexArrays = nullptr;
PFNGLBINDVERTEXARRAYPROC glBindVertexArray = nullptr;
PFNGLDELETEVERTEXARRAYSPROC glDeleteVertexArrays = nullptr;
PFNGLGENBUFFERSPROC glGenBuffers = nullptr;
PFNGLBINDBUFFERPROC glBindBuffer = nullptr;
PFNGLBUFFERDATAPROC glBufferData = nullptr;
PFNGLBUFFERSUBDATAPROC glBufferSubData = nullptr;
PFNGLDELETEBUFFERSPROC glDeleteBuffers = nullptr;
PFNGLENABLEVERTEXATTRIBARRAYPROC glEnableVertexAttribArray = nullptr;
PFNGLVERTEXATTRIBPOINTERPROC glVertexAttribPointer = nullptr;
PFNGLACTIVETEXTUREPROC glActiveTexture = nullptr;
PFNGLGENERATEMIPMAPPROC glGenerateMipmap = nullptr;
PFNGLGENFRAMEBUFFERSPROC glGenFramebuffers = nullptr;
PFNGLBINDFRAMEBUFFERPROC glBindFramebuffer = nullptr;
PFNGLFRAMEBUFFERTEXTURE2DPROC glFramebufferTexture2D = nullptr;
PFNGLCHECKFRAMEBUFFERSTATUSPROC glCheckFramebufferStatus = nullptr;
PFNGLDELETEFRAMEBUFFERSPROC glDeleteFramebuffers = nullptr;
PFNGLDRAWBUFFERSPROC glDrawBuffers = nullptr;

namespace {
template <typename Fn>
bool loadProc(Fn& fn, const char* name, HMODULE openglMod) {
    PROC p = wglGetProcAddress(name);
    if (!p || p == reinterpret_cast<PROC>(1) || p == reinterpret_cast<PROC>(2) ||
        p == reinterpret_cast<PROC>(3) || p == reinterpret_cast<PROC>(-1)) {
        p = GetProcAddress(openglMod, name);
    }
    fn = reinterpret_cast<Fn>(p);
    return fn != nullptr;
}
} // namespace

bool initFunctions() {
    HMODULE ogl = GetModuleHandleA("opengl32.dll");
    bool ok = true;
    ok &= loadProc(glCreateShader, "glCreateShader", ogl);
    ok &= loadProc(glShaderSource, "glShaderSource", ogl);
    ok &= loadProc(glCompileShader, "glCompileShader", ogl);
    ok &= loadProc(glGetShaderiv, "glGetShaderiv", ogl);
    ok &= loadProc(glGetShaderInfoLog, "glGetShaderInfoLog", ogl);
    ok &= loadProc(glDeleteShader, "glDeleteShader", ogl);
    ok &= loadProc(glCreateProgram, "glCreateProgram", ogl);
    ok &= loadProc(glAttachShader, "glAttachShader", ogl);
    ok &= loadProc(glLinkProgram, "glLinkProgram", ogl);
    ok &= loadProc(glGetProgramiv, "glGetProgramiv", ogl);
    ok &= loadProc(glGetProgramInfoLog, "glGetProgramInfoLog", ogl);
    ok &= loadProc(glUseProgram, "glUseProgram", ogl);
    ok &= loadProc(glDeleteProgram, "glDeleteProgram", ogl);
    ok &= loadProc(glGetUniformLocation, "glGetUniformLocation", ogl);
    ok &= loadProc(glUniform1i, "glUniform1i", ogl);
    ok &= loadProc(glUniform1f, "glUniform1f", ogl);
    ok &= loadProc(glUniform2f, "glUniform2f", ogl);
    ok &= loadProc(glUniform3f, "glUniform3f", ogl);
    ok &= loadProc(glUniform4f, "glUniform4f", ogl);
    ok &= loadProc(glUniformMatrix4fv, "glUniformMatrix4fv", ogl);
    ok &= loadProc(glGenVertexArrays, "glGenVertexArrays", ogl);
    ok &= loadProc(glBindVertexArray, "glBindVertexArray", ogl);
    ok &= loadProc(glDeleteVertexArrays, "glDeleteVertexArrays", ogl);
    ok &= loadProc(glGenBuffers, "glGenBuffers", ogl);
    ok &= loadProc(glBindBuffer, "glBindBuffer", ogl);
    ok &= loadProc(glBufferData, "glBufferData", ogl);
    ok &= loadProc(glBufferSubData, "glBufferSubData", ogl);
    ok &= loadProc(glDeleteBuffers, "glDeleteBuffers", ogl);
    ok &= loadProc(glEnableVertexAttribArray, "glEnableVertexAttribArray", ogl);
    ok &= loadProc(glVertexAttribPointer, "glVertexAttribPointer", ogl);
    ok &= loadProc(glActiveTexture, "glActiveTexture", ogl);
    ok &= loadProc(glGenerateMipmap, "glGenerateMipmap", ogl);
    ok &= loadProc(glGenFramebuffers, "glGenFramebuffers", ogl);
    ok &= loadProc(glBindFramebuffer, "glBindFramebuffer", ogl);
    ok &= loadProc(glFramebufferTexture2D, "glFramebufferTexture2D", ogl);
    ok &= loadProc(glCheckFramebufferStatus, "glCheckFramebufferStatus", ogl);
    ok &= loadProc(glDeleteFramebuffers, "glDeleteFramebuffers", ogl);
    ok &= loadProc(glDrawBuffers, "glDrawBuffers", ogl);
    return ok;
}

} // namespace vx::gl
#endif
