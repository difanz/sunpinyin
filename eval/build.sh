#!/bin/sh
# Build the evaluation harness against a patched copy of ../src.
# Run scons in the repository root first: it generates config.h and the
# pinyin tables the library sources include.
set -e
cd "$(dirname "$0")"
[ -f ../config.h ] && [ -f ../src/pinyin/quanpin_trie.h ] || {
    echo "run scons in the repository root first" >&2; exit 1; }
rm -rf build && mkdir build
cp -r ../src build/src
cp ../config.h build/
(cd build && patch -s -p1 < ../hooks.patch)
LIB="portability slm/slm lexicon/pytrie pinyin/pinyin_data pinyin/pinyin_seg
     pinyin/shuangpin_data pinyin/shuangpin_seg pinyin/hunpin_seg
     ime-core/imi_context ime-core/imi_data ime-core/lattice_states
     ime-core/ic_history ime-core/imi_funcobjs ime-core/userdict"
SRCS=$(for f in $LIB; do echo build/src/$f.cpp; done)
${CXX:-g++} -O2 -std=c++11 -w -DHAVE_CONFIG_H -Ibuild -Ibuild/src \
    -Ibuild/src/pinyin -Ibuild/src/slm -Ibuild/src/ime-core -Ibuild/src/lexicon \
    -o build/harness harness.cpp $SRCS -lsqlite3
echo built build/harness
