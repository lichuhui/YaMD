cmake_minimum_required(VERSION 3.20)

project(yamd
    VERSION 0.3.23
    DESCRIPTION "YaMD: a Markdown editor for the desktop, built in C on CUI"
    LANGUAGES C)

if(WIN32)
    enable_language(RC)
endif()

# ---------------------------------------------------------------------------
# Global settings
# ---------------------------------------------------------------------------

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

option(YAMD_STRICT_WARNINGS "Compile with strict warnings" ON)
option(YAMD_WERROR "Treat warnings as errors" ON)
option(YAMD_BUILD_TESTS "Build the test suite" ON)
option(YAMD_BUILD_BENCH "Build the benchmark program" ON)
option(YAMD_BENCH_GATE
    "Register the 25% benchmark gate as a test; turn it off on a machine whose timing noise exceeds the threshold (see tests/CMakeLists.txt)"
    ON)
option(YAMD_SANITIZE "Build with address and undefined behavior sanitizers" OFF)
option(YAMD_USE_SYSTEM_CUI "Use an installed CUI package instead of third_party/cui" OFF)

# Warnings: strict everywhere. docs/06 §6.3.6 asks for zero warnings on all
# three platforms under strict settings.
function(yamd_set_warnings target)
    if(MSVC)
        # /utf-8: the sources are UTF-8, and the strings in them are Chinese.
        # _CRT_SECURE_NO_WARNINGS: the C library's fopen is portable and used
        #   as the C standard defines it; the "safe" variants are Windows only.
        target_compile_options(${target} PRIVATE /utf-8)
        target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS)
    endif()
    if(NOT YAMD_STRICT_WARNINGS)
        return()
    endif()
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive-)
        if(YAMD_WERROR)
            target_compile_options(${target} PRIVATE /WX)
        endif()
    else()
        target_compile_options(${target} PRIVATE
            -Wall -Wextra -Wpedantic -Wshadow -Wstrict-prototypes -Wmissing-prototypes
            -Wno-unused-parameter)
        if(YAMD_WERROR)
            target_compile_options(${target} PRIVATE -Werror)
        endif()
    endif()
endfunction()

if(YAMD_SANITIZE)
    if(MSVC)
        # MSVC has no UBSan; the CI matrix uses AddressSanitizer alone there.
        add_compile_options(/fsanitize=address)
        add_link_options(/fsanitize=address)
    else()
        add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all)
        add_link_options(-fsanitize=address,undefined)
    endif()
endif()

# ---------------------------------------------------------------------------
# CUI, the UI library YaMD is built on (docs/04 §4.2, docs/05 NFR-STAB-014)
# ---------------------------------------------------------------------------

if(YAMD_USE_SYSTEM_CUI)
    find_package(cui REQUIRED)
    set(YAMD_CUI_TARGET cui::cui)
