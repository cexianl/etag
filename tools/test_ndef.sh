#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
mkdir -p build/host
cc -std=c99 -Wall -Wextra -Werror -pedantic -Iapp \
  app/ndef.c tests/ndef_test.c -o build/host/ndef_test
build/host/ndef_test
cc -std=c99 -Wall -Wextra -Werror -pedantic -Iapp \
  app/ndef_text.c tests/ndef_text_test.c -o build/host/ndef_text_test
build/host/ndef_text_test
