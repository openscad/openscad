#
# CMake build system for PythonSCAD
#
# Configuration variables
#   -DHEADLESS=<ON|OFF>
#   -DNULLGL=<ON|OFF>
#   -DEXPERIMENTAL=<ON|OFF>
#


cmake_minimum_required(VERSION 3.16)

# Let AUTOMOC and AUTOUIC process GENERATED files.
cmake_policy(SET CMP0071 NEW)
# FindOpenGL prefers GLVND by default when available.
cmake_policy(SET CMP0072 NEW)
#`target_link_libraries()` allows use with targets in other directories.
cmake_policy(SET CMP0079 NEW)
# Let parent project set child project options (used to skip python lookup from manifold & force TBB)
cmake_policy(SET CMP0079 NEW)
if(POLICY CMP0082) # Since CMake 3.14
  # Install rules from add_subdirectory() calls are interleaved with those in caller.
  cmake_policy(SET CMP0082 NEW)
endif()
if(POLICY CMP0167) # Since CMake 3.30
  # Use upstream's FindBoost.cmake to find Boost libraries.
  cmake_policy(SET CMP0167 NEW)
endif()
if(POLICY CMP0207) # Since CMake 4.3
  # Normalize paths to forward slashes before matching filters in
  # file(GET_RUNTIME_DEPENDENCIES) and install(RUNTIME_DEPENDENCY_SET).
  cmake_policy(SET CMP0207 NEW)
endif()

include("cmake/Modules/openscad_version.cmake")
configure_file(
  ${CMAKE_SOURCE_DIR}/src/version.cc.in
  ${CMAKE_BINARY_DIR}/version.cc
  @ONLY
)

option(INFO "Display build configuration info at end of cmake config" ON)
option(ENABLE_TESTS "Run testsuite after building." ON)
option(ENABLE_GUI_TESTS "Compile a special version of the PythonSCAD gui with feature for testing." OFF)
option(EXPERIMENTAL "Enable Experimental Features" ON)
option(USE_MANIFOLD_TRIANGULATOR "Use Manifold's triangulator instead of CGAL's" ON)
option(USE_MANIFOLD_MINKOWSKI "Use Manifold's Minkowski instead of CGAL's" OFF)
option(USE_BUILTIN_MANIFOLD "Use manifold from submodule" ON)
option(USE_BUILTIN_CLIPPER2 "Use Clipper2 from submodule" ON)
option(USE_POLYSET_FOR_CGAL "Force CGAL backend to use PolySetRenderer instead of CGALRenderer." OFF)
option(HEADLESS "Build without GUI frontend" OFF)
option(USE_QT6 "Build the GUI with Qt6" ON)
option(ENABLE_EGL "Enable EGL support if available" ON)
option(ENABLE_GLX "Enable GLX support if available" ON)
option(ENABLE_OSMESA "Enable OSMesa support if available" OFF)
option(NULLGL "Build without OpenGL, (implies HEADLESS=ON) " OFF)

set(DEFAULT_OFFSCREEN_CONTEXT "" CACHE STRING "Default offscreen OpenGL context provider (cgl, osmesa, egl, glx, wgl-old, nullgl)")
# For now, we'll default to whatever OpenCSG uses (>=1.6 -> GLAD, <1.6 -> GLEW)
option(USE_GLAD "Use GLAD. Mutually exclusive from USE_GLEW" OFF)
option(USE_GLEW "Use GLEW. Mutually exclusive from USE_GLAD" OFF)
option(IDPREFIX "Prefix CSG nodes with index # (debugging purposes only, will break node cache)" OFF)
option(PROFILE "Enable compiling with profiling / test coverage instrumentation" OFF)
option(MXECROSS "Enable setup for MXE cross platform build" OFF)
option(OFFLINE_DOCS "Download Documentation for offline usage" OFF)
option(USE_MIMALLOC "Use mimalloc as malloc replacement." ON)
option(USE_BUILTIN_OPENCSG "Use OpenCSG from submodule." OFF)
option(USE_CCACHE "Use ccache to speed up compilation." ON)

if(APPLE AND (CMAKE_SYSTEM_PROCESSOR MATCHES "^(arm64|aarch64)$" OR CMAKE_OSX_ARCHITECTURES MATCHES "(^|;)arm64($|;)"))
  set(USE_MIMALLOC OFF CACHE BOOL "Use mimalloc as malloc replacement." FORCE)
  message(STATUS "Disabling mimalloc for arm64 macOS target")
endif()

set(ENABLE_CAIRO "AUTO" CACHE STRING "Enable support for cairo vector graphics library")
set_property(CACHE ENABLE_CAIRO PROPERTY STRINGS "AUTO" "ON" "OFF")

set(ENABLE_SPNAV "AUTO" CACHE STRING "Enable support for libspnav input driver")
set_property(CACHE ENABLE_SPNAV PROPERTY STRINGS "AUTO" "ON" "OFF")

set(ENABLE_HIDAPI "AUTO" CACHE STRING "Enable support for HIDAPI input driver")
set_property(CACHE ENABLE_HIDAPI PROPERTY STRINGS "AUTO" "ON" "OFF")
option(ENABLE_CGAL "Enable CGAL." ON)
option(ENABLE_MANIFOLD "Enable Manifold." ON)
option(ENABLE_OCCT "Enable exact B-Rep geometry via OpenCASCADE (experimental)." OFF)
option(ALLOW_BUNDLED_HIDAPI "Allow usage of bundled HIDAPI library (Windows only)." OFF)
option(ENABLE_PYTHON "Enable experimental Python Interpreter" ON)
option(PYTHON_VERSION "Specify Exact Python Version" "")
option(ENABLE_LIBFIVE "Enable libfive Library" OFF)
option(ENABLE_CDR "Enable CorelDraw support" ON)
option(USE_BUILTIN_LIBFIVE "Use libfive from submodule." ON)
option(PORTABLE_BINARY "Build portable binary without -march=native (for distribution)" OFF)
option(BUILD_SHARED_LIBS "Build shared library" OFF)
include(CMakeDependentOption)
cmake_dependent_option(APPLE_UNIX "Build PythonSCAD in Unix mode in MacOS X instead of an Apple Bundle" OFF "APPLE" OFF)
cmake_dependent_option(ENABLE_QTDBUS "Enable DBus input driver for Qt." ON "NOT HEADLESS" OFF)
set(ENABLE_GAMEPAD "AUTO" CACHE STRING "Enable Qt5Gamepad input driver")
set_property(CACHE ENABLE_GAMEPAD PROPERTY STRINGS "AUTO" "ON" "OFF")
set(WASM_BUILD_TYPE "web" CACHE STRING
  "WebAssembly build type. Support web (builds an OpenSCAD module), node (standalone .js executable) or node-module (ES module for node)")

if (USE_QT6)
  # Minimum version required for PythonSCAD: macOS 15.0 (Sequoia).
  # Oldest OS still fully supported by Apple, Homebrew, and GitHub Actions.
  set(DEPLOYMENT_TARGET "15.0")
else()
  # Minimum version required for std::filesystem
  set(DEPLOYMENT_TARGET "10.15")
endif()

# Note: CMAKE_OSX_DEPLOYMENT_TARGET must be set before the project() invocation
set(CMAKE_OSX_DEPLOYMENT_TARGET ${DEPLOYMENT_TARGET} CACHE STRING "Minimum OS X deployment version")

# Default ON so later targets (OpenSCADPy, tests, …) appear in
# compile_commands.json. No FORCE: -DCMAKE_EXPORT_COMPILE_COMMANDS=OFF wins.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON CACHE BOOL
  "Generate compile_commands.json for clangd/clang-tidy")

project(OpenSCAD
  VERSION ${PROJECT_VERSION}
  DESCRIPTION "The Programmer's Solid 3D CAD Modeler"
  HOMEPAGE_URL "https://pythonscad.org/"
  LANGUAGES C CXX
)

# GNUInstallDirs must be done before BuildParameters
include(GNUInstallDirs)

# Use clang-tidy if run with -DCLANG_TIDY=1
set(CLANG_TIDY ${CLANG_TIDY} CACHE BOOL "Enable clang-tidy")
if(CLANG_TIDY)
  if(APPLE)
    # clang-tidy isn't directly available on Homebrew, but exists inside the llvm package
    set(CLANG_TIDY_HINTS "/opt/homebrew/opt/llvm/bin" "/usr/local/opt/llvm/bin")
  endif()
  find_program(CLANG_TIDY_EXE NAMES clang-tidy REQUIRED HINTS ${CLANG_TIDY_HINTS})
  message(STATUS "Found clang-tidy: ${CLANG_TIDY_EXE}")
  include("cmake/Modules/RegexUtils.cmake")
  escape_string_as_regex(regex "${CMAKE_SOURCE_DIR}/src/")
  # /src/ext/.clang-tidy disables all checks for that dir.  Copy into build dir to ignore generated sources.
  configure_file(${CMAKE_SOURCE_DIR}/src/ext/.clang-tidy ${CMAKE_BINARY_DIR} COPYONLY)
  # Regex hack below since negative lookahead is not supported (POSIX regex only)
  #  (?!ext/) becomes ([^e]...|e[^x]..|ex[^t].|ext[^/]|.{0,3}$)
  # CMAKE_CXX_CLANG_TIDY must be set before target is created (with add_executable())
  set(CMAKE_CXX_CLANG_TIDY "${CLANG_TIDY_EXE};--header-filter=${regex}([^e]...|e[^x]..|ex[^t].|ext[^/]|.{0,3}$)")
  #  append ";--fix" to arguments above to apply automatic fix (if the given checks support it)
endif(CLANG_TIDY)

add_executable(OpenSCADExe src/main_wrapper.cc)
if (APPLE)
  set_target_properties(OpenSCADExe PROPERTIES
      OUTPUT_NAME "PythonSCAD"
  )
else()
  set_target_properties(OpenSCADExe PROPERTIES
      OUTPUT_NAME "pythonscad"
  )
endif()

add_library(OpenSCADLibInternal STATIC)
target_link_libraries(OpenSCADExe PUBLIC OpenSCADLibInternal)
set_target_properties(OpenSCADLibInternal PROPERTIES
    OUTPUT_NAME "OpenSCADLibInternal" # results in `libopenscadinternal`
)

add_library(svg STATIC)
# Disable floating-point contraction (fusing a*b+c into a single fma) for the SVG code.
# arm64 has FMA in its baseline ISA and Clang fuses by default; the x86-64 baseline has no
# FMA instruction, so the same expressions round at every step. path::arc_to() feeds its
# results into a ceil() that picks the arc's segment count, so a sub-ulp difference there
# changes the number of segments and hence every emitted coordinate.
# See https://github.com/openscad/openscad/issues/6161.
if(NOT MSVC)
  target_compile_options(svg PRIVATE -ffp-contract=off)
endif()
target_link_libraries(OpenSCADExe PUBLIC svg)
# TODO: https://github.com/openscad/openscad/issues/6369 - Update includes so we don't need this, which also prevents trivially including other parts of OpenSCAD.
target_include_directories(svg PUBLIC
  "src"
)
target_sources(svg PRIVATE
  src/libsvg/circle.cc
  src/libsvg/data.cc
  src/libsvg/ellipse.cc
  src/libsvg/group.cc
  src/libsvg/libsvg.cc
  src/libsvg/line.cc
  src/libsvg/path.cc
  src/libsvg/polygon.cc
  src/libsvg/polyline.cc
  src/libsvg/rect.cc
  src/libsvg/shape.cc
  src/libsvg/svgpage.cc
  src/libsvg/text.cc
  src/libsvg/transformation.cc
  src/libsvg/tspan.cc
  src/libsvg/use.cc
  src/libsvg/util.cc
)

