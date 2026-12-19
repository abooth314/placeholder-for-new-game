#pragma once
#include <SDL3/SDL_opengl.h>
#include <SDL3/SDL_opengl_glext.h>
#define CURVED_GL_FUNCTIONS(X)                                                                               \
    X(PFNGLGENFRAMEBUFFERSPROC, GenFramebuffers)                                                             \
    X(PFNGLDELETEFRAMEBUFFERSPROC, DeleteFramebuffers)                                                       \
    X(PFNGLBINDFRAMEBUFFERPROC, BindFramebuffer)                                                            \
    X(PFNGLCHECKFRAMEBUFFERSTATUSPROC, CheckFramebufferStatus)                                               \
    X(PFNGLFRAMEBUFFERTEXTURE2DPROC, FramebufferTexture2D)                                                   \
    X(PFNGLGENRENDERBUFFERSPROC, GenRenderbuffers)                                                           \
    X(PFNGLDELETERENDERBUFFERSPROC, DeleteRenderbuffers)                                                     \
    X(PFNGLBINDRENDERBUFFERPROC, BindRenderbuffer)                                                           \
    X(PFNGLRENDERBUFFERSTORAGEPROC, RenderbufferStorage)                                                      \
    X(PFNGLFRAMEBUFFERRENDERBUFFERPROC, FramebufferRenderbuffer)                                             \
    X(PFNGLBLITFRAMEBUFFERPROC, BlitFramebuffer)                                                             \
    X(PFNGLCREATESHADERPROC, CreateShader)                                                                   \
    X(PFNGLSHADERSOURCEPROC, ShaderSource)                                                                   \
    X(PFNGLCOMPILESHADERPROC, CompileShader) X(PFNGLGETSHADERIVPROC, GetShaderiv)                            \
    X(PFNGLACTIVETEXTUREPROC, ActiveTexture) X(PFNGLGENERATEMIPMAPPROC, GenerateMipmap)                     \
    X(PFNGLUNIFORM1IPROC, Uniform1i)                                                                        \
        X(PFNGLGETSHADERINFOLOGPROC, GetShaderInfoLog) X(PFNGLDELETESHADERPROC, DeleteShader)                \
            X(PFNGLCREATEPROGRAMPROC, CreateProgram) X(PFNGLATTACHSHADERPROC, AttachShader)                  \
                X(PFNGLLINKPROGRAMPROC, LinkProgram) X(PFNGLGETPROGRAMIVPROC, GetProgramiv) X(               \
                    PFNGLGETPROGRAMINFOLOGPROC, GetProgramInfoLog) X(PFNGLDELETEPROGRAMPROC, DeleteProgram)  \
                    X(PFNGLUSEPROGRAMPROC, UseProgram) X(PFNGLGETUNIFORMLOCATIONPROC, GetUniformLocation)    \
                        X(PFNGLUNIFORM4FVPROC, Uniform4fv) X(PFNGLUNIFORM3FPROC, Uniform3f) X(               \
                            PFNGLUNIFORM2FPROC, Uniform2f) X(PFNGLUNIFORM1FPROC, Uniform1f)                  \
                            X(PFNGLGENBUFFERSPROC, GenBuffers) X(PFNGLBINDBUFFERPROC, BindBuffer) X(         \
                                PFNGLBUFFERDATAPROC, BufferData) X(PFNGLBUFFERSUBDATAPROC, BufferSubData)    \
                                X(PFNGLDELETEBUFFERSPROC, DeleteBuffers) X(PFNGLGENVERTEXARRAYSPROC,         \
                                                                           GenVertexArrays)                  \
                                    X(PFNGLBINDVERTEXARRAYPROC,                                              \
                                      BindVertexArray) X(PFNGLDELETEVERTEXARRAYSPROC, DeleteVertexArrays)    \
                                        X(PFNGLENABLEVERTEXATTRIBARRAYPROC, EnableVertexAttribArray)         \
                                            X(PFNGLVERTEXATTRIBPOINTERPROC, VertexAttribPointer)             \
                                                X(PFNGLVERTEXATTRIBDIVISORPROC, VertexAttribDivisor)         \
                                                    X(PFNGLDRAWARRAYSINSTANCEDPROC, DrawArraysInstanced)     \
                                                    X(PFNGLDRAWELEMENTSINSTANCEDPROC, DrawElementsInstanced) \
                                                        X(PFNGLMULTIDRAWELEMENTSPROC, MultiDrawElements)     \
                                                        X(PFNGLGENQUERIESPROC, GenQueries)                   \
                                                            X(PFNGLDELETEQUERIESPROC, DeleteQueries)         \
                                                                X(PFNGLBEGINQUERYPROC, BeginQuery)           \
                                                                    X(PFNGLENDQUERYPROC, EndQuery)           \
                                                                        X(PFNGLGETQUERYOBJECTIVPROC,         \
                                                                          GetQueryObjectiv)                  \
                                                                            X(PFNGLGETQUERYOBJECTUI64VPROC,  \
                                                                              GetQueryObjectui64v)
namespace curved::gl {
#define DECLARE(type, name) extern type name;
CURVED_GL_FUNCTIONS(DECLARE)
#undef DECLARE
void load();
} // namespace curved::gl
