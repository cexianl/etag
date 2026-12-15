#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
swiftc -module-cache-path "$dir/module-cache" ios/BadgeApp/BadgePayload.swift ios/Tests/BadgeFixture.swift -o "$dir/make_fixture"
"$dir/make_fixture" "$dir"
cc -std=c99 -Wall -Wextra -Werror -pedantic -Iapp app/badge_image.c tests/badge_codec_test.c -o "$dir/check_fixture"
"$dir/check_fixture" "$dir/sparse.tlv" "$dir/sparse.pixels"
"$dir/check_fixture" "$dir/dense.tlv" "$dir/dense.pixels"
"$dir/check_fixture" "$dir/portrait.tlv" "$dir/portrait.pixels"
