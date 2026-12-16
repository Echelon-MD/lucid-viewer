# Lucid Viewer overlay: "zlib" is zlib-ng 2.3.3 in zlib compatible mode (ZLIB_COMPAT=ON).
# Same API and ABI as zlib, so libpng, LibRaw and the program use it unchanged; inflate (PNG loading) is about
# 2-3 times faster. CPU features (SSE2/SSSE3/SSE4.2/AVX2/AVX-512) are detected at run time, so it runs on every x64 PC.
# Source and SHA512 are the same as vcpkg's own zlib-ng port at commit 29718cfec805208b4e2d80ed91e681143b488dd7.
vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO zlib-ng/zlib-ng
    REF "2.3.3"
    SHA512 e2057c764f1d5aaee738edee7e977182c5b097e3c95489dcd8de813f237d92a05daaa86d68d44b331d9fec5d1802586a8f6cfb658ba849874aaa14e72a8107f5
    HEAD_REF develop
)

vcpkg_cmake_configure(
    SOURCE_PATH "${SOURCE_PATH}"
    OPTIONS
        -DZLIB_COMPAT=ON
        -DBUILD_TESTING=OFF
        -DWITH_NEW_STRATEGIES=ON
        -DWITH_NATIVE_INSTRUCTIONS=OFF
        -DWITH_RUNTIME_CPU_DETECTION=ON
    OPTIONS_RELEASE
        -DWITH_OPTIM=ON
    MAYBE_UNUSED_VARIABLES
        WITH_NEW_STRATEGIES
)
vcpkg_cmake_install()
vcpkg_copy_pdbs()

# Windows, dynamic: zlib.lib + zlib1.dll (as the original zlib build)
if(VCPKG_TARGET_IS_WINDOWS AND VCPKG_LIBRARY_LINKAGE STREQUAL "dynamic")
    if(NOT DEFINED VCPKG_BUILD_TYPE OR VCPKG_BUILD_TYPE STREQUAL "release")
        vcpkg_replace_string("${CURRENT_PACKAGES_DIR}/lib/pkgconfig/zlib.pc" " -lz" " -lzlib" IGNORE_UNCHANGED)
    endif()
    if(NOT DEFINED VCPKG_BUILD_TYPE OR VCPKG_BUILD_TYPE STREQUAL "debug")
        vcpkg_replace_string("${CURRENT_PACKAGES_DIR}/debug/lib/pkgconfig/zlib.pc" " -lz" " -lzlibd" IGNORE_UNCHANGED)
    endif()
endif()
vcpkg_fixup_pkgconfig()
vcpkg_cmake_config_fixup(CONFIG_PATH lib/cmake/ZLIB)

file(REMOVE_RECURSE "${CURRENT_PACKAGES_DIR}/debug/share" "${CURRENT_PACKAGES_DIR}/debug/include")
file(INSTALL "${CMAKE_CURRENT_LIST_DIR}/vcpkg-cmake-wrapper.cmake" DESTINATION "${CURRENT_PACKAGES_DIR}/share/${PORT}")
file(INSTALL "${CMAKE_CURRENT_LIST_DIR}/usage" DESTINATION "${CURRENT_PACKAGES_DIR}/share/${PORT}")
vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE.md")
