#include "LibraryInfo.h"

#include <clipper2/clipper.version.h>
#include <glib.h>

#include <Eigen/Core>
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

#include "io/lib3mf_utils.h"

#ifndef OPENSCAD_NOGUI
#include <Qsci/qsciglobal.h>

#include <QtGlobal>

#include "gui/input/InputDriverManager.h"
#ifdef ENABLE_HIDAPI
#include <hidapi.h>
#endif
#endif

#ifdef ENABLE_CGAL
#include <CGAL/version.h>

#include <boost/algorithm/string.hpp>

#include "geometry/cgal/cgal.h"
#if defined(__GNUG__)
#define GCC_INT_VERSION (__GNUC__ * 10000 + __GNUC_MINOR__ * 100)
#if GCC_INT_VERSION > 40600 || defined(__clang__)
#include <cxxabi.h>
#define openscad_info_demangle_ 1
#endif  // GCC_INT_VERSION
#endif  // GNUG
#endif  // ENABLE_CGAL
#ifdef ENABLE_PYTHON
#include "python/python_public.h"
#endif

#ifdef ENABLE_LIBZIP
#include <zip.h>
#else
#define LIBZIP_VERSION "<not enabled>"
#endif

#ifdef ENABLE_OPENCSG
#include <opencsg.h>
#ifndef OPENCSG_VERSION_STRING
#define OPENCSG_VERSION_STRING "unknown, < 1.3.2"
#endif
#else
#define OPENCSG_VERSION_STRING "<not enabled>"
#endif

#define STRINGIFY(x) #x
#define TOSTRING(x) STRINGIFY(x)

#ifdef ENABLE_MANIFOLD
#include <manifold/version.h>  // if it is new enough for us, it has version.h
#define MANIFOLD_VERSION_STRING    \
  TOSTRING(MANIFOLD_VERSION_MAJOR) \
  "." TOSTRING(MANIFOLD_VERSION_MINOR) "." TOSTRING(MANIFOLD_VERSION_PATCH)
#else
#define MANIFOLD_VERSION_STRING "<not enabled>"
#endif

#ifdef USE_MIMALLOC
#include <mimalloc.h>
// ¯\_(ツ)_/¯
// https://github.com/openscad/openscad/pull/6861#issuecomment-4652995452
const int mimv = MI_MALLOC_VERSION;
const int mimalloc_major = mimv < 1000 ? mimv / 100 : mimv < 10000 ? mimv / 1000 : mimv / 10000;
const int mimalloc_minor = mimv < 1000    ? (mimv / 10) % 10
                           : mimv < 10000 ? (mimv % 1000) / 100
                                          : (mimv % 10000) / 100;
const int mimalloc_patch = mimv < 1000 ? mimv % 10 : mimv % 100;
const std::string mimalloc_version = std::to_string(mimalloc_major) + "." +
                                     std::to_string(mimalloc_minor) + "." +
                                     std::to_string(mimalloc_patch);
#else
const std::string mimalloc_version = "<not enabled>";
#endif

#include "Feature.h"
#include "FontCache.h"
#include "platform/PlatformUtils.h"
#include "version.h"

extern std::vector<std::string> librarypath;
extern std::vector<std::string> fontpath;
extern std::string get_cairo_version();
extern const char *LODEPNG_VERSION_STRING;

