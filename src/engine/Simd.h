#pragma once

// The x86 SSE / AVX2 / FMA intrinsics (_mm256_fmadd_ps, ...) on every CPU:
// the real ones on x86, SIMDe's translation to the target's SIMD (NEON on
// ARM) elsewhere (cmake/Simde.cmake).
#if (defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)) && \
    !defined(PHOTON_USE_SIMDE)
#include <immintrin.h>
#else
#define SIMDE_ENABLE_NATIVE_ALIASES
#include <simde/x86/avx2.h>
#include <simde/x86/fma.h>
#endif
