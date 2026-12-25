#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <android/log.h>
#include <android/native_activity.h>
#include <stdint.h>

#ifdef MEGLER_TEST_NATIVE_GLUE
#include <android_native_app_glue.h>
#endif

static GLuint compile_shader(GLenum type, int es3, const GLchar* body, GLint length)
{
    const GLchar* parts[] = { es3 ? "#version 300 es\n" : "#version 100\n", body };
    const GLint lengths[] = { -1, length };
    GLuint shader = glCreateShader(type);
    GLint ok = GL_FALSE;
    glShaderSource(shader, 2, parts, lengths);
    glCompileShader(shader);
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        GLchar log[512] = {0};
        glGetShaderInfoLog(shader, sizeof(log), NULL, log);
        __android_log_write(ANDROID_LOG_ERROR, "MeglerArm64Probe", log);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

static int check_pixel(int x, int y, int red, int green, int blue)
{
    GLubyte pixel[4] = {0};
    glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
    return pixel[0] >= red - 2 && pixel[0] <= red + 2 &&
           pixel[1] >= green - 2 && pixel[1] <= green + 2 &&
           pixel[2] >= blue - 2 && pixel[2] <= blue + 2 && pixel[3] == 255;
}

static int bind_transform_block(GLuint program, GLuint buffer, const GLfloat* matrix)
{
    const GLuint block = glGetUniformBlockIndex(program, "Transform");
    if (block == GL_INVALID_INDEX)
        return 0;
    const GLchar* names[] = {"transform"};
    GLuint uniform = GL_INVALID_INDEX;
    glGetUniformIndices(program, 1, names, &uniform);
    if (uniform == GL_INVALID_INDEX)
        return 0;
    GLchar name[16] = {0};
    GLint length = 0, size = 0, count = 0, index = -1, offset = -1;
    glGetActiveUniformBlockName(program, block, sizeof(name), &length, name);
    glGetActiveUniformBlockiv(program, block, GL_UNIFORM_BLOCK_DATA_SIZE, &size);
    glGetActiveUniformBlockiv(program, block, GL_UNIFORM_BLOCK_ACTIVE_UNIFORMS, &count);
    if (count != 1)
        return 0;
    glGetActiveUniformBlockiv(program, block, GL_UNIFORM_BLOCK_ACTIVE_UNIFORM_INDICES, &index);
    glGetActiveUniformsiv(program, 1, &uniform, GL_UNIFORM_OFFSET, &offset);
    if (length != 9 || name[0] != 'T' || size != 16 * sizeof(GLfloat) || index != (GLint)uniform || offset != 0)
        return 0;

    GLint alignment = 0, binding = 0, block_binding = 0;
    glGetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, &alignment);
    if (alignment < 1)
        return 0;
    const GLint start = ((size + alignment - 1) / alignment) * alignment;
    const GLfloat zeros[16] = {0};
    glBindBuffer(GL_UNIFORM_BUFFER, buffer);
    glBufferData(GL_UNIFORM_BUFFER, start + size, NULL, GL_STATIC_DRAW);
    glBufferSubData(GL_UNIFORM_BUFFER, 0, size, zeros);
    glBufferSubData(GL_UNIFORM_BUFFER, start, size, matrix);
    glBindBufferBase(GL_UNIFORM_BUFFER, 1, buffer);
    glGetIntegerv(GL_UNIFORM_BUFFER_BINDING, &binding);
    glUniformBlockBinding(program, block, 1);
    glGetActiveUniformBlockiv(program, block, GL_UNIFORM_BLOCK_BINDING, &block_binding);
    glBindBufferRange(GL_UNIFORM_BUFFER, 1, buffer, start, size);
    GLint indexed_binding = 0;
    GLint64 offset64 = -1, block_size = 0;
    glGetIntegeri_v(GL_UNIFORM_BUFFER_BINDING, 1, &indexed_binding);
    glGetInteger64i_v(GL_UNIFORM_BUFFER_START, 1, &offset64);
    glGetInteger64v(GL_MAX_UNIFORM_BLOCK_SIZE, &block_size);
    return binding == (GLint)buffer && block_binding == 1 && indexed_binding == (GLint)buffer &&
           offset64 == start && block_size >= size && glGetError() == GL_NO_ERROR;
}

