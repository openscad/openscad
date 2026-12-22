# instructions - see ../doc/testing.md

#set(DEBUG_OSCD 1) # print debug info during cmake

cmake_minimum_required(VERSION 3.21)
# Explicitly use new include policy to avoid globally shadowing included modules
# https://cmake.org/cmake/help/latest/policy/CMP0017.html
cmake_policy(SET CMP0017 NEW)
cmake_policy(SET CMP0057 NEW) # Interpret IN_LIST
cmake_policy(SET CMP0070 NEW) # Allow relative paths for file(GENERATE ...)

option(USE_IMAGE_COMPARE_PY "Use built-in image_compare.py" ON)

# Use variables for common paths, to reduce line lengths.

project(OpenSCADTests)
enable_testing()

# A dedicated GL harness is needed to change schemes on the same live renderer.
# Separate CLI PNG exports cannot detect stale vertex buffers (issues #1203/#1204).
if(TARGET OpenSCADLibInternal AND NOT NULLGL AND NOT CMAKE_SYSTEM_NAME STREQUAL "Emscripten")
  add_executable(render-color-scheme-test render_color_scheme_test.cc)
  target_link_libraries(render-color-scheme-test PRIVATE OpenSCADLibInternal svg)
  # The inherited Windows resource file resolves scripts/winmanifest.xml from the repo root.
  target_include_directories(render-color-scheme-test PRIVATE ${CMAKE_SOURCE_DIR})
  # Python support changes node layouts but its definition is private to the library.
  # Match all library definitions so the native test uses the same class ABI.
  target_compile_definitions(render-color-scheme-test PRIVATE
    "$<TARGET_PROPERTY:OpenSCADLibInternal,COMPILE_DEFINITIONS>")
  get_target_property(_RENDER_COLOR_CXX_STANDARD OpenSCADLibInternal CXX_STANDARD)
  set_target_properties(render-color-scheme-test PROPERTIES
    CXX_STANDARD ${_RENDER_COLOR_CXX_STANDARD} CXX_STANDARD_REQUIRED ON)
  if(WIN32)
    # Share the application's staged Python/libfive DLLs and software OpenGL runtime.
    add_dependencies(render-color-scheme-test OpenSCADExe)
    set_target_properties(render-color-scheme-test PROPERTIES
      RUNTIME_OUTPUT_DIRECTORY "$<TARGET_FILE_DIR:OpenSCADExe>")
  endif()
  add_test(NAME render-color-scheme CONFIGURATIONS Default
    COMMAND render-color-scheme-test ${CMAKE_SOURCE_DIR})
  if(EXPERIMENTAL)
    add_test(NAME render-color-scheme-indexing CONFIGURATIONS Default
      COMMAND render-color-scheme-test ${CMAKE_SOURCE_DIR} --indexing)
  endif()
endif()

# Very commonly used cmake-provided paths
set(CBD ${CMAKE_BINARY_DIR}) # build top level
set(CSD ${CMAKE_SOURCE_DIR}) # project top level
set(CCBD ${CMAKE_CURRENT_BINARY_DIR}) # tests build dir
set(CCSD ${CMAKE_CURRENT_SOURCE_DIR}) # tests source dir

function(disable_tests_safe)
    # Only disable tests that actually exist
    set(EXISTING_TESTS)
    foreach(test_name IN LISTS ARGN)
        if(TEST ${test_name})
            list(APPEND EXISTING_TESTS ${test_name})
        endif()
    endforeach()

    # Disable existing tests
    if(EXISTING_TESTS)
        set_tests_properties(${EXISTING_TESTS} PROPERTIES DISABLED TRUE)
    endif()
endfunction()

# When configuring OpenSCADTests as a top-level project, we
# expect a self-contained OpenSCAD installation to exist.
# The location can be specified via the OPENSCAD_BINARY CMake or
# environment variable.
if(PROJECT_IS_TOP_LEVEL)
   message(STATUS "Configuring tests as a top-level project")
  if(EXISTS "$ENV{OPENSCAD_BINARY}")
    set(OPENSCAD_BINPATH "$ENV{OPENSCAD_BINARY}")
  endif()

  # Release builds are typically built against lib3mf and manifold
  option(ENABLE_LIB3MF_TESTS "Enable lib3mf tests" ON)
  option(ENABLE_MANIFOLD_TESTS "Enable manifold tests" ON)
else() # !PROJECT_IS_TOP_LEVEL
  message(STATUS "Configuring tests in a subdirectory")
  # Very commonly used cmake-provided paths
  set(CBD ${CMAKE_BINARY_DIR}) # build top level
  set(CSD ${CMAKE_SOURCE_DIR}) # project top level

  if(APPLE)
    set(OPENSCAD_BINPATH "${CBD}/${EXECUTABLE_NAME}.app/Contents/MacOS/${EXECUTABLE_NAME}")
  elseif (WIN32 OR MXECROSS)
    set(OPENSCAD_BINPATH "${CBD}/openscad.com")
  elseif(EXISTS "${CBD}/bin/openscad${SUFFIX_WITH_DASH}")
    set(OPENSCAD_BINPATH "${CBD}/bin/openscad${SUFFIX_WITH_DASH}")
  else()
    set(OPENSCAD_BINPATH "${CBD}/openscad${SUFFIX_WITH_DASH}")
  endif()

  find_package(Lib3MF QUIET)
  # Disable LIB3MF tests if library was disabled in build
  if(NOT LIB3MF_FOUND)
    # check again via pkgconfig
    if(NOT MSVC)
      find_package(PkgConfig QUIET)
      if (PKG_CONFIG_FOUND)
        pkg_check_modules(LIB3MF lib3MF)
      endif()
    endif()
  endif()
  if(LIB3MF_FOUND)
    set(ENABLE_LIB3MF_TESTS TRUE)
  endif()
  if(ENABLE_MANIFOLD)
    set(ENABLE_MANIFOLD_TESTS TRUE)
  endif()
endif(PROJECT_IS_TOP_LEVEL)

if(PROJECT_IS_TOP_LEVEL)
  if(NOT OPENSCAD_BINPATH)
    message(FATAL_ERROR "OPENSCAD_BINPATH not set")
  elseif(NOT EXISTS "${OPENSCAD_BINPATH}")
    message(STATUS "Couldn't find the OpenSCAD binary: ${OPENSCAD_BINPATH}")
    message(FATAL_ERROR "Please place an OpenSCAD binary at: ${OPENSCAD_BINPATH}")
    unset(OPENSCAD_BINPATH)
  else()
    message(STATUS "Found OpenSCAD binary: ${OPENSCAD_BINPATH}")
  endif()
endif()

if(OPENSCAD_BINPATH)
  list(APPEND CTEST_ENVIRONMENT "OPENSCAD_BINARY=${OPENSCAD_BINPATH}")
  # Argument used for import/export tests
  set(OPENSCAD_EXE_ARG "--openscad=${OPENSCAD_BINPATH}")
endif()

if(PROJECT_IS_TOP_LEVEL)
  if(NOT EXAMPLES_DIR)
    get_filename_component(OPENSCAD_EXE_DIR "${OPENSCAD_BINPATH}" DIRECTORY)
    find_path(EXAMPLES_DIR
      NAMES "Basics/logo.scad"
      HINTS
        "${OPENSCAD_EXE_DIR}/../Resources" # macOS app bundle
        "${OPENSCAD_EXE_DIR}/../share/openscad" # (Linux) package install
        "${OPENSCAD_EXE_DIR}" # Windows install
      PATH_SUFFIXES "examples"
      NO_DEFAULT_PATH
    )
  endif()
else()
  set(EXAMPLES_DIR "${CSD}/examples")
endif()

if (NOT EXISTS "${EXAMPLES_DIR}")
  unset(EXAMPLES_DIR)
  message(WARNING "Examples directory not found, disabling examples tests")
endif()

# Test Data paths
set(TEST_DATA_DIR       "${CCSD}/data")
set(TEST_SCAD_DIR       "${CCSD}/data/scad")
set(TEST_PYTHONSCAD_DIR "${CCSD}/data/pythonscad")
set(TEST_PYTHONSCAD_ECHO_DIR "${CCSD}/data/pythonscad-echo")
set(TEST_PYTHONSCAD_FAILING_DIR "${CCSD}/data/pythonscad-failing")
set(TEST_PYTHONSCAD_LASER_DIR "${CCSD}/data/pythonscad-laser")
set(TEST_PYTHONSCAD_3D_EXPORT_DIR "${CCSD}/data/pythonscad-3d-export")
set(TEST_PYTHONSCAD_MULTITOOL_EXPORT_DIR "${CCSD}/data/pythonscad-multitool-export")
# Per-format fixture dirs for the in-script export() ctests (issue #586).
# One directory per file-format keeps each test group focused and lets
# add_export_files_test() pick fixtures up via a flat glob.
set(TEST_PYTHONSCAD_EXPORT_STL_DIR     "${CCSD}/data/pythonscad-export-stl")
set(TEST_PYTHONSCAD_EXPORT_STL_BIN_DIR "${CCSD}/data/pythonscad-export-stl-bin")
set(TEST_PYTHONSCAD_EXPORT_3MF_DIR     "${CCSD}/data/pythonscad-export-3mf")
set(TEST_PYTHONSCAD_EXPORT_OBJ_DIR     "${CCSD}/data/pythonscad-export-obj")
set(TEST_PYTHONSCAD_EXPORT_SVG_DIR     "${CCSD}/data/pythonscad-export-svg")
set(TEST_PYTHONSCAD_EXPORT_POV_DIR     "${CCSD}/data/pythonscad-export-pov")
set(TEST_PYTHONSCAD_OVERLAY_DIR "${CCSD}/data/pythonscad-overlay")
set(TEST_PYTHONSCAD_OVERLAY_ECHO_DIR "${CCSD}/data/pythonscad-overlay-echo")
set(TEST_CUSTOMIZER_DIR "${CCSD}/data/scad/customizer")
set(TEST_PYTHON_DIR     "${CCSD}/data/python")
list(APPEND CTEST_ENVIRONMENT "OPENSCADPATH=${TEST_DATA_DIR}/libraries")
# Test runner Python scripts
set(STLEXPORTSANITYTEST_PY   "${CCSD}/stlexportsanitytest.py")
set(EXPORT_IMPORT_PNGTEST_PY "${CCSD}/export_import_pngtest.py")
set(EXPORT_PNGTEST_PY        "${CCSD}/export_pngtest.py")
set(SHOULDFAIL_PY            "${CCSD}/shouldfail.py")
set(TEST_CMDLINE_TOOL_PY     "${CCSD}/test_cmdline_tool.py")

######################
# Check Dependencies #
######################


find_package(Python3 3.4 COMPONENTS Interpreter REQUIRED QUIET)
message(STATUS "Found Python at ${Python3_EXECUTABLE}")

include("cmake/ImageCompare.cmake")
include("cmake/GalliumFixes.cmake")

# Determine path for openscad executable
if(EXISTS "$ENV{OPENSCAD_BINARY}")
  set(OPENSCAD_BINPATH "$ENV{OPENSCAD_BINARY}")
elseif(APPLE)
  set(OPENSCAD_BINPATH "${CBD}/${EXECUTABLE_NAME}.app/Contents/MacOS/${EXECUTABLE_NAME}")
elseif (WIN32 OR MXECROSS)
  set(OPENSCAD_BINPATH "${CBD}/pythonscad.com")
elseif(EXISTS "${CBD}/bin/${EXECUTABLE_NAME}")
  set(OPENSCAD_BINPATH "${CBD}/bin/${EXECUTABLE_NAME}")
else()
  set(OPENSCAD_BINPATH "${CBD}/${EXECUTABLE_NAME}")
endif()

#if(EXISTS "${OPENSCAD_BINPATH}")
#  message(STATUS "Found OpenSCAD binary: ${OPENSCAD_BINPATH}")
#else()
#  message(STATUS "Couldn't find the OpenSCAD binary: ${OPENSCAD_BINPATH}")
#  message(FATAL_ERROR "Please build the OpenSCAD binary and place it here: ${OPENSCAD_BINPATH}")
#endif()
list(APPEND CTEST_ENVIRONMENT "OPENSCAD_BINARY=${OPENSCAD_BINPATH}")
# Argument used for import/export tests
set(OPENSCAD_EXE_ARG "--openscad=${OPENSCAD_BINPATH}")

include("cmake/TestFunctions.cmake")
include("cmake/SetupCTestCustom.cmake")

#################################################
# Configure Templated Files and Generated Tests #
#################################################

configure_file(${TEST_SCAD_DIR}/templates/include-tests-template.scad
               ${TEST_SCAD_DIR}/misc/include-tests.scad)
configure_file(${TEST_SCAD_DIR}/templates/use-tests-template.scad
               ${TEST_SCAD_DIR}/misc/use-tests.scad)
configure_file(${TEST_SCAD_DIR}/templates/import_stl-tests-template.scad
               ${TEST_SCAD_DIR}/3D/features/import_stl-tests.scad)
if (ENABLE_LIB3MF_TESTS)
  configure_file(${TEST_SCAD_DIR}/templates/import_3mf-tests-template.scad
                 ${TEST_SCAD_DIR}/3D/features/import_3mf-tests.scad)
endif()
configure_file(${TEST_SCAD_DIR}/templates/import_dxf-tests-template.scad
               ${TEST_SCAD_DIR}/2D/features/import_dxf-tests.scad)
configure_file(${TEST_PYTHON_DIR}/gen_issue2342-template.py
               ${TEST_PYTHON_DIR}/gen_issue2342.py)
configure_file(${TEST_PYTHON_DIR}/gen_svg_viewbox_tests-template.py
               ${TEST_PYTHON_DIR}/gen_svg_viewbox_tests.py)

# generate a very large scad file which we would rather not commit to the source tree
# this is for stress-testing the parser
add_custom_target(issue2342 ALL
  COMMAND ${Python3_EXECUTABLE} ${TEST_PYTHON_DIR}/gen_issue2342.py ">${TEST_SCAD_DIR}/issues/issue2342.scad"
  WORKING_DIRECTORY ${GEN_SCRIPT_DIR}
  COMMENT "Generating issue2342.scad"
)
add_custom_target(svg_viewbox_tests ALL
  COMMAND ${Python3_EXECUTABLE} ${TEST_PYTHON_DIR}/gen_svg_viewbox_tests.py "${TEST_DATA_DIR}/svg/viewbox" "${TEST_SCAD_DIR}/svg/extruded"
  WORKING_DIRECTORY ${GEN_SCRIPT_DIR}
  COMMENT "Generating svg viewbox tests"
)

#######################################
# Define Test Output Lines to Exclude #
#######################################

# Ignore "TRACE:   *** Excluding N frames ***" lines globally
ctest_env_append_value(
  OPENSCAD_TEST_EXCLUDE_LINE [[^TRACE:\s*\*\*\* Excluding \d+ frames \*\*\*\s*$]])
# Can add another `ctest_env_append_value(OPENSCAD_TEST_EXCLUDE_LINE ...)` call
# to add another regex to match.

# To debug exclude lines in test, uncomment the following line:
# ctest_env_append_value(OPENSCAD_TEST_EXCLUDE_DEBUG True)

# To tell a specific test to exclude lines that match a regex, call
# add_line_exclusion_for_test after calling add_cmdline_test with same test base
# name. E.g.
#
# # Base name group is foo:
# add_cmdline_test(foo         OPENSCAD SUFFIX foo FILES ${FOO_FILES})
#
# # Assume that FOO_FILES contains a test function bar.
# add_line_exclusion_for_test(foo bar [[regex that matches line(s) to exclude]])
#
# Can add another `add_line_exclusion_for_test(foo bar [[another regex]])` call
# to add another regex to match for same test function.

##################################
# Define Various Test File Lists #
##################################

