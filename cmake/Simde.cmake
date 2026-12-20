# SIMDe (SIMD Everywhere, MIT): header-only translation of the x86 SSE/AVX2/FMA
# intrinsics the engine uses into the target's own SIMD (NEON on ARM), so the
# same source builds on non-x86 CPUs (Android phones, Apple silicon). x86
# builds use the real intrinsics and never fetch it (src/engine/Simd.h).
#
# Offline builds: pass -DFETCHCONTENT_SOURCE_DIR_SIMDE=<unpacked source>.

include(FetchContent)

set(PHOTON_SIMDE_VERSION "0.8.2")
set(_simde_fetch_extra "")
if(CMAKE_VERSION VERSION_GREATER_EQUAL "3.24")
    set(_simde_fetch_extra DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
endif()
FetchContent_Declare(
    simde
    URL "https://github.com/simd-everywhere/simde/archive/refs/tags/v${PHOTON_SIMDE_VERSION}.tar.gz"
    URL_HASH "SHA256=ed2a3268658f2f2a9b5367628a85ccd4cf9516460ed8604eed369653d49b25fb"
    ${_simde_fetch_extra}
)
FetchContent_MakeAvailable(simde)
target_include_directories(Photon SYSTEM PRIVATE ${simde_SOURCE_DIR})
