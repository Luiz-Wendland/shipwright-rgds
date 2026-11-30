#include "ship/window/Window.h"
#ifdef ENABLE_OPENGL

#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <map>
#include <unordered_map>

#ifndef _LANGUAGE_C
#define _LANGUAGE_C
#endif

#ifdef __MINGW32__
#define FOR_WINDOWS 1
#else
#define FOR_WINDOWS 0
#endif

#include "fast/backends/gfx_opengl.h"
#include "fast/BananaFast3dDiag.h"
#include "ship/window/gui/Gui.h"
#include <prism/processor.h>
#include <fstream>
#include "ship/Context.h"
#include "ship/resource/factory/ShaderFactory.h"
#include "fast/interpreter.h"
#include "ship/config/ConsoleVariable.h"

namespace Fast {

namespace Diag = BananaFast3dDiag;

#ifdef USE_OPENGLES
// GL_EXT_disjoint_timer_query tokens; GLES3 core query calls accept them.
// Defined locally so the build does not depend on gl2ext.h being included.
static constexpr GLenum kBananaTimeElapsedExt = 0x88BF;
static constexpr GLenum kBananaGpuDisjointExt = 0x8FBB;

// GL_EXT_buffer_storage tokens (Khronos GLES2/gl2ext.h, verified locally in
// /usr/include/GLES2/gl2ext.h). glBufferStorageEXT is resolved at runtime;
// the BananaOS GLESv2 stub does not export a core glBufferStorage symbol.
static constexpr GLbitfield kBananaMapWriteBitExt = 0x0002;
static constexpr GLbitfield kBananaMapPersistentBitExt = 0x0040;
static constexpr GLbitfield kBananaMapCoherentBitExt = 0x0080;
static constexpr GLbitfield kBananaDynamicStorageBitExt = 0x0100;

// Ring regions are aligned to the active shader's vertex stride (a whole
// number of vertices), so glDrawArrays' `first` argument is the only thing
// that changes per draw. Attribute pointers are refreshed only when the
// effective VBO changes, never per draw.
static constexpr size_t kBananaInitialStreamCapacity = 64 * 1024;
static constexpr size_t kBananaMaxRetiredBuffers = 8;

static size_t BananaAlignUp(size_t value, size_t alignment) {
    if (alignment <= 1) return value;
    const size_t remainder = value % alignment;
    return remainder == 0 ? value : value + (alignment - remainder);
}

enum class BananaFenceState : uint8_t { Signaled, Pending, Unknown };

static BananaFenceState BananaFenceQuery(GLsync sync) {
    const GLenum status = glClientWaitSync(sync, 0, 0);
    const bool signaled = status == GL_ALREADY_SIGNALED || status == GL_CONDITION_SATISFIED;
    if (BananaFast3dDiag::Enabled()) BananaFast3dDiag::RecordFencePoll(signaled);
    if (signaled) return BananaFenceState::Signaled;
    // GL_WAIT_FAILED means the sync is invalid or the driver could not answer.
    // It is never proof that GPU reads of the region have finished.
    if (status == GL_WAIT_FAILED) {
        if (BananaFast3dDiag::Enabled()) BananaFast3dDiag::RecordFenceUnknown();
        return BananaFenceState::Unknown;
    }
    return BananaFenceState::Pending;
}

#endif

int GfxRenderingAPIOGL::GetMaxTextureSize() {
    GLint max_texture_size;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_texture_size);
    return max_texture_size;
}

const char* GfxRenderingAPIOGL::GetName() {
    return "OpenGL";
}

GfxClipParameters GfxRenderingAPIOGL::GetClipParameters() {
    return { false, mFrameBuffers[mCurrentFrameBuffer].invertY };
}

static void VertexArraySetAttribs(ShaderProgram* prg) {
    size_t numFloats = prg->numFloats;
    size_t pos = 0;

    for (int i = 0; i < prg->numAttribs; i++) {
        if (prg->attribLocations[i] >= 0) {
            glEnableVertexAttribArray(prg->attribLocations[i]);
            glVertexAttribPointer(prg->attribLocations[i], prg->attribSizes[i], GL_FLOAT, GL_FALSE,
                                  numFloats * sizeof(float), (void*)(pos * sizeof(float)));
        }
        pos += prg->attribSizes[i];
    }
}

void GfxRenderingAPIOGL::SetUniforms(ShaderProgram* prg) const {
    glUniform1i(prg->frameCountLocation, mFrameCount);
    glUniform1f(prg->noiseScaleLocation, mCurrentNoiseScale);
}

void GfxRenderingAPIOGL::SetPerDrawUniforms() {
    ShaderProgram* prg = mCurrentShaderProgram;
    if (!mSkipRedundantUniforms) {
        glUniform1f(prg->prim_depth_location, mCurrentPrimDepth);

        if (prg->usedTextures[0] || prg->usedTextures[1]) {
            GLint filtering[2] = { textures[mCurrentTextureIds[0]].filtering, textures[mCurrentTextureIds[1]].filtering };
            glUniform1iv(prg->texture_filtering_location, 2, filtering);

            GLint width[2] = { textures[mCurrentTextureIds[0]].width, textures[mCurrentTextureIds[1]].width };
            glUniform1iv(prg->texture_width_location, 2, width);

            GLint height[2] = { textures[mCurrentTextureIds[0]].height, textures[mCurrentTextureIds[1]].height };
            glUniform1iv(prg->texture_height_location, 2, height);
        }
        return;
    }

    uint32_t primDepthBits;
    static_assert(sizeof(primDepthBits) == sizeof(mCurrentPrimDepth));
    std::memcpy(&primDepthBits, &mCurrentPrimDepth, sizeof(primDepthBits));
    if (prg->prim_depth_location >= 0 &&
        (!prg->primDepthCacheValid || prg->primDepthBits != primDepthBits)) {
        glUniform1f(prg->prim_depth_location, mCurrentPrimDepth);
        prg->primDepthBits = primDepthBits;
        prg->primDepthCacheValid = true;
    }

    if (prg->usedTextures[0] || prg->usedTextures[1]) {
        GLint filtering[2] = { textures[mCurrentTextureIds[0]].filtering, textures[mCurrentTextureIds[1]].filtering };
        GLint width[2] = { textures[mCurrentTextureIds[0]].width, textures[mCurrentTextureIds[1]].width };
        GLint height[2] = { textures[mCurrentTextureIds[0]].height, textures[mCurrentTextureIds[1]].height };
        if (prg->texture_filtering_location >= 0 &&
            (!prg->textureFilteringCacheValid ||
             std::memcmp(prg->textureFiltering, filtering, sizeof(filtering)) != 0)) {
            glUniform1iv(prg->texture_filtering_location, 2, filtering);
            std::memcpy(prg->textureFiltering, filtering, sizeof(filtering));
            prg->textureFilteringCacheValid = true;
        }
        if (prg->texture_width_location >= 0 &&
            (!prg->textureWidthCacheValid || std::memcmp(prg->textureWidth, width, sizeof(width)) != 0)) {
            glUniform1iv(prg->texture_width_location, 2, width);
            std::memcpy(prg->textureWidth, width, sizeof(width));
            prg->textureWidthCacheValid = true;
        }
        if (prg->texture_height_location >= 0 &&
            (!prg->textureHeightCacheValid || std::memcmp(prg->textureHeight, height, sizeof(height)) != 0)) {
            glUniform1iv(prg->texture_height_location, 2, height);
            std::memcpy(prg->textureHeight, height, sizeof(height));
            prg->textureHeightCacheValid = true;
        }
    }
}

void GfxRenderingAPIOGL::UnloadShader(ShaderProgram* old_prg) {
    if (old_prg != nullptr && old_prg == mLastLoadedShader) {
        const bool diag = Diag::Enabled();
        const auto t0 = diag ? Diag::Clock::now() : Diag::Clock::time_point{};
        for (unsigned int i = 0; i < old_prg->numAttribs; i++) {
            if (old_prg->attribLocations[i] >= 0) {
                glDisableVertexAttribArray(old_prg->attribLocations[i]);
            }
        }
        mLastLoadedShader = nullptr;
        if (diag) {
            Diag::RecordAttribs(Diag::Milli(Diag::Clock::now() - t0).count(),
                                (mFrameCount % Diag::PhaseSampleEvery()) == 0);
            Diag::AddClockReads(2);
        }
    }
}

void GfxRenderingAPIOGL::LoadShader(ShaderProgram* new_prg) {
    const bool diag = Diag::Enabled();
    const auto t0 = diag ? Diag::Clock::now() : Diag::Clock::time_point{};
    // if (!new_prg) return;
    mCurrentShaderProgram = new_prg;
    if (new_prg != mLastLoadedShader) {
        glUseProgram(new_prg->openglProgramId);
        VertexArraySetAttribs(new_prg);
        mLastLoadedShader = new_prg;
    }
    const auto t1 = diag ? Diag::Clock::now() : Diag::Clock::time_point{};
    SetUniforms(new_prg);
    if (diag) {
        const bool sampled = (mFrameCount % Diag::PhaseSampleEvery()) == 0;
        Diag::RecordAttribs(Diag::Milli(t1 - t0).count(), sampled);
        Diag::RecordShaderUniforms(Diag::Milli(Diag::Clock::now() - t1).count(), sampled);
        Diag::AddClockReads(3);
    }
}

#define RAND_NOISE "((random(vec3(floor(gl_FragCoord.xy * noise_scale), float(frame_count))) + 1.0) / 2.0)"

