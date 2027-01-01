FROM mcr.microsoft.com/devcontainers/base:trixie

# Essential dependencies.
COPY ./scripts/uni-get-dependencies.sh /tmp/
RUN /tmp/uni-get-dependencies.sh qt6

# Debuggers.
RUN apt-get update && apt-get -y install gdb lldb

# Dependencies for tests (as documented in `doc/testing.md`).
RUN apt-get update && apt-get -y install cmake python3 python3-venv python3-pip

# Convenience Tools.
RUN apt-get update && apt-get -y install \
    tig \
    mesa-utils
