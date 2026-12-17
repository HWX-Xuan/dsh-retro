$ErrorActionPreference='Stop'
Set-Location (Join-Path $PSScriptRoot '..')
node build.mjs
if($LASTEXITCODE){throw 'Build failed'}
node tests/pe.mjs
if($LASTEXITCODE){throw 'PE check failed'}
node tests/integration.mjs
if($LASTEXITCODE){throw 'Test failed'}
node tools/floppy.mjs
if($LASTEXITCODE){throw 'Floppy failed'}
$base='dsh-retro-0.4.0'
$stage=Join-Path 'build' ('package-'+[guid]::NewGuid().ToString('N'))
[void](New-Item -ItemType Directory -Path $stage)
foreach($name in 'bridge/acp.mjs','bridge/pair.mjs','bridge/server.mjs','skills/summary/SKILL.md','docs/client.png','docs/xp.png','docs/win2000.png','docs/TESTING.md','vendor/BearSSL-LICENSE.txt','vendor/cjson/LICENSE','LICENSE','README.md','README_EN.md','CHANGELOG.md') {
    $dest=Join-Path $stage $name
    [void](New-Item -ItemType Directory -Force -Path (Split-Path $dest))
    Copy-Item -LiteralPath $name -Destination $dest
}
Copy-Item -LiteralPath 'build/dsh-retro.exe','build/test.exe','build/dsh.exe' -Destination $stage
Compress-Archive -Path "$stage/*" -DestinationPath "dist/$base-x86.zip" -Force
 git archive --format=zip "--prefix=dsh-retro/" "--output=dist/$base-source.zip" HEAD
if($LASTEXITCODE){throw 'Source archive failed'}
Get-FileHash "dist/$base-x86.zip","dist/$base-source.zip",'dist/dsh-retro.flp','build/dsh-retro.exe' | ForEach-Object {
    $_.Hash.ToLowerInvariant()+'  '+(Split-Path $_.Path -Leaf)
} | Set-Content 'dist/SHA256SUMS.txt' -Encoding ascii
Get-Content 'dist/SHA256SUMS.txt'
