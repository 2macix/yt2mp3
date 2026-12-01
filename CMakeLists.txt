cmake_minimum_required(VERSION 3.22)

project(YouTubeZapierdalacz VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)

set(GH_HOST "github.com")
set(JUCE_REPO "juce-framework/JUCE.git")
set(KF_REPO "mixxxdj/libkeyfinder.git")

FetchContent_Declare(
    juce
    GIT_REPOSITORY "https://${GH_HOST}/${JUCE_REPO}"
    GIT_TAG 8.0.4
    GIT_SHALLOW TRUE
)

FetchContent_Declare(
    libkeyfinder
    GIT_REPOSITORY "https://${GH_HOST}/${KF_REPO}"
    GIT_TAG 2.2.8
    GIT_SHALLOW TRUE
)

FetchContent_MakeAvailable(juce)

set(FFTW_SHIM_DIR "${CMAKE_CURRENT_BINARY_DIR}/fftw_shim")
file(MAKE_DIRECTORY "${FFTW_SHIM_DIR}")

file(WRITE "${FFTW_SHIM_DIR}/fftw3.h" "
#pragma once
#include <stddef.h>

#ifdef __cplusplus
extern \"C\" {
#endif

typedef double fftw_complex;
typedef struct fftw_plan_s* fftw_plan;

#define FFTW_FORWARD (-1)
#define FFTW_BACKWARD (+1)
#define FFTW_MEASURE (0U)
#define FFTW_ESTIMATE (1U << 6)

fftw_plan fftw_plan_dft_1d(int n, fftw_complex* in, fftw_complex* out, int sign, unsigned flags);
void fftw_execute(const fftw_plan p);
void fftw_destroy_plan(fftw_plan p);
void* fftw_malloc(size_t n);
fftw_complex* fftw_alloc_complex(size_t n);
void fftw_free(void* p);
void fftw_cleanup(void);

#ifdef __cplusplus
}
#endif
")

file(WRITE "${FFTW_SHIM_DIR}/fftw_shim.cpp" "
#include \"fftw3.h\"
#include <cmath>
#include <cstdlib>
#include <vector>
#include <complex>

struct fftw_plan_s
{
    int n;
    fftw_complex* in;
    fftw_complex* out;
    int sign;
};

extern \"C\" {

fftw_plan fftw_plan_dft_1d(int n, fftw_complex* in, fftw_complex* out, int sign, unsigned)
{
    auto* p = new fftw_plan_s();
    p->n = n;
    p->in = in;
    p->out = out;
    p->sign = sign;
    return p;
}

void fftw_execute(const fftw_plan p)
{
    if (!p || p->n <= 0 || !p->in || !p->out)
        return;

    const int N = p->n;
    const double twoPi = 6.283185307179586476925286766559;

    if ((N & (N - 1)) == 0)
    {
        std::vector<std::complex<double>> a(static_cast<size_t>(N));
        for (int i = 0; i < N; ++i)
            a.at(static_cast<size_t>(i)) = std::complex<double>(*(p->in + 2 * i), *(p->in + 2 * i + 1));

        int j = 0;
        for (int i = 1; i < N; ++i)
        {
            int bit = N >> 1;
            for (; j & bit; bit >>= 1)
                j ^= bit;
            j ^= bit;
            if (i < j)
                std::swap(a.at(static_cast<size_t>(i)), a.at(static_cast<size_t>(j)));
        }

        for (int len = 2; len <= N; len <<= 1)
        {
            double ang = (p->sign < 0 ? -twoPi : twoPi) / static_cast<double>(len);
            std::complex<double> wlen(std::cos(ang), std::sin(ang));
            for (int i = 0; i < N; i += len)
            {
                std::complex<double> w(1.0, 0.0);
                for (int k = 0; k < len / 2; ++k)
                {
                    auto u = a.at(static_cast<size_t>(i + k));
                    auto v = a.at(static_cast<size_t>(i + k + len / 2)) * w;
                    a.at(static_cast<size_t>(i + k)) = u + v;
                    a.at(static_cast<size_t>(i + k + len / 2)) = u - v;
                    w *= wlen;
                }
            }
        }

        for (int i = 0; i < N; ++i)
        {
            *(p->out + 2 * i) = a.at(static_cast<size_t>(i)).real();
            *(p->out + 2 * i + 1) = a.at(static_cast<size_t>(i)).imag();
        }
    }
    else
    {
        std::vector<std::complex<double>> res(static_cast<size_t>(N), { 0.0, 0.0 });
        for (int k = 0; k < N; ++k)
        {
            for (int n = 0; n < N; ++n)
            {
                double ang = (p->sign < 0 ? -twoPi : twoPi) * static_cast<double>(k) * static_cast<double>(n) / static_cast<double>(N);
                std::complex<double> w(std::cos(ang), std::sin(ang));
                res.at(static_cast<size_t>(k)) += std::complex<double>(*(p->in + 2 * n), *(p->in + 2 * n + 1)) * w;
            }
        }
        for (int k = 0; k < N; ++k)
        {
            *(p->out + 2 * k) = res.at(static_cast<size_t>(k)).real();
            *(p->out + 2 * k + 1) = res.at(static_cast<size_t>(k)).imag();
        }
    }
}

void fftw_destroy_plan(fftw_plan p)
{
    delete p;
}

void* fftw_malloc(size_t n)
{
    return std::malloc(n);
}

fftw_complex* fftw_alloc_complex(size_t n)
{
    return static_cast<fftw_complex*>(std::malloc(sizeof(double) * 2 * n));
}

void fftw_free(void* p)
{
    std::free(p);
}

void fftw_cleanup(void)
{
}

}
")

add_library(fftw3 STATIC "${FFTW_SHIM_DIR}/fftw_shim.cpp")
target_include_directories(fftw3 PUBLIC "${FFTW_SHIM_DIR}")

set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(FFTW3_LIBRARY fftw3 CACHE STRING "" FORCE)
set(FFTW3_INCLUDE_DIR "${FFTW_SHIM_DIR}" CACHE PATH "" FORCE)
set(FFTW3_LIBRARIES fftw3 CACHE STRING "" FORCE)
set(FFTW3_INCLUDE_DIRS "${FFTW_SHIM_DIR}" CACHE PATH "" FORCE)

FetchContent_MakeAvailable(libkeyfinder)

juce_add_plugin(YouTubeZapierdalacz
    COMPANY_NAME "FFsociety"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    PLUGIN_MANUFACTURER_CODE FFsc
    PLUGIN_CODE Ytzp
    FORMATS VST3
    PRODUCT_NAME "YouTube Zapierdalacz"
)

target_sources(YouTubeZapierdalacz
    PRIVATE
        PluginProcessor.cpp
        PluginProcessor.h
        PluginEditor.cpp
        PluginEditor.h
)

target_include_directories(YouTubeZapierdalacz
    PRIVATE
        "${libkeyfinder_SOURCE_DIR}/src"
        "${FFTW_SHIM_DIR}"
)

target_compile_definitions(YouTubeZapierdalacz
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(YouTubeZapierdalacz
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
        keyfinder
        fftw3
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)
