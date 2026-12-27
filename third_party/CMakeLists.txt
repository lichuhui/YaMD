# Third-party image libraries.
#
# Every library here is a separate static target with warnings disabled for
# its own sources. YaMD's zero-warning rules (`yamd_set_warnings`) are about
# YaMD's code; upstream code is fixed upstream, not by editing its build.

include(ExternalProject)
find_package(Threads REQUIRED)

function(yamd_third_party_quiet target)
    if(NOT TARGET ${target})
        return()
    endif()
    if(MSVC)
        target_compile_options(${target} PRIVATE /w)
    elseif(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
        target_compile_options(${target} PRIVATE -w)
    endif()
endfunction()

# ---------------------------------------------------------------------------
# libwebp 1.6.0 (BSD-3-Clause + PATENTS): WebP decoding.
# ---------------------------------------------------------------------------

set(BUILD_SHARED_LIBS OFF CACHE BOOL "Static third-party libraries" FORCE)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if(WIN32)
    # MSVC has pow() in the CRT; this check otherwise fails when CMake runs
    # without a Visual Studio environment and libwebp adds an m.lib that does
    # not exist on Windows.
    set(HAVE_MATH_LIBRARY 1 CACHE INTERNAL "" FORCE)
endif()
set(WEBP_BUILD_ANIM_UTILS OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_CWEBP OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_DWEBP OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_GIF2WEBP OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_IMG2WEBP OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_VWEBP OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_WEBPINFO OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_LIBWEBPMUX OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_WEBPMUX OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_EXTRAS OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_WEBP_JS OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_FUZZTEST OFF CACHE BOOL "" FORCE)
set(WEBP_ENABLE_SIMD ON CACHE BOOL "" FORCE)
set(WEBP_LINK_STATIC ON CACHE BOOL "" FORCE)
add_subdirectory(libwebp EXCLUDE_FROM_ALL)
foreach(t webpdecoder webpdecode webpdspdecode webputilsdecode)
    yamd_third_party_quiet(${t})
    if(TARGET ${t})
        if(MSVC)
            target_compile_options(${t} PRIVATE /O1)
        elseif(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
            target_compile_options(${t} PRIVATE -Os)
        endif()
    endif()
endforeach()
add_library(yamd_webp INTERFACE)
target_include_directories(yamd_webp INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/libwebp/src"
    "${CMAKE_CURRENT_BINARY_DIR}/libwebp")
target_link_libraries(yamd_webp INTERFACE webpdecoder)

# ---------------------------------------------------------------------------
# dav1d 1.5.5 (BSD-2-Clause): AV1 decoding for libavif.
#
# Built C-only (no NASM, no platform assembly). The template sources are
# compiled twice, once with BITDEPTH=8 and once with BITDEPTH=16, exactly as
# upstream's Meson build does.
# ---------------------------------------------------------------------------

set(DAV1D_DIR "${CMAKE_CURRENT_SOURCE_DIR}/dav1d")
set(DAV1D_GEN "${CMAKE_CURRENT_BINARY_DIR}/dav1d_generated")
file(MAKE_DIRECTORY "${DAV1D_GEN}")

if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64|x64)$")
    set(DAV1D_ARCH_X86_64 1)
else()
    set(DAV1D_ARCH_X86_64 0)
endif()
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64|ARM64)$")
    set(DAV1D_ARCH_AARCH64 1)
else()
    set(DAV1D_ARCH_AARCH64 0)
endif()
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86|i.86)$")
    set(DAV1D_ARCH_X86 1)
    set(DAV1D_ARCH_X86_32 1)
else()
    set(DAV1D_ARCH_X86 0)
    set(DAV1D_ARCH_X86_32 0)
endif()

