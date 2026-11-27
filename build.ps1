$env:PATH += ";C:\Qt\Tools\mingw1510_64\bin"

g++ src/main.cpp -o SafariBrowser.exe `
    -I include `
    lib\WebView2Loader.dll `
    -lgdiplus -lgdi32 -lole32 -luuid `
    -mwindows -std=c++17 -O2 `
    -static-libgcc -static-libstdc++

if ($LASTEXITCODE -eq 0) {
    Copy-Item lib\WebView2Loader.dll . -Force
    Write-Host "Build successful! Run .\SafariBrowser.exe"
} else {
    Write-Host "Build failed."
}