#requires -Version 7.0
# Local developer builds only. This never launches the game, modifies its
# directory or attaches to a process. Only the opt-in resident host checks here.
param(
    [Parameter(Mandatory)]
    [ValidateSet('Host','Build','Test','Activate','Package')]
    [string] $Mode,
    [ValidateRange(1,2147483647)]
    [int] $Revision = 1,
    [ValidateRange(1,2147483647)]
    [int] $Previous = 1,
    [string] $Destination,
    [string] $DevRoot,
    [switch] $NoGraphics,
    [switch] $PreviewsOnly
)
if (($NoGraphics -or $PreviewsOnly) -and $Mode -ne 'Host') { throw 'Graphics options require a Host build.' }
if ($NoGraphics -and $PreviewsOnly) { throw 'Select only one graphics option.' }
$ErrorActionPreference = 'Stop'
$native = Split-Path -Parent $PSScriptRoot
$repo = [IO.Path]::GetFullPath((Join-Path $native '../..'))
# Keep the host and its signing identity at one stable local path even if
# the source checkout moves. The default layout is compatible with old hosts.
if (!$DevRoot) { $DevRoot = Join-Path $repo 'build' }
if (![IO.Path]::IsPathFullyQualified($DevRoot) -or $DevRoot -match '[%"!\r\n]') {
    throw 'Use an absolute local development path without shell expansion characters.'
}
$work = Join-Path ([IO.Path]::GetFullPath($DevRoot)) 'player-state-dev'
$modules = Join-Path $work 'modules'
$protectedFile = Join-Path $work 'signing-key.local'
$header = Join-Path $work 'state_dev_config.h'
$hostDll = Join-Path $work 'dev-host.dll'
$ticket = Join-Path $work "revision-$Revision.bin"
$utf8 = [Text.UTF8Encoding]::new($false)
$null = New-Item -ItemType Directory -Force -Path $modules

function Invoke-DevCompiler([string] $Source, [string] $Name, [string] $Options) {
    $locator = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
    $vc = & $locator -latest -products * -find 'VC\Auxiliary\Build\vcvars64.bat' | Select-Object -First 1
    if (!$vc) { throw 'MSVC x64 compiler not found.' }
    $project = Join-Path $native $Source
    $headers = Join-Path $repo 'third_party\Vulkan-Headers\include'
    $output = Join-Path $work $Name
    $call = 'call "' + $vc + '" >nul && cl /nologo /std:c++17 /W4 /O2 /Gy /bigobj /EHsc /MD /DNDEBUG ' +
        $Options + ' /I"' + $headers + '" /I"' + $work + '" "' + $project + '" /Fo:"' +
        $output + '.obj" /Fe:"' + $output + '" user32.lib bcrypt.lib /link /INCREMENTAL:NO /OPT:REF'
    $log = "$output.log"
    & cmd.exe /d /c $call *> $log
    if ($LASTEXITCODE -ne 0) {
        Get-Content -LiteralPath $log | Select-String 'error |LNK[0-9]+' | Select-Object -First 8
        throw "Compilation failed. See $log"
    }
}

function Set-ActiveTicket([string] $Source, [string] $Folder) {
    $temp = Join-Path $Folder ("next-" + [Guid]::NewGuid().ToString('N') + '.bin')
    [IO.File]::WriteAllBytes($temp, [IO.File]::ReadAllBytes($Source))
    [IO.File]::Move($temp, (Join-Path $Folder 'active.bin'), $true)
}

function Write-LocalHeader([Security.Cryptography.RSA] $Key) {
    $pub = $Key.ExportParameters($false)
    $blob = [byte[]]([BitConverter]::GetBytes([uint32]0x31415352) +
        [BitConverter]::GetBytes([uint32]2048) + [BitConverter]::GetBytes([uint32]$pub.Exponent.Length) +
        [BitConverter]::GetBytes([uint32]$pub.Modulus.Length) + [byte[]]::new(8) + $pub.Exponent + $pub.Modulus)
    $chars = ($modules.ToCharArray() | ForEach-Object { [int]$_ }) -join ','
    $config = "static constexpr wchar_t stateDevDirectory[] = {" + $chars + ",0};" + [Environment]::NewLine +
        "static constexpr unsigned char stateDevPublicKey[] = {" + ($blob -join ',') + "};" + [Environment]::NewLine
    [IO.File]::WriteAllText($header, $config, $utf8)
}