static int capture_triangle(GLuint program)
{
    GLint length = 0, count = 0;
    GLenum type = 0;
    GLchar name[16] = {0};
    glGetTransformFeedbackVarying(program, 0, sizeof(name), &length, &count, &type, name);
    if (length != 8 || name[0] != 'c' || count != 1 || type != GL_FLOAT_VEC4)
        return 0;

    GLuint capture = 0, buffer = 0;
    glGenTransformFeedbacks(1, &capture);
    glBindTransformFeedback(GL_TRANSFORM_FEEDBACK, capture);
    glGenBuffers(1, &buffer);
    glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER, buffer);
    const GLsizeiptr size = 3 * 4 * sizeof(GLfloat);
    glBufferData(GL_TRANSFORM_FEEDBACK_BUFFER, size, NULL, GL_STATIC_READ);
    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, buffer);
    glEnable(GL_RASTERIZER_DISCARD);
    glBeginTransformFeedback(GL_TRIANGLES);
    glPauseTransformFeedback();
    glResumeTransformFeedback();
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glEndTransformFeedback();
    glDisable(GL_RASTERIZER_DISCARD);
    const GLfloat* data = glMapBufferRange(GL_TRANSFORM_FEEDBACK_BUFFER, 0, size, GL_MAP_READ_BIT);
    void* queried = NULL;
    GLint bytes = 0;
    glGetBufferParameteriv(GL_TRANSFORM_FEEDBACK_BUFFER, GL_BUFFER_SIZE, &bytes);
    glGetBufferPointerv(GL_TRANSFORM_FEEDBACK_BUFFER, GL_BUFFER_MAP_POINTER, &queried);
    int passed = glIsTransformFeedback(capture) && data && queried == data && bytes == size &&
        data[0] == -0.8f && data[3] == 1.0f && data[4] == -0.2f && data[11] == 1.0f;
    if (data)
        passed &= glUnmapBuffer(GL_TRANSFORM_FEEDBACK_BUFFER);
    glGetBufferPointerv(GL_TRANSFORM_FEEDBACK_BUFFER, GL_BUFFER_MAP_POINTER, &queried);
    passed &= queried == NULL;
    glBindTransformFeedback(GL_TRANSFORM_FEEDBACK, 0);
    glDeleteTransformFeedbacks(1, &capture);
    glDeleteBuffers(1, &buffer);
    return passed && glGetError() == GL_NO_ERROR;
}

static int check_state(GLuint program, GLuint vs, GLuint fs)
{
    GLuint shaders[2] = {0, 0};
    GLint count = 0, range[2] = {0}, precision = 0, samples = -1;
    glGetAttachedShaders(program, 2, &count, shaders);
    glGetShaderPrecisionFormat(GL_VERTEX_SHADER, GL_HIGH_FLOAT, range, &precision);
    glGetInternalformativ(GL_RENDERBUFFER, GL_RGBA8, GL_NUM_SAMPLE_COUNTS, 1, &samples);
    if (!glIsProgram(program) || !glIsShader(vs) || count != 2 ||
        !((shaders[0] == vs && shaders[1] == fs) || (shaders[0] == fs && shaders[1] == vs)) ||
        precision < 16 || range[0] < 62 || range[1] < 62 || samples < 0)
        return 0;

    GLfloat value[4] = {0};
    glVertexAttrib3f(2, 0.25f, 0.5f, 0.75f);
    glGetVertexAttribfv(2, GL_CURRENT_VERTEX_ATTRIB, value);
    int passed = value[0] == 0.25f && value[1] == 0.5f && value[2] == 0.75f && value[3] == 1.0f;
    const GLfloat attrib[2] = {0.625f, 0.125f};
    glVertexAttrib2fv(2, attrib);
    glGetVertexAttribfv(2, GL_CURRENT_VERTEX_ATTRIB, value);
    passed &= value[0] == attrib[0] && value[1] == attrib[1] && value[2] == 0.0f && value[3] == 1.0f;
    glBlendColor(0.25f, 0.5f, 0.75f, 1.0f);
    glGetFloatv(GL_BLEND_COLOR, value);
    passed &= value[0] == 0.25f && value[1] == 0.5f && value[2] == 0.75f && value[3] == 1.0f;
    glDepthRangef(0.25f, 0.75f);
    glGetFloatv(GL_DEPTH_RANGE, value);
    passed &= value[0] == 0.25f && value[1] == 0.75f;
    glDepthRangef(0.0f, 1.0f);
    glSampleCoverage(0.25f, GL_TRUE);
    glGetFloatv(GL_SAMPLE_COVERAGE_VALUE, value);
    GLboolean invert = GL_FALSE;
    glGetBooleanv(GL_SAMPLE_COVERAGE_INVERT, &invert);
    passed &= value[0] == 0.25f && invert == GL_TRUE;
    glSampleCoverage(1.0f, GL_FALSE);
    return passed && glGetError() == GL_NO_ERROR;
}

static GLuint reload_binary(GLuint program)
{
    GLint formats = 0, capacity = 0;
    glGetIntegerv(GL_NUM_PROGRAM_BINARY_FORMATS, &formats);
    if (!formats)
        return program;
    glGetProgramiv(program, GL_PROGRAM_BINARY_LENGTH, &capacity);
    static GLubyte binary[1024 * 1024];
    if (capacity < 1 || (size_t)capacity > sizeof(binary))
        return 0;
    GLsizei length = 0;
    GLenum format = 0;
    glGetProgramBinary(program, capacity, &length, &format, binary);
    if (!length || !format || glGetError() != GL_NO_ERROR)
        return 0;
    GLuint reloaded = glCreateProgram();
    glProgramBinary(reloaded, format, binary, length);
    GLint linked = GL_FALSE;
    glGetProgramiv(reloaded, GL_LINK_STATUS, &linked);
    if (!linked || glGetError() != GL_NO_ERROR) {
        glDeleteProgram(reloaded);
        return 0;
    }
    __android_log_write(ANDROID_LOG_INFO, "MeglerArm64Probe", "ARM64 program binary reloaded");
    return reloaded;
}

