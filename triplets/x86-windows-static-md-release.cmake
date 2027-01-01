# Same as vcpkg's x86-windows-static-md, but skips the debug libraries.
# Only the GitHub build uses this. Local builds keep using x86-windows-static-md.
set(VCPKG_TARGET_ARCHITECTURE x86)
set(VCPKG_CRT_LINKAGE dynamic)
set(VCPKG_LIBRARY_LINKAGE static)
set(VCPKG_BUILD_TYPE release)
# test: pretend the compiler changed
