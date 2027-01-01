#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
mkdir -p build
clang -std=c11 -Wall -Wextra -Werror \
    native/macos_presence.c native/macos_presence_test.c \
    -framework CoreGraphics -framework SystemConfiguration -framework CoreFoundation \
    -o build/macos_presence_test
./build/macos_presence_test
clang -U__APPLE__ -std=c11 -Wall -Wextra -Werror \
    native/macos_presence.c native/macos_presence_test.c \
    -o build/nonmac_presence_test
./build/nonmac_presence_test