static int triangles(int es3, int width, int height)
{
    static const GLchar vertex[] =
        "attribute vec2 position; uniform mat4 transform;"
        "void main() { gl_Position = transform * vec4(position, 0.0, 1.0); }";
    static const GLchar fragment[] =
        "precision mediump float; uniform vec4 color; uniform sampler2D image;"
        "void main() { gl_FragColor = color * texture2D(image, vec2(0.75)); }";
    static const GLchar vertex_es3[] =
        "in vec2 position; in int visible; out vec4 captured; layout(std140) uniform Transform { mat4 transform; };"
        "uniform highp uvec4 flags; uniform highp uint options[2]; uniform mat2x3 projection;"
        "void main() { vec3 point = projection * (position * float(visible));"
        "captured = any(notEqual(flags, uvec4(0xf1234567u, 19u, 37u, 0x87654321u))) || options[0] + options[1] != 10u"
        " ? vec4(0.0) : transform * vec4(point, 1.0); gl_Position = captured; }";
    static const GLchar fragment_es3[] =
        "precision mediump float; uniform vec4 color; uniform sampler2D image; out vec4 pixel;"
        "void main() { pixel = color * texture(image, vec2(0.625)); }";
    static const GLfloat positions[] = {
        -0.8f, -0.35f, -0.2f, -0.35f, -0.5f, 0.35f,
         0.2f, -0.35f,  0.8f, -0.35f,  0.5f, 0.35f
    };
    static const GLushort indices[] = {3, 4, 5};
    static const GLubyte texels[] = {
        255, 0, 255, 255, 0, 255, 0, 0, /* Two RGB pixels and padding to four-byte alignment. */
        255, 0, 255, 255, 255, 255
    };
    static const GLubyte update[] = {128, 255, 64};
    static const GLfloat identity[] = {
        1, 0, 0, 0, 0, 1, 0, 0,
        0, 0, 1, 0, 0, 0, 0, 1
    };
    GLuint vs = compile_shader(GL_VERTEX_SHADER, es3, es3 ? vertex_es3 : vertex,
                               (es3 ? sizeof(vertex_es3) : sizeof(vertex)) - 1);
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, es3, es3 ? fragment_es3 : fragment,
                               (es3 ? sizeof(fragment_es3) : sizeof(fragment)) - 1);
    GLuint program = 0, texture = 0, sampler = 0, query = 0, buffers[3] = {0};
    GLint linked = GL_FALSE, position, transform, color, image, flags = -1;
    const GLuint required_flags[4] = {0xf1234567u, 19u, 37u, 0x87654321u};
    int shown = 0;

    if (!vs || !fs) goto done;
    program = glCreateProgram();
    glAttachShader(program, vs);
    glAttachShader(program, fs);
    glBindAttribLocation(program, 0, "position");
    if (es3) {
        const GLchar* capture[] = {"captured"};
        glTransformFeedbackVaryings(program, 1, capture, GL_INTERLEAVED_ATTRIBS);
        glBindAttribLocation(program, 1, "visible");
        glProgramParameteri(program, GL_PROGRAM_BINARY_RETRIEVABLE_HINT, GL_TRUE);
    }
    glLinkProgram(program);
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (!linked) {
        GLchar log[512] = {0};
        glGetProgramInfoLog(program, sizeof(log), NULL, log);
        __android_log_write(ANDROID_LOG_ERROR, "MeglerArm64Probe", log);
        goto done;
    }
    if (es3) {
        if (!check_state(program, vs, fs)) goto done;
        static const GLubyte invalid_shader_binary[] = {0, 0, 0, 0};
        glShaderBinary(1, &vs, 0, invalid_shader_binary, sizeof(invalid_shader_binary));
        if (glGetError() != GL_INVALID_ENUM) goto done;
        const GLuint reloaded = reload_binary(program);
        if (!reloaded) goto done;
        if (reloaded != program) {
            glDeleteProgram(program);
            program = reloaded;
        }
    }
    position = glGetAttribLocation(program, "position");
    transform = glGetUniformLocation(program, "transform");
    color = glGetUniformLocation(program, "color");
    image = glGetUniformLocation(program, "image");
    if (position != 0 || (!es3 && transform < 0) || color < 0 || image < 0) goto done;

    glUseProgram(program);
    glGenBuffers(es3 ? 3 : 2, buffers);
    if (es3) {
        if (!bind_transform_block(program, buffers[2], identity) ||
            glGetFragDataLocation(program, "pixel") != 0) goto done;
        flags = glGetUniformLocation(program, "flags");
        const GLint projection = glGetUniformLocation(program, "projection");
        const GLfloat matrix[] = {1, 0, 0, 0, 1, 0};
        const GLint options = glGetUniformLocation(program, "options[0]");
        const GLint option = glGetUniformLocation(program, "options[1]");
        if (flags < 0 || projection < 0 || options < 0 || option < 0) goto done;
        glUniformMatrix2x3fv(projection, 1, GL_FALSE, matrix);
        glUniform4ui(flags, required_flags[0], required_flags[1], required_flags[2], required_flags[3]);
        const GLuint settings[2] = {3, 7};
        glUniform1uiv(options, 2, settings);
        GLfloat observed_matrix[7] = {0, 0, 0, 0, 0, 0, 71.0f};
        GLuint observed_flags[4] = {0}, observed_option[2] = {0, 73};
        glGetUniformfv(program, projection, observed_matrix);
        glGetUniformuiv(program, flags, observed_flags);
        glGetUniformuiv(program, option, observed_option);
        if (observed_matrix[0] != 1.0f || observed_matrix[4] != 1.0f || observed_matrix[6] != 71.0f ||
            observed_flags[0] != required_flags[0] || observed_flags[3] != required_flags[3] ||
            observed_option[0] != 7 || observed_option[1] != 73) goto done;
        const GLint visible[4] = {1, -19, 23, 1};
        GLint constant[4] = {0};
        glVertexAttribI4iv(1, visible);
        glGetVertexAttribIiv(1, GL_CURRENT_VERTEX_ATTRIB, constant);
        if (constant[0] != 1 || constant[1] != -19 || constant[2] != 23) goto done;
    } else {
        glUniformMatrix4fv(transform, 1, GL_FALSE, identity);
    }
    glGenTextures(1, &texture);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, es3 ? GL_LINEAR : GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, es3 ? GL_LINEAR : GL_NEAREST);
    if (es3) {
        const GLfloat maximum = 5.25f;
        GLfloat min_lod_texture = 0, max_lod_texture = 0;
        GLint filter_texture = 0;
        glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MIN_LOD, -3.25f);
        glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_MAX_LOD, &maximum);
        glGetTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_MIN_LOD, &min_lod_texture);
        glGetTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_MAX_LOD, &max_lod_texture);
        glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, &filter_texture);
        if (!glIsTexture(texture) || min_lod_texture != -3.25f || max_lod_texture != maximum ||
            filter_texture != GL_LINEAR) goto done;
        glGenSamplers(1, &sampler);
        glBindSampler(0, sampler);
        glSamplerParameteri(sampler, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        const GLint filter = GL_NEAREST;
        glSamplerParameteriv(sampler, GL_TEXTURE_MIN_FILTER, &filter);
        glSamplerParameterf(sampler, GL_TEXTURE_MIN_LOD, -2.5f);
        const GLfloat lod = 4.0f;
        glSamplerParameterfv(sampler, GL_TEXTURE_MAX_LOD, &lod);
        GLint bound = 0, mag = 0;
        GLfloat min_lod = 0, max_lod = 0;
        glGetIntegerv(GL_SAMPLER_BINDING, &bound);
        glGetSamplerParameteriv(sampler, GL_TEXTURE_MAG_FILTER, &mag);
        glGetSamplerParameterfv(sampler, GL_TEXTURE_MIN_LOD, &min_lod);
        glGetSamplerParameterfv(sampler, GL_TEXTURE_MAX_LOD, &max_lod);
        if (!glIsSampler(sampler) || bound != (GLint)sampler || mag != GL_NEAREST ||
            min_lod != -2.5f || max_lod != lod) goto done;
    }
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, 2, 2, 0, GL_RGB, GL_UNSIGNED_BYTE, texels);
    glUniform1i(image, 0);
    GLint observed_image[2] = {-1, 79};
    glGetUniformiv(program, image, observed_image);
    if (observed_image[0] != 0 || observed_image[1] != 79) goto done;
    glBindBuffer(GL_ARRAY_BUFFER, buffers[0]);
    glBufferData(GL_ARRAY_BUFFER, sizeof(positions), NULL, GL_STATIC_DRAW);
    glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(positions), positions);
    glVertexAttribPointer((GLuint)position, 2, GL_FLOAT, GL_FALSE, 0, NULL);
    glEnableVertexAttribArray((GLuint)position);
    if (es3) {
        if (!capture_triangle(program)) goto done;
        glUniform4ui(flags, 0, 0, 0, 0);
        glUniform4uiv(flags, 1, required_flags);
    }

    glUniform4f(color, 1.0f, 0.0f, 0.0f, 1.0f);
    if (es3) {
        glVertexAttribDivisor((GLuint)position, 0);
        glGenQueries(1, &query);
        glBeginQuery(GL_ANY_SAMPLES_PASSED, query);
        GLint active = 0;
        glGetQueryiv(GL_ANY_SAMPLES_PASSED, GL_CURRENT_QUERY, &active);
        glDrawArraysInstanced(GL_TRIANGLES, 0, 3, 1);
        glEndQuery(GL_ANY_SAMPLES_PASSED);
        GLuint samples = 0, available = 0;
        glGetQueryObjectuiv(query, GL_QUERY_RESULT, &samples);
        glGetQueryObjectuiv(query, GL_QUERY_RESULT_AVAILABLE, &available);
        if (!glIsQuery(query) || active != (GLint)query || !samples || !available) goto done;
    } else {
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }

    int pixels_ok = check_pixel(width / 4, height / 2, 255, 0, 0);
    glUniform4f(color, 0.125f, 0.875f, 0.375f, 1.0f);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glVertexAttribPointer((GLuint)position, 2, GL_FLOAT, GL_FALSE, 0, positions);
    void* array_pointer = NULL;
    glGetVertexAttribPointerv((GLuint)position, GL_VERTEX_ATTRIB_ARRAY_POINTER, &array_pointer);
    if (array_pointer != positions) goto done;
    if (es3) {
        static const GLbyte visible[] = {1, 1, 1, 1, 1, 1};
        GLint integer_array = 0;
        glVertexAttribIPointer(1, 1, GL_BYTE, 0, visible);
        glGetVertexAttribIiv(1, GL_VERTEX_ATTRIB_ARRAY_INTEGER, &integer_array);
        if (!integer_array) goto done;
        glEnableVertexAttribArray(1);
    }
    glDrawArrays(GL_TRIANGLES, 0, 3);
    pixels_ok &= check_pixel(width / 4, height / 2, 32, 223, 96);

    glTexSubImage2D(GL_TEXTURE_2D, 0, 1, 1, 1, 1, GL_RGB, GL_UNSIGNED_BYTE, update);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buffers[1]);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(indices), indices, GL_STATIC_DRAW);
    const GLfloat indexed_color[] = {0.875f, 0.25f, 0.75f, 1.0f};
    glUniform4f(color, 0.0f, 1.0f, 0.0f, 1.0f);
    if (es3)
        glDrawElementsInstanced(GL_TRIANGLES, 3, GL_UNSIGNED_SHORT, NULL, 1);
    else
        glDrawElements(GL_TRIANGLES, 3, GL_UNSIGNED_SHORT, NULL);
    pixels_ok &= check_pixel(3 * width / 4, height / 2, 0, 255, 0);
    glUniform4fv(color, 1, indexed_color);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    if (es3)
        glDrawRangeElements(GL_TRIANGLES, 3, 5, 3, GL_UNSIGNED_SHORT, indices);
    else
        glDrawElements(GL_TRIANGLES, 3, GL_UNSIGNED_SHORT, indices);
    glGetVertexAttribPointerv((GLuint)position, GL_VERTEX_ATTRIB_ARRAY_POINTER, &array_pointer);
    pixels_ok &= check_pixel(3 * width / 4, height / 2, 112, 64, 48);
    glDisableVertexAttribArray((GLuint)position);
    if (es3) glDisableVertexAttribArray(1);
    GLboolean color_mask[4] = {GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE};
    glGetBooleanv(GL_COLOR_WRITEMASK, color_mask);
    shown = pixels_ok && array_pointer == positions && color_mask[0] && color_mask[1] && color_mask[2] && color_mask[3] && glGetError() == GL_NO_ERROR;

