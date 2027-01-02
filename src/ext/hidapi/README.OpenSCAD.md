This is from https://github.com/libusb/hidapi/releases/tag/hidapi-0.11.2

In OpenSCAD it is only used for the SpaceMouse.

The upstream `VERSION` file is kept as `VERSION.txt`: this directory is on the include path, and on case-insensitive file systems (Windows, macOS) a file named `VERSION` is picked up by `#include <version>`, breaking the build.