static const char* shader_item_to_str(uint32_t item, bool with_alpha, bool only_alpha, bool inputs_have_alpha,
                                      bool first_cycle, bool hint_single_element) {
    if (!only_alpha) {
        switch (item) {
            case SHADER_0:
                return with_alpha ? "vec4(0.0, 0.0, 0.0, 0.0)" : "vec3(0.0, 0.0, 0.0)";
            case SHADER_1:
                return with_alpha ? "vec4(1.0, 1.0, 1.0, 1.0)" : "vec3(1.0, 1.0, 1.0)";
            case SHADER_INPUT_1:
                return with_alpha || !inputs_have_alpha ? "vInput1" : "vInput1.rgb";
            case SHADER_INPUT_2:
                return with_alpha || !inputs_have_alpha ? "vInput2" : "vInput2.rgb";
            case SHADER_INPUT_3:
                return with_alpha || !inputs_have_alpha ? "vInput3" : "vInput3.rgb";
            case SHADER_INPUT_4:
                return with_alpha || !inputs_have_alpha ? "vInput4" : "vInput4.rgb";
            case SHADER_TEXEL0:
                return first_cycle ? (with_alpha ? "texVal0" : "texVal0.rgb")
                                   : (with_alpha ? "texVal1" : "texVal1.rgb");
            case SHADER_TEXEL0A:
                return first_cycle
                           ? (hint_single_element ? "texVal0.a"
                                                  : (with_alpha ? "vec4(texVal0.a, texVal0.a, texVal0.a, texVal0.a)"
                                                                : "vec3(texVal0.a, texVal0.a, texVal0.a)"))
                           : (hint_single_element ? "texVal1.a"
                                                  : (with_alpha ? "vec4(texVal1.a, texVal1.a, texVal1.a, texVal1.a)"
                                                                : "vec3(texVal1.a, texVal1.a, texVal1.a)"));
            case SHADER_TEXEL1A:
                return first_cycle
                           ? (hint_single_element ? "texVal1.a"
                                                  : (with_alpha ? "vec4(texVal1.a, texVal1.a, texVal1.a, texVal1.a)"
                                                                : "vec3(texVal1.a, texVal1.a, texVal1.a)"))
                           : (hint_single_element ? "texVal0.a"
                                                  : (with_alpha ? "vec4(texVal0.a, texVal0.a, texVal0.a, texVal0.a)"
                                                                : "vec3(texVal0.a, texVal0.a, texVal0.a)"));
            case SHADER_TEXEL1:
                return first_cycle ? (with_alpha ? "texVal1" : "texVal1.rgb")
                                   : (with_alpha ? "texVal0" : "texVal0.rgb");
            case SHADER_COMBINED:
                return with_alpha ? "texel" : "texel.rgb";
            case SHADER_NOISE:
                return with_alpha ? "vec4(" RAND_NOISE ", " RAND_NOISE ", " RAND_NOISE ", " RAND_NOISE ")"
                                  : "vec3(" RAND_NOISE ", " RAND_NOISE ", " RAND_NOISE ")";
        }
    } else {
        switch (item) {
            case SHADER_0:
                return "0.0";
            case SHADER_1:
                return "1.0";
            case SHADER_INPUT_1:
                return "vInput1.a";
            case SHADER_INPUT_2:
                return "vInput2.a";
            case SHADER_INPUT_3:
                return "vInput3.a";
            case SHADER_INPUT_4:
                return "vInput4.a";
            case SHADER_TEXEL0:
                return first_cycle ? "texVal0.a" : "texVal1.a";
            case SHADER_TEXEL0A:
                return first_cycle ? "texVal0.a" : "texVal1.a";
            case SHADER_TEXEL1A:
                return first_cycle ? "texVal1.a" : "texVal0.a";
            case SHADER_TEXEL1:
                return first_cycle ? "texVal1.a" : "texVal0.a";
            case SHADER_COMBINED:
                return "texel.a";
            case SHADER_NOISE:
                return RAND_NOISE;
        }
    }
    return "";
}

bool get_bool(prism::ContextTypes* value) {
    if (std::holds_alternative<int>(*value)) {
        return std::get<int>(*value) == 1;
    }
    return false;
}

prism::ContextTypes* append_formula(prism::ContextTypes* _, prism::ContextTypes* a_arg, prism::ContextTypes* a_single,
                                    prism::ContextTypes* a_mult, prism::ContextTypes* a_mix,
                                    prism::ContextTypes* a_with_alpha, prism::ContextTypes* a_only_alpha,
                                    prism::ContextTypes* a_alpha, prism::ContextTypes* a_first_cycle) {
    auto c = std::get<prism::MTDArray<int>>(*a_arg);
    bool do_single = get_bool(a_single);
    bool do_multiply = get_bool(a_mult);
    bool do_mix = get_bool(a_mix);
    bool with_alpha = get_bool(a_with_alpha);
    bool only_alpha = get_bool(a_only_alpha);
    bool opt_alpha = get_bool(a_alpha);
    bool first_cycle = get_bool(a_first_cycle);
    std::string out = "";
    if (do_single) {
        out += shader_item_to_str(c.at(only_alpha, 3), with_alpha, only_alpha, opt_alpha, first_cycle, false);
    } else if (do_multiply) {
        out += shader_item_to_str(c.at(only_alpha, 0), with_alpha, only_alpha, opt_alpha, first_cycle, false);
        out += " * ";
        out += shader_item_to_str(c.at(only_alpha, 2), with_alpha, only_alpha, opt_alpha, first_cycle, true);
    } else if (do_mix) {
        out += "mix(";
        out += shader_item_to_str(c.at(only_alpha, 1), with_alpha, only_alpha, opt_alpha, first_cycle, false);
        out += ", ";
        out += shader_item_to_str(c.at(only_alpha, 0), with_alpha, only_alpha, opt_alpha, first_cycle, false);
        out += ", ";
        out += shader_item_to_str(c.at(only_alpha, 2), with_alpha, only_alpha, opt_alpha, first_cycle, true);
        out += ")";
    } else {
        out += "(";
        out += shader_item_to_str(c.at(only_alpha, 0), with_alpha, only_alpha, opt_alpha, first_cycle, false);
        out += " - ";
        out += shader_item_to_str(c.at(only_alpha, 1), with_alpha, only_alpha, opt_alpha, first_cycle, false);
        out += ") * ";
        out += shader_item_to_str(c.at(only_alpha, 2), with_alpha, only_alpha, opt_alpha, first_cycle, true);
        out += " + ";
        out += shader_item_to_str(c.at(only_alpha, 3), with_alpha, only_alpha, opt_alpha, first_cycle, false);
    }
    return new prism::ContextTypes{ out };
}

std::optional<std::string> opengl_include_fs(const std::string& path) {
    auto init = std::make_shared<Ship::ResourceInitData>();
    init->Type = (uint32_t)Ship::ResourceType::Shader;
    init->ByteOrder = Ship::Endianness::Native;
    init->Format = RESOURCE_FORMAT_BINARY;
    auto res = std::static_pointer_cast<Ship::Shader>(
        Ship::Context::GetRawInstance()->GetResourceManager()->LoadResource(path, true, init));
    if (res == nullptr) {
        return std::nullopt;
    }
    auto inc = static_cast<std::string*>(res->GetRawPointer());
    return *inc;
}

std::string GfxRenderingAPIOGL::BuildFsShader(const CCFeatures& cc_features) {
    prism::Processor processor;
    prism::ContextItems mContext = {
        { "VERTEX_SHADER", false },
        { "o_c", M_ARRAY(cc_features.c, int, 2, 2, 4) },
        { "o_alpha", cc_features.opt_alpha },
        { "o_fog", cc_features.opt_fog },
        { "o_texture_edge", cc_features.opt_texture_edge },
        { "o_noise", cc_features.opt_noise },
        { "o_2cyc", cc_features.opt_2cyc },
        { "o_alpha_threshold", cc_features.opt_alpha_threshold },
        { "o_invisible", cc_features.opt_invisible },
        { "o_grayscale", cc_features.opt_grayscale },
        { "o_prim_depth", cc_features.opt_prim_depth },
        { "o_textures", M_ARRAY(cc_features.usedTextures, bool, 2) },
        { "o_masks", M_ARRAY(cc_features.used_masks, bool, 2) },
        { "o_blend", M_ARRAY(cc_features.used_blend, bool, 2) },
        { "o_clamp", M_ARRAY(cc_features.clamp, bool, 2, 2) },
        { "o_inputs", cc_features.numInputs },
        { "o_do_mix", M_ARRAY(cc_features.do_mix, bool, 2, 2) },
        { "o_do_single", M_ARRAY(cc_features.do_single, bool, 2, 2) },
        { "o_do_multiply", M_ARRAY(cc_features.do_multiply, bool, 2, 2) },
        { "o_color_alpha_same", M_ARRAY(cc_features.color_alpha_same, bool, 2) },
        { "FILTER_THREE_POINT", FILTER_THREE_POINT },
        { "FILTER_LINEAR", FILTER_LINEAR },
        { "FILTER_NONE", FILTER_NONE },
        { "srgb_mode", mSrgbMode },
        { "SHADER_0", SHADER_0 },
        { "SHADER_INPUT_1", SHADER_INPUT_1 },
        { "SHADER_INPUT_2", SHADER_INPUT_2 },
        { "SHADER_INPUT_3", SHADER_INPUT_3 },
        { "SHADER_INPUT_4", SHADER_INPUT_4 },
        { "SHADER_INPUT_5", SHADER_INPUT_5 },
        { "SHADER_INPUT_6", SHADER_INPUT_6 },
        { "SHADER_INPUT_7", SHADER_INPUT_7 },
        { "SHADER_TEXEL0", SHADER_TEXEL0 },
        { "SHADER_TEXEL0A", SHADER_TEXEL0A },
        { "SHADER_TEXEL1", SHADER_TEXEL1 },
        { "SHADER_TEXEL1A", SHADER_TEXEL1A },
        { "SHADER_1", SHADER_1 },
        { "SHADER_COMBINED", SHADER_COMBINED },
        { "SHADER_NOISE", SHADER_NOISE },
        { "o_three_point_filtering", mCurrentFilterMode == FILTER_THREE_POINT },
        { "append_formula", (InvokeFunc)append_formula },
#ifdef __APPLE__
        { "GLSL_VERSION", "#version 410 core" },
        { "attr", "in" },
        { "opengles", false },
        { "core_opengl", true },
        { "texture", "texture" },
        { "vOutColor", "vOutColor" },
#elif defined(USE_OPENGLES)
        { "GLSL_VERSION", "#version 300 es\nprecision mediump float;" },
        { "attr", "in" },
        { "opengles", true },
        { "core_opengl", false },
        { "texture", "texture" },
        { "vOutColor", "vOutColor" },
#else
        { "GLSL_VERSION", "#version 130" },
        { "attr", "varying" },
        { "opengles", false },
        { "core_opengl", false },
        { "texture", "texture2D" },
        { "vOutColor", "gl_FragColor" },
#endif
    };
    processor.populate(mContext);
    auto init = std::make_shared<Ship::ResourceInitData>();
    init->Type = (uint32_t)Ship::ResourceType::Shader;
    init->ByteOrder = Ship::Endianness::Native;
    init->Format = RESOURCE_FORMAT_BINARY;
    const char* shaderName = Fast::gfx_get_shader(cc_features.shader_id);
    std::string path = "shaders/opengl/default.shader.glsl";

    if (nullptr != shaderName) {
        path = std::string(shaderName) + ".glsl";
    }

    auto res = static_pointer_cast<Ship::Shader>(
        Ship::Context::GetRawInstance()->GetResourceManager()->LoadResource(path, true, init));

    if (res == nullptr) {
        SPDLOG_ERROR("Failed to load default fragment shader, missing f3d.o2r?");
        abort();
    }

    auto shader = static_cast<std::string*>(res->GetRawPointer());
    processor.load(*shader);
    processor.bind_include_loader(opengl_include_fs);
    auto result = processor.process();
    // SPDLOG_INFO("=========== FRAGMENT SHADER ============");
    // SPDLOG_INFO(result);
    // SPDLOG_INFO("========================================");
    return result;
}

static size_t numFloats = 0;

static prism::ContextTypes* UpdateFloats(prism::ContextTypes* _, prism::ContextTypes* num) {
    numFloats += std::get<int>(*num);
    return nullptr;
}