if ($Mode -in 'Host','Build') {
    $rsa = [Security.Cryptography.RSA]::Create(2048)
    $clear = $null
    try {
        if (Test-Path -LiteralPath $protectedFile) {
            $clear = [IO.File]::ReadAllBytes($protectedFile)
            $consumed = 0
            $rsa.ImportPkcs8PrivateKey($clear, [ref]$consumed)
        } elseif ($Mode -eq 'Host' -and !(Test-Path -LiteralPath $header)) {
            $clear = $rsa.ExportPkcs8PrivateKey()
            # Keep the development-only key out of packages and Git. Set the
            # explicit user ACL atomically before writing any key material.
            $security = [Security.AccessControl.FileSecurity]::new()
            $security.SetAccessRuleProtection($true, $false)
            $identity = [Security.Principal.WindowsIdentity]::GetCurrent()
            try {
                $security.AddAccessRule([Security.AccessControl.FileSystemAccessRule]::new(
                    $identity.User, 'FullControl', 'Allow'))
            } finally { $identity.Dispose() }
            $stream = [IO.FileSystemAclExtensions]::Create([IO.FileInfo]::new($protectedFile),
                [IO.FileMode]::CreateNew, [Security.AccessControl.FileSystemRights]::FullControl,
                [IO.FileShare]::None, 4096, [IO.FileOptions]::None, $security)
            try { $stream.Write($clear, 0, $clear.Length) } finally { $stream.Dispose() }
        } else {
            throw 'The local development identity is missing. Build a new host in a clean workspace.'
        }
        if ($Mode -eq 'Host') {
            Write-LocalHeader $rsa
            $name = 'dev-host.dll'
            $options = '/LD /DLABPLUS_STATE_HOST'
            if ($NoGraphics) {
                $name = 'dev-host-no-graphics.dll'
                $options += ' /DLABPLUS_STATE_NO_GRAPHICS'
            } elseif ($PreviewsOnly) {
                $name = 'dev-host-previews.dll'
                $options += ' /DLABPLUS_STATE_PREVIEWS_ONLY'
            }
            Invoke-DevCompiler 'src/vulkan_layer.cpp' $name $options
            Write-Output "Built local resident development layer $name."
        } else {
            if (Test-Path -LiteralPath $ticket) { throw "Revision $Revision already exists. Use a new revision." }
            $name = "revision-$Revision.dll"
            Invoke-DevCompiler 'dev/state_module.cpp' $name "/LD /DLABPLUS_STATE_REVISION=$Revision"
            $path = Join-Path $work $name
            $hash = [Security.Cryptography.SHA256]::HashData([IO.File]::ReadAllBytes($path))
            $filename = 'state-' + [Convert]::ToHexString($hash).ToLowerInvariant() + '.dll'
            $payload = [byte[]]([BitConverter]::GetBytes([uint64]$Revision) + $hash)
            $sig = $rsa.SignData($payload, [Security.Cryptography.HashAlgorithmName]::SHA256,
                [Security.Cryptography.RSASignaturePadding]::Pkcs1)
            [IO.File]::Copy($path, (Join-Path $modules $filename), $false)
            [IO.File]::WriteAllBytes($ticket, [byte[]]($payload + $sig))
            Write-Output "Staged revision $Revision without changing the active version."
        }
    } finally {
        if ($clear) { [Array]::Clear($clear, 0, $clear.Length) }
        $rsa.Dispose()
    }
    return
}

if ($Mode -eq 'Test') {
    Invoke-DevCompiler 'dev/state_reload_check.cpp' 'reload-check.exe' ''
    $test = (New-Item -ItemType Directory -Path (Join-Path $work ([Guid]::NewGuid().ToString('N')))).FullName
    $first = Join-Path $work "revision-$Previous.bin"
    $bytes = [IO.File]::ReadAllBytes($first)
    $name = 'state-' + [Convert]::ToHexString($bytes, 8, 32).ToLowerInvariant() + '.dll'
    [IO.File]::Copy((Join-Path $modules $name), (Join-Path $test $name))
    & (Join-Path $work 'reload-check.exe') $test $first $ticket
    if ($LASTEXITCODE -ne 0) { throw 'Development module check failed.' }
    return
}

if ($Mode -eq 'Activate') {
    $request = [IO.File]::ReadAllBytes($ticket)
    if ($request.Length -ne 296 -or [BitConverter]::ToUInt64($request,0) -ne $Revision) {
        throw 'Invalid revision ticket.'
    }
    $digest = [Convert]::ToHexString($request, 8, 32).ToLowerInvariant()
    $file = Join-Path $modules "state-$digest.dll"
    if ((Get-FileHash -LiteralPath $file).Hash -ne $digest) { throw 'Module digest mismatch.' }
    Set-ActiveTicket $ticket $modules
    Write-Output "Requested revision $Revision. Confirm activation in VulkanViewer.log."
    return
}

if ($Mode -eq 'Package') {
    if (!$Destination -or (Test-Path -LiteralPath $Destination)) { throw 'Supply a new local development directory.' }
    $raw = Join-Path $work 'published'
    dotnet publish (Join-Path $repo 'labplus.csproj') --configuration Release --self-contained false `
        -p:PlatformTarget=x64 -p:PublishSingleFile=false -p:DebugType=None -p:DebugSymbols=false --output $raw
    if ($LASTEXITCODE -ne 0) { throw 'Managed publish failed.' }
    Copy-Item -LiteralPath $hostDll -Destination (Join-Path $raw 'Native/CollisionViewer/bin/labplus-layer.dll')
    $staging = (New-Item -ItemType Directory -Path (Join-Path $work ([Guid]::NewGuid().ToString('N')))).FullName
    Copy-Item -LiteralPath (Join-Path $repo 'package-local.ps1') -Destination $staging
    & (Join-Path $staging 'package-local.ps1') -Source $raw
    Copy-Item -LiteralPath (Join-Path $staging 'publish') -Recurse -Destination $Destination
    if ((Get-FileHash -LiteralPath $hostDll).Hash -ne
        (Get-FileHash -LiteralPath (Join-Path $Destination 'Native/CollisionViewer/bin/labplus-layer.dll')).Hash) {
        throw 'Development host mismatch.'
    }
    Write-Output "Local development application prepared in $Destination"
}
