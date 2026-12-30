#!/bin/sh
# Fetches the decompilation, applies our changes and builds everything. Needed once.
set -e
commit=c4356466796c697dfd298010b9bed261f9ed8c6a
cd "$(dirname "$0")"
if [ -e ge007-decomp ]; then
    echo "ge007-decomp already exists. Use ./build.sh ge-wii to build again." >&2
    exit 1
fi
echo 'Fetching the decompilation'
git init -q ge007-decomp
git -C ge007-decomp config core.autocrlf false
git -C ge007-decomp fetch -q --depth 1 https://github.com/n64decomp/007.git "$commit"
git -C ge007-decomp -c advice.detachedHead=false checkout -q FETCH_HEAD
echo 'Applying our changes'
git -C ge007-decomp apply --unidiff-zero ../ge-wii/patches/ge007-wii.patch
echo 'Making the function descriptions'
sh ./build.sh ge-wii protos
echo 'Building'
sh ./build.sh ge-wii all
echo 'Done. The next step is ./make-card.sh'