set(DAV1D_CONFIG "#ifndef DAV1D_CONFIG_H\n#define DAV1D_CONFIG_H\n")
string(APPEND DAV1D_CONFIG "#define CONFIG_8BPC 1\n")
string(APPEND DAV1D_CONFIG "#define CONFIG_16BPC 1\n")
string(APPEND DAV1D_CONFIG "#define HAVE_ASM 0\n")
string(APPEND DAV1D_CONFIG "#define CONFIG_ASM_DEBUG 0\n")
string(APPEND DAV1D_CONFIG "#define TRIM_DSP_FUNCTIONS 0\n")
string(APPEND DAV1D_CONFIG "#define CONFIG_LOG 1\n")
string(APPEND DAV1D_CONFIG "#define ENDIANNESS_BIG 0\n")
string(APPEND DAV1D_CONFIG "#define ARCH_AARCH64 ${DAV1D_ARCH_AARCH64}\n")
string(APPEND DAV1D_CONFIG "#define ARCH_ARM 0\n")
string(APPEND DAV1D_CONFIG "#define ARCH_X86 ${DAV1D_ARCH_X86}\n")
string(APPEND DAV1D_CONFIG "#define ARCH_X86_32 ${DAV1D_ARCH_X86_32}\n")
string(APPEND DAV1D_CONFIG "#define ARCH_X86_64 ${DAV1D_ARCH_X86_64}\n")
string(APPEND DAV1D_CONFIG "#define ARCH_PPC64LE 0\n")
string(APPEND DAV1D_CONFIG "#define ARCH_RISCV 0\n")
string(APPEND DAV1D_CONFIG "#define ARCH_RV32 0\n")
string(APPEND DAV1D_CONFIG "#define ARCH_RV64 0\n")
string(APPEND DAV1D_CONFIG "#define ARCH_LOONGARCH 0\n")
string(APPEND DAV1D_CONFIG "#define ARCH_LOONGARCH32 0\n")
string(APPEND DAV1D_CONFIG "#define ARCH_LOONGARCH64 0\n")
string(APPEND DAV1D_CONFIG "#define HAVE_AS_FUNC 0\n")
string(APPEND DAV1D_CONFIG "#define HAVE_AS_ARCH_DIRECTIVE 0\n")
string(APPEND DAV1D_CONFIG "#define HAVE_AS_ARCHEXT_DOTPROD_DIRECTIVE 0\n")
string(APPEND DAV1D_CONFIG "#define HAVE_AS_ARCHEXT_I8MM_DIRECTIVE 0\n")
string(APPEND DAV1D_CONFIG "#define HAVE_AS_ARCHEXT_SVE_DIRECTIVE 0\n")
string(APPEND DAV1D_CONFIG "#define HAVE_AS_ARCHEXT_SVE2_DIRECTIVE 0\n")
string(APPEND DAV1D_CONFIG "#define HAVE_DOTPROD 0\n")
string(APPEND DAV1D_CONFIG "#define HAVE_I8MM 0\n")
string(APPEND DAV1D_CONFIG "#define HAVE_SVE 0\n")
string(APPEND DAV1D_CONFIG "#define HAVE_SVE2 0\n")
string(APPEND DAV1D_CONFIG "#define HAVE_C11_GENERIC 0\n")
if(WIN32)
    string(APPEND DAV1D_CONFIG "#define HAVE_CLOCK_GETTIME 0\n")
    string(APPEND DAV1D_CONFIG "#define HAVE_SIGACTION 0\n")
    string(APPEND DAV1D_CONFIG "#define HAVE_POSIX_MEMALIGN 0\n")
    string(APPEND DAV1D_CONFIG "#define HAVE_MEMALIGN 0\n")
    string(APPEND DAV1D_CONFIG "#define HAVE_ALIGNED_ALLOC 0\n")
    string(APPEND DAV1D_CONFIG "#define HAVE_SYS_TYPES_H 0\n")
    string(APPEND DAV1D_CONFIG "#define HAVE_UNISTD_H 0\n")
    string(APPEND DAV1D_CONFIG "#define HAVE_IO_H 1\n")
else()
    string(APPEND DAV1D_CONFIG "#define HAVE_CLOCK_GETTIME 1\n")
    string(APPEND DAV1D_CONFIG "#define HAVE_SIGACTION 1\n")
    string(APPEND DAV1D_CONFIG "#define HAVE_POSIX_MEMALIGN 1\n")
    string(APPEND DAV1D_CONFIG "#define HAVE_MEMALIGN 0\n")
    string(APPEND DAV1D_CONFIG "#define HAVE_ALIGNED_ALLOC 0\n")
    string(APPEND DAV1D_CONFIG "#define HAVE_SYS_TYPES_H 1\n")
    string(APPEND DAV1D_CONFIG "#define HAVE_UNISTD_H 1\n")
    string(APPEND DAV1D_CONFIG "#define HAVE_IO_H 0\n")
