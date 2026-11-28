$env:PATH += ";C:\Qt\Tools\mingw1510_64\bin"

g++ src/main.cpp -o SafariBrowser.exe `
    -I include `
    -L lib `
    -lWebView2Loader `
    -lcomctl32 `
    -lole32 `
    -luuid `
    -ldwmapi `
    -lgdiplus `
    -lshell32 `
    -mwindows `
    -std=c++17 `
    -O2

if ($LASTEXITCODE -eq 0) {
    Copy-Item lib\WebView2Loader.dll . -Force
    Write-Host "Build successful!"
} else {
    Write-Host "Build failed."
}
