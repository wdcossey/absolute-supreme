#!/bin/sh
# Prints the CHANGELOG.md section for a version (v0.1.0 or 0.1.0), for the GitHub release.
# A pre-release tag such as v0.1.0-rc1 takes the section of 0.1.0, or "Unreleased" if there is none yet;
# a real version without a section is an error.
set -eu
changelog="$(dirname "$0")/../CHANGELOG.md"
version="${1#v}"
section() {
  awk -v want="$1" '/^## /{ on = ($2 == want); next } on' "$changelog"
}
notes="$(section "${version%%-*}")"
if [ -z "$notes" ]; then
  case "$version" in
    *-*) notes="$(section Unreleased)" ;;
  esac
fi
if [ -z "$notes" ]; then
  echo "CHANGELOG.md has no section '## $version'" >&2
  exit 1
fi
printf '%s\n' "$notes"
