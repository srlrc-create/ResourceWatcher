$ErrorActionPreference='Stop'
$root=$PSScriptRoot
$tool="${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if(!(Test-Path -LiteralPath $tool)){throw 'Visual Studio C++ build tools not found. Install only with explicit approval.'}
$vs=(& $tool -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1)
if(!$vs){throw 'No installed C++ toolchain'}
$vc=Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
if(!(Test-Path -LiteralPath $vc)){throw 'Toolchain setup script missing'}
$out=Join-Path $root 'bin';$obj=Join-Path $root 'obj';foreach($d in @($out,$obj)){if(!(Test-Path -LiteralPath $d)){New-Item -ItemType Directory -Path $d|Out-Null};if((Get-Item -LiteralPath $d).Attributes -band [IO.FileAttributes]::ReparsePoint){throw 'Unsafe output directory'}}
$bat=Join-Path $obj 'build-native.cmd'
$lines=@('@echo off',"call ""$vc"" >nul",'if errorlevel 1 exit /b 1',"cd /d ""$root""",'rc /nologo /fo"obj\ResourceWatcher.res" "src\ResourceWatcher.rc"','if errorlevel 1 exit /b 1','cl /nologo /std:c++17 /permissive- /EHsc /W4 /O2 /MT /utf-8 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 /DWINVER=0x0A00 /Fo"obj\\" /Fe"bin\ResourceWatcher.exe" "src\Core.cpp" "src\HwinfoProvider.cpp" "src\ResourceWatcher.cpp" "obj\ResourceWatcher.res" /link /MANIFEST:EMBED /MANIFESTINPUT:src\app.manifest /SUBSYSTEM:WINDOWS /DYNAMICBASE /NXCOMPAT /HIGHENTROPYVA user32.lib gdi32.lib comctl32.lib comdlg32.lib shell32.lib psapi.lib advapi32.lib bcrypt.lib wintrust.lib crypt32.lib pdh.lib version.lib setupapi.lib','if errorlevel 1 exit /b 1')
[IO.File]::WriteAllLines($bat,$lines,(New-Object Text.UTF8Encoding($false)))
& cmd.exe /d /c $bat
if($LASTEXITCODE -ne 0){throw 'Native build failed'}
Copy-Item -LiteralPath "$root\src\ResourceWatcher-Rescue.cmd" -Destination $out -Force;Get-Item -LiteralPath "$out\ResourceWatcher.exe"|Select-Object Name,Length
