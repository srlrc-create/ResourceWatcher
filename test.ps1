param([switch]$SkipUi,[switch]$ProbeGpu,[switch]$LogicOnly)
$ErrorActionPreference='Stop'
$root=$PSScriptRoot
& "$root\build.ps1"
$tool="${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs=(& $tool -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1)
$vc=Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
$fixtureDir=Join-Path $root 'tests\bin';$res=Join-Path $root ('test-results\run-'+[Guid]::NewGuid().ToString('N'))
foreach($d in @($fixtureDir,$res)){if(!(Test-Path -LiteralPath $d)){New-Item -ItemType Directory -Path $d|Out-Null};if((Get-Item -LiteralPath $d).Attributes -band [IO.FileAttributes]::ReparsePoint){throw 'Unsafe test output'}}
$bat=Join-Path $root 'obj\build-tests.cmd'
$lines=@('@echo off',"call ""$vc"" >nul",'if errorlevel 1 exit /b 1',"cd /d ""$root""",'cl /nologo /std:c++17 /EHsc /W4 /O2 /MT /utf-8 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 /Fo"obj\Fixture.obj" /Fe"tests\bin\RWFixture.exe" "tests\Fixture.cpp" /link /SUBSYSTEM:WINDOWS user32.lib','if errorlevel 1 exit /b 1','cl /nologo /std:c++17 /EHsc /W4 /O2 /MT /utf-8 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 /Fo"obj\\" /Fe"bin\RWCoreTests.exe" "src\Core.cpp" "src\HwinfoProvider.cpp" "tests\CoreTests.cpp" /link /SUBSYSTEM:CONSOLE user32.lib psapi.lib advapi32.lib bcrypt.lib wintrust.lib crypt32.lib version.lib setupapi.lib pdh.lib','if errorlevel 1 exit /b 1')
[IO.File]::WriteAllLines($bat,$lines,(New-Object Text.UTF8Encoding($false)))
& cmd.exe /d /c $bat
if($LASTEXITCODE -ne 0){throw 'Test build failed'}
$extra=@();if($LogicOnly){$extra=@("--logic-only");$SkipUi=$true};$report=& "$root\bin\RWCoreTests.exe" "$fixtureDir\RWFixture.exe" $res @extra
$code=$LASTEXITCODE
$report|Set-Content -LiteralPath "$res\core-tests.txt" -Encoding UTF8
$report
if($code -ne 0){throw 'Core tests failed'}

if(!$SkipUi){
 $p=Start-Process -FilePath "$root\bin\ResourceWatcher.exe" -ArgumentList '--ui-test' -WindowStyle Hidden -Wait -PassThru
 Get-Content -LiteralPath "$root\bin\ui-test.txt"
 if($p.ExitCode -ne 0){throw 'UI synthetic test failed'}
 foreach($n in 'ui-test.txt','ui-test-zh.bmp','ui-test-en.bmp','dashboard-test-zh.bmp'){Copy-Item -LiteralPath "$root\bin\$n" -Destination $res};$rp=Start-Process -FilePath "$root\bin\ResourceWatcher.exe" -ArgumentList '--rescue-ui-test' -WindowStyle Hidden -Wait -PassThru;Get-Content -LiteralPath "$root\bin\rescue-test.txt";if($rp.ExitCode -ne 0){throw 'Rescue synthetic test failed'};foreach($n in 'rescue-test.txt','rescue-test-zh.bmp','rescue-test-en.bmp'){Copy-Item -LiteralPath "$root\bin\$n" -Destination $res}
}
if($ProbeGpu){
 & "$root\bin\RWCoreTests.exe" --gpu-test
 if($LASTEXITCODE -ne 0 -and $LASTEXITCODE -ne 3){throw 'GPU test failed unexpectedly'}
}