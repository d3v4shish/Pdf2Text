#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SRC="$ROOT/poppler-26.06.0"
PROFILE_DIR="$ROOT/pgo-data"
TRAIN_PDFS=(
  "$ROOT/profile-corpus/simple_text_120p.pdf"
  "$ROOT/profile-corpus/columns_80p.pdf"
)
COMMON_CMAKE_ARGS=(
  -DENABLE_UTILS=ON
  -DENABLE_CPP=OFF
  -DENABLE_GLIB=OFF
  -DENABLE_QT5=OFF
  -DENABLE_QT6=OFF
  -DENABLE_BOOST=OFF
  -DENABLE_LCMS=OFF
  -DENABLE_LIBCURL=OFF
  -DENABLE_LIBTIFF=OFF
  -DENABLE_NSS3=OFF
  -DENABLE_GPGME=OFF
  -DENABLE_LIBOPENJPEG=none
  -DENABLE_DCTDECODER=none
  -DENABLE_UNSTABLE_API_ABI_HEADERS=OFF
  -DENABLE_GTK_DOC=OFF
  -DBUILD_GTK_TESTS=OFF
  -DBUILD_CPP_TESTS=OFF
  -DBUILD_QT5_TESTS=OFF
  -DBUILD_QT6_TESTS=OFF
  -DBUILD_MANUAL_TESTS=OFF
  -DBUILD_SHARED_LIBS=OFF
)

configure_build() {
  local build_dir="$1"
  shift
  cmake -S "$SRC" -B "$ROOT/$build_dir" \
    -DCMAKE_BUILD_TYPE=Release \
    "${COMMON_CMAKE_ARGS[@]}" \
    "$@"
}

build_pdftotext() {
  local build_dir="$1"
  cmake --build "$ROOT/$build_dir" --target pdftotext --parallel
}

train_pgo_binary() {
  local binary="$1"
  local pdf
  for pdf in "${TRAIN_PDFS[@]}"; do
    "$binary" -q -threads 1 "$pdf" /dev/null
    "$binary" -q -threads 4 "$pdf" /dev/null
    "$binary" -q -threads 0 "$pdf" /dev/null
    "$binary" -q -unordered -threads 1 "$pdf" /dev/null
    "$binary" -q -unordered -threads 2 "$pdf" /dev/null
    "$binary" -q -unordered -threads 4 "$pdf" /dev/null
    "$binary" -q -unordered -threads 0 "$pdf" /dev/null
  done
}

python3 "$ROOT/tools/make_profile_pdfs.py"
rm -rf "$PROFILE_DIR"
mkdir -p "$PROFILE_DIR"

configure_build build-optimized
build_pdftotext build-optimized

configure_build build-gprof \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCMAKE_C_FLAGS_RELWITHDEBINFO="-O2 -g -DNDEBUG -pg" \
  -DCMAKE_CXX_FLAGS_RELWITHDEBINFO="-O2 -g -DNDEBUG -pg" \
  -DCMAKE_EXE_LINKER_FLAGS_RELWITHDEBINFO="-pg"
build_pdftotext build-gprof

configure_build build-lto \
  -DCMAKE_C_FLAGS_RELEASE="-O3 -DNDEBUG -flto" \
  -DCMAKE_CXX_FLAGS_RELEASE="-O3 -DNDEBUG -flto" \
  -DCMAKE_EXE_LINKER_FLAGS_RELEASE="-flto"
build_pdftotext build-lto

configure_build build-pgo-gen \
  -DCMAKE_C_FLAGS_RELEASE="-O3 -DNDEBUG -flto -fprofile-generate=$PROFILE_DIR" \
  -DCMAKE_CXX_FLAGS_RELEASE="-O3 -DNDEBUG -flto -fprofile-generate=$PROFILE_DIR" \
  -DCMAKE_EXE_LINKER_FLAGS_RELEASE="-flto -fprofile-generate=$PROFILE_DIR"
build_pdftotext build-pgo-gen
train_pgo_binary "$ROOT/build-pgo-gen/utils/pdftotext"

configure_build build-pgo-use \
  -DCMAKE_C_FLAGS_RELEASE="-O3 -DNDEBUG -flto -fprofile-use=$PROFILE_DIR -fprofile-correction -Wno-missing-profile -Wno-error=coverage-mismatch" \
  -DCMAKE_CXX_FLAGS_RELEASE="-O3 -DNDEBUG -flto -fprofile-use=$PROFILE_DIR -fprofile-correction -Wno-missing-profile -Wno-error=coverage-mismatch" \
  -DCMAKE_EXE_LINKER_FLAGS_RELEASE="-flto -fprofile-use=$PROFILE_DIR -fprofile-correction -Wno-missing-profile -Wno-error=coverage-mismatch"
build_pdftotext build-pgo-use

printf 'Built variants:\n'
printf '  %s\n' \
  "$ROOT/build-optimized/utils/pdftotext" \
  "$ROOT/build-gprof/utils/pdftotext" \
  "$ROOT/build-lto/utils/pdftotext" \
  "$ROOT/build-pgo-gen/utils/pdftotext" \
  "$ROOT/build-pgo-use/utils/pdftotext"