static std::string BuildVsShader(const CCFeatures& cc_features) {
    numFloats = 4;
    prism::Processor processor;
    prism::ContextItems mContext = { { "VERTEX_SHADER", true },
                                     { "o_textures", M_ARRAY(cc_features.usedTextures, bool, 2) },
                                     { "o_clamp", M_ARRAY(cc_features.clamp, bool, 2, 2) },
                                     { "o_fog", cc_features.opt_fog },
                                     { "o_grayscale", cc_features.opt_grayscale },
                                     { "o_alpha", cc_features.opt_alpha },
                                     { "o_inputs", cc_features.numInputs },
                                     { "update_floats", (InvokeFunc)UpdateFloats },
#ifdef __APPLE__
                                     { "GLSL_VERSION", "#version 410 core" },
                                     { "attr", "in" },
                                     { "out", "out" },
                                     { "opengles", false }
#elif defined(USE_OPENGLES)
                                     { "GLSL_VERSION", "#version 300 es" },
                                     { "attr", "in" },
                                     { "out", "out" },
                                     { "opengles", true }
#else
                                     { "GLSL_VERSION", "#version 110" },
                                     { "attr", "attribute" },
                                     { "out", "varying" },
                                     { "opengles", false }
#endif
    };
    processor.populate(mContext);

    auto init = std::make_shared<Ship::ResourceInitData>();
    init->Type = (uint32_t)Ship::ResourceType::Shader;
    init->ByteOrder = Ship::Endianness::Native;
    init->Format = RESOURCE_FORMAT_BINARY;
    const char* shaderName = Fast::gfx_get_shader(cc_features.shader_id);
    std::string path = "shaders/opengl/default.shader.glsl";

    if (nullptr != shaderName) {
        path = std::string(shaderName) + ".glsl";
    }

    auto res = static_pointer_cast<Ship::Shader>(
        Ship::Context::GetRawInstance()->GetResourceManager()->LoadResource(path, true, init));

    if (res == nullptr) {
        SPDLOG_ERROR("Failed to load default vertex shader, missing f3d.o2r?");
        abort();
    }

    auto shader = static_cast<std::string*>(res->GetRawPointer());
    processor.load(*shader);
    processor.bind_include_loader(opengl_include_fs);
    auto result = processor.process();
    // SPDLOG_INFO("=========== VERTEX SHADER ============");
    // SPDLOG_INFO(result);
    // SPDLOG_INFO("========================================");
    return result;
}

void GfxRenderingAPIOGL::ClearShaderCache() {
    mShaderProgramPool.clear();
    mCurrentShaderProgram = nullptr;
    mLastLoadedShader = nullptr;
}

ShaderProgram* GfxRenderingAPIOGL::CreateAndLoadNewShader(uint64_t shader_id0, uint64_t shader_id1) {
    CCFeatures cc_features;
    gfx_cc_get_features(shader_id0, shader_id1, &cc_features);
    const auto fs_buf = BuildFsShader(cc_features);
    const auto vs_buf = BuildVsShader(cc_features);
    const GLchar* sources[2] = { vs_buf.data(), fs_buf.data() };
    const GLint lengths[2] = { (GLint)vs_buf.size(), (GLint)fs_buf.size() };
    GLint success;

    GLuint vertex_shader = glCreateShader(GL_VERTEX_SHADER);
    glShaderSource(vertex_shader, 1, &sources[0], &lengths[0]);
    glCompileShader(vertex_shader);
    glGetShaderiv(vertex_shader, GL_COMPILE_STATUS, &success);
    if (!success) {
        GLint max_length = 0;
        glGetShaderiv(vertex_shader, GL_INFO_LOG_LENGTH, &max_length);
        char error_log[1024];
        // fprintf(stderr, "Vertex shader compilation failed\n");
        glGetShaderInfoLog(vertex_shader, max_length, &max_length, &error_log[0]);
        // fprintf(stderr, "%s\n", &error_log[0]);
        abort();
    }

    GLuint fragment_shader = glCreateShader(GL_FRAGMENT_SHADER);
    glShaderSource(fragment_shader, 1, &sources[1], &lengths[1]);
    glCompileShader(fragment_shader);
    glGetShaderiv(fragment_shader, GL_COMPILE_STATUS, &success);
    if (!success) {
        GLint max_length = 0;
        glGetShaderiv(fragment_shader, GL_INFO_LOG_LENGTH, &max_length);
        char error_log[1024];
        fprintf(stderr, "Fragment shader compilation failed\n");
        glGetShaderInfoLog(fragment_shader, max_length, &max_length, &error_log[0]);
        fprintf(stderr, "%s\n", &error_log[0]);
        abort();
    }

    GLuint shader_program = glCreateProgram();
    glAttachShader(shader_program, vertex_shader);
    glAttachShader(shader_program, fragment_shader);
    glLinkProgram(shader_program);

    size_t cnt = 0;

    struct ShaderProgram* prg = &mShaderProgramPool[std::make_pair(shader_id0, shader_id1)];
    prg->attribLocations[cnt] = glGetAttribLocation(shader_program, "aVtxPos");
    prg->attribSizes[cnt] = 4;
    ++cnt;

    for (int i = 0; i < 2; i++) {
        if (cc_features.usedTextures[i]) {
            char name[32];
            snprintf(name, sizeof(name), "aTexCoord%d", i);
            prg->attribLocations[cnt] = glGetAttribLocation(shader_program, name);
            prg->attribSizes[cnt] = 2;
            ++cnt;

            for (int j = 0; j < 2; j++) {
                if (cc_features.clamp[i][j]) {
                    snprintf(name, sizeof(name), "aTexClamp%s%d", j == 0 ? "S" : "T", i);
                    prg->attribLocations[cnt] = glGetAttribLocation(shader_program, name);
                    prg->attribSizes[cnt] = 1;
                    ++cnt;
                }
            }
        }
    }

    if (cc_features.opt_fog) {
        prg->attribLocations[cnt] = glGetAttribLocation(shader_program, "aFog");
        prg->attribSizes[cnt] = 4;
        ++cnt;
    }

    if (cc_features.opt_grayscale) {
        prg->attribLocations[cnt] = glGetAttribLocation(shader_program, "aGrayscaleColor");
        prg->attribSizes[cnt] = 4;
        ++cnt;
    }

    for (int i = 0; i < cc_features.numInputs; i++) {
        char name[16];
        snprintf(name, sizeof(name), "aInput%d", i + 1);
        prg->attribLocations[cnt] = glGetAttribLocation(shader_program, name);
        prg->attribSizes[cnt] = cc_features.opt_alpha ? 4 : 3;
        ++cnt;
    }

    prg->openglProgramId = shader_program;
    prg->numInputs = cc_features.numInputs;
    prg->usedTextures[0] = cc_features.usedTextures[0];
    prg->usedTextures[1] = cc_features.usedTextures[1];
    prg->usedTextures[2] = cc_features.used_masks[0];
    prg->usedTextures[3] = cc_features.used_masks[1];
    prg->usedTextures[4] = cc_features.used_blend[0];
    prg->usedTextures[5] = cc_features.used_blend[1];
    prg->numFloats = numFloats;
    prg->numAttribs = cnt;

    prg->frameCountLocation = glGetUniformLocation(shader_program, "frame_count");
    prg->noiseScaleLocation = glGetUniformLocation(shader_program, "noise_scale");
    prg->prim_depth_location = glGetUniformLocation(shader_program, "prim_depth");
    prg->texture_width_location = glGetUniformLocation(shader_program, "texture_width");
    prg->texture_height_location = glGetUniformLocation(shader_program, "texture_height");
    prg->texture_filtering_location = glGetUniformLocation(shader_program, "texture_filtering");

    LoadShader(prg);

    if (cc_features.usedTextures[0]) {
        GLint sampler_location = glGetUniformLocation(shader_program, "uTex0");
        glUniform1i(sampler_location, 0);
    }
    if (cc_features.usedTextures[1]) {
        GLint sampler_location = glGetUniformLocation(shader_program, "uTex1");
        glUniform1i(sampler_location, 1);
    }
    if (cc_features.used_masks[0]) {
        GLint sampler_location = glGetUniformLocation(shader_program, "uTexMask0");
        glUniform1i(sampler_location, 2);
    }
    if (cc_features.used_masks[1]) {
        GLint sampler_location = glGetUniformLocation(shader_program, "uTexMask1");
        glUniform1i(sampler_location, 3);
    }
    if (cc_features.used_blend[0]) {
        GLint sampler_location = glGetUniformLocation(shader_program, "uTexBlend0");
        glUniform1i(sampler_location, 4);
    }
    if (cc_features.used_blend[1]) {
        GLint sampler_location = glGetUniformLocation(shader_program, "uTexBlend1");
        glUniform1i(sampler_location, 5);
    }

    return prg;
}

struct ShaderProgram* GfxRenderingAPIOGL::LookupShader(uint64_t shader_id0, uint64_t shader_id1) {
    auto it = mShaderProgramPool.find(std::make_pair(shader_id0, shader_id1));
    return it == mShaderProgramPool.end() ? nullptr : &it->second;
}

void GfxRenderingAPIOGL::ShaderGetInfo(struct ShaderProgram* prg, uint8_t* numInputs, bool usedTextures[2]) {
    *numInputs = prg->numInputs;
    usedTextures[0] = prg->usedTextures[0];
    usedTextures[1] = prg->usedTextures[1];
}

GLuint GfxRenderingAPIOGL::NewTexture() {
    GLuint ret;
    glGenTextures(1, &ret);
    textures.resize(std::max(textures.size(), (size_t)ret + 1));
    return ret;
}

void GfxRenderingAPIOGL::DeleteTexture(uint32_t texID) {
    glDeleteTextures(1, &texID);
}

void GfxRenderingAPIOGL::SelectTexture(int tile, GLuint texture_id) {
    if (mLastActiveTexture != tile) {
        mLastActiveTexture = tile;
        glActiveTexture(GL_TEXTURE0 + tile);
    }
    if (mLastBoundTextures[tile] != texture_id) {
        mLastBoundTextures[tile] = texture_id;
        glBindTexture(GL_TEXTURE_2D, texture_id);
    }
    mCurrentTextureIds[tile] = texture_id;
    mCurrentTile = tile;
}

void GfxRenderingAPIOGL::UploadTexture(const uint8_t* rgba32_buf, uint32_t width, uint32_t height) {
    if (width == 0 || height == 0) {
        return;
    }
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba32_buf);
    textures[mCurrentTextureIds[mCurrentTile]].width = width;
    textures[mCurrentTextureIds[mCurrentTile]].height = height;
}

#ifdef USE_OPENGLES
#define GL_MIRROR_CLAMP_TO_EDGE 0x8743
#endif

