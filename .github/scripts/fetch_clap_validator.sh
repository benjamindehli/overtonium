#!/usr/bin/env bash
# Fetches the pinned clap-validator for the runner's platform into the current
# directory and checks it against the SHA-256 taken from its release, as
# fetch_pluginval.sh does for pluginval.
set -euo pipefail

CLAP_VALIDATOR_VERSION=0.4.1

base="https://github.com/free-audio/clap-validator/releases/download"
build="clap-validator-0.4.1-127-g152b982"

# Each archive's SHA-256, taken from the 0.4.1 release. Moving to another
# version means taking all three again.
case "$RUNNER_OS" in
  macOS)
    asset=$build-macos-universal.zip
    expected=bbec8cd7d18274e549d5d8c12ece3cec54be966129388dd2e742b9957f2ba9f1 ;;
  Windows)
    asset=$build-windows.zip
    expected=d935c3af0a45c3911ea2e900f4aa5d6709dac82bb485f0c4ce28648ab2cd0c10 ;;
  Linux)
    asset=$build-ubuntu-22.04.zip
    expected=49edadcfb407ea0dd946ce418300e853fbd2660fa4b0d00e4f19ff8eef24ad90 ;;
esac

curl -sSL --fail --retry 3 -o clap-validator.zip \
  "$base/$CLAP_VALIDATOR_VERSION/$asset"

if [ "$RUNNER_OS" = "macOS" ]; then
  actual=$(shasum -a 256 clap-validator.zip | cut -d ' ' -f 1)
else
  actual=$(sha256sum clap-validator.zip | cut -d ' ' -f 1)
fi

if [ "$actual" != "$expected" ]; then
  echo "::error::$asset has SHA-256 $actual, expected $expected"
  exit 1
fi

# The Windows archive holds the program. The other two hold a tarball that
# holds it, under binaries/ on macOS and at the top on Linux.
if [ "$RUNNER_OS" = "Windows" ]; then
  powershell -Command "Expand-Archive -Force clap-validator.zip ."
else
  unzip -q -o clap-validator.zip
  tar -xzf clap-validator-*.tar.gz
  found=$(find . -maxdepth 2 -type f -name clap-validator | head -1)
  if [ -z "$found" ]; then
    echo "::error::no clap-validator in $asset"
    exit 1
  fi
  [ "$found" = "./clap-validator" ] || mv "$found" ./clap-validator
  chmod +x clap-validator
fi

ls -l
