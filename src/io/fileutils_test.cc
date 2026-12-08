#include "io/fileutils.h"

#include <catch2/catch_all.hpp>
#include <climits>
#include <filesystem>
#include <string>

TEST_CASE("fs_uncomplete makes a path relative to the base", "[io][fileutils]")
{
  const fs::path base = fs::temp_directory_path();
  CHECK(fs_uncomplete(base / "dir" / "file.scad", base) == fs::path("dir") / "file.scad");
}

#ifndef _WIN32
TEST_CASE("fs_uncomplete returns the path unchanged when fs::relative() fails", "[io][fileutils]")
{
  // A path longer than PATH_MAX makes fs::relative() fail (ENAMETOOLONG). The kernel
  // checks this before any lookup; NAME_MAX depends on the file system (512 on bcachefs).
  const fs::path p = fs::temp_directory_path() / std::string(PATH_MAX, 'a') / "file.scad";
  CHECK(fs_uncomplete(p, fs::temp_directory_path()) == p);
}
#endif