static uint32_t gfx_cm_to_opengl(uint32_t val) {
    switch (val) {
        case G_TX_NOMIRROR | G_TX_CLAMP:
            return GL_CLAMP_TO_EDGE;
        case G_TX_MIRROR | G_TX_WRAP:
            return GL_MIRRORED_REPEAT;
        case G_TX_MIRROR | G_TX_CLAMP:
            return GL_MIRROR_CLAMP_TO_EDGE;
        case G_TX_NOMIRROR | G_TX_WRAP:
            return GL_REPEAT;
    }
    return 0;
}

void GfxRenderingAPIOGL::SetSamplerParameters(int tile, bool linear_filter, uint32_t cms, uint32_t cmt) {
    if (mLastActiveTexture != tile) {
        mLastActiveTexture = tile;
        glActiveTexture(GL_TEXTURE0 + tile);
    }
    const GLint filter = linear_filter && mCurrentFilterMode == FILTER_LINEAR ? GL_LINEAR : GL_NEAREST;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    textures[mCurrentTextureIds[tile]].filtering = !linear_filter ? FILTER_LINEAR : FILTER_THREE_POINT;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, gfx_cm_to_opengl(cms));
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, gfx_cm_to_opengl(cmt));
}

void GfxRenderingAPIOGL::SetDepthTestAndMask(bool depth_test, bool z_upd) {
    mCurrentDepthTest = depth_test;
    mCurrentDepthMask = z_upd;
}

void GfxRenderingAPIOGL::SetCurrentPrimDepth(float depth) {
    if (depth != mCurrentPrimDepth) {
        mCurrentPrimDepth = depth;
        mPrimDepthDirty = true;
    }
}

void GfxRenderingAPIOGL::SetZmodeDecal(bool zmode_decal) {
    mCurrentZmodeDecal = zmode_decal;
}

void GfxRenderingAPIOGL::SetViewport(int x, int y, int width, int height) {
    glViewport(x, y, width, height);
}

void GfxRenderingAPIOGL::SetScissor(int x, int y, int width, int height) {
    glScissor(x, y, width, height);
}

void GfxRenderingAPIOGL::SetUseAlpha(bool use_alpha) {
    int8_t val = use_alpha ? 1 : 0;
    if (mLastBlendEnabled != val) {
        mLastBlendEnabled = val;
        if (use_alpha) {
            glEnable(GL_BLEND);
        } else {
            glDisable(GL_BLEND);
        }
    }
}

#ifdef USE_OPENGLES
void GfxRenderingAPIOGL::DeleteRetiredBuffer(RetiredStreamBuffer& retired) {
    if (retired.sync != nullptr) {
        glDeleteSync(retired.sync);
        retired.sync = nullptr;
    }
    if (retired.buffer != 0) {
        // Safe even if a submitted draw still references the buffer: GL keeps
        // the storage alive until the GPU is finished with it.
        glDeleteBuffers(1, &retired.buffer);
        retired.buffer = 0;
        if (Diag::Enabled()) Diag::RecordStreamDelete();
    }
}

void GfxRenderingAPIOGL::PruneStreamFenceMarks() {
    for (size_t i = mStreamFenceMarks.size(); i-- > 0;) {
        StreamFenceMark& mark = mStreamFenceMarks[i];
        const BananaFenceState state =
            mark.sync != nullptr ? BananaFenceQuery(mark.sync) : BananaFenceState::Unknown;
        if (state == BananaFenceState::Pending) continue;
        // Unknown ownership: drop the invalid sync, but keep the conservative
        // flag so the buffer is retired instead of wrapped or mapped unsync.
        if (state == BananaFenceState::Unknown) mStreamFenceUnknown = true;
        if (mark.sync != nullptr) glDeleteSync(mark.sync);
        mStreamFenceMarks.erase(mStreamFenceMarks.begin() + static_cast<ptrdiff_t>(i));
    }
}

void GfxRenderingAPIOGL::PollStreamFences() {
    for (size_t i = mRetiredBuffers.size(); i-- > 0;) {
        RetiredStreamBuffer& retired = mRetiredBuffers[i];
        if (retired.sync != nullptr && BananaFenceQuery(retired.sync) == BananaFenceState::Pending) continue;
        DeleteRetiredBuffer(retired);
        mRetiredBuffers.erase(mRetiredBuffers.begin() + static_cast<ptrdiff_t>(i));
    }
    PruneStreamFenceMarks();
}

void GfxRenderingAPIOGL::RetireStreamBuffer() {
    if (mOpenglVbo == 0) return;
    if (mPersistentData != nullptr) {
        glBindBuffer(GL_ARRAY_BUFFER, mOpenglVbo);
        glUnmapBuffer(GL_ARRAY_BUFFER);
        mPersistentData = nullptr;
    }
    // One fence covers every write made to the buffer being retired.
    GLsync sync = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    if (sync != nullptr) {
        if (Diag::Enabled()) Diag::RecordFenceCreate();
    } else {
        mStreamFenceUnknown = true;
        if (Diag::Enabled()) Diag::RecordFenceFail();
    }
    for (StreamFenceMark& mark : mStreamFenceMarks) {
        if (mark.sync != nullptr && mark.sync != sync) glDeleteSync(mark.sync);
    }
    mStreamFenceMarks.clear();
    mFencedOffset = 0;
    // Reclaim whatever is already complete so a long GPU backlog cannot grow
    // the retirement list without bound.
    PollStreamFences();
    mRetiredBuffers.push_back({ mOpenglVbo, sync, mStreamCapacity });
    if (Diag::Enabled()) Diag::RecordStreamRetire();
    // Hard cap: GL deletion is deferred until the GPU is done, so the oldest
    // entries can be released even when their fence has not signaled yet.
    while (mRetiredBuffers.size() > kBananaMaxRetiredBuffers) {
        DeleteRetiredBuffer(mRetiredBuffers.front());
        mRetiredBuffers.erase(mRetiredBuffers.begin());
    }
    mOpenglVbo = 0;
    mBoundStreamBuffer = 0;
    mStreamCapacity = 0;
    mStreamOffset = 0;
}

void GfxRenderingAPIOGL::FenceStreamWrites() {
    if (mOpenglVbo == 0 || mStreamOffset <= mFencedOffset) return;
    GLsync sync = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    if (sync == nullptr) {
        // Without a fence the ownership of everything written so far is
        // unknown: no wrap, no unsynchronized map until a fresh arena exists.
        mStreamFenceUnknown = true;
        if (Diag::Enabled()) Diag::RecordFenceFail();
        return;
    }
    mStreamFenceMarks.push_back({ sync, mStreamOffset });
    mFencedOffset = mStreamOffset;
    if (Diag::Enabled()) Diag::RecordFenceCreate();
}

void GfxRenderingAPIOGL::PrepareStreamBuffer(size_t bytes, size_t vertexStride) {
    // This is the stride glVertexAttribPointer uses for the current shader, so
    // the region base must be a multiple of it for firstVertex to be exact.
    const size_t stride = vertexStride == 0 ? 16 : vertexStride;
    const size_t region = BananaAlignUp(bytes, stride);
    const size_t needed = region == 0 ? stride : region;

    if (mOpenglVbo != 0) {
        // A different shader may use a different stride mid-buffer. Skip any
        // padding needed to put the next region on a whole-vertex boundary.
        const size_t alignedOffset = BananaAlignUp(mStreamOffset, stride);
        if (alignedOffset <= mStreamCapacity) {
            if (alignedOffset != mStreamOffset && Diag::Enabled()) Diag::RecordStrideRealign();
            mStreamOffset = alignedOffset;
        }
    }
    if (mOpenglVbo != 0 && mStreamCapacity >= needed && mStreamOffset + needed <= mStreamCapacity) return;

    // Try to wrap inside the same buffer. Only the first draw of a Run may
    // wrap: writes already issued in this Run have no fence yet, and all older
    // fences must be resolved before the head can be reused. Mid-Run wraps
    // retire the buffer instead of risking an in-flight overwrite.
    if (mOpenglVbo != 0 && mStreamCapacity >= needed && mStreamOffset + needed > mStreamCapacity) {
        bool canWrap = !mRunWroteStream && !mStreamFenceUnknown;
        if (canWrap) {
            PruneStreamFenceMarks();
            canWrap = mStreamFenceMarks.empty();
        }
        if (canWrap) {
            // Fence anything not covered yet before rewinding. The mark's
            // endOffset blocks unsynchronized maps of the reused head.
            FenceStreamWrites();
            canWrap = !mStreamFenceUnknown;
        }
        if (canWrap) {
            mStreamOffset = 0;
            mFencedOffset = 0;
            if (Diag::Enabled()) Diag::RecordStreamWrap();
            return;
        }
        if (Diag::Enabled()) Diag::RecordWrapBlocked();
    }

    // Not enough safe space: grow and retire the old buffer. Capacity follows
    // the measured bytes-per-Run peak (2x, so one Run in flight plus headroom).
    size_t target = std::max(mDesiredCapacity, std::max(needed, mStreamCapacity));
    if (target < kBananaInitialStreamCapacity) target = kBananaInitialStreamCapacity;
    target = BananaAlignUp(target, stride);
    if (mOpenglVbo != 0) RetireStreamBuffer();

    GLuint buffer = 0;
    glGenBuffers(1, &buffer);
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    mBoundStreamBuffer = buffer;
    // A new VBO changes what the VAO's attribute pointers refer to. Refresh
    // them once here instead of adding glVertexAttribPointer to the draw path.
    if (mCurrentShaderProgram != nullptr) {
        VertexArraySetAttribs(mCurrentShaderProgram);
        if (Diag::Enabled()) Diag::RecordAttribRebind();
    }

    const bool persistent = mVboMode == VboStreamMode::Persistent && mSupportsBufferStorage &&
                            mBufferStorageExt != nullptr;
    bool immutableStorage = false;
    if (persistent) {
        const GLbitfield flags = kBananaMapWriteBitExt | kBananaMapPersistentBitExt |
                                 kBananaMapCoherentBitExt | kBananaDynamicStorageBitExt;
        mBufferStorageExt(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(target), nullptr, flags);
        immutableStorage = true;
        mPersistentData = glMapBufferRange(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(target),
                                           kBananaMapWriteBitExt | kBananaMapPersistentBitExt |
                                               kBananaMapCoherentBitExt);
        if (mPersistentData == nullptr && Diag::Enabled()) Diag::RecordStreamFallback();
    }
    if (mPersistentData == nullptr) {
        if (immutableStorage) {
            // Immutable storage cannot be resized with glBufferData; recreate
            // the buffer as ordinary stream storage before falling back.
            glDeleteBuffers(1, &buffer);
            glGenBuffers(1, &buffer);
            glBindBuffer(GL_ARRAY_BUFFER, buffer);
            mBoundStreamBuffer = buffer;
            if (mCurrentShaderProgram != nullptr) {
                VertexArraySetAttribs(mCurrentShaderProgram);
                if (Diag::Enabled()) Diag::RecordAttribRebind();
            }
        }
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(target), nullptr, GL_STREAM_DRAW);
    }
    mOpenglVbo = buffer;
    mStreamCapacity = target;
    mStreamOffset = 0;
    mFencedOffset = 0;
    mStreamFenceUnknown = false;
}
#endif