done:
    if (query) glDeleteQueries(1, &query);
    if (sampler) glDeleteSamplers(1, &sampler);
    if (texture) glDeleteTextures(1, &texture);
    glDeleteBuffers(3, buffers);
    glUseProgram(0);
    if (program) glDeleteProgram(program);
    if (vs) glDeleteShader(vs);
    if (fs) glDeleteShader(fs);
    return shown;
}

static int compressed_upload(void)
{
    const GLubyte blocks[16] = {0};
    GLuint textures[2] = {0};
    glGenTextures(2, textures);
    glBindTexture(GL_TEXTURE_2D, textures[0]);
    glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RGB8_ETC2, 4, 4, 0, 8, blocks);
    glCompressedTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 4, 4, GL_COMPRESSED_RGB8_ETC2, 8, blocks + 8);
    glBindTexture(GL_TEXTURE_2D_ARRAY, textures[1]);
    glCompressedTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_COMPRESSED_RGB8_ETC2, 4, 4, 2, 0, sizeof(blocks), blocks);
    GLuint unpack = 0;
    glGenBuffers(1, &unpack);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, unpack);
    glBufferData(GL_PIXEL_UNPACK_BUFFER, sizeof(blocks), blocks, GL_STATIC_DRAW);
    glCompressedTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, 1, 4, 4, 1, GL_COMPRESSED_RGB8_ETC2, 8,
                              (const void*)(uintptr_t)8);
    glDeleteBuffers(1, &unpack);
    glDeleteTextures(2, textures);
    return glGetError() == GL_NO_ERROR;
}

