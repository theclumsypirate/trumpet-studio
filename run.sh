#!/bin/bash
set -e
cd "$(dirname "$0")"
cmake -S . -B trumpet-studio -DCMAKE_BUILD_TYPE=Release
cmake --build trumpet-studio -j"$(nproc)"
./trumpet-studio/trumpet-studio