void GfxRenderingAPIOGL::DrawTriangles(float buf_vbo[], size_t buf_vbo_len, size_t buf_vbo_num_tris) {
    const bool diag = Diag::Enabled();
    // Cheap integer counters run on every draw; clock reads/fingerprints run 1/N.
    const bool sampled = diag && ((++mDiagDrawCounter % Diag::PhaseSampleEvery()) == 0);
    using Clock = Diag::Clock;
    using Milli = Diag::Milli;
    const auto stamp = [](bool take) { return take ? Clock::now() : Clock::time_point{}; };

    const auto t0 = stamp(sampled);
    if (mCurrentDepthTest != mLastDepthTest || mCurrentDepthMask != mLastDepthMask) {
        mLastDepthTest = mCurrentDepthTest;
        mLastDepthMask = mCurrentDepthMask;

        if (mCurrentDepthTest || mLastDepthMask) {
            glEnable(GL_DEPTH_TEST);
            glDepthMask(mLastDepthMask ? GL_TRUE : GL_FALSE);
            glDepthFunc(mCurrentDepthTest ? (mCurrentZmodeDecal ? GL_LEQUAL : GL_LESS) : GL_ALWAYS);
        } else {
            glDisable(GL_DEPTH_TEST);
        }
    }

    if (mCurrentZmodeDecal != mLastZmodeDecal) {
        mLastZmodeDecal = mCurrentZmodeDecal;
        if (mCurrentZmodeDecal) {
            // SSDB = SlopeScaledDepthBias 120 leads to -2 at 240p which is the same as N64 mode which has very little
            // fighting
            const int n64modeFactor = 120;
            const int noVanishFactor = 100;
            GLfloat SSDB = -2;
            switch (Ship::Context::GetRawInstance()->GetConsoleVariables()->GetInteger(CVAR_Z_FIGHTING_MODE, 0)) {
                // scaled z-fighting (N64 mode like)
                case 1:
                    if (mFrameBuffers.size() >
                        mCurrentFrameBuffer) { // safety check for vector size can probably be removed
                        SSDB = -1.0f * (GLfloat)mFrameBuffers[mCurrentFrameBuffer].height / n64modeFactor;
                    }
                    break;
                // no vanishing paths
                case 2:
                    if (mFrameBuffers.size() >
                        mCurrentFrameBuffer) { // safety check for vector size can probably be removed
                        SSDB = -1.0f * (GLfloat)mFrameBuffers[mCurrentFrameBuffer].height / noVanishFactor;
                    }
                    break;
                // disabled
                case 0:
                default:
                    SSDB = -2;
            }
            glPolygonOffset(SSDB, -2);
            glEnable(GL_POLYGON_OFFSET_FILL);
        } else {
            glPolygonOffset(0, 0);
            glDisable(GL_POLYGON_OFFSET_FILL);
        }
    }

    const auto t1 = stamp(sampled);
    SetPerDrawUniforms();
    const auto t2 = stamp(sampled);

    const size_t bytes = sizeof(float) * buf_vbo_len;
    bool uploaded = false;
    bool usedMap = false;
    unsigned bufferDataCalls = 0;
    unsigned reallocs = 0;
    double vertexPrepMs = 0.0;
    double uploadMs = 0.0;
    unsigned extraStamps = 0;
    GLint streamFirstVertex = 0;
#ifdef USE_OPENGLES
    if (mVboMode == VboStreamMode::Ring || mVboMode == VboStreamMode::RingUnsync ||
        mVboMode == VboStreamMode::Persistent) {
        const size_t stride = mCurrentShaderProgram != nullptr && mCurrentShaderProgram->numFloats > 0
                                  ? static_cast<size_t>(mCurrentShaderProgram->numFloats) * sizeof(float)
                                  : 4 * sizeof(float);
        PrepareStreamBuffer(bytes, stride);
        if (mBoundStreamBuffer != mOpenglVbo) {
            glBindBuffer(GL_ARRAY_BUFFER, mOpenglVbo);
            mBoundStreamBuffer = mOpenglVbo;
            // Attribute pointers captured the old VBO; refresh them once.
            if (mCurrentShaderProgram != nullptr) {
                VertexArraySetAttribs(mCurrentShaderProgram);
                if (Diag::Enabled()) Diag::RecordAttribRebind();
            }
        }
        const size_t region = BananaAlignUp(bytes, stride);
        const size_t streamOffset = mStreamOffset;
        streamFirstVertex = static_cast<GLint>(streamOffset / stride);
        bool streamMapped = false;

        if (mPersistentData != nullptr) {
            // Persistent path: copy into the still-mapped range, no map/unmap
            // in the draw path. No glFinish and no client-side fence wait.
            const auto copyStart = stamp(sampled);
            std::memcpy(static_cast<uint8_t*>(mPersistentData) + streamOffset, buf_vbo, bytes);
            if (sampled) {
                vertexPrepMs += Milli(Clock::now() - copyStart).count();
                ++extraStamps;
            }
            uploaded = true;
        } else {
            // Transient ring paths: map only this draw's range, copy, unmap
            // BEFORE glDrawArrays. GL_MAP_UNSYNCHRONIZED_BIT is used only when
            // no pending fence covers the region (ownership demonstrable).
            bool owned = !mStreamFenceUnknown;
            for (const StreamFenceMark& mark : mStreamFenceMarks) {
                // A mark covers every write up to endOffset in this buffer,
                // including a tail fence created by a wrap earlier in this Run.
                if (mark.endOffset > streamOffset) { owned = false; break; }
            }
            GLbitfield access = GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_RANGE_BIT;
            if (mVboMode == VboStreamMode::RingUnsync && owned) access |= GL_MAP_UNSYNCHRONIZED_BIT;
            const auto mapStart = stamp(sampled);
            void* destination = glMapBufferRange(GL_ARRAY_BUFFER, static_cast<GLintptr>(streamOffset),
                                                 static_cast<GLsizeiptr>(bytes), access);
            if (destination != nullptr) {
                std::memcpy(destination, buf_vbo, bytes);
                if (sampled) {
                    vertexPrepMs += Milli(Clock::now() - mapStart).count();
                    ++extraStamps;
                }
                const auto unmapStart = stamp(sampled);
                uploaded = glUnmapBuffer(GL_ARRAY_BUFFER) == GL_TRUE;
                if (sampled) {
                    uploadMs += Milli(Clock::now() - unmapStart).count();
                    ++extraStamps;
                }
                streamMapped = uploaded;
            }
            if (!uploaded) {
                // No store resize: subdata into the reserved region instead of
                // glBufferData, which would shrink/throw away the ring.
                const auto subStart = stamp(sampled);
                glBufferSubData(GL_ARRAY_BUFFER, static_cast<GLintptr>(streamOffset),
                                static_cast<GLsizeiptr>(bytes), buf_vbo);
                if (sampled) {
                    uploadMs += Milli(Clock::now() - subStart).count();
                    ++extraStamps;
                }
                uploaded = true;
                if (diag) {
                    Diag::RecordStreamSubData();
                    Diag::RecordStreamFallback();
                }
            }
        }
        if (uploaded) {
            mStreamOffset = streamOffset + region;
            mRunBytes += region;
            mRunWroteStream = true;
            if (diag) Diag::RecordStreamDraw(bytes, streamMapped);
        } else if (diag) {
            Diag::RecordStreamFallback();
        }
    } else
#endif
    if (mMapVertexBuffer) {
        if (bytes > mVertexBufferCapacity) {
            const auto orphanStart = stamp(sampled);
            glBufferData(GL_ARRAY_BUFFER, bytes, nullptr, GL_STREAM_DRAW);
            if (sampled) {
                uploadMs += Milli(Clock::now() - orphanStart).count();
                ++extraStamps;
            }
            mVertexBufferCapacity = bytes;
            ++reallocs;
            ++bufferDataCalls;
        }
        const auto mapStart = stamp(sampled);
        void* destination = glMapBufferRange(GL_ARRAY_BUFFER, 0, bytes, GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_BUFFER_BIT);
        if (destination != nullptr) {
            std::memcpy(destination, buf_vbo, bytes);
            if (sampled) {
                vertexPrepMs += Milli(Clock::now() - mapStart).count();
                ++extraStamps;
            }
            const auto unmapStart = stamp(sampled);
            uploaded = glUnmapBuffer(GL_ARRAY_BUFFER) == GL_TRUE;
            if (sampled) {
                uploadMs += Milli(Clock::now() - unmapStart).count();
                ++extraStamps;
            }
            usedMap = uploaded;
        } else {
            // Map failed: fall through to glBufferData below (upload accounting
            // stays correct even though a map was attempted).
            if (sampled) {
                vertexPrepMs += Milli(Clock::now() - mapStart).count();
                ++extraStamps;
            }
        }
        if (!uploaded) {
            mVertexBufferCapacity = bytes;
        }
    }
    if (!uploaded) {
        const auto uploadStart = stamp(sampled);
        glBufferData(GL_ARRAY_BUFFER, bytes, buf_vbo, GL_STREAM_DRAW);
        if (sampled) {
            uploadMs += Milli(Clock::now() - uploadStart).count();
            ++extraStamps;
        }
        ++bufferDataCalls;
    }

    // Async GPU timer: begin outside the drawArrays CPU stamp so the query
    // calls do not contaminate the reported drawArrays CPU time. No glFinish.
    GLuint gpuQuery = 0;
    bool gpuQueryActive = false;
#ifdef USE_OPENGLES
    if (diag && mGpuTimerAvailable && (++mGpuDrawCounter % Diag::GpuSampleEvery()) == 0) {
        for (int i = 0; i < 4; ++i) {
            const int slot = (mGpuTimerNext + i) % 4;
            if (!mGpuTimerPending[slot]) {
                gpuQuery = mGpuTimerQueries[slot];
                mGpuTimerPending[slot] = true;
                mGpuTimerNext = (slot + 1) % 4;
                gpuQueryActive = true;
                break;
            }
        }
        if (gpuQueryActive) glBeginQuery(kBananaTimeElapsedExt, gpuQuery);
    }
#endif

    const auto t3 = stamp(sampled);
    // Ring modes keep the shader's attribute layout/stride untouched; the
    // region base is expressed solely through glDrawArrays' `first` argument.
    glDrawArrays(GL_TRIANGLES, streamFirstVertex, 3 * buf_vbo_num_tris);
    const auto t4 = stamp(sampled);
#ifdef USE_OPENGLES
    if (gpuQueryActive) glEndQuery(kBananaTimeElapsedExt);
#else
    (void)gpuQuery;
#endif

    if (diag) {
        Diag::DrawPhases phases;
        phases.usedMap = usedMap;
        phases.bufferDataCalls = bufferDataCalls;
        phases.reallocs = reallocs;
        phases.bytes = static_cast<uint64_t>(bytes);
        phases.triangles = static_cast<uint64_t>(buf_vbo_num_tris);
        if (sampled) {
            phases.depthMs = Milli(t1 - t0).count();
            phases.uniformsMs = Milli(t2 - t1).count();
            phases.vertexPrepMs = vertexPrepMs;
            phases.uploadMs = uploadMs;
            phases.drawMs = Milli(t4 - t3).count();
            Diag::AddClockReads(extraStamps + 5);

            // Compact fingerprint over vertex bytes, textures, states and
            // shader; sampled 1/N so three subframes can be compared cheaply.
            uint64_t fp = Diag::kFnvBasis;
            fp = Diag::Mix(fp, static_cast<uint64_t>(buf_vbo_len));
            fp = Diag::Mix(fp, static_cast<uint64_t>(buf_vbo_num_tris));
            const uint32_t* words = reinterpret_cast<const uint32_t*>(buf_vbo);
            const size_t head = buf_vbo_len < 8 ? buf_vbo_len : 8;
            for (size_t i = 0; i < head; ++i) fp = Diag::Mix(fp, words[i]);
            if (buf_vbo_len > 8) {
                for (size_t i = buf_vbo_len - 8; i < buf_vbo_len; ++i) fp = Diag::Mix(fp, words[i]);
            }
            fp = Diag::Mix(fp, static_cast<uint64_t>(mCurrentTextureIds[0]));
            fp = Diag::Mix(fp, static_cast<uint64_t>(mCurrentTextureIds[1]));
            uint64_t stateBits = static_cast<uint64_t>(mCurrentDepthTest) |
                                 (static_cast<uint64_t>(mCurrentDepthMask) << 1) |
                                 (static_cast<uint64_t>(mCurrentZmodeDecal) << 2) |
                                 (static_cast<uint64_t>(mLastBlendEnabled) << 3) |
                                 (static_cast<uint64_t>(mLastScissorEnabled) << 4);
            fp = Diag::Mix(fp, stateBits);
            fp = Diag::Mix(fp, mCurrentShaderProgram != nullptr ? mCurrentShaderProgram->openglProgramId : 0);
            phases.fingerprint = fp;
        }
        Diag::RecordDraw(phases, sampled);
    }
}

