$ErrorActionPreference = 'Stop'
Push-Location "$PSScriptRoot/.."
try {
    $out = (New-Item -ItemType Directory -Force .work/generated).FullName
    x86_64-w64-mingw32-clang -O2 native/codec2/src/generate_codebook.c -o "$out/generate.exe" -lm
    if ($LASTEXITCODE) { throw 'Codec2 generator build failed' }
    Set-Location native/codec2/src/codebook
    function Write-CodecTable($name, $table, [string[]]$files) {
        & "$out/generate.exe" $table @files | Set-Content "$out/$name.c" -Encoding ascii
        if ($LASTEXITCODE) { throw "Failed to generate $name" }
    }
    Write-CodecTable codebook lsp_cb (1..10 | ForEach-Object { "lsp$_.txt" })
    Write-CodecTable codebookd lsp_cbd (1..10 | ForEach-Object { "dlsp$_.txt" })
    Write-CodecTable codebookjmv lsp_cbjmv (1..3 | ForEach-Object { "lspjmv$_.txt" })
    Write-CodecTable codebookge ge_cb gecb.txt
    Write-CodecTable codebooknewamp1 newamp1vq_cb @("train_120_1.txt", "train_120_2.txt")
    Write-CodecTable codebooknewamp1_energy newamp1_energy_cb newamp1_energy_q.txt
} finally {
    Pop-Location
}

