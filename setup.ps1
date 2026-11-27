$ErrorActionPreference = "Stop"
$mingw = "C:\Qt\Tools\mingw1510_64\bin"

Write-Host "Downloading NuGet..."
Invoke-WebRequest -Uri "https://dist.nuget.org/win-x86-commandline/latest/nuget.exe" -OutFile "nuget.exe"

Write-Host "Downloading WebView2 SDK..."
.\nuget.exe install Microsoft.Web.WebView2 -OutputDirectory packages

$pkg = (Get-ChildItem packages -Filter "Microsoft.Web.WebView2*" | Select-Object -First 1).FullName

Write-Host "Copying headers and DLL..."
Copy-Item "$pkg\build\native\include\*" "include\" -Recurse -Force
Copy-Item "$pkg\runtimes\win-x64\native\WebView2Loader.dll" "lib\" -Force

Write-Host "Creating MinGW import library..."
$def = "LIBRARY WebView2Loader`nEXPORTS`n    CreateCoreWebView2EnvironmentWithOptions`n    CreateCoreWebView2Environment`n    GetAvailableCoreWebView2BrowserVersionString`n    CompareBrowserVersions"
$def | Out-File -FilePath "WebView2Loader.def" -Encoding ASCII
& "$mingw\dlltool.exe" -d WebView2Loader.def -l lib\libWebView2Loader.a
Remove-Item WebView2Loader.def

Write-Host "Done! Now run build.ps1"