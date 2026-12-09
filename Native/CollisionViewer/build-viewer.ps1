param([string]$Compiler = $env:LABPLUS_CXX, [switch]$RunTests)
$ErrorActionPreference = 'Stop'
$nativeDirectory = $PSScriptRoot
if (!$Compiler) {
    $command = Get-Command clang++ -ErrorAction SilentlyContinue
    if ($command) { $Compiler = $command.Source }
}
if (!$Compiler -or !(Test-Path -LiteralPath $Compiler)) { throw 'Provide the LLVM-MinGW clang++.exe path with -Compiler, or use build-viewer.cmd with MSVC.' }
$headers = Join-Path $nativeDirectory '..\..\third_party\Vulkan-Headers\include'
$output = Join-Path $nativeDirectory 'bin'
New-Item -ItemType Directory -Path $output -Force | Out-Null
$flags = @('-std=c++17', '-fms-extensions', '-D_WIN32_WINNT=0x0A00', '-DNTDDI_VERSION=0x0A000000', '-O2', '-static', "-I$headers")
$hookBuild = Join-Path $nativeDirectory 'build/minhook'
New-Item -ItemType Directory -Path $hookBuild -Force | Out-Null
$hookObjects = @()
foreach ($hookSource in @('buffer.c', 'hook.c', 'trampoline.c', 'hde/hde64.c')) {
    $hookObject = Join-Path $hookBuild (([IO.Path]::GetFileNameWithoutExtension($hookSource)) + '.o')
    & $Compiler -x c -std=c11 -O2 -c (Join-Path $nativeDirectory "../../third_party/MinHook/src/$hookSource") -o $hookObject
    if ($LASTEXITCODE -ne 0) { throw "MinHook compilation failed: $hookSource" }
    $hookObjects += $hookObject
}
& $Compiler @flags -shared (Join-Path $nativeDirectory 'src\vulkan_layer.cpp') @hookObjects -o (Join-Path $output 'labplus-layer.dll') -luser32 -lbcrypt
if ($LASTEXITCODE -ne 0) { throw 'Native layer compilation failed.' }
$suites = [ordered]@{
 'app_lifetime_tests.cpp'='AppLifetimeTests';
 'bats_weapon_tests.cpp'='BatsWeaponTests';
 'health_bar_render_tests.cpp'='HealthBarRenderTests';
 'speedrun_tech_tests.cpp'='SpeedrunTechTests';
 'enemy_telemetry_tests.cpp'='EnemyTelemetryTests'; 'game_timer_tests.cpp'='GameTimerTests'; 'invisible_numbers_tests.cpp'='InvisibleNumbersTests';
 'enemy_bar_math_tests.cpp'='EnemyBarMathTests';
 'debug_hud_stack_tests.cpp'='DebugHudStackTests';
 'debug_hud_render_tests.cpp'='DebugHudRenderTests';
 'sync_interaction_tests.cpp'='SyncInteractionTests';
 'sync_target_tests.cpp'='SyncTargetTests';
 'sync_target_model_tests.cpp'='SyncTargetModelTests';
 'reflection_schema_tests.cpp'='ReflectionSchemaTests';
 'ai_freeze_tests.cpp'='AiFreezeTests';
 'encounter_inspector_tests.cpp'='EncounterInspectorTests';
 'encounter_execution_tests.cpp'='EncounterExecutionTests';
 'encounter_execution_hooks_tests.cpp'='EncounterExecutionHooksTests';
 'encounter_execution_enums_tests.cpp'='EncounterExecutionEnumsTests';
 'encounter_highlight_tests.cpp'='EncounterHighlightTests';
 'sync_target_reader_tests.cpp'='SyncTargetReaderTests';
 'sync_target_guidance_tests.cpp'='SyncTargetGuidanceTests';
 'sync_target_presentation_tests.cpp'='SyncTargetPresentationTests';
 'performance_tests.cpp'='PerformanceTests';
 'spatial_index_tests.cpp'='SpatialIndexTests';
 'view_geometry_tests.cpp'='ViewGeometryTests';
 'volume_outline_geometry_tests.cpp'='VolumeOutlineGeometryTests';
 'volume_history_tests.cpp'='VolumeHistoryTests';
 'game_timer_math_tests.cpp'='GameTimerMathTests';
 'projectile_trim_tests.cpp'='ProjectileTrimTests';
 'appearance_tests.cpp'='AppearanceTests'; 'practice_live_tests.cpp'='PracticeLiveTests'; 'viewer_behavior_tests.cpp'='ViewerBehaviorTests';
 'viewer_settings_parser_tests.cpp'='ViewerSettingsParserTests';
 'depth_tracker_tests.cpp'='DepthTrackerTests'; 'inspector_tests.cpp'='InspectorTests';
 'research_tests.cpp'='ResearchTests'; 'movement_tests.cpp'='MovementTests';
 'level_state_tests.cpp'='LevelStateTests'; 'encounter_tests.cpp'='EncounterTests';
 'entity_graph_tests.cpp'='EntityGraphTests'; 'labplus_cvar_tests.cpp'='LabCvarTests';
 'lighting_fix_tests.cpp'='LightingFixTests'; 'layer_loader_probe.cpp'='LayerLoaderProbe';
 'patch_port_tests.cpp'='RetailPatchPortProbe'; 'retail_profile_probe.cpp'='RetailProfileProbe'; 'vulkan_smoke.cpp'='VulkanSmoke'
}
foreach ($entry in $suites.GetEnumerator()) {
    $source = Join-Path $nativeDirectory "tests\$($entry.Key)"
    $target = Join-Path $output "$($entry.Value).exe"
    $entryFlags = @()
    if ((Get-Content -LiteralPath $source -Raw) -match '\bwmain\s*\(') { $entryFlags += '-municode' }
    Write-Output "Building $($entry.Value)"
    & $Compiler @flags @entryFlags $source @hookObjects -o $target -luser32 -lbcrypt
    if ($LASTEXITCODE -ne 0) { throw "Compilation failed: $($entry.Value)" }
    if ($RunTests -and $entry.Value.EndsWith('Tests')) {
        Push-Location (Join-Path $nativeDirectory '..\..')
        try {
            & $target
            if ($LASTEXITCODE -ne 0) { throw "Test failed: $($entry.Value)" }
        } finally { Pop-Location }
    }
}
Write-Output 'LAB Plus native build completed.'