std::string LibraryInfo::info()
{
  std::ostringstream s;

#if defined(__x86_64__) || defined(_M_X64)
  const std::string bits(" 64bit");
#elif defined(__i386) || defined(_M_IX86)
  const std::string bits(" 32bit");
#else
  const std::string bits("");
#endif

#if defined(__GNUG__) && !defined(__clang__)
  const std::string compiler_info("GCC " + std::string(TOSTRING(__VERSION__)) + bits);
#elif defined(_MSC_VER)
  const std::string compiler_info("MSVC " + std::string(TOSTRING(_MSC_FULL_VER)) + bits);
#elif defined(__clang__)
  const std::string compiler_info("Clang " + std::string(TOSTRING(__clang_version__)) + bits);
#else
  const std::string compiler_info("unknown compiler");
#endif

#if defined(__MINGW64__)
  const std::string mingwstatus("MingW64");
#elif defined(__MINGW32__)
  const std::string mingwstatus("MingW32");
#else
  const std::string mingwstatus("No");
#endif

#ifdef DEBUG
  const std::string debugstatus("Yes");
#else
  const std::string debugstatus("No");
#endif

#ifdef QT_VERSION
  const std::string qtVersion = qVersion();
#else
  const std::string qtVersion = "Qt disabled - Commandline Test Version";
#endif

#ifdef ENABLE_CGAL
  std::string cgal_3d_kernel = typeid(CGAL_Kernel3).name();
  std::string cgal_2d_kernel = typeid(CGAL_Kernel2).name();
#if defined(openscad_info_demangle_)
  int status;
  cgal_3d_kernel = std::string(abi::__cxa_demangle(cgal_3d_kernel.c_str(), nullptr, nullptr, &status));
  cgal_2d_kernel = std::string(abi::__cxa_demangle(cgal_2d_kernel.c_str(), nullptr, nullptr, &status));
#endif  // demangle
  boost::replace_all(cgal_3d_kernel, "CGAL::", "");
  boost::replace_all(cgal_2d_kernel, "CGAL::", "");
#else   // ENABLE_CGAL
  std::string cgal_3d_kernel = "";
  std::string cgal_2d_kernel = "";
#endif  // ENABLE_CGAL

  const char *env_path = getenv("OPENSCADPATH");
  const char *env_font_path = getenv("OPENSCAD_FONT_PATH");

  s << "PythonSCAD Version: " << openscad_detailedversionnumber
    << "\nSystem information: " << PlatformUtils::sysinfo()
    << "\nUser Agent: " << PlatformUtils::user_agent() << "\nCompiler: " << compiler_info
    << "\nMinGW build: " << mingwstatus << "\nDebug build: " << debugstatus
    << "\nBoost version: " << BOOST_LIB_VERSION << "\nEigen version: " << EIGEN_WORLD_VERSION << "."
    << EIGEN_MAJOR_VERSION << "." << EIGEN_MINOR_VERSION
#ifdef ENABLE_CGAL
    << "\nCGAL version, kernels: " << TOSTRING(CGAL_VERSION) << ", " << cgal_3d_kernel << ", "
    << cgal_2d_kernel
#endif
#ifdef ENABLE_PYTHON
    << "\nPython Version: " << python_version()
#endif
    << "\nOpenCSG version: " << OPENCSG_VERSION_STRING << "\nClipper2 version: " << CLIPPER2_VERSION
    << "\nManifold version: " << MANIFOLD_VERSION_STRING << "\nQt version: " << qtVersion
#ifndef OPENSCAD_NOGUI
    << "\nQScintilla version: " << QSCINTILLA_VERSION_STR
    << "\nInputDrivers: " << InputDriverManager::instance()->listDrivers()
#ifdef ENABLE_HIDAPI
    << "\nHIDAPI version: " << hid_version_str()
#else
    << "\nHIDAPI version: <not enabled>"
#endif
#endif
    << "\nGLib version: " << GLIB_MAJOR_VERSION << "." << GLIB_MINOR_VERSION << "." << GLIB_MICRO_VERSION
    << "\nlodepng version: " << LODEPNG_VERSION_STRING << "\nlibzip version: " << LIBZIP_VERSION
    << "\nfontconfig version: " << get_fontconfig_version()
    << "\nfreetype version: " << get_freetype_version()
    << "\nharfbuzz version: " << get_harfbuzz_version() << "\ncairo version: " << get_cairo_version()
    << "\nlib3mf version: " << get_lib3mf_version() << "\nmi-malloc version: " << mimalloc_version
#ifdef ENABLE_EXPERIMENTAL
    << "\nFeatures: " << Feature::features()
#endif
    << "\nApplication Path: " << PlatformUtils::applicationPath()
    << "\nDocuments Path: " << PlatformUtils::documentsPath()
    << "\nUser Documents Path: " << PlatformUtils::userDocumentsPath()
    << "\nResource Path: " << PlatformUtils::resourceBasePath()
    << "\nUser Library Path: " << PlatformUtils::userLibraryPath()
    << "\nUser Examples Path: " << PlatformUtils::userExamplesPath()
    << "\nUser Config Path: " << PlatformUtils::userConfigPath()
    << "\nBackup Path: " << PlatformUtils::backupPath()
    << "\nOPENSCADPATH: " << (env_path == nullptr ? "<not set>" : env_path)
    << "\nPythonSCAD library path:\n";

  for (const auto& path : librarypath) {
    s << "  " << path << "\n";
  }

  s << "\nOPENSCAD_FONT_PATH: " << (env_font_path == nullptr ? "<not set>" : env_font_path)
    << "\nOpenSCAD font path:\n";

  for (const auto& path : fontpath) {
    s << "  " << path << "\n";
  }

  return s.str();
}