else()
    # The vendored copy is a fixed release: NFR-STAB-014 pins CUI to a version
    # YaMD has been tested against, and upgrading it is a separate change.
    #
    # CUI sets its own warning level (it builds with /W4 and a list of
    # suppressed codes, and without /WX). YaMD's zero-warning rule in
    # docs/06 §6.3.6 is about YaMD's own code; a warning inside the vendored
    # library is fixed upstream, not by changing its settings here.
    set(CUI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(CUI_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(CUI_BUILD_SHARED OFF CACHE BOOL "" FORCE)
    # Windows: include the Direct3D 12 renderer so main.c can default to it
    # (smaller driver footprint and lower keystroke latency than legacy OpenGL;
    # explicit -DCUI_D3D12=OFF or CUI_RENDERER env var still overrides).
    if(WIN32 AND NOT DEFINED CUI_D3D12)
        set(CUI_D3D12 ON CACHE BOOL "Windows: add the Direct3D 12 renderer (cui_gpu_*)" FORCE)
    endif()
    add_subdirectory(third_party/cui EXCLUDE_FROM_ALL)
    set(YAMD_CUI_TARGET cui::cui)
endif()

# ---------------------------------------------------------------------------
# Third-party image libraries (static, warnings isolated)
# ---------------------------------------------------------------------------

add_subdirectory(third_party)

# ---------------------------------------------------------------------------
# Sources, by layer (docs/04 §4.12)
# ---------------------------------------------------------------------------

# The core layer: no CUI, no window, testable in a plain process.
find_package(Threads REQUIRED)

add_library(yamd_core STATIC
    src/core/version.c
    src/core/utf8.c
    src/core/grapheme.c
    src/core/encoding.c
    src/core/text_util.c
    src/core/caret_set.c
    src/core/doc.c
    src/core/cmd.c
    src/core/edit_rules.c
    src/core/table.c
    src/core/syntax.c
    src/core/image_md.c
    src/core/format.c
    src/core/slash_menu.c
    src/core/md.c
    src/core/md_block.c
    src/core/md_inline.c
    src/core/md_ref.c
    src/core/md_link.c
    src/core/md_html.c
    src/core/display.c
    src/core/model.c
    src/core/font.c
    src/core/font_file.c
    src/core/font_chain.c
    src/core/layout.c
    src/core/lazy.c
    src/core/raster.c
    src/core/inflate.c
    src/core/png.c
    src/core/zlib.c
    src/core/zip.c
    src/core/theme.c
    src/core/canvas.c
    src/core/glyph_cache.c
    src/core/render.c
    src/core/math.c
    src/core/diag.c
    src/core/diagram_board.c
    src/core/visual_svg.c
    src/support/arena.c
    src/support/clock.c
    src/support/log.c
    src/support/path.c
    src/support/trace.c
    src/service/file.c
    src/service/i18n.c
    src/service/workspace.c
    src/service/wiki_index.c
    src/service/backlink_index.c
    src/service/search.c
    src/service/regex.c
    src/service/task.c
    src/service/recovery.c
    src/service/session.c
    src/service/process.c
    src/service/sha256.c
    src/service/update.c
    src/service/ipic.c
    src/service/fileops.c
    src/service/image.c
    src/service/image_manage.c
    src/service/image_avif.c
    src/service/image_jpeg.c
    src/service/image_stb.c
    src/service/image_svg.c
    src/service/image_webp.c
    src/service/io.c
    src/service/image_export.c
    src/service/export_docx.c
    src/service/export_epub.c
    src/service/export_external.c
    src/service/export_latex.c
    src/service/export_mediawiki.c
    src/service/export_odt.c
    src/service/export_util.c
    src/service/import.c
    src/service/import_common.c
    src/service/import_dokuwiki.c
    src/service/import_mediawiki.c
    src/service/import_org.c
    src/service/import_rst.c
    src/service/import_textile.c
    src/service/import_docx.c
    src/service/import_epub.c
    src/service/import_html.c
    src/service/clipboard_html.c
    src/service/recent_files.c
    src/service/version_history.c
    src/service/diagram_export.c
    src/service/import_latex.c
    src/service/import_opml.c
    src/service/export_rtf.c
    src/service/pdf.c
    src/service/keymap.c
    src/service/settings.c
    src/service/font_catalog.c
    src/service/spell.c
    src/service/theme.c
)
target_include_directories(yamd_core PUBLIC src)
yamd_set_warnings(yamd_core)
target_link_libraries(yamd_core PUBLIC Threads::Threads
    yamd_webp yamd_avif yamd_jpeg yamd_wuffs yamd_stb_image yamd_svg)
if(WIN32)
    # WinHTTP for the once-per-image remote cache, Winsock for the iPic
    # localhost callback bridge, Advapi32 for enabling SeDebugPrivilege when
    # terminating higher-integrity upload children.
    target_link_libraries(yamd_core PUBLIC winhttp ws2_32 advapi32)
endif()
add_dependencies(yamd_core yamd_libjpeg_build yamd_resvg_build)
# Encoding conversion: iconv on POSIX, the Win32 code-page API on Windows.
if(NOT WIN32)
    find_package(Iconv REQUIRED)
    target_link_libraries(yamd_core PUBLIC Iconv::Iconv m)
endif()

# The command line, parsed before any window exists.
add_library(yamd_cli STATIC
    src/app/cli.c
)
target_link_libraries(yamd_cli PUBLIC yamd_core)
yamd_set_warnings(yamd_cli)

# The UI: the only place that calls CUI (docs/04 §4.1 rule 2).
add_library(yamd_shell STATIC
    src/shell/ui_cui.c
    src/shell/editor_view.c
    src/shell/doc_view.c
    src/shell/enlarge_annotate.c
    src/shell/shell.c
    src/shell/app.c
)
target_link_libraries(yamd_shell PUBLIC yamd_cli ${YAMD_CUI_TARGET})
yamd_set_warnings(yamd_shell)

# ---------------------------------------------------------------------------
# Programs
# ---------------------------------------------------------------------------

add_executable(yamd src/main.c)
target_link_libraries(yamd PRIVATE yamd_shell)
if(MSVC)
    target_link_options(yamd PRIVATE /STACK:16777216)
endif()
yamd_set_warnings(yamd)
include(third_party/cui/cmake/CuiApp.cmake)
cui_app_target(yamd)

# The application icon is generated from images/logo.svg at build time:
# every entry is the logo fitted and centred on a square canvas. Windows gets
# a PNG-compressed ICO embedded as icon group 1 (the id CUI's Win32 backend
# loads for the window class); Linux/macOS get PNG icons from the same source.
add_executable(yamd_make_icon tools/assets/make_icon.c)
target_link_libraries(yamd_make_icon PRIVATE yamd_core)
yamd_set_warnings(yamd_make_icon)

set(YAMD_ICON_DIR "${CMAKE_BINARY_DIR}/generated/icons")
set(YAMD_ICON_PNG "${YAMD_ICON_DIR}/yamd.png")
file(MAKE_DIRECTORY "${YAMD_ICON_DIR}/yamd.iconset")
add_custom_command(
    OUTPUT "${YAMD_ICON_PNG}"
    COMMAND $<TARGET_FILE:yamd_make_icon> --png-dir "${YAMD_ICON_DIR}"
            "${CMAKE_SOURCE_DIR}/images/logo.svg"
    DEPENDS yamd_make_icon "${CMAKE_SOURCE_DIR}/images/logo.svg"
    COMMENT "Generating YaMD PNG icons"
    VERBATIM)
add_custom_target(yamd_png_icons ALL DEPENDS "${YAMD_ICON_PNG}")

if(APPLE)
    # macOS .app bundle: Info.plist, iconutil-generated icns, and an ad-hoc
    # signature (arm64 requires a code signature even for local distribution).
    configure_file("${CMAKE_SOURCE_DIR}/packaging/macos/Info.plist.in"
                   "${CMAKE_BINARY_DIR}/generated/Info.plist" @ONLY)
    set(YAMD_ICNS "${CMAKE_BINARY_DIR}/generated/yamd.icns")
    add_custom_command(
        OUTPUT "${YAMD_ICNS}"
        COMMAND iconutil -c icns "${YAMD_ICON_DIR}/yamd.iconset" -o "${YAMD_ICNS}"
        DEPENDS yamd_png_icons
        COMMENT "Generating YaMD macOS icns icon"
        VERBATIM)
    set(YAMD_APP_BUNDLE "${CMAKE_BINARY_DIR}/YaMD.app")
    add_custom_target(yamd_app_bundle ALL
        COMMAND "${CMAKE_COMMAND}" -E make_directory
                "${YAMD_APP_BUNDLE}/Contents/MacOS" "${YAMD_APP_BUNDLE}/Contents/Resources"
        COMMAND "${CMAKE_COMMAND}" -E copy "$<TARGET_FILE:yamd>"
                "${YAMD_APP_BUNDLE}/Contents/MacOS/yamd"
        COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_BINARY_DIR}/generated/Info.plist"
                "${YAMD_APP_BUNDLE}/Contents/Info.plist"
        COMMAND "${CMAKE_COMMAND}" -E copy "${YAMD_ICNS}"
                "${YAMD_APP_BUNDLE}/Contents/Resources/yamd.icns"
        COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_SOURCE_DIR}/README.md"
                "${YAMD_APP_BUNDLE}/Contents/Resources/README.md"
        COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_SOURCE_DIR}/third_party/THIRD_PARTY.md"
                "${YAMD_APP_BUNDLE}/Contents/Resources/THIRD_PARTY.md"
        COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_SOURCE_DIR}/LICENSE"
                "${YAMD_APP_BUNDLE}/Contents/Resources/LICENSE"
        COMMAND codesign --force --deep --sign - "${YAMD_APP_BUNDLE}"
        DEPENDS yamd "${YAMD_ICNS}" "${CMAKE_BINARY_DIR}/generated/Info.plist"
        COMMENT "Building YaMD.app bundle"
        VERBATIM)
