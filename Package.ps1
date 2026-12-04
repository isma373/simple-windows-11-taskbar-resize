[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$build = Join-Path $PSScriptRoot 'build\app'
$dist = Join-Path $PSScriptRoot 'dist'
$app = Join-Path $build 'TaskbarWidth.exe'
$helper = Join-Path $build 'TaskbarWidthExplorer.dll'
$readme = Join-Path $PSScriptRoot 'README.md'
$license = Join-Path $PSScriptRoot 'LICENSE'

if (!(Test-Path -LiteralPath $app -PathType Leaf) -or !(Test-Path -LiteralPath $helper -PathType Leaf)) {
    throw 'Run Build.cmd before packaging.'
}

$version = [System.Diagnostics.FileVersionInfo]::GetVersionInfo($app).ProductVersion
if ($version -notmatch '^\d+\.\d+\.\d+$') { throw 'The executable must have a release version.' }

New-Item -ItemType Directory -Path $dist -Force | Out-Null
$binaryZip = Join-Path $dist "TaskbarWidth-$version-x64.zip"
$sourceZip = Join-Path $dist "TaskbarWidth-$version-source.zip"
$sourceFiles = @(
    '.gitignore',
    'Build.cmd',
    'LICENSE',
    'Package.ps1',
    'README.md',
    'src/ExplorerObserver.h',
    'src/NativeWidth.h',
    'src/Resource.h',
    'src/TaskbarWidth.cpp',
    'src/TaskbarWidth.ico',
    'src/TaskbarWidth.manifest',
    'src/TaskbarWidth.rc',
    'src/TaskbarWidthExplorer.def',
    'src/TaskbarWidthPresets.h',
    'src/TaskbarWidthStartup.h',
    'src/TrayLayout.h',
    'src/WidthCommands.h',
    'src/WidthController.h',
    'src/WidthGeometry.h',
    'src/WidthProtocol.h',
    'src/WidthSettings.h',
    'tests/README.md',
    'tests/TaskbarBaseline.cs',
    'tests/TaskbarSandbox.wsb'
)

Add-Type -AssemblyName System.IO.Compression.FileSystem
function Write-ReleaseZip($path, $root, $entries) {
    $stream = [IO.File]::Open($path, [IO.FileMode]::Create)
    try {
        $zip = [IO.Compression.ZipArchive]::new($stream, [IO.Compression.ZipArchiveMode]::Create, $true)
        try {
            foreach ($entry in $entries) {
                [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile(
                    $zip, (Join-Path $root $entry), $entry, [IO.Compression.CompressionLevel]::Optimal)
            }
        } finally {
            $zip.Dispose()
        }
    } finally {
        $stream.Dispose()
    }
}

Compress-Archive -LiteralPath $app,$helper,$readme,$license -DestinationPath $binaryZip -Force
Write-ReleaseZip $sourceZip $PSScriptRoot $sourceFiles
Get-FileHash -LiteralPath $binaryZip,$sourceZip -Algorithm SHA256 |
    ForEach-Object { '{0}  {1}' -f $_.Hash.ToLowerInvariant(), (Split-Path -Leaf $_.Path) } |
    Set-Content -LiteralPath (Join-Path $dist 'SHA256SUMS.txt') -Encoding Ascii

Write-Output $binaryZip, $sourceZip
