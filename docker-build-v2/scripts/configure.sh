#!/bin/bash

set -e

# A fresh configure costs 12-15 s and some 14 probe compiles, a quarter of a small build. It is skipped when
# nothing it depends on changed: this script, its arguments, the tools and image, the list of files (some CMake
# globs do not notice a new file), which sources name a build variant (rts/builds/CMakeLists.txt,
# recoil_set_variant_definitions) and the text of every CMake file (Ninja runs CMake again by itself then, but not
# fresh: a changed default would lose to the value in the old cache). FRESH_CONFIGURE=1 forces it.
stamp=/build/out/configure.stamp
want=$({
    cat "$0"
    printf '%s\n' "$@"
    env | grep -E '^(CC|CXX|CFLAGS|CXXFLAGS|LDFLAGS|MINGWLIBS|PREFER_STATIC_LIBS|ENGINE_|PKG_|CMAKE_)' | grep -v '^CMAKE_BUILD_PARALLEL_LEVEL=' | sort
    cmake --version
    ls -l --time-style=full-iso /usr/bin/*-g++* /usr/bin/*-ld* 2>/dev/null || true
    cd /build/src
    cat docker-build-v2/images_versions.sh
    find rts AI cont test tools doc -type f -not -path '*/.git/*' -not -name '*.pyc' | sort
    cat CMakeLists.txt "${CMAKE_TOOLCHAIN_FILE:-/dev/null}"
    find rts AI cont test tools doc \( -name CMakeLists.txt -o -name '*.cmake' \) -not -path '*/.git/*' -print0 |
        sort -z | xargs -0 cat
    grep -rlE 'HEADLESS|NO_SOUND|AVI_CAPTURING|USE_FONTCONFIG|IS_GL_FUNCTION_AVAILABLE' \
        --include='*.cpp' --include='*.c' --exclude-dir=lib rts | sort
} | sha256sum)
if [[ -z "${FRESH_CONFIGURE:-}" && -f /build/out/build.ninja && "$(cat "$stamp" 2>/dev/null)" == "$want" ]]; then
    echo "Configure skipped: nothing it depends on changed (FRESH_CONFIGURE=1 forces it)"
    exit 0
fi
rm -f "$stamp"

# -g1 keeps function names and line numbers, which is all a crash trace uses. -g took 2-6 times the object size,
# 2 GB for each program before strip, and a fifth more compile time and memory.
cmake --fresh -S /build/src -B /build/out \
    -DCMAKE_INSTALL_PREFIX:PATH=/build/out/install \
    -DAI_EXCLUDE_REGEX="^(CppTestAI|BARb|CircuitAI|CampaignAI|Cpp|LegacyCpp)$" \
    -DUSERDOCS_PLAIN=ON \
    -DCMAKE_BUILD_TYPE=RELWITHDEBINFO \
    -DCMAKE_CXX_FLAGS_RELWITHDEBINFO="-O3 -g1 -DNDEBUG" \
    -DCMAKE_C_FLAGS_RELWITHDEBINFO="-O3 -g1 -DNDEBUG" \
    -G Ninja \
    "$@"

echo "$want" > "$stamp"
