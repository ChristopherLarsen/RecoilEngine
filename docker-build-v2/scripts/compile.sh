#!/bin/bash

set -e

cmake --build /build/out "$@"

if [ $# -eq 0 ]; then
    # Start from an empty folder: an install only adds files, so in a reused build folder it would keep what the
    # build no longer makes (a Skirmish AI that is left out now, an older version of one).
    rm -rf /build/out/install
    cmake --install /build/out

    # Manually remove the lib, include and share directories coming
    # from the GNUInstallDirs. Unfortunately it's not possible to
    # easily disable in CMake all installation targets exported when
    # using add_subdirectory so we drop them from installation manually.
    # This is done to heavily reduce the resulting install size.
    cd /build/out/install
    rm -rf lib include share
else
    echo "Skipping install step because custom build arguments were provided"
fi