endif()

if(WIN32)
    set(YAMD_ICON_FILE "${CMAKE_BINARY_DIR}/generated/yamd.ico")
    add_custom_command(
        OUTPUT "${YAMD_ICON_FILE}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_BINARY_DIR}/generated"
        COMMAND $<TARGET_FILE:yamd_make_icon> "${YAMD_ICON_FILE}"
                "${CMAKE_SOURCE_DIR}/images/logo.svg"
        DEPENDS yamd_make_icon
                "${CMAKE_SOURCE_DIR}/images/logo.svg"
        COMMENT "Generating YaMD application icon"
        VERBATIM)
    add_custom_target(yamd_icon DEPENDS "${YAMD_ICON_FILE}")
    file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/generated")
    file(TO_NATIVE_PATH "${YAMD_ICON_FILE}" YAMD_ICON_WINPATH)
    string(REPLACE "\\" "\\\\" YAMD_ICON_RC_PATH "${YAMD_ICON_WINPATH}")
    set(YAMD_ICON_RC "${CMAKE_BINARY_DIR}/generated/yamd.rc")
    file(WRITE "${YAMD_ICON_RC}" "1 ICON \"${YAMD_ICON_RC_PATH}\"\n")
    set_source_files_properties("${YAMD_ICON_RC}" PROPERTIES GENERATED TRUE)
    target_sources(yamd PRIVATE "${YAMD_ICON_RC}")
    set_source_files_properties("${YAMD_ICON_RC}" PROPERTIES OBJECT_DEPENDS "${YAMD_ICON_FILE}")
    add_dependencies(yamd yamd_icon)
    add_custom_command(TARGET yamd POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${YAMD_ICON_FILE}"
                "$<TARGET_FILE_DIR:yamd>/yamd.ico"
        COMMENT "Copying the application icon next to yamd.exe"
        VERBATIM)
