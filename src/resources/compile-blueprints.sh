#!/bin/sh
# Compile all Blueprint files and write a stamp file.
# Usage: compile-blueprints.sh <blueprint-compiler> <outdir> <srcdir> <stamp> <file.blp>...
# Meson cannot list the generated ui/*.ui files as outputs (subdirectory), and an
# output of '.' made ninja compare the .blp files against the build directory's
# mtime, which other generated files keep bumping, so edited .blp files were
# silently not recompiled. The stamp is written only after a successful compile.
set -e
bp="$1"; outdir="$2"; srcdir="$3"; stamp="$4"
shift 4
"$bp" batch-compile --minify "$outdir" "$srcdir" "$@"
touch "$stamp"
