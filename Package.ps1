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

$versionInfo = [System.Diagnostics.FileVersionInfo]::GetVersionInfo($app)
$version = $versionInfo.ProductVersion
if ($version -notmatch '^\d+\.\d+\.\d+$') { throw 'The executable must have a release version.' }
$manifestPath = Join-Path $PSScriptRoot 'src\TaskbarWidth.manifest'
$manifest = [xml](Get-Content -LiteralPath $manifestPath -Raw)
$expectedZip = "TaskbarWidth-$version-x64.zip"
if ($versionInfo.FileVersion -ne $version -or
    $manifest.assembly.assemblyIdentity.version -ne "$version.0" -or
    !(Select-String -LiteralPath $readme -SimpleMatch $expectedZip -Quiet)) {
    throw 'The executable, manifest, and README download version must agree.'
}

New-Item -ItemType Directory -Path $dist -Force | Out-Null
$binaryZip = Join-Path $dist $expectedZip
$sourceZip = Join-Path $dist "TaskbarWidth-$version-source.zip"
$sourceFiles = @(
    '.gitignore',
    'Build.cmd',
    'LICENSE',
    'Package.ps1',
    'README.md',
    'assets/taskbar-widths.png',
    'assets/taskbar-front-end.png',
    'src/ExplorerObserver.h',
    'src/ExplorerRecovery.h',
    'src/NativeWidth.h',
    'src/Resource.h',
    'src/TaskbarCompatibility.h',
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

Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
function Write-ReleaseZip($path, $files) {
    $stream = [IO.File]::Open($path, [IO.FileMode]::Create)
    try {
        $zip = [IO.Compression.ZipArchive]::new($stream, [IO.Compression.ZipArchiveMode]::Create, $true)
        try {
            foreach ($entry in $files.GetEnumerator()) {
                [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile(
                    $zip, $entry.Value, $entry.Key, [IO.Compression.CompressionLevel]::Optimal)
            }
        } finally {
            $zip.Dispose()
        }
    } finally {
        $stream.Dispose()
    }
}

$binaryEntries = [ordered]@{
    'TaskbarWidth.exe' = $app
    'TaskbarWidthExplorer.dll' = $helper
    'README.md' = $readme
    'LICENSE' = $license
    'assets/taskbar-widths.png' = Join-Path $PSScriptRoot 'assets/taskbar-widths.png'
    'assets/taskbar-front-end.png' = Join-Path $PSScriptRoot 'assets/taskbar-front-end.png'
}
$sourceEntries = [ordered]@{}
foreach ($file in $sourceFiles) {
    $sourceEntries[$file] = Join-Path $PSScriptRoot $file
}
Write-ReleaseZip $binaryZip $binaryEntries
Write-ReleaseZip $sourceZip $sourceEntries
Get-FileHash -LiteralPath $binaryZip,$sourceZip -Algorithm SHA256 |
    ForEach-Object { '{0}  {1}' -f $_.Hash.ToLowerInvariant(), (Split-Path -Leaf $_.Path) } |
    Set-Content -LiteralPath (Join-Path $dist 'SHA256SUMS.txt') -Encoding Ascii

Write-Output $binaryZip, $sourceZip