void GfxRenderingAPIOGL::Init() {
#if !defined(__linux__) && !defined(__OpenBSD__)
    glewInit();
#endif

    glGenBuffers(1, &mOpenglVbo);
    glBindBuffer(GL_ARRAY_BUFFER, mOpenglVbo);
    mBoundStreamBuffer = mOpenglVbo;

#if defined(__APPLE__) || defined(USE_OPENGLES)
    glGenVertexArrays(1, &mOpenglVao);
    glBindVertexArray(mOpenglVao);
#endif

#ifndef USE_OPENGLES // not supported on gles
    glEnable(GL_DEPTH_CLAMP);
#endif
    glDepthFunc(GL_LEQUAL);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    mFrameBuffers.resize(1); // for the default screen buffer

    glGenRenderbuffers(1, &mPixelDepthRb);
    glBindRenderbuffer(GL_RENDERBUFFER, mPixelDepthRb);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, 1, 1);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);

    glGenFramebuffers(1, &mPixelDepthFb);
    glBindFramebuffer(GL_FRAMEBUFFER, mPixelDepthFb);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, mPixelDepthRb);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    mPixelDepthRbSize = 1;

    glGetIntegerv(GL_MAX_SAMPLES, &mMaxMsaaLevel);
#ifdef USE_OPENGLES
    mSupportsDepthReadback = SDL_GL_ExtensionSupported("GL_NV_read_depth_stencil") == SDL_TRUE;

    // SOH_BANANA_VBO_MODE wins over the legacy SOH_BANANA_STREAM_VBO=map
    // launcher flag. baseline is the untouched glBufferData-per-draw path.
    const char* mode = SDL_getenv("SOH_BANANA_VBO_MODE");
    const char* legacyStream = SDL_getenv("SOH_BANANA_STREAM_VBO");
    const bool legacyMap = legacyStream != nullptr && SDL_strcmp(legacyStream, "map") == 0;
    const char* effectiveMode = "baseline";
    if (mode == nullptr || SDL_strcmp(mode, "") == 0) {
        mVboMode = legacyMap ? VboStreamMode::Map : VboStreamMode::Baseline;
        effectiveMode = legacyMap ? "map (legacy SOH_BANANA_STREAM_VBO)" : "baseline";
    } else if (SDL_strcmp(mode, "baseline") == 0) {
        mVboMode = VboStreamMode::Baseline;
        effectiveMode = mode;
    } else if (SDL_strcmp(mode, "map") == 0) {
        mVboMode = VboStreamMode::Map;
        effectiveMode = mode;
    } else if (SDL_strcmp(mode, "ring") == 0) {
        mVboMode = VboStreamMode::Ring;
        effectiveMode = mode;
    } else if (SDL_strcmp(mode, "ring-unsync") == 0) {
        mVboMode = VboStreamMode::RingUnsync;
        effectiveMode = mode;
    } else if (SDL_strcmp(mode, "persistent") == 0) {
        mVboMode = VboStreamMode::Persistent;
        effectiveMode = mode;
    } else {
        mVboMode = legacyMap ? VboStreamMode::Map : VboStreamMode::Baseline;
        effectiveMode = legacyMap ? "map (legacy, unknown VBO_MODE)" : "baseline (unknown VBO_MODE)";
        SPDLOG_WARN("Banana VBO: unknown SOH_BANANA_VBO_MODE='{}'; using {}", mode, effectiveMode);
    }
    mMapVertexBuffer = mVboMode == VboStreamMode::Map;

    mSupportsBufferStorage = SDL_GL_ExtensionSupported("GL_EXT_buffer_storage") == SDL_TRUE;
    if (mSupportsBufferStorage) {
        mBufferStorageExt = reinterpret_cast<BufferStorageExtFn>(SDL_GL_GetProcAddress("glBufferStorageEXT"));
        if (mBufferStorageExt == nullptr) mSupportsBufferStorage = false;
    }
    if (mVboMode == VboStreamMode::Persistent && !mSupportsBufferStorage) {
        SPDLOG_WARN("Banana VBO: GL_EXT_buffer_storage/glBufferStorageEXT unavailable on this runtime; "
                    "persistent mode falls back to ring-unsync");
        mVboMode = VboStreamMode::RingUnsync;
        effectiveMode = "ring-unsync (persistent fallback)";
        if (Diag::Enabled()) Diag::RecordStreamFallback();
    }

    mGpuTimerAvailable = BananaFast3dDiag::Enabled() &&
                         SDL_GL_ExtensionSupported("GL_EXT_disjoint_timer_query") == SDL_TRUE;
    if (mGpuTimerAvailable) {
        glGenQueries(4, mGpuTimerQueries);
    } else if (BananaFast3dDiag::Enabled()) {
        BananaFast3dDiag::RecordGpuUnavailable();
    }

    if (mVboMode == VboStreamMode::Ring || mVboMode == VboStreamMode::RingUnsync ||
        mVboMode == VboStreamMode::Persistent) {
        // Replace the empty placeholder VBO with the aligned streaming arena.
        glDeleteBuffers(1, &mOpenglVbo);
        mOpenglVbo = 0;
        mBoundStreamBuffer = 0;
        mDesiredCapacity = kBananaInitialStreamCapacity;
        PrepareStreamBuffer(0, 16);
    }
    SPDLOG_INFO("Banana VBO: mode={}, GL_EXT_buffer_storage={}, initial stream capacity={} KiB "
                "(sized from measured bytes/run)", effectiveMode, mSupportsBufferStorage ? 1 : 0,
                mStreamCapacity / 1024);
    if (SDL_getenv("SOH_BANANA_PROFILE") != nullptr) {
        SPDLOG_INFO("Banana GLES renderer: {}, native depth readback: {}, vertex uploads: {}",
                    reinterpret_cast<const char*>(glGetString(GL_RENDERER)), mSupportsDepthReadback,
                    mMapVertexBuffer ? "mapped" : "buffer data");
    }
#endif
    const char* skipUniforms = SDL_getenv("SOH_BANANA_SKIP_REDUNDANT_UNIFORMS");
    mSkipRedundantUniforms = skipUniforms != nullptr && SDL_strcmp(skipUniforms, "1") == 0;
}

void GfxRenderingAPIOGL::OnResize() {
}

void GfxRenderingAPIOGL::StartFrame() {
    mFrameCount++;
#ifdef USE_OPENGLES
    if (mVboMode == VboStreamMode::Ring || mVboMode == VboStreamMode::RingUnsync ||
        mVboMode == VboStreamMode::Persistent) {
        // One Run = one StartFrame call. Size the arena from the real bytes
        // observed per Run (2x: one Run in flight + headroom).
        mLastRunBytes = mRunBytes;
        if (mRunBytes > mPeakRunBytes) {
            mPeakRunBytes = mRunBytes;
            if (BananaFast3dDiag::Enabled()) BananaFast3dDiag::RecordPeakRunBytes(mPeakRunBytes);
        }
        mRunBytes = 0;
        mRunWroteStream = false;
        mDesiredCapacity = BananaAlignUp(std::max(kBananaInitialStreamCapacity, mPeakRunBytes * 2), 16);

        PollStreamFences();
        // Mandatory Run-boundary fence: it covers every write made by the Run
        // that just finished and is the only proof a later wrap can rely on.
        FenceStreamWrites();
    }
#endif
    if (BananaFast3dDiag::Enabled()) {
#ifdef USE_OPENGLES
        PollGpuTimers();
#endif
        BananaFast3dDiag::ReportIfDue();
    }
}

#ifdef USE_OPENGLES
void GfxRenderingAPIOGL::PollGpuTimers() {
    if (!mGpuTimerAvailable) return;
    for (int i = 0; i < 4; ++i) {
        if (!mGpuTimerPending[i]) continue;
        GLuint available = 0;
        glGetQueryObjectuiv(mGpuTimerQueries[i], GL_QUERY_RESULT_AVAILABLE, &available);
        if (!available) continue;
        GLint disjoint = 0;
        glGetIntegerv(kBananaGpuDisjointExt, &disjoint);
        GLuint nanoseconds = 0;
        if (!disjoint) {
            glGetQueryObjectuiv(mGpuTimerQueries[i], GL_QUERY_RESULT, &nanoseconds);
        }
        BananaFast3dDiag::RecordGpu(nanoseconds, disjoint != 0);
        mGpuTimerPending[i] = false;
    }
}
#endif

void GfxRenderingAPIOGL::EndFrame() {
    glFlush();
}

void GfxRenderingAPIOGL::FinishRender() {
}

