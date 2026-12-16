# Lucid Viewer: the image libraries (they read untrusted files, the main attack surface) are built from source with
# the security features of the compiler and linker:
#   /guard:cf     Control Flow Guard (indirect calls only to valid targets)
#   /GS           stack buffer overrun checks
#   /CETCOMPAT    compatible with the hardware shadow stack (Intel CET / AMD shadow stack)
#   /DYNAMICBASE /HIGHENTROPYVA /NXCOMPAT   ASLR with 64 bit entropy and DEP
set(VCPKG_TARGET_ARCHITECTURE x64)
set(VCPKG_CRT_LINKAGE dynamic)
set(VCPKG_LIBRARY_LINKAGE dynamic)
set(VCPKG_C_FLAGS "/guard:cf /GS")
set(VCPKG_CXX_FLAGS "/guard:cf /GS")
set(VCPKG_LINKER_FLAGS "/guard:cf /CETCOMPAT /DYNAMICBASE /HIGHENTROPYVA /NXCOMPAT")
