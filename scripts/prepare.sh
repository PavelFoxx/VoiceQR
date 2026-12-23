#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
dest="$PWD/.work/generated"
mkdir -p "$dest"
cd native/codec2/src
cc -O2 generate_codebook.c -o "$dest/generate" -lm
cd codebook
"$dest/generate" lsp_cb lsp{1..10}.txt > "$dest/codebook.c"
"$dest/generate" lsp_cbd dlsp{1..10}.txt > "$dest/codebookd.c"
"$dest/generate" lsp_cbjmv lspjmv{1..3}.txt > "$dest/codebookjmv.c"
"$dest/generate" ge_cb gecb.txt > "$dest/codebookge.c"
"$dest/generate" newamp1vq_cb train_120_{1,2}.txt > "$dest/codebooknewamp1.c"
"$dest/generate" newamp1_energy_cb newamp1_energy_q.txt > "$dest/codebooknewamp1_energy.c"