static int framebuffer_clear(void)
{
    GLuint framebuffer = 0, buffers[2] = {0};
    const GLenum attachment = GL_COLOR_ATTACHMENT0;
    glGenFramebuffers(1, &framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glGenRenderbuffers(2, buffers);
    glBindRenderbuffer(GL_RENDERBUFFER, buffers[0]);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, 4, 4);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, buffers[0]);
    glBindRenderbuffer(GL_RENDERBUFFER, buffers[1]);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, attachment, GL_RENDERBUFFER, buffers[1]);
    GLint width = 0, object = 0;
    glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, attachment, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME, &object);
    glDrawBuffers(1, &attachment);

    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8UI, 4, 4);
    glClearBufferfi(GL_DEPTH_STENCIL, 0, 0.5f, 3);
    glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_WIDTH, &width);
    const GLuint unsigned_color[4] = {19, 41, 67, 255};
    GLuint unsigned_pixel[4] = {0};
    glClearBufferuiv(GL_COLOR, 0, unsigned_color);
    glReadPixels(0, 0, 1, 1, GL_RGBA_INTEGER, GL_UNSIGNED_INT, unsigned_pixel);
    int passed = unsigned_pixel[0] == 19 && unsigned_pixel[1] == 41 &&
        unsigned_pixel[2] == 67 && unsigned_pixel[3] == 255;
    glInvalidateSubFramebuffer(GL_FRAMEBUFFER, 1, &attachment, 0, 0, 1, 1);

    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8I, 4, 4);
    const GLint signed_color[4] = {-17, 43, -61, 127};
    GLint signed_pixel[4] = {0};
    glClearBufferiv(GL_COLOR, 0, signed_color);
    glReadPixels(0, 0, 1, 1, GL_RGBA_INTEGER, GL_INT, signed_pixel);
    passed &= signed_pixel[0] == -17 && signed_pixel[1] == 43 && signed_pixel[2] == -61 && signed_pixel[3] == 127;

    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, 4, 4);
    const GLfloat rgba[4] = {0.25f, 0.5f, 0.75f, 1.0f};
    glClearBufferfv(GL_COLOR, 0, rgba);
    passed &= check_pixel(0, 0, 64, 128, 191);
    glInvalidateFramebuffer(GL_FRAMEBUFFER, 1, &attachment);

    passed &= glIsFramebuffer(framebuffer) && width == 4 && object == (GLint)buffers[1];
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &framebuffer);
    glDeleteRenderbuffers(2, buffers);
    return passed && glGetError() == GL_NO_ERROR;
}