int GfxRenderingAPIOGL::CreateFramebuffer() {
    GLuint clrbuf;
    glGenTextures(1, &clrbuf);
    glBindTexture(GL_TEXTURE_2D, clrbuf);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, 1, 1, 0, GL_RGB, GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glBindTexture(GL_TEXTURE_2D, 0);

    GLuint clrbufMsaa;
    glGenRenderbuffers(1, &clrbufMsaa);

    GLuint rbo;
    glGenRenderbuffers(1, &rbo);
    glBindRenderbuffer(GL_RENDERBUFFER, rbo);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, 1, 1);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);

    GLuint fbo;
    glGenFramebuffers(1, &fbo);

    size_t i = mFrameBuffers.size();
    mFrameBuffers.resize(i + 1);

    mFrameBuffers[i].fbo = fbo;
    mFrameBuffers[i].clrbuf = clrbuf;
    mFrameBuffers[i].clrbufMsaa = clrbufMsaa;
    mFrameBuffers[i].rbo = rbo;

    return i;
}

void GfxRenderingAPIOGL::UpdateFramebufferParameters(int fb_id, uint32_t width, uint32_t height, uint32_t msaa_level,
                                                     bool opengl_invertY, bool render_target, bool has_depth_buffer,
                                                     bool can_extract_depth) {
    FramebufferOGL& fb = mFrameBuffers[fb_id];

    width = std::max(width, 1U);
    height = std::max(height, 1U);
    msaa_level = std::min(msaa_level, (uint32_t)mMaxMsaaLevel);

    glBindFramebuffer(GL_FRAMEBUFFER, fb.fbo);

    if (fb_id != 0) {
        if (fb.width != width || fb.height != height || fb.msaa_level != msaa_level) {
            if (msaa_level <= 1) {
                glBindTexture(GL_TEXTURE_2D, fb.clrbuf);
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, width, height, 0, GL_RGB, GL_UNSIGNED_BYTE, NULL);
                glBindTexture(GL_TEXTURE_2D, 0);
                glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fb.clrbuf, 0);
            } else {
                glBindRenderbuffer(GL_RENDERBUFFER, fb.clrbufMsaa);
                glRenderbufferStorageMultisample(GL_RENDERBUFFER, msaa_level, GL_RGB8, width, height);
                glBindRenderbuffer(GL_RENDERBUFFER, 0);
                glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, fb.clrbufMsaa);
            }
        }

        if (has_depth_buffer &&
            (fb.width != width || fb.height != height || fb.msaa_level != msaa_level || !fb.has_depth_buffer)) {
            glBindRenderbuffer(GL_RENDERBUFFER, fb.rbo);
            if (msaa_level <= 1) {
                glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, width, height);
            } else {
                glRenderbufferStorageMultisample(GL_RENDERBUFFER, msaa_level, GL_DEPTH24_STENCIL8, width, height);
            }
            glBindRenderbuffer(GL_RENDERBUFFER, 0);
        }

        if (!fb.has_depth_buffer && has_depth_buffer) {
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, fb.rbo);
        } else if (fb.has_depth_buffer && !has_depth_buffer) {
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, 0);
        }
    }

    fb.width = width;
    fb.height = height;
    fb.has_depth_buffer = has_depth_buffer;
    fb.msaa_level = msaa_level;
    fb.invertY = opengl_invertY;
}

void GfxRenderingAPIOGL::StartDrawToFramebuffer(int fb_id, float noise_scale) {
    FramebufferOGL& fb = mFrameBuffers[fb_id];

    if (noise_scale != 0.0f) {
        mCurrentNoiseScale = 1.0f / noise_scale;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, fb.fbo);
    mCurrentFrameBuffer = fb_id;
}

void GfxRenderingAPIOGL::ClearFramebuffer(bool color, bool depth) {
    if (mLastScissorEnabled != 0) {
        mLastScissorEnabled = 0;
        glDisable(GL_SCISSOR_TEST);
    }
    glDepthMask(GL_TRUE);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear((color ? GL_COLOR_BUFFER_BIT : 0) | (depth ? GL_DEPTH_BUFFER_BIT : 0));
    glDepthMask(mCurrentDepthMask ? GL_TRUE : GL_FALSE);
    if (mLastScissorEnabled != 1) {
        mLastScissorEnabled = 1;
        glEnable(GL_SCISSOR_TEST);
    }
}

void GfxRenderingAPIOGL::ClearDepthRegion(int x, int y, int w, int h) {
    // Save current scissor state so callers don't need to manually invalidate.
    GLint prevScissor[4];
    GLboolean scissorWasEnabled = glIsEnabled(GL_SCISSOR_TEST);
    glGetIntegerv(GL_SCISSOR_BOX, prevScissor);

    glEnable(GL_SCISSOR_TEST);
    glScissor(x, y, w, h);
    glDepthMask(GL_TRUE);
    glClear(GL_DEPTH_BUFFER_BIT);
    glDepthMask(mCurrentDepthMask ? GL_TRUE : GL_FALSE);

    // Restore previous scissor state.
    glScissor(prevScissor[0], prevScissor[1], prevScissor[2], prevScissor[3]);
    if (!scissorWasEnabled) {
        glDisable(GL_SCISSOR_TEST);
    }
}

void GfxRenderingAPIOGL::ResolveMSAAColorBuffer(int fb_id_target, int fb_id_source) {
    FramebufferOGL& fb_dst = mFrameBuffers[fb_id_target];
    FramebufferOGL& fb_src = mFrameBuffers[fb_id_source];
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fb_dst.fbo);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fb_src.fbo);

    // Disabled for blit
    if (mLastScissorEnabled != 0) {
        mLastScissorEnabled = 0;
        glDisable(GL_SCISSOR_TEST);
    }

    glBlitFramebuffer(0, 0, fb_src.width, fb_src.height, 0, 0, fb_dst.width, fb_dst.height, GL_COLOR_BUFFER_BIT,
                      GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, mFrameBuffers[mCurrentFrameBuffer].fbo);

    if (mLastScissorEnabled != 1) {
        mLastScissorEnabled = 1;
        glEnable(GL_SCISSOR_TEST);
    }
}

void* GfxRenderingAPIOGL::GetFramebufferTextureId(int fb_id) {
    return (void*)(uintptr_t)mFrameBuffers[fb_id].clrbuf;
}

void GfxRenderingAPIOGL::SelectTextureFb(int fb_id) {
    // glDisable(GL_DEPTH_TEST);
    int tile = 0;
    GLuint texId = mFrameBuffers[fb_id].clrbuf;
    // Ensure the textures metadata vector can hold this FB texture handle.
    // FB color buffers are created outside NewTexture(), so the vector may
    // not have been resized for them yet.
    if (texId >= textures.size()) {
        textures.resize((size_t)texId + 1);
    }
    SelectTexture(tile, texId);
}

void GfxRenderingAPIOGL::CopyFramebuffer(int fb_dst_id, int fb_src_id, int srcX0, int srcY0, int srcX1, int srcY1,
                                         int dstX0, int dstY0, int dstX1, int dstY1) {
    if (fb_dst_id >= (int)mFrameBuffers.size() || fb_src_id >= (int)mFrameBuffers.size()) {
        return;
    }

    FramebufferOGL src = mFrameBuffers[fb_src_id];
    const FramebufferOGL& dst = mFrameBuffers[fb_dst_id];
    GLint previousReadFramebuffer = 0;
    GLint previousDrawFramebuffer = 0;
    GLint previousReadBuffer = GL_BACK;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &previousReadFramebuffer);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &previousDrawFramebuffer);
    glGetIntegerv(GL_READ_BUFFER, &previousReadBuffer);

    // Adjust y values for non-inverted source frame buffers because opengl uses bottom left for origin
    if (!src.invertY) {
        int temp = srcY1 - srcY0;
        srcY1 = src.height - srcY0;
        srcY0 = srcY1 - temp;
    }

    // Flip the y values
    if (src.invertY != dst.invertY) {
        std::swap(srcY0, srcY1);
    }

    // Disabled for blit
    if (mLastScissorEnabled != 0) {
        mLastScissorEnabled = 0;
        glDisable(GL_SCISSOR_TEST);
    }

    // For msaa enabled buffers we can't perform a scaled blit to a simple sample buffer
    // First do an unscaled blit to a msaa resolved buffer
    if (src.height != dst.height && src.width != dst.width && src.msaa_level > 1) {
        // Start with the main buffer (0) as the msaa resolved buffer
        int fb_resolve_id = 0;
        FramebufferOGL fb_resolve = mFrameBuffers[fb_resolve_id];

        // If the size doesn't match our source, then we need to use our separate color msaa resolved buffer (2)
        if (fb_resolve.height != src.height || fb_resolve.width != src.width) {
            fb_resolve_id = 2;
            fb_resolve = mFrameBuffers[fb_resolve_id];
        }

        glBindFramebuffer(GL_READ_FRAMEBUFFER, src.fbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fb_resolve.fbo);

        glBlitFramebuffer(0, 0, src.width, src.height, 0, 0, src.width, src.height, GL_COLOR_BUFFER_BIT, GL_NEAREST);

        // Switch source buffer to the resolved sample
        fb_src_id = fb_resolve_id;
        src = fb_resolve;
    }

    glBindFramebuffer(GL_READ_FRAMEBUFFER, src.fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, dst.fbo);

    // The 0 buffer is a double buffer so we need to choose the back to avoid imgui elements
    if (fb_src_id == 0) {
        glReadBuffer(GL_BACK);
    } else {
        glReadBuffer(GL_COLOR_ATTACHMENT0);
    }

    glBlitFramebuffer(srcX0, srcY0, srcX1, srcY1, dstX0, dstY0, dstX1, dstY1, GL_COLOR_BUFFER_BIT, GL_NEAREST);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, previousReadFramebuffer);
    glReadBuffer(previousReadBuffer);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, previousDrawFramebuffer);

    if (mLastScissorEnabled != 1) {
        mLastScissorEnabled = 1;
        glEnable(GL_SCISSOR_TEST);
    }
}

void GfxRenderingAPIOGL::ReadFramebufferToCPU(int fb_id, uint32_t width, uint32_t height, uint16_t* rgba16_buf) {
    if (fb_id >= (int)mFrameBuffers.size()) {
        return;
    }

    // Read as RGBA8 (GL_UNSIGNED_BYTE) then convert to RGBA16 (5551).
    // GL_RGBA + GL_UNSIGNED_SHORT_5_5_5_1 writes 4 separate u16 components per pixel
    // (8 bytes) on some drivers (NVIDIA), not the packed 2 bytes the spec implies.
    // Reading as RGBA8 and converting matches the DX11 path's approach.
    glBindFramebuffer(GL_FRAMEBUFFER, mFrameBuffers[fb_id].fbo);

    std::vector<uint8_t> rgba8(width * height * 4);
    glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, rgba8.data());

    for (uint32_t i = 0; i < width * height; i++) {
        uint8_t r = (rgba8[i * 4 + 0] >> 3) & 0x1F;
        uint8_t g = (rgba8[i * 4 + 1] >> 3) & 0x1F;
        uint8_t b = (rgba8[i * 4 + 2] >> 3) & 0x1F;
        uint8_t a = rgba8[i * 4 + 3] ? 1 : 0;
        rgba16_buf[i] = (r << 11) | (g << 6) | (b << 1) | a;
    }

    glBindFramebuffer(GL_FRAMEBUFFER, mFrameBuffers[mCurrentFrameBuffer].fbo);
}