if (MINGW)
  # Add big-obj support for all MinGW builds (not just Debug) to handle
  # template-heavy files like cgalutils.cc that exceed COFF section limits
  target_compile_options(OpenSCADLibInternal PRIVATE -Wa,-mbig-obj)

  # Configure Debug flags (MinGW) to keep rich symbols and avoid PE/COFF
  # RIP-relative relocation overflows in large template-heavy builds.
  if (CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(OpenSCADLibInternal PRIVATE
      $<$<CONFIG:Debug>:
        -O0;                      # No optimisation → preserves locals
        -g2;                      # Full debug info (types/locals)
        -gsplit-dwarf;            # Put most DWARF in .dwo side files
        -fno-omit-frame-pointer;  # Better backtraces
        -fdebug-types-section;    # GCC-only: deduplicate type info
        -Wa,-mbig-obj;            # COFF bigobj (many sections) on MinGW
        -ffunction-sections;      # One function per section (enables GC)
        -fdata-sections;          # One data per section (enables GC)
      >
    )
    target_link_options(OpenSCADLibInternal PRIVATE
      $<$<CONFIG:Debug>:
        -Wl,--gc-sections;        # Linker: drop unused sections
      >
    )
    # Unsure if it helps to double this
    target_link_options(OpenSCADExe PRIVATE
      $<$<CONFIG:Debug>:
        -Wl,--gc-sections;        # Linker: drop unused sections
      >
    )
    # Unsure if it helps to triple this
    target_link_options(svg PRIVATE
      $<$<CONFIG:Debug>:
        -Wl,--gc-sections;        # Linker: drop unused sections
      >
    )
  elseif (CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    include(CheckCXXCompilerFlag)
    check_cxx_compiler_flag("-gz=zlib" HAS_GZ_ZLIB)

    target_compile_options(OpenSCADLibInternal PRIVATE
      $<$<CONFIG:Debug>:
        -O0;                      # No optimisation → preserves locals
        -g2;                      # Full debug info (types/locals)
        -fstandalone-debug;       # Emit complete type info for headers/templates
        -fno-omit-frame-pointer;  # Better backtraces
        -gsplit-dwarf;            # Put most DWARF in .dwo side files
        -Wa,-mbig-obj;            # COFF bigobj (many sections) on MinGW
        $<$<BOOL:${HAS_GZ_ZLIB}>:
          -gz=zlib>;              # Compress debug sections (zlib)
        -ffunction-sections;      # One function per section (enables GC)
        -fdata-sections;          # One data per section (enables GC)
      >
    )
    target_link_options(OpenSCADLibInternal PRIVATE
      $<$<CONFIG:Debug>:
        -Wl,--gc-sections;        # Linker: drop unused sections
        -Wl,--icf=all;            # ICF: fold identical code/data (effective with lld)
        -fuse-ld=lld;             # Use LLVM lld (robust with huge C++/COFF debug)
      >
    )
    # Unsure if it helps to double this
    target_link_options(OpenSCADExe PRIVATE
      $<$<CONFIG:Debug>:
        -Wl,--gc-sections;        # Linker: drop unused sections
        -Wl,--icf=all;            # ICF: fold identical code/data (effective with lld)
        -fuse-ld=lld;             # Use LLVM lld (robust with huge C++/COFF debug)
      >
    )
    # Unsure if it helps to triple this
    target_link_options(svg PRIVATE
      $<$<CONFIG:Debug>:
        -Wl,--gc-sections;        # Linker: drop unused sections
        -Wl,--icf=all;            # ICF: fold identical code/data (effective with lld)
        -fuse-ld=lld;             # Use LLVM lld (robust with huge C++/COFF debug)
      >
    )
  endif()
  if (NOT MXECROSS)
    target_compile_definitions(OpenSCADLibInternal PRIVATE QSCINTILLA_DLL)
  endif()
endif()

set(CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/submodules/sanitizers-cmake/cmake" ${CMAKE_MODULE_PATH})
find_package(Sanitizers)

# Strict c++17, e.g. no GNU extensions
if (MSVC) # For MSVC, errors show up when using c++ 17 for build.
  set_target_properties(OpenSCADLibInternal svg OpenSCADExe PROPERTIES
    CXX_STANDARD 20
  )
else()
  set_target_properties(OpenSCADLibInternal svg OpenSCADExe PROPERTIES
    CXX_STANDARD 17
  )
endif()
set_target_properties(OpenSCADLibInternal svg OpenSCADExe PROPERTIES
  # Output compilation database (compile_commands.json), so we can e.g. run clang-tidy or other tools separately
  EXPORT_COMPILE_COMMANDS ON
  LINKER_LANGUAGE CXX
  CXX_EXTENSIONS OFF
  CXX_STANDARD_REQUIRED ON
)

# Verbose link step
if(("${CMAKE_CXX_COMPILER_FRONTEND_VARIANT}" STREQUAL "GNU") OR
   ("${CMAKE_CXX_COMPILER_ID}" MATCHES "AppleClang|Clang|GNU"))
  target_link_options(svg BEFORE PUBLIC "-v")
  target_link_options(OpenSCADLibInternal BEFORE PUBLIC "-v")
  target_link_options(OpenSCADExe BEFORE PUBLIC "-v")
endif()

set(SUFFIX "" CACHE STRING "Installation suffix for binary (e.g. 'nightly')")
set(STACKSIZE 8388608 CACHE STRING "Stack size (default is 8MB)")

if(PROFILE)
  SET(GCC_COVERAGE_COMPILE_FLAGS "-g -O0 --coverage -fprofile-arcs -ftest-coverage -fprofile-dir=.gcov")
  SET(GCC_COVERAGE_LINK_FLAGS    "--coverage")
  # TODO use more specific commands "target_compile_options" etc. to avoid potentially affecting submodules?
  SET(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} ${GCC_COVERAGE_COMPILE_FLAGS}")
  SET(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} ${GCC_COVERAGE_COMPILE_FLAGS}")
  SET(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} ${GCC_COVERAGE_LINK_FLAGS}")
endif()

if (CMAKE_SYSTEM_NAME STREQUAL Emscripten)
  set(Boost_USE_STATIC_LIBS ON CACHE BOOL "" FORCE)
  set(Boost_USE_STATIC_RUNTIME ON CACHE BOOL "" FORCE)
  set(ENABLE_CAIRO OFF CACHE BOOL "" FORCE)
  set(MANIFOLD_PAR OFF CACHE BOOL "" FORCE)
  set(USE_MANIFOLD_MINKOWSKI ON CACHE BOOL "" FORCE)
  set(NULLGL ON CACHE BOOL "" FORCE)
  set(USE_MIMALLOC OFF CACHE BOOL "" FORCE)
  set(ENABLE_LIBFIVE OFF CACHE BOOL "" FORCE)
  set(ENV{PKG_CONFIG_PATH} "/emsdk/upstream/emscripten/cache/sysroot/lib/pkgconfig")

  # CPython compiled for wasm32-emscripten (see docker/wasm/sysroot.dockerfile)
  set(CPYTHON_WASM_PREFIX "/cpython-wasm" CACHE PATH "CPython compiled for wasm32-emscripten")
  set(CPYTHON_WASM_PYVER "3.14" CACHE STRING "Python version in CPYTHON_WASM_PREFIX")
  set(CMAKE_POSITION_INDEPENDENT_CODE ON)
  target_compile_definitions(OpenSCADLibInternal PUBLIC CGAL_DISABLE_ROUNDING_MATH_CHECK)
  target_link_libraries(OpenSCADLibInternal PUBLIC /emsdk/upstream/emscripten/cache/sysroot/lib/libz.a)

  # https://emscripten.org/docs/tools_reference/emcc.html
  # https://emscripten.org/docs/tools_reference/settings_reference.html
  target_compile_options(OpenSCADLibInternal PUBLIC -fexceptions -fPIC)
  # Both svg and OpenSCADLibInternal were created before
  # CMAKE_POSITION_INDEPENDENT_CODE is set above, so neither inherits PIC from
  # it. OpenSCADLibInternal gets -fPIC from the explicit option on the line
  # above; svg had no such line, so under the web build's -sMAIN_MODULE=2 (a PIC
  # main module) its non-PIC exception relocations fail to link. Give svg the
  # same flags explicitly.
  target_compile_options(svg PUBLIC -fexceptions -fPIC)
  target_link_options(OpenSCADExe PUBLIC
    -fexceptions
    -sALLOW_MEMORY_GROWTH=1
    -sDISABLE_EXCEPTION_CATCHING=0
    -sEXIT_RUNTIME=1
    "-sEXPORTED_RUNTIME_METHODS=['ENV','ERRNO_CODES','FS','PATH','callMain','ccall','cwrap']"
    "-sEXPORTED_FUNCTIONS=['_EmsInitPython','_EmsEvaluatePython','_EmsFinishPython','_malloc','_free','_main']"
    -sSTACK_SIZE=${STACKSIZE}
    -sINITIAL_MEMORY=134217728
    -sMAXIMUM_MEMORY=4GB

    # -g produces DWARF debug info, which is quite large and may need debugger extensions.
    # Alternatively, can pass -gsource-map -sLOAD_SOURCE_MAP but then variable debugging isn't possible
    $<$<CONFIG:Debug>:-g -O0>
  )
  if (WASM_BUILD_TYPE STREQUAL "web")
    target_link_options(OpenSCADExe PUBLIC
      -sENVIRONMENT=web,worker
      -sABORT_ON_WASM_EXCEPTIONS
      -sEXPORT_ES6=1
      -sEXPORT_NAME=OpenSCAD
      -sMODULARIZE=1
      -sINVOKE_RUN=0
      # CPython 3.14 promising-main needs resolveGlobalSymbol from libdylink.js
      # (included when MAIN_MODULE is set). Required for Chromium; Firefox skips
      # the WebAssembly.promising code path.
      -sMAIN_MODULE=2
      "-sDEFAULT_LIBRARY_FUNCS_TO_INCLUDE=['emscripten_exit_with_live_runtime']"
    )
  elseif (WASM_BUILD_TYPE STREQUAL "node")
    # Node build uses NODERAWFS (real filesystem); CPython found at its build prefix /cpython-wasm
    target_compile_definitions(OpenSCADLibInternal PUBLIC WASM_NODE_BUILD)
    set(WASM_NODE_PRE_JS "${CMAKE_CURRENT_BINARY_DIR}/node_catch_exit.js")
    file(WRITE "${WASM_NODE_PRE_JS}" "
if (typeof process !== 'undefined' && process.on) {
  process.on('uncaughtException', (err) => {
    if (err && err.name === 'ExitStatus') {
      process.exit(err.status ?? 0);
      return;
    }
    throw err;
  });
}
")
    set(WASM_NODE_POST_JS "${CMAKE_CURRENT_BINARY_DIR}/node_noderawfs_fstat.js")
    file(WRITE "${WASM_NODE_POST_JS}" "
{
  const nodeFs = typeof require === 'function' ? require('fs') : null;
  const originalFstat = FS.fstat;
  FS.fstat = (fd) => {
    const stream = FS.getStreamChecked(fd);
    const nfd = stream && (stream.nfd ?? fd);
    if (stream && !stream.node && typeof nfd !== 'undefined' && nodeFs) {
      const stat = nodeFs.fstatSync(nfd);
      const blksize = stat.blksize || 4096;
      if (typeof NODEFS !== 'undefined' && NODEFS.isWindows) {
        stat.mode |= (stat.mode & 292) >> 2;
      }
      return {
        dev: stat.dev,
        ino: stat.ino,
        mode: stat.mode,
        nlink: stat.nlink,
        uid: stat.uid,
        gid: stat.gid,
        rdev: stat.rdev,
        size: stat.size,
        atime: stat.atime,
        mtime: stat.mtime,
        ctime: stat.ctime,
        blksize,
        blocks: stat.blocks || Math.ceil(stat.size / blksize)
      };
    }
    return originalFstat(fd);
  };
}
")
    target_link_options(OpenSCADExe PUBLIC
      -sENVIRONMENT=node,worker
      -sNODERAWFS
      "SHELL:--pre-js ${WASM_NODE_PRE_JS}"
      "SHELL:--post-js ${WASM_NODE_POST_JS}"

      # SINGLE_FILE disabled: Emscripten 6.0 embed can produce invalid JS for large builds.
    )

    # Ensure the resulting .js file is executable on Unix:
    file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/prepend_node_shebang.cmake "
      file(READ \"\${FILE}\" CONTENT)
      file(WRITE \"\${FILE}\" \"#!/usr/bin/env node\n\${CONTENT}\")
      if(CMAKE_HOST_UNIX)
        execute_process(COMMAND chmod +x \"\${FILE}\")
      endif()
    ")
    add_custom_command(
      POST_BUILD TARGET OpenSCADExe
      COMMAND ${CMAKE_COMMAND} "-DFILE=$<TARGET_FILE:OpenSCADExe>" -P "${CMAKE_CURRENT_BINARY_DIR}/prepend_node_shebang.cmake"
    )
  elseif (WASM_BUILD_TYPE STREQUAL "node-module")
    target_link_options(OpenSCADExe PUBLIC
      -sENVIRONMENT=node,worker
      -sEXPORT_ES6=1
      -sEXPORT_NAME=OpenSCAD
      -sMODULARIZE=1
      -sNODERAWFS

      # Single .js (more elegant for CLI release) is larger than separate .js & .wasm (preferred for web)
      $<$<CONFIG:Release>:-sSINGLE_FILE>

      # Alternatively to single-file mode, code caching could make repeated runs faster:
      # -sNODE_CODE_CACHING -sWASM_ASYNC_COMPILATION=0
    )
  else()
    message(FATAL_ERROR "Invalid WASM_BUILD_TYPE: ${WASM_BUILD_TYPE} (allowed: node, node-module, web)")
  endif()
endif()

if(NULLGL)
  set(HEADLESS ON CACHE BOOL "" FORCE)
endif()
if(EXPERIMENTAL)
  target_compile_definitions(OpenSCADLibInternal PUBLIC ENABLE_EXPERIMENTAL)
endif()
if(IDPREFIX)
  target_compile_definitions(OpenSCADLibInternal PUBLIC IDPREFIX)
endif()

if (NOT "${SUFFIX}" STREQUAL "")
  set(SUFFIX_WITH_DASH "-${SUFFIX}")
  target_compile_definitions(OpenSCADLibInternal PUBLIC OPENSCAD_SUFFIX="${SUFFIX_WITH_DASH}")
else()
  set(SUFFIX_WITH_DASH "")
endif()

if (APPLE)
  set(EXECUTABLE_NAME PythonSCAD${SUFFIX_WITH_DASH})
else()
  set(EXECUTABLE_NAME pythonscad${SUFFIX_WITH_DASH})
endif()
set(PYTHON_EXECUTABLE_NAME pythonscad-python${SUFFIX_WITH_DASH})

if (MXECROSS OR WIN32)
  add_subdirectory(winconsole)
  set_property(TARGET OpenSCADExe PROPERTY WIN32_EXECUTABLE ON)
endif()

set(OPENSCAD_LIB_OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/objects")
file(MAKE_DIRECTORY ${OPENSCAD_LIB_OUTPUT_DIR})

# Report the build type. Multi-config generators (e.g. Visual Studio) choose it at build time.
get_property(OPENSCAD_MULTI_CONFIG GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(OPENSCAD_MULTI_CONFIG)
  message(STATUS "Build type: chosen at build time (${CMAKE_CONFIGURATION_TYPES})")
elseif(CMAKE_BUILD_TYPE)
  message(STATUS "Build type: ${CMAKE_BUILD_TYPE}")
else()
  message(STATUS "Build type: none, so the build is not optimized. "
                 "Use -DCMAKE_BUILD_TYPE=RelWithDebInfo (or Release, Debug) to choose one.")
endif()

target_compile_options(OpenSCADLibInternal PUBLIC "$<$<CONFIG:DEBUG>:-DDEBUG>")
target_compile_options(OpenSCADExe PUBLIC "$<$<CONFIG:DEBUG>:-DDEBUG>")
target_compile_options(svg PUBLIC "$<$<CONFIG:DEBUG>:-DDEBUG>")

target_compile_definitions(OpenSCADLibInternal PUBLIC
  _REENTRANT
  UNICODE
  _UNICODE
  _USE_MATH_DEFINES)

if("${CMAKE_CXX_COMPILER_ID}" STREQUAL "GNU")
  set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -frounding-math")
  if (WIN32) # gcc bug spams warnings, See issue #2771
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wno-attributes")
  endif()
endif()

find_package(PkgConfig)

add_subdirectory(submodules)

# The submodules will set up mimalloc if needed, and we need to defer any
# target_link_libraries() calls until after that.

macro(find_graphics)
  # NULLGL - Allow us to build without OpenGL(TM). run 'cmake .. -DNULLGL=1'
  # Most tests will fail, but it can be used for testing/experiments
  if(NULLGL)
    target_compile_definitions(OpenSCADLibInternal PUBLIC NULLGL)
  else()

    set(OPENSCAD_UNITY_BUILD ${CMAKE_UNITY_BUILD})
    set(CMAKE_UNITY_BUILD OFF)
    if(APPLE AND ENABLE_OSMESA)
      set(USE_BUILTIN_OPENCSG ON)
    endif()
    if(NOT USE_BUILTIN_OPENCSG)
      find_package(OpenCSG REQUIRED QUIET)
      target_link_libraries(OpenSCADLibInternal PUBLIC ${OPENCSG_LIBRARY})
      message(STATUS "OpenCSG: ${OPENCSG_VERSION_STRING}")
      if(MSVC)
        find_path(OPENCSG_INCLUDE_DIRS opencsg/opencsg.h)
        target_include_directories(OpenSCADLibInternal SYSTEM PUBLIC "${OPENCSG_INCLUDE_DIRS}/opencsg")
      else()
        find_path(OPENCSG_INCLUDE_DIRS opencsg.h)
        target_include_directories(OpenSCADLibInternal SYSTEM PUBLIC ${OPENCSG_INCLUDE_DIRS})
      endif()
    else()
      include("submodules/CMakeLists-OpenCSG.txt")
      target_link_libraries(OpenSCADLibInternal PUBLIC OpenCSG)
      message(STATUS "OpenCSG submodule: ${OPENCSG_VERSION_STRING}")
    endif(NOT USE_BUILTIN_OPENCSG)
    set(CMAKE_UNITY_BUILD ${OPENSCAD_UNITY_BUILD})

    target_compile_definitions(OpenSCADLibInternal PUBLIC ENABLE_OPENCSG)

    if (${OPENCSG_VERSION_STRING} VERSION_LESS "1.6.0")
      set(OPENCSG_GLEW ON)
      target_compile_definitions(OpenSCADLibInternal PUBLIC OPENCSG_GLEW)
    endif()

    if (NOT USE_GLAD AND NOT USE_GLEW)
      if (OPENCSG_GLEW)
        set(USE_GLEW ON)
        set(WRANGLER "glew")
      else()
	set(USE_GLAD ON)
        set(WRANGLER "GLAD")
      endif()
      message(STATUS "USE_GLAD/USE_GLEW not specified: Defaulting to ${WRANGLER}")
    endif()

    if (USE_GLEW OR OPENCSG_GLEW)
      find_package(GLEW REQUIRED)
      message(STATUS "GLEW: ${GLEW_VERSION}")
      target_link_libraries(OpenSCADLibInternal PUBLIC GLEW::glew)
      set(GLEW_SOURCES src/glview/glew-utils.cc)
    endif()

    find_package(OpenGL QUIET REQUIRED OpenGL)
    target_link_libraries(OpenSCADLibInternal PUBLIC ${OPENGL_LIBRARIES})
    message(STATUS "OpenGL: ${OPENGL_LIBRARIES}")
  endif()
endmacro(find_graphics)

if (MSVC)
  # Flex lexer options
  set(WINCOMPAT "--wincompat --nounistd")
  target_compile_definitions(OpenSCADLibInternal PUBLIC _USE_MATH_DEFINES)
  target_compile_definitions(OpenSCADLibInternal PUBLIC NOMINMAX)

  # Our code is compatible with both V3 and V5, so for now, we accept any version.
  find_package(Eigen3 REQUIRED QUIET)
  target_link_libraries(OpenSCADLibInternal PUBLIC Eigen3::Eigen)
  target_link_libraries(svg PUBLIC Eigen3::Eigen)
  message(STATUS "Eigen: ${Eigen3_VERSION}")

  set(Boost_USE_STATIC_LIBS TRUE)
  find_package(Boost 1.70 REQUIRED COMPONENTS regex program_options)
  message(STATUS "Boost: ${Boost_VERSION}")
  target_compile_definitions(OpenSCADLibInternal PRIVATE BOOST_DLL_USE_STD_FS)
  target_link_libraries(OpenSCADLibInternal PUBLIC Boost::headers Boost::regex Boost::program_options)
  target_link_libraries(svg PUBLIC Boost::headers)

  find_package(harfbuzz CONFIG REQUIRED)
  find_path(HARFBUZZ_INCLUDE_DIRS harfbuzz)
  target_include_directories(OpenSCADLibInternal SYSTEM PUBLIC ${HARFBUZZ_INCLUDE_DIRS}/harfbuzz)
  target_link_libraries(OpenSCADLibInternal PUBLIC harfbuzz::harfbuzz)

  find_package(Fontconfig)
  target_link_libraries(OpenSCADLibInternal PUBLIC Fontconfig::Fontconfig)

  pkg_check_modules(GLIB2 REQUIRED IMPORTED_TARGET glib-2.0)
  target_link_libraries(OpenSCADLibInternal PUBLIC PkgConfig::GLIB2)

  find_package(double-conversion CONFIG REQUIRED)
  target_link_libraries(OpenSCADLibInternal PUBLIC double-conversion::double-conversion)

  find_library(GETTEXT_LIBRARY intl)
  target_link_libraries(OpenSCADLibInternal PUBLIC ${GETTEXT_LIBRARY})

  # call before setting local CMAKE_MODULE_PATH so we use VCPKG version of FindGLEW
  find_graphics()

  # needed for QtQScintilla, maybe others
  set(CMAKE_MODULE_PATH ${CMAKE_MODULE_PATH} "${CMAKE_SOURCE_DIR}/cmake/Modules")
else()
  set(CMAKE_MODULE_PATH ${CMAKE_MODULE_PATH} "${CMAKE_SOURCE_DIR}/cmake/Modules")
  if(MXECROSS)
    set(CMAKE_MODULE_PATH ${CMAKE_MODULE_PATH} "${CMAKE_SOURCE_DIR}/cmake/Modules/MXE")
  endif()

  if(NOT "$ENV{OPENSCAD_LIBRARIES}" STREQUAL "")
    list(APPEND CMAKE_PREFIX_PATH "$ENV{OPENSCAD_LIBRARIES}")
    if(APPLE)
      list(APPEND CMAKE_IGNORE_PREFIX_PATH "/opt/homebrew") # Homebrew Apple Silicon
      list(APPEND CMAKE_IGNORE_PREFIX_PATH "/usr/local")    # Homebrew Intel
    endif()
  endif()

  # Our code is compatible with both V3 and V5, so for now, we accept any version.
  find_package(Eigen3 REQUIRED QUIET)
  target_link_libraries(OpenSCADLibInternal PUBLIC Eigen3::Eigen)
  target_link_libraries(svg PUBLIC Eigen3::Eigen)
  message(STATUS "Eigen: ${Eigen3_VERSION}")

  find_package(Boost 1.70 REQUIRED QUIET COMPONENTS regex program_options)
  message(STATUS "Boost: ${Boost_VERSION}")
  target_compile_definitions(OpenSCADLibInternal PRIVATE BOOST_DLL_USE_STD_FS)
  target_link_libraries(OpenSCADLibInternal PUBLIC Boost::headers Boost::regex Boost::program_options)
  target_link_libraries(svg PUBLIC Boost::headers)

  find_package(HarfBuzz 0.9.19 REQUIRED)
  message(STATUS "Harfbuzz: ${HARFBUZZ_VERSION}")
  target_include_directories(OpenSCADLibInternal SYSTEM PUBLIC ${HARFBUZZ_INCLUDE_DIRS})
  target_link_libraries(OpenSCADLibInternal PUBLIC ${HARFBUZZ_LIBRARIES})

  find_package(FontConfig 2.8.0 REQUIRED)
  message(STATUS "Fontconfig: ${FONTCONFIG_VERSION}")
  target_include_directories(OpenSCADLibInternal SYSTEM PUBLIC ${FONTCONFIG_INCLUDE_DIR})
  target_link_libraries(OpenSCADLibInternal PUBLIC ${FONTCONFIG_LIBRARIES})

  find_package(GLIB2 2.26 REQUIRED)
  message(STATUS "Glib: ${GLIB2_VERSION}")
  target_include_directories(OpenSCADLibInternal SYSTEM PUBLIC ${GLIB2_INCLUDE_DIRS})
  target_link_libraries(OpenSCADLibInternal PUBLIC ${GLIB2_LIBRARIES})

  find_package(DoubleConversion REQUIRED QUIET)
  target_link_libraries(OpenSCADLibInternal PUBLIC ${DoubleConversion_LIBRARIES})

  find_graphics()
endif()

if(USE_GLAD)
  target_link_libraries(OpenSCADLibInternal PUBLIC ${CMAKE_DL_LIBS})
endif()

if (("${Boost_VERSION}" VERSION_GREATER "1.72") AND ("${Boost_VERSION}" VERSION_LESS "1.76"))
  # Avoid warning messages from boost which are also caused by boost's code.
  #   https://github.com/boostorg/property_tree/issues/51
  target_compile_definitions(OpenSCADLibInternal PUBLIC BOOST_BIND_GLOBAL_PLACEHOLDERS)
endif()

if(ENABLE_CGAL)
  # Note: Saving CMAKE_MODULE_PATH as CGAL will overwrite it.
  # Reconsider this after CGAL 5.4: https://github.com/CGAL/cgal/pull/6029
  set(OPENSCAD_ORIGINAL_CMAKE_MODULE_PATH ${CMAKE_MODULE_PATH})
  set(CGAL_DO_NOT_WARN_ABOUT_CMAKE_BUILD_TYPE TRUE)
  # Some older versions do not match with CGAL 5.0 REQUIRED, so we check after.
  find_package(CGAL REQUIRED COMPONENTS Core)
  if (${CGAL_MAJOR_VERSION} LESS 5)
    message(FATAL_ERROR "CGAL: ${CGAL_MAJOR_VERSION}.${CGAL_MINOR_VERSION}.${CGAL_BUGFIX_VERSION} less than required minimum version 5.0")
  endif()
  message(STATUS "CGAL: ${CGAL_MAJOR_VERSION}.${CGAL_MINOR_VERSION}.${CGAL_BUGFIX_VERSION}")
  target_compile_definitions(OpenSCADLibInternal PUBLIC ENABLE_CGAL)
  # The macro `CGAL_DEBUG` allows to force CGAL assertions, even if `NDEBUG` is defined,
  # Enabling CGAL assertions is necessary for us to catch them before they cause a crash
  # on bad geometry input.
  target_compile_definitions(OpenSCADLibInternal PUBLIC CGAL_DEBUG)
  target_compile_definitions(OpenSCADLibInternal PUBLIC CGAL_USE_GMPXX)
  if(TARGET CGAL::CGAL)
    target_link_libraries(OpenSCADLibInternal PUBLIC CGAL::CGAL CGAL::CGAL_Core)
    message(STATUS "CGAL: Using target CGAL::CGAL CGAL::CGAL_Core")
  else()
    target_link_libraries(OpenSCADLibInternal PUBLIC ${CGAL_LIBRARY} ${GMP_LIBRARIES} ${MPFR_LIBRARIES})
  endif()
  # revert any changes to module path from CGAL_Macros.cmake; see note above
  # Commented out code should work in CGAL>= 5.4
  #if (CGAL_MODULE_PATH_IS_SET)
  #  set(CMAKE_MODULE_PATH ${OPENSCAD_ORIGINAL_CMAKE_MODULE_PATH})
  #endif()
  set(CMAKE_MODULE_PATH ${OPENSCAD_ORIGINAL_CMAKE_MODULE_PATH})
else()
  message(WARNING "\n"
	  "*** Configuration with ENABLE_CGAL=OFF ***\n"
          "This settings is currently only meant for developement purposes.\n"
	  "Please do not disabled CGAL for any normal builds as this will "
          "disable a couple of features that are normally expected to be "
          "available even with the Manifold geometry engine is the default "
	  "(e.g. Minkowski).")
endif(ENABLE_CGAL)

find_package(LibZip REQUIRED)
message(STATUS "libzip: ${LIBZIP_VERSION}")
target_include_directories(OpenSCADLibInternal SYSTEM PUBLIC ${LIBZIP_INCLUDE_DIR_ZIP} ${LIBZIP_INCLUDE_DIR_ZIPCONF})
target_link_libraries(OpenSCADLibInternal PUBLIC ${LIBZIP_LIBRARY})
target_compile_definitions(OpenSCADLibInternal PUBLIC ENABLE_LIBZIP)

find_package(Freetype 2.4.9 REQUIRED)
message(STATUS "Freetype: ${FREETYPE_VERSION_STRING}")
target_include_directories(OpenSCADLibInternal SYSTEM PUBLIC ${FREETYPE_INCLUDE_DIRS})
target_link_libraries(OpenSCADLibInternal PUBLIC ${FREETYPE_LIBRARIES})

find_package(LibXml2 2.9 REQUIRED)
message(STATUS "LibXml2: ${LIBXML2_VERSION_STRING}")
target_link_libraries(OpenSCADLibInternal PUBLIC LibXml2::LibXml2)

configure_file(
  "${CMAKE_CURRENT_SOURCE_DIR}/src/executable.h.in"
  "${CMAKE_CURRENT_BINARY_DIR}/executable.h"
)

target_link_libraries(svg PUBLIC LibXml2::LibXml2)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Emscripten")
  find_package(OpenSSL REQUIRED)
  message(STATUS "OpenSSL: ${OPENSSL_VERSION}")
  target_link_libraries(OpenSCADLibInternal PUBLIC OpenSSL::SSL OpenSSL::Crypto)
  if(WIN32)
    target_link_libraries(OpenSCADLibInternal PUBLIC crypt32 ws2_32)
  endif()
endif()

if(ENABLE_PYTHON)
  SET(PYTHON_SOURCES
    src/python/pyopenscad.cc
    src/python/pymodulecleanup.cc
    src/python/pydata.cc
    src/python/pymod.cc
    src/python/pyfunctions.cc
    src/python/py_math.cc
    src/python/py_primitives.cc
    src/python/py_transform.cc
    src/python/py_extrude.cc
    src/python/py_csg.cc
    src/python/py_analysis.cc
    src/python/py_drc.cc
    src/python/py_ops.cc
    src/python/py_io.cc
    src/python/pywidget_bridge.cc
    src/python/pyconversion.cc
    src/python/python_runtime.cc
    src/geometry/patch.cc
  src/geometry/select_check.cc
    src/core/node_clone.cc
    src/core/PullNode.cc
    src/core/WrapNode.cc
    src/core/SheetNode.cc
    src/core/PatchNode.cc
    src/core/DebugNode.cc
    src/core/RepairNode.cc
    src/core/CheckNode.cc
    src/core/OversampleNode.cc
)
  if(ENABLE_LIBFIVE)
    list(APPEND PYTHON_SOURCES
      src/python/FrepNode.cc
      src/python/MeshSdf.cc)
  endif()
  add_library(OpenSCADPy ${PYTHON_SOURCES} )
  # _USE_MATH_DEFINES must be defined before cmath is included for M_PI on Windows
  target_compile_definitions(OpenSCADPy PRIVATE _USE_MATH_DEFINES)
  if (CMAKE_SYSTEM_NAME STREQUAL Emscripten AND WASM_BUILD_TYPE STREQUAL "node")
    target_compile_definitions(OpenSCADPy PRIVATE WASM_NODE_BUILD)
  endif()
  if(ENABLE_LIBFIVE)
    target_compile_definitions(OpenSCADLibInternal PRIVATE ENABLE_LIBFIVE)
    target_compile_definitions(OpenSCADPy PRIVATE ENABLE_LIBFIVE)
    if(USE_BUILTIN_LIBFIVE)
      # For portable builds (e.g., AppImage), disable -march=native to avoid
      # generating AVX-512 or other CPU-specific instructions that may not be
      # available on all target machines.
      if(PORTABLE_BINARY)
        set(MARCH_SUPPORTED OFF CACHE BOOL "Disable -march=native for portable builds" FORCE)
        set(ENABLE_DEBUG OFF CACHE BOOL "Disable debug symbols for portable builds" FORCE)
      endif()
      # Note: add_subdirectory(libfive) is deferred to after Python3 is found,
      # so we can define PYTHON_SITE_PACKAGES_DIR using modern sysconfig
      # (avoids deprecated distutils removed in Python 3.12+)
    else()
      pkg_check_modules(libfive REQUIRED libfive)
      include_directories(${libfive_INCLUDE_DIRS})
      target_link_libraries(OpenSCADPy PRIVATE five)
  endif()
    target_compile_definitions(OpenSCADPy PRIVATE BUILD_STUDIO_APP=OFF)
    target_compile_definitions(OpenSCADPy PRIVATE BUILD_GUILE_BINDINGS=OFF)
    target_compile_definitions(OpenSCADPy PRIVATE BUILD_PYTHON_BINDINGS=OFF)
    target_compile_definitions(OpenSCADPy PRIVATE ENABLE_DEBUG=OFF)
  endif()
  target_compile_definitions(OpenSCADLibInternal PRIVATE ENABLE_PYTHON)
  target_compile_definitions(OpenSCADPy PRIVATE ENABLE_PYTHON)
  target_compile_definitions(OpenSCADPy PRIVATE ENABLE_CGAL)
  target_compile_definitions(OpenSCADPy PRIVATE ENABLE_EXPERIMENTAL)
  find_package(Nettle 3.4)
  if(WIN32)
    # Windows target build.
    # - Native MSYS2 build: use MSYS2-installed Python files.
    # - MXE cross-compilation: download MSYS2 python package to get Windows headers/libs.
    #MINGW environment
    SET(CALLSTACK "ucrt")
    #	SET(CALLSTACK "mingw")
    #	SET(CALLSTACK "clang")

    if(MXECROSS)
      # MXE cross-compilation: obtain Windows Python headers/libs from MSYS2 mirror.
      set(PYTHON_MINGW_DEVPATH "${CMAKE_CURRENT_SOURCE_DIR}/python_mingw")
      set(PYTHON_MINGW_REPODIR "${CALLSTACK}64")
      set(PYTHON_MINGW_REPOURL "https://mirror.msys2.org/mingw/${PYTHON_MINGW_REPODIR}")

      # Resolve the latest mingw-w64-<callstack>-x86_64-python package filename from the mirror.
      # Example filename: mingw-w64-ucrt-x86_64-python-3.13.2-2-any.pkg.tar.zst
      execute_process(
        COMMAND bash -c "set -euo pipefail; html=$(curl -fsSL '${PYTHON_MINGW_REPOURL}/'); echo \"$html\" | grep -oE 'mingw-w64-${CALLSTACK}-x86_64-python-[0-9]+\\.[0-9]+\\.[0-9]+-[0-9]+-any\\.pkg\\.tar\\.(zst|xz|gz)' | sort -V | tail -n 1"
        OUTPUT_VARIABLE PYTHON_MINGW_PACKAGEFILE
        OUTPUT_STRIP_TRAILING_WHITESPACE
      )
      if(NOT PYTHON_MINGW_PACKAGEFILE)
        message(FATAL_ERROR "Could not resolve MSYS2 python package filename from ${PYTHON_MINGW_REPOURL}.")
      endif()

      # Extract Python versions from the package filename.
      string(REGEX MATCH "python-([0-9]+\\.[0-9]+\\.[0-9]+)-" _ ${PYTHON_MINGW_PACKAGEFILE})
      set(PYTHON_FULL_VERSION "${CMAKE_MATCH_1}")
      string(REGEX MATCH "^([0-9]+\\.[0-9]+)" _ "${PYTHON_FULL_VERSION}")
      set(PYTHON_MINGW_VERSION "${CMAKE_MATCH_1}")
      if(NOT PYTHON_MINGW_VERSION OR NOT PYTHON_FULL_VERSION)
        message(FATAL_ERROR "Failed to parse Python version from MSYS2 package filename: ${PYTHON_MINGW_PACKAGEFILE}")
      endif()

      set(PYTHON_MINGW_ARCHIVE "${PYTHON_MINGW_DEVPATH}/${PYTHON_MINGW_REPODIR}/lib/libpython${PYTHON_MINGW_VERSION}.dll.a")
      message(STATUS "MXE: Using MSYS2 python package: ${PYTHON_MINGW_PACKAGEFILE}")
      message(STATUS "MXE: Python version: ${PYTHON_MINGW_VERSION} (full: ${PYTHON_FULL_VERSION})")

      add_custom_command(
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/scripts/download-msys2-python.sh
                "${PYTHON_MINGW_REPOURL}"
                "${PYTHON_MINGW_PACKAGEFILE}"
                "${PYTHON_MINGW_DEVPATH}"
        OUTPUT ${PYTHON_MINGW_ARCHIVE}
      )
      add_custom_target(tgt_python_mingw DEPENDS ${PYTHON_MINGW_ARCHIVE})
      add_dependencies(OpenSCADPy tgt_python_mingw)
    else()
      # Native MSYS2 Windows build: use MSYS2-installed Python.
      # Auto-detect Python version from MSYS2 environment
      # First check if PYTHON_VERSION env var is set (from CI), otherwise detect
      if(DEFINED ENV{PYTHON_VERSION})
        SET(PYTHON_MINGW_VERSION "$ENV{PYTHON_VERSION}")
        message(STATUS "Using Python version from environment: ${PYTHON_MINGW_VERSION}")
      else()
        # Detect Python version by checking installed libraries
        # Try MSYS2 Unix-style path first (works when CMake runs under MSYS2 translation)
        file(GLOB PYTHON_LIBS "/${CALLSTACK}64/lib/libpython3.*.dll.a")
        if(NOT PYTHON_LIBS)
          # Try Windows-native path (needed when CMake doesn't translate MSYS2 paths)
          if(DEFINED ENV{MSYSTEM_PREFIX})
            file(GLOB PYTHON_LIBS "$ENV{MSYSTEM_PREFIX}/lib/libpython3.*.dll.a")
          else()
            file(GLOB PYTHON_LIBS "C:/msys64/${CALLSTACK}64/lib/libpython3.*.dll.a")
          endif()
        endif()
        if(PYTHON_LIBS)
          list(GET PYTHON_LIBS 0 FIRST_LIB)
          string(REGEX MATCH "libpython([0-9]+\\.[0-9]+)\\.dll\\.a" _ ${FIRST_LIB})
          SET(PYTHON_MINGW_VERSION ${CMAKE_MATCH_1})
          message(STATUS "Auto-detected Python version: ${PYTHON_MINGW_VERSION}")
        else()
          message(FATAL_ERROR "Could not detect Python version. Ensure Python is installed via MSYS2.")
        endif()
      endif()

      # Use MSYS2-installed Python instead of downloading it separately
      SET(PYTHON_MINGW_DEVPATH "${CMAKE_CURRENT_SOURCE_DIR}/python_mingw")
      SET(PYTHON_MINGW_SYSTEM_LIB "/${CALLSTACK}64/lib/libpython${PYTHON_MINGW_VERSION}.dll.a")
      SET(PYTHON_MINGW_ARCHIVE "${PYTHON_MINGW_DEVPATH}/${CALLSTACK}64/lib/libpython${PYTHON_MINGW_VERSION}.dll.a")
      SET(PYTHON_MINGW_INCLUDE "/${CALLSTACK}64/include/python${PYTHON_MINGW_VERSION}")

      # Copy MSYS2 Python headers. The import library is generated from the
      # embeddable DLL once that archive has been downloaded.
      add_custom_command(
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/scripts/prepare-msys2-python.sh
                "${CALLSTACK}"
                "${PYTHON_MINGW_VERSION}"
                "${PYTHON_MINGW_DEVPATH}"
        OUTPUT ${PYTHON_MINGW_DEVPATH}/.headers-ready
      )

      # Get the full Python version for embed downloads (e.g., 3.13.2)
      # Check if PYTHON_FULL_VERSION env var is set (from CI), otherwise try to detect
      if(DEFINED ENV{PYTHON_FULL_VERSION})
        SET(PYTHON_FULL_VERSION "$ENV{PYTHON_FULL_VERSION}")
        message(STATUS "Using full Python version from environment: ${PYTHON_FULL_VERSION}")
      else()
        # Try to detect full version by running python
        execute_process(
          COMMAND python --version
          OUTPUT_VARIABLE PYTHON_VERSION_OUTPUT
          OUTPUT_STRIP_TRAILING_WHITESPACE
        )
        string(REGEX MATCH "Python ([0-9]+\\.[0-9]+\\.[0-9]+)" _ ${PYTHON_VERSION_OUTPUT})
        SET(PYTHON_FULL_VERSION ${CMAKE_MATCH_1})
        message(STATUS "Auto-detected full Python version: ${PYTHON_FULL_VERSION}")
      endif()
    endif()

    # Calculate the DLL name based on version (e.g., python313.dll for 3.13)
    string(REPLACE "." "" PYTHON_DLL_VER ${PYTHON_MINGW_VERSION})

    # These dll are actually used
    SET(PYTHON_EMBED_DEVPATH "${CMAKE_CURRENT_SOURCE_DIR}/python_embed")
    SET(PYTHON_EMBED_FILENAME "python-${PYTHON_FULL_VERSION}-embed-amd64.zip")
    SET(PYTHON_EMBED_ARCHIVE "${PYTHON_EMBED_DEVPATH}/${PYTHON_EMBED_FILENAME}")
    SET(PYTHON_EMBED_SHLIB "${PYTHON_EMBED_DEVPATH}/python${PYTHON_DLL_VER}.dll")
    SET(PYTHON_EMBED_URL "https://www.python.org/ftp/python/${PYTHON_FULL_VERSION}/${PYTHON_EMBED_FILENAME}")

    add_custom_command(
      WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
      COMMAND rm -rf python_embed && mkdir python_embed && cd python_embed && wget ${PYTHON_EMBED_URL} && bsdtar -xf ${PYTHON_EMBED_FILENAME} && rm ${PYTHON_EMBED_FILENAME} && rm python*._pth
      OUTPUT ${PYTHON_EMBED_SHLIB}
    )
    add_custom_target(tgt_python_embed DEPENDS ${PYTHON_EMBED_SHLIB})
    add_dependencies(OpenSCADPy tgt_python_embed)

    if(NOT MXECROSS)
      # Import library for the DLL this build ships (python3XY.dll), not for
      # MSYS2's libpython3.X.dll.
      add_custom_command(
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/scripts/libpython_patch.sh
                "${PYTHON_EMBED_SHLIB}"
                "${PYTHON_MINGW_ARCHIVE}"
        DEPENDS ${PYTHON_EMBED_SHLIB} ${PYTHON_MINGW_DEVPATH}/.headers-ready
        OUTPUT ${PYTHON_MINGW_ARCHIVE}
      )
      add_custom_target(tgt_python_mingw DEPENDS ${PYTHON_MINGW_ARCHIVE})
      add_dependencies(OpenSCADPy tgt_python_mingw)
    endif()

    target_include_directories(OpenSCADPy SYSTEM PRIVATE "${PYTHON_MINGW_DEVPATH}/${CALLSTACK}64/include/python${PYTHON_MINGW_VERSION}")
    target_link_libraries(OpenSCADPy PRIVATE "${PYTHON_MINGW_ARCHIVE}")
    target_include_directories(OpenSCADPy SYSTEM PRIVATE ${HARFBUZZ_INCLUDE_DIRS})
    target_include_directories(OpenSCADPy SYSTEM PRIVATE ${FREETYPE_INCLUDE_DIRS})
    target_include_directories(OpenSCADPy PRIVATE "${CMAKE_SOURCE_DIR}/submodules/Clipper2/CPP/Clipper2Lib/include")
  else() #MXE
    if (CMAKE_SYSTEM_NAME STREQUAL Emscripten)
      # WASM cross-compile: use CPython artifacts from the published toolchain image.
      # find_package(Python3) cannot run the target interpreter, so we set paths directly.
      # Nettle is GUI-only; HEADLESS=ON (forced by NULLGL) excludes that code path.
      set(Python_Eff_LIBRARIES "${CPYTHON_WASM_PREFIX}/lib/libpython${CPYTHON_WASM_PYVER}.a")
      set(Python_Eff_INCLUDE_DIRS "${CPYTHON_WASM_PREFIX}/include/python${CPYTHON_WASM_PYVER}")
      set(Python3_FOUND TRUE)
    elseif (MXECROSS)
      # Cross builds only need the host interpreter for tooling; avoid pulling host dev libs
      find_package(Python3 REQUIRED COMPONENTS Interpreter)
      set(Python_Eff_LIBRARIES "")
      set(Python_Eff_INCLUDE_DIRS "")
    else()
      if (${PYTHON_VERSION}  STREQUAL "OFF")
        find_package(Python3  REQUIRED COMPONENTS Interpreter Development)
      else()
        find_package(Python3  ${PYTHON_VERSION} EXACT REQUIRED COMPONENTS Interpreter Development)
      endif()
      SET(Python_Eff_LIBRARIES ${Python3_LIBRARIES} )
      SET(Python_Eff_INCLUDE_DIRS ${Python3_INCLUDE_DIRS} )
    endif()
    if(NOT Nettle_FOUND AND NOT CMAKE_SYSTEM_NAME STREQUAL Emscripten)
      message(WARNING "Nettle not found, disabling python support.")
      set(ENABLE_PYTHON OFF CACHE BOOL "" FORCE)
    endif()
    if(NOT Python3_FOUND  AND NOT WIN32)
      if(ENABLE_PYTHON)
        message(WARNING "Python not found, disabling python support.")
        set(ENABLE_PYTHON OFF CACHE BOOL "" FORCE)
      endif()
    endif()
    if(Python_Eff_LIBRARIES)
      target_link_libraries(OpenSCADPy PRIVATE ${Python_Eff_LIBRARIES})
    endif()
    if(Python_Eff_INCLUDE_DIRS)
      target_include_directories(OpenSCADPy PRIVATE ${Python_Eff_INCLUDE_DIRS})
    endif()
    target_include_directories(OpenSCADPy PRIVATE "${CMAKE_SOURCE_DIR}/submodules/Clipper2/CPP/Clipper2Lib/include")
    message(STATUS "Python enabled")
    target_include_directories(OpenSCADPy SYSTEM PRIVATE ${FREETYPE_INCLUDE_DIRS})
    if(Python3_LIBRARIES)
      target_link_libraries(OpenSCADPy PRIVATE ${Python3_LIBRARIES})
    endif()
  endif() # endif MXE

  # Add libfive submodule now that Python3 is found
  # (deferred from earlier so we can use Python3_EXECUTABLE for PYTHON_SITE_PACKAGES_DIR)
  if(ENABLE_LIBFIVE AND USE_BUILTIN_LIBFIVE)
    # Pre-define PYTHON_SITE_PACKAGES_DIR using modern sysconfig (not deprecated distutils)
    # This prevents libfive's CMakeLists.txt from using distutils.sysconfig which was
    # removed in Python 3.12+
    if(UNIX AND Python3_EXECUTABLE)
      execute_process(
        COMMAND ${Python3_EXECUTABLE} -c "import sysconfig; print(sysconfig.get_paths()['purelib'], end='')"
        OUTPUT_VARIABLE PYTHON_SITE_PACKAGES_DIR)
      message(STATUS "Python site-packages directory: ${PYTHON_SITE_PACKAGES_DIR}")
    endif()
    add_subdirectory(submodules/libfive EXCLUDE_FROM_ALL)
    target_link_libraries(OpenSCADPy PRIVATE libfive)
  endif()

  if(Nettle_FOUND)
    target_include_directories(OpenSCADPy PRIVATE ${Nettle_INCLUDE_DIRS})
    target_link_libraries(OpenSCADPy PRIVATE ${Nettle_LIBRARIES})
    # OpenSCADExe also needs nettle (used in MainWindow.cc)
    target_link_libraries(OpenSCADExe PRIVATE ${Nettle_LIBRARIES})
  endif()
  # Create pythonscad-python symlink
  # On macOS bundles, this will be created via POST_BUILD command
  # On other platforms, create it in the build directory
  if(NOT (APPLE AND NOT APPLE_UNIX))
    if(WIN32)
      # On Windows, copy the executable instead of symlinking (symlinks are problematic).
      # CPython's venv launcher also probes <home>/python.exe, so provide that
      # conventional name alongside PythonSCAD's explicit shim name.
      add_custom_target(OpenSCADPython ALL
	      COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:OpenSCADExe> ${CMAKE_CURRENT_BINARY_DIR}/${PYTHON_EXECUTABLE_NAME}.exe
	      COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:OpenSCADExe> ${CMAKE_CURRENT_BINARY_DIR}/python.exe
	      COMMAND ${CMAKE_COMMAND} -E copy_if_different ${PYTHON_EMBED_DEVPATH}/libssl-3.dll ${CMAKE_CURRENT_BINARY_DIR}/libssl-3.dll
	      COMMAND ${CMAKE_COMMAND} -E copy_if_different ${PYTHON_EMBED_DEVPATH}/libcrypto-3.dll ${CMAKE_CURRENT_BINARY_DIR}/libcrypto-3.dll
	      COMMAND ${CMAKE_COMMAND} -E copy_if_different ${PYTHON_EMBED_DEVPATH}/sqlite3.dll ${CMAKE_CURRENT_BINARY_DIR}/sqlite3.dll
	      DEPENDS OpenSCADExe tgt_python_embed
      )
      else()
        add_custom_target(OpenSCADPython ALL COMMAND ${CMAKE_COMMAND} -E create_symlink ${EXECUTABLE_NAME} ${PYTHON_EXECUTABLE_NAME})
    endif()
  endif()
  target_include_directories(OpenSCADPy SYSTEM PRIVATE ${FREETYPE_INCLUDE_DIRS})
  if(MSVC)
    target_include_directories(OpenSCADPy SYSTEM PRIVATE ${HARFBUZZ_INCLUDE_DIRS}/harfbuzz)
  else()
    target_include_directories(OpenSCADPy SYSTEM PRIVATE ${HARFBUZZ_INCLUDE_DIRS})
  endif()
  target_link_libraries(OpenSCADPy PRIVATE Eigen3::Eigen)
  target_link_libraries(OpenSCADPy PRIVATE ${GETTEXT_LIBRARY})
  target_link_libraries(OpenSCADPy PRIVATE ${GLIB2_LIBRARIES})
  # copy compile options for the main OpenSCAD target
  # duplication is not very ideal but not sure what better options do we have
  set_property(TARGET OpenSCADPy PROPERTY CXX_STANDARD 17)
  set_property(TARGET OpenSCADPy PROPERTY CXX_EXTENSIONS OFF)
  set_property(TARGET OpenSCADPy PROPERTY CXX_STANDARD_REQUIRED ON)
  set_property(TARGET OpenSCADPy PROPERTY EXPORT_COMPILE_COMMANDS ON)
  target_compile_definitions(OpenSCADPy PRIVATE "STACKSIZE=${STACKSIZE}")
  target_compile_options(OpenSCADPy PRIVATE "$<$<CONFIG:DEBUG>:-DDEBUG>")
  target_compile_definitions(OpenSCADPy PRIVATE
    OPENSCAD_VERSION=${OPENSCAD_VERSION}
    OPENSCAD_SHORTVERSION=${OPENSCAD_SHORTVERSION}
    OPENSCAD_MAJOR=${OPENSCAD_MAJOR}
    OPENSCAD_MINOR=${OPENSCAD_MINOR}
    OPENSCAD_PATCH=${OPENSCAD_PATCH}
    OPENSCAD_YEAR=${OPENSCAD_YEAR}
    OPENSCAD_MONTH=${OPENSCAD_MONTH}
    OPENSCAD_DAY=${OPENSCAD_DAY})
  target_include_directories(OpenSCADPy SYSTEM PRIVATE ${Boost_INCLUDE_DIRS})
  target_include_directories(OpenSCADPy SYSTEM PRIVATE ${GLIB2_INCLUDE_DIRS})
  target_include_directories(OpenSCADPy PRIVATE
    "src"
    "src/core"
    "src/core/customizer"
    "src/ext"
    "src/ext/json"
    "src/ext/lexertl/include"
    "src/ext/libtess2/Include"
    "src/ext"
    "src/geometry"
    "src/geometry/cgal"
    "src/geometry/manifold"
    "src/glview"
    "src/glview/preview"
    "src/glview/cgal"
    "src/gui"
    "src/io"
    "src/platform"
    "src/utils"
  )
  target_link_libraries(OpenSCADLibInternal PRIVATE OpenSCADPy)

  # Preload CPython stdlib and PythonSCAD libraries into WASM virtual filesystem.
  # SHELL: prevents CMake from deduplicating the --preload-file flag name across
  # the two invocations (deduplication would drop one path, leaving the other as
  # a dangling input-file argument that em++ rejects).
  # Node builds use NODERAWFS (real filesystem), so --preload-file is incompatible.
  if (CMAKE_SYSTEM_NAME STREQUAL Emscripten AND WASM_BUILD_TYPE STREQUAL "web")
    target_link_options(OpenSCADExe PUBLIC
      "SHELL:--preload-file ${CPYTHON_WASM_PREFIX}/lib/python${CPYTHON_WASM_PYVER}@/usr/lib/python${CPYTHON_WASM_PYVER}"
    )
    if (EXISTS ${CMAKE_SOURCE_DIR}/libraries/python)
      target_link_options(OpenSCADExe PUBLIC
        "SHELL:--preload-file ${CMAKE_SOURCE_DIR}/libraries/python@/usr/lib/pythonscad/libraries/python"
      )
    endif()
  endif()
endif()
if(NOT HEADLESS)
  if(MXECROSS OR WIN32)
    if(MXECROSS)
      # For MXE cross-compilation, use pkg-config to get all static dependencies
      find_package(PkgConfig REQUIRED)
      pkg_check_modules(CURL REQUIRED IMPORTED_TARGET libcurl)
      message(STATUS "CURL found via pkg-config: ${CURL_VERSION}")
      message(STATUS "CURL include dirs: ${CURL_INCLUDE_DIRS}")
      message(STATUS "CURL libraries: ${CURL_LIBRARIES}")
      message(STATUS "CURL static libraries: ${CURL_STATIC_LIBRARIES}")
      target_compile_definitions(OpenSCADLibInternal PRIVATE CURL_STATICLIB)
      target_link_libraries(OpenSCADLibInternal PRIVATE PkgConfig::CURL)
    else()
      # Windows with MSYS2
      find_package(CURL REQUIRED)
      message(STATUS "CURL found: ${CURL_VERSION_STRING}")
      message(STATUS "CURL include dir: ${CURL_INCLUDE_DIR}")
      message(STATUS "CURL libraries: ${CURL_LIBRARIES}")
      target_compile_definitions(OpenSCADLibInternal PRIVATE CURL_STATICLIB)
      target_include_directories(OpenSCADLibInternal SYSTEM PRIVATE ${CURL_INCLUDE_DIR})
      target_link_libraries(OpenSCADLibInternal PRIVATE ${CURL_LIBRARIES})
    endif()
  else()
	  target_link_directories(OpenSCADLibInternal PRIVATE "/usr/lib64")
	  target_link_libraries(OpenSCADLibInternal PRIVATE "libcurl.so")
  endif()
endif()

if(ENABLE_HIDAPI STREQUAL "AUTO")
  # AUTO: try to find, fallback gracefully if not found
  find_package(HidAPI 0.10 QUIET)
  if(HIDAPI_FOUND)
    set(INPUT_DRIVER_HIDAPI_SOURCES src/gui/input/HidApiInputDriver.cc)
    target_include_directories(OpenSCADLibInternal SYSTEM PUBLIC ${HIDAPI_INCLUDE_DIR})
    target_link_libraries(OpenSCADLibInternal PUBLIC ${HIDAPI_LIBRARY})
    target_compile_definitions(OpenSCADLibInternal PUBLIC ENABLE_HIDAPI)
    message(STATUS "HidAPI: ${HIDAPI_VERSION_STRING}")
  elseif(ALLOW_BUNDLED_HIDAPI)
    set(HIDAPI_SRC_DIR "src/ext/hidapi")
    file(STRINGS "${HIDAPI_SRC_DIR}/VERSION.txt" HIDAPI_VERSION_STRING)
    target_include_directories(OpenSCADLibInternal SYSTEM PUBLIC "${HIDAPI_SRC_DIR}")
    set(INPUT_DRIVER_HIDAPI_SOURCES "${HIDAPI_SRC_DIR}/hid.c" src/gui/input/HidApiInputDriver.cc)
    target_compile_definitions(OpenSCADLibInternal PUBLIC ENABLE_HIDAPI)
    target_link_libraries(OpenSCADLibInternal PUBLIC setupapi hid)
    message(STATUS "HidAPI: ${HIDAPI_VERSION_STRING} (bundled)")
  else()
    message(STATUS "HIDAPI: disabled (not found)")
  endif()
elseif(ENABLE_HIDAPI)
  # Explicit ON: fail if not found
  find_package(HidAPI 0.10 REQUIRED)
  set(INPUT_DRIVER_HIDAPI_SOURCES src/gui/input/HidApiInputDriver.cc)
  target_include_directories(OpenSCADLibInternal SYSTEM PUBLIC ${HIDAPI_INCLUDE_DIR})
  target_link_libraries(OpenSCADLibInternal PUBLIC ${HIDAPI_LIBRARY})
  target_compile_definitions(OpenSCADLibInternal PUBLIC ENABLE_HIDAPI)
  message(STATUS "HidAPI: ${HIDAPI_VERSION_STRING}")
else()
  # OFF: explicitly disabled
  message(STATUS "HIDAPI: disabled per user request")
endif()
if(ENABLE_CDR)
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(LIBCDR IMPORTED_TARGET libcdr-0.1)
  pkg_check_modules(LIBREVENGE IMPORTED_TARGET librevenge-0.0)
  pkg_check_modules(LIBREVENGE_STREAM IMPORTED_TARGET librevenge-stream-0.0)

  if(LIBCDR_FOUND AND LIBREVENGE_FOUND AND LIBREVENGE_STREAM_FOUND)
    set(IMPORT_CDR_SOURCES src/io/import_cdr.cc)
    target_compile_definitions(OpenSCADLibInternal PRIVATE ENABLE_CDR)

    target_link_libraries(OpenSCADLibInternal PRIVATE PkgConfig::LIBCDR)

    target_link_libraries(OpenSCADLibInternal PRIVATE PkgConfig::LIBREVENGE)
    target_link_libraries(OpenSCADLibInternal PRIVATE PkgConfig::LIBREVENGE_STREAM)
  endif()
endif()

if(ENABLE_SPNAV STREQUAL "AUTO")
  # AUTO: try to find, fallback gracefully if not found
  find_package(SpNav QUIET)
  if(SPNAV_FOUND)
    message(STATUS "SpNav: found")
    set(INPUT_DRIVER_SPNAV_SOURCES src/gui/input/SpaceNavInputDriver.cc)
    target_include_directories(OpenSCADLibInternal SYSTEM PUBLIC ${SPNAV_INCLUDE_DIR})
    target_link_libraries(OpenSCADLibInternal PUBLIC ${SPNAV_LIBRARY})
    target_compile_definitions(OpenSCADLibInternal PUBLIC ENABLE_SPNAV)
  else()
    message(STATUS "SpNav: disabled (not found)")
  endif()
elseif(ENABLE_SPNAV)
  # Explicit ON: fail if not found
  find_package(SpNav REQUIRED)
  message(STATUS "SpNav: found")
  set(INPUT_DRIVER_SPNAV_SOURCES src/gui/input/SpaceNavInputDriver.cc)
  target_include_directories(OpenSCADLibInternal SYSTEM PUBLIC ${SPNAV_INCLUDE_DIR})
  target_link_libraries(OpenSCADLibInternal PUBLIC ${SPNAV_LIBRARY})
  target_compile_definitions(OpenSCADLibInternal PUBLIC ENABLE_SPNAV)
else()
  # OFF: explicitly disabled
  message(STATUS "SpNav: disabled per user request")
endif()

if(ENABLE_CAIRO STREQUAL "AUTO")
  # AUTO: try to find, fallback gracefully if not found
  if (MSVC)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(CAIRO REQUIRED cairo)
  else()
    find_package(Cairo 1.14 QUIET)
  endif()
  if(CAIRO_VERSION OR CAIRO_FOUND)
    message(STATUS "Cairo: ${CAIRO_VERSION}")
    target_include_directories(OpenSCADLibInternal SYSTEM PUBLIC ${CAIRO_INCLUDE_DIRS})
    target_link_libraries(OpenSCADLibInternal PUBLIC ${CAIRO_LIBRARIES})
    target_compile_definitions(OpenSCADLibInternal PUBLIC ENABLE_CAIRO)
  else()
    message(STATUS "Cairo: disabled (not found)")
  endif()
elseif(ENABLE_CAIRO)
  # Explicit ON: fail if not found
  if (MSVC)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(CAIRO REQUIRED cairo)
  else()
    find_package(Cairo 1.14 REQUIRED)
  endif()
  message(STATUS "Cairo: ${CAIRO_VERSION}")
  target_include_directories(OpenSCADLibInternal SYSTEM PUBLIC ${CAIRO_INCLUDE_DIRS})
  target_link_libraries(OpenSCADLibInternal PUBLIC ${CAIRO_LIBRARIES})
  target_compile_definitions(OpenSCADLibInternal PUBLIC ENABLE_CAIRO)
else()
  # OFF: explicitly disabled
  message(STATUS "Cairo: disabled per user request")
endif()

find_package(FLEX REQUIRED)
message(STATUS "Flex: ${FLEX_VERSION}")

if(NOT HEADLESS)
  find_package(CURL REQUIRED)
  message(STATUS "curl: found in ${CURL_INCLUDE_DIRS}")
endif()

find_package(BISON REQUIRED)
message(STATUS "Bison: ${BISON_VERSION}")
find_package(Lib3MF)
if (Lib3MF_FOUND)
  message(STATUS "lib3mf: ${Lib3MF_VERSION}")
  target_link_libraries(OpenSCADLibInternal PUBLIC Lib3MF::Lib3MF)
  target_compile_definitions(OpenSCADLibInternal PUBLIC ENABLE_LIB3MF)
  if (Lib3MF_VERSION VERSION_GREATER_EQUAL 2)
    set(LIB3MF_SOURCES src/io/export_3mf_v2.cc src/io/import_3mf_v2.cc)
  else()
    set(LIB3MF_SOURCES src/io/export_3mf_v1.cc src/io/import_3mf_v1.cc)
  endif()
else()
  set(LIB3MF_SOURCES src/io/export_3mf_dummy.cc src/io/import_3mf_dummy.cc)
  message(STATUS "lib3mf: disabled (not found)")
endif()

# Automatically add the current source and build directories to the include path.
set(CMAKE_INCLUDE_CURRENT_DIR ON) # (does not propagate down to subdirectories)

if(USE_GLAD)
  target_compile_definitions(OpenSCADLibInternal PUBLIC USE_GLAD)
else()
  target_compile_definitions(OpenSCADLibInternal PUBLIC USE_GLEW)
endif()

if (MXECROSS)
  target_compile_definitions(OpenSCADLibInternal PUBLIC STATIC_QT_SVG_PLUGIN)
  target_compile_definitions(OpenSCADLibInternal PUBLIC GLEW_STATIC)
  # Without these the rest of these, get errors when trying to link _OpenSCADExe_.
  # ld: .../libxml2.a(libxml2_la-xmlIO.o): in function `xmlGzfileRead': ...xmlIO.c:851: undefined reference to `gzread'
  # ld: .../libzip.a(zip_crypto_win.c.obj):zip_crypto_win:(.text+0x1074): undefined reference to `BCryptGenRandom'
  # I guess before separate libraries, something transitively included zlib and that was good enough.
  find_package(ZLIB REQUIRED)
  target_link_libraries(svg PRIVATE ZLIB::ZLIB)
  target_link_libraries(OpenSCADLibInternal PUBLIC bcrypt)
endif()

target_include_directories(OpenSCADLibInternal PUBLIC
  "src"
  "src/python"
  "src/ext"
  "src/ext/lexertl/include"
  "src/ext/libtess2/Include"
)

FLEX_TARGET(openscad_lexer src/core/lexer.l ${OPENSCAD_LIB_OUTPUT_DIR}/lexer.cxx DEFINES_FILE ${OPENSCAD_LIB_OUTPUT_DIR}/lexer.hxx COMPILE_FLAGS ${WINCOMPAT})
BISON_TARGET(openscad_parser src/core/parser.y ${OPENSCAD_LIB_OUTPUT_DIR}/parser.cxx DEFINES_FILE ${OPENSCAD_LIB_OUTPUT_DIR}/parser.hxx COMPILE_FLAGS "-d -p parser")
ADD_FLEX_BISON_DEPENDENCY(openscad_lexer openscad_parser)

FLEX_TARGET(comment_lexer src/core/customizer/comment_lexer.l ${OPENSCAD_LIB_OUTPUT_DIR}/comment_lexer.cxx DEFINES_FILE ${OPENSCAD_LIB_OUTPUT_DIR}/comment_lexer.hxx COMPILE_FLAGS ${WINCOMPAT})
BISON_TARGET(comment_parser src/core/customizer/comment_parser.y ${OPENSCAD_LIB_OUTPUT_DIR}/comment_parser.cxx DEFINES_FILE ${OPENSCAD_LIB_OUTPUT_DIR}/comment_parser.hxx COMPILE_FLAGS "-d -p comment_parser")
ADD_FLEX_BISON_DEPENDENCY(comment_lexer comment_parser)

if(NOT HEADLESS)
  if(APPLE AND USE_QT6 AND EXISTS "${CMAKE_SOURCE_DIR}/third_party/macos-pyqt6-qt/prefix")
    file(STRINGS "${CMAKE_SOURCE_DIR}/third_party/macos-pyqt6-qt/prefix" PYQT6_QT_PREFIX LIMIT_COUNT 1)
    if(EXISTS "${PYQT6_QT_PREFIX}")
      list(PREPEND CMAKE_PREFIX_PATH "${PYQT6_QT_PREFIX}")
    endif()
  endif()
  if (APPLE AND EXISTS /usr/local/opt/qt)
    list(APPEND CMAKE_PREFIX_PATH "/usr/local/opt/qt")
  endif()
  if (APPLE AND EXISTS /opt/homebrew/opt/qt)
    list(APPEND CMAKE_PREFIX_PATH "/opt/homebrew/opt/qt")
  endif()
  if (USE_QT6)
    if (APPLE AND EXISTS /usr/local/opt/qt@6)
      list(APPEND CMAKE_PREFIX_PATH "/usr/local/opt/qt@6")
    endif()
    if (APPLE AND EXISTS /opt/homebrew/opt/qt@6)
      list(APPEND CMAKE_PREFIX_PATH "/opt/homebrew/opt/qt@6")
    endif()
  endif()

  if("${CMAKE_VERSION}" VERSION_GREATER_EQUAL "3.14")
    set_property(TARGET OpenSCADLibInternal PROPERTY AUTOGEN_ORIGIN_DEPENDS OFF)
  endif()
  set_target_properties(OpenSCADLibInternal PROPERTIES
    AUTOMOC ON
    AUTOUIC ON
    AUTORCC ON
  )
  set_property(TARGET OpenSCADLibInternal PROPERTY AUTOUIC_OPTIONS --tr q_)
  set_property(TARGET OpenSCADLibInternal PROPERTY AUTORCC_OPTIONS --threshold 10 --compress 9)

  if(ENABLE_GUI_TESTS)
    set(QT_TEST_IF_ANY Test)
  else()
    set(QT_TEST_IF_ANY)
  endif()

  if (USE_QT6)
  # Validate Qt6 compatibility
  if(ENABLE_GAMEPAD STREQUAL "ON")
    message(FATAL_ERROR "Qt5Gamepad is not available when using Qt6. Set ENABLE_GAMEPAD to OFF or AUTO.")
  endif()

  find_package(Qt6 COMPONENTS Core Core5Compat Widgets Multimedia OpenGL OpenGLWidgets Concurrent Network Svg ${QT_TEST_IF_ANY} REQUIRED QUIET)
    message(STATUS "Qt6: ${Qt6_VERSION}")

    if (Qt6_POSITION_INDEPENDENT_CODE)
      set_target_properties(OpenSCADLibInternal svg OpenSCADExe PROPERTIES
	POSITION_INDEPENDENT_CODE ON
      )
    endif()

    find_package(Qt6QScintilla 2.8.0 REQUIRED)
    message(STATUS "QScintilla: ${QT6QSCINTILLA_VERSION_STRING}")

    if(ENABLE_QTDBUS)
      find_package(Qt6DBus)
      if (Qt6DBus_FOUND)
        message(STATUS "DBus input driver enabled")
        target_compile_definitions(OpenSCADLibInternal PUBLIC ENABLE_DBUS)
        set(INPUT_DRIVER_DBUS_SOURCES src/gui/input/DBusInputDriver.cc)
        qt6_add_dbus_interface(INPUT_DRIVER_DBUS_SOURCES org.openscad.OpenSCAD.xml openscad_interface)
        qt6_add_dbus_adaptor(INPUT_DRIVER_DBUS_SOURCES org.openscad.OpenSCAD.xml gui/input/DBusInputDriver.h DBusInputDriver openscad_adaptor)
      else()
        message(STATUS "DBus input driver disabled as the QtDBus module could not be found.")
      endif()
    else()
      message(STATUS "DBus input driver disabled per user request.")
    endif()
  else()
    find_package(Qt5 5.12 COMPONENTS Core Widgets Multimedia OpenGL Concurrent Network Svg ${QT_TEST_IF_ANY} REQUIRED)
    message(STATUS "Qt5: ${Qt5_VERSION}")

    if (Qt5_POSITION_INDEPENDENT_CODE)
      set_target_properties(OpenSCADLibInternal svg OpenSCADExe PROPERTIES
	POSITION_INDEPENDENT_CODE ON
      )
    endif()

    if (("${Qt5_VERSION}" VERSION_GREATER_EQUAL "5.4"))
       target_compile_definitions(OpenSCADLibInternal PUBLIC USE_QOPENGLWIDGET)
    endif()

    find_package(Qt5QScintilla 2.8.0 REQUIRED)
    message(STATUS "QScintilla: ${QT5QSCINTILLA_VERSION_STRING}")

    if(ENABLE_QTDBUS)
      find_package(Qt5DBus)
      if (Qt5DBus_FOUND)
        message(STATUS "DBus input driver enabled")
        target_compile_definitions(OpenSCADLibInternal PUBLIC ENABLE_DBUS)
        set(INPUT_DRIVER_DBUS_SOURCES src/gui/input/DBusInputDriver.cc)
        qt5_add_dbus_interface(INPUT_DRIVER_DBUS_SOURCES org.openscad.OpenSCAD.xml openscad_interface)
        qt5_add_dbus_adaptor(INPUT_DRIVER_DBUS_SOURCES org.openscad.OpenSCAD.xml gui/input/DBusInputDriver.h DBusInputDriver openscad_adaptor)
      else()
        message(STATUS "DBus input driver disabled as the QtDBus module could not be found.")
      endif()
    else()
      message(STATUS "DBus input driver disabled per user request.")
    endif()

    if(ENABLE_GAMEPAD STREQUAL "AUTO")
      # AUTO: try to find, fallback gracefully if not found
      find_package(Qt5Gamepad QUIET)
      if (Qt5Gamepad_FOUND)
        message(STATUS "Qt5Gamepad input driver enabled")
        set(GUI_SOURCES ${GUI_SOURCES} src/gui/input/QGamepadInputDriver.cc)
        target_compile_definitions(OpenSCADLibInternal PUBLIC ENABLE_QGAMEPAD)
      else()
        message(STATUS "Qt5Gamepad input driver disabled (not found)")
      endif()
    elseif(ENABLE_GAMEPAD)
      # Explicit ON: fail if not found
      find_package(Qt5Gamepad REQUIRED)
      message(STATUS "Qt5Gamepad input driver enabled")
      set(GUI_SOURCES ${GUI_SOURCES} src/gui/input/QGamepadInputDriver.cc)
      target_compile_definitions(OpenSCADLibInternal PUBLIC ENABLE_QGAMEPAD)
    else()
      # OFF: explicitly disabled
      message(STATUS "Qt5Gamepad input driver disabled per user request")
    endif()
  endif()
endif()

# Find after Qt which otherwise gets confused when building on MXE
find_package(Freetype 2.4.9 REQUIRED QUIET)
message(STATUS "Freetype: ${FREETYPE_VERSION_STRING}")
target_include_directories(OpenSCADLibInternal SYSTEM PUBLIC ${FREETYPE_INCLUDE_DIRS})
target_link_libraries(OpenSCADLibInternal PUBLIC ${FREETYPE_LIBRARIES})

# Setup ccache (if available) to speed up recompiles. It's especially useful
# when switching back and forth between branches where large numbers of files
# would otherwise need to be re-compiled each time.
if(USE_CCACHE)
  find_program(CCACHE_PATH ccache)
  if (CCACHE_PATH)
    set_property(GLOBAL PROPERTY RULE_LAUNCH_COMPILE ${CCACHE_PATH})
    set_property(GLOBAL PROPERTY RULE_LAUNCH_LINK ${CCACHE_PATH})
  endif()
endif()

target_compile_definitions(OpenSCADLibInternal PUBLIC
  OPENSCAD_VERSION=${OPENSCAD_VERSION}
  OPENSCAD_SHORTVERSION=${OPENSCAD_SHORTVERSION}
  OPENSCAD_MAJOR=${OPENSCAD_MAJOR}
  OPENSCAD_MINOR=${OPENSCAD_MINOR}
  OPENSCAD_PATCH=${OPENSCAD_PATCH}
  OPENSCAD_YEAR=${OPENSCAD_YEAR}
  OPENSCAD_MONTH=${OPENSCAD_MONTH}
  OPENSCAD_DAY=${OPENSCAD_DAY})
if(DEFINED OPENSCAD_COMMIT)
  target_compile_definitions(OpenSCADLibInternal PUBLIC OPENSCAD_COMMIT=${OPENSCAD_COMMIT})
endif()

#
# Platform specific settings
#

# Stack size 8MB; github issue 116
target_compile_definitions(OpenSCADLibInternal PUBLIC "STACKSIZE=${STACKSIZE}") # used as default in src/platform/PlatformUtils.h

set(OFFSCREEN_METHODS "")
if(NULLGL)
  list(APPEND OFFSCREEN_METHODS "nullgl")
endif()
if(APPLE)
  target_compile_definitions(OpenSCADLibInternal PUBLIC OPENSCAD_OS="Mac OS X")
  set(PLATFORM_SOURCES src/platform/PlatformUtils-mac.mm src/io/imageutils-lodepng.cc src/platform/CocoaUtils.mm)
  if(NOT HEADLESS)
    set(PLATFORM_SOURCES ${PLATFORM_SOURCES} src/gui/AppleEvents.cc)
  endif()
  if(NOT NULLGL)
    target_compile_definitions(OpenSCADLibInternal PUBLIC GL_SILENCE_DEPRECATION)
    list(APPEND OFFSCREEN_METHODS "cgl")
    set(PLATFORM_SOURCES ${PLATFORM_SOURCES}
        src/glview/offscreen-old/OffscreenContextNSOpenGL.mm
        src/glview/OffscreenContextCGL.cc)
  endif()
  find_library(COCOA_LIBRARY Cocoa)
  target_link_libraries(OpenSCADLibInternal PUBLIC ${COCOA_LIBRARY})
elseif(UNIX)
  target_compile_definitions(OpenSCADLibInternal PUBLIC OPENSCAD_OS="Unix")
  set(PLATFORM_SOURCES src/io/imageutils-lodepng.cc src/platform/PlatformUtils-posix.cc)
  if(NOT NULLGL)
    if(ENABLE_EGL AND OpenGL_EGL_FOUND)
      target_compile_definitions(OpenSCADLibInternal PUBLIC ENABLE_EGL)
      list(APPEND OFFSCREEN_METHODS "egl")
      set(PLATFORM_SOURCES ${PLATFORM_SOURCES}
	src/glview/offscreen-old/OffscreenContextEGL.cc
        src/glview/OffscreenContextEGL.cc)
      if (NOT USE_GLAD)
        target_compile_definitions(OpenSCADLibInternal PUBLIC GLEW_EGL)
      endif()
      target_link_libraries(OpenSCADLibInternal PUBLIC OpenGL::EGL)
    endif()
    if(ENABLE_GLX AND OpenGL_GLX_FOUND)
      target_compile_definitions(OpenSCADLibInternal PUBLIC ENABLE_GLX)
      list(APPEND OFFSCREEN_METHODS "glx")
      set(PLATFORM_SOURCES ${PLATFORM_SOURCES}
          src/glview/offscreen-old/OffscreenContextGLX.cc
          src/glview/OffscreenContextGLX.cc)
      find_package(X11 REQUIRED)
      target_link_libraries(OpenSCADLibInternal PUBLIC X11::X11 ${CMAKE_DL_LIBS})
    endif()
  endif()
elseif(WIN32)
  target_compile_definitions(OpenSCADLibInternal PUBLIC NOGDI)
  target_compile_definitions(OpenSCADLibInternal PUBLIC OPENSCAD_OS="Windows")
  set(PLATFORM_SOURCES src/io/imageutils-lodepng.cc src/platform/PlatformUtils-win.cc)
  if(NOT NULLGL)
    list(APPEND OFFSCREEN_METHODS "wgl-old")
    set(PLATFORM_SOURCES ${PLATFORM_SOURCES}
        src/glview/offscreen-old/OffscreenContextWGL.cc
        src/glview/OffscreenContextWGL.cc)
  endif()
endif()

if(ENABLE_OSMESA AND NOT NULLGL)
  find_package(OSMesa)
  if(OSMESA_FOUND)
    target_compile_definitions(OpenSCADLibInternal PUBLIC ENABLE_OSMESA)
    target_link_libraries(OpenSCADLibInternal PUBLIC OSMesa::OSMesa)
    set(PLATFORM_SOURCES ${PLATFORM_SOURCES}
        src/glview/OffscreenContextOSMesa.cc)
    list(APPEND OFFSCREEN_METHODS "osmesa")
  endif()
endif()

if(NOT OFFSCREEN_METHODS)
  message(FATAL_ERROR "No offscreen OpenGL context provider found on this system.")
endif()

if(NOT DEFAULT_OFFSCREEN_CONTEXT)
  list(GET OFFSCREEN_METHODS 0 DEFAULT_OFFSCREEN_CONTEXT)
elseif(NOT DEFAULT_OFFSCREEN_CONTEXT IN_LIST OFFSCREEN_METHODS)
  list(JOIN OFFSCREEN_METHODS ", " OFFSCREEN_METHODS_STR)
  message(FATAL_ERROR "DEFAULT_OFFSCREEN_CONTEXT '${DEFAULT_OFFSCREEN_CONTEXT}' is not among available providers: ${OFFSCREEN_METHODS_STR}")
endif()
target_compile_definitions(OpenSCADLibInternal PUBLIC DEFAULT_OFFSCREEN_CONTEXT="${DEFAULT_OFFSCREEN_CONTEXT}")

# NOTE: To keep HEADLESS builds working, do NOT add Qt-dependent sources here,
#       see GUI_SOURCES list below for that.
set(CORE_SOURCES
  src/Feature.cc
  src/FontCache.cc
  src/LibraryInfo.cc
  src/RenderStatistic.cc
  src/core/AST.cc
  src/core/Arguments.cc
  src/core/Assignment.cc
  src/core/BuiltinContext.cc
  src/core/Builtins.cc
  src/core/CSGNode.cc
  src/core/CSGTreeEvaluator.cc
  src/core/CgalAdvNode.cc
  src/core/Children.cc
  src/core/ColorNode.cc
  src/core/ColorUtil.cc
  src/core/Context.cc
  src/core/ContextFrame.cc
  src/core/ContextMemoryManager.cc
  src/core/CsgOpNode.cc
  src/core/CurveDiscretizer.cc
  src/core/DrawingCallback.cc
  src/core/EvaluationSession.cc
  src/core/Expression.cc
  src/core/SkinNode.cc
  src/core/FreetypeRenderer.cc
  src/core/FunctionType.cc
  src/core/GroupModule.cc
  src/core/ImportNode.cc
  src/core/LinearExtrudeNode.cc
  src/core/PathExtrudeNode.cc
  src/core/FilletNode.cc
  src/core/LocalScope.cc
  src/core/ModuleInstantiation.cc
  src/core/NodeDumper.cc
  src/core/NodeVisitor.cc
  src/core/OffsetNode.cc
  src/core/Parameters.cc
  src/core/ProjectionNode.cc
  src/core/RenderNode.cc
  src/core/RenderVariables.cc
  src/core/RotateExtrudeNode.cc
  src/core/ScopeContext.cc
  src/core/Selection.cc
  src/core/Settings.cc
  src/core/SourceFile.cc
  src/core/SourceFileCache.cc
  src/core/StatCache.cc
  src/utils/png_util.cc
  src/core/SurfaceNode.cc
  src/core/TextNode.cc
  src/core/TransformNode.cc
  src/core/Tree.cc
  src/core/UndefType.cc
  src/core/UnicodeIdentifier.cc
  src/core/UserModule.cc
  src/core/Value.cc
  src/core/builtin_functions.cc
  src/core/control.cc
  src/core/HTTPClient.cc
  src/core/AIClient.cc
  src/core/AIService.cc
  src/core/customizer/Annotation.cc
  src/core/customizer/CommentParser.cc
  src/core/customizer/ParameterObject.cc
  src/core/customizer/ParameterSet.cc
  src/core/function.cc
  src/core/module.cc
  src/core/DragPatch.cc
  src/core/node.cc
  src/core/parsersettings.cc
  src/core/primitives.cc
  src/core/progress.cc
  src/ext/libtess2/Source/bucketalloc.c
  src/ext/libtess2/Source/dict.c
  src/ext/libtess2/Source/geom.c
  src/ext/libtess2/Source/mesh.c
  src/ext/libtess2/Source/priorityq.c
  src/ext/libtess2/Source/sweep.c
  src/ext/libtess2/Source/tess.c
  src/ext/lodepng/lodepng.cpp
  src/geometry/ClipperUtils.cc
  src/geometry/Geometry.cc
  src/geometry/GeometryCache.cc
  src/geometry/GeometryEvaluator.cc
  src/geometry/GeometryUtils.cc
  src/geometry/PolySet.cc
  src/geometry/PolySetBuilder.cc
  src/geometry/PolySetUtils.cc
  src/geometry/Polygon2d.cc
  src/geometry/Barcode1d.cc
  src/geometry/boolean_utils.cc
  src/geometry/skin.cc
  src/geometry/linalg.cc
  src/geometry/linear_extrude.cc
  src/geometry/rotate_extrude.cc
  src/geometry/organic_resample.cc
  src/geometry/nurbs/NurbsSpec.cc
  src/geometry/nurbs/NurbsCage.cc
  src/geometry/nurbs/NurbsEvaluate.cc
  src/geometry/nurbs/NurbsPatch.cc
  src/geometry/facing_check.cc
  src/geometry/drc_mesh.cc
  src/geometry/slope_check.cc
  src/glview/Camera.cc
  src/glview/ColorMap.cc
  src/glview/CsgInfo.cc
  src/glview/OffscreenContextFactory.cc
  src/glview/RenderSettings.cc
  src/glview/preview/CSGTreeNormalizer.cc
  src/handle_dep.cc
  src/io/DxfData.cc
  src/io/dxfdim.cc
  src/io/export.cc
  src/io/export_dxf.cc
  src/io/export_obj.cc
  src/io/export_off.cc
  src/io/export_param.cc
  src/io/export_ps.cc
  src/io/export_foldable.cc
  src/io/export_pdf.cc
  src/io/export_stl.cc
  src/io/export_svg.cc
  src/io/export_gcode.cc
  src/io/export_step.cc
  src/io/export_pov.cc
  src/io/export_param.cc
  src/io/export_wrl.cc
  src/io/fileutils.cc
  src/io/import_json.cc
  src/io/import_obj.cc
  src/io/import_off.cc
  src/io/import_stl.cc
  src/io/import_step.cc
  src/io/StepKernel.cc
  src/io/import_svg.cc
  src/platform/PlatformUtils.cc
  src/utils/StackCheck.h
  src/utils/calc.cc
  src/utils/degree_trig.cc
  src/utils/hash.cc
  src/utils/printutils.cc
  src/utils/svg.cc
  src/utils/vector_math.cc
  src/utils/version_check.h
  src/genlang/genlang.cc
  ${LIB3MF_SOURCES}
  ${PLATFORM_SOURCES}
  ${FLEX_openscad_lexer_OUTPUTS}
  ${BISON_openscad_parser_OUTPUTS}
  ${FLEX_comment_lexer_OUTPUTS}
  ${BISON_comment_parser_OUTPUTS})

if(EXPERIMENTAL AND ENABLE_CGAL)
  list(APPEND CORE_SOURCES
  src/core/RoofNode.cc
  src/geometry/roof_ss.cc
  src/geometry/roof_vd.cc
)
endif()

set(CGAL_SOURCES
  src/geometry/cgal/cgalutils.cc
  src/geometry/cgal/cgalutils-applyops.cc
  src/geometry/cgal/cgalutils-applyops-minkowski.cc
  src/geometry/cgal/cgalutils-closed.cc
  src/geometry/cgal/cgalutils-convex.cc
  src/geometry/cgal/cgalutils-kernel.cc
  src/geometry/cgal/cgalutils-mesh.cc
  src/geometry/cgal/cgalutils-orient.cc
  src/geometry/cgal/cgalutils-polyhedron.cc
  src/geometry/cgal/cgalutils-project.cc
  src/geometry/cgal/cgalutils-tess.cc
  src/geometry/cgal/cgalutils-triangulate.cc
  src/geometry/cgal/CGALNefGeometry.cc
  src/geometry/cgal/CGALCache.cc
  src/io/export_nef.cc
  src/io/import_nef.cc
  )

set(MANIFOLD_SOURCES
  src/geometry/manifold/ManifoldGeometry.cc
  src/geometry/manifold/manifoldutils.cc
  src/geometry/manifold/manifold-applyops.cc
  src/geometry/manifold/Polygon2d-manifold.cc
)

set(MANIFOLD_CGAL_SOURCES
  src/geometry/manifold/manifold-applyops-minkowski.cc
)

if(USE_BUILTIN_CLIPPER2)
  set(CLIPPER2_UTILS OFF)
  set(CLIPPER2_EXAMPLES OFF)
  set(CLIPPER2_TESTS OFF)
  add_subdirectory("submodules/Clipper2/CPP" EXCLUDE_FROM_ALL)
  set(Clipper2_FOUND "YES")
  if(NOT TARGET Clipper2::Clipper2)
    add_library(Clipper2::Clipper2 ALIAS Clipper2)
  endif()
  message(STATUS "Clipper2 submodule")
else()
  find_package(Clipper2 REQUIRED)
  message(STATUS "Clipper2: ${Clipper2_VERSION}")
endif()
target_link_libraries(OpenSCADLibInternal PUBLIC Clipper2::Clipper2)
target_link_libraries(svg PUBLIC Clipper2::Clipper2)

if(ENABLE_MANIFOLD)
  if(NOT DEFINED MANIFOLD_PAR)
    # Note: currently only Manifold-related code makes use of TBB parallelization
    # ("exact" CGAL numerics are not thread-safe)
    target_compile_options(OpenSCADLibInternal PUBLIC
      -DENABLE_TBB
    )
    find_package(TBB)
    if (NOT TBB_FOUND AND PKG_CONFIG_FOUND)
      pkg_check_modules(TBB tbb REQUIRED)
      # add_library(TBB::tbb UNKNOWN IMPORTED)
      set_target_properties(TBB::tbb
        PROPERTIES INTERFACE_INCLUDE_DIRECTORIES "${TBB_INCLUDE_DIRS}")
      set_target_properties(TBB::tbb
        PROPERTIES INTERFACE_LINK_LIBRARIES "${TBB_LINK_LIBRARIES}")
      list(GET TBB_LINK_LIBRARIES 0 TBB_IMPORTED_LOCATION)
      set_target_properties(TBB::tbb
        PROPERTIES IMPORTED_LOCATION "${TBB_IMPORTED_LOCATION}")
    endif()
    message(STATUS "TBB: ${TBB_VERSION}")
    target_link_libraries(OpenSCADLibInternal PUBLIC TBB::tbb)

    set(MANIFOLD_PAR ON CACHE BOOL "Parallel backend" FORCE)
  endif()

  set(MANIFOLD_PYBIND OFF)
  set(MANIFOLD_TEST OFF)
  if(USE_BUILTIN_MANIFOLD)
    if(CMAKE_UNITY_BUILD)
      set(CMAKE_UNITY_BUILD OFF)
      add_subdirectory(submodules/manifold EXCLUDE_FROM_ALL)
      set(CMAKE_UNITY_BUILD ON)
    else()
      add_subdirectory(submodules/manifold EXCLUDE_FROM_ALL)
    endif()
    message(STATUS "manifold submodule: ${MANIFOLD_VERSION}")
  else()
    find_package(manifold REQUIRED)
    message(STATUS "manifold: ${manifold_VERSION}")
  endif()
  target_link_libraries(OpenSCADLibInternal PUBLIC manifold::manifold)
  add_sanitizers(manifold)

  if (USE_MANIFOLD_TRIANGULATOR)
    target_compile_definitions(OpenSCADLibInternal PUBLIC USE_MANIFOLD_TRIANGULATOR)
  endif()
  if (USE_MANIFOLD_MINKOWSKI)
    target_compile_definitions(OpenSCADLibInternal PUBLIC USE_MANIFOLD_MINKOWSKI)
  endif()
  if (USE_POLYSET_FOR_CGAL)
    target_compile_definitions(OpenSCADLibInternal PUBLIC USE_POLYSET_FOR_CGAL)
  endif()
endif()

#
# Offscreen OpenGL context source code
#
if(NULLGL)
  message(STATUS "NULLGL is set. Overriding OpenGL(TM) settings")
  set(OFFSCREEN_SOURCES
    src/glview/Renderer.cc
    src/glview/NULLGL.cc # contains several 'nullified' versions of above .cc files
    src/glview/OffscreenView.cc
    src/glview/OffscreenContextNULL.cc
    src/io/export_png.cc
    src/io/imageutils.cc
    ${IMPORT_CDR_SOURCES})
else()
  set(OFFSCREEN_SOURCES
    src/glview/OpenGLContext.cc
    src/glview/fbo.cc
    src/glview/Renderer.cc
    src/glview/ShaderUtils.cc
    src/glview/system-gl.cc
    src/glview/VBOBuilder.cc
    src/glview/VertexState.cc
    src/glview/VBORenderer.cc
    src/glview/GLView.cc
    src/glview/hershey.cc
    src/glview/OffscreenView.cc
    src/glview/PolySetRenderer.cc
    src/glview/preview/OpenCSGRenderer.cc
    src/glview/preview/ThrownTogetherRenderer.cc
    src/io/export_png.cc
    src/io/imageutils.cc
    ${IMPORT_CDR_SOURCES}
    ${GLEW_SOURCES})
  if(NOT USE_POLYSET_FOR_CGAL)
    list(APPEND OFFSCREEN_SOURCES
      src/glview/cgal/CGALRenderer.cc)
  endif()
endif()


if(UNIX AND (NOT APPLE) AND (NOT HEADLESS))
  set(PLATFORM_INPUT_DRIVER_SOURCES src/gui/input/JoystickInputDriver.cc)
  target_compile_definitions(OpenSCADLibInternal PUBLIC ENABLE_JOYSTICK)
endif()

set(INPUT_DRIVER_SOURCES
  ${PLATFORM_INPUT_DRIVER_SOURCES}
  ${INPUT_DRIVER_HIDAPI_SOURCES}
  ${INPUT_DRIVER_SPNAV_SOURCES}
  ${INPUT_DRIVER_DBUS_SOURCES})

set(GUI_SOURCES
  ${GUI_SOURCES}
  src/openscad_gui.cc
  src/gui/AutoUpdater.cc
  src/gui/GeometryWorker.cc
  src/gui/CSGWorker.cc
  src/gui/ViewportControl.cc
  src/gui/Console.cc
  src/gui/Dock.cc
  src/gui/Editor.cc
  src/gui/ErrorLog.cc
  src/gui/EventFilter.h
  src/gui/Export3mfDialog.cc
  src/gui/ExportGcodeDialog.cc
  src/gui/ExportPdfDialog.cc
  src/gui/LoadShareDesignDialog.cc
  src/gui/ShareDesignDialog.cc
  src/gui/ExportSvgDialog.cc
  src/gui/OctoPrintApiKeyDialog.cc
  src/gui/FontListTableView.cc
  src/gui/InitConfigurator.cc
  src/gui/ImportUtils.cc
  src/gui/LaunchingScreen.cc
  src/gui/LibraryInfoDialog.cc
  src/gui/MainWindow.cc
  src/gui/Measurement.cc
  src/gui/Animate.cc
  src/gui/FontList.cc
  src/gui/ColorList.cc
  src/gui/ColorLabel.cc
  src/gui/ColorLayout.cc
  src/gui/EditorColorMap.cc
  src/gui/MouseSelector.cc
  src/gui/OctoPrint.cc
  src/gui/OpenCSGWarningDialog.cc
  src/gui/OpenSCADApp.cc
  src/gui/Preferences.cc
  src/gui/PrintInitDialog.cc
  src/gui/PrintService.cc
  src/gui/ExternalToolInterface.cc
  src/gui/ProgressWidget.cc
  src/gui/RubberBandManager.cc
  src/gui/QGLView.cc
  src/gui/QGLView2.cc
  src/gui/QSettingsCached.cc
  src/gui/QWordSearchField.cc
  src/gui/ScadApi.cc
  src/gui/PythonApi.cc
  src/gui/ScadLexer.cc
  src/gui/ScintillaEditor.cc
  src/gui/SettingsWriter.cc
  src/gui/TabManager.cc
  src/gui/UnsavedChangesDialog.cc
  src/gui/UIUtils.cc
  src/gui/WindowManager.cc
  src/gui/IgnoreWheelWhenNotFocused.cc
  src/gui/input/AxisConfigWidget.cc
  src/gui/input/ButtonConfigWidget.cc
  src/gui/input/MouseConfigWidget.cc
  src/gui/input/InputDriver.cc
  src/gui/input/InputDriverManager.cc
  src/gui/input/InputEventMapper.cc
  src/gui/parameter/GroupWidget.cc
  src/gui/parameter/ParameterCheckBox.cc
  src/gui/parameter/ParameterComboBox.cc
  src/gui/parameter/ParameterSlider.cc
  src/gui/parameter/ParameterSpinBox.cc
  src/gui/parameter/ParameterText.cc
  src/gui/parameter/ParameterVector.cc
  src/gui/parameter/ParameterVirtualWidget.cc
  src/gui/parameter/ParameterPyQtWidget.cc
  src/gui/parameter/ParameterWidget.cc
  src/gui/ai/AIDock.cc
  src/gui/ai/ChatWidget.cc
  src/gui/ai/ChatInputEdit.cc
  src/gui/ai/ViewportGrabber.cc
  ${INPUT_DRIVER_SOURCES}
  )

# header-only code
set(GUI_HEADER_ONLY
  src/gui/AboutDialog.h
  src/gui/Network.h
  src/gui/NetworkSignal.h
)

# To be added in Source for QtCreator to show them in project tree
set(GUI_HEADERS
    src/gui/Animate.h
    src/gui/AppleEvents.h
    src/gui/AutoUpdater.h
    src/gui/GeometryWorker.h
    src/gui/Console.h
    src/gui/Dock.h
    src/gui/Editor.h
    src/gui/ErrorLog.h
    src/gui/EventFilter.h
    src/gui/LoadShareDesignDialog.h
    src/gui/ShareDesignDialog.h
    src/gui/Export3mfDialog.h
    src/gui/ExportPdfDialog.h
    src/gui/ExportSvgDialog.h
    src/gui/OctoPrintApiKeyDialog.h
    src/gui/FontList.h
    src/gui/ColorList.h
    src/gui/ColorLabel.h
    src/gui/ColorLayout.h
    src/gui/FontListTableView.h
    src/gui/IgnoreWheelWhenNotFocused.h
    src/gui/ImportUtils.h
    src/gui/InitConfigurator.h
    src/gui/LaunchingScreen.h
    src/gui/LibraryInfoDialog.h
    src/gui/MainWindow.h
    src/gui/MouseSelector.h
    src/gui/Network.h
    src/gui/NetworkSignal.h
    src/gui/OctoPrint.h
    src/gui/OpenCSGWarningDialog.h
    src/gui/OpenSCADApp.h
    src/gui/Preferences.h
    src/gui/PrintInitDialog.h
    src/gui/PrintService.h
    src/gui/ProgressWidget.h
    src/gui/RubberBandManager.h
    src/gui/QGLView.h
    src/gui/QSettingsCached.h
    src/gui/QWordSearchField.h
    src/gui/ScadApi.h
    src/gui/ScadLexer.h
    src/gui/ScintillaEditor.h
    src/gui/SettingsWriter.h
    src/gui/TabManager.h
    src/gui/UnsavedChangesDialog.h
    src/gui/UIUtils.h
    src/gui/ViewportControl.h
    src/gui/WindowManager.h
    src/gui/qt-obsolete.h
    src/gui/qtgettext.h
    src/gui/AboutDialog.h
    src/gui/parameter/GroupWidget.h
    src/gui/parameter/ParameterCheckBox.h
    src/gui/parameter/ParameterComboBox.h
    src/gui/parameter/ParameterSlider.h
    src/gui/parameter/ParameterSpinBox.h
    src/gui/parameter/ParameterText.h
    src/gui/parameter/ParameterVector.h
    src/gui/parameter/ParameterVirtualWidget.h
    src/gui/parameter/ParameterWidget.h
    src/gui/ai/AIDock.h
    src/gui/ai/ChatWidget.h
    src/gui/ai/DiffDialog.h
    src/gui/ai/CollapsibleBubble.h
    src/gui/ai/ChatInputEdit.h
)

# To be added in Source for QtCreator to show them in project tree
set(GUI_UIS
    ${GUI_UIS}
    src/gui/ai/ChatWidget.ui
    src/gui/AboutDialog.ui
    src/gui/Animate.ui
    src/gui/Console.ui
    src/gui/ErrorLog.ui
    src/gui/Export3mfDialog.ui
    src/gui/ExportPdfDialog.ui
    src/gui/ShareDesignDialog.ui
    src/gui/LoadShareDesignDialog.ui
    src/gui/ExportSvgDialog.ui
    src/gui/OctoPrintApiKeyDialog.ui
    src/gui/FontList.ui
    src/gui/ColorList.ui
    src/gui/LaunchingScreen.ui
    src/gui/LibraryInfoDialog.ui
    src/gui/MainWindow.ui
    src/gui/OpenCSGWarningDialog.ui
    src/gui/Preferences.ui
    src/gui/PrintInitDialog.ui
    src/gui/ProgressWidget.ui
    src/gui/ViewportControl.ui
    src/gui/input/AxisConfigWidget.ui
    src/gui/input/ButtonConfigWidget.ui
    src/gui/input/MouseConfigWidget.ui
    src/gui/parameter/ParameterCheckBox.ui
    src/gui/parameter/ParameterComboBox.ui
    src/gui/parameter/ParameterDescriptionWidget.ui
    src/gui/parameter/ParameterSlider.ui
    src/gui/parameter/ParameterSpinBox.ui
    src/gui/parameter/ParameterText.ui
    src/gui/parameter/ParameterVector.ui
    src/gui/parameter/ParameterWidget.ui
)

if (ENABLE_MANIFOLD)
  target_compile_definitions(OpenSCADLibInternal PUBLIC ENABLE_MANIFOLD)
  list(APPEND Sources ${MANIFOLD_SOURCES})
endif()
if (ENABLE_CGAL)
  list(APPEND Sources ${CGAL_SOURCES})
endif()
if (ENABLE_MANIFOLD AND ENABLE_CGAL)
  list(APPEND Sources ${MANIFOLD_CGAL_SOURCES})
endif()
if (ENABLE_OCCT)
  # Exact B-Rep geometry (BRepGeometry) and exact STEP export.
  find_package(OpenCASCADE CONFIG REQUIRED)
  message(STATUS "OpenCASCADE: ${OpenCASCADE_VERSION}")
  set(OCCT_TOOLKITS TKernel TKMath TKG2d TKG3d TKGeomBase TKGeomAlgo TKBRep TKTopAlgo TKPrim
    TKBO TKBool TKShHealing TKMesh TKOffset TKXSBase)
  if (TARGET TKDESTEP)
    # OCCT >= 7.8 bundles all STEP toolkits into TKDESTEP
    list(APPEND OCCT_TOOLKITS TKDESTEP)
  else()
    list(APPEND OCCT_TOOLKITS TKSTEP TKSTEPBase TKSTEPAttr TKSTEP209)
  endif()
  target_include_directories(OpenSCADLibInternal SYSTEM PUBLIC ${OpenCASCADE_INCLUDE_DIR})
  target_link_libraries(OpenSCADLibInternal PUBLIC ${OCCT_TOOLKITS})
  target_compile_definitions(OpenSCADLibInternal PUBLIC ENABLE_OCCT)
   set_source_files_properties(src/geometry/brep/ExactShape.cc src/geometry/nurbs/NurbsBRep.cc
     PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
  list(APPEND Sources src/geometry/brep/BRepGeometry.cc src/geometry/brep/ExactShape.cc
    src/geometry/nurbs/NurbsBRep.cc)
endif()
list(APPEND Sources
  src/openscad.cc
  ${CORE_SOURCES}
  ${OFFSCREEN_SOURCES}
)

set_source_files_properties(
  # flex and bison tends to generate many macros, which does not work well with
  # unity build
  ${FLEX_openscad_lexer_OUTPUTS}
  ${BISON_openscad_parser_OUTPUTS}
  ${FLEX_comment_lexer_OUTPUTS}
  ${BISON_comment_parser_OUTPUTS}
  # manifold uses a lot of anonymous namespaces.
  # unity build will cause naming conflict for functions inside those namespaces.
  ${MANIFOLD_SOURCES}
  # files using opengl does not work well with unity build, again due to the
  # macros
  ${OFFSCREEN_SOURCES}
  ${PLATFORM_SOURCES}
  src/glview/OffscreenContextFactory.cc
  src/glview/RenderSettings.cc
  src/glview/Camera.cc
  src/glview/ColorMap.cc
  src/glview/preview/CSGTreeNormalizer.cc
  src/gui/QGLView.cc
  src/gui/QGLView2.cc
  # spnv.h references Xlib.h
  src/gui/input/SpaceNavInputDriver.cc
  # _USE_MATH_DEFINES should be defined before the first include of cmath,
  # unity build will violate this so we just exclude them
  src/core/BuiltinContext.cc
  src/geometry/roof_vd.cc
  src/geometry/manifold/manifold-applyops-minkowski.cc
  src/io/DxfData.cc
  src/utils/calc.cc
  src/utils/degree_trig.cc
  PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)

set(RESOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/resources)
if(HEADLESS)
  target_compile_definitions(OpenSCADLibInternal PUBLIC OPENSCAD_NOGUI)
  target_compile_definitions(OpenSCADPy PUBLIC OPENSCAD_NOGUI)
  set(ENABLE_GUI_TESTS OFF)
else()
  # Every qrc file added to RESOURCE_FILES must have a matching Q_INIT_RESOURCE() call in main_wrapper.cc
  list(APPEND RESOURCE_FILES
    ${RESOURCE_DIR}/common.qrc
    ${RESOURCE_DIR}/icons-chokusen.qrc
    ${RESOURCE_DIR}/icons-chokusen-dark.qrc
  )
  # GUI_UIS for .ui files to be indexed by Qt Creator despite AUTOUIC usage
  # GUI_HEADERS for .h files to be indexed by Qt Creator despite AUTOUIC usage
  list(APPEND Sources ${GUI_SOURCES} ${GUI_HEADER_ONLY} ${GUI_UIS} ${GUI_HEADERS})
endif()

if(ENABLE_GUI_TESTS)
  set(GUITESTS_HEADERS
    src/guitests/guitests.h
    src/guitests/TestModuleCache.h
    src/guitests/TestTabManager.h
    src/guitests/TestMainWindow.h
    src/guitests/UXTest.h
  )

  set(GUITESTS_SOURCES
    src/guitests/guitests.cc
    src/guitests/TestModuleCache.cc
    src/guitests/TestTabManager.cc
    src/guitests/TestMainWindow.cc
    src/guitests/UXTest.cc
  )

  list(APPEND Sources ${GUITESTS_SOURCES} ${GUITESTS_HEADERS})
  target_compile_definitions(OpenSCADLibInternal PUBLIC ENABLE_GUI_TESTS)
endif()

set(WINDOWS_RESOURCE_PATH ${CMAKE_BINARY_DIR}/pythonscad_win32.rc)
set(MACOSX_BUNDLE_ICON_FILE pythonscad.icns)

if (APPLE)
  list(APPEND RESOURCE_FILES ${RESOURCE_DIR}/mac.qrc)
  list(APPEND RESOURCE_FILES ${RESOURCE_DIR}/icons/${MACOSX_BUNDLE_ICON_FILE})
elseif(WIN32)
  list(APPEND RESOURCE_FILES ${WINDOWS_RESOURCE_PATH})
endif()

file(GLOB_RECURSE TEST_SOURCES
  "src/utils/*_test.cc"
  "src/core/*_test.cc"
  "src/geometry/*_test.cc"
  "src/io/*_test.cc"
  "src/libsvg/*_test.cc"
)
file(GLOB_RECURSE GUI_TEST_SOURCES
  "src/gui/*_test.cc"
)
list(FILTER Sources EXCLUDE REGEX ".*_test[.]cc")
list(REMOVE_ITEM Sources "src/main_wrapper.cc")

if (SORT_BUILD)
  # Build the last modified sources first (to fail fast during development)
  execute_process(
    COMMAND ../scripts/sort_cmake_filelist.sh "${Sources}"
    OUTPUT_VARIABLE Sources)
endif()

target_sources(OpenSCADLibInternal PUBLIC ${RESOURCE_FILES})
target_sources(OpenSCADLibInternal PRIVATE ${Sources})
find_program(SHELL_EXE NAMES sh bash $ENV{SHELL})
add_custom_command(TARGET OpenSCADExe POST_BUILD
    COMMAND "${SHELL_EXE}"
    ARGS "${CMAKE_CURRENT_LIST_DIR}/scripts/translation-make.sh" "${SUFFIX_WITH_DASH}"
    COMMENT "Compiling language files")

if(APPLE AND NOT APPLE_UNIX)
  set_target_properties(OpenSCADExe PROPERTIES
    MACOSX_BUNDLE_INFO_PLIST ${CMAKE_SOURCE_DIR}/Info.plist.in
    MACOSX_BUNDLE TRUE
    MACOSX_BUNDLE_ICON_FILE ${MACOSX_BUNDLE_ICON_FILE}
    MACOSX_BUNDLE_BUNDLE_VERSION ${OPENSCAD_YEAR}.${OPENSCAD_MONTH}.${OPENSCAD_DAY}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${OPENSCAD_YEAR}.${OPENSCAD_MONTH}
    RESOURCE "${RESOURCE_FILES}"
    BUILD_WITH_INSTALL_RPATH TRUE
    INSTALL_RPATH "@executable_path/../Frameworks"
  )
  set(BUNDLE_RESOURCES_DIR ${CMAKE_CURRENT_BINARY_DIR}/${EXECUTABLE_NAME}.app/Contents/Resources)
  set(BUNDLE_FRAMEWORKS_DIR ${CMAKE_CURRENT_BINARY_DIR}/${EXECUTABLE_NAME}.app/Contents/Frameworks)

  # Create pythonscad-python symlink inside the macOS bundle
  add_custom_command(TARGET OpenSCADExe POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E create_symlink ${EXECUTABLE_NAME} ${PYTHON_EXECUTABLE_NAME}
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/${EXECUTABLE_NAME}.app/Contents/MacOS
    COMMENT "Creating ${PYTHON_EXECUTABLE_NAME} symlink in macOS bundle"
  )

  # Bundle Python framework for portability (if Python is enabled)
  if(ENABLE_PYTHON AND Python3_FOUND)
    # Get the Python framework path
    # Python3_LIBRARIES is typically: .../Python.framework/Versions/X.Y/lib/libpython.dylib
    # We need to get to: .../Python.framework
    get_filename_component(PYTHON_FRAMEWORK_DIR "${Python3_LIBRARIES}" DIRECTORY)  # .../lib
    get_filename_component(PYTHON_FRAMEWORK_DIR "${PYTHON_FRAMEWORK_DIR}" DIRECTORY)  # .../3.14
    get_filename_component(PYTHON_FRAMEWORK_DIR "${PYTHON_FRAMEWORK_DIR}" DIRECTORY)  # .../Versions
    get_filename_component(PYTHON_FRAMEWORK_DIR "${PYTHON_FRAMEWORK_DIR}" DIRECTORY)  # .../Python.framework

    # The actual framework library file that the binary links to
    set(PYTHON_FRAMEWORK_LIB "${PYTHON_FRAMEWORK_DIR}/Versions/${Python3_VERSION_MAJOR}.${Python3_VERSION_MINOR}/Python")

    message(STATUS "Bundling Python framework from: ${PYTHON_FRAMEWORK_DIR}")
    message(STATUS "Python framework library: ${PYTHON_FRAMEWORK_LIB}")

    # Copy Python.framework into the app bundle
    add_custom_command(TARGET OpenSCADExe POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E make_directory ${BUNDLE_FRAMEWORKS_DIR}
      COMMAND rm -rf ${BUNDLE_FRAMEWORKS_DIR}/Python.framework
      COMMAND cp -a  ${PYTHON_FRAMEWORK_DIR} ${BUNDLE_FRAMEWORKS_DIR}/Python.framework
      COMMENT "Bundling Python.framework into app bundle for portability"
    )

    # Fix the install name to use @rpath instead of absolute path.
    # Homebrew Python may link as either the framework binary
    # (.../Versions/X.Y/Python) or libpythonX.Y.dylib; rewrite both.
    add_custom_command(TARGET OpenSCADExe POST_BUILD
      COMMAND /bin/sh -c "install_name_tool -change '${PYTHON_FRAMEWORK_LIB}' '@rpath/Python.framework/Versions/${Python3_VERSION_MAJOR}.${Python3_VERSION_MINOR}/Python' '${CMAKE_CURRENT_BINARY_DIR}/${EXECUTABLE_NAME}.app/Contents/MacOS/${EXECUTABLE_NAME}' || true"
      COMMAND /bin/sh -c "install_name_tool -change '${Python3_LIBRARIES}' '@rpath/Python.framework/Versions/${Python3_VERSION_MAJOR}.${Python3_VERSION_MINOR}/Python' '${CMAKE_CURRENT_BINARY_DIR}/${EXECUTABLE_NAME}.app/Contents/MacOS/${EXECUTABLE_NAME}' || true"
      COMMENT "Updating Python library reference to use @rpath"
    )
  endif()

  # Bundle libfive.dylib for portability (if libfive is enabled and built-in)
  if(ENABLE_LIBFIVE AND USE_BUILTIN_LIBFIVE)
    set(LIBFIVE_DYLIB "${CMAKE_BINARY_DIR}/submodules/libfive/libfive/src/libfive.dylib")
    add_custom_command(TARGET OpenSCADExe POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E make_directory ${BUNDLE_FRAMEWORKS_DIR}
      COMMAND ${CMAKE_COMMAND} -E copy_if_different ${LIBFIVE_DYLIB} ${BUNDLE_FRAMEWORKS_DIR}/
      COMMENT "Bundling libfive.dylib into app bundle for portability"
    )
    # Fix the install name to use @rpath instead of the build path
    add_custom_command(TARGET OpenSCADExe POST_BUILD
      COMMAND install_name_tool -change
        ${LIBFIVE_DYLIB}
        @rpath/libfive.dylib
        ${CMAKE_CURRENT_BINARY_DIR}/${EXECUTABLE_NAME}.app/Contents/MacOS/${EXECUTABLE_NAME}
      COMMENT "Updating libfive library reference to use @rpath"
    )
  endif()

  file(COPY ${CMAKE_SOURCE_DIR}/color-schemes DESTINATION ${BUNDLE_RESOURCES_DIR})
  file(COPY ${CMAKE_SOURCE_DIR}/examples DESTINATION ${BUNDLE_RESOURCES_DIR})
  file(COPY ${CMAKE_SOURCE_DIR}/fonts DESTINATION ${BUNDLE_RESOURCES_DIR})
  file(COPY ${CMAKE_SOURCE_DIR}/libraries DESTINATION ${BUNDLE_RESOURCES_DIR} PATTERN ".git*" EXCLUDE)
  file(COPY ${CMAKE_SOURCE_DIR}/locale DESTINATION ${BUNDLE_RESOURCES_DIR})
  file(COPY ${CMAKE_SOURCE_DIR}/shaders DESTINATION ${BUNDLE_RESOURCES_DIR})
  file(COPY ${CMAKE_SOURCE_DIR}/templates DESTINATION ${BUNDLE_RESOURCES_DIR})

  if(ENABLE_GUI_TESTS)
    file(COPY
         ${CMAKE_SOURCE_DIR}/tests/data/basic-ux
         ${CMAKE_SOURCE_DIR}/tests/data/libraries
         ${CMAKE_SOURCE_DIR}/tests/data/modulecache-tests
         DESTINATION ${BUNDLE_RESOURCES_DIR}/tests/data)
  endif()

elseif(MINGW)
  set_target_properties(OpenSCADExe PROPERTIES
    LINK_FLAGS "-Wl,--stack,${STACKSIZE}"
  )
  set_property(TARGET OpenSCADLibInternal APPEND_STRING PROPERTY LINK_FLAGS " -municode")
  set_property(TARGET OpenSCADExe APPEND_STRING PROPERTY LINK_FLAGS " -municode")

  # Copy libfive DLLs and Python module to build directory so tests can find them at runtime
  if(ENABLE_LIBFIVE AND USE_BUILTIN_LIBFIVE)
    # Ensure libfive-python and libfive-stdlib targets are built
    add_dependencies(OpenSCADExe libfive-python libfive-stdlib)
    add_custom_command(TARGET OpenSCADExe POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_BINARY_DIR}/submodules/libfive/libfive/src/libfive.dll"
        "${CMAKE_BINARY_DIR}/"
      COMMENT "Copying libfive.dll to build directory for runtime"
    )
    add_custom_command(TARGET OpenSCADExe POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_BINARY_DIR}/submodules/libfive/libfive/stdlib/libfive-stdlib.dll"
        "${CMAKE_BINARY_DIR}/"
      COMMENT "Copying libfive-stdlib.dll to build directory for runtime"
    )
    # Copy libfive Python module to build directory so tests can import it
    add_custom_command(TARGET OpenSCADExe POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_BINARY_DIR}/submodules/libfive/libfive/bind/python/libfive"
        "${CMAKE_BINARY_DIR}/libfive"
      COMMENT "Copying libfive Python module to build directory"
    )
  endif()
elseif(MSVC)
  set_target_properties(OpenSCADExe PROPERTIES
    LINK_FLAGS "-subsystem:windows -ENTRY:mainCRTStartup -stack:${STACKSIZE}"
  )
endif()

if (USE_QT6)
  if(NOT HEADLESS)
    target_link_libraries(OpenSCADLibInternal PUBLIC
      Qt6::Core Qt6::Core5Compat Qt6::Widgets Qt6::Multimedia Qt6::OpenGL Qt6::OpenGLWidgets Qt6::Concurrent Qt6::Network Qt6::Svg
      ${QT6QSCINTILLA_LIBRARY} ${Qt6DBus_LIBRARIES} ${Qt6Gamepad_LIBRARIES}
    )
  endif()
  if(ENABLE_GUI_TESTS)
    target_link_libraries(OpenSCADLibInternal PUBLIC Qt6::Test)
  endif()
  if(MXECROSS)
    target_link_libraries(OpenSCADLibInternal PUBLIC Qt6::QSvgPlugin)
    # Issue #7105 / PR #7118
    # We need to research why libmp3lame has this as a dependency, and why we're pulling in an
    # MP3 library in the first place.
    target_link_libraries(OpenSCADLibInternal PUBLIC mpg123 shlwapi)
  endif()
else()
  if(NOT HEADLESS)
    target_link_libraries(OpenSCADLibInternal PUBLIC
      Qt5::Core Qt5::Widgets Qt5::Multimedia Qt5::OpenGL Qt5::Concurrent Qt5::Network Qt5::Svg
      ${QT5QSCINTILLA_LIBRARY} ${Qt5DBus_LIBRARIES} ${Qt5Gamepad_LIBRARIES}
    )
  endif()
  if(ENABLE_GUI_TESTS)
    target_link_libraries(OpenSCADLibInternal PUBLIC Qt5::Test)
  endif()
  if(MXECROSS)
    target_link_libraries(OpenSCADLibInternal PUBLIC Qt5::QSvgPlugin)
  endif()
endif()

# Configure icon-related files, for release vs nightly
set(_CONFIGURED_SOURCE_TREE_FILES
  ${CMAKE_CURRENT_LIST_DIR}/pythonscad.appdata.xml.in2
  ${RESOURCE_DIR}/icons/pythonscad.desktop
  ${RESOURCE_DIR}/common.qrc
  ${RESOURCE_DIR}/mac.qrc
)
set(_UNWRITABLE_CONFIGURED_FILES "")
set(_UNWRITABLE_CONFIGURED_RM_FILES "")
foreach(_configured_file IN LISTS _CONFIGURED_SOURCE_TREE_FILES)
  if(EXISTS "${_configured_file}")
    set(_check_path "${_configured_file}")
    set(_check_is_directory FALSE)
  else()
    get_filename_component(_check_path "${_configured_file}" DIRECTORY)
    set(_check_is_directory TRUE)
  endif()
  set(_is_writable TRUE)
  if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.29)
    if(NOT IS_WRITABLE "${_check_path}")
      set(_is_writable FALSE)
    endif()
  elseif(UNIX)
    if(_check_is_directory)
      execute_process(COMMAND test -w "${_check_path}" -a -x "${_check_path}" RESULT_VARIABLE _write_test ERROR_QUIET)
    else()
      execute_process(COMMAND test -w "${_check_path}" RESULT_VARIABLE _write_test ERROR_QUIET)
    endif()
    if(NOT _write_test EQUAL 0)
      set(_is_writable FALSE)
    endif()
  elseif(WIN32)
    if(_check_is_directory)
      set(_writability_probe "${_check_path}/.pythonscad_writable_probe")
      execute_process(COMMAND ${CMAKE_COMMAND} -E remove -f "${_writability_probe}" ERROR_QUIET)
      execute_process(
        COMMAND ${CMAKE_COMMAND} -E touch "${_writability_probe}"
        RESULT_VARIABLE _write_test
        ERROR_QUIET
      )
      if(NOT _write_test EQUAL 0)
        set(_is_writable FALSE)
      else()
        execute_process(COMMAND ${CMAKE_COMMAND} -E remove -f "${_writability_probe}" ERROR_QUIET)
      endif()
    else()
      execute_process(
        COMMAND ${CMAKE_COMMAND} -E touch "${_configured_file}"
        RESULT_VARIABLE _write_test
        ERROR_QUIET
      )
      if(NOT _write_test EQUAL 0)
        set(_is_writable FALSE)
      endif()
    endif()
  endif()
  if(_is_writable AND _check_is_directory AND UNIX AND CMAKE_VERSION VERSION_GREATER_EQUAL 3.29)
    execute_process(COMMAND test -x "${_check_path}" RESULT_VARIABLE _exec_test ERROR_QUIET)
    if(NOT _exec_test EQUAL 0)
      set(_is_writable FALSE)
    endif()
  endif()
  if(NOT _is_writable)
    if(EXISTS "${_configured_file}")
      set(_detail "${_configured_file}")
      if(UNIX)
        execute_process(
          COMMAND stat -c " (owner: %U)" "${_configured_file}"
          OUTPUT_VARIABLE _owner_detail
          OUTPUT_STRIP_TRAILING_WHITESPACE
          ERROR_QUIET
        )
        if(NOT _owner_detail)
          execute_process(
            COMMAND stat -f " (owner: %Su)" "${_configured_file}"
            OUTPUT_VARIABLE _owner_detail
            OUTPUT_STRIP_TRAILING_WHITESPACE
            ERROR_QUIET
          )
        endif()
        if(_owner_detail)
          string(APPEND _detail "${_owner_detail}")
        endif()
      endif()
      list(APPEND _UNWRITABLE_CONFIGURED_FILES "${_detail}")
      list(APPEND _UNWRITABLE_CONFIGURED_RM_FILES "${_configured_file}")
    else()
      list(APPEND _UNWRITABLE_CONFIGURED_FILES
        "${_configured_file} (cannot create: directory not writable: ${_check_path})")
    endif()
  endif()
endforeach()
if(_UNWRITABLE_CONFIGURED_FILES)
  set(_rm_cmd "")
  foreach(_file IN LISTS _UNWRITABLE_CONFIGURED_RM_FILES)
    string(REPLACE "'" "'\\''" _shell_quoted "${_file}")
    string(PREPEND _shell_quoted "'")
    string(APPEND _shell_quoted "'")
    if(_rm_cmd)
      string(APPEND _rm_cmd " ")
    endif()
    string(APPEND _rm_cmd "${_shell_quoted}")
  endforeach()
  list(JOIN _UNWRITABLE_CONFIGURED_FILES "\n  - " _unwritable_list)
  if(WIN32)
    message(FATAL_ERROR
      "Cannot update generated file(s) in the source tree:\n"
      "  - ${_unwritable_list}\n"
      "Check file permissions or remove read-only attributes and re-run cmake.")
  else()
    if(_UNWRITABLE_CONFIGURED_RM_FILES)
      message(FATAL_ERROR
        "Cannot update generated file(s) in the source tree:\n"
        "  - ${_unwritable_list}\n"
        "This usually means the file(s) are owned by root from a previous privileged build.\n"
        "Remove them and re-run cmake:\n"
        "  rm -f ${_rm_cmd}\n"
        "Avoid running sudo cmake or sudo make in the source tree; use a user-writable build/ directory.")
    else()
      message(FATAL_ERROR
        "Cannot update generated file(s) in the source tree:\n"
        "  - ${_unwritable_list}\n"
        "Fix directory permissions for the paths listed above and re-run cmake.\n"
        "Avoid running sudo cmake or sudo make in the source tree; use a user-writable build/ directory.")
    endif()
  endif()
endif()

configure_file(doc/pythonscad.1.in doc/pythonscad.1)
configure_file(${CMAKE_CURRENT_LIST_DIR}/pythonscad.appdata.xml.in ${CMAKE_CURRENT_LIST_DIR}/pythonscad.appdata.xml.in2)
configure_file(${RESOURCE_DIR}/icons/pythonscad.desktop.in ${RESOURCE_DIR}/icons/pythonscad.desktop)
configure_file(${RESOURCE_DIR}/common.qrc.in ${RESOURCE_DIR}/common.qrc)
configure_file(${RESOURCE_DIR}/mac.qrc.in ${RESOURCE_DIR}/mac.qrc)

# Installation
if(WIN32)
  set(OPENSCAD_BINDIR ".")
  set(OPENSCAD_INSTALL_RESOURCEDIR ".")
else()
  set(OPENSCAD_BINDIR ${CMAKE_INSTALL_BINDIR})
  set(OPENSCAD_INSTALL_RESOURCEDIR ${CMAKE_INSTALL_DATAROOTDIR}/${EXECUTABLE_NAME})
endif()

if(NOT APPLE OR APPLE_UNIX)
  set_target_properties(OpenSCADExe PROPERTIES OUTPUT_NAME ${EXECUTABLE_NAME}${SUFFIX_WITH_DASH})
  install(TARGETS OpenSCADExe RUNTIME DESTINATION "${OPENSCAD_BINDIR}")
  if(ENABLE_PYTHON)
    if(WIN32)
      install(PROGRAMS ${CMAKE_CURRENT_BINARY_DIR}/${PYTHON_EXECUTABLE_NAME}.exe DESTINATION "${OPENSCAD_BINDIR}")
      install(PROGRAMS ${CMAKE_CURRENT_BINARY_DIR}/python.exe DESTINATION "${OPENSCAD_BINDIR}")
    else()
      install(PROGRAMS ${CMAKE_CURRENT_BINARY_DIR}/pythonscad-python DESTINATION "${OPENSCAD_BINDIR}")
    endif()

    # On Windows, the runtime Python deps (currently: IPython 9.x and its
    # transitive deps) are populated into ${CMAKE_BINARY_DIR}/pythonscad-bundled-py
    # by scripts/bundle-runtime-python.sh, invoked from the Windows build
    # workflow ahead of `cmake --install`. CPack then picks the directory
    # up via this install rule and packages it into the ZIP / NSIS
    # installer at the path that `bundledFallbackPaths` in
    # src/python/pyopenscad.cc searches at runtime. OPTIONAL keeps source
    # builds (and any CI flow that hasn't run the bundle script) green --
    # the directory's absence at install time is not a hard error, just
    # means the user falls back to whatever IPython is on their sys.path.
    #
    # AppImage and macOS use a different layout (build-{appimage,macos}-*.yml
    # write the bundle directly into the .AppImage / .app at packaging
    # time via scripts/create_appimage.sh / inline bundle steps, outside
    # `cmake --install`'s view). This rule is therefore Windows-only.
    if(WIN32)
      install(DIRECTORY "${CMAKE_BINARY_DIR}/pythonscad-bundled-py/"
              DESTINATION "lib/pythonscad-bundled-py"
              OPTIONAL)
    endif()
  endif()
  if(WIN32)
    if(ENABLE_PYTHON)
	    if(MXECROSS)
	      # For MXE cross-compilation, install Python runtime from MSYS2 package
	      # This ensures ABI compatibility since the executable was linked against MSYS2 Python

	      # Install all DLLs from ucrt64/bin/ (includes libpython3.13.dll and dependencies)
	      install(DIRECTORY "${PYTHON_MINGW_DEVPATH}/${PYTHON_MINGW_REPODIR}/bin/"
	              DESTINATION "."
	              FILES_MATCHING PATTERN "*.dll")

	      # Install Python standard library and extension modules
	      # Python will search for lib/python3.x/ relative to the DLL location
	      install(DIRECTORY "${PYTHON_MINGW_DEVPATH}/${PYTHON_MINGW_REPODIR}/lib/"
	              DESTINATION "lib")
	    else()
	      # For native MSYS2 Windows builds, an import library generated
	      # from python.org's embeddable DLL (python3XY.dll) is what the
	      # link uses. Ship that same embeddable
	      # stdlib zip and extension modules, not MSYS2's
	      # lib/python3.X tree whose extension suffixes target
	      # libpython3.X.dll.
	      install(DIRECTORY "${PYTHON_EMBED_DEVPATH}/"
	              DESTINATION ".")

	      message(STATUS "Native MSYS2 build: Python runtime will be installed from ${PYTHON_EMBED_DEVPATH}")
	    endif()
    endif()
    if(USE_MIMALLOC AND MI_LINK_SHARED)
      if(CMAKE_SIZEOF_VOID_P EQUAL 8)
        install(FILES ${CMAKE_SOURCE_DIR}/submodules/mimalloc/bin/mimalloc-redirect.dll DESTINATION ".")
      elseif(CMAKE_SIZEOF_VOID_P EQUAL 4)
        install(FILES ${CMAKE_SOURCE_DIR}/submodules/mimalloc/bin/mimalloc-redirect32.dll DESTINATION ".")
      endif()
      install(FILES ${CMAKE_BINARY_DIR}/submodules/mimalloc/mimalloc.dll DESTINATION ".")
    endif()

    # For native MSYS2 Windows builds, bundle runtime DLLs and Qt plugins
    # This is needed because unlike MXE (which uses static linking), MSYS2 uses dynamic linking
    if(NOT MXECROSS)
      # Get the MSYS2 prefix directory
      if(DEFINED ENV{MSYSTEM_PREFIX})
        set(MSYS2_PREFIX "$ENV{MSYSTEM_PREFIX}")
      else()
        set(MSYS2_PREFIX "/ucrt64")
      endif()
      set(MSYS2_BIN_DIR "${MSYS2_PREFIX}/bin")

      # Install Qt platform plugins (required for Qt to start)
      if(USE_QT6)
        set(QT_PLUGINS_DIR "${MSYS2_PREFIX}/share/qt6/plugins")
      else()
        set(QT_PLUGINS_DIR "${MSYS2_PREFIX}/share/qt5/plugins")
      endif()

      # Platform plugin is mandatory
      install(FILES "${QT_PLUGINS_DIR}/platforms/qwindows.dll"
              DESTINATION "platforms")

      # Install style plugins for native look
      install(DIRECTORY "${QT_PLUGINS_DIR}/styles/"
              DESTINATION "styles"
              FILES_MATCHING PATTERN "*.dll")

      # Install image format plugins (for icons, etc.)
      install(DIRECTORY "${QT_PLUGINS_DIR}/imageformats/"
              DESTINATION "imageformats"
              FILES_MATCHING PATTERN "*.dll")

      # Install icon engine plugins (for SVG icons)
      install(DIRECTORY "${QT_PLUGINS_DIR}/iconengines/"
              DESTINATION "iconengines"
              FILES_MATCHING PATTERN "*.dll")

      # Ensure Qt SVG runtime library is bundled (required by SVG plugins)
      if(USE_QT6)
        install(FILES "${MSYS2_BIN_DIR}/Qt6Svg.dll" DESTINATION ".")
      else()
        install(FILES "${MSYS2_BIN_DIR}/Qt5Svg.dll" DESTINATION ".")
      endif()

      # Create qt.conf to tell Qt where to find plugins
      # Without this, Qt won't find the plugins in the non-standard locations
      file(WRITE "${CMAKE_BINARY_DIR}/qt.conf" "[Paths]\nPlugins = .\n")
      install(FILES "${CMAKE_BINARY_DIR}/qt.conf" DESTINATION ".")

      message(STATUS "Native MSYS2 build: Qt plugins will be bundled from ${QT_PLUGINS_DIR}")

      # Use CMake's runtime dependency resolution to find and install required DLLs
      if(CMAKE_VERSION VERSION_GREATER_EQUAL "3.21")
        install(TARGETS OpenSCADExe
          RUNTIME_DEPENDENCY_SET runtime_deps
        )
        install(RUNTIME_DEPENDENCY_SET runtime_deps
          PRE_EXCLUDE_REGEXES
            "api-ms-.*"    # Windows API sets
            "ext-ms-.*"    # Windows extension API sets
          POST_EXCLUDE_REGEXES
            ".*[Ss]ystem32.*"  # System DLLs
            ".*[Ww]indows.*"   # Windows DLLs
          DIRECTORIES
            "${MSYS2_BIN_DIR}"
            "${CMAKE_BINARY_DIR}"
            "${CMAKE_BINARY_DIR}/submodules/libfive/libfive/src"
            "${CMAKE_CURRENT_SOURCE_DIR}/python_embed"
          DESTINATION "."
        )
        message(STATUS "Native MSYS2 build: Runtime DLLs will be bundled from ${MSYS2_BIN_DIR}")

        # Resolve DLL dependencies of Python's embeddable extension
        # modules (_ctypes.pyd, _ssl.pyd, _sqlite3.pyd, ...). The base
        # RUNTIME_DEPENDENCY_SET above only walks OpenSCADExe's import
        # table, which transitively reaches python3xx.dll but NOT
        # libffi-8.dll / libsqlite3-0.dll / libssl-3-x64.dll / etc. --
        # those are loaded by Python at `import ctypes` / `import ssl`
        # / ... time and so are invisible to a static walk of the main
        # exe. Without this scan, `import ctypes` (which IPython does
        # transitively via IPython.utils._process_win32) fails with
        # "DLL load failed while importing _ctypes" on end-user
        # Windows installs that lack MSYS2 globally on PATH.
        #
        # Use an install(CODE) hook so the scan happens AFTER the
        # python.org embeddable distribution has been copied into the
        # staging tree. The embedded interpreter recognizes python.org
        # suffixes such as `.cp314-win_amd64.pyd` / `.pyd`, not MSYS2's
        # ABI-tagged lib-dynload suffixes, so scan the extension modules
        # from the same embeddable distribution that provides the runtime
        # DLL.
        install(CODE "
          set(_msys2_bindir \"${MSYS2_BIN_DIR}\")
          file(GLOB _pyd_files \"\${CMAKE_INSTALL_PREFIX}/*.pyd\")
          if(NOT _pyd_files)
            message(STATUS \"no Python extension modules in \${CMAKE_INSTALL_PREFIX}; skipping dep scan\")
          else()
            if(POLICY CMP0207)
              cmake_policy(PUSH)
              cmake_policy(SET CMP0207 NEW)
            endif()
            file(GET_RUNTIME_DEPENDENCIES
              MODULES \${_pyd_files}
              RESOLVED_DEPENDENCIES_VAR _resolved
              UNRESOLVED_DEPENDENCIES_VAR _unresolved
              PRE_EXCLUDE_REGEXES \"api-ms-.*\" \"ext-ms-.*\"
              POST_EXCLUDE_REGEXES \".*[Ss]ystem32.*\" \".*[Ww]indows.*\"
              DIRECTORIES \"\${_msys2_bindir}\" \"${CMAKE_CURRENT_SOURCE_DIR}/python_embed\"
            )
            if(POLICY CMP0207)
              cmake_policy(POP)
            endif()
            foreach(_dep IN LISTS _resolved)
              get_filename_component(_dep_name \"\${_dep}\" NAME)
              if(EXISTS \"\${CMAKE_INSTALL_PREFIX}/\${_dep_name}\")
                # Already shipped by the embed package or OpenSCADExe scan -- skip.
                continue()
              endif()
              message(STATUS \"Installing Python extension dependency: \${_dep_name}\")
              file(INSTALL \"\${_dep}\" DESTINATION \"\${CMAKE_INSTALL_PREFIX}\")
            endforeach()
            if(_unresolved)
              message(WARNING \"Unresolved Python extension deps: \${_unresolved}\")
            endif()
          endif()
        ")
        message(STATUS "Native MSYS2 build: Python extension modules and DLL deps will be bundled at install time")
      endif()
    endif()
  else()
    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/doc/pythonscad.1 DESTINATION ${CMAKE_INSTALL_MANDIR}/man1 RENAME pythonscad${SUFFIX_WITH_DASH}.1)
    install(FILES ${CMAKE_CURRENT_LIST_DIR}/pythonscad.appdata.xml DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/metainfo RENAME org.pythonscad.PythonSCAD${SUFFIX_WITH_DASH}.appdata.xml)
    if(ENABLE_LIBFIVE AND USE_BUILTIN_LIBFIVE)
      install(FILES ${CMAKE_BINARY_DIR}/submodules/libfive/libfive/src/libfive.so DESTINATION ${CMAKE_INSTALL_LIBDIR})
    endif()
    install(FILES ${RESOURCE_DIR}/icons/pythonscad.desktop DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/applications RENAME org.pythonscad.pythonscad${SUFFIX_WITH_DASH}.desktop)
    # Merge only application/x-openscad into the shared mimeapps.list — never
    # overwrite the whole file (preserves IDE defaults for text/x-python, etc.).
    # Prefer an already-discovered interpreter; otherwise find a host python3
    # independent of ENABLE_PYTHON / find_package(Python3).
    if(Python3_EXECUTABLE)
      set(PYTHONSCAD_HOST_PYTHON3 "${Python3_EXECUTABLE}")
    else()
      find_program(PYTHONSCAD_HOST_PYTHON3 NAMES python3 python REQUIRED)
    endif()
    install(PROGRAMS ${CMAKE_SOURCE_DIR}/scripts/merge-mimeapps-default.py
            DESTINATION ${OPENSCAD_INSTALL_RESOURCEDIR})
    install(CODE "
      # Resolve dataroot/resource dirs against install-time prefix only when relative
      # (absolute CMAKE_INSTALL_DATAROOTDIR must not get CMAKE_INSTALL_PREFIX prepended).
      set(_dataroot \"${CMAKE_INSTALL_DATAROOTDIR}\")
      if(NOT IS_ABSOLUTE \"\${_dataroot}\")
        set(_dataroot \"\${CMAKE_INSTALL_PREFIX}/\${_dataroot}\")
      endif()
      set(_resourcedir \"${OPENSCAD_INSTALL_RESOURCEDIR}\")
      if(NOT IS_ABSOLUTE \"\${_resourcedir}\")
        set(_resourcedir \"\${CMAKE_INSTALL_PREFIX}/\${_resourcedir}\")
      endif()
      set(_mimeapps \"\$ENV{DESTDIR}\${_dataroot}/applications/mimeapps.list\")
      set(_merge_py \"\$ENV{DESTDIR}\${_resourcedir}/merge-mimeapps-default.py\")
      # Prefer the just-installed copy; fall back to the source tree during DESTDIR installs.
      if(NOT EXISTS \"\${_merge_py}\")
        set(_merge_py \"${CMAKE_SOURCE_DIR}/scripts/merge-mimeapps-default.py\")
      endif()
      # Direct prefix installs merge immediately. DESTDIR staging (CPack DEB/RPM,
      # distro package builds) skips writing the shared mimeapps.list so packages
      # do not ship/own it — those paths merge in %post / postinst instead.
      # AppImage sets PYTHONSCAD_MERGE_MIMEAPPS=1 to keep the AppDir default.
      set(_do_merge TRUE)
      if(NOT \"\$ENV{DESTDIR}\" STREQUAL \"\")
        if(NOT \"\$ENV{PYTHONSCAD_MERGE_MIMEAPPS}\" STREQUAL \"1\")
          set(_do_merge FALSE)
        endif()
      endif()
      if(_do_merge)
        execute_process(
          COMMAND \"${PYTHONSCAD_HOST_PYTHON3}\" \"\${_merge_py}\" merge
                  \"\${_mimeapps}\"
                  \"org.pythonscad.pythonscad${SUFFIX_WITH_DASH}.desktop\"
                  \"application/x-openscad\"
          RESULT_VARIABLE _mimeapps_rv
          ERROR_VARIABLE _mimeapps_err
        )
        if(NOT _mimeapps_rv EQUAL 0)
          message(FATAL_ERROR \"Failed to merge mimeapps.list default: \${_mimeapps_err}\")
        endif()
      else()
        message(STATUS \"Skipping mimeapps.list merge under DESTDIR (set PYTHONSCAD_MERGE_MIMEAPPS=1 to force)\")
      endif()
    ")
    install(FILES ${RESOURCE_DIR}/icons/pythonscad.xml DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/mime/packages RENAME ${EXECUTABLE_NAME}.xml)
    install(FILES ${RESOURCE_DIR}/icons/pythonscad-48.png DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/icons/hicolor/48x48/apps RENAME pythonscad.png)
    install(FILES ${RESOURCE_DIR}/icons/pythonscad-64.png DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/icons/hicolor/64x64/apps RENAME pythonscad.png)
    install(FILES ${RESOURCE_DIR}/icons/pythonscad-128.png DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/icons/hicolor/128x128/apps RENAME pythonscad.png)
    install(FILES ${RESOURCE_DIR}/icons/pythonscad-256.png DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/icons/hicolor/256x256/apps RENAME pythonscad.png)
    install(FILES ${RESOURCE_DIR}/icons/pythonscad-512.png DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/icons/hicolor/512x512/apps RENAME pythonscad.png)
  endif()
  install(DIRECTORY ${CMAKE_CURRENT_LIST_DIR}/color-schemes DESTINATION "${OPENSCAD_INSTALL_RESOURCEDIR}")
  install(DIRECTORY ${CMAKE_CURRENT_LIST_DIR}/examples DESTINATION "${OPENSCAD_INSTALL_RESOURCEDIR}")
  install(DIRECTORY ${CMAKE_CURRENT_LIST_DIR}/fonts DESTINATION "${OPENSCAD_INSTALL_RESOURCEDIR}" PATTERN ".uuid" EXCLUDE)
  install(DIRECTORY ${CMAKE_CURRENT_LIST_DIR}/libraries DESTINATION "${OPENSCAD_INSTALL_RESOURCEDIR}" PATTERN ".git*" EXCLUDE)
  install(DIRECTORY ${CMAKE_CURRENT_LIST_DIR}/locale DESTINATION "${OPENSCAD_INSTALL_RESOURCEDIR}" FILES_MATCHING PATTERN "*/LC_MESSAGES/openscad.mo")
  install(DIRECTORY ${CMAKE_CURRENT_LIST_DIR}/shaders DESTINATION "${OPENSCAD_INSTALL_RESOURCEDIR}")
  install(DIRECTORY ${CMAKE_CURRENT_LIST_DIR}/templates DESTINATION "${OPENSCAD_INSTALL_RESOURCEDIR}" FILES_MATCHING PATTERN "*.json")

  if(ENABLE_GUI_TESTS)
    install(DIRECTORY ${CMAKE_CURRENT_LIST_DIR}/tests/data/ DESTINATION ${OPENSCAD_INSTALL_RESOURCEDIR}/tests)
  endif()

else()
  install(TARGETS OpenSCADExe
      BUNDLE DESTINATION ${CMAKE_INSTALL_BINDIR}
  )
endif()

# Packaging: CPACK_* settings should be configured before `include(CPack)`
include(InstallRequiredSystemLibraries)
set(CPACK_PACKAGE_NAME "PythonSCAD")
set(CPACK_PACKAGE_VENDOR "The OpenSCAD and PythonSCAD Developers")
set(CPACK_PACKAGE_VERSION "${OPENSCAD_VERSION}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "The Programmer's Solid 3D CAD Modeler")

# Windows NSIS installer configuration - applies to both cross-compile (MXE) and native builds
if(WIN32)
  set(CPACK_GENERATOR ZIP;NSIS)
  set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY ON)

  # MXE cross-compile uses PACKAGE_ARCH; native builds detect architecture
  if(MXECROSS)
    set(CPACK_SYSTEM_NAME ${PACKAGE_ARCH})
  else()
    set(CPACK_SYSTEM_NAME "windows-x86-64")
  endif()

  # Custom filename format: PythonSCAD-qt6-0.6.0-28-g89c44cac7-windows-x86-64
  # This overrides the default ${CPACK_PACKAGE_NAME}-${CPACK_PACKAGE_VERSION}-${CPACK_SYSTEM_NAME}
  if(DEFINED QT_VERSION_STR)
    set(CPACK_PACKAGE_FILE_NAME "${CPACK_PACKAGE_NAME}-${QT_VERSION_STR}${CPACK_PACKAGE_VERSION}-${CPACK_SYSTEM_NAME}")
  else()
    set(CPACK_PACKAGE_FILE_NAME "${CPACK_PACKAGE_NAME}-${CPACK_PACKAGE_VERSION}-${CPACK_SYSTEM_NAME}")
  endif()

  set(CPACK_PACKAGE_EXECUTABLES "pythonscad;${CPACK_PACKAGE_NAME}")
  set(CPACK_PACKAGE_INSTALL_DIRECTORY "${CPACK_PACKAGE_NAME}")
  set(CPACK_PACKAGE_INSTALL_REGISTRY_KEY "${CPACK_PACKAGE_NAME}")

  if("${CMAKE_VERSION}" VERSION_GREATER_EQUAL "3.22")
    set(CPACK_NSIS_IGNORE_LICENSE_PAGE ON)
  else()
    message(FATAL_ERROR "CPACK_NSIS_IGNORE_LICENSE_PAGE requires cmake 3.22")
  endif()

  # NSIS installer configuration
  set(CPACK_NSIS_DISPLAY_NAME "${CPACK_PACKAGE_NAME}")
  set(CPACK_NSIS_PACKAGE_NAME "${CPACK_PACKAGE_NAME}")

  set(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL ON)

  # Add "Run PythonSCAD" checkbox on finish page
  set(CPACK_NSIS_MUI_FINISHPAGE_RUN "pythonscad.exe")

  # Use our customized NSIS template which implements RequestExecutionLevel user
  # with a custom install-mode page (nsDialogs) and on-demand UAC elevation via
  # ShellExecuteEx runas. CPack's NSIS generator locates the template via
  # cmCPackGenerator::FindTemplate, which searches CMAKE_MODULE_PATH (propagated
  # to CPack as CPACK_MODULE_PATH) before falling back to CMake's bundled template.
  # There is no CPACK_NSIS_TEMPLATE variable -- adding cmake/nsis to the module
  # path is the only way to override the default template.
  list(APPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/cmake/nsis")


  # CPACK_NSIS_DEFINES is emitted at the top level of the generated .nsi file.
  set(CPACK_NSIS_DEFINES "")

  # CPACK_NSIS_EXTRA_PREINSTALL_COMMANDS runs inside the install Section.
  # Shell context and INSTDIR are set by .onInit / InstallModePage_Leave.
  set(CPACK_NSIS_EXTRA_PREINSTALL_COMMANDS "")

  # Extra install commands — conditional per-user/all-users registry and shortcuts
  set(CPACK_NSIS_EXTRA_INSTALL_COMMANDS "\
    !include \\\"..\\\\..\\\\..\\\\nsis-extra-install-commands.nsh\\\"\
  ")

  # Extra uninstall commands — conditional cleanup based on stored install mode
  set(CPACK_NSIS_EXTRA_UNINSTALL_COMMANDS "\
    !include \\\"..\\\\..\\\\..\\\\nsis-extra-uninstall-commands.nsh\\\"\
  ")

  set(CPACK_NSIS_MODIFY_PATH "ON")

elseif(UNIX AND NOT APPLE)
  set(CPACK_GENERATOR RPM;DEB)
  set(CPACK_RPM_COMPONENT_INSTALL OFF)
  set(CPACK_RPM_PACKAGE_SUMMARY "The Programmer's Solid 3D CAD Modeler")
  set(CPACK_RPM_FILE_NAME "pythonscad-${OPENSCAD_YEAR}${OPENSCAD_MONTH}${OPENSCAD_DAY}.x86_64.rpm")
  set(CPACK_RPM_PACKAGE_ARCHITECTURE "x86_64")
  set(CPACK_RPM_PACKAGE_RELEASE 1)
  set(CPACK_RPM_PACKAGE_RELEASE_DIST "Release")
  set(CPACK_RPM_PACKAGE_LICENSE "GPL")
  set(CPACK_RPM_PACKAGE_GROUP  "PythonSCAD designers")
  set(CPACK_RPM_PACKAGE_VENDOR "PythonSCAD designers")
  set(CPACK_RPM_PACKAGE_DESCRIPTION "PythonSCAD RPM Package")
  # Runtime python3 for mimeapps merge hooks (script ships in the package).
  set(CPACK_RPM_PACKAGE_REQUIRES "python3")

  set(CPACK_DEBIAN_PACKAGE_NAME "pythonscad")
  set(CPACK_DEBIAN_FILE_NAME "pythonscad-${OPENSCAD_YEAR}${OPENSCAD_MONTH}${OPENSCAD_DAY}.x86_64.deb")
  set(CPACK_DEBIAN_PACKAGE_VERSION "${OPENSCAD_YEAR}${OPENSCAD_MONTH}${OPENSCAD_DAY}")
  set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE "x86_64")
  set(CPACK_DEBIAN_PACKAGE_MAINTAINER "PythonSCAD designers")
  set(CPACK_DEBIAN_PACKAGE_DESCRIPTION "PythonSCAD Debian Package")
  set(CPACK_DEBIAN_PACKAGE_SECTION "devel")
  set(CPACK_DEBIAN_ARCHIVE_TYPE  "gnutar")
  set(CPACK_DEBIAN_COMPRESSION_TYPE "gzip")
  set(CPACK_DEBIAN_PACKAGE_PRIORITY "optional")
  set(CPACK_DEBIAN_PACKAGE_DEPENDS "python3")
  set(CPACK_DEBIAN_PACKAGE_CONTROL_STRICT_PERMISSION ON)

  # CPack does not use debian/pythonscad.postinst or pythonscad.spec; wire the
  # same merge/remove helpers so DEB/RPM packages still register .scad defaults
  # without shipping the shared applications/mimeapps.list.
  # CPack packages under /usr by default, independently of the configure-time
  # CMAKE_INSTALL_PREFIX (normally /usr/local). Generate maintainer-script
  # paths for the actual package prefix and honor an explicit override.
  if(NOT DEFINED CPACK_PACKAGING_INSTALL_PREFIX)
    set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")
  endif()
  if(IS_ABSOLUTE "${CMAKE_INSTALL_DATAROOTDIR}")
    set(_cpack_dataroot "${CMAKE_INSTALL_DATAROOTDIR}")
  else()
    set(_cpack_dataroot "${CPACK_PACKAGING_INSTALL_PREFIX}/${CMAKE_INSTALL_DATAROOTDIR}")
  endif()
  if(IS_ABSOLUTE "${OPENSCAD_INSTALL_RESOURCEDIR}")
    set(_cpack_resourcedir "${OPENSCAD_INSTALL_RESOURCEDIR}")
  else()
    set(_cpack_resourcedir "${CPACK_PACKAGING_INSTALL_PREFIX}/${OPENSCAD_INSTALL_RESOURCEDIR}")
  endif()
  set(CPACK_MIMEAPPS_LIST "${_cpack_dataroot}/applications/mimeapps.list")
  set(CPACK_MIMEAPPS_MERGE_SCRIPT "${_cpack_resourcedir}/merge-mimeapps-default.py")
  set(CPACK_MIMEAPPS_DESKTOP_ID "org.pythonscad.pythonscad${SUFFIX_WITH_DASH}.desktop")
  # Basenames must be postinst/prerm for CPACK_DEBIAN_PACKAGE_CONTROL_EXTRA.
  file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/cpack-debian")
  configure_file("${CMAKE_SOURCE_DIR}/cmake/cpack/mimeapps-postinst.sh.in"
                 "${CMAKE_BINARY_DIR}/cpack-debian/postinst" @ONLY)
  configure_file("${CMAKE_SOURCE_DIR}/cmake/cpack/mimeapps-prerm.sh.in"
                 "${CMAKE_BINARY_DIR}/cpack-debian/prerm" @ONLY)
  set(CPACK_DEBIAN_PACKAGE_CONTROL_EXTRA
      "${CMAKE_BINARY_DIR}/cpack-debian/postinst;${CMAKE_BINARY_DIR}/cpack-debian/prerm")
  set(CPACK_RPM_POST_INSTALL_SCRIPT_FILE "${CMAKE_BINARY_DIR}/cpack-debian/postinst")
  set(CPACK_RPM_PRE_UNINSTALL_SCRIPT_FILE "${CMAKE_BINARY_DIR}/cpack-debian/prerm")

endif()
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/COPYING")
# None of config time variables are available for CPACK_PROJECT_CONFIG_FILE, so we configure it now with values.
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/cmake/Modules/openscad_cpack.cmake.in"
               "${CMAKE_BINARY_DIR}/openscad_cpack.cmake" @ONLY)
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/cmake/nsis/extra-install-commands.nsh.in"
               "${CMAKE_BINARY_DIR}/nsis-extra-install-commands.nsh" @ONLY)
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/cmake/nsis/extra-uninstall-commands.nsh.in"
               "${CMAKE_BINARY_DIR}/nsis-extra-uninstall-commands.nsh" @ONLY)
# CPACK_PROJECT_CONFIG_FILE is for configuring CPack-generator specific settings
set(CPACK_PROJECT_CONFIG_FILE "${CMAKE_BINARY_DIR}/openscad_cpack.cmake")
set(CPACK_THREADS 0)
if (MXECROSS)
	get_target_property(TARGET_LIBRARIES OpenSCADLibInternal LINK_LIBRARIES)
  LIST(FILTER TARGET_LIBRARIES EXCLUDE REGEX .*libdouble-conversion.a )
  set_property(TARGET OpenSCADLibInternal PROPERTY LINK_LIBRARIES  ${TARGET_LIBRARIES} )
  get_target_property(TARGET_LIBRARIES2 OpenSCADLibInternal LINK_LIBRARIES)
endif()

if(ENABLE_TESTS)
  find_package(Catch2 3 QUIET)

  # Note: Since Catch2 is only used for testing, we install it via Homebrew.
  # However, we need to temporarily re-enable searching in Homebrew for this to work.
  if(NOT Catch2_FOUND AND APPLE)
    set(CMAKE_IGNORE_PREFIX_PATH_BACKUP "${CMAKE_IGNORE_PREFIX_PATH}")
    set(CMAKE_IGNORE_PREFIX_PATH "")
    list(APPEND CMAKE_PREFIX_PATH "/opt/homebrew")
    find_package(Catch2 3 QUIET)
    set(CMAKE_IGNORE_PREFIX_PATH "${CMAKE_IGNORE_PREFIX_PATH_BACKUP}")
  endif()

  if(NOT Catch2_FOUND)
    find_package(Catch2 3)
  endif()

  enable_testing()

  if(Catch2_FOUND)
    message(STATUS "Configuring OpenSCAD Unit Tests")

    # If you see a line like this:
    # /usr/bin/ld: error in /usr/lib/libCatch2.a(catch_approx.cpp.o)(.sframe); no .sframe will be created
    # You can ignore it. Something about incompatibility with POSITION_INDEPENDENT_CODE
    # and how the system Catch2 static library is compiled. It should be fine.

    #    add_executable(OpenSCADUnitTests ${TEST_SOURCES})
    #target_link_libraries(OpenSCADUnitTests PRIVATE Catch2::Catch2WithMain OpenSCADLibInternal)
    #include(CTest)
    #include(Catch)
    #catch_discover_tests(OpenSCADUnitTests ADD_TAGS_AS_LABELS)
  else()
    message(WARNING "Catch2 3 was not found. OpenSCADUnitTests will not be built.")
  endif()

  add_subdirectory(tests)
endif()

if(OFFLINE_DOCS)
  add_subdirectory(resources)
endif()

configure_file(${RESOURCE_DIR}/pythonscad_win32.rc.in
	       ${CMAKE_BINARY_DIR}/pythonscad_win32.rc)
include(CPack)

add_sanitizers(OpenSCADLibInternal)

if(INFO)
  include("cmake/Modules/info.cmake")
endif()