static int texture_copies(void)
{
    GLuint framebuffer = 0, textures[3] = {0};
    const GLubyte source[8] = {31, 73, 119, 255, 103, 151, 197, 255};
    glGenTextures(3, textures);
    glGenFramebuffers(1, &framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glBindTexture(GL_TEXTURE_2D, textures[0]);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 2, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, source);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textures[0], 0);

    glBindTexture(GL_TEXTURE_2D, textures[1]);
    glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 0, 0, 2, 1, 0);
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 0, 1, 1);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textures[1], 0);
    int passed = check_pixel(0, 0, 103, 151, 197) && check_pixel(1, 0, 103, 151, 197);

    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textures[0], 0);
    glBindTexture(GL_TEXTURE_2D_ARRAY, textures[2]);
    glTexStorage3D(GL_TEXTURE_2D_ARRAY, 1, GL_RGBA8, 2, 1, 2);
    glCopyTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, 1, 0, 0, 2, 1);
    glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, textures[2], 0, 1);
    passed &= check_pixel(0, 0, 31, 73, 119) && check_pixel(1, 0, 103, 151, 197);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &framebuffer);
    glDeleteTextures(3, textures);
    return passed && glGetError() == GL_NO_ERROR;
}

static int volume_upload(void)
{
    GLubyte input[192] = {0};
    input[84] = 39;
    input[87] = 255;
    input[149] = 73;
    input[151] = 255;

    GLuint texture = 0, framebuffer = 0, transfers[2] = {0};
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_3D, texture);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 4);
    glPixelStorei(GL_UNPACK_IMAGE_HEIGHT, 4);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 1);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 1);
    glPixelStorei(GL_UNPACK_SKIP_IMAGES, 1);
    glTexImage3D(GL_TEXTURE_3D, 0, GL_RGBA8, 2, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, input);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_IMAGE_HEIGHT, 0);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
    glPixelStorei(GL_UNPACK_SKIP_IMAGES, 0);

    glGenFramebuffers(1, &framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, texture, 0, 1);
    int passed = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    GLubyte padded[20] = {251};
    glPixelStorei(GL_PACK_ROW_LENGTH, 3);
    glPixelStorei(GL_PACK_SKIP_PIXELS, 1);
    glPixelStorei(GL_PACK_SKIP_ROWS, 1);
    glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, padded);
    glPixelStorei(GL_PACK_ROW_LENGTH, 0);
    glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
    glPixelStorei(GL_PACK_SKIP_ROWS, 0);
    passed = passed && padded[0] == 251 && padded[15] == 0 && padded[16] == 0 && padded[17] == 73 && padded[19] == 255;

    const GLubyte patch[] = {0, 0, 0, 0, 0, 0, 117, 255};
    glGenBuffers(2, transfers);
    glBindBuffer(GL_COPY_READ_BUFFER, transfers[0]);
    glBufferData(GL_COPY_READ_BUFFER, sizeof(patch), patch, GL_STATIC_DRAW);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, transfers[1]);
    glBufferData(GL_PIXEL_UNPACK_BUFFER, sizeof(patch), NULL, GL_STATIC_DRAW);
    glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_PIXEL_UNPACK_BUFFER, 4, 4, 4);
    glTexSubImage3D(GL_TEXTURE_3D, 0, 0, 0, 1, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, (const void*)(uintptr_t)4);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);

    GLubyte pixel[4] = {0};
    glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
    passed = passed && pixel[0] == 0 && pixel[1] == 0 && pixel[2] == 117 && pixel[3] == 255;
    glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, texture, 0, 0);
    glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
    passed = passed && pixel[0] == 39 && pixel[1] == 0 && pixel[2] == 0 && pixel[3] == 255;
    glDeleteBuffers(2, transfers);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &framebuffer);
    glDeleteTextures(1, &texture);
    const GLenum error = glGetError();
    return passed && error == GL_NO_ERROR;
}

