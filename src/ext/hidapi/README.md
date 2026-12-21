This is from https://github.com/libusb/hidapi/releases/tag/hidapi-0.11.2

In OpenSCAD it seems to only be used for the SpaceMouse, while some Qt gamepad library is used for all other non-mouse/keyboard inputs.

The upstream `VERSION` file is kept as `VERSION.txt`: this directory is on the include path, and on case-insensitive file systems (Windows, macOS) a file named `VERSION` is picked up by `#include <version>`, breaking the build.