endif()

# The benchmark gate's comparison rule, shared by the program and its test.
add_library(yamd_tool_gate STATIC tools/bench/gate.c)
target_include_directories(yamd_tool_gate PUBLIC tools/bench)
yamd_set_warnings(yamd_tool_gate)

add_executable(yamd_dataset tools/dataset/yamd_dataset.c)
yamd_set_warnings(yamd_dataset)

# TC-TXT-010: the text kernel fuzzer. It links the core only; the CTest entry
# in tests/CMakeLists.txt runs the full ten million operations.
add_executable(yamd_text_fuzz tools/fuzz/text_fuzz.c)
target_link_libraries(yamd_text_fuzz PRIVATE yamd_core)
yamd_set_warnings(yamd_text_fuzz)

# TC-MD-011: the Markdown parser fuzzer. The nightly job runs it for one
# hundred million inputs; CTest runs a short deterministic smoke first.
add_executable(yamd_md_fuzz tools/fuzz/md_fuzz.c)
target_link_libraries(yamd_md_fuzz PRIVATE yamd_core)
yamd_set_warnings(yamd_md_fuzz)

# TC-MATH-013 / TC-DIA-005: the formula and diagram fuzzer (AC-M7-4). Same
# split as above: a short smoke in CTest, the hundred million run at night.
add_executable(yamd_vis_fuzz tools/fuzz/vis_fuzz.c)
target_link_libraries(yamd_vis_fuzz PRIVATE yamd_core)
yamd_set_warnings(yamd_vis_fuzz)