static int egl_objects(EGLDisplay display, EGLContext context, GLuint texture)
{
    PFNEGLCREATESYNCKHRPROC create_sync = (PFNEGLCREATESYNCKHRPROC)eglGetProcAddress("eglCreateSyncKHR");
    PFNEGLCLIENTWAITSYNCKHRPROC wait_sync = (PFNEGLCLIENTWAITSYNCKHRPROC)eglGetProcAddress("eglClientWaitSyncKHR");
    PFNEGLGETSYNCATTRIBKHRPROC query_sync = (PFNEGLGETSYNCATTRIBKHRPROC)eglGetProcAddress("eglGetSyncAttribKHR");
    PFNEGLDESTROYSYNCKHRPROC destroy_sync = (PFNEGLDESTROYSYNCKHRPROC)eglGetProcAddress("eglDestroySyncKHR");
    if (!create_sync || !wait_sync || !query_sync || !destroy_sync)
        return 0;
    EGLSyncKHR sync = create_sync(display, EGL_SYNC_FENCE_KHR, NULL);
    if (sync == EGL_NO_SYNC_KHR)
        return 0;
    EGLint type = 0;
    int ok = wait_sync(display, sync, EGL_SYNC_FLUSH_COMMANDS_BIT_KHR, 1000000000) == EGL_CONDITION_SATISFIED_KHR &&
             query_sync(display, sync, EGL_SYNC_TYPE_KHR, &type) && type == EGL_SYNC_FENCE_KHR;
    if (!destroy_sync(display, sync))
        return 0;

    PFNEGLCREATEIMAGEKHRPROC create_image = (PFNEGLCREATEIMAGEKHRPROC)eglGetProcAddress("eglCreateImageKHR");
    PFNEGLDESTROYIMAGEKHRPROC destroy_image = (PFNEGLDESTROYIMAGEKHRPROC)eglGetProcAddress("eglDestroyImageKHR");
    if (!create_image || !destroy_image)
        return 0;
    const EGLint attrs[] = { EGL_IMAGE_PRESERVED_KHR, EGL_TRUE, EGL_NONE };
    const EGLImageKHR image = create_image(display, context, EGL_GL_TEXTURE_2D_KHR,
                                          (EGLClientBuffer)(uintptr_t)texture, attrs);
    if (image == EGL_NO_IMAGE_KHR)
        return 0;
    return destroy_image(display, image) && ok;
}

static void draw(ANativeWindow* window)
{
#ifdef MEGLER_TEST_NATIVE_GLUE
    const EGLint version = 2;
#else
    const EGLint version = 3;
#endif
    const EGLint config_attrs[] = {
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE, version == 3 ? 0x0040 : EGL_OPENGL_ES2_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE
    };
    const EGLint context_attrs[] = { EGL_CONTEXT_CLIENT_VERSION, version, EGL_NONE };
    const EGLint es31_attrs[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_CONTEXT_MINOR_VERSION_KHR, 1, EGL_NONE };
    EGLDisplay display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    EGLConfig config = NULL;
    EGLint count = 0;
    EGLSurface surface = EGL_NO_SURFACE;
    EGLContext context = EGL_NO_CONTEXT;
    int shown = 0;

    if (display != EGL_NO_DISPLAY && eglInitialize(display, NULL, NULL) &&
        eglChooseConfig(display, config_attrs, &config, 1, &count) && count >= 1) {
        if (version == 3)
            context = eglCreateContext(display, config, EGL_NO_CONTEXT, es31_attrs);
        const int requested_es31 = context != EGL_NO_CONTEXT;
        if (!requested_es31) {
            eglGetError();
            context = eglCreateContext(display, config, EGL_NO_CONTEXT, context_attrs);
        }
        surface = eglCreateWindowSurface(display, config, window, NULL);
        if (context != EGL_NO_CONTEXT && surface != EGL_NO_SURFACE &&
            eglMakeCurrent(display, surface, surface, context)) {
            const int width = ANativeWindow_getWidth(window), height = ANativeWindow_getHeight(window);
            GLuint framebuffer = 0, attachment = 0;
            int ready = version != 3 || (volume_upload() && compressed_upload() && framebuffer_clear() && texture_copies());
            if (version == 3) {
                const GLenum color = GL_COLOR_ATTACHMENT0;
                GLint major = 0, minor = 0, extensions = 0;
                glGetIntegerv(GL_MAJOR_VERSION, &major);
                glGetIntegerv(GL_MINOR_VERSION, &minor);
                if (requested_es31 && ready && (major > 3 || (major == 3 && minor >= 1)))
                    __android_log_write(ANDROID_LOG_INFO, "MeglerArm64Probe", "ARM64 ES 3.1 context active");
                ready = ready && (!requested_es31 || major > 3 || (major == 3 && minor >= 1));
                glGetIntegerv(GL_NUM_EXTENSIONS, &extensions);
                glGenTextures(1, &attachment);
                glBindTexture(GL_TEXTURE_2D, attachment);
                glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, width, height);
                glGenFramebuffers(1, &framebuffer);
                glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
                glFramebufferTexture2D(GL_FRAMEBUFFER, color, GL_TEXTURE_2D, attachment, 0);
                glDrawBuffers(1, &color);
                ready = ready && major >= 3 && extensions > 0 && glGetStringi(GL_EXTENSIONS, (GLuint)(extensions - 1)) &&
                        glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
                const GLubyte* outside = glGetStringi(GL_EXTENSIONS, (GLuint)extensions);
                const GLenum extension_error = glGetError();
                ready = ready && !outside && extension_error == GL_INVALID_VALUE;
            }
            glViewport(0, 0, width, height);
            glClearColor(0.25f, 0.5f, 0.75f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);
            glEnable(GL_SCISSOR_TEST);
            glScissor(0, height / 2, width, height - height / 2);
            glClearColor(0.75f, 0.25f, 0.5f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);
            glDisable(GL_SCISSOR_TEST);
            ready = ready && triangles(version == 3, width, height);
            if (version == 3) {
                glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
                glBlitFramebuffer(0, 0, width, height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
                const GLsync fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
                if (fence) {
                    GLint length = 0, type = 0;
                    const GLenum wait = glClientWaitSync(fence, GL_SYNC_FLUSH_COMMANDS_BIT, 1000000000);
                    glGetSynciv(fence, GL_OBJECT_TYPE, 1, &length, &type);
                    ready = ready && glIsSync(fence) && length == 1 && type == GL_SYNC_FENCE &&
                            (wait == GL_CONDITION_SATISFIED || wait == GL_ALREADY_SIGNALED);
                    glDeleteSync(fence);
                } else {
                    ready = 0;
                }
                ready = egl_objects(display, context, attachment) && ready;
                glBindFramebuffer(GL_FRAMEBUFFER, 0);
                glDeleteFramebuffers(1, &framebuffer);
                glDeleteTextures(1, &attachment);
            }
            shown = ready && glGetError() == GL_NO_ERROR && eglSwapBuffers(display, surface);
            if (eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT)) {
                /* A late upload during teardown has no current texture or pixel-unpack state. */
                const GLubyte pixel[] = {0, 0, 0, 255};
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
                glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
            }
        }
    }
    if (surface != EGL_NO_SURFACE)
        eglDestroySurface(display, surface);
    if (context != EGL_NO_CONTEXT)
        eglDestroyContext(display, context);

    __android_log_write(shown ? ANDROID_LOG_INFO : ANDROID_LOG_ERROR, "MeglerArm64Probe",
                        shown ? "ARM64 EGL frame drawn" : "ARM64 EGL drawing failed");
}