std::unordered_map<std::pair<float, float>, uint16_t, hash_pair_ff>
GfxRenderingAPIOGL::GetPixelDepth(int fb_id, const std::set<std::pair<float, float>>& coordinates) {
    std::unordered_map<std::pair<float, float>, uint16_t, hash_pair_ff> res;

#ifdef USE_OPENGLES
    if (!mSupportsDepthReadback) {
        // GLES cannot read this format without the extension. Skip the useless blits.
        for (const auto& coordinate : coordinates) {
            res.emplace(coordinate, 0);
        }
        return res;
    }
#endif
    FramebufferOGL& fb = mFrameBuffers[fb_id];

    // When looking up one value and the framebuffer is single-sampled, we can read pixels directly
    // Otherwise we need to blit first to a new buffer then read it
    if (coordinates.size() == 1 && fb.msaa_level <= 1) {
        uint32_t depth_stencil_value = 0;
        glBindFramebuffer(GL_FRAMEBUFFER, fb.fbo);
        int x = coordinates.begin()->first;
        int y = coordinates.begin()->second;
        glReadPixels(x, fb.invertY ? fb.height - y : y, 1, 1, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8,
                     &depth_stencil_value);
        res.emplace(*coordinates.begin(), (depth_stencil_value >> 18) << 2);
    } else {
        if (mPixelDepthRbSize < coordinates.size()) {
            // Resizing a renderbuffer seems broken with Intel's driver, so recreate one instead.
            glBindFramebuffer(GL_FRAMEBUFFER, mPixelDepthFb);
            glDeleteRenderbuffers(1, &mPixelDepthRb);
            glGenRenderbuffers(1, &mPixelDepthRb);
            glBindRenderbuffer(GL_RENDERBUFFER, mPixelDepthRb);
            glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, coordinates.size(), 1);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, mPixelDepthRb);
            glBindRenderbuffer(GL_RENDERBUFFER, 0);

            mPixelDepthRbSize = coordinates.size();
        }

        glBindFramebuffer(GL_READ_FRAMEBUFFER, fb.fbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, mPixelDepthFb);

        const GLboolean scissorEnabled = glIsEnabled(GL_SCISSOR_TEST);
        glDisable(GL_SCISSOR_TEST); // needed for the blit operation

        {
            size_t i = 0;
            for (const auto& coord : coordinates) {
                int x = coord.first;
                int y = coord.second;
                if (fb.invertY) {
                    y = fb.height - y;
                }
                glBlitFramebuffer(x, y, x + 1, y + 1, i, 0, i + 1, 1, GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT,
                                  GL_NEAREST);
                ++i;
            }
        }

        if (scissorEnabled) {
            glEnable(GL_SCISSOR_TEST);
        }
        glBindFramebuffer(GL_READ_FRAMEBUFFER, mPixelDepthFb);
        std::vector<uint32_t> depth_stencil_values(coordinates.size());
        glReadPixels(0, 0, coordinates.size(), 1, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, depth_stencil_values.data());
        {
            size_t i = 0;
            for (const auto& coord : coordinates) {
                res.emplace(coord, (depth_stencil_values[i++] >> 18) << 2);
            }
        }
    }

    glBindFramebuffer(GL_FRAMEBUFFER, mFrameBuffers[mCurrentFrameBuffer].fbo);

    return res;
}

void GfxRenderingAPIOGL::SetTextureFilter(FilteringMode mode) {
    gfx_texture_cache_clear();
    mCurrentFilterMode = mode;
}

FilteringMode GfxRenderingAPIOGL::GetTextureFilter() {
    return mCurrentFilterMode;
}

void GfxRenderingAPIOGL::SetSrgbMode() {
    mSrgbMode = true;
}

ImTextureID GfxRenderingAPIOGL::GetTextureById(int id) {
    return reinterpret_cast<ImTextureID>(id);
}

void GfxRenderingAPIOGL::CompositeFramebufferToBottomHalf(int fbId, int winW, int winH) {
    if (winW <= 0 || winH <= 1) {
        return;
    }

    GLint prevFbo = 0;
    GLint prevViewport[4] = { 0, 0, 0, 0 };
    GLint prevScissor[4] = { 0, 0, 0, 0 };
    GLboolean prevScissorTest = glIsEnabled(GL_SCISSOR_TEST);
    GLboolean prevBlend = glIsEnabled(GL_BLEND);
    GLboolean prevDepth = glIsEnabled(GL_DEPTH_TEST);
    GLboolean prevCull = glIsEnabled(GL_CULL_FACE);
    GLint prevProgram = 0;
    GLint prevActiveTex = GL_TEXTURE0;
    GLint prevTex2D = 0;
    GLint prevArrayBuf = 0;
#if defined(__APPLE__) || defined(USE_OPENGLES)
    GLint prevVao = 0;
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &prevVao);
#endif

    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFbo);
    glGetIntegerv(GL_VIEWPORT, prevViewport);
    glGetIntegerv(GL_SCISSOR_BOX, prevScissor);
    glGetIntegerv(GL_CURRENT_PROGRAM, &prevProgram);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &prevActiveTex);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &prevTex2D);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &prevArrayBuf);

    const int botH = winH / 2;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, winW, botH);
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, 0, winW, botH);
    // An active HUD draws an opaque quad over the whole panel.
    if (fbId >= 0 && static_cast<size_t>(fbId) < mFrameBuffers.size() && mFrameBuffers[fbId].clrbuf != 0) {
        static GLuint sBlitProg = 0;
        static GLuint sBlitVbo = 0;
        static GLuint sBlitVao = 0;
        static GLint sTexLoc = -1;

        if (sBlitProg == 0) {
#if defined(USE_OPENGLES)
            const char* vsSrc =
                "#version 300 es\n"
                "layout(location = 0) in vec2 aPos;\n"
                "layout(location = 1) in vec2 aUv;\n"
                "out vec2 vUv;\n"
                "void main() {\n"
                "    vUv = aUv;\n"
                "    gl_Position = vec4(aPos, 0.0, 1.0);\n"
                "}\n";
            const char* fsSrc =
                "#version 300 es\n"
                "precision mediump float;\n"
                "in vec2 vUv;\n"
                "uniform sampler2D uTex;\n"
                "out vec4 fragColor;\n"
                "void main() {\n"
                "    fragColor = vec4(texture(uTex, vUv).rgb, 1.0);\n"
                "}\n";
#else
            const char* vsSrc =
                "#version 120\n"
                "attribute vec2 aPos;\n"
                "attribute vec2 aUv;\n"
                "varying vec2 vUv;\n"
                "void main() {\n"
                "    vUv = aUv;\n"
                "    gl_Position = vec4(aPos, 0.0, 1.0);\n"
                "}\n";
            const char* fsSrc =
                "#version 120\n"
                "varying vec2 vUv;\n"
                "uniform sampler2D uTex;\n"
                "void main() {\n"
                "    gl_FragColor = vec4(texture2D(uTex, vUv).rgb, 1.0);\n"
                "}\n";
#endif
            auto compile = [](GLenum type, const char* src) -> GLuint {
                GLuint sh = glCreateShader(type);
                glShaderSource(sh, 1, &src, nullptr);
                glCompileShader(sh);
                return sh;
            };
            GLuint vs = compile(GL_VERTEX_SHADER, vsSrc);
            GLuint fs = compile(GL_FRAGMENT_SHADER, fsSrc);
            sBlitProg = glCreateProgram();
            glAttachShader(sBlitProg, vs);
            glAttachShader(sBlitProg, fs);
#if !defined(USE_OPENGLES)
            glBindAttribLocation(sBlitProg, 0, "aPos");
            glBindAttribLocation(sBlitProg, 1, "aUv");
#endif
            glLinkProgram(sBlitProg);
            glDeleteShader(vs);
            glDeleteShader(fs);
            sTexLoc = glGetUniformLocation(sBlitProg, "uTex");

            static const GLfloat kQuad[] = {
                -1.0f, -1.0f, 0.0f, 1.0f,
                 1.0f, -1.0f, 1.0f, 1.0f,
                -1.0f,  1.0f, 0.0f, 0.0f,
                 1.0f,  1.0f, 1.0f, 0.0f,
            };
#if defined(__APPLE__) || defined(USE_OPENGLES)
            glGenVertexArrays(1, &sBlitVao);
            glBindVertexArray(sBlitVao);
#endif
            glGenBuffers(1, &sBlitVbo);
            glBindBuffer(GL_ARRAY_BUFFER, sBlitVbo);
            glBufferData(GL_ARRAY_BUFFER, sizeof(kQuad), kQuad, GL_STATIC_DRAW);
            glEnableVertexAttribArray(0);
            glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(GLfloat), reinterpret_cast<void*>(0));
            glEnableVertexAttribArray(1);
            glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(GLfloat),
                                  reinterpret_cast<void*>(2 * sizeof(GLfloat)));
        }

        glDisable(GL_BLEND);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);

        glUseProgram(sBlitProg);
#if defined(__APPLE__) || defined(USE_OPENGLES)
        glBindVertexArray(sBlitVao);
#else
        glBindBuffer(GL_ARRAY_BUFFER, sBlitVbo);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(GLfloat), reinterpret_cast<void*>(0));
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(GLfloat),
                              reinterpret_cast<void*>(2 * sizeof(GLfloat)));
#endif
        glBindTexture(GL_TEXTURE_2D, mFrameBuffers[fbId].clrbuf);
        if (sTexLoc >= 0) {
            glUniform1i(sTexLoc, 0);
        }
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    } else {
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
    }

#if defined(__APPLE__) || defined(USE_OPENGLES)
    glBindVertexArray(prevVao);
#endif
    glBindBuffer(GL_ARRAY_BUFFER, prevArrayBuf);
    glBindTexture(GL_TEXTURE_2D, prevTex2D);
    glActiveTexture(prevActiveTex);
    glUseProgram(prevProgram);
    glViewport(prevViewport[0], prevViewport[1], prevViewport[2], prevViewport[3]);
    glScissor(prevScissor[0], prevScissor[1], prevScissor[2], prevScissor[3]);
    if (!prevScissorTest) {
        glDisable(GL_SCISSOR_TEST);
    }
    if (prevBlend) {
        glEnable(GL_BLEND);
    }
    if (prevDepth) {
        glEnable(GL_DEPTH_TEST);
    }
    if (prevCull) {
        glEnable(GL_CULL_FACE);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, prevFbo);
}
} // namespace Fast
#endif

#pragma clang diagnostic pop
