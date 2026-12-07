#pragma once

#include <glad/gl.h>

namespace renderlab::testing {

// Fail late, while allocating the candidate's R8 reason texture. Every earlier
// attachment uses the real GL function. GL_ARRAY_BUFFER is invalid for TexImage2D.
struct BadReasonAllocation {
    static inline PFNGLTEXIMAGE2DPROC real{};
    static inline GLint texture{}, fbo{};
    static inline int attempts{};
    static void GLAD_API_PTR allocate(GLenum target, GLint level, GLint format, GLsizei w, GLsizei h,
                                      GLint border, GLenum channels, GLenum type, const void* data) {
        if (format == GL_R8) {
            ++attempts;
            glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
            glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &fbo);
            target = GL_ARRAY_BUFFER;
        }
        real(target, level, format, w, h, border, channels, type, data);
    }
    BadReasonAllocation() {
        texture = fbo = attempts = 0;
        real = glTexImage2D;
        glTexImage2D = allocate;
    }
    ~BadReasonAllocation() { glTexImage2D = real; }
};

} // namespace renderlab::testing