# TC-WYS-019: random keys and commands over the M4 editing model. The engine is
# a small static library so the test suite can run a smoke batch in-process.
add_library(yamd_wys_fuzz_core STATIC tools/fuzz/wys_fuzz_core.c)
target_include_directories(yamd_wys_fuzz_core PUBLIC tools/fuzz)
target_link_libraries(yamd_wys_fuzz_core PUBLIC yamd_shell yamd_core)
yamd_set_warnings(yamd_wys_fuzz_core)
add_executable(yamd_wys_fuzz tools/fuzz/wys_fuzz.c)
target_link_libraries(yamd_wys_fuzz PRIVATE yamd_wys_fuzz_core)
yamd_set_warnings(yamd_wys_fuzz)

# AC-M2-3's reproducible incremental-update measurement.
add_executable(yamd_md_update_bench tools/bench/md_update.c)
target_link_libraries(yamd_md_update_bench PRIVATE yamd_core)
yamd_set_warnings(yamd_md_update_bench)

# AC-M2-3's D-L equivalence run.
add_executable(yamd_md_update_equiv tools/bench/md_update_equiv.c)
target_link_libraries(yamd_md_update_equiv PRIVATE yamd_core)
yamd_set_warnings(yamd_md_update_equiv)

# FR-MATH-004: what formula numbering costs at render time, measured per option
# set (docs/verification/m7-progress.md "渲染耗时").
add_executable(yamd_render_bench tools/bench/render.c)
target_link_libraries(yamd_render_bench PRIVATE yamd_core)
yamd_set_warnings(yamd_render_bench)

# TC-CODE-005: the 5,000-line code block full highlight and one-line incremental
# update, measured without the test runner.
add_executable(yamd_highlight_bench tools/bench/highlight.c)
target_link_libraries(yamd_highlight_bench PRIVATE yamd_core)
yamd_set_warnings(yamd_highlight_bench)

# TC-LAY-014: what opening a document costs, phase by phase and repeated (an
# open happens once, so the noise has to be visible for the number to mean
# anything). docs/verification/m3-progress.md "打开性能".
add_executable(yamd_open_bench tools/bench/open.c)
target_link_libraries(yamd_open_bench PRIVATE yamd_shell)
yamd_set_warnings(yamd_open_bench)

# TC-LAY-013: what one scrolling frame costs, measured through the frame the
# application produces rather than on one layer of it (docs/verification/
# m3-progress.md "滚动帧时间").
add_executable(yamd_scroll_bench tools/bench/scroll.c)
target_link_libraries(yamd_scroll_bench PRIVATE yamd_shell)
yamd_set_warnings(yamd_scroll_bench)

add_executable(yamd_edit_bench tools/bench/edit.c)
target_link_libraries(yamd_edit_bench PRIVATE yamd_shell)
yamd_set_warnings(yamd_edit_bench)

# NFR-PERF-034: recovery snapshot serialization (UI thread) and the background
# writer's atomic write time.
add_executable(yamd_recovery_bench tools/bench/recovery.c)
target_link_libraries(yamd_recovery_bench PRIVATE yamd_core)
yamd_set_warnings(yamd_recovery_bench)

# NFR-PERF-033: large-document save UI-thread occupation and total time.
add_executable(yamd_save_bench tools/bench/save.c)
target_link_libraries(yamd_save_bench PRIVATE yamd_shell)
yamd_set_warnings(yamd_save_bench)

add_executable(yamd_export_bench tools/bench/export.c)
target_link_libraries(yamd_export_bench PRIVATE yamd_core)
yamd_set_warnings(yamd_export_bench)
add_executable(yamd_export_samples tools/verify/export_samples.c)
target_link_libraries(yamd_export_samples PRIVATE yamd_core)
yamd_set_warnings(yamd_export_samples)

# The M0 technical verification program (docs/06 §6.5.1, V1 to V10). It is a
# tool, not part of the product: it answers questions with measurements.
add_executable(yamd_verify tools/verify/verify.c)
target_link_libraries(yamd_verify PRIVATE yamd_core ${YAMD_CUI_TARGET})
yamd_set_warnings(yamd_verify)

