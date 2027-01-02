#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
mkdir -p build
clang -std=c11 -Wall -Wextra -Werror \
    native/manual_delivery_consent_test.c \
    -o build/manual_delivery_consent_test
./build/manual_delivery_consent_test