#ifdef MEGLER_TEST_NATIVE_GLUE
static void app_command(struct android_app* app, int32_t command)
{
    if (command == APP_CMD_INIT_WINDOW && app->window)
        draw(app->window);
}

static int32_t input_event(struct android_app* app, AInputEvent* event)
{
    (void)app;
    if (AInputEvent_getType(event) == AINPUT_EVENT_TYPE_MOTION &&
        AMotionEvent_getAction(event) == AMOTION_EVENT_ACTION_DOWN &&
        AMotionEvent_getPointerId(event, 0) == 3 &&
        AMotionEvent_getX(event, 0) == 31.25f && AMotionEvent_getY(event, 0) == 54.5f) {
        __android_log_write(ANDROID_LOG_INFO, "MeglerArm64Probe", "ARM64 android_main received touch");
        return 1;
    }
    return 0;
}

static void* worker(void* data)
{
    int* value = (int*)data;
    ++*value;
    return data;
}

static int run_workers(void)
{
    int value = 0;
    // More workers over time than the translator allows concurrently.
    for (int i = 0; i < 20; ++i) {
        pthread_t thread;
        void* answer = NULL;
        if (pthread_create(&thread, NULL, worker, &value) != 0 ||
            pthread_join(thread, &answer) != 0 || answer != &value || value != i + 1)
            return 0;
    }
    return 1;
}

void android_main(struct android_app* app)
{
    __android_log_write(ANDROID_LOG_INFO, "MeglerArm64Probe", "ARM64 android_main started");
    if (run_workers())
        __android_log_write(ANDROID_LOG_INFO, "MeglerArm64Probe", "ARM64 android_main joined 20 workers");
    else
        __android_log_write(ANDROID_LOG_ERROR, "MeglerArm64Probe", "ARM64 android_main worker failed");
    app->onAppCmd = app_command;
    app->onInputEvent = input_event;
    int timed_out = 0;
    while (!app->destroyRequested) {
        struct android_poll_source* source = NULL;
        const int timeout = app->window && !timed_out ? 20 : -1;
        const int ident = ALooper_pollAll(timeout, NULL, NULL, (void**)&source);
        if (ident == ALOOPER_POLL_TIMEOUT && !timed_out) {
            timed_out = 1;
            __android_log_write(ANDROID_LOG_INFO, "MeglerArm64Probe", "ARM64 android_main poll timed out");
        }
        if (ident >= 0 && source)
            source->process(app, source);
        if (ident == ALOOPER_POLL_ERROR) {
            __android_log_write(ANDROID_LOG_ERROR, "MeglerArm64Probe", "ARM64 android_main poll failed");
            return;
        }
    }
    __android_log_write(ANDROID_LOG_INFO, "MeglerArm64Probe", "ARM64 android_main destroyed");
}
#else
static void draw_and_finish(ANativeActivity* activity, ANativeWindow* window)
{
    draw(window);
    ANativeActivity_finish(activity);
}

void ANativeActivity_onCreate(ANativeActivity* activity, void* saved_state, size_t saved_size)
{
    (void)saved_state;
    (void)saved_size;
    activity->callbacks->onNativeWindowCreated = draw_and_finish;
}
#endif