endif()
string(APPEND DAV1D_CONFIG "#define HAVE_DLSYM 0\n")
string(APPEND DAV1D_CONFIG "#define HAVE_GETAUXVAL 0\n")
string(APPEND DAV1D_CONFIG "#define HAVE_ELF_AUX_INFO 0\n")
string(APPEND DAV1D_CONFIG "#define HAVE_PTHREAD_NP_H 0\n")
string(APPEND DAV1D_CONFIG "#define HAVE_PTHREAD_GETAFFINITY_NP 0\n")
string(APPEND DAV1D_CONFIG "#define HAVE_PTHREAD_SETAFFINITY_NP 0\n")
string(APPEND DAV1D_CONFIG "#define HAVE_PTHREAD_SETNAME_NP 0\n")
string(APPEND DAV1D_CONFIG "#define HAVE_PTHREAD_SET_NAME_NP 0\n")
string(APPEND DAV1D_CONFIG "#define PREFIX 0\n")
string(APPEND DAV1D_CONFIG "#endif\n")
file(WRITE "${DAV1D_GEN}/config.h" "${DAV1D_CONFIG}")
file(WRITE "${DAV1D_GEN}/vcs_version.h" "/* generated by YaMD build */\n#define DAV1D_VERSION \"1.5.5\"\n")

set(DAV1D_SOURCES
    cdf.c cpu.c ctx.c data.c decode.c dequant_tables.c getbits.c intra_edge.c
    itx_1d.c lf_mask.c lib.c log.c mem.c msac.c obu.c pal.c picture.c qm.c
    ref.c refmvs.c scan.c tables.c thread_task.c warpmv.c wedge.c
)
set(DAV1D_TMPL_SOURCES
    cdef_apply_tmpl.c cdef_tmpl.c fg_apply_tmpl.c filmgrain_tmpl.c
    ipred_prepare_tmpl.c ipred_tmpl.c itx_tmpl.c lf_apply_tmpl.c
    loopfilter_tmpl.c looprestoration_tmpl.c lr_apply_tmpl.c mc_tmpl.c
    recon_tmpl.c
)
list(TRANSFORM DAV1D_SOURCES PREPEND "${DAV1D_DIR}/src/")
list(TRANSFORM DAV1D_TMPL_SOURCES PREPEND "${DAV1D_DIR}/src/")

# dav1d is compiled as C99. GCC/Clang in C99 mode still have <stdatomic.h> as
# a header, but it does not provide atomic_int until C11; upstream Meson
# handles that by putting include/compat/gcc on the include path. MSVC and
# clang-cl (MSVC ABI) use include/compat/msvc instead. Without this, Linux
# builds fail with "unknown type name atomic_int" in src/internal.h.
if(MSVC OR CMAKE_C_SIMULATE_ID STREQUAL "MSVC")
    set(DAV1D_COMPAT_INCLUDE "${DAV1D_DIR}/include/compat/msvc")
else()
    set(DAV1D_COMPAT_INCLUDE "${DAV1D_DIR}/include/compat/gcc")
endif()

