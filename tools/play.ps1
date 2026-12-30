param(
    [switch]$Enhanced,
    [switch]$Private,
    [switch]$Fps60,
    [switch]$VSync,
    [switch]$NoVSync,
    [switch]$Uncapped,
    [switch]$Limit60,
    [string]$Iso,
    [ValidateSet('PC','Legacy')][string]$Controls='PC',
    [ValidateRange(0, 1000000)][int]$Frames = 0,
    [ValidateSet('pcsx2','classic','native')][string]$Renderer = 'pcsx2',
    [ValidateSet('auto','vulkan','d3d12')][string]$Api = 'auto',
    [ValidateRange(1,8)][int]$Scale = 1,
    [ValidatePattern('^[0-9]{3,4}x[0-9]{3,4}$')][string]$Resolution,
    [ValidateRange(50,100)][int]$HudPercent = 100,
    [ValidateSet(0,2,4,8,16)][int]$Anisotropy = 0,
    [string]$Adapter = '',
    [switch]$Fxaa,
    [switch]$TextureMips,
    [switch]$FillLight,
    [switch]$SoftShadows,
    [switch]$AdvancedShadows,
    [switch]$DynamicLights,
    [switch]$WorldLighting,
    [switch]$GpuLighting,
    [string]$TexturePack,
    [switch]$DumpTextures,
    [switch]$SubpixelAA,
    [switch]$Sharpen,
    [switch]$ColorGrade,
    [switch]$TraceDraws,
    [ValidateSet('last','1','2','3','4','5','6','7','8')][string]$SaveSlot,
    [string]$ControllerFile,
    [switch]$FourPlayers,
    [string]$GraphicsFile
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
# A CMD launcher started from PowerShell 7 can inherit a module path that
# omits the built-in Windows PowerShell modules. Use this host's own copies.
if ($PSVersionTable.PSVersion.Major -eq 5) {
    foreach ($module in 'Microsoft.PowerShell.Management','Microsoft.PowerShell.Utility') {
        Import-Module -Name "$PSHOME\Modules\$module\$module.psd1"
    }
}
if ($SaveSlot -and $Frames) { throw 'Frame tests use an isolated test profile. Omit -SaveSlot.' }
if ($VSync -and $NoVSync) { throw 'Choose either -VSync or -NoVSync.' }
if ($Uncapped -and $Limit60) { throw 'Choose either -Uncapped or -Limit60.' }
if ($VSync -or $NoVSync -or $Uncapped -or $Limit60) {
    if (!$PSBoundParameters.ContainsKey('Renderer')) { $Renderer='native' }
    if ($Renderer -ne 'native') { throw 'Presentation controls require the native renderer.' }
    # All presentation controls need the interpolation path, including VSync on high-refresh displays.
    $Fps60=$true
}
if ($Fps60 -and $Renderer -eq 'classic') { throw '-Fps60 requires pcsx2 or native.' }
$effectFlags = @{
    AdvancedShadows = 'CTTR_ADVANCED'
    DynamicLights = 'CTTR_DYNAMIC'
    WorldLighting = 'CTTR_WORLD'
    GpuLighting = 'CTTR_GPU'
    TextureMips = 'CTTR_MIPS'
    FillLight = 'CTTR_LIGHT'
    SoftShadows = 'CTTR_SHADOWS'
    SubpixelAA = 'CTTR_SUBPIXEL'
    Sharpen = 'CTTR_DETAIL'
    ColorGrade = 'CTTR_GRADE'
}
if ($Enhanced) {
    if ($GraphicsFile) { throw 'Choose either -Enhanced or -GraphicsFile.' }
    $GraphicsFile = "$root/native/gpu.psd1"
}
if ($GraphicsFile) {
    if ($Renderer -ne 'native') { throw '-GraphicsFile requires -Renderer native.' }
    $profileOptions = Import-PowerShellDataFile -LiteralPath $GraphicsFile
    foreach ($key in $profileOptions.Keys) {
        if (!$effectFlags.ContainsKey($key) -and $key -notin 'Api','Scale','Anisotropy','Adapter','Fxaa','Resolution','HudPercent','TexturePack','DumpTextures') { throw "Unknown graphics option $key" }
        if (($key -eq 'Fxaa' -or $effectFlags.ContainsKey($key)) -and $profileOptions[$key] -isnot [bool]) { throw "$key must be a boolean." }
    }
    # Bind through the same parameter validators. Explicit arguments win.
    foreach ($key in $PSBoundParameters.Keys) {
        if ($key -notin 'GraphicsFile','Enhanced') { $profileOptions[$key] = $PSBoundParameters[$key] }
    }
    & $PSCommandPath @profileOptions
    return
}
foreach ($key in @('Api','Scale','Anisotropy','Adapter','Fxaa','TraceDraws','Resolution','HudPercent','TexturePack','DumpTextures') + $effectFlags.Keys) {
    if ($Renderer -ne 'native' -and $PSBoundParameters.ContainsKey($key)) {
        throw "-$key requires -Renderer native."
    }
}
if ($DumpTextures -and !$TexturePack) { throw 'Specify a texture pack root with -TexturePack.' }
if ($TexturePack) {
    if ($DumpTextures) {
        New-Item -ItemType Directory -Force -Path $TexturePack | Out-Null
    }
    if (!(Test-Path -LiteralPath $TexturePack -PathType Container)) { throw "Missing pack root $TexturePack" }
    $TexturePack = (Resolve-Path -LiteralPath $TexturePack).ProviderPath
    if (!$DumpTextures -and !(Test-Path -LiteralPath (Join-Path $TexturePack 'SLUS-21191/replacements') -PathType Container)) {
        throw 'Expected SLUS-21191/replacements under the texture pack root.'
    }
}
if ($GpuLighting) { $WorldLighting = $true }
if (!$Resolution -and $Renderer -eq 'native') { $Resolution = '3840x2160' }
if ($Resolution) {
    $width,$height = [int[]]($Resolution -split 'x')
    if ($width -lt 240 -or $width -gt 8192 -or $height -lt 240 -or $height -gt 8192) { throw 'Each render dimension must be between 240 and 8192 pixels.' }
    $Resolution = "${width}x${height}"
    $Scale = [Math]::Min(8, [Math]::Max($Scale, [int][Math]::Ceiling([Math]::Max($width/640, $height/448))))
}
if ($ControllerFile) {
    $ControllerFile = (Resolve-Path -LiteralPath $ControllerFile -ErrorAction Stop).ProviderPath
} elseif (Test-Path -LiteralPath "$root/local/controllers.ini") {
    $ControllerFile = "$root/local/controllers.ini"
}
if ($Iso) { $Iso = (Resolve-Path -LiteralPath $Iso -ErrorAction Stop).ProviderPath }
Push-Location $root
$settings = @('CTTR_VSYNC','CTTR_UNCAPPED','CTTR_CASTERS','CTTR_GEOMETRY','PS2_GS')
$settings += 'CTTR_RENDER','CTTR_AF','CTTR_FXAA','CTTR_TRACE','CTTR_ADAPTER','PS2_GS_API','PS2_SCALE'
$settings += 'CTTR_PACK','CTTR_DUMP','CTTR_VIEW','CTTR_HUD','CTTR_PROBE'
$settings += @($effectFlags.Values)
$settings += @('CTTR_PC_CONTROLS','CTTR_CONTROLLERS','PS2_MULTITAP','PS2_KEYS','CTTR_PREFS','CTTR_HUD_EXPLICIT')
$previous = @{}
foreach ($name in $settings) { $previous[$name] = [Environment]::GetEnvironmentVariable($name) }
try {
    $runner = if ($Private) { '.\out\private\CTTR.exe' } else { '.\out\CTTR\CTTR.exe' }
    if (!(Test-Path -LiteralPath $runner -PathType Leaf)) {
        throw "Missing $runner. Run ./build-player.ps1 first and add -Private for a private build. See docs/BUILDING.md."
    }
    $disc = 'ISO/Crash Tag Team Racing (USA).iso'
    if ($Iso) { $disc = $Iso }
    if (!(Test-Path -LiteralPath $disc -PathType Leaf)) {
        if ($Frames) { throw 'Frame tests need an ISO. Specify -Iso or use the default path.' }
        $disc = $null
    }
    $data = 'local/player-profile'
    if ($Frames) {
        $data = 'local/player-tests'
        New-Item -ItemType Directory -Force -Path "$data/shots" | Out-Null
    }
    New-Item -ItemType Directory -Force -Path $data | Out-Null
    # Give the PC layouts their own writable location. Never rewrite a legacy binding file.
    $env:CTTR_PC_CONTROLS = $null
    if ($Controls -eq 'PC' -and (!$env:PS2_KEYS -or $PSBoundParameters.ContainsKey('Controls'))) {
        $env:CTTR_PC_CONTROLS = "$root/local/controls"
        New-Item -ItemType Directory -Force -Path $env:CTTR_PC_CONTROLS | Out-Null
    }
    if ($ControllerFile) { $env:CTTR_CONTROLLERS = $ControllerFile }
    if (!$Frames) {
        $env:CTTR_PREFS = "$root/local/preferences.txt"
        $env:CTTR_HUD_EXPLICIT = [int]$PSBoundParameters.ContainsKey('HudPercent')
    }
    if ($FourPlayers) { $env:PS2_MULTITAP = '1' }
    if (($SaveSlot -or $Controls -eq 'Legacy') -and !$env:PS2_KEYS) { $env:PS2_KEYS = "$root/$data/keys.ini" }
    $env:CTTR_RENDER = '0'
    if ($Renderer -eq 'native') {
        $env:PS2_GS = 'pcsx2'
        $env:CTTR_RENDER = '1'
        foreach ($key in $effectFlags.Keys) {
            $active = (Get-Variable -Name $key -ValueOnly).IsPresent
            [Environment]::SetEnvironmentVariable($effectFlags[$key], [string][int]$active)
        }
        $env:CTTR_CASTERS = $null
        $env:CTTR_PACK = $TexturePack
        $env:CTTR_DUMP = [int]$DumpTextures.IsPresent
        $env:CTTR_VIEW = if ($Resolution) { $Resolution } else { '1280x720' }
        $env:CTTR_HUD = "$HudPercent"
        $env:CTTR_PROBE = if ($TraceDraws) { '1' } else { $null }
        $env:PS2_GS_API = $Api.ToLowerInvariant()
        $env:PS2_SCALE = "$Scale"
        $env:CTTR_AF = "$Anisotropy"
        $env:CTTR_ADAPTER = $Adapter
        $env:CTTR_FXAA = [int]$Fxaa.IsPresent
        $env:CTTR_TRACE = [int]$TraceDraws.IsPresent
    } else {
        $env:PS2_GS = $Renderer.ToLowerInvariant()
    }
    if ($VSync -or $NoVSync) { $env:CTTR_VSYNC=[int]$VSync.IsPresent }
    if ($Uncapped -or $Limit60) { $env:CTTR_UNCAPPED=[int]$Uncapped.IsPresent }
    $env:CTTR_GEOMETRY = if ($Fps60) { '1' } else { '0' }
    $options = @('--game-dir', $data)
    if ($disc) { $options += @('--disc', $disc) }
    if ($Frames) {
        $options += @('--frames', $Frames, '--frames-dir', "$data/shots", '--frame-every', $Frames)
    } else {
        $options += '--window'
    }
    # Windows PowerShell treats the runner's informational stderr as errors
    # when merging native output. Check the process exit status for failure.
    if ($SaveSlot) { Get-Command python -ErrorAction Stop | Out-Null }
    $previousAction = $ErrorActionPreference
    try {
        if ($PSVersionTable.PSVersion.Major -lt 7) { $ErrorActionPreference = 'Continue' }
        if ($SaveSlot) {
            & python -B ./tools/saves.py run $SaveSlot.ToLowerInvariant() -- $runner @options 2>&1 | ForEach-Object { "$_" }
        } else {
            & $runner @options 2>&1 | ForEach-Object { "$_" }
        }
    } finally { $ErrorActionPreference = $previousAction }
    if ($LASTEXITCODE) { throw "Runner exited with code $LASTEXITCODE" }
} finally {
    foreach ($name in $settings) { [Environment]::SetEnvironmentVariable($name, $previous[$name]) }
    Pop-Location
}
