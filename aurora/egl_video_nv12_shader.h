#ifndef ANDROID_COMPATIBILITY_LAYER_EGL_VIDEO_NV12_SHADER_H
#define ANDROID_COMPATIBILITY_LAYER_EGL_VIDEO_NV12_SHADER_H

static const char *const auroraVideoNv12VertexShader =
    "attribute vec2 pos;\n"
    "void main() { gl_Position = vec4(pos, 0.0, 1.0); }\n";

static const char *const auroraVideoNv12FragmentShader =
    "precision highp float;\n"
    "uniform sampler2D luma, chroma;\n"
    "uniform vec2 ySize, uvSize, crop;\n"
    "uniform float height, yOffset, ky;\n"
    "uniform vec4 coeff;\n"
    "void main() {\n"
    "  vec2 p = vec2(floor(gl_FragCoord.x), height - 1.0 - floor(gl_FragCoord.y)) + crop;\n"
    "  float y = floor(texture2D(luma, (p + 0.5) / ySize).r * 255.0 + 0.5) - yOffset;\n"
    "  vec2 uv = floor(texture2D(chroma, (floor(p / 2.0) + 0.5) / uvSize).rg * 255.0 + 0.5) - 128.0;\n"
    "  vec3 c = vec3(ky * y + coeff.x * uv.y, ky * y - coeff.y * uv.x - coeff.z * uv.y,\n"
    "                ky * y + coeff.w * uv.x);\n"
    "  gl_FragColor = vec4(clamp(floor((c + 128.0) / 256.0), 0.0, 255.0) / 255.0, 1.0);\n"
    "}\n";

#endif
