#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Downloads the FSR 4 v07 INT8/DOT4 asset set (SPIR-V passes, model initializers, pre-pass
# weights) that vk_fsr4.cpp loads from fsr4_shaders/ (PES_FSR4_DIR overrides the folder).
# The assets were built by Q2RTX from AMD's MIT-licensed FidelityFX SDK FSR 4 source (see
# LICENSE-FSR4-v07.txt); they are not part of this repository. A 1920x1080 output needs the
# 1080 tier; 1440p and 2160p outputs need the 2160 tier (FSR4_TIERS="1080 2160").
set -euo pipefail
cd -- "$(dirname -- "$0")/.."
commit=ae8d628fae208813172446d1e49ed94150b04658
base="https://raw.githubusercontent.com/FireBurn/Q2RTX/$commit/baseq2/fsr4_shaders"
dest=fsr4_shaders
mkdir -p "$dest"
# Recent MSYS2 curl builds can fault during repeated HTTPS downloads on Windows:
# prefer the system client there.
curl_client=curl
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*)
        if [[ -n ${WINDIR:-} ]] && command -v cygpath >/dev/null; then
            system_curl="$(cygpath -u "$WINDIR")/System32/curl.exe"
            if [[ -x $system_curl ]]; then curl_client=$system_curl; fi
        fi ;;
esac
files=(LICENSE-FSR4-v07.txt rcas.spv spd_auto_exposure.spv)
for model in native quality balanced performance ultraperf drs; do
    files+=("fsr4_model_v07_i8_${model}_initializers.bin"
            "fsr4_model_v07_i8_${model}_pre_weights.bin"
            "fsr4_model_v07_i8_${model}_shader_manifest.json")
    for tier in ${FSR4_TIERS:-1080}; do
        files+=("fsr4_model_v07_i8_${model}_${tier}_pre.spv"
                "fsr4_model_v07_i8_${model}_${tier}_post.spv")
        for pass in $(seq 1 12); do
            files+=("fsr4_model_v07_i8_${model}_${tier}_pass${pass}.spv")
        done
    done
done
fetched=0
for file in "${files[@]}"; do
    if [[ -s $dest/$file ]]; then continue; fi
    "$curl_client" -fsSL --retry 3 --connect-timeout 20 --max-time 180 -o "$dest/$file.part" "$base/$file"
    mv "$dest/$file.part" "$dest/$file"
    fetched=$((fetched + 1))
done
echo "FSR 4 assets: ${#files[@]} files in $PWD/$dest ($fetched downloaded)"