# The measurement tools docs/05 §5.2.4 asks for: the external start-up timer
# and the platform memory counter.
add_executable(yamd_startup tools/startup/startup.c)
target_link_libraries(yamd_startup PRIVATE yamd_core ${YAMD_CUI_TARGET})
yamd_set_warnings(yamd_startup)

add_executable(yamd_measure tools/measure/measure.c)
target_link_libraries(yamd_measure PRIVATE yamd_core ${YAMD_CUI_TARGET})
yamd_set_warnings(yamd_measure)
if(WIN32)
    target_link_libraries(yamd_measure PRIVATE psapi)
endif()

# Which half of the OpenGL start-up path costs what (see the M0 report's
# note on NFR-PERF-001).
add_executable(yamd_gldiag tools/diag/gldiag.c)
target_link_libraries(yamd_gldiag PRIVATE yamd_core)
yamd_set_warnings(yamd_gldiag)
if(WIN32)
    target_link_libraries(yamd_gldiag PRIVATE opengl32 gdi32 user32)
endif()

# A probe for what a real hidden window does, step by step, for when a window
# case hangs (see tests/fixtures/fixture_window.h for the fixture it explains).
add_executable(yamd_windowprobe tools/diag/windowprobe.c)
target_link_libraries(yamd_windowprobe PRIVATE ${YAMD_CUI_TARGET})
yamd_set_warnings(yamd_windowprobe)

if(YAMD_BUILD_BENCH)
    add_executable(yamd_bench tools/bench/bench.c)
    target_link_libraries(yamd_bench PRIVATE yamd_core yamd_tool_gate)
    yamd_set_warnings(yamd_bench)
endif()

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------

if(YAMD_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

# ---------------------------------------------------------------------------
# Packaging (FR-SYS-004): 1.0 ships Linux .deb and .tar.gz (CPack TGZ/DEB).
# ---------------------------------------------------------------------------

include(GNUInstallDirs)
install(TARGETS yamd RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
# License, readme and third-party inventory ship with every install tree: CPack
# turns the Windows ZIP and the Linux deb / tar.gz into packages from this list,
# and MIT requires the copyright and license notice to travel with each copy.
install(FILES "${CMAKE_SOURCE_DIR}/LICENSE"
              "${CMAKE_SOURCE_DIR}/README.md"
              "${CMAKE_SOURCE_DIR}/third_party/THIRD_PARTY.md"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/doc/yamd")
if(NOT WIN32)
    # Desktop integration for the Linux deb / tar.gz packages (FR-SYS-004);
    # CPack's packaging prefix is /usr on Linux.
    install(FILES "${YAMD_ICON_PNG}"
            DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps"
            RENAME yamd.png)
    install(FILES "${CMAKE_SOURCE_DIR}/images/logo.svg"
            DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps"
            RENAME yamd.svg)
    install(FILES "${CMAKE_SOURCE_DIR}/packaging/linux/yamd.desktop"
            DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
endif()

set(CPACK_PACKAGE_NAME "YaMD")
set(CPACK_PACKAGE_VENDOR "YaMD")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "YaMD Markdown editor")
set(CPACK_PACKAGE_VERSION_MAJOR "${PROJECT_VERSION_MAJOR}")
set(CPACK_PACKAGE_VERSION_MINOR "${PROJECT_VERSION_MINOR}")
set(CPACK_PACKAGE_VERSION_PATCH "${PROJECT_VERSION_PATCH}")
set(CPACK_PACKAGE_FILE_NAME "yamd-${PROJECT_VERSION}-${CMAKE_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR}")
set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY OFF)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(CPACK_GENERATOR "TGZ;DEB")
    set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")
    set(CPACK_DEBIAN_PACKAGE_MAINTAINER "YaMD Contributors")
    set(CPACK_DEBIAN_PACKAGE_SECTION "editors")
    set(CPACK_DEBIAN_PACKAGE_PRIORITY "optional")
    set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
elseif(WIN32)
    set(CPACK_GENERATOR "ZIP")
else()
    set(CPACK_GENERATOR "TGZ")
endif()
include(CPack)
