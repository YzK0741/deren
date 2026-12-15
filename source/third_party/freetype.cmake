# Vendored FreeType 2.13.3, the font engine behind the RmlUi overlay.
include_guard(GLOBAL)

# Upstream's cmake_minimum_required is patched in our copy of the tree, see
# source/third_party/freetype/CMakeLists.txt:118. Because that line now declares 3.10, the
# `CMAKE_POLICY_VERSION_MINIMUM 3.5` shim this file used to set is gone with it - and with it a
# root-scope variable that leaked into every subproject configured after this point.

# Scoped like rmlui.cmake: the CACHE options below have to reach the vendored tree, but nothing the
# vendored build defines is deren's business once add_subdirectory returns. Targets are global
# anyway, so the alias below still resolves at the end.
function(deren_vendor_freetype)
    # The library only: no harness. Optional codecs stay off so the vendored tree needs no
    # system zlib/libpng/bzip2/brotli/harfbuzz and no pkg-config probes.
    set(FT_DISABLE_ZLIB ON CACHE BOOL "Vendored FreeType: build without zlib." FORCE)
    set(FT_DISABLE_BZIP2 ON CACHE BOOL "Vendored FreeType: build without bzip2." FORCE)
    set(FT_DISABLE_PNG ON CACHE BOOL "Vendored FreeType: build without libpng." FORCE)
    set(FT_DISABLE_HARFBUZZ ON CACHE BOOL "Vendored FreeType: build without HarfBuzz." FORCE)
    set(FT_DISABLE_BROTLI ON CACHE BOOL "Vendored FreeType: build without Brotli." FORCE)
    # Debug builds keep the plain `freetype` name instead of upstream's `freetyped`.
    set(DISABLE_FORCE_DEBUG_POSTFIX ON)

    add_subdirectory(
        "${DEREN_REPO_ROOT}/source/third_party/freetype"
        "${CMAKE_BINARY_DIR}/third_party/freetype"
        EXCLUDE_FROM_ALL
        SYSTEM
    )
endfunction()

deren_vendor_freetype()

# Upstream only names the target Freetype::Freetype on install (EXPORT_NAME), while RmlUi's
# find_package(Freetype) path expects that exact name to exist when it links.
if(NOT TARGET Freetype::Freetype)
    add_library(Freetype::Freetype ALIAS freetype-interface)
endif()
