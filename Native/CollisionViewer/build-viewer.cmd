@echo off
setlocal
cd /d "%~dp0"
where cl >nul 2>&1
if not errorlevel 1 goto compiler_ready
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
  echo Visual Studio Installer was not found. Install Visual Studio with the C++ desktop workload.
  exit /b 1
)
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -find VC\Auxiliary\Build\vcvars64.bat`) do set "VCVARS=%%i"
if not defined VCVARS (
  echo Visual Studio C++ build tools were not found.
  exit /b 1
)
call "%VCVARS%" >nul
if errorlevel 1 exit /b 1
:compiler_ready
set "VULKAN_HEADERS=..\..\third_party\Vulkan-Headers\include"
if not exist "%VULKAN_HEADERS%\vulkan\vulkan.h" (
  echo Vulkan-Headers must be available in the repository at third_party\Vulkan-Headers.
  exit /b 1
)
if not exist build mkdir build
if not exist bin mkdir bin
if not exist build\minhook mkdir build\minhook
cl /nologo /W3 /O2 /MD /TC /c ..\..\third_party\MinHook\src\buffer.c ..\..\third_party\MinHook\src\hook.c ..\..\third_party\MinHook\src\trampoline.c ..\..\third_party\MinHook\src\hde\hde64.c /Fo:build\minhook\
if errorlevel 1 exit /b %errorlevel%
lib /nologo /OUT:build\minhook.lib build\minhook\buffer.obj build\minhook\hook.obj build\minhook\trampoline.obj build\minhook\hde64.obj
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD /LD /I"%VULKAN_HEADERS%" src\vulkan_layer.cpp /Fo:build\vulkan_layer.obj /Fe:bin\labplus-layer.dll user32.lib build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD /I"%VULKAN_HEADERS%" tests\app_lifetime_tests.cpp /Fo:build\app_lifetime_tests.obj /Fe:bin\AppLifetimeTests.exe user32.lib build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD /I"%VULKAN_HEADERS%" tests\bats_weapon_tests.cpp /Fo:build\bats_weapon_tests.obj /Fe:bin\BatsWeaponTests.exe user32.lib build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD /I"%VULKAN_HEADERS%" tests\practice_live_tests.cpp /Fo:build\practice_live_tests.obj /Fe:bin\PracticeLiveTests.exe user32.lib build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD /I"%VULKAN_HEADERS%" tests\viewer_behavior_tests.cpp /Fo:build\viewer_behavior_tests.obj /Fe:bin\ViewerBehaviorTests.exe user32.lib build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD /I"%VULKAN_HEADERS%" tests\depth_tracker_tests.cpp /Fo:build\depth_tracker_tests.obj /Fe:bin\DepthTrackerTests.exe user32.lib build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD /I"%VULKAN_HEADERS%" tests\inspector_tests.cpp /Fo:build\inspector_tests.obj /Fe:bin\InspectorTests.exe user32.lib build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD /I"%VULKAN_HEADERS%" tests\research_tests.cpp /Fo:build\research_tests.obj /Fe:bin\ResearchTests.exe user32.lib build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD /I"%VULKAN_HEADERS%" tests\movement_tests.cpp /Fo:build\movement_tests.obj /Fe:bin\MovementTests.exe user32.lib build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD /I"%VULKAN_HEADERS%" tests\level_state_tests.cpp /Fo:build\level_state_tests.obj /Fe:bin\LevelStateTests.exe user32.lib build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD /I"%VULKAN_HEADERS%" tests\encounter_tests.cpp /Fo:build\encounter_tests.obj /Fe:bin\EncounterTests.exe user32.lib build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD /I"%VULKAN_HEADERS%" tests\entity_graph_tests.cpp /Fo:build\entity_graph_tests.obj /Fe:bin\EntityGraphTests.exe user32.lib build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD /I"%VULKAN_HEADERS%" tests\labplus_cvar_tests.cpp /Fo:build\labplus_cvar_tests.obj /Fe:bin\LabCvarTests.exe user32.lib build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD /I"%VULKAN_HEADERS%" tests\lighting_fix_tests.cpp /Fo:build\lighting_fix_tests.obj /Fe:bin\LightingFixTests.exe user32.lib build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD /I"%VULKAN_HEADERS%" tests\layer_loader_probe.cpp /Fo:build\layer_loader_probe.obj /Fe:bin\LayerLoaderProbe.exe build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD /I"%VULKAN_HEADERS%" tests\retail_profile_probe.cpp /Fo:build\retail_profile_probe.obj /Fe:bin\RetailProfileProbe.exe user32.lib build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD /I"%VULKAN_HEADERS%" tests\cvar_catalog_live_probe.cpp /Fo:build\cvar_catalog_live_probe.obj /Fe:bin\CvarCatalogLiveProbe.exe user32.lib build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD /I"%VULKAN_HEADERS%" tests\vulkan_smoke.cpp /Fo:build\vulkan_smoke.obj /Fe:bin\VulkanSmoke.exe user32.lib build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD /I"%VULKAN_HEADERS%" tests\appearance_tests.cpp /Fo:build\appearance_tests.obj /Fe:bin\AppearanceTests.exe user32.lib build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD tests\viewer_settings_parser_tests.cpp /Fo:build\viewer_settings_parser_tests.obj /Fe:bin\ViewerSettingsParserTests.exe build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD /I"%VULKAN_HEADERS%" tests\performance_tests.cpp /Fo:build\performance_tests.obj /Fe:bin\PerformanceTests.exe user32.lib build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD tests\spatial_index_tests.cpp /Fo:build\spatial_index_tests.obj /Fe:bin\SpatialIndexTests.exe build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD tests\view_geometry_tests.cpp /Fo:build\view_geometry_tests.obj /Fe:bin\ViewGeometryTests.exe build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD tests\volume_outline_geometry_tests.cpp /Fo:build\volume_outline_geometry_tests.obj /Fe:bin\VolumeOutlineGeometryTests.exe build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD tests\volume_history_tests.cpp /Fo:build\volume_history_tests.obj /Fe:bin\VolumeHistoryTests.exe build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD tests\game_timer_math_tests.cpp /Fo:build\game_timer_math_tests.obj /Fe:bin\GameTimerMathTests.exe build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD /I"%VULKAN_HEADERS%" tests\projectile_trim_tests.cpp /Fo:build\projectile_trim_tests.obj /Fe:bin\ProjectileTrimTests.exe user32.lib build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD /I"%VULKAN_HEADERS%" tests\debug_hud_stack_tests.cpp /Fo:build\debug_hud_stack_tests.obj /Fe:bin\DebugHudStackTests.exe user32.lib build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD /I"%VULKAN_HEADERS%" tests\enemy_telemetry_tests.cpp /Fo:build\enemy_telemetry_tests.obj /Fe:bin\EnemyTelemetryTests.exe user32.lib build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD tests\enemy_bar_math_tests.cpp /Fo:build\enemy_bar_math_tests.obj /Fe:bin\EnemyBarMathTests.exe build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD /I"%VULKAN_HEADERS%" tests\game_timer_tests.cpp /Fo:build\game_timer_tests.obj /Fe:bin\GameTimerTests.exe user32.lib build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD /I"%VULKAN_HEADERS%" tests\invisible_numbers_tests.cpp /Fo:build\invisible_numbers_tests.obj /Fe:bin\InvisibleNumbersTests.exe user32.lib build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD /I"%VULKAN_HEADERS%" tests\speedrun_tech_tests.cpp /Fo:build\speedrun_tech_tests.obj /Fe:bin\SpeedrunTechTests.exe user32.lib build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD /I"%VULKAN_HEADERS%" tests\health_bar_render_tests.cpp /Fo:build\health_bar_render_tests.obj /Fe:bin\HealthBarRenderTests.exe user32.lib build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD /I"%VULKAN_HEADERS%" tests\debug_hud_render_tests.cpp /Fo:build\debug_hud_render_tests.obj /Fe:bin\DebugHudRenderTests.exe user32.lib build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD /I"%VULKAN_HEADERS%" tests\sync_interaction_tests.cpp /Fo:build\sync_interaction_tests.obj /Fe:bin\SyncInteractionTests.exe user32.lib build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD tests\ai_freeze_tests.cpp /Fo:build\ai_freeze_tests.obj /Fe:bin\AiFreezeTests.exe build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD tests\encounter_execution_tests.cpp /Fo:build\encounter_execution_tests.obj /Fe:bin\EncounterExecutionTests.exe build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD tests\encounter_execution_hooks_tests.cpp /Fo:build\encounter_execution_hooks_tests.obj /Fe:bin\EncounterExecutionHooksTests.exe build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD tests\encounter_execution_enums_tests.cpp /Fo:build\encounter_execution_enums_tests.obj /Fe:bin\EncounterExecutionEnumsTests.exe build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD tests\encounter_highlight_tests.cpp /Fo:build\encounter_highlight_tests.obj /Fe:bin\EncounterHighlightTests.exe build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD tests\encounter_inspector_tests.cpp /Fo:build\encounter_inspector_tests.obj /Fe:bin\EncounterInspectorTests.exe build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD tests\reflection_schema_tests.cpp /Fo:build\reflection_schema_tests.obj /Fe:bin\ReflectionSchemaTests.exe build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD tests\sync_target_presentation_tests.cpp /Fo:build\sync_target_presentation_tests.obj /Fe:bin\SyncTargetPresentationTests.exe build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD tests\sync_target_guidance_tests.cpp /Fo:build\sync_target_guidance_tests.obj /Fe:bin\SyncTargetGuidanceTests.exe build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD tests\sync_target_reader_tests.cpp /Fo:build\sync_target_reader_tests.obj /Fe:bin\SyncTargetReaderTests.exe build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD tests\sync_target_model_tests.cpp /Fo:build\sync_target_model_tests.obj /Fe:bin\SyncTargetModelTests.exe build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD /I"%VULKAN_HEADERS%" tests\sync_target_tests.cpp /Fo:build\sync_target_tests.obj /Fe:bin\SyncTargetTests.exe user32.lib build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
if errorlevel 1 exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /O2 /EHsc /MD /I"%VULKAN_HEADERS%" tests\patch_port_tests.cpp /Fo:build\patch_port_tests.obj /Fe:bin\RetailPatchPortProbe.exe user32.lib build\minhook.lib /link /INCREMENTAL:NO
if errorlevel 1 exit /b %errorlevel%
exit /b %errorlevel%
