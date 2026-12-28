$ErrorActionPreference='Stop'
$root=$PSScriptRoot;$bin=Join-Path $root 'bin'
$exe=Join-Path $bin 'ResourceWatcher.exe'
if(!(Test-Path -LiteralPath $exe -PathType Leaf)){throw 'Build first'}
$ver=(Get-Item -LiteralPath $exe).VersionInfo.FileVersion
if($ver -ne '0.3.2.0'){throw 'Unexpected version'}
$release=Join-Path $root 'release'
if(!(Test-Path -LiteralPath $release)){New-Item -ItemType Directory -Path $release|Out-Null}
if((Get-Item -LiteralPath $release).Attributes -band [IO.FileAttributes]::ReparsePoint){throw 'Unsafe release directory'}
$label='ResourceWatcher-0.3.2-preview';$name="$label-windows-x64-portable.zip";$zip=Join-Path $release $name
if(Test-Path -LiteralPath $zip){throw 'Do not overwrite prior package'}
$stage=Join-Path $release ('_stage-'+[Guid]::NewGuid().ToString('N')+'\'+$label);New-Item -ItemType Directory -Path $stage|Out-Null
$files=[ordered]@{'ResourceWatcher.exe'='bin\ResourceWatcher.exe';'ResourceWatcher-Rescue.cmd'='bin\ResourceWatcher-Rescue.cmd';'QUICKSTART.txt'='QUICKSTART.txt';'README.md'='README.md';'LICENSE'='LICENSE';'SECURITY.md'='SECURITY.md';'PRIVACY.md'='PRIVACY.md';'CODE-SIGNING.md'='CODE-SIGNING.md';'UNINSTALL.md'='UNINSTALL.md';'THIRD-PARTY-NOTICES.md'='THIRD-PARTY-NOTICES.md';'docs\REQUIREMENTS.zh-CN.md'='docs\REQUIREMENTS.zh-CN.md';'docs\ARCHITECTURE.md'='docs\ARCHITECTURE.md';'docs\TEST-PLAN.md'='docs\TEST-PLAN.md';'docs\AI-RESOURCE-GUARD.zh-CN.md'='docs\AI-RESOURCE-GUARD.zh-CN.md';'docs\IMPLEMENTATION-0.1.md'='docs\IMPLEMENTATION-0.1.md';'docs\DASHBOARD-0.2.zh-CN.md'='docs\DASHBOARD-0.2.zh-CN.md';'docs\SENSORS-0.2.1.zh-CN.md'='docs\SENSORS-0.2.1.zh-CN.md';'docs\HWiNFO-OPTIONAL.zh-CN.md'='docs\HWiNFO-OPTIONAL.zh-CN.md'}
$hashes=[ordered]@{};foreach($n in $files.Keys){$source=Join-Path $root $files[$n];if(!(Test-Path -LiteralPath $source -PathType Leaf)-or ((Get-Item -LiteralPath $source).Attributes -band [IO.FileAttributes]::ReparsePoint)){throw "Missing or unsafe $n"};$dest=Join-Path $stage $n;New-Item -ItemType Directory -Force -Path (Split-Path -Parent $dest)|Out-Null;Copy-Item -LiteralPath $source -Destination $dest;$hashes[$n]=(Get-FileHash -LiteralPath $dest).Hash}
$utf=New-Object Text.UTF8Encoding($false);$manifest=Join-Path $stage 'SHA256SUMS.txt';[IO.File]::WriteAllLines($manifest,[string[]]@($hashes.Keys|ForEach-Object {$hashes[$_]+'  '+$_}),$utf);$hashes['SHA256SUMS.txt']=(Get-FileHash -LiteralPath $manifest).Hash
Add-Type -AssemblyName System.IO.Compression.FileSystem
[IO.Compression.ZipFile]::CreateFromDirectory($stage,$zip,[IO.Compression.CompressionLevel]::Optimal,$true)
$z=[IO.Compression.ZipFile]::OpenRead($zip);try{
$expected=@($hashes.Keys|ForEach-Object {"$label/"+$_.Replace('\','/')});$actual=@($z.Entries|ForEach-Object {$_.FullName.Replace('\','/')});if(@(Compare-Object ($expected|Sort-Object) ($actual|Sort-Object)).Count){throw 'Unexpected files in ZIP'}
foreach($n in $hashes.Keys){$entry=$z.Entries|Where-Object {$_.FullName.Replace('\','/') -eq ("$label/"+$n.Replace('\','/'))};$stream=$entry.Open();$sha=[Security.Cryptography.SHA256]::Create();try{$got=[BitConverter]::ToString($sha.ComputeHash($stream)).Replace('-','');if($got -ne $hashes[$n]){throw "Hash mismatch $n"}}finally{$sha.Dispose();$stream.Dispose()}}
}finally{$z.Dispose()}
$hash=(Get-FileHash -LiteralPath $zip).Hash;[IO.File]::WriteAllText($zip+'.sha256',$hash+'  '+$name+[Environment]::NewLine,$utf)
[pscustomobject]@{Path=$zip;SizeBytes=(Get-Item -LiteralPath $zip).Length;SHA256=$hash;Entries=$hashes.Count;Signature=(Get-AuthenticodeSignature -LiteralPath $exe).Status.ToString()}|ConvertTo-Json -Compress