add_library(yamd_dav1d_8 OBJECT ${DAV1D_TMPL_SOURCES})
target_compile_definitions(yamd_dav1d_8 PRIVATE BITDEPTH=8)
add_library(yamd_dav1d_16 OBJECT ${DAV1D_TMPL_SOURCES})
target_compile_definitions(yamd_dav1d_16 PRIVATE BITDEPTH=16)
foreach(t yamd_dav1d_8 yamd_dav1d_16)
    target_include_directories(${t} PRIVATE
        "${DAV1D_GEN}" "${DAV1D_DIR}/src" "${DAV1D_DIR}/include" "${DAV1D_DIR}"
        "${DAV1D_COMPAT_INCLUDE}")
    yamd_third_party_quiet(${t})
    if(MSVC)
        target_compile_options(${t} PRIVATE /O1)
    elseif(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
        target_compile_options(${t} PRIVATE -Os)
    endif()
endforeach()

add_library(yamd_dav1d STATIC ${DAV1D_SOURCES}
    $<TARGET_OBJECTS:yamd_dav1d_8> $<TARGET_OBJECTS:yamd_dav1d_16>)
target_include_directories(yamd_dav1d PUBLIC "${DAV1D_DIR}/include" "${DAV1D_GEN}")
target_include_directories(yamd_dav1d PRIVATE "${DAV1D_DIR}/src" "${DAV1D_DIR}"
    "${DAV1D_COMPAT_INCLUDE}")
yamd_third_party_quiet(yamd_dav1d)
if(MSVC)
    target_compile_options(yamd_dav1d PRIVATE /O1)
elseif(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
    target_compile_options(yamd_dav1d PRIVATE -Os)
endif()
if(WIN32)
    target_sources(yamd_dav1d PRIVATE "${DAV1D_DIR}/src/win32/thread.c")
    target_compile_definitions(yamd_dav1d PRIVATE _WIN32_WINNT=0x0601 UNICODE _UNICODE)
else()
    target_link_libraries(yamd_dav1d PUBLIC Threads::Threads ${CMAKE_DL_LIBS} m)
    target_compile_definitions(yamd_dav1d PRIVATE _GNU_SOURCE)
endif()
if(MSVC)
    target_compile_definitions(yamd_dav1d PRIVATE fseeko=_fseeki64 ftello=_ftelli64)
endif()

# ---------------------------------------------------------------------------
# libavif 1.4.2 (BSD-2-Clause, libyuv under BSD-3-Clause): AVIF container and
# color conversion; dav1d supplies the AV1 bitstream decoder.
# ---------------------------------------------------------------------------

# libavif's finder wants a package or a LOCAL clone. We already built dav1d
# above, so its codec source is attached to avif_obj directly below.
set(AVIF_CODEC_DAV1D OFF CACHE STRING "" FORCE)
set(AVIF_CODEC_AOM OFF CACHE STRING "" FORCE)
set(AVIF_CODEC_LIBGAV1 OFF CACHE STRING "" FORCE)
set(AVIF_CODEC_RAV1E OFF CACHE STRING "" FORCE)
set(AVIF_CODEC_SVT OFF CACHE STRING "" FORCE)
set(AVIF_CODEC_AVM OFF CACHE STRING "" FORCE)
set(AVIF_LIBYUV OFF CACHE STRING "" FORCE)
set(AVIF_LIBSHARPYUV OFF CACHE STRING "" FORCE)
set(AVIF_ZLIBPNG OFF CACHE STRING "" FORCE)
set(AVIF_JPEG OFF CACHE STRING "" FORCE)
set(AVIF_BUILD_APPS OFF CACHE BOOL "" FORCE)
set(AVIF_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(AVIF_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(AVIF_ENABLE_WERROR OFF CACHE BOOL "" FORCE)
add_subdirectory(libavif EXCLUDE_FROM_ALL)
target_sources(avif_obj PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/libavif/src/codec_dav1d.c")
target_compile_definitions(avif_obj PRIVATE AVIF_CODEC_DAV1D=1)
target_link_libraries(avif_obj PUBLIC yamd_dav1d)
add_library(yamd_avif STATIC $<TARGET_OBJECTS:avif_obj>)
target_include_directories(yamd_avif PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/libavif/include")
target_link_libraries(yamd_avif PUBLIC yamd_dav1d)
if(NOT MSVC)
    # libavif opts into /W4 for MSVC itself (and no /WX); adding /w on top only
    # produces D9025. Other compilers get the blanket suppression.
    yamd_third_party_quiet(avif_obj)
endif()
yamd_third_party_quiet(yamd_avif)
if(MSVC)
    target_compile_options(yamd_avif PRIVATE /O1)
elseif(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
    target_compile_options(yamd_avif PRIVATE -Os)
endif()
if(UNIX)
    target_link_libraries(yamd_avif PUBLIC m Threads::Threads ${CMAKE_DL_LIBS})
endif()

# ---------------------------------------------------------------------------
# libjpeg-turbo 3.2.1 (IJG + BSD-3-Clause): JPEG decoding through TurboJPEG.
#
# Upstream explicitly refuses add_subdirectory(); it is built as an
# ExternalProject with shared libs and tools off, which is the integration
# route its CMakeLists.txt documents.
# ---------------------------------------------------------------------------

set(JPEG_DIR "${CMAKE_CURRENT_SOURCE_DIR}/libjpeg-turbo")
set(JPEG_PREFIX "${CMAKE_CURRENT_BINARY_DIR}/libjpeg-turbo")
set(JPEG_INSTALL "${JPEG_PREFIX}/install")
# libjpeg-turbo calls the MSVC ABI "MSVC_LIKE": clang on Windows also emits
# turbojpeg-static.lib, while MinGW/GCC/Clang on Unix emits libturbojpeg.a.
if(MSVC OR CMAKE_C_SIMULATE_ID STREQUAL "MSVC")
    set(JPEG_LIB "${JPEG_INSTALL}/lib/turbojpeg-static.lib")
else()
    set(JPEG_LIB "${JPEG_INSTALL}/lib/libturbojpeg.a")
endif()

set(JPEG_CMAKE_ARGS
    -DCMAKE_BUILD_TYPE=${CMAKE_BUILD_TYPE}
    -DCMAKE_INSTALL_PREFIX=${JPEG_INSTALL}
    -DCMAKE_INSTALL_LIBDIR=lib
    -DENABLE_SHARED=OFF
    -DENABLE_STATIC=ON
    -DWITH_SIMD=OFF
    -DWITH_TOOLS=OFF
    -DWITH_TESTS=OFF
    -DWITH_JNA=OFF
    -DWITH_FUZZ=OFF
    -DWITH_TURBOJPEG=ON
    -DWITH_CRT_DLL=ON
    -DCMAKE_POSITION_INDEPENDENT_CODE=ON
)
if(MSVC)
    list(APPEND JPEG_CMAKE_ARGS "-DCMAKE_C_FLAGS_RELEASE=/O1 /Ob1 /DNDEBUG")
elseif(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
    list(APPEND JPEG_CMAKE_ARGS "-DCMAKE_C_FLAGS_RELEASE=-Os -DNDEBUG")
endif()
if(CMAKE_GENERATOR MATCHES "Visual Studio")
    # ExternalProject inherits the parent generator and platform; passing -G/-A
    # again makes CMake reject the configure step ("Multiple -A options").
else()
    list(APPEND JPEG_CMAKE_ARGS -G "${CMAKE_GENERATOR}" -DCMAKE_C_COMPILER=${CMAKE_C_COMPILER})
    if(CMAKE_MAKE_PROGRAM)
        list(APPEND JPEG_CMAKE_ARGS -DCMAKE_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM})
    endif()
endif()
ExternalProject_Add(yamd_libjpeg_build
    SOURCE_DIR "${JPEG_DIR}"
    BINARY_DIR "${JPEG_PREFIX}/build"
    INSTALL_DIR "${JPEG_INSTALL}"
    CMAKE_ARGS ${JPEG_CMAKE_ARGS}
    BUILD_BYPRODUCTS "${JPEG_LIB}"
    UPDATE_COMMAND ""
    TEST_COMMAND ""
)
add_library(yamd_jpeg_lib STATIC IMPORTED GLOBAL)
set_target_properties(yamd_jpeg_lib PROPERTIES
    IMPORTED_LOCATION "${JPEG_LIB}"
    INTERFACE_INCLUDE_DIRECTORIES "${JPEG_INSTALL}/include")
add_library(yamd_jpeg INTERFACE)
target_link_libraries(yamd_jpeg INTERFACE yamd_jpeg_lib)
add_dependencies(yamd_jpeg_lib yamd_libjpeg_build)
if(UNIX)
    target_link_libraries(yamd_jpeg INTERFACE m)
endif()

# ---------------------------------------------------------------------------
# Wuffs 0.3.6 (Apache-2.0): PNG decoding.
# ---------------------------------------------------------------------------

add_library(yamd_wuffs STATIC "${CMAKE_CURRENT_SOURCE_DIR}/wuffs/wuffs-v0.3.c")
target_include_directories(yamd_wuffs PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/wuffs")
target_compile_definitions(yamd_wuffs
    PUBLIC
        # Only the PNG decoder is called by src/ (GIF/BMP/TGA use stb_image);
        # keep both the implementation and png.c's header view on this set.
        WUFFS_CONFIG__MODULES=1
        WUFFS_CONFIG__MODULE__BASE=1
        WUFFS_CONFIG__MODULE__PNG=1
        WUFFS_CONFIG__MODULE__ZLIB=1
        WUFFS_CONFIG__MODULE__DEFLATE=1
        WUFFS_CONFIG__MODULE__ADLER32=1
        WUFFS_CONFIG__MODULE__CRC32=1
    PRIVATE WUFFS_IMPLEMENTATION)
yamd_third_party_quiet(yamd_wuffs)

# Image decoders run outside the hot Markdown/layout loop: size-optimize them.
if(MSVC)
    target_compile_options(yamd_wuffs PRIVATE /O1)
elseif(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
    target_compile_options(yamd_wuffs PRIVATE -Os)
endif()

# ---------------------------------------------------------------------------
# stb_image 2.30 (public domain / MIT): GIF, BMP and TGA only.
# ---------------------------------------------------------------------------

add_library(yamd_stb_image STATIC "${CMAKE_CURRENT_SOURCE_DIR}/stb/stb_image_impl.c")
target_include_directories(yamd_stb_image PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/stb")
yamd_third_party_quiet(yamd_stb_image)

# ---------------------------------------------------------------------------
# resvg 0.51.0 (Apache-2.0 OR MIT): static SVG rendering.
#
# The wrapper crate in third_party/resvg-capi is a separate Cargo workspace
# with its dependencies vendored. Its output is a Rust staticlib; Cargo is a
# configure-time requirement for this build.
# ---------------------------------------------------------------------------

find_program(CARGO_EXECUTABLE cargo REQUIRED)
execute_process(
    COMMAND "${CARGO_EXECUTABLE}" --version
    OUTPUT_VARIABLE YAMD_CARGO_VERSION_OUTPUT
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET)
if(YAMD_CARGO_VERSION_OUTPUT MATCHES "cargo ([0-9]+\\.[0-9]+(\\.[0-9]+)?)")
    set(YAMD_CARGO_VERSION "${CMAKE_MATCH_1}")
    if(YAMD_CARGO_VERSION VERSION_LESS "1.89.0")
        message(FATAL_ERROR
            "resvg 0.51.0 requires Rust/Cargo 1.89 or newer (found ${YAMD_CARGO_VERSION})")
    endif()
endif()
set(RESVG_CAPI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/resvg-capi")
set(RESVG_TARGET_DIR "${CMAKE_CURRENT_BINARY_DIR}/resvg-target")
if(WIN32)
    set(RESVG_LIB "${RESVG_TARGET_DIR}/release/resvg.lib")
else()
    set(RESVG_LIB "${RESVG_TARGET_DIR}/release/libresvg.a")
endif()
add_custom_command(
    OUTPUT "${RESVG_LIB}"
    COMMAND ${CMAKE_COMMAND} -E env "CARGO_TARGET_DIR=${RESVG_TARGET_DIR}"
            "RUSTFLAGS=-A dead_code"
            "${CARGO_EXECUTABLE}" build --release --offline --locked
    WORKING_DIRECTORY "${RESVG_CAPI_DIR}"
    DEPENDS
        "${RESVG_CAPI_DIR}/Cargo.toml"
        "${RESVG_CAPI_DIR}/Cargo.lock"
        "${RESVG_CAPI_DIR}/src/lib.rs"
        "${RESVG_CAPI_DIR}/.cargo/config.toml"
    COMMENT "Building resvg C ABI static library"
    VERBATIM)
add_custom_target(yamd_resvg_build DEPENDS "${RESVG_LIB}")
add_library(yamd_resvg STATIC IMPORTED GLOBAL)
set_target_properties(yamd_resvg PROPERTIES IMPORTED_LOCATION "${RESVG_LIB}")
add_dependencies(yamd_resvg yamd_resvg_build)
add_library(yamd_svg INTERFACE)
target_link_libraries(yamd_svg INTERFACE yamd_resvg)
if(WIN32)
    # Rust's std uses WaitOnAddress/WakeByAddressSingle on Windows 8+; the
    # import lives in synchronization.lib (rustc's native-static-libs hint
    # does not list it, and older SDK link sets do not pull it in implicitly).
    target_link_libraries(yamd_svg INTERFACE ntdll userenv ws2_32 dbghelp synchronization)
elseif(APPLE)
    target_link_libraries(yamd_svg INTERFACE Threads::Threads m ${CMAKE_DL_LIBS})
    # Rust's std staticlib on macOS resolves through these system frameworks
    # and libs (see rustc --print native-static-libs on a mac host).
    target_link_libraries(yamd_svg INTERFACE "-framework Security")
    target_link_libraries(yamd_svg INTERFACE "-framework CoreFoundation")
    target_link_libraries(yamd_svg INTERFACE iconv)
    find_library(YAMD_RESOLV_LIBRARY resolv)
    if(YAMD_RESOLV_LIBRARY)
        target_link_libraries(yamd_svg INTERFACE ${YAMD_RESOLV_LIBRARY})
    endif()
else()
    target_link_libraries(yamd_svg INTERFACE Threads::Threads m ${CMAKE_DL_LIBS})
    # rustc's native-static-libs list on Linux includes rt/util on older glibc
    # and gcc_s for unwinding. Link them when the platform provides them.
    foreach(_yamd_lib rt util gcc_s)
        find_library(YAMD_RUST_${_yamd_lib}_LIBRARY ${_yamd_lib})
        if(YAMD_RUST_${_yamd_lib}_LIBRARY)
            target_link_libraries(yamd_svg INTERFACE ${YAMD_RUST_${_yamd_lib}_LIBRARY})
        endif()
    endforeach()
endif()