# Find all scad files
file(GLOB FEATURES_2D_FILES   ${TEST_SCAD_DIR}/2D/features/*.scad  ${TEST_SCAD_DIR}/2D/features/*.py )
list(REMOVE_ITEM FEATURES_2D_FILES
  ${TEST_SCAD_DIR}/2D/features/text-metrics.scad # -> EXPERIMENTAL_TEXTMETRICS_FILES
)
file(GLOB ISSUES_2D_FILES     ${TEST_SCAD_DIR}/2D/issues/*.scad)
file(GLOB_RECURSE BUGS_2D_FILES    ${TEST_SCAD_DIR}/bugs2D/*.scad)
file(GLOB SCAD_DXF_FILES      ${TEST_SCAD_DIR}/dxf/*.scad
  ${TEST_SCAD_DIR}/misc/utf8-☠-2D.scad
)

file(GLOB SCAD_PDF_FILES      ${TEST_SCAD_DIR}/pdf/*.scad)
file(GLOB PYTHONSCAD_FILES    ${TEST_PYTHONSCAD_DIR}/*.py)
file(GLOB PYTHONSCAD_ECHO_FILES    ${TEST_PYTHONSCAD_ECHO_DIR}/*.py)
file(GLOB PYTHONSCAD_FAILING_FILES ${TEST_PYTHONSCAD_FAILING_DIR}/*.py)
file(GLOB PYTHONSCAD_LASER_FILES    ${TEST_PYTHONSCAD_LASER_DIR}/*.py)
file(GLOB PYTHONSCAD_3D_EXPORT_FILES ${TEST_PYTHONSCAD_3D_EXPORT_DIR}/*.py)
file(GLOB PYTHONSCAD_MULTITOOL_EXPORT_FILES ${TEST_PYTHONSCAD_MULTITOOL_EXPORT_DIR}/*.py)
# Per-format glob lists for the in-script export() ctests (issue #586).
file(GLOB PYTHONSCAD_EXPORT_STL_FILES     ${TEST_PYTHONSCAD_EXPORT_STL_DIR}/*.py)
file(GLOB PYTHONSCAD_EXPORT_STL_BIN_FILES ${TEST_PYTHONSCAD_EXPORT_STL_BIN_DIR}/*.py)
file(GLOB PYTHONSCAD_EXPORT_3MF_FILES     ${TEST_PYTHONSCAD_EXPORT_3MF_DIR}/*.py)
file(GLOB PYTHONSCAD_EXPORT_OBJ_FILES     ${TEST_PYTHONSCAD_EXPORT_OBJ_DIR}/*.py)
file(GLOB PYTHONSCAD_EXPORT_SVG_FILES     ${TEST_PYTHONSCAD_EXPORT_SVG_DIR}/*.py)
file(GLOB PYTHONSCAD_EXPORT_POV_FILES     ${TEST_PYTHONSCAD_EXPORT_POV_DIR}/*.py)
file(GLOB PYTHONSCAD_OVERLAY_FILES ${TEST_PYTHONSCAD_OVERLAY_DIR}/*.py)
file(GLOB PYTHONSCAD_OVERLAY_ECHO_FILES ${TEST_PYTHONSCAD_OVERLAY_ECHO_DIR}/*.py)
file(GLOB SCAD_3D_EXPORT_FILES      ${TEST_SCAD_DIR}/3d-export/*.scad)
# Exclude add_parameter_pure.py as it has a separate test with feature flag
list(REMOVE_ITEM PYTHONSCAD_ECHO_FILES "${TEST_PYTHONSCAD_ECHO_DIR}/add_parameter_pure.py")
# Exclude add_parameter_types.py: needs -D seeding of finished Customizer values
list(REMOVE_ITEM PYTHONSCAD_ECHO_FILES "${TEST_PYTHONSCAD_ECHO_DIR}/add_parameter_types.py")
# export() is a no-op when preview=true (GUI F5 / CLI echo without --render).
# Fixtures that must actually invoke python_export_core() run with --render.
set(PYTHONSCAD_ECHO_EXPORT_FILES
  "${TEST_PYTHONSCAD_ECHO_DIR}/export-error-handling.py"
  "${TEST_PYTHONSCAD_ECHO_DIR}/issue587-export-non-str-keys.py"
  "${TEST_PYTHONSCAD_ECHO_DIR}/issue232-lookup-file-export-deprecation.py"
)
list(REMOVE_ITEM PYTHONSCAD_ECHO_FILES ${PYTHONSCAD_ECHO_EXPORT_FILES})
# GUI pointer callbacks and nimport() are not exposed in headless builds.
if(HEADLESS)
  list(REMOVE_ITEM PYTHONSCAD_ECHO_FILES "${TEST_PYTHONSCAD_ECHO_DIR}/gui_callback_abi.py")
  list(REMOVE_ITEM PYTHONSCAD_ECHO_FILES "${TEST_PYTHONSCAD_ECHO_DIR}/nimport-deprecation.py")
endif()
# Exclude libfive tests if libfive is not enabled
if(NOT ENABLE_LIBFIVE)
  list(REMOVE_ITEM PYTHONSCAD_FILES "${TEST_PYTHONSCAD_DIR}/libfive-union-stairs.py")
  list(REMOVE_ITEM PYTHONSCAD_FILES "${TEST_PYTHONSCAD_DIR}/sdf.py")
endif()
# 2D CSG fillet regression (#1004): SVG export, no OpenGL required.
list(REMOVE_ITEM PYTHONSCAD_FILES "${TEST_PYTHONSCAD_DIR}/issue-1004-2d-fillet.py")
set(PYTHONSCAD_2D_SVG_FILES "${TEST_PYTHONSCAD_DIR}/issue-1004-2d-fillet.py")
if(NOT MINGW)
  # GhostScript on MSYS2/MINGW can't handle the names.
  list(APPEND SCAD_PDF_FILES
    ${TEST_SCAD_DIR}/misc/utf8-☠-2D.scad
  )
endif()

file(GLOB SCAD_SVG_FILES      ${TEST_SCAD_DIR}/svg/svg-spec/*.scad
  ${TEST_SCAD_DIR}/svg/box-w-holes-2d.scad
  ${TEST_SCAD_DIR}/svg/center-viewbox-offset.scad
  ${TEST_SCAD_DIR}/svg/display.scad
  ${TEST_SCAD_DIR}/svg/id-selection-test.scad
  ${TEST_SCAD_DIR}/svg/id-layer-selection-test.scad
  ${TEST_SCAD_DIR}/svg/line-cap-line-join.scad
  ${TEST_SCAD_DIR}/svg/simple-center-2d.scad
  ${TEST_SCAD_DIR}/svg/tessellation-test.scad
  ${TEST_SCAD_DIR}/svg/use-transform.scad
  ${TEST_SCAD_DIR}/svg/fill-rule.scad
  ${TEST_SCAD_DIR}/svg/size-percent.scad
  ${TEST_SCAD_DIR}/misc/utf8-☠-2D.scad
  )
if(EXAMPLES_DIR)
  list(APPEND EXAMPLE_2D_FILES
    ${EXAMPLES_DIR}/Old/example015.scad
    ${EXAMPLES_DIR}/Advanced/module_recursion.scad
    ${EXAMPLES_DIR}/Functions/list_comprehensions.scad
    ${EXAMPLES_DIR}/Functions/polygon_areas.scad
    ${EXAMPLES_DIR}/Functions/recursion.scad
  )
endif(EXAMPLES_DIR)

file(GLOB FEATURES_3D_FILES   ${TEST_SCAD_DIR}/3D/features/*.scad)
list(REMOVE_ITEM FEATURES_3D_FILES
  ${TEST_SCAD_DIR}/3D/features/skin_core-tests.scad # -> EXPERIMENTAL_SKIN_FILES
  ${TEST_SCAD_DIR}/3D/features/skin_edge_case-tests.scad
  ${TEST_SCAD_DIR}/3D/features/skin_linear_extrude-tests.scad
  ${TEST_SCAD_DIR}/3D/features/skin_rotate_extrude-tests.scad
  ${TEST_SCAD_DIR}/3D/features/skin_segments-tests.scad
  ${TEST_SCAD_DIR}/3D/features/skin_offset-tests.scad
)
file(GLOB DEPRECATED_3D_FILES ${TEST_SCAD_DIR}/3D/deprecated/*.scad)
file(GLOB ISSUES_3D_FILES     ${TEST_SCAD_DIR}/3D/issues/*.scad)
file(GLOB SCAD_NEF3_FILES          ${TEST_SCAD_DIR}/nef3/*.scad)
file(GLOB FUNCTION_FILES           ${TEST_SCAD_DIR}/functions/*.scad)
file(GLOB REDEFINITION_FILES       ${TEST_SCAD_DIR}/redefinition/*.scad)
file(GLOB_RECURSE BUGS_FILES       ${TEST_SCAD_DIR}/bugs/*.scad)
if(EXAMPLES_DIR)
  file(GLOB_RECURSE EXAMPLE_FILES    ${EXAMPLES_DIR}/*.scad)
  list(REMOVE_ITEM EXAMPLE_FILES
    ${EXAMPLES_DIR}/Basics/roof.scad # -> EXPERIMENTAL_ROOF_FILES
  )
  list(APPEND EXAMPLE_3D_FILES ${EXAMPLE_FILES})
  # Remove 2D files from 3D examples
  list(REMOVE_ITEM EXAMPLE_3D_FILES
    ${EXAMPLES_DIR}/Old/example015.scad
    ${EXAMPLES_DIR}/Advanced/module_recursion.scad
    ${EXAMPLES_DIR}/Functions/list_comprehensions.scad
    ${EXAMPLES_DIR}/Functions/polygon_areas.scad
    ${EXAMPLES_DIR}/Functions/recursion.scad
  )
endif(EXAMPLES_DIR)

list(APPEND MISC_FILES
  ${TEST_SCAD_DIR}/misc/arg-permutations.scad
  ${TEST_SCAD_DIR}/misc/escape-test.scad
  ${TEST_SCAD_DIR}/misc/include-tests.scad
  ${TEST_SCAD_DIR}/misc/include-overwrite-main.scad
  ${TEST_SCAD_DIR}/misc/include-overwrite-main2.scad
  ${TEST_SCAD_DIR}/misc/use-tests.scad
  ${TEST_SCAD_DIR}/misc/assert-tests.scad
  ${TEST_SCAD_DIR}/misc/let-module-tests.scad
  ${TEST_SCAD_DIR}/misc/localfiles-test.scad
  ${TEST_SCAD_DIR}/misc/allexpressions.scad
  ${TEST_SCAD_DIR}/misc/allfunctions.scad
  ${TEST_SCAD_DIR}/misc/allmodules.scad
  ${TEST_SCAD_DIR}/misc/special-consts.scad
  ${TEST_SCAD_DIR}/misc/utf8-☠-3D.scad
  ${TEST_SCAD_DIR}/misc/variable-overwrite.scad
  ${TEST_SCAD_DIR}/misc/linear_extrude-segments-parameter-tests.scad
)

list(APPEND FAILING_FILES
  ${TEST_SCAD_DIR}/issues/issue1890-comment.scad
  ${TEST_SCAD_DIR}/issues/issue1890-include.scad
  ${TEST_SCAD_DIR}/issues/issue1890-string.scad
  ${TEST_SCAD_DIR}/issues/issue1890-use.scad
)

list(APPEND ECHO_FILES ${FUNCTION_FILES} ${MISC_FILES} ${REDEFINITION_FILES}
  ${TEST_SCAD_DIR}/3D/features/for-tests.scad
  ${TEST_SCAD_DIR}/3D/features/rotate-parameters.scad
  ${TEST_SCAD_DIR}/3D/features/linear_extrude-parameter-tests.scad
  ${TEST_SCAD_DIR}/3D/features/sphere-octa-tests.scad
  ${TEST_SCAD_DIR}/json/import-json.scad
  ${TEST_SCAD_DIR}/json/import-json-array.scad
  ${TEST_SCAD_DIR}/json/import-json-relative-path.scad
  ${TEST_SCAD_DIR}/misc/expression-evaluation-tests.scad
  ${TEST_SCAD_DIR}/misc/echo-tests.scad
  ${TEST_SCAD_DIR}/misc/assert-fail1-test.scad
  ${TEST_SCAD_DIR}/misc/assert-fail2-test.scad
  ${TEST_SCAD_DIR}/misc/assert-fail3-test.scad
  ${TEST_SCAD_DIR}/misc/assert-fail4-test.scad
  ${TEST_SCAD_DIR}/misc/assert-fail5-test.scad
  ${TEST_SCAD_DIR}/misc/for-c-style-infinite-loop.scad
  ${TEST_SCAD_DIR}/misc/parser-tests.scad
  ${TEST_SCAD_DIR}/issues/issue6292.scad
  ${TEST_SCAD_DIR}/issues/issue6942.scad
  ${TEST_SCAD_DIR}/misc/builtin-tests.scad
  ${TEST_SCAD_DIR}/misc/dim-all.scad
  ${TEST_SCAD_DIR}/misc/string-test.scad
  ${TEST_SCAD_DIR}/misc/string-indexing.scad
  ${TEST_SCAD_DIR}/misc/string-unicode.scad
  ${TEST_SCAD_DIR}/misc/chr-tests.scad
  ${TEST_SCAD_DIR}/misc/ord-tests.scad
  ${TEST_SCAD_DIR}/misc/vector-values.scad
  ${TEST_SCAD_DIR}/misc/search-tests.scad
  ${TEST_SCAD_DIR}/misc/search-tests-unicode.scad
  ${TEST_SCAD_DIR}/misc/recursion-test-function.scad
  ${TEST_SCAD_DIR}/misc/recursion-test-function2.scad
  ${TEST_SCAD_DIR}/misc/recursion-test-function3.scad
  ${TEST_SCAD_DIR}/misc/recursion-test-module.scad
  ${TEST_SCAD_DIR}/misc/tail-recursion-tests.scad
  ${TEST_SCAD_DIR}/misc/value-reassignment-tests.scad
  ${TEST_SCAD_DIR}/misc/value-reassignment-tests2.scad
  ${TEST_SCAD_DIR}/misc/variable-scope-tests.scad
  ${TEST_SCAD_DIR}/misc/scope-assignment-tests.scad
  ${TEST_SCAD_DIR}/misc/lookup-tests.scad
  ${TEST_SCAD_DIR}/misc/expression-shortcircuit-tests.scad
  ${TEST_SCAD_DIR}/misc/parent_module-tests.scad
  ${TEST_SCAD_DIR}/misc/children-tests.scad
  ${TEST_SCAD_DIR}/misc/range-tests.scad
  ${TEST_SCAD_DIR}/misc/no-break-space-test.scad
  ${TEST_SCAD_DIR}/misc/unicode-tests.scad
  ${TEST_SCAD_DIR}/misc/utf8-tests.scad
  ${TEST_SCAD_DIR}/misc/nbsp-utf8-test.scad
  ${TEST_SCAD_DIR}/misc/nbsp-latin1-test.scad
  ${TEST_SCAD_DIR}/misc/concat-tests.scad
  ${TEST_SCAD_DIR}/misc/include-recursive-test.scad
  ${TEST_SCAD_DIR}/misc/errors-warnings.scad
  ${TEST_SCAD_DIR}/misc/errors-warnings-included.scad
  ${TEST_SCAD_DIR}/misc/children-warnings-tests.scad
  ${TEST_SCAD_DIR}/misc/isundef-test.scad
  ${TEST_SCAD_DIR}/misc/islist-test.scad
  ${TEST_SCAD_DIR}/misc/isnum-test.scad
  ${TEST_SCAD_DIR}/misc/isbool-test.scad
  ${TEST_SCAD_DIR}/misc/isstring-test.scad
  ${TEST_SCAD_DIR}/misc/operators-tests.scad
  ${TEST_SCAD_DIR}/misc/expression-precedence.scad
  ${TEST_SCAD_DIR}/misc/builtins-calling-vec3vec2.scad
  ${TEST_SCAD_DIR}/misc/leaf-module-warnings.scad
  ${TEST_SCAD_DIR}/misc/color-argument-warnings.scad
  ${TEST_SCAD_DIR}/issues/issue1472.scad
  ${TEST_SCAD_DIR}/misc/empty-stl.scad
  ${TEST_SCAD_DIR}/issues/issue1516.scad
  ${TEST_SCAD_DIR}/issues/issue1528.scad
  ${TEST_SCAD_DIR}/issues/issue1923.scad
  ${TEST_SCAD_DIR}/misc/preview_variable.scad
  ${TEST_SCAD_DIR}/issues/issue1851-each-fail-on-scalar.scad
  ${TEST_SCAD_DIR}/issues/issue2342.scad
  ${TEST_SCAD_DIR}/issues/issue3118-recur-limit.scad
  ${TEST_SCAD_DIR}/issues/issue3541.scad
  ${TEST_SCAD_DIR}/misc/function-scope.scad
  ${TEST_SCAD_DIR}/misc/root-modifiers.scad
  ${TEST_SCAD_DIR}/misc/root-modifier-for.scad
  ${TEST_DATA_DIR}/use-order-test/use-order-test.scad
  ${TEST_SCAD_DIR}/misc/linenumber.scad
  ${TEST_SCAD_DIR}/issues/issue7013.scad
)

list(APPEND ASTDUMP_FILES ${MISC_FILES}
  ${TEST_SCAD_DIR}/functions/assert-expression-fail1-test.scad
  ${TEST_SCAD_DIR}/functions/assert-expression-fail2-test.scad
  ${TEST_SCAD_DIR}/functions/assert-expression-fail3-test.scad
  ${TEST_SCAD_DIR}/functions/assert-expression-tests.scad
  ${TEST_SCAD_DIR}/functions/echo-expression-tests.scad
  ${TEST_SCAD_DIR}/functions/expression-precedence-tests.scad
  ${TEST_SCAD_DIR}/functions/let-test-single.scad
  ${TEST_SCAD_DIR}/functions/let-tests.scad
  ${TEST_SCAD_DIR}/functions/list-comprehensions.scad
  ${TEST_SCAD_DIR}/functions/exponent-operator-test.scad
  ${TEST_SCAD_DIR}/misc/ifelse-ast-dump.scad
  ${TEST_SCAD_DIR}/svg/id-layer-selection-test.scad
)

list(APPEND DUMP_FILES ${FEATURES_2D_FILES} ${FEATURES_3D_FILES} ${DEPRECATED_3D_FILES} ${MISC_FILES}
  ${TEST_SCAD_DIR}/misc/text-csg.scad
)

list(APPEND RENDER_2D_FILES ${FEATURES_2D_FILES} ${SCAD_DXF_FILES} ${ISSUES_2D_FILES} ${EXAMPLE_2D_FILES})
list(APPEND RENDER_3D_FILES ${FEATURES_3D_FILES} ${DEPRECATED_3D_FILES} ${ISSUES_3D_FILES} ${EXAMPLE_3D_FILES} ${SCAD_NEF3_FILES})
list(APPEND RENDER_3D_FILES
  ${TEST_SCAD_DIR}/misc/include-tests.scad
  ${TEST_SCAD_DIR}/misc/use-tests.scad
  ${TEST_SCAD_DIR}/misc/assert-tests.scad
  ${TEST_SCAD_DIR}/misc/let-module-tests.scad
  ${TEST_SCAD_DIR}/misc/localfiles-test.scad
  ${TEST_SCAD_DIR}/misc/rotate-empty-bbox.scad
  ${TEST_SCAD_DIR}/misc/empty-shape-tests.scad
  ${TEST_SCAD_DIR}/misc/internal-cavity.scad
  ${TEST_SCAD_DIR}/misc/internal-cavity-polyhedron.scad
  ${TEST_SCAD_DIR}/misc/bad-stl-pcbvicebar.scad
  ${TEST_SCAD_DIR}/misc/bad-stl-tardis.scad
  ${TEST_SCAD_DIR}/misc/bad-stl-wing.scad
  ${TEST_SCAD_DIR}/misc/rotate_extrude-hole.scad
  ${TEST_SCAD_DIR}/misc/preview_variable.scad
)

# test importing unparseable files, result will be an empty image
list(APPEND STL_IMPORT_FILES
  ${TEST_SCAD_DIR}/stl/stl-import-invalidvertex.scad
  ${TEST_SCAD_DIR}/stl/stl-import-toomanyvertices.scad
  ${TEST_SCAD_DIR}/stl/stl-import-unparseable.scad
  # result will not be empty
  ${TEST_SCAD_DIR}/stl/stl-import-centered.scad
  ${TEST_SCAD_DIR}/stl/stl-import-not-centered.scad
)

list(APPEND OBJ_IMPORT_FILES ${TEST_SCAD_DIR}/obj/obj-import-centered.scad)
if (ENABLE_LIB3MF_TESTS)
  list(APPEND 3MF_IMPORT_FILES ${TEST_SCAD_DIR}/3mf/3mf-import-centered.scad)
endif()
list(APPEND 3MF_IMPORT_EXPORT_FILES ${TEST_SCAD_DIR}/3mf/3mf-import-component-transforms.scad)
list(APPEND OFF_IMPORT_FILES ${TEST_SCAD_DIR}/off/off-import-centered.scad)

list(GET RENDER_2D_FILES 0 1 2 RENDERSTDIOTEST_FILES)
list(APPEND ALL_RENDER_FILES ${RENDER_2D_FILES} ${RENDER_3D_FILES} ${BUGS_FILES} ${BUGS_2D_FILES})

list(APPEND PREVIEW_ONLY_FILES
  ${TEST_SCAD_DIR}/3D/features/child-background.scad
  ${TEST_SCAD_DIR}/3D/features/highlight-and-background-modifier.scad
  ${TEST_SCAD_DIR}/3D/features/highlight-modifier2.scad
  ${TEST_SCAD_DIR}/3D/features/background-modifier2.scad
  ${TEST_SCAD_DIR}/2D/issues/issue5574.scad
  ${TEST_SCAD_DIR}/misc/utf8-☠-3D.scad
)

list(REMOVE_ITEM ALL_RENDER_FILES
  # These tests only makes sense in preview mode
  ${PREVIEW_ONLY_FILES}
)

list(APPEND RENDERFORCETEST_FILES
  ${TEST_SCAD_DIR}/3D/issues/issue5548.scad
  ${TEST_SCAD_DIR}/3D/issues/issue5135-good.scad
  ${TEST_SCAD_DIR}/3D/issues/issue5135-bad.scad
  ${TEST_SCAD_DIR}/3D/misc/import-single-triangle.scad
)

set(PRUNE_TEST ${TEST_SCAD_DIR}/misc/intersection-prune-test.scad)
list(APPEND ALL_PREVIEW_FILES ${OBJ_IMPORT_FILES} ${OFF_IMPORT_FILES} ${STL_IMPORT_FILES} ${ALL_RENDER_FILES} ${PRUNE_TEST} ${PREVIEW_ONLY_FILES})
if (ENABLE_LIB3MF_TESTS)
  list(APPEND ALL_PREVIEW_FILES ${3MF_IMPORT_FILES})
endif()

list(APPEND COLOR_3D_TEST_FILES
  ${TEST_SCAD_DIR}/misc/color-cubes.scad
  ${TEST_SCAD_DIR}/3D/features/color-tests3.scad
  ${TEST_SCAD_DIR}/3D/features/linear_extrude-parameter-tests.scad
  ${TEST_SCAD_DIR}/3D/features/resize-tests.scad
)

# 2D tests
list(APPEND FILES_2D ${FEATURES_2D_FILES} ${ISSUES_2D_FILES} ${EXAMPLE_2D_FILES})
list(APPEND ALL_2D_FILES
  ${FILES_2D}
  ${SCAD_DXF_FILES}
  ${SCAD_SVG_FILES}
  ${TEST_SCAD_DIR}/2D/features/text-metrics.scad
)

# lazy-union
list(APPEND LAZYUNION_3D_FILES
  ${TEST_SCAD_DIR}/experimental/lazyunion-toplevel-objects.scad
  ${TEST_SCAD_DIR}/experimental/lazyunion-toplevel-for.scad
  ${TEST_SCAD_DIR}/experimental/lazyunion-nested-for.scad
  ${TEST_SCAD_DIR}/experimental/lazyunion-children.scad
  ${TEST_SCAD_DIR}/experimental/lazyunion-hull-for.scad
  ${TEST_SCAD_DIR}/experimental/lazyunion-root-for.scad
  ${TEST_SCAD_DIR}/experimental/lazyunion-intersection-for.scad
  ${TEST_SCAD_DIR}/experimental/lazyunion-difference-for.scad
  ${TEST_SCAD_DIR}/experimental/lazyunion-minkowski-for.scad
  ${TEST_SCAD_DIR}/experimental/lazyunion-transform-for.scad
  ${TEST_SCAD_DIR}/experimental/lazyunion-color-cubes.scad
  ${TEST_SCAD_DIR}/3D/features/2d-3d.scad
)
list(APPEND LAZYUNION_2D_FILES
  ${TEST_SCAD_DIR}/experimental/lazyunion-toplevel-2dobjects.scad
)
list(APPEND LAZYUNION_FILES ${LAZYUNION_2D_FILES} ${LAZYUNION_3D_FILES})

list(APPEND SVG_VIEWBOX_TESTS
  viewbox_300x400_none viewbox_600x200_none
  viewbox_300x400_meet_xMinYMin viewbox_300x400_meet_xMidYMin viewbox_300x400_meet_xMaxYMin
  viewbox_600x200_meet_xMinYMin viewbox_600x200_meet_xMinYMid viewbox_600x200_meet_xMinYMax
  viewbox_600x200_slice_xMinYMin viewbox_600x200_slice_xMidYMin viewbox_600x200_slice_xMaxYMin
  viewbox_600x600_slice_xMinYMin viewbox_600x600_slice_xMinYMid viewbox_600x600_slice_xMinYMax
)

# FIXME(kintel): Not in use anymore, but keep for reference?
if(EXAMPLES_DIR)
  list(APPEND SCADFILES_WITH_GREEN_FACES
    ${EXAMPLES_DIR}/Advanced/children.scad
    ${EXAMPLES_DIR}/Basics/CSG-modules.scad
    ${EXAMPLES_DIR}/Basics/CSG.scad
    ${EXAMPLES_DIR}/Basics/logo.scad
    ${EXAMPLES_DIR}/Basics/LetterBlock.scad
    ${EXAMPLES_DIR}/Basics/text_on_cube.scad
    ${EXAMPLES_DIR}/Basics/logo_and_text.scad
    ${EXAMPLES_DIR}/Parametric/sign.scad
    ${EXAMPLES_DIR}/Parametric/candleStand.scad
    ${EXAMPLES_DIR}/Old/example001.scad
    ${EXAMPLES_DIR}/Old/example002.scad
    ${EXAMPLES_DIR}/Old/example003.scad
    ${EXAMPLES_DIR}/Old/example004.scad
    ${EXAMPLES_DIR}/Old/example005.scad
    ${EXAMPLES_DIR}/Old/example006.scad
    ${EXAMPLES_DIR}/Old/example007.scad
    ${EXAMPLES_DIR}/Old/example012.scad
    ${EXAMPLES_DIR}/Old/example016.scad
    ${EXAMPLES_DIR}/Old/example024.scad
  )
endif(EXAMPLES_DIR)
list(APPEND SCADFILES_WITH_GREEN_FACES
  ${TEST_SCAD_DIR}/3D/features/difference-tests.scad
  ${TEST_SCAD_DIR}/3D/features/for-tests.scad
  ${TEST_SCAD_DIR}/3D/features/highlight-modifier2.scad
  ${TEST_SCAD_DIR}/3D/features/minkowski3-erosion.scad
  ${TEST_SCAD_DIR}/3D/features/minkowski3-difference-test.scad
  ${TEST_SCAD_DIR}/3D/features/render-tests.scad
  ${TEST_SCAD_DIR}/3D/features/resize-convexity-tests.scad
  ${TEST_SCAD_DIR}/3D/issues/issue1105.scad
  ${TEST_SCAD_DIR}/3D/issues/issue1105b.scad
  ${TEST_SCAD_DIR}/3D/issues/issue1105c.scad
  ${TEST_SCAD_DIR}/3D/issues/issue1105d.scad
  ${TEST_SCAD_DIR}/3D/issues/issue1215c.scad
  ${TEST_SCAD_DIR}/3D/issues/issue1803.scad
  ${TEST_SCAD_DIR}/3D/issues/issue3158.scad
  ${TEST_SCAD_DIR}/3D/issues/issue835.scad
  ${TEST_SCAD_DIR}/3D/issues/issue911.scad
  ${TEST_SCAD_DIR}/3D/issues/issue913.scad
  ${TEST_SCAD_DIR}/3D/issues/issue904.scad
  ${TEST_SCAD_DIR}/3D/issues/issue1165.scad
  ${TEST_SCAD_DIR}/3D/misc/view-options-tests.scad
  ${TEST_SCAD_DIR}/misc/include-tests.scad
  ${TEST_SCAD_DIR}/misc/use-tests.scad
  ${TEST_SCAD_DIR}/misc/internal-cavity-polyhedron.scad
  ${TEST_SCAD_DIR}/misc/internal-cavity.scad
  ${TEST_SCAD_DIR}/misc/let-module-tests.scad
  ${TEST_SCAD_DIR}/misc/rotate_extrude-hole.scad
  ${TEST_SCAD_DIR}/misc/rotate-empty-bbox.scad
)

list(APPEND SCADFILES_WITH_COLOR
  ${TEST_SCAD_DIR}/3D/features/child-child-test.scad
  ${TEST_SCAD_DIR}/3D/features/color-tests.scad
  ${TEST_SCAD_DIR}/3D/features/color-tests2.scad
  ${TEST_SCAD_DIR}/3D/features/color-tests3.scad
  ${TEST_SCAD_DIR}/3D/features/render-preserve-colors.scad
  ${TEST_SCAD_DIR}/3D/features/highlight-modifier.scad
  ${TEST_SCAD_DIR}/3D/features/linear_extrude-parameter-tests.scad
  ${TEST_SCAD_DIR}/3D/features/rotate-parameters.scad
  ${TEST_SCAD_DIR}/3D/features/resize-tests.scad
  ${TEST_SCAD_DIR}/3D/features/color-names-tests.scad
  ${TEST_SCAD_DIR}/3D/features/hex-colors-tests.scad
  ${TEST_SCAD_DIR}/3D/features/colored-nodes.scad

  ${TEST_SCAD_DIR}/3D/issues/issue5217.scad
  ${TEST_SCAD_DIR}/3D/issues/issue5738.scad

  #${TEST_SCAD_DIR}/bugs/issue1000.scad
)
if(EXAMPLES_DIR)
  list(APPEND SCADFILES_WITH_COLOR
    ${EXAMPLES_DIR}/Advanced/assert.scad
    ${EXAMPLES_DIR}/Advanced/animation.scad
    ${EXAMPLES_DIR}/Advanced/GEB.scad
    ${EXAMPLES_DIR}/Advanced/children.scad
    ${EXAMPLES_DIR}/Advanced/children_indexed.scad
    ${EXAMPLES_DIR}/Basics/CSG-modules.scad
    ${EXAMPLES_DIR}/Basics/linear_extrude.scad
    ${EXAMPLES_DIR}/Basics/logo_and_text.scad
    ${EXAMPLES_DIR}/Basics/projection.scad
    ${EXAMPLES_DIR}/Basics/text_on_cube.scad
    ${EXAMPLES_DIR}/Advanced/surface_image.scad
    ${EXAMPLES_DIR}/Functions/functions.scad
    ${EXAMPLES_DIR}/Basics/rotate_extrude.scad
    ${EXAMPLES_DIR}/Old/example017.scad
  )
endif(EXAMPLES_DIR)

# Render in CGAL and Manifold should be the same, except for objects with color
# ..but there are some exceptions.
list(APPEND RENDER_DIFFERENT_EXPECTATIONS
  # Manifold backend supports color rendering
  ${SCADFILES_WITH_COLOR}

  # Manifold can repair winding order
  ${TEST_SCAD_DIR}/3D/features/polyhedron-tests.scad

  # Manifold can construct geometry which isn't representable in CGAL mode,
  # causing CGAL-based operations like minkowski() to fail.
  ${TEST_SCAD_DIR}/3D/issues/issue1137.scad

  # render() in manifold mode preserves colors
  ${TEST_SCAD_DIR}/3D/features/render-tests.scad

  # Manifold can represent the very thin slice
  ${TEST_SCAD_DIR}/3D/issues/issue1165.scad
)
if(EXAMPLES_DIR)
  list(APPEND RENDER_DIFFERENT_EXPECTATIONS
    ${EXAMPLES_DIR}/Old/example016.scad)
endif(EXAMPLES_DIR)

# Preview in CGAL and Manifold should be the same, except for objects with color
# ..but there are some exceptions.
list(APPEND PREVIEW_DIFFERENT_EXPECTATIONS
  # Manifold can construct geometry which isn't representable in CGAL mode,
  # causing CGAL-based operations like minkowski() to fail.
  ${TEST_SCAD_DIR}/3D/issues/issue1137.scad

  # render() in manifold mode preserves colors
  ${TEST_SCAD_DIR}/3D/features/render-preserve-colors.scad

  # TODO(kintel): Run bugs files
  # ${TEST_SCAD_DIR}/bugs/issue1000.scad
  # ${TEST_SCAD_DIR}/bugs/issue802.scad
  # ${TEST_SCAD_DIR}/bugs2D/issue2220.scad
)
if(EXAMPLES_DIR)
  list(APPEND PREVIEW_DIFFERENT_EXPECTATIONS
    ${EXAMPLES_DIR}/Old/example009.scad) # Really this only differs on throwntogether, but then we'd need to make THROWNTOGETHER_DIFFERENT_EXPECTATIONS just for this one thing.
endif(EXAMPLES_DIR)

list(APPEND RENDER_COMMON_FILES ${ALL_RENDER_FILES})
list(REMOVE_ITEM RENDER_COMMON_FILES
  ${SCAD_NEF3_FILES}       # Nef3 import not supported in Manifold mode
  ${RENDER_DIFFERENT_EXPECTATIONS}
)

list(APPEND PREVIEW_COMMON_FILES ${ALL_PREVIEW_FILES})
list(REMOVE_ITEM PREVIEW_COMMON_FILES
  ${PREVIEW_DIFFERENT_EXPECTATIONS}
)

# This is a list of tests that are expected to generate errors when the
# geometry is actually evaluated (because files in the operations are
# inaccessible).  It only needs to be tested against one preview variation.
list(APPEND PREVIEW_ERRORS
  ${TEST_SCAD_DIR}/misc/utf8-import.scad
)

list(APPEND ALL_THROWNTOGETHER_FILES ${ALL_RENDER_FILES})
list(REMOVE_ITEM ALL_THROWNTOGETHER_FILES
  ${PREVIEW_DIFFERENT_EXPECTATIONS}
  ${SCAD_NEF3_FILES}
  ${TEST_SCAD_DIR}/3D/features/color-tests2.scad
  ${TEST_SCAD_DIR}/3D/features/minkowski3-erosion.scad
  ${TEST_SCAD_DIR}/3D/features/nullspace-difference.scad
  ${TEST_SCAD_DIR}/misc/internal-cavity-polyhedron.scad
  ${TEST_SCAD_DIR}/3D/issues/issue1165.scad
	${TEST_SCAD_DIR}/3D/issues/issue1803.scad
	${TEST_SCAD_DIR}/3D/issues/issue2090.scad
	${TEST_SCAD_DIR}/3D/issues/issue2841.scad
	${TEST_SCAD_DIR}/3D/issues/issue2841b.scad
)

list(APPEND CGALHARDWARNING_FILES
  ${TEST_SCAD_DIR}/3D/issues/issue5862.scad
  ${TEST_SCAD_DIR}/3D/issues/issue6582.scad
  ${TEST_SCAD_DIR}/3D/misc/minkowski-rotate-extrude-convex.scad
)

list(APPEND MANIFOLDHARDWARNING_FILES
  ${TEST_SCAD_DIR}/3D/features/polyhedron-soup.scad
  ${TEST_SCAD_DIR}/3D/features/rotate_extrude-touch-edge.scad
  ${TEST_SCAD_DIR}/3D/features/rotate_extrude-touch-vertex.scad
  ${TEST_SCAD_DIR}/3D/issues/issue5862.scad
  ${TEST_SCAD_DIR}/3D/issues/issue5741.scad
  ${TEST_SCAD_DIR}/3D/issues/issue5555.scad
  ${TEST_SCAD_DIR}/3D/issues/issue5555b.scad
  ${TEST_SCAD_DIR}/3D/issues/issue5135.scad
  ${TEST_SCAD_DIR}/3D/issues/issue5135-good.scad
  # An inside-out polyhedron must be subtracted like a normal one (#7201).
  ${TEST_SCAD_DIR}/3D/misc/polyhedron-inside-out.scad
  # color(undef) must leave colors alone, like in preview (#5853).
  ${TEST_SCAD_DIR}/3D/misc/color-undef.scad
  # color(alpha=...) without RGB must preserve alpha and use default front color.
  ${TEST_SCAD_DIR}/3D/misc/color-partial.scad
  ${TEST_SCAD_DIR}/3D/misc/minkowski-unused-points.scad
  ${TEST_SCAD_DIR}/3D/misc/minkowski-rotate-extrude-convex.scad
)

# Manifoldness corner cases
set(FILES_MANIFOLD_CORNER_CASES
  ${TEST_SCAD_DIR}/3D/misc/tetracyl-slim.scad
  ${TEST_SCAD_DIR}/3D/misc/tetracyl-touch-edge.scad
  ${TEST_SCAD_DIR}/3D/misc/tetracyl-touch-edge-nonmanifold.scad
  ${TEST_SCAD_DIR}/3D/misc/tetracyl-touch-vertex.scad
  ${TEST_SCAD_DIR}/3D/misc/tetracyl-touch-vertex-nonmanifold.scad
  ${TEST_SCAD_DIR}/3D/misc/polyhedrons-touch-edge-nonmanifold.scad
  ${TEST_SCAD_DIR}/3D/misc/polyhedrons-touch-edge.scad
  ${TEST_SCAD_DIR}/3D/misc/polyhedrons-touch-vertex-nonmanifold.scad
  ${TEST_SCAD_DIR}/3D/misc/polyhedrons-touch-vertex.scad
  ${TEST_SCAD_DIR}/3D/misc/polyhedrons-touch-face-nonmanifold.scad
  ${TEST_SCAD_DIR}/3D/misc/polyhedrons-touch-face.scad
  ${TEST_SCAD_DIR}/3D/misc/polyhedron-self-touch-edge-nonmanifold.scad
  ${TEST_SCAD_DIR}/3D/misc/polyhedron-self-touch-edge.scad
  ${TEST_SCAD_DIR}/3D/misc/polyhedron-self-touch-face-nonmanifold.scad
  ${TEST_SCAD_DIR}/3D/misc/polyhedron-self-touch-face.scad
  ${TEST_SCAD_DIR}/3D/misc/polyhedron-self-touch-vertex-nonmanifold.scad
  ${TEST_SCAD_DIR}/3D/misc/polyhedron-self-touch-vertex.scad
  ${TEST_SCAD_DIR}/3D/misc/minkowski-cubes-touch-edge.scad
  ${TEST_SCAD_DIR}/3D/misc/minkowski-cubes-touch-vertex.scad
  ${TEST_SCAD_DIR}/3D/misc/minkowski-polyhedrons-touch-edge.scad
  ${TEST_SCAD_DIR}/3D/features/rotate_extrude-touch-edge.scad
  ${TEST_SCAD_DIR}/3D/features/rotate_extrude-touch-vertex.scad
)

# Manifoldness corner cases
set(FILES_CGAL_CORNER_CASES
  ${TEST_SCAD_DIR}/3D/misc/minkowski-cubes-touch-edge.scad
  ${TEST_SCAD_DIR}/3D/misc/minkowski-cubes-touch-vertex.scad
  ${TEST_SCAD_DIR}/3D/misc/minkowski-polyhedrons-touch-edge.scad
  ${TEST_SCAD_DIR}/3D/features/rotate_extrude-touch-edge.scad
)

##############################
# Define test configurations #
##############################
# Must be done BEFORE adding any tests

# Clear test config cache variables
foreach(CONFIG $CACHE{TEST_CONFIGS})
  unset(${CONFIG}_TEST_CONFIG CACHE)
endforeach()

# Heavy tests are tests taking more than 5 seconds on a decent 2023 desktop
set_test_config(Heavy FILES
  render-csg-cgal_issue267-normalization-crash
  render-cgal_issue267-normalization-crash
)

# Bugs
set_test_config(Bugs FILES ${BUGS_FILES} ${BUGS_2D_FILES} PREFIXES
 render-cgal render-manifold render-csg-cgal preview-cgal preview-manifold throwntogether-cgal throwntogether-manifold)
set_test_config(Bugs FILES ${BUGS_FILES} PREFIXES
  preview-off render-monotone
  preview-stl
  render-stl render-stl-manifold
  render-stk-force
  render-off render-force-manifold)

# Re-enable "fixed by manifold" bugs for Manifold
set_test_config(Bugs FILES
  # https://github.com/openscad/openscad/issues/3567
  render-cgal_linear_extrude-scale-zero-tests
  render-csg-cgal_linear_extrude-scale-zero-tests

)

# Remove bugs fixed by manifold from the Bugs tag, to guard against regressions
remove_test_config(Bugs FILES
  render-manifold_issue591
  render-manifold_issue791
  # FIXME: #802
  render-manifold_issue1455
)

# Examples
if(EXAMPLES_DIR)
  set_test_config(Examples FILES ${EXAMPLE_FILES} PREFIXES
    render-cgal render-manifold
    preview-cgal preview-manifold preview-manifold preview throwntogether-cgal throwntogether-manifold
    render-csg-cgal render-monotone
    preview-off render-off dump-examples)
  set_test_config(Examples FILES ${EXAMPLE_2D_FILES} PREFIXES render-dxf)
endif(EXAMPLES_DIR)

# If ctest is run with no configuration specified, then force "Default"
set_directory_properties(PROPERTIES TEST_INCLUDE_FILES "${CCSD}/cmake/EnforceConfig.cmake")

#############
# Add tests #
#############

# Types of tests:
# o echo: Just record console output
# o dump: Export .csg
# o render-cgal: Export to PNG using --render
# o render-force-cgal: Export to PNG using --render=force
# o render-manifold: Export to PNG using --render with --backend=manifold
# o render-force-manifold: Export to PNG using --render=force with --backend=manifold
# o preview-cgal: Export to PNG using OpenCSG
# o preview-manifold: Export to PNG in preview mode with --backend=manifold
# o throwntogether-cgal: Export to PNG using the Throwntogether renderer
# o throwntogether-manifold
# o render-csg-cgal: 1) Export to .csg, 2) import .csg and export to PNG (--render)
# o render-monotone: Same as render-cgal but with the "Monotone" color scheme
# o preview-stl: Export to STL, Re-import and render to PNG (--render)
# o render-stl: Export to STL, Re-import and render to PNG (--render=force)
# o preview-off: Export to OFF, Re-import and render to PNG (--render)
# o render-off: Export to STL, Re-import and render to PNG (--render=force)
# o render-dxf: Export to DXF, Re-import and render to PNG (--render=force)
#

add_cmdline_test(astdump OPENSCAD SUFFIX ast FILES
  ${MISC_FILES}
  ${TEST_SCAD_DIR}/functions/assert-expression-fail1-test.scad
  ${TEST_SCAD_DIR}/functions/assert-expression-fail2-test.scad
  ${TEST_SCAD_DIR}/functions/assert-expression-fail3-test.scad
  ${TEST_SCAD_DIR}/functions/assert-expression-tests.scad
  ${TEST_SCAD_DIR}/functions/bitwise-operators.scad
  ${TEST_SCAD_DIR}/functions/echo-expression-tests.scad
  ${TEST_SCAD_DIR}/functions/expression-precedence-tests.scad
  ${TEST_SCAD_DIR}/functions/let-test-single.scad
  ${TEST_SCAD_DIR}/functions/let-tests.scad
  ${TEST_SCAD_DIR}/functions/list-comprehensions.scad
  ${TEST_SCAD_DIR}/functions/exponent-operator-test.scad
  ${TEST_SCAD_DIR}/misc/ifelse-ast-dump.scad
  ${TEST_SCAD_DIR}/svg/id-layer-selection-test.scad
)
add_cmdline_test(astdump-stdio OPENSCAD SUFFIX ast FILES ${TEST_SCAD_DIR}/misc/allexpressions.scad STDIO EXPECTEDDIR astdump ARGS --export-format ast --trust-python)

add_cmdline_test(csgterm      OPENSCAD SUFFIX term FILES
  ${TEST_SCAD_DIR}/misc/allexpressions.scad
  ${TEST_SCAD_DIR}/misc/allfunctions.scad
  ${TEST_SCAD_DIR}/misc/allmodules.scad
)

add_cmdline_test(echo         OPENSCAD SUFFIX echo FILES ${ECHO_FILES})

# Unicode identifiers, NFC normalization, and the identifier security profile
# are supported independently of experimental features.
add_cmdline_test(echo OPENSCAD SUFFIX echo FILES ${TEST_SCAD_DIR}/misc/unicode-identifiers.scad)
add_cmdline_test(echo OPENSCAD SUFFIX echo FILES ${TEST_CUSTOMIZER_DIR}/unicode-identifiers-parameters.scad ARGS -p ${TEST_CUSTOMIZER_DIR}/unicode-identifiers-parameters.json -P decomposedKeys)
# Following -P argument: NFC: U+0047, U+0072, U+00F6, U+00DF; UTF-8: 47 72 C3 B6 C3 9F
# JSON set name: NFD: U+0047, U+0072, U+006F, U+0308, U+00DF; UTF-8: 47 72 6F CC 88 C3 9F
add_cmdline_test(echo-unicode-set-name-nfd OPENSCAD SUFFIX echo FILES ${TEST_CUSTOMIZER_DIR}/unicode-identifiers-parameters.scad EXPECTEDDIR echo ARGS -p ${TEST_CUSTOMIZER_DIR}/unicode-identifiers-parameters.json -P "Größ")
# Following -P argument: NFD: U+0048, U+006F, U+0308, U+0068, U+0065; UTF-8: 48 6F CC 88 68 65
# JSON set name: NFC: U+0048, U+00F6, U+0068, U+0065; UTF-8: 48 C3 B6 68 65
add_cmdline_test(echo-unicode-set-name-nfc OPENSCAD SUFFIX echo FILES ${TEST_CUSTOMIZER_DIR}/unicode-identifiers-parameters.scad EXPECTEDDIR echo ARGS -p ${TEST_CUSTOMIZER_DIR}/unicode-identifiers-parameters.json -P "Höhe")
# ASCII STL import warns about data after the first solid, but not about trailing white space.
add_test(NAME stl-import-multiple-solids-warning CONFIGURATIONS Default COMMAND ${OPENSCAD_BINPATH} -o stl-import-multiple-solids.stl ${TEST_SCAD_DIR}/stl/stl-import-multiple-solids.scad)
set_tests_properties(stl-import-multiple-solids-warning PROPERTIES PASS_REGULAR_EXPRESSION "WARNING: Ignoring data after the first solid, from line 31")
add_test(NAME stl-import-trailing-whitespace CONFIGURATIONS Default COMMAND ${OPENSCAD_BINPATH} -o stl-import-trailing-whitespace.stl ${TEST_SCAD_DIR}/stl/stl-import-trailing-whitespace.scad)
set_tests_properties(stl-import-trailing-whitespace PROPERTIES FAIL_REGULAR_EXPRESSION "WARNING|ERROR")
add_failing_test(parsererrors SUFFIX csg FILES ${TEST_SCAD_DIR}/misc/unicode-identifiers-fail.scad ARGS --retval=1)
# -q must still show fatal errors.
add_test(NAME quiet-shows-errors CONFIGURATIONS Default COMMAND ${OPENSCAD_BINPATH} -q -o quiet-shows-errors.stl ${TEST_SCAD_DIR}/misc/does-not-exist.scad)
set_tests_properties(quiet-shows-errors PROPERTIES PASS_REGULAR_EXPRESSION "ERROR: Can't open input file")

# trace-usermodule-parameters is on by default,
# but can generate very long outputs and potentially
# unstable outputs, when combined with recursive tests.
add_cmdline_test(echo         OPENSCAD SUFFIX echo FILES ${TEST_SCAD_DIR}/misc/recursion-test-vector.scad ARGS --trace-usermodule-parameters=false --trust-python)
add_cmdline_test(echo-trace-depth OPENSCAD SUFFIX echo FILES ${TEST_SCAD_DIR}/misc/trace-depth.scad ARGS --trace-depth=3)

add_cmdline_test(echo-stdio    OPENSCAD SUFFIX echo FILES ${TEST_SCAD_DIR}/misc/echo-tests.scad STDIO EXPECTEDDIR echo ARGS --export-format echo --trust-python)
add_cmdline_test(echo         OPENSCAD SUFFIX echo FILES ${TEST_SCAD_DIR}/misc/builtin-invalid-range-test.scad ARGS --check-parameter-ranges=on --trust-python)

# This test is quiet to speed up the test and to have a stable and reproducable output
add_cmdline_test(echo         OPENSCAD SUFFIX echo FILES ${TEST_SCAD_DIR}/issues/issue4172-echo-vector-stack-exhaust.scad ARGS --quiet --trace-usermodule-parameters=false --trust-python)

add_cmdline_test(dump           OPENSCAD FILES ${FEATURES_2D_FILES} ${FEATURES_3D_FILES} ${DEPRECATED_3D_FILES} ${MISC_FILES} SUFFIX csg ARGS --trust-python)
if(EXAMPLES_DIR)
  add_cmdline_test(dump-examples  OPENSCAD FILES ${EXAMPLE_FILES} SUFFIX csg ARGS)
endif(EXAMPLES_DIR)
# non-ASCII filenames
add_cmdline_test(export-csg-nonascii  OPENSCAD FILES ${TEST_SCAD_DIR}/misc/sfære.scad SUFFIX csg)

add_cmdline_test(render-cgal      OPENSCAD FILES ${RENDER_COMMON_FILES} EXPECTEDDIR render SUFFIX png ARGS --render --backend=cgal --trust-python)
add_cmdline_test(render-cgal      OPENSCAD FILES ${RENDER_DIFFERENT_EXPECTATIONS} SUFFIX png ARGS --render --backend=cgal --trust-python)
add_cmdline_test(render-cgal-rotate-extrude-convex OPENSCAD SUFFIX png FILES ${TEST_SCAD_DIR}/3D/misc/minkowski-rotate-extrude-convex.scad EXPECTEDDIR render ARGS --render --backend=cgal --trust-python)
# This tests that no warnings are issued when using CGAL for converting or processing geometry
add_cmdline_test(render-cgal-hardwarnings OPENSCAD SUFFIX png FILES ${CGALHARDWARNING_FILES} EXPECTEDDIR render ARGS --render --backend=cgal --hardwarnings)
add_cmdline_test(render-force-cgal OPENSCAD SUFFIX png FILES ${RENDERFORCETEST_FILES} ${FILES_CGAL_CORNER_CASES} ARGS --render=force --backend=cgal)
add_cmdline_test(render-stdio-cgal OPENSCAD SUFFIX png FILES ${RENDERSTDIOTEST_FILES} STDIO EXPECTEDDIR render ARGS --export-format png --render --backend=cgal)
if (ENABLE_MANIFOLD_TESTS)
add_cmdline_test(render-manifold OPENSCAD FILES ${RENDER_COMMON_FILES} EXPECTEDDIR render SUFFIX png ARGS --render --backend=manifold)
add_cmdline_test(render-manifold OPENSCAD FILES ${RENDER_DIFFERENT_EXPECTATIONS} SUFFIX png ARGS --render --backend=manifold)
add_cmdline_test(render-force-manifold      OPENSCAD SUFFIX png FILES ${RENDERFORCETEST_FILES} ${FILES_MANIFOLD_CORNER_CASES} EXPECTEDDIR render ARGS --render=force --backend=manifold)
# This tests that no warnings are issued when using Manifold for converting or processing geometry
add_cmdline_test(render-force-manifold-hardwarnings OPENSCAD SUFFIX png FILES ${MANIFOLDHARDWARNING_FILES} EXPECTEDDIR render ARGS --render=force --backend=manifold --hardwarnings --trust-python)
add_failing_test(hardwarnings-manifold SUFFIX stl FILES ${TEST_SCAD_DIR}/3D/misc/minkowski-cubes-touch-edge.scad ARGS --retval=1 --backend=manifold --hardwarnings --trust-python)
endif()

add_cmdline_test(preview-cgal    OPENSCAD FILES ${PREVIEW_COMMON_FILES} EXPECTEDDIR preview SUFFIX png ARGS --backend=cgal --trust-python)
add_cmdline_test(preview-cgal    OPENSCAD FILES ${PREVIEW_DIFFERENT_EXPECTATIONS} SUFFIX png ARGS --backend=cgal --trust-python)
add_cmdline_test(preview-cgal    OPENSCAD FILES ${PREVIEW_ERRORS} SUFFIX png ARGS --backend=cgal --trust-python)
if (ENABLE_MANIFOLD_TESTS)
add_cmdline_test(preview-manifold OPENSCAD SUFFIX png FILES ${PREVIEW_COMMON_FILES} EXPECTEDDIR preview ARGS --backend=manifold --trust-python)
add_cmdline_test(preview-manifold OPENSCAD SUFFIX png FILES ${PREVIEW_DIFFERENT_EXPECTATIONS} ARGS --backend=manifold --trust-python)
endif()

add_cmdline_test(throwntogether-cgal  OPENSCAD FILES ${ALL_THROWNTOGETHER_FILES} SUFFIX png EXPECTEDDIR throwntogether ARGS --preview=throwntogether --backend=cgal --trust-python)
add_cmdline_test(throwntogether-manifold  OPENSCAD FILES ${ALL_THROWNTOGETHER_FILES} SUFFIX png EXPECTEDDIR throwntogether ARGS --preview=throwntogether --backend=manifold --trust-python)

set(VIEWBOX_TEST "${TEST_SCAD_DIR}/svg/extruded/viewbox-test.scad")
foreach(TEST ${SVG_VIEWBOX_TESTS})
  add_cmdline_test(svgviewbox-${TEST} OPENSCAD ARGS --imgsize 600,600 "-Dfile=\"${TEST_DATA_DIR}/svg/viewbox/${TEST}.svg\";" SUFFIX png --trust-python FILES ${VIEWBOX_TEST})
endforeach()

add_cmdline_test(svgimport OPENSCAD ARGS --imgsize 600,600 --trust-python SUFFIX png FILES
  ${TEST_SCAD_DIR}/svg/extruded/box-w-holes.scad
  ${TEST_SCAD_DIR}/svg/extruded/simple-center.scad
  ${TEST_SCAD_DIR}/svg/extruded/stroke-closed-path.scad
  ${TEST_SCAD_DIR}/svg/extruded/dpi-default.scad
  ${TEST_SCAD_DIR}/svg/extruded/fill-none-closed.scad
)

#
# OBJECT echo tests
#

file(GLOB OBJECT_TEST ${TEST_SCAD_DIR}/experimental/object/*.scad)
add_cmdline_test(echo EXPERIMENTAL OPENSCAD SUFFIX echo FILES ${OBJECT_TEST} ARGS --trust-python --enable object-function)


#
# Export/import tests
#

list(APPEND EXPORT_STL_TEST_FILES
  ${TEST_SCAD_DIR}/stl/stl-export.scad
  ${TEST_SCAD_DIR}/misc/utf8-☠-3D.scad
)

# FIXME: Reintroduce
list(APPEND COLOR_EXPORT_TEST_FILES
  ${TEST_SCAD_DIR}/misc/color-export.scad
)

list(APPEND EXPORT_OBJ_TEST_FILES ${TEST_SCAD_DIR}/obj/obj-export.scad)
list(APPEND EXPORT_OBJ_TEST_FILES ${TEST_SCAD_DIR}/obj/obj-export-translated.scad)
list(APPEND EXPORT_OBJ_TEST_FILES ${TEST_SCAD_DIR}/obj/obj-import-export_dodecahedron.scad)
list(APPEND EXPORT_OBJ_TEST_FILES ${TEST_SCAD_DIR}/obj/obj-import-export_cube.scad)
list(APPEND EXPORT_OBJ_TEST_FILES ${TEST_SCAD_DIR}/3D/features/polyhedron-cube.scad)
list(APPEND EXPORT_OBJ_TEST_FILES ${TEST_SCAD_DIR}/rotate_extrude/rotate_extrude-axis-octahedron.scad)
list(APPEND EXPORT_OBJ_TEST_FILES ${TEST_SCAD_DIR}/misc/fe-without-feature.scad)
list(APPEND EXPORT_OBJ_TEST_FILES ${TEST_SCAD_DIR}/stl/stl-import-multiple-solids.scad)

if (ENABLE_LIB3MF_TESTS)
  list(APPEND EXPORT_3MF_TEST_FILES ${TEST_SCAD_DIR}/3mf/3mf-export.scad)
endif()
list(APPEND EXPORT_3MF_TEST_FILES ${TEST_SCAD_DIR}/3mf/3mf-export.scad)
list(APPEND EXPORT_3MF_LAZY_UNION_TEST_FILES ${TEST_SCAD_DIR}/experimental/lazyunion-color-cubes.scad)

list(APPEND EXPORT_POV_TEST_FILES ${TEST_SCAD_DIR}/pov/pov-export.scad)
list(APPEND EXPORT_POV_INVALID_COLOR_FILES ${TEST_SCAD_DIR}/pov/pov-export-invalid-color.scad)

list(APPEND EXPORT_PARAM_TEST_FILES
  ${TEST_SCAD_DIR}/issues/issue6597.scad
  ${TEST_SCAD_DIR}/issues/issue7013.scad
  ${TEST_SCAD_DIR}/issues/issue7291.scad
  ${TEST_CUSTOMIZER_DIR}/crlf-line-endings.scad
  ${TEST_CUSTOMIZER_DIR}/string-maxlength.scad
  ${TEST_CUSTOMIZER_DIR}/string-backslash.scad
  ${TEST_CUSTOMIZER_DIR}/string-backslash-crlf.scad
)

list(APPEND EXPORT_IMPORT_3D_FILES
  ${TEST_SCAD_DIR}/3D/features/mirror-tests.scad
  ${TEST_SCAD_DIR}/3D/features/polyhedron-nonplanar-tests.scad
  ${TEST_SCAD_DIR}/3D/features/rotate_extrude-tests.scad
  ${TEST_SCAD_DIR}/3D/features/union-coincident-test.scad
  ${TEST_SCAD_DIR}/3D/issues/fn_bug.scad
  ${TEST_SCAD_DIR}/3D/issues/issue1105c.scad
  ${TEST_SCAD_DIR}/3D/issues/issue1215.scad
  ${TEST_SCAD_DIR}/3D/issues/issue1215b.scad
  ${TEST_SCAD_DIR}/3D/issues/issue1221.scad
  ${TEST_SCAD_DIR}/3D/issues/issue1225.scad
  ${TEST_SCAD_DIR}/3D/issues/issue1258.scad
  ${TEST_SCAD_DIR}/3D/issues/issue2259.scad
  ${TEST_SCAD_DIR}/3D/issues/issue5216.scad
  ${TEST_SCAD_DIR}/misc/bad-stl-pcbvicebar.scad
  ${TEST_SCAD_DIR}/misc/bad-stl-tardis.scad
  ${TEST_SCAD_DIR}/misc/bad-stl-wing.scad
  ${TEST_SCAD_DIR}/misc/nonmanifold-polyhedron.scad
  ${TEST_SCAD_DIR}/misc/preview_variable.scad
)

list(APPEND EXPORT_IMPORT_3D_DIFFERENT_FILES
  ${TEST_SCAD_DIR}/3D/issues/issue904.scad
  ${TEST_SCAD_DIR}/3D/issues/issue1105.scad
  ${TEST_SCAD_DIR}/3D/issues/issue1105b.scad
  ${TEST_SCAD_DIR}/3D/issues/issue1105d.scad
  ${TEST_SCAD_DIR}/3D/issues/issue1215c.scad
  ${TEST_SCAD_DIR}/misc/internal-cavity.scad
  ${TEST_SCAD_DIR}/misc/internal-cavity-polyhedron.scad
  ${TEST_SCAD_DIR}/misc/rotate_extrude-hole.scad
)

list(APPEND EXPORT_IMPORT_3D_DIFFERENT_MANIFOLD_FILES
  ${TEST_SCAD_DIR}/3D/features/polyhedron-tests.scad
)

#
# There are some caveats with export and import, so we need to test a few combinations:
# 1. It may be possible to export a non-manifold mesh (e.g. malformed polyhedron) due to
#    no manifoldness checks at export time. This is by design, e.g. to allow users to
#    troubleshoot externally.
# 2. It may be possible to import such non-manifolds and preview or render them, but it will
#    likely fail when trying to construct a data structure requiring manifold objects (e.g. --render=force)
#
# This leads to three types of tests:
# 1. <format>render: Manifold object export + render (both with --render=force)
# 2. <format>preview: Non-manifold polyhedron export + preview
# 3. <format>render: Complex Manifold polyhedron export + render (both with --render=force)
#    e.g. self-touching polyhedron or malformed but repairable.
#


# Export tests (compare actually exported files)
add_cmdline_test(export-stl              EXPERIMENTAL OPENSCAD SUFFIX stl FILES ${EXPORT_STL_TEST_FILES} ARGS  --render --trust-python)
add_cmdline_test(export-stl-stdout       EXPERIMENTAL OPENSCAD SUFFIX stl FILES ${EXPORT_STL_TEST_FILES} STDIO EXPECTEDDIR export-stl ARGS --render --export-format asciistl --trust-python)
if (ENABLE_MANIFOLD_TESTS)
add_cmdline_test(export-stl-manifold     EXPERIMENTAL OPENSCAD SUFFIX stl FILES ${EXPORT_STL_TEST_FILES} EXPECTEDDIR export-stl ARGS  --backend=manifold --render --trust-python)
endif()

add_cmdline_test(export-binstl           EXPERIMENTAL OPENSCAD SUFFIX stl FILES ${EXPORT_STL_TEST_FILES} ARGS  --render --export-format binstl --trust-python)
add_cmdline_test(export-binstl-stdout    EXPERIMENTAL OPENSCAD SUFFIX stl FILES ${EXPORT_STL_TEST_FILES} STDIO EXPECTEDDIR export-binstl ARGS --render --export-format binstl --trust-python)


add_cmdline_test(export-off              OPENSCAD SUFFIX off FILES ${TEST_SCAD_DIR}/obj/obj-export-translated.scad)
add_cmdline_test(export-wrl              OPENSCAD SUFFIX wrl FILES ${TEST_SCAD_DIR}/obj/obj-export-translated.scad)

add_cmdline_test(export-obj              EXPERIMENTAL OPENSCAD SUFFIX obj FILES ${EXPORT_OBJ_TEST_FILES} ARGS  --trust-python)
# linear_extrude(segments=...): the exported vertices show how each outline is subdivided.
# The expected faces depend on how the caps are triangulated, which differs without Manifold.
if (ENABLE_MANIFOLD_TESTS)
file(GLOB LINEAR_EXTRUDE_SEGMENTS_FILES ${TEST_SCAD_DIR}/linear_extrude/linear_extrude-segments-*.scad)
add_cmdline_test(linear_extrude-segments OPENSCAD SUFFIX obj FILES ${LINEAR_EXTRUDE_SEGMENTS_FILES})
endif()
add_cmdline_test(export-pov-as-is        EXPERIMENTAL OPENSCAD SUFFIX pov FILES ${EXPORT_POV_TEST_FILES} ARGS --backend=manifold --trust-python)

# A 3MF file with an empty mesh object still imports its other objects.
if (ENABLE_LIB3MF_TESTS)
  add_cmdline_test(import-3mf-empty-mesh OPENSCAD SUFFIX obj FILES ${TEST_SCAD_DIR}/3mf/3mf-import-empty-mesh.scad)
endif()
if (ENABLE_LIB3MF_TESTS)
add_cmdline_test(export-3mf              EXPERIMENTAL OPENSCAD SUFFIX 3mf FILES ${EXPORT_3MF_LAZY_UNION_TEST_FILES} ARGS --enable=lazy-union)
#add_cmdline_test(export-3mf-stdio        OPENSCAD SUFFIX 3mf FILES ${EXPORT_3MF_TEST_FILES} STDIO ARGS --export-format 3mf)
add_cmdline_test(import-3mf              OPENSCAD SUFFIX obj FILES ${3MF_IMPORT_EXPORT_FILES})
endif()
add_cmdline_test(export-pov-translate-1  EXPERIMENTAL OPENSCAD SUFFIX pov FILES ${EXPORT_POV_TEST_FILES} ARGS  --backend=manifold --camera=0,0,0,0,0,0,140 --trust-python)
add_cmdline_test(export-pov-translate-2  EXPERIMENTAL OPENSCAD SUFFIX pov FILES ${EXPORT_POV_TEST_FILES} ARGS  --backend=manifold --camera=10,0,0,0,0,0,140 --trust-python)
add_cmdline_test(export-pov-translate-3  EXPERIMENTAL OPENSCAD SUFFIX pov FILES ${EXPORT_POV_TEST_FILES} ARGS  --backend=manifold --camera=0,10,0,0,0,0,140 --trust-python)
add_cmdline_test(export-pov-translate-4  EXPERIMENTAL OPENSCAD SUFFIX pov FILES ${EXPORT_POV_TEST_FILES} ARGS  --backend=manifold --camera=0,0,10,0,0,0,140 --trust-python)
add_cmdline_test(export-pov-rotate-1     EXPERIMENTAL OPENSCAD SUFFIX pov FILES ${EXPORT_POV_TEST_FILES} ARGS  --backend=manifold --camera=0,0,0,90,0,0,140 --trust-python)
add_cmdline_test(export-pov-rotate-2     EXPERIMENTAL OPENSCAD SUFFIX pov FILES ${EXPORT_POV_TEST_FILES} ARGS  --backend=manifold --camera=0,0,0,0,90,0,140 --trust-python)
add_cmdline_test(export-pov-rotate-3     EXPERIMENTAL OPENSCAD SUFFIX pov FILES ${EXPORT_POV_TEST_FILES} ARGS  --backend=manifold --camera=0,0,0,0,0,90,140 --trust-python)
add_cmdline_test(export-pov-distance-1   EXPERIMENTAL OPENSCAD SUFFIX pov FILES ${EXPORT_POV_TEST_FILES} ARGS  --backend=manifold --camera=0,0,0,0,0,0,100 --trust-python)
add_cmdline_test(export-pov-all          EXPERIMENTAL OPENSCAD SUFFIX pov FILES ${EXPORT_POV_TEST_FILES} ARGS  --backend=manifold --camera=1,2,3,4,5,6,7 --trust-python)
add_cmdline_test(export-pov-invalid-color EXPERIMENTAL OPENSCAD SUFFIX pov FILES ${EXPORT_POV_INVALID_COLOR_FILES} ARGS --backend=manifold --trust-python)

# Export parameters, observe exported files and console output
add_cmdline_test(export-param            OPENSCAD SUFFIX json FILES ${EXPORT_PARAM_TEST_FILES} ARGS --export-format param)
add_failing_test(export-param-hardwarnings        SUFFIX json FILES ${TEST_SCAD_DIR}/issues/issue7013.scad ARGS --retval=1 --export-format param --hardwarnings)
add_failing_test(export-paramset-hardwarnings     SUFFIX json FILES ${TEST_SCAD_DIR}/issues/issue7013.scad ARGS --retval=1 --export-format param --hardwarnings -p ${TEST_SCAD_DIR}/issues/issue7013.json -P Defaults)

add_cmdline_test(echo-param-no-setname OPENSCAD SUFFIX echo FILES ${TEST_SCAD_DIR}/issues/issue7013.scad ARGS -p ${TEST_SCAD_DIR}/issues/issue7013.json)
add_cmdline_test(echo-param-no-filename OPENSCAD SUFFIX echo FILES ${TEST_SCAD_DIR}/issues/issue7013.scad ARGS -P Defaults)
# The warning shows the -p path as given, which is absolute here, so match it with a regex
add_test(NAME echo-paramset-missing CONFIGURATIONS Default COMMAND ${OPENSCAD_BINPATH} ${TEST_SCAD_DIR}/issues/issue7013.scad -p ${TEST_SCAD_DIR}/issues/issue7013.json -P NoSuchSet --export-format echo -o -)
set_tests_properties(echo-paramset-missing PROPERTIES PASS_REGULAR_EXPRESSION "WARNING: Parameter set 'NoSuchSet' not found in '[^']*issue7013\\.json', using the default values")
add_failing_test(echo-paramset-unreadable SUFFIX echo FILES ${TEST_SCAD_DIR}/issues/issue7013.scad ARGS --retval=1 -p ${TEST_SCAD_DIR}/issues/does-not-exist.json -P Defaults)
add_cmdline_test(echo-paramset OPENSCAD SUFFIX echo FILES ${TEST_SCAD_DIR}/issues/issue7013.scad ARGS -p ${TEST_SCAD_DIR}/issues/issue7013.json -P Defaults)

# Trivial Export/Import files: Sanity-checks bidirectional file format import/export
set(SIMPLE_EXPORT_IMPORT_2D_FILES ${TEST_SCAD_DIR}/misc/square10.scad)
set(SIMPLE_EXPORT_IMPORT_3D_FILES ${TEST_SCAD_DIR}/misc/cube10.scad)
set(SIMPLE_EXPORT_IMPORT_NON_MANIFOLD ${TEST_SCAD_DIR}/3D/misc/polyhedron-single-triangle.scad)

set(EXPORT_IMPORT_2D_RENDER_FILES ${SIMPLE_EXPORT_IMPORT_2D_TESTS} ${FILES_2D})

set(EXPORT_IMPORT_3D_PREVIEW_FILES ${SIMPLE_EXPORT_IMPORT_NON_MANIFOLD} ${SIMPLE_EXPORT_IMPORT_3D_FILES})
set(EXPORT_IMPORT_3D_RENDER_FILES ${SIMPLE_EXPORT_IMPORT_3D_FILES} ${EXPORT_IMPORT_3D_FILES})
list(REMOVE_ITEM EXPORT_IMPORT_3D_RENDER_FILES
  # Non-manifold polyhedrons can never be rendered
  ${TEST_SCAD_DIR}/misc/nonmanifold-polyhedron.scad
)
set(EXPORT_IMPORT_3D_RENDERMANIFOLD_FILES ${EXPORT_IMPORT_3D_RENDER_FILES})

# Export-import tests
add_cmdline_test(render-monotone OPENSCAD SUFFIX png FILES ${EXPORT_IMPORT_3D_PREVIEW_FILES} ${SIMPLE_EXPORT_IMPORT_2D_FILES} ARGS --colorscheme=Monotone --render --trust-python)
add_cmdline_test(preview-stl SCRIPT ${EXPORT_IMPORT_PNGTEST_PY} SUFFIX png FILES ${EXPORT_IMPORT_3D_PREVIEW_FILES} EXPECTEDDIR render-monotone ARGS ${OPENSCAD_EXE_ARG} --format=STL --trust-python)
add_cmdline_test(preview-off SCRIPT ${EXPORT_IMPORT_PNGTEST_PY} SUFFIX png FILES ${EXPORT_IMPORT_3D_PREVIEW_FILES} EXPECTEDDIR render-monotone ARGS ${OPENSCAD_EXE_ARG} --format=OFF --trust-python)
add_cmdline_test(preview-obj SCRIPT ${EXPORT_IMPORT_PNGTEST_PY} SUFFIX png FILES ${EXPORT_IMPORT_3D_PREVIEW_FILES} EXPECTEDDIR render-monotone ARGS ${OPENSCAD_EXE_ARG} --format=OBJ --trust-python)

add_cmdline_test(render-csg-cgal SCRIPT ${EXPORT_IMPORT_PNGTEST_PY} SUFFIX png FILES ${RENDER_COMMON_FILES} EXPECTEDDIR render ARGS ${OPENSCAD_EXE_ARG} --format=csg --render --backend=cgal --trust-python)
add_cmdline_test(render-csg-cgal SCRIPT ${EXPORT_IMPORT_PNGTEST_PY} SUFFIX png FILES ${RENDER_DIFFERENT_EXPECTATIONS} EXPECTEDDIR render-cgal ARGS ${OPENSCAD_EXE_ARG} --format=csg --render --backend=cgal)
add_cmdline_test(render-stl SCRIPT ${EXPORT_IMPORT_PNGTEST_PY} SUFFIX png FILES ${EXPORT_IMPORT_3D_RENDER_FILES} EXPECTEDDIR render-monotone ARGS ${OPENSCAD_EXE_ARG} --format=STL --render=force)
add_cmdline_test(render-off-cgal SCRIPT ${EXPORT_IMPORT_PNGTEST_PY} SUFFIX png FILES ${EXPORT_IMPORT_3D_RENDER_FILES} EXPECTEDDIR render-monotone ARGS ${OPENSCAD_EXE_ARG} --format=OFF --render=force --backend=cgal --trust-python)
add_cmdline_test(render-off-cgal SCRIPT ${EXPORT_IMPORT_PNGTEST_PY} SUFFIX png FILES ${EXPORT_IMPORT_3D_DIFFERENT_FILES} EXPECTEDDIR render-monotone ARGS ${OPENSCAD_EXE_ARG} --format=OFF --render=force --backend=cgal --trust-python)
add_cmdline_test(render-obj SCRIPT ${EXPORT_IMPORT_PNGTEST_PY} SUFFIX png FILES ${EXPORT_IMPORT_3D_RENDER_FILES} EXPECTEDDIR render-monotone ARGS ${OPENSCAD_EXE_ARG} --format=OBJ --render=force --trust-python)

if (ENABLE_MANIFOLD_TESTS)
set(render-off-manifold_FILES ${EXPORT_IMPORT_3D_RENDERMANIFOLD_FILES})
list(REMOVE_ITEM render-off-manifold_FILES
 ${TEST_SCAD_DIR}/misc/cube10.scad
 ${TEST_SCAD_DIR}/3D/features/polyhedron-tests.scad
)
if (ENABLE_LIB3MF_TESTS)
  set(render-3mf-manifold_FILES ${render-off-manifold_FILES})
endif()
add_cmdline_test(render-off-manifold SCRIPT ${EXPORT_IMPORT_PNGTEST_PY} SUFFIX png FILES ${EXPORT_IMPORT_3D_RENDER_FILES} EXPECTEDDIR render-monotone ARGS ${OPENSCAD_EXE_ARG} --format=OFF --render=force --backend=manifold --trust-python)
add_cmdline_test(render-off-manifold SCRIPT ${EXPORT_IMPORT_PNGTEST_PY} SUFFIX png FILES ${EXPORT_IMPORT_3D_DIFFERENT_FILES} EXPECTEDDIR render ARGS ${OPENSCAD_EXE_ARG} --format=OFF --render=force --backend=manifold --trust-python)
add_cmdline_test(render-off-manifold SCRIPT ${EXPORT_IMPORT_PNGTEST_PY} SUFFIX png FILES ${EXPORT_IMPORT_3D_DIFFERENT_MANIFOLD_FILES} EXPECTEDDIR render-manifold ARGS ${OPENSCAD_EXE_ARG} --format=OFF --render=force --backend=manifold --trust-python)
add_cmdline_test(render-off-manifold SCRIPT ${EXPORT_IMPORT_PNGTEST_PY} SUFFIX png FILES ${FILES_MANIFOLD_CORNER_CASES} ARGS ${OPENSCAD_EXE_ARG} --format=OFF --render=force --backend=manifold --trust-python)

add_cmdline_test(render-stl-manifold SCRIPT ${EXPORT_IMPORT_PNGTEST_PY} SUFFIX png FILES ${EXPORT_IMPORT_3D_RENDERMANIFOLD_FILES} EXPECTEDDIR render-monotone ARGS ${OPENSCAD_EXE_ARG} --format=STL --render=force --backend=manifold --trust-python)
add_cmdline_test(render-stl-manifold SCRIPT ${EXPORT_IMPORT_PNGTEST_PY} SUFFIX png FILES ${FILES_MANIFOLD_CORNER_CASES} EXPECTEDDIR render-off-manifold ARGS ${OPENSCAD_EXE_ARG} --format=STL --render=force --backend=manifold --trust-python)

add_cmdline_test(render-obj-manifold SCRIPT ${EXPORT_IMPORT_PNGTEST_PY} SUFFIX png FILES ${EXPORT_IMPORT_3D_RENDERMANIFOLD_FILES} EXPECTEDDIR render-monotone ARGS ${OPENSCAD_EXE_ARG} --format=OBJ --render=force --backend=manifold --trust-python)
add_cmdline_test(render-obj-manifold SCRIPT ${EXPORT_IMPORT_PNGTEST_PY} SUFFIX png FILES ${FILES_MANIFOLD_CORNER_CASES} EXPECTEDDIR render-off-manifold ARGS ${OPENSCAD_EXE_ARG} --format=OBJ --render=force --backend=manifold --trust-python)
endif(ENABLE_MANIFOLD_TESTS)

if (ENABLE_LIB3MF_TESTS)
add_cmdline_test(preview-3mf         SCRIPT ${EXPORT_IMPORT_PNGTEST_PY} SUFFIX png FILES ${EXPORT_IMPORT_3D_PREVIEW_FILES} EXPECTEDDIR render-monotone ARGS ${OPENSCAD_EXE_ARG} --format=3MF --trust-python)
add_cmdline_test(render-3mf-cgal     SCRIPT ${EXPORT_IMPORT_PNGTEST_PY} SUFFIX png FILES ${EXPORT_IMPORT_3D_RENDER_FILES} EXPECTEDDIR render-monotone ARGS ${OPENSCAD_EXE_ARG} --format=3MF --render=force --backend=cgal --trust-python)
add_cmdline_test(render-3mf-cgal     SCRIPT ${EXPORT_IMPORT_PNGTEST_PY} SUFFIX png FILES ${EXPORT_IMPORT_3D_DIFFERENT_FILES} EXPECTEDDIR render-monotone ARGS ${OPENSCAD_EXE_ARG} --format=3MF --render=force --backend=cgal --trust-python)
add_cmdline_test(render-3mf-manifold SCRIPT ${EXPORT_IMPORT_PNGTEST_PY} SUFFIX png FILES ${EXPORT_IMPORT_3D_RENDER_FILES} EXPECTEDDIR render-monotone ARGS ${OPENSCAD_EXE_ARG} --format=3MF --render=force --backend=manifold --trust-python)
add_cmdline_test(render-3mf-manifold SCRIPT ${EXPORT_IMPORT_PNGTEST_PY} SUFFIX png FILES ${EXPORT_IMPORT_3D_DIFFERENT_FILES} EXPECTEDDIR render ARGS ${OPENSCAD_EXE_ARG} --format=3MF --render=force --backend=manifold --trust-python)
add_cmdline_test(render-3mf-manifold SCRIPT ${EXPORT_IMPORT_PNGTEST_PY} SUFFIX png FILES ${EXPORT_IMPORT_3D_DIFFERENT_MANIFOLD_FILES} EXPECTEDDIR render-manifold ARGS ${OPENSCAD_EXE_ARG} --format=3MF --render=force --backend=manifold --trust-python)
endif()

add_cmdline_test(render-dxf  SCRIPT ${EXPORT_IMPORT_PNGTEST_PY} SUFFIX png FILES ${EXPORT_IMPORT_2D_RENDER_FILES} ${SCAD_DXF_FILES} EXPECTEDDIR render ARGS ${OPENSCAD_EXE_ARG} --format=DXF --render=force --trust-python)
add_cmdline_test(render-svg  SCRIPT ${EXPORT_IMPORT_PNGTEST_PY} SUFFIX png FILES ${EXPORT_IMPORT_2D_RENDER_FILES} ${SCAD_SVG_FILES} EXPECTEDDIR render ARGS ${OPENSCAD_EXE_ARG} --format=SVG --render=force --trust-python)

# SVG Export
add_cmdline_test(export-svg SCRIPT ${EXPORT_IMPORT_PNGTEST_PY} SUFFIX svg FILES ${SCAD_SVG_FILES} ARGS ${OPENSCAD_EXE_ARG} --format=SVG --trust-python)
add_cmdline_test(export-svg-fill-stroke SCRIPT ${EXPORT_IMPORT_PNGTEST_PY} SUFFIX svg FILES ${SCAD_SVG_FILES} ARGS ${OPENSCAD_EXE_ARG} --format=SVG -O export-svg/fill=true -O export-svg/fill-color=cyan -O export-svg/stroke-color=magenta -O export-svg/stroke-width=3 --trust-python)
add_cmdline_test(export-svg-fill-only SCRIPT ${EXPORT_IMPORT_PNGTEST_PY} SUFFIX svg FILES ${SCAD_SVG_FILES} ARGS ${OPENSCAD_EXE_ARG} --format=SVG -O export-svg/fill=true -O export-svg/fill-color=blue -O export-svg/stroke=false --trust-python)

# FIXME: We don't actually need to compare the output of cgalstlsanitytest
# with anything. It's self-contained and returns != 0 on error
add_cmdline_test(export-stl-sanitytest  SCRIPT ${STLEXPORTSANITYTEST_PY} SUFFIX txt FILES ${TEST_SCAD_DIR}/misc/normal-nan.scad ARGS ${OPENSCAD_EXE_ARG} --trust-python)

# Export/import color support
add_cmdline_test(offcolorpngtest EXPERIMENTAL SCRIPT ${EXPORT_IMPORT_PNGTEST_PY} SUFFIX png FILES ${COLOR_3D_TEST_FILES} EXPECTEDDIR render-manifold ARGS ${OPENSCAD_EXE_ARG} --format=OFF --backend=manifold --render --trust-python)
if (ENABLE_LIB3MF_TESTS)
  add_cmdline_test(3mfcolorpngtest EXPERIMENTAL SCRIPT ${EXPORT_IMPORT_PNGTEST_PY} SUFFIX png FILES ${COLOR_3D_TEST_FILES} EXPECTEDDIR render-manifold ARGS ${OPENSCAD_EXE_ARG} --format=3MF --backend=manifold --render --trust-python)
endif()

# PDF Export
add_cmdline_test(export-pdf SCRIPT ${EXPORT_PNGTEST_PY} SUFFIX png FILES ${SCAD_PDF_FILES} ARGS ${OPENSCAD_EXE_ARG} --format=PDF -O export-pdf/show-scale=false KERNEL Square:2 --trust-python)
add_cmdline_test(export-pdf-fill SCRIPT ${EXPORT_PNGTEST_PY} SUFFIX png FILES ${SCAD_PDF_FILES} ARGS ${OPENSCAD_EXE_ARG} --format=PDF -O export-pdf/show-scale=false -O export-pdf/fill=true -O export-pdf/fill-color=cyan -O export-pdf/stroke-color=magenta -O export-pdf/stroke-width=1 KERNEL Square:2 --trust-python)

# Expected failing tests
add_failing_test(stlfailedtest         SUFFIX stl  FILES ${TEST_SCAD_DIR}/misc/empty-union.scad ARGS --retval=1 --trust-python)
add_failing_test(offfailedtest         SUFFIX off  FILES ${TEST_SCAD_DIR}/misc/empty-union.scad ARGS --retval=1 --trust-python)
add_failing_test(parsererrors          SUFFIX stl  FILES ${FAILING_FILES} ARGS --retval=1 --trust-python)
if(EXPERIMENTAL)
  add_failing_test(pythonscadfailedtest  SUFFIX stl FILES ${PYTHONSCAD_FAILING_FILES} ARGS --retval=1 --trust-python)
endif()
# Invalid option values
add_failing_test(invalid-camera        SUFFIX echo FILES ${TEST_SCAD_DIR}/3D/features/cube-tests.scad ARGS --retval=1 --camera=0,0,0,a,b,c,10 --trust-python)
add_failing_test(invalid-imgsize       SUFFIX echo FILES ${TEST_SCAD_DIR}/3D/features/cube-tests.scad ARGS --retval=1 --imgsize=a,b --trust-python)
add_failing_test(invalid-flag          SUFFIX echo FILES ${TEST_SCAD_DIR}/3D/features/cube-tests.scad ARGS --retval=1 --check-parameters=maybe --trust-python)
# Image wider than any driver's maximum renderbuffer size: no complete framebuffer to render into
add_failing_test(png-too-large         SUFFIX png  FILES ${TEST_SCAD_DIR}/misc/cube10.scad ARGS --retval=1 --imgsize=100000,1)
add_failing_test(png-render-too-large  SUFFIX png  FILES ${TEST_SCAD_DIR}/misc/cube10.scad ARGS --retval=1 --imgsize=100000,1 --render)
# Hardwarning Test
add_failing_test(hardwarnings          SUFFIX echo FILES ${TEST_SCAD_DIR}/misc/errors-warnings.scad ARGS --retval=1 --hardwarnings --trust-python)
add_failing_test(hardwarnings-cgal     SUFFIX stl  FILES ${TEST_SCAD_DIR}/3D/misc/minkowski-quantize-warning.scad ARGS --retval=1 --backend=cgal --hardwarnings --trust-python)

# Verify that test framework is paying attention to alpha channel, issue 1492
#add_cmdline_test(openscad-colorscheme-cornfield-alphafail  ARGS --colorscheme=Cornfield SUFFIX png FILES ${EXAMPLES_DIR}/Basics/logo.scad)

# The "expected image" supplied for this "alphafail" test has the alpha channel for all background pixels cleared (a==0),
# when they should be opaque (a==1) for this colorscheme.
# So if test framework is functioning properly then the image comparison should fail.
# Commented out because the master branch isn't capable of making the expected image yet.
# Also TEST_GENERATE=1 makes an expected image that makes the test fail.
#set_property(TEST openscad-colorscheme-cornfield-alphafail_logo PROPERTY WILL_FAIL TRUE)

#
# Customizer tests
#
set(SET_OF_PARAM_TEST "${TEST_CUSTOMIZER_DIR}/setofparameter.scad")
set(SET_OF_PARAM_JSON "${TEST_CUSTOMIZER_DIR}/setofparameter.json")
add_cmdline_test(customizer OPENSCAD ARGS SUFFIX ast FILES
  ${TEST_CUSTOMIZER_DIR}/description.scad
  ${TEST_CUSTOMIZER_DIR}/parameter.scad
  ${TEST_CUSTOMIZER_DIR}/allmodulescomment.scad
  ${TEST_CUSTOMIZER_DIR}/allfunctionscomment.scad
  ${TEST_CUSTOMIZER_DIR}/allexpressionscomment.scad
  ${TEST_CUSTOMIZER_DIR}/group.scad
)
add_cmdline_test(customizer-first          OPENSCAD FILES ${SET_OF_PARAM_TEST} SUFFIX ast ARGS -p ${SET_OF_PARAM_JSON} -P firstSet --trust-python)
add_cmdline_test(customizer-wrong          OPENSCAD FILES ${SET_OF_PARAM_TEST} SUFFIX ast ARGS -p ${SET_OF_PARAM_JSON} -P wrongSetValues --trust-python)
add_cmdline_test(customizer-incomplete     OPENSCAD FILES ${SET_OF_PARAM_TEST} SUFFIX ast ARGS -p ${SET_OF_PARAM_JSON} -P thirdSet --trust-python)
add_cmdline_test(customizer-imgset         OPENSCAD FILES ${SET_OF_PARAM_TEST} SUFFIX ast ARGS -p ${SET_OF_PARAM_JSON} -P imagine --trust-python)
add_cmdline_test(customizer-setNameWithDot OPENSCAD FILES ${SET_OF_PARAM_TEST} SUFFIX ast ARGS -p ${SET_OF_PARAM_JSON} -P Name.dot --trust-python)

# Variable override (-D arg)
add_cmdline_test(openscad-override         OPENSCAD FILES ${TEST_SCAD_DIR}/misc/override.scad SUFFIX echo ARGS -D a=3$<SEMICOLON>)

#
# Camera tests
#
# Test transcription of --camera options to $vp* for 7-argument --camera.
add_cmdline_test(echo-cli-view-variables-7         OPENSCAD SUFFIX echo FILES ${TEST_SCAD_DIR}/misc/test-view-variables.scad ARGS --camera 10,20,30,40,50,60,70 --trust-python)
add_cmdline_test(dump-cli-view-variables-7         OPENSCAD SUFFIX csg FILES ${TEST_SCAD_DIR}/misc/test-view-variables.scad ARGS --camera 10,20,30,40,50,60,70 --trust-python)
add_cmdline_test(preview-cli-view-variables-7      OPENSCAD SUFFIX png FILES ${TEST_SCAD_DIR}/misc/test-view-variables.scad ARGS --camera 10,20,30,40,50,60,70 --trust-python)

# Test transcription of --camera options to $vp* for 6-argument --camera.
add_cmdline_test(echo-cli-view-variables-6         OPENSCAD SUFFIX echo FILES ${TEST_SCAD_DIR}/misc/test-view-variables.scad ARGS --camera 10,20,30,40,50,60 --trust-python)
add_cmdline_test(dump-cli-view-variables-6         OPENSCAD SUFFIX csg FILES ${TEST_SCAD_DIR}/misc/test-view-variables.scad ARGS --camera 10,20,30,40,50,60 --trust-python)
add_cmdline_test(preview-cli-view-variables-6      OPENSCAD SUFFIX png FILES ${TEST_SCAD_DIR}/misc/test-view-variables.scad ARGS --camera 10,20,30,40,50,60 --trust-python)

set(CAMERA_TEST           "${TEST_SCAD_DIR}/3D/misc/camera-tests.scad")
set(CAMERA_TEST_OFFCENTER "${TEST_SCAD_DIR}/3D/misc/camera-tests-offcenter.scad")
set(CAMERA_TEST_VP        "${TEST_SCAD_DIR}/3D/misc/camera-vp.scad")
# Image output parameters
add_cmdline_test(openscad-imgsize          OPENSCAD FILES ${CAMERA_TEST} SUFFIX png ARGS --imgsize 100,100 --trust-python)
add_cmdline_test(openscad-imgstretch       OPENSCAD FILES ${CAMERA_TEST} SUFFIX png ARGS --imgsize 500,100 --trust-python)
add_cmdline_test(openscad-imgstretch2      OPENSCAD FILES ${CAMERA_TEST} SUFFIX png ARGS --imgsize 100,500 --trust-python)
# Perspective gimbal cam
set(IMGSIZE "--imgsize=500,500")
add_cmdline_test(openscad-camdist          OPENSCAD FILES ${CAMERA_TEST} SUFFIX png ARGS ${IMGSIZE} --camera=0,0,0,90,0,90,200 --trust-python)
add_cmdline_test(openscad-camrot           OPENSCAD FILES ${CAMERA_TEST} SUFFIX png ARGS ${IMGSIZE} --camera=0,0,0,440,337.5,315,200 --trust-python)
add_cmdline_test(openscad-camtrans         OPENSCAD FILES ${CAMERA_TEST} SUFFIX png ARGS ${IMGSIZE} --camera=100,-20,-10,90,0,90,200 --trust-python)
add_cmdline_test(openscad-camtrans-viewall OPENSCAD FILES ${CAMERA_TEST} SUFFIX png ARGS ${IMGSIZE} --camera=100,-20,-10,90,0,90,6000 --viewall --trust-python)
add_cmdline_test(openscad-camtrans-viewall-offcenter OPENSCAD FILES ${CAMERA_TEST_OFFCENTER} SUFFIX png ARGS ${IMGSIZE} --camera=0,0,0,30,40,50,10 --viewall --autocenter --trust-python)
# Orthographic gimbal cam
add_cmdline_test(openscad-camortho         OPENSCAD FILES ${CAMERA_TEST} SUFFIX png ARGS ${IMGSIZE} --camera=100,-20,-20,90,0,90,220 --projection=o --trust-python)
add_cmdline_test(openscad-camortho-viewall OPENSCAD FILES ${CAMERA_TEST} SUFFIX png ARGS ${IMGSIZE} --camera=100,-20,-10,90,0,90,3000 --viewall --projection=o --trust-python)
# Perspective vector cam
add_cmdline_test(openscad-cameye            OPENSCAD FILES ${CAMERA_TEST} SUFFIX png ARGS ${IMGSIZE} --camera=120,80,60,0,0,0 --trust-python)
add_cmdline_test(openscad-cameye_front      OPENSCAD FILES ${CAMERA_TEST} SUFFIX png ARGS ${IMGSIZE} --camera=0,-130,0,0,0,0 --trust-python)
add_cmdline_test(openscad-cameye_back       OPENSCAD FILES ${CAMERA_TEST} SUFFIX png ARGS ${IMGSIZE} --camera=0,130,0,0,0,0 --trust-python)
add_cmdline_test(openscad-cameye_left       OPENSCAD FILES ${CAMERA_TEST} SUFFIX png ARGS ${IMGSIZE} --camera=-130,0,0,0,0,0 --trust-python)
add_cmdline_test(openscad-cameye_right      OPENSCAD FILES ${CAMERA_TEST} SUFFIX png ARGS ${IMGSIZE} --camera=130,0,0,0,0,0 --trust-python)
add_cmdline_test(openscad-cameye_top        OPENSCAD FILES ${CAMERA_TEST} SUFFIX png ARGS ${IMGSIZE} --camera=0,0,130,0,0,0 --trust-python)
add_cmdline_test(openscad-cameye_bottom     OPENSCAD FILES ${CAMERA_TEST} SUFFIX png ARGS ${IMGSIZE} --camera=0,0,-130,0,0,0 --trust-python)
add_cmdline_test(openscad-cameye2           OPENSCAD FILES ${CAMERA_TEST} SUFFIX png ARGS ${IMGSIZE} --camera=160,140,130,0,0,0 --trust-python)
add_cmdline_test(openscad-camcenter         OPENSCAD FILES ${CAMERA_TEST} SUFFIX png ARGS ${IMGSIZE} --camera=100,60,30,20,10,30 --trust-python)
add_cmdline_test(openscad-camcenter-viewall OPENSCAD FILES ${CAMERA_TEST} SUFFIX png ARGS ${IMGSIZE} --camera=60,40,30,20,10,30 --viewall --trust-python)
# Orthographic vector cam
add_cmdline_test(openscad-cameyeortho         OPENSCAD FILES ${CAMERA_TEST} SUFFIX png ARGS ${IMGSIZE} --camera=90,80,75,0,0,0 --projection=o --trust-python)
add_cmdline_test(openscad-cameyeortho-viewall OPENSCAD FILES ${CAMERA_TEST} SUFFIX png ARGS ${IMGSIZE} --camera=16,14,13,0,0,0 --viewall --projection=o --trust-python)

add_cmdline_test(openscad-camvp-variables     OPENSCAD FILES ${CAMERA_TEST_VP} SUFFIX png ARGS ${IMGSIZE} --trust-python)
add_cmdline_test(openscad-camvp-override      OPENSCAD FILES ${CAMERA_TEST_VP} SUFFIX png ARGS ${IMGSIZE} --camera=120,80,60,0,0,0 --trust-python)

#
# View Options tests
#

# --camera for the position and angle, --viewall for zoom
set(VIEW_OPTIONS_TEST "${TEST_SCAD_DIR}/3D/misc/view-options-tests.scad")
add_cmdline_test(preview-view-axes              OPENSCAD FILES ${VIEW_OPTIONS_TEST} SUFFIX png ARGS ${IMGSIZE} --camera=80,14,19,0,0,0 --viewall --view axes --trust-python)
add_cmdline_test(preview-view-axes-scales       OPENSCAD FILES ${VIEW_OPTIONS_TEST} SUFFIX png ARGS ${IMGSIZE} --camera=80,14,19,0,0,0 --viewall --view axes,scales --trust-python)
add_cmdline_test(preview-view-axes-scales-edges OPENSCAD FILES ${VIEW_OPTIONS_TEST} SUFFIX png ARGS ${IMGSIZE} --camera=80,14,19,0,0,0 --viewall --view axes,scales,edges --trust-python)
add_cmdline_test(render-view-crosshairs         OPENSCAD FILES ${VIEW_OPTIONS_TEST} SUFFIX png ARGS ${IMGSIZE} --camera=80,14,19,0,0,0 --viewall --render --view crosshairs --trust-python)
set(VIEW_OPTIONS_EDGES_TEST
  ${VIEW_OPTIONS_TEST}
  ${TEST_SCAD_DIR}/misc/cube10.scad
  ${TEST_SCAD_DIR}/3D/features/render-preserve-colors.scad
)
add_cmdline_test(preview-view-edges-cgal           OPENSCAD FILES ${VIEW_OPTIONS_EDGES_TEST} SUFFIX png ARGS ${IMGSIZE} --camera=80,14,19,0,0,0 --viewall --view edges --backend=cgal --trust-python)
add_cmdline_test(preview-view-edges-manifold       OPENSCAD FILES ${VIEW_OPTIONS_EDGES_TEST} SUFFIX png ARGS ${IMGSIZE} --camera=80,14,19,0,0,0 --viewall --view edges --backend=manifold --trust-python)
add_cmdline_test(render-view-edges-manifold OPENSCAD FILES ${VIEW_OPTIONS_EDGES_TEST} SUFFIX png ARGS ${IMGSIZE} --camera=80,14,19,0,0,0 --viewall --view edges --render --backend=manifold --trust-python)

#
# Colorscheme tests
#
if(EXAMPLES_DIR)
  set(LOGO_EXAMPLE ${EXAMPLES_DIR}/Basics/logo.scad)
  set(CSG_EXAMPLE  ${EXAMPLES_DIR}/Basics/CSG.scad)
  add_cmdline_test(openscad-colorscheme-cornfield       OPENSCAD FILES ${LOGO_EXAMPLE} SUFFIX png ARGS --colorscheme=Cornfield --trust-python)
  add_cmdline_test(openscad-colorscheme-metallic        OPENSCAD FILES ${LOGO_EXAMPLE} SUFFIX png ARGS --colorscheme=Metallic --trust-python)
  add_cmdline_test(openscad-colorscheme-sunset          OPENSCAD FILES ${LOGO_EXAMPLE} SUFFIX png ARGS --colorscheme=Sunset --trust-python)
  add_cmdline_test(openscad-colorscheme-starnight       OPENSCAD FILES ${LOGO_EXAMPLE} SUFFIX png ARGS --colorscheme=Starnight --trust-python)
  add_cmdline_test(openscad-colorscheme-monotone        OPENSCAD FILES ${LOGO_EXAMPLE} SUFFIX png ARGS --colorscheme=Monotone --trust-python)
  add_cmdline_test(openscad-colorscheme-clearsky        OPENSCAD FILES ${LOGO_EXAMPLE} SUFFIX png ARGS --colorscheme=ClearSky --trust-python)
  add_cmdline_test(openscad-colorscheme-metallic-render OPENSCAD FILES ${CSG_EXAMPLE}  SUFFIX png ARGS --colorscheme=Metallic --render --trust-python)
endif(EXAMPLES_DIR)

#
# Invisible geometry tests
#

# More about checking otherwise-invisible faces were created than whether the rendering
# engine(s) are working correctly.
# CGAL and Manifold both added just to ensure coverage during the transition.
# Only one needs to exist long-term.

set(WITH_EDGES_TESTS "${TEST_SCAD_DIR}/3D/features/linear_extrude_invisible-tests.scad")
add_cmdline_test(preview-with-edges-cgal    OPENSCAD FILES ${WITH_EDGES_TESTS} SUFFIX png ARGS ${IMGSIZE} --viewall --view edges --backend=cgal)
if (ENABLE_MANIFOLD_TESTS)
  add_cmdline_test(render-with-edges-manifold OPENSCAD FILES ${WITH_EDGES_TESTS} SUFFIX png ARGS ${IMGSIZE} --viewall --view edges --render --backend=manifold)
endif()


############################
# Experimental tests       #
############################

#
# --enable=lazyunion tests
#
add_cmdline_test(lazyunion-export-csg  EXPERIMENTAL OPENSCAD SUFFIX csg FILES ${LAZYUNION_FILES} ARGS --enable=lazy-union --trust-python)
add_cmdline_test(lazyunion-preview     EXPERIMENTAL OPENSCAD SUFFIX png FILES ${LAZYUNION_FILES} ARGS --enable=lazy-union --trust-python)
add_cmdline_test(lazyunion-render      EXPERIMENTAL OPENSCAD SUFFIX png FILES ${LAZYUNION_FILES} ARGS --enable=lazy-union --render --trust-python)
add_cmdline_test(lazyunion-render-stl  EXPERIMENTAL SCRIPT ${EXPORT_IMPORT_PNGTEST_PY} SUFFIX png FILES ${LAZYUNION_3D_FILES} ARGS ${OPENSCAD_EXE_ARG} --format=STL --enable=lazy-union --render=force)
add_cmdline_test(lazyunion-render-dxf  EXPERIMENTAL SCRIPT ${EXPORT_IMPORT_PNGTEST_PY} SUFFIX png FILES ${LAZYUNION_2D_FILES} EXPECTEDDIR lazyunion-render ARGS ${OPENSCAD_EXE_ARG} --format=DXF --enable=lazy-union --render=force --trust-python)
add_cmdline_test(lazyunion-render-svg  EXPERIMENTAL SCRIPT ${EXPORT_IMPORT_PNGTEST_PY} SUFFIX png FILES ${LAZYUNION_2D_FILES} EXPECTEDDIR lazyunion-render ARGS ${OPENSCAD_EXE_ARG} --format=SVG --enable=lazy-union --render=force --trust-python)

#
# --enable=roof tests
#
if(EXAMPLES_DIR)
  list(APPEND EXPERIMENTAL_ROOF_FILES ${EXAMPLES_DIR}/Basics/roof.scad)
  add_cmdline_test(dump-examples    EXPERIMENTAL OPENSCAD SUFFIX csg FILES ${EXPERIMENTAL_ROOF_FILES} ARGS --enable=roof --trust-python)
  add_cmdline_test(render-cgal      EXPERIMENTAL OPENSCAD SUFFIX png FILES ${EXPERIMENTAL_ROOF_FILES} ARGS --render --enable=roof --backend=cgal --trust-python)
  add_cmdline_test(render-manifold  EXPERIMENTAL OPENSCAD SUFFIX png FILES ${EXPERIMENTAL_ROOF_FILES} EXPECTEDDIR render ARGS --render --enable=roof --backend=manifold --trust-python)
  add_cmdline_test(preview-cgal     EXPERIMENTAL OPENSCAD SUFFIX png FILES ${EXPERIMENTAL_ROOF_FILES} EXPECTEDDIR preview ARGS --enable=roof --backend=cgal --trust-python)
  add_cmdline_test(preview-manifold EXPERIMENTAL OPENSCAD SUFFIX png FILES ${EXPERIMENTAL_ROOF_FILES} ARGS --enable=roof --backend=manifold --trust-python)
  add_cmdline_test(throwntogether   EXPERIMENTAL OPENSCAD SUFFIX png FILES ${EXPERIMENTAL_ROOF_FILES} ARGS --preview=throwntogether --enable=roof --trust-python)
  add_cmdline_test(render-csg-cgal        EXPERIMENTAL SCRIPT ${EXPORT_IMPORT_PNGTEST_PY} SUFFIX png FILES ${EXPERIMENTAL_ROOF_FILES} EXPECTEDDIR render ARGS ${OPENSCAD_EXE_ARG} --format=csg --render --enable=roof --trust-python)
endif(EXAMPLES_DIR)

#
# --enable=import-function tests
#
list(APPEND EXPERIMENTAL_IMPORT_FILES
  ${TEST_SCAD_DIR}/json/import-json.scad
  ${TEST_SCAD_DIR}/json/import-json-relative-path.scad
  )

#
# --enable=textmetrics tests
#
list(APPEND EXPERIMENTAL_TEXTMETRICS_ECHO_FILES
  ${TEST_SCAD_DIR}/misc/isobject-test.scad
  ${TEST_SCAD_DIR}/misc/text-metrics-test.scad
)
list(APPEND EXPERIMENTAL_TEXTMETRICS_FILES
  ${TEST_SCAD_DIR}/2D/features/text-metrics.scad
)
add_cmdline_test(echo           EXPERIMENTAL OPENSCAD SUFFIX echo FILES ${EXPERIMENTAL_TEXTMETRICS_ECHO_FILES} ARGS --enable=textmetrics --trust-python)
add_cmdline_test(dump           EXPERIMENTAL OPENSCAD SUFFIX csg  FILES ${EXPERIMENTAL_TEXTMETRICS_FILES} ARGS --enable=textmetrics --trust-python)
add_cmdline_test(preview-cgal   EXPERIMENTAL OPENSCAD SUFFIX png  FILES ${EXPERIMENTAL_TEXTMETRICS_FILES} EXPECTEDDIR preview ARGS --enable=textmetrics --backend=cgal --trust-python)
add_cmdline_test(throwntogether EXPERIMENTAL OPENSCAD SUFFIX png  FILES ${EXPERIMENTAL_TEXTMETRICS_FILES} ARGS --preview=throwntogether --enable=textmetrics --trust-python)
add_cmdline_test(render-csg-cgal      EXPERIMENTAL SCRIPT ${EXPORT_IMPORT_PNGTEST_PY} SUFFIX png FILES ${EXPERIMENTAL_TEXTMETRICS_FILES} EXPECTEDDIR render ARGS ${OPENSCAD_EXE_ARG} --format=csg --render --enable=textmetrics --trust-python )
add_cmdline_test(render-cgal    EXPERIMENTAL OPENSCAD SUFFIX png FILES ${EXPERIMENTAL_TEXTMETRICS_FILES} EXPECTEDDIR render ARGS --render --enable=textmetrics --backend=cgal --trust-python)
add_cmdline_test(render-dxf      EXPERIMENTAL SCRIPT ${EXPORT_IMPORT_PNGTEST_PY} SUFFIX png ARGS ${OPENSCAD_EXE_ARG} --format=DXF --render=force --enable=textmetrics EXPECTEDDIR render --trust-python FILES ${EXPERIMENTAL_TEXTMETRICS_FILES})
add_cmdline_test(render-svg      EXPERIMENTAL SCRIPT ${EXPORT_IMPORT_PNGTEST_PY} SUFFIX png ARGS ${OPENSCAD_EXE_ARG} --format=SVG --render=force --enable=textmetrics --trust-python EXPECTEDDIR render_manifold FILES ${EXPERIMENTAL_TEXTMETRICS_FILES} )

#
# --enable=skin tests
#
list(APPEND EXPERIMENTAL_SKIN_FILES
${TEST_SCAD_DIR}/3D/features/skin_core-tests.scad
${TEST_SCAD_DIR}/3D/features/skin_edge_case-tests.scad
${TEST_SCAD_DIR}/3D/features/skin_linear_extrude-tests.scad
${TEST_SCAD_DIR}/3D/features/skin_rotate_extrude-tests.scad
${TEST_SCAD_DIR}/3D/features/skin_segments-tests.scad
${TEST_SCAD_DIR}/3D/features/skin_offset-tests.scad
)
add_cmdline_test(dumptest            EXPERIMENTAL OPENSCAD SUFFIX csg FILES ${EXPERIMENTAL_SKIN_FILES} ARGS --enable=skin --trust-python)
add_cmdline_test(rendertest          EXPERIMENTAL OPENSCAD SUFFIX png FILES ${EXPERIMENTAL_SKIN_FILES} ARGS --render --enable=skin --trust-python)
add_cmdline_test(csgrendertest       EXPERIMENTAL SCRIPT ${EXPORT_IMPORT_PNGTEST_PY} SUFFIX png FILES ${EXPERIMENTAL_SKIN_FILES} EXPECTEDDIR rendertest ARGS ${OPENSCAD_EXE_ARG} --format=csg --render --enable=skin --trust-python)
add_cmdline_test(rendermanifoldtest  EXPERIMENTAL OPENSCAD SUFFIX png FILES ${EXPERIMENTAL_SKIN_FILES} EXPECTEDDIR rendertest ARGS --render --enable=skin --backend=manifold --trust-python)
add_cmdline_test(previewtest         EXPERIMENTAL OPENSCAD SUFFIX png FILES ${EXPERIMENTAL_SKIN_FILES} ARGS --enable=skin --trust-python)
add_cmdline_test(previewmanifoldtest EXPERIMENTAL OPENSCAD SUFFIX png FILES ${EXPERIMENTAL_SKIN_FILES} ARGS --enable=skin --backend=manifold --trust-python)
add_cmdline_test(throwntogethertest  EXPERIMENTAL OPENSCAD SUFFIX png FILES ${EXPERIMENTAL_SKIN_FILES} ARGS --preview=throwntogether --enable=skin --trust-python)
add_cmdline_test(pythonscad          EXPERIMENTAL OPENSCAD SUFFIX png FILES ${PYTHONSCAD_FILES} ARGS --render --trust-python)
# union(..., r=) fillets require full geometry evaluation; F5 preview must
# still show them (issue #993). Share the --render expected image.
add_cmdline_test(pythonscadpreview   EXPERIMENTAL OPENSCAD SUFFIX png FILES ${TEST_PYTHONSCAD_DIR}/issue-993-union-fillet.py EXPECTEDDIR pythonscad ARGS --trust-python)
# 2D boolean seam fillets (issue #1004): validate via SVG (headless-safe).
add_cmdline_test(pythonscad2d        EXPERIMENTAL OPENSCAD SUFFIX svg FILES ${PYTHONSCAD_2D_SVG_FILES} ARGS --render --trust-python)
add_cmdline_test(pythonscadecho      EXPERIMENTAL OPENSCAD SUFFIX echo FILES ${PYTHONSCAD_ECHO_FILES} ARGS --trust-python)
# The convexity regression needs CGAL explicitly: Manifold can accept a valid
# mesh without consulting its convexity flag. Reuse the default echo golden.
if(ENABLE_CGAL)
  add_cmdline_test(pythonscadecho-cgal EXPERIMENTAL OPENSCAD SUFFIX echo
    FILES ${TEST_PYTHONSCAD_ECHO_DIR}/pull-render-cavities.py
    EXPECTEDDIR pythonscadecho ARGS --trust-python --backend=cgal)
endif()
# nimport download logs include machine-local library paths; keep the portable
# DEPRECATED line + script prints in the golden file.
if(NOT HEADLESS)
  add_line_exclusion_for_test(pythonscadecho nimport-deprecation
    [[^WARNING: Downloading to ]])
  add_line_exclusion_for_test(pythonscadecho nimport-deprecation
    [[^ERROR: ]])
endif()
# Same group name so goldens stay under tests/regression/pythonscadecho/.
add_cmdline_test(pythonscadecho      EXPERIMENTAL OPENSCAD SUFFIX echo FILES ${PYTHONSCAD_ECHO_EXPORT_FILES} ARGS --trust-python --render)
add_cmdline_test(pythonscadlaser     EXPERIMENTAL OPENSCAD SUFFIX svg FILES ${PYTHONSCAD_LASER_FILES}            ARGS --trust-python)
add_cmdline_test(pythonscadoverlay      EXPERIMENTAL OPENSCAD SUFFIX png FILES ${PYTHONSCAD_OVERLAY_FILES} ARGS --render --trust-python)
add_cmdline_test(pythonscadoverlayecho  EXPERIMENTAL OPENSCAD SUFFIX echo FILES ${PYTHONSCAD_OVERLAY_ECHO_FILES} ARGS --trust-python)
add_cmdline_test(pythonscadecho_pure EXPERIMENTAL OPENSCAD SUFFIX echo FILES ${TEST_PYTHONSCAD_ECHO_DIR}/add_parameter_pure.py ARGS --enable=add-parameter-pure-function --trust-python)
# Seed customizer_parameters_finished via -D so int defaults are reapplied as doubles (GUI re-preview path).
add_cmdline_test(pythonscadecho_types EXPERIMENTAL OPENSCAD SUFFIX echo FILES ${TEST_PYTHONSCAD_ECHO_DIR}/add_parameter_types.py ARGS --trust-python "-Dfrom openscad import add_parameter as _ap$<SEMICOLON> _ap(\"int_param\", 256)$<SEMICOLON> _ap(\"float_param\", 256.0)$<SEMICOLON> _ap(\"str_param\", \"256\")")
add_cmdline_test(echo EXPERIMENTAL OPENSCAD SUFFIX echo FILES ${TEST_SCAD_DIR}/misc/vector-swizzling.scad ARGS --enable=vector-swizzle --trust-python)

if(EXPERIMENTAL AND ENABLE_PYTHON)
# osuse() must search OpenSCAD's library paths after its existing script/CWD lookup.
# Override only OPENSCADPATH for this fixture; retain the common CTest environment.
  set(OSUSE_LIBRARY_TEST_NAME "pythonscadecho_osuse-library-path")
  get_property(OSUSE_LIBRARY_TEST_ENV TEST ${OSUSE_LIBRARY_TEST_NAME} PROPERTY ENVIRONMENT)
  set(OSUSE_LIBRARY_TEST_ENV_WITHOUT_PATH)
  foreach(ENV_ENTRY IN LISTS OSUSE_LIBRARY_TEST_ENV)
    if(NOT ENV_ENTRY MATCHES "^OPENSCADPATH=")
      list(APPEND OSUSE_LIBRARY_TEST_ENV_WITHOUT_PATH "${ENV_ENTRY}")
    endif()
  endforeach()
  list(APPEND OSUSE_LIBRARY_TEST_ENV_WITHOUT_PATH
       "OPENSCADPATH=${TEST_DATA_DIR}/osuse-library-path")
  set_property(TEST ${OSUSE_LIBRARY_TEST_NAME} PROPERTY
               ENVIRONMENT "${OSUSE_LIBRARY_TEST_ENV_WITHOUT_PATH}")
endif()

#
# 3D export tests (compare exported 3MF files)
#
# OpenSCAD DSL → 3MF export
if (ENABLE_LIB3MF_TESTS)
  add_cmdline_test(export-3d-scad OPENSCAD SUFFIX 3mf FILES ${SCAD_3D_EXPORT_FILES} ARGS  --render --trust-python)
endif()
# PythonSCAD → 3MF export
if (ENABLE_LIB3MF_TESTS)
  add_cmdline_test(export-3d-pythonscad EXPERIMENTAL OPENSCAD SUFFIX 3mf FILES ${PYTHONSCAD_3D_EXPORT_FILES} ARGS --render --trust-python)
endif()

#
# In-script export() tests for PythonSCAD
#
# Each fixture runs with a per-test scratch CWD and writes one or more
# files via in-script export() (or helpers like MultiToolExporter). The
# scratch directory tree is then auto-discovered recursively (every
# file, every extension, every subdirectory) and tree-diffed against
# tests/regression/<testname>/<basename>/<rel-path>, which mirrors the
# actual layout one-for-one, after format-aware post-processing keyed
# by each file's own extension. A single fixture can legitimately
# mix formats. Use TEST_GENERATE=1 to create or refresh goldens.
#
add_export_files_test(multitool-export
    EXPERIMENTAL
    FILES ${PYTHONSCAD_MULTITOOL_EXPORT_FILES}
)

#
# Per-format ctests for the in-script export() function (issue #586).
#
# Each fixture is a single Python script that calls
# ``export(geom, "<file>.<ext>")`` exactly once (or once-per-part, in
# the dict / multi-color 3MF case) so the produced bytes can be
# byte-compared against a checked-in golden after format-aware
# normalization. STL ASCII goes through the registered ".stl"
# identifier; STL binary uses the ".stlbin" fallthrough trick to keep
# python_export_core()'s BINARY_STL default since export() has no
# format kwarg today. 3MF is split into single-color (single-object
# branch) and multi-color (PyDict_Check branch); 3MF tests are gated
# on ENABLE_LIB3MF_TESTS like the upstream export-3mf coverage.
#
# Test group names use the ``pythonscad-export-<fmt>`` prefix to keep
# the in-script export() goldens in their own ``tests/regression/``
# subtree, separate from the existing OpenSCAD-DSL ``export-<fmt>``
# ctests (which use a different file-naming convention).
#
add_export_files_test(pythonscad-export-stl
    EXPERIMENTAL
    FILES ${PYTHONSCAD_EXPORT_STL_FILES}
)
add_export_files_test(pythonscad-export-stl-bin
    EXPERIMENTAL
    FILES ${PYTHONSCAD_EXPORT_STL_BIN_FILES}
)
if (ENABLE_LIB3MF_TESTS)
    add_export_files_test(pythonscad-export-3mf
        EXPERIMENTAL
        FILES ${PYTHONSCAD_EXPORT_3MF_FILES}
    )
    # Not globbed with the group above: lib3mf 2 only welds coincident
    # vertices when predictible-output is on, and lib3mf 1 always does.
    # The flag keeps the golden the same on both backends.
    add_export_files_test(pythonscad-export-3mf-degenerate
        EXPERIMENTAL
        FILES "${CCSD}/data/pythonscad-3mf-degenerate/degenerate-triangle.py"
    )
endif()
add_export_files_test(pythonscad-export-obj
    EXPERIMENTAL
    FILES ${PYTHONSCAD_EXPORT_OBJ_FILES}
)
add_export_files_test(pythonscad-export-svg
    EXPERIMENTAL
    FILES ${PYTHONSCAD_EXPORT_SVG_FILES}
)
add_export_files_test(pythonscad-export-pov
    EXPERIMENTAL
    FILES ${PYTHONSCAD_EXPORT_POV_FILES}
)

#
# --enable=discretization-by-error tests
#
# Piggy-back on existing tests which have $fe in them. We don't care about preview vs cgal etc for just this feature.

list(APPEND EXPERIMENTAL_DISCRETIZATION_FILES
  ${TEST_SCAD_DIR}/2D/features/circle-tests.scad
  ${TEST_SCAD_DIR}/3D/features/sphere-tests.scad
)

if (ENABLE_MANIFOLD_TESTS)
  add_cmdline_test(render-manifold-discretization-by-error EXPERIMENTAL OPENSCAD FILES ${EXPERIMENTAL_DISCRETIZATION_FILES} EXPECTEDDIR render-discretization-by-error SUFFIX png ARGS --render --backend=manifold --enable=discretization-by-error)
endif()
add_cmdline_test(dump-discretization-by-error EXPERIMENTAL OPENSCAD FILES ${EXPERIMENTAL_DISCRETIZATION_FILES} EXPECTEDDIR dump-discretization-by-error SUFFIX csg ARGS --enable=discretization-by-error)


# --render and --preview have an optional value; they must not take the input file as it.
add_test(NAME render-option-before-input-file CONFIGURATIONS Default COMMAND ${OPENSCAD_BINPATH} -o render-option-before-input-file.stl --render ${TEST_SCAD_DIR}/3D/features/cube-tests.scad)

##################################
# Multiple output files per call #
##################################
# The echo export installs an output handler which must not outlive the export,
# otherwise the exports that follow it crash (issue #5614).

add_test(NAME multiple-outputs_echo-stl_run CONFIGURATIONS Default COMMAND ${OPENSCAD_BINPATH} ${TEST_SCAD_DIR}/3D/features/cube-tests.scad -o multiple-outputs.echo -o multiple-outputs.stl)
add_test(NAME multiple-outputs_echo-stl_check CONFIGURATIONS Default COMMAND ${CMAKE_COMMAND} -E cat multiple-outputs.stl)
set_tests_properties(multiple-outputs_echo-stl_check PROPERTIES DEPENDS multiple-outputs_echo-stl_run)
# stdin can only be read once, but each output file needs the input.
add_test(NAME multiple-outputs_stdin_run CONFIGURATIONS Default COMMAND ${CMAKE_COMMAND} -DOPENSCAD=${OPENSCAD_BINPATH} -DINPUT=${TEST_SCAD_DIR}/3D/features/cube-tests.scad "-DARGS=-o multiple-outputs-stdin.stl -o multiple-outputs-stdin.off" -P ${CMAKE_CURRENT_SOURCE_DIR}/stdin_multiple_outputs.cmake)
add_test(NAME multiple-outputs_stdin_check CONFIGURATIONS Default COMMAND ${CMAKE_COMMAND} -E cat multiple-outputs-stdin.off)
set_tests_properties(multiple-outputs_stdin_check PROPERTIES DEPENDS multiple-outputs_stdin_run)

############################
# Relative filenames tests #
############################
# These tests writing outputs to a relative filename, and verifies that the
# resulting file is written to the correct location.

function(add_output_file_test TESTCMD_BASENAME)
  cmake_parse_arguments(TESTCMD "" "FILE;FORMAT" "" ${ARGN})

  add_test(NAME "${TESTCMD_BASENAME}_${TESTCMD_FORMAT}_run" CONFIGURATIONS Default COMMAND ${OPENSCAD_BINPATH} ${TESTCMD_FILE} -o ${TESTCMD_BASENAME}.${TESTCMD_FORMAT})
  add_test(NAME "${TESTCMD_BASENAME}_${TESTCMD_FORMAT}_check" CONFIGURATIONS Default COMMAND ${CMAKE_COMMAND} -E cat ${TESTCMD_BASENAME}.${TESTCMD_FORMAT})
  set_tests_properties("${TESTCMD_BASENAME}_${TESTCMD_FORMAT}_check" PROPERTIES DEPENDS "${TESTCMD_BASENAME}_${TESTCMD_FORMAT}_run")
endfunction()

add_output_file_test(relative-output FILE ${TEST_SCAD_DIR}/3D/features/cube-tests.scad FORMAT stl)
add_output_file_test(relative-output FILE ${TEST_SCAD_DIR}/3D/features/cube-tests.scad FORMAT off)
add_output_file_test(relative-output FILE ${TEST_SCAD_DIR}/3D/features/cube-tests.scad FORMAT wrl)
if (ENABLE_LIB3MF_TESTS)
  add_output_file_test(relative-output FILE ${TEST_SCAD_DIR}/3D/features/cube-tests.scad FORMAT 3mf)
endif()
add_output_file_test(relative-output FILE ${TEST_SCAD_DIR}/3D/features/cube-tests.scad FORMAT csg)
add_output_file_test(relative-output FILE ${TEST_SCAD_DIR}/2D/features/square-tests.scad FORMAT dxf)
add_output_file_test(relative-output FILE ${TEST_SCAD_DIR}/2D/features/square-tests.scad FORMAT svg)
add_output_file_test(relative-output FILE ${TEST_SCAD_DIR}/2D/features/square-tests.scad FORMAT pdf)
add_output_file_test(relative-output FILE ${TEST_SCAD_DIR}/3D/features/cube-tests.scad FORMAT png)
add_output_file_test(relative-output FILE ${TEST_SCAD_DIR}/3D/features/cube-tests.scad FORMAT echo)
add_output_file_test(relative-output FILE ${TEST_SCAD_DIR}/3D/features/cube-tests.scad FORMAT ast)
add_output_file_test(relative-output FILE ${TEST_SCAD_DIR}/3D/features/cube-tests.scad FORMAT term)
add_output_file_test(relative-output FILE ${TEST_SCAD_DIR}/3D/features/cube-tests.scad FORMAT nef3)
add_output_file_test(relative-output FILE ${TEST_SCAD_DIR}/3D/features/cube-tests.scad FORMAT nefdbg)

###################################################
# Raw EXPORT_CREATOR branding (POV / PDF / 3MF)
#
# Golden compares normalize PythonSCAD -> OpenSCAD, so a dedicated
# unnormalized check is required to protect the branding change.
# PDF creator metadata only exists when Cairo >= 1.16 (see
# export_pdf.cc); older supported Cairo builds intentionally omit it.
# PDF Creator is read via pdfinfo or Ghostscript pdf_info.ps when
# present so Cairo 1.16 Info encodings are covered.
###################################################
set(_EXPORT_CREATOR_BRANDING_ARGS
  ${CMAKE_CURRENT_SOURCE_DIR}/test_export_creator_branding.py
  ${OPENSCAD_BINPATH}
  --pov-script ${TEST_SCAD_DIR}/pov/pov-export.scad
)
if (CAIRO_VERSION VERSION_GREATER_EQUAL "1.16.0")
  list(APPEND _EXPORT_CREATOR_BRANDING_ARGS
    --pdf-script ${TEST_SCAD_DIR}/export-creator/pdf.scad)
endif()
if (ENABLE_LIB3MF_TESTS)
  list(APPEND _EXPORT_CREATOR_BRANDING_ARGS
    --threemf-script ${TEST_SCAD_DIR}/3mf/3mf-export.scad)
endif()
add_test(NAME export-creator-branding CONFIGURATIONS Default
  COMMAND ${Python3_EXECUTABLE} -Xutf8=1 ${_EXPORT_CREATOR_BRANDING_ARGS}
)
set_property(TEST export-creator-branding PROPERTY ENVIRONMENT ${CTEST_ENVIRONMENT})

###################################################
# Python REPL / IPython smoke tests (issue ipython)
#
# These exercise the `--ipython` and `--repl` CLI flags by piping a
# tiny script into the binary on stdin. They are intentionally *not*
# golden-file regression tests: an interactive REPL has no
# deterministic output to diff. Instead the harness scripts assert on
# exit code, presence of an `OK` sentinel marker, and a few
# fingerprint checks (e.g. IPython `In [` prompt vs. fallback
# diagnostic).
#
# Skipped when ENABLE_PYTHON is OFF.
###################################################
if(ENABLE_PYTHON)
  add_test(NAME ipython-smoke CONFIGURATIONS Default
    COMMAND ${Python3_EXECUTABLE} -Xutf8=1
      ${CMAKE_CURRENT_SOURCE_DIR}/test_ipython_cli.py
      ${OPENSCAD_BINPATH}
  )
  set_property(TEST ipython-smoke PROPERTY ENVIRONMENT ${CTEST_ENVIRONMENT})

  # `ipython-fallback` self-skips by printing a single "SKIP" line
  # when it cannot force the missing-IPython scenario (e.g. when
  # IPython was installed straight into the system stdlib path,
  # which is unusual but does happen on some CI workers). Wire up
  # SKIP_REGULAR_EXPRESSION (matching `^SKIP`) so ctest reports
  # the inconclusive outcome explicitly rather than masquerading
  # as a green PASS.
  add_test(NAME ipython-fallback CONFIGURATIONS Default
    COMMAND ${Python3_EXECUTABLE} -Xutf8=1
      ${CMAKE_CURRENT_SOURCE_DIR}/test_ipython_fallback.py
      ${OPENSCAD_BINPATH}
  )
  set_property(TEST ipython-fallback PROPERTY ENVIRONMENT ${CTEST_ENVIRONMENT})
  set_property(TEST ipython-fallback PROPERTY SKIP_REGULAR_EXPRESSION "^SKIP")

  add_test(NAME repl-smoke CONFIGURATIONS Default
    COMMAND ${Python3_EXECUTABLE} -Xutf8=1
      ${CMAKE_CURRENT_SOURCE_DIR}/test_repl_cli.py
      ${OPENSCAD_BINPATH}
  )
  set_property(TEST repl-smoke PROPERTY ENVIRONMENT ${CTEST_ENVIRONMENT})

  # Serialize interactive CLI smokes: concurrent --repl/--ipython
  # pythonscad processes have been associated with flaky SIGBUS/SIGSEGV
  # under Homebrew Python 3.15 on macos-26 (#1138 / #1149).
  set_tests_properties(ipython-smoke ipython-fallback repl-smoke
    PROPERTIES RUN_SERIAL TRUE
    RESOURCE_LOCK "pythonscad_interactive_cli"
  )

  add_test(NAME version-helpers CONFIGURATIONS Default
    COMMAND ${Python3_EXECUTABLE} -Xutf8=1
      ${CMAKE_CURRENT_SOURCE_DIR}/test_version_helpers.py
      ${OPENSCAD_BINPATH}
  )
  set_property(TEST version-helpers PROPERTY ENVIRONMENT ${CTEST_ENVIRONMENT})

  # Number format of the faceted STEP writer (StepKernel); used with and without OpenCASCADE.
  add_test(NAME step-faceted-format CONFIGURATIONS Default
    COMMAND ${Python3_EXECUTABLE} -Xutf8=1
      ${CMAKE_CURRENT_SOURCE_DIR}/test_step_faceted.py
      ${OPENSCAD_BINPATH}
  )
  set_property(TEST step-faceted-format PROPERTY ENVIRONMENT ${CTEST_ENVIRONMENT})

  # Exact B-Rep STEP export (BRepGeometry, OpenCASCADE). Only meaningful when
  # the exact geometry kernel is compiled in.
  if (ENABLE_OCCT AND EXPERIMENTAL)
    add_test(NAME step-exact-export CONFIGURATIONS Default
      COMMAND ${Python3_EXECUTABLE} -Xutf8=1
        ${CMAKE_CURRENT_SOURCE_DIR}/test_step_exact.py
        ${OPENSCAD_BINPATH}
    )
    set_property(TEST step-exact-export PROPERTY ENVIRONMENT ${CTEST_ENVIRONMENT})
  endif()

  # Coverage for the C++ Python-object type-conversion helpers in
  # src/python/pyconversion.cc, driven through their Python API entry points
  # with list/tuple/numpy/scalar/error variants. Self-skips without numpy.
  add_test(NAME python-conversions CONFIGURATIONS Default
    COMMAND ${Python3_EXECUTABLE} -Xutf8=1
      ${CMAKE_CURRENT_SOURCE_DIR}/test_python_conversions.py
      ${OPENSCAD_BINPATH}
  )
  set_property(TEST python-conversions PROPERTY ENVIRONMENT ${CTEST_ENVIRONMENT})
  set_property(TEST python-conversions PROPERTY SKIP_REGULAR_EXPRESSION "^SKIP")

  # Unit tests for the pure-Python Vector/Matrix helper classes
  # (libraries/python/pythonscad/_vectors.py). This remains a host-Python test
  # so it can force and exercise the list-backed fallback with NumPy blocked.
  add_test(NAME python-vectors CONFIGURATIONS Default
    COMMAND ${Python3_EXECUTABLE} -Xutf8=1
      ${CMAKE_CURRENT_SOURCE_DIR}/test_python_vectors.py
  )
  set_property(TEST python-vectors PROPERTY ENVIRONMENT ${CTEST_ENVIRONMENT})

  add_test(NAME python-sibling-import-cli CONFIGURATIONS Default
    COMMAND ${Python3_EXECUTABLE} -Xutf8=1
      ${CMAKE_CURRENT_SOURCE_DIR}/test_python_sibling_import_cli.py
      ${OPENSCAD_BINPATH}
  )
  set_property(TEST python-sibling-import-cli PROPERTY ENVIRONMENT ${CTEST_ENVIRONMENT})

  # Re-using the interpreter (--animate calls initPython() per frame) must not
  # drop stdlib/extension modules from sys.modules piecemeal: that broke
  # `import pkgutil` (importlib.machinery) on Windows/macOS layouts.
  add_test(NAME python-reinit-module-cleanup CONFIGURATIONS Default
    COMMAND ${Python3_EXECUTABLE} -Xutf8=1
      ${CMAKE_CURRENT_SOURCE_DIR}/test_python_reinit_module_cleanup.py
      ${OPENSCAD_BINPATH}
  )
  set_property(TEST python-reinit-module-cleanup PROPERTY ENVIRONMENT ${CTEST_ENVIRONMENT})

  # Layer-2: drive `pythonscad --ipython` through a real PTY (pexpect)
  # so we exercise the actual interactive prompt, not just the
  # non-interactive piped-stdin path covered by `ipython-smoke`. This
  # catches regressions in IPython's `In [N]:` prompt rendering and
  # in our IPython-bootstrap code that would silently degrade to the
  # fallback REPL on a real terminal.
  #
  # The harness internally prints "SKIP" when pexpect is unavailable
  # or when running on Windows (PTY semantics differ); the
  # SKIP_REGULAR_EXPRESSION property turns those prints into an
  # explicit ctest "Skipped" outcome instead of a false PASS.
  add_test(NAME ipython-pty CONFIGURATIONS Default
    COMMAND ${Python3_EXECUTABLE} -Xutf8=1
      ${CMAKE_CURRENT_SOURCE_DIR}/test_ipython_pty.py
      ${OPENSCAD_BINPATH}
  )
  set_property(TEST ipython-pty PROPERTY ENVIRONMENT ${CTEST_ENVIRONMENT})
  set_property(TEST ipython-pty PROPERTY SKIP_REGULAR_EXPRESSION "^SKIP")

  # Layer-4: assert the bundled-fallback precedence contract. The
  # bundled `pythonscad-bundled-py` directory must always come AFTER
  # any user-installed IPython on sys.path, otherwise the bundle
  # would shadow the user's chosen IPython instead of falling back
  # to it. This invariant is the entire reason the bundling pipeline
  # uses `PyList_Append` (not `insert(0, ...)`) in initPython.
  #
  # Builds without a bundled directory print "SKIP-NORMAL" because
  # the invariant is vacuously satisfied; the bundle-shipping
  # AppImage / macOS / Windows artifacts exercise the test for real.
  add_test(NAME ipython-precedence CONFIGURATIONS Default
    COMMAND ${Python3_EXECUTABLE} -Xutf8=1
      ${CMAKE_CURRENT_SOURCE_DIR}/test_ipython_precedence.py
      ${OPENSCAD_BINPATH}
  )
  set_property(TEST ipython-precedence PROPERTY ENVIRONMENT ${CTEST_ENVIRONMENT})
  set_property(TEST ipython-precedence PROPERTY SKIP_REGULAR_EXPRESSION "^SKIP-")
endif()

# Host-side check that desktop/MIME/appdata/plist/MSIX association metadata
# keeps .scad as default-eligible and .py as Open With only (no custom *.py MIME).
if(Python3_EXECUTABLE)
  add_test(NAME file-associations CONFIGURATIONS Default
    COMMAND ${Python3_EXECUTABLE} -Xutf8=1
      ${CMAKE_CURRENT_SOURCE_DIR}/test_file_associations.py
  )
  set_property(TEST file-associations PROPERTY ENVIRONMENT ${CTEST_ENVIRONMENT})
endif()

# Host-side check for the delayed-release SHA compare used by
# .github/workflows/update-submodule-manifold.yml. Independent of
# ENABLE_PYTHON: it only needs bash, git, and the helper script.
if(Python3_EXECUTABLE)
  add_test(NAME compare-git-release CONFIGURATIONS Default
    COMMAND ${Python3_EXECUTABLE} -Xutf8=1
      ${CMAKE_CURRENT_SOURCE_DIR}/test_compare_git_release.py
      ${CMAKE_SOURCE_DIR}/scripts/ci/compare-git-release.sh
  )
  set_property(TEST compare-git-release PROPERTY ENVIRONMENT ${CTEST_ENVIRONMENT})
  set_property(TEST compare-git-release PROPERTY SKIP_REGULAR_EXPRESSION "^SKIP")
endif()

# Exercise Windows packaging script contracts using host-side tool fixtures.
find_program(RELEASE_SMOKE_POWERSHELL NAMES pwsh powershell)
if(RELEASE_SMOKE_POWERSHELL)
  add_test(NAME windows-smoke-run-lookup CONFIGURATIONS Default
    COMMAND ${RELEASE_SMOKE_POWERSHELL} -NoProfile -ExecutionPolicy Bypass -File
      ${CMAKE_CURRENT_SOURCE_DIR}/test_windows_smoke_lookup.ps1
  )
  if(Python3_EXECUTABLE)
    add_test(NAME windows-smoke-input CONFIGURATIONS Default
      COMMAND ${RELEASE_SMOKE_POWERSHELL} -NoProfile -ExecutionPolicy Bypass -File
        ${CMAKE_CURRENT_SOURCE_DIR}/test_windows_smoke_input.ps1 ${Python3_EXECUTABLE}
    )
    if(WIN32)
      find_program(RELEASE_SMOKE_LEGACY_POWERSHELL NAMES powershell)
      if(RELEASE_SMOKE_LEGACY_POWERSHELL)
        add_test(NAME windows-smoke-input-legacy CONFIGURATIONS Default
          COMMAND ${RELEASE_SMOKE_LEGACY_POWERSHELL} -NoProfile -ExecutionPolicy Bypass -File
            ${CMAKE_CURRENT_SOURCE_DIR}/test_windows_smoke_input.ps1 ${Python3_EXECUTABLE}
        )
      endif()
    endif()
  endif()
endif()

if(Python3_EXECUTABLE AND UNIX)
  add_test(NAME linux-smoke-ownership CONFIGURATIONS Default
    COMMAND ${Python3_EXECUTABLE} -Xutf8=1
      ${CMAKE_CURRENT_SOURCE_DIR}/test_linux_smoke_ownership.py
  )
  set_property(TEST linux-smoke-ownership PROPERTY ENVIRONMENT ${CTEST_ENVIRONMENT})
  add_test(NAME release-smoke-dispatch CONFIGURATIONS Default
    COMMAND ${Python3_EXECUTABLE} -Xutf8=1
      ${CMAKE_CURRENT_SOURCE_DIR}/test_release_smoke_dispatch.py
  )
  set_property(TEST release-smoke-dispatch PROPERTY ENVIRONMENT ${CTEST_ENVIRONMENT})
  add_test(NAME release-smoke-run-lookup CONFIGURATIONS Default
    COMMAND ${Python3_EXECUTABLE} -Xutf8=1
      ${CMAKE_CURRENT_SOURCE_DIR}/test_release_smoke_lookup.py
  )
  set_property(TEST release-smoke-run-lookup PROPERTY ENVIRONMENT ${CTEST_ENVIRONMENT})
  add_test(NAME windows-python-packaging CONFIGURATIONS Default
    COMMAND ${Python3_EXECUTABLE} -Xutf8=1
      ${CMAKE_CURRENT_SOURCE_DIR}/test_windows_python_packaging.py
  )
  set_property(TEST windows-python-packaging PROPERTY ENVIRONMENT ${CTEST_ENVIRONMENT})
endif()

# Host-side checks for the macOS Homebrew dependency and release policies.
if(Python3_EXECUTABLE)
  add_test(NAME macosx-build-policy CONFIGURATIONS Default
    COMMAND ${Python3_EXECUTABLE} -Xutf8=1
      ${CMAKE_CURRENT_SOURCE_DIR}/test_macosx_build_homebrew.py
  )
  set_property(TEST macosx-build-policy PROPERTY ENVIRONMENT ${CTEST_ENVIRONMENT})
endif()

# Host-side check that scripts/get-dependencies.py never drops a profile's
# pre_commands/post_commands (e.g. the macOS Qt tap/pin sequence) when
# combining profiles, regardless of combination order (#1134).
if(Python3_EXECUTABLE)
  add_test(NAME get-dependencies-profile-merge CONFIGURATIONS Default
    COMMAND ${Python3_EXECUTABLE} -Xutf8=1
      ${CMAKE_CURRENT_SOURCE_DIR}/test_get_dependencies_profile_merge.py
  )
  set_property(TEST get-dependencies-profile-merge PROPERTY ENVIRONMENT ${CTEST_ENVIRONMENT})
endif()

# Host-side check that new releases are created as drafts and published as
# prereleases, and that the release workflows trigger on `published` (#1281).
if(Python3_EXECUTABLE)
  add_test(NAME release-flow-config CONFIGURATIONS Default
    COMMAND ${Python3_EXECUTABLE} -Xutf8=1
      ${CMAKE_CURRENT_SOURCE_DIR}/test_release_flow_config.py
  )
  set_property(TEST release-flow-config PROPERTY ENVIRONMENT ${CTEST_ENVIRONMENT})
endif()

# Host-side check that the Windows PyQt6 build has mingw32-make available (the
# v1.2.1 Windows release build failed with "mingw32-make: command not found").
if(Python3_EXECUTABLE)
  add_test(NAME windows-pyqt6-build-tools CONFIGURATIONS Default
    COMMAND ${Python3_EXECUTABLE} -Xutf8=1
      ${CMAKE_CURRENT_SOURCE_DIR}/test_windows_pyqt6_build_tools.py
  )
  set_property(TEST windows-pyqt6-build-tools PROPERTY ENVIRONMENT ${CTEST_ENVIRONMENT})
endif()

# Host-side check for the platform-specific PythonSCAD startup-file location.
if(Python3_EXECUTABLE)
  add_test(NAME pythonscadrc-config-path CONFIGURATIONS Default
    COMMAND ${Python3_EXECUTABLE} -Xutf8=1
      ${CMAKE_CURRENT_SOURCE_DIR}/test_pythonscadrc_config_path.py
  )
  set_property(TEST pythonscadrc-config-path PROPERTY ENVIRONMENT ${CTEST_ENVIRONMENT})
endif()

if(NOT ENABLE_LIBFIVE)
  message(STATUS "LIBFIVE is not enabled. Skipping related tests.")
  disable_tests_safe(
    pythonscad_sdf
  )
endif()

###################################
# Disable Tests with Known Issues #
###################################

disable_tests_safe(
  # Disable tests failing due to https://github.com/openscad/openscad/issues/4632
  relative-output_csg_run
  relative-output_csg_check
  relative-output_ast_run
  relative-output_ast_check

###################################
# Disable Tests with Known Issues #
###################################

  # These don't output anything
  render-dxf_text-empty-tests
  render-dxf_nothing-decimal-comma-separated
  render-dxf_nullspace-2d
  render-svg_text-empty-tests
  render-svg_nullspace-2d

  # z-fighting different on different machines
  preview-cgal_issue1165
  preview-cgal_issue1215
  throwntogether-cgal_issue1089
  throwntogether-manifold_issue1089
  throwntogether-cgal_issue1215
  throwntogether-manifold_issue1215
  throwntogether-cgal_render-tests
  throwntogether-manifold_render-tests

  # The inf/nan tests fail when exporting CSG and rendering that output again
  # as currently inf/nan is written directly to the CSG file (e.g. r = inf)
  # which is not valid or even misleading in case a variable inf exists.
  # FIXME: define export behavior for inf/nan when exporting CSG files
  # These tests return error code 1.
  # FIXME: We should have a way of running these and verify the return code
  render-csg-cgal_primitive-inf-tests
  render-csg-cgal_transform-nan-inf-tests

  # Triggers a floating point accuracy issue causing loaded .csg to
  # render slightly differently
  render-cgal_nothing-decimal-comma-separated
  render-cgal_import-empty-tests
  render-cgal_empty-shape-tests
  render-csg-cgal_issue1258

  # The Apple SW renderer has a bug in the GLSL dFdy() function, used
  # by GLSL fwidth(), which causes horizonal line artifacts when using
  # wireframe rendering in preview model.
  preview-view-edges-cgal_view-options-tests
  preview-view-edges-manifold_view-options-tests
  render-view-edges-manifold_view-options-tests
  preview-view-axes-scales-edges_view-options-tests

  # CGAL sometimes fail to union minkowski convex decompositions, causing visual differences
  # in rendering.
  render-cgal_minkowski3-difference-test
  render-csg-cgal_minkowski3-difference-test
  preview-cgal_minkowski3-difference-test

  # When exported from CGAL, the file cannot be re-imported
  render-stl_bad-stl-wing
  render-off-cgal_bad-stl-tardis
  render-off-cgal_bad-stl-wing
  render-obj_bad-stl-wing
  render-3mf-cgal_bad-stl-tardis
  render-3mf-cgal_bad-stl-wing

  # https://github.com/openscad/openscad/issues/2301
  render-cgal_issue2301
  preview-cgal_issue2301
  render-csg-cgal_issue2301
  throwntogether-cgal_issue2301

  # https://github.com/openscad/openscad/issues/2090
  render-cgal_issue2090
  preview-cgal_issue2090
  render-csg-cgal_issue2090

  # https://github.com/openscad/openscad/issues/2841
  render-cgal_issue2841
  preview-cgal_issue2841
  render-csg-cgal_issue2841
  render-cgal_issue2841b
  preview-cgal_issue2841b
  render-csg-cgal_issue2841b

  # OpenCSG z fighting
  preview-cgal_surface_image
  throwntogether-cgal_surface_image

  # https://github.com/openscad/openscad/issues/4398
  render-csg-cgal_logo_and_text

  # z-fighting different on different machines
  preview-manifold_issue1165
  preview-manifold_issue1215

  # https://github.com/openscad/openscad/issues/2841
  render-manifold_issue2841b
  preview-manifold_issue2841b

  # https://github.com/openscad/openscad/issues/5135
  render-force-manifold_issue5135-bad

  # https://github.com/openscad/openscad/issues/5218
  throwntogether-manifold_issue5218
  throwntogether-manifold_issue913
  throwntogether-cgal_issue913

  # z-fighting different on different machines
  preview-cgal_example017
  preview-manifold_example017

  # OpenCSG z fighting
  preview-manifold_surface_image
  throwntogether-manifold_surface_image

  # https://github.com/openscad/openscad/issues/5218
  throwntogether-manifold_example016
  throwntogether-cgal_example016

  # https://github.com/openscad/openscad/issues/5220
  render-cgal_roof
  render-csg-cgal_roof

  render-off-manifold_issue5216

  # For some reason, only failing on Linux
  render-manifold_import_3mf-tests
  preview-cgal_3mf-import-centered
  preview-manifold_3mf-import-centered
  preview-manifold_import_3mf-tests
  render-off-manifold_issue5216
  render-3mf-manifold_issue5216

  preview-cgal_import_3mf-tests
  render-cgal_import_3mf-tests
  render-csg-cgal_import_3mf-tests
  throwntogether-cgal_import_3mf-tests
  throwntogether-manifold_import_3mf-tests

  # Requires MCAD which is no longer bundled (#6982)
  dump-examples_example023
  render-cgal_example023
  render-manifold_example023
  preview-cgal_example023
  preview-manifold_example023
  throwntogether-cgal_example023
  throwntogether-manifold_example023
  render-csg-cgal_example023
)

list(APPEND NEF3_BROKEN_TESTS
  render-cgal_nef3_broken
  preview-cgal_nef3_broken
  throwntogether-cgal_nef3_broken
  render-csg-cgal_nef3_broken
)

# Platform specific test disable
if(APPLE)
  # The --view edges image tests render darker faces on a self-hosted
  # Apple Silicon runner (macOS 27, OSMesa/llvmpipe identical to the hosted
  # macos-26 image): faces lack exactly the 0.2 ambient term seen in the
  # expected images. Edges and background match. Disabled on macOS until
  # the edge shader path is understood; see the tracking issue.
  disable_tests_safe(
    preview-view-edges-cgal_cube10
    preview-view-edges-cgal_render-preserve-colors
    preview-view-edges-manifold_cube10
    preview-view-edges-manifold_render-preserve-colors
    render-view-edges-manifold_cube10
    render-view-edges-manifold_render-preserve-colors
    preview-with-edges-cgal_linear_extrude_invisible-tests
    render-with-edges-manifold_linear_extrude_invisible-tests
  )
  # GitHub-hosted macOS ARM VMs use Apple's software OpenGL renderer, which
  # garbles some PNG image tests (dFdy/fwidth and related artifacts).
  # This is not an Apple Silicon GPU bug. See:
  #   https://github.com/openscad/openscad/issues/5201
  #   https://github.com/actions/runner-images/issues/9712
  # SVG path tessellation also differs on ARM vs the Intel golden files:
  #   https://github.com/openscad/openscad/issues/6161
  # OpenSCAD still skips ARM CI for the same renderer reason; there is no
  # Mesa/OSMesa workaround in tree. Only disable under CI so real M-series
  # GPUs keep coverage.
  if((CMAKE_SYSTEM_PROCESSOR MATCHES "^(arm64|aarch64)$") AND DEFINED ENV{CI})
    disable_tests_safe(
      lazyunion-preview_lazyunion-intersection-for

      export-svg_spec-paths-arcs01
      export-svg-fill-stroke_spec-paths-arcs01
      export-svg-fill-only_spec-paths-arcs01

      # ARM vs Intel floating-point noise in printed rotation matrices
      pythonscadecho_solid-attributes
      # pexpect/IPython ANSI handshake EOF on GitHub-hosted ARM VMs
      ipython-pty
    )
    # svgviewbox-* are PNG comparisons of SVG viewBox rendering; the
    # software renderer flakes across the whole family, not just one file.
    foreach(TEST ${SVG_VIEWBOX_TESTS})
      disable_tests_safe(svgviewbox-${TEST}_viewbox-test)
    endforeach()
    # Camera/imgsize/imgstretch/preview PNG tests flake under Apple's
    # software renderer, same as svgimport. Skip those prefixes wholesale.
    # (openscad-img covers imgsize, imgstretch, and imgstretch2.)
    get_property(_apple_arm_ci_tests DIRECTORY PROPERTY TESTS)
    foreach(_t ${_apple_arm_ci_tests})
      if(_t MATCHES "^(svgimport_|openscad-cam|openscad-img|preview-cgal_|preview-manifold_)")
        disable_tests_safe(${_t})
      endif()
    endforeach()
  endif()
elseif(UNIX)
elseif(WIN32 OR MXECROSS)
  set_tests_properties(
    # Known UTF-8 issue on Windows
    export-csg-nonascii_sfære
    # requires `gs` tool
    export-pdf_centered
    export-pdf_simple-pdf
    # os.chmod(0o000) does not deny reads to the owner on Windows
    pythonscadecho_import-error-handling-permission
    PROPERTIES DISABLED TRUE
  )
endif()

if(NOT ENABLE_MANIFOLD)
  disable_tests_safe(
    throwntogether-manifold_issue2301
    export-pov-as-is_pov-export
    export-pov-translate-1_pov-export
    export-pov-translate-2_pov-export
    export-pov-translate-3_pov-export
    export-pov-translate-4_pov-export
    export-pov-rotate-1_pov-export
    export-pov-rotate-2_pov-export
    export-pov-rotate-3_pov-export
    export-pov-distance-1_pov-export
    export-pov-all_pov-export
    export-pov-invalid-color_pov-export-invalid-color
    render-3mf-manifold_bad-stl-tardis
    render-3mf-manifold_bad-stl-wing
    render-3mf-manifold_issue904
    render-3mf-manifold_issue1105
    render-3mf-manifold_issue1105b
    render-3mf-manifold_issue1105d
    render-3mf-manifold_issue1215c
    render-3mf-manifold_internal-cavity
    render-3mf-manifold_internal-cavity-polyhedron
    render-3mf-manifold_rotate_extrude-hole
    render-3mf-manifold_polyhedron-tests
    offcolorpngtest_color-cubes
    offcolorpngtest_color-tests3
    offcolorpngtest_linear_extrude-parameter-tests
    offcolorpngtest_resize-tests
    3mfcolorpngtest_color-cubes
    3mfcolorpngtest_color-tests3
    3mfcolorpngtest_linear_extrude-parameter-tests
    3mfcolorpngtest_resize-tests
    render-view-crosshairs_view-options-tests
    preview-view-edges-manifold_render-preserve-colors
    render-view-edges-manifold_render-preserve-colors
    openscad-colorscheme-metallic-render_CSG
    lazyunion-render_lazyunion-difference-for
    render-manifold_roof
  )
endif()
disable_tests_safe(
	# becasuse cgal cannot do colored 2d polygon tesselation
	render-cgal_resize-2d-tests
	render-csg-cgal_resize-2d-tests
	render-dxf_resize-2d-tests
	render-cgal_issue835
	render-csg-cgal_issue835
	throwntogether-cgal_linear_extrude-parameter-tests
	# csg tesselator aborts on self-interssection
        preview-cgal_text-font-tests
	throwntogether-cgal_text-font-tests
	# Thrown together uses color_indices instead of default color because  it exsists now
	throwntogether-manifold_linear_extrude-parameter-tests
        # This Test is not available locally(???)
        render-svg_text-metrics
	#2d color tests not working due to various reasons
	render-stdio-cgal_2dcolor_union
	render-manifold_2dcolor_union
	render-cgal_2dcolor_union
	render-csg-cgal_2dcolor_union
	render-dxf_2dcolor_union
)

###############################
# Test harness's own behaviour #
###############################

# Needs no OpenSCAD binary: it exercises test_pretty_print.py's log-file selection directly.
add_test(NAME pretty_print_logfile
  CONFIGURATIONS Default
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test_pretty_print_logfile.py
)

####################
# Extra Debug Info #
####################

# Use cmake option "--log-level DEBUG" during top level config to see this
message(DEBUG "Available test configurations: ${TEST_CONFIGS}")
foreach(CONF ${TEST_CONFIGS})
  list(SORT ${CONF}_TEST_CONFIG)
  message(DEBUG "${CONF}: ${${CONF}_TEST_CONFIG}")
endforeach()
