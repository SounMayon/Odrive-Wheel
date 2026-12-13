$ErrorActionPreference = 'Stop'

$pluginDll = Join-Path $PSScriptRoot '..\tools\simhub-plugin\bin\Release\net48\OdriveWheel.SimHubPlugin.dll'
if (-not (Test-Path -LiteralPath $pluginDll)) {
    throw "Build the SimHub plugin in Release before running this smoke test: $pluginDll"
}

$assembly = [System.Reflection.Assembly]::LoadFrom((Resolve-Path -LiteralPath $pluginDll).Path)
$snapshotType = $assembly.GetType('OdriveWheel.SimHubPlugin.OdriveTelemetrySnapshot', $true)
$snapshot = [Activator]::CreateInstance($snapshotType)

# Firmware HEF bits occupy HID report bits 8..31. Confirm the snapshot keeps
# the 64-bit mask through the HID reader and maps it to Button09..Button32.
$buttons = [Convert]::ToUInt64('FFFFFF00', 16)
$report = [byte[]]::new(50)
$report[0] = 1
[Buffer]::BlockCopy([BitConverter]::GetBytes($buttons), 0, $report, 1, 8)
$report[33] = 8
[Buffer]::BlockCopy([BitConverter]::GetBytes([uint32]1), 0, $report, 34, 4)

# Build the reader's simple providers as delegates so the test exercises the
# production HID byte parser without opening a device or SimHub UI.
$settingsType = $assembly.GetType('OdriveWheel.SimHubPlugin.OdrivePluginSettings', $true)
$funcDefinition = [Type]::GetType('System.Func`1')
$settingsFuncType = $funcDefinition.MakeGenericType($settingsType)
$settingsBlock = { [Activator]::CreateInstance($settingsType) }.GetNewClosure()
$settingsFactory = [System.Management.Automation.LanguagePrimitives]::ConvertTo($settingsBlock, $settingsFuncType)
$doubleFuncType = $funcDefinition.MakeGenericType([double])
$doubleBlock = { [double]450 }.GetNewClosure()
$doubleFactory = [System.Management.Automation.LanguagePrimitives]::ConvertTo($doubleBlock, $doubleFuncType)
$actionDefinition = [Type]::GetType('System.Action`1')
$logActionType = $actionDefinition.MakeGenericType([string])
$logBlock = { param([string]$message) }.GetNewClosure()
$logAction = [System.Management.Automation.LanguagePrimitives]::ConvertTo($logBlock, $logActionType)

$readerType = $assembly.GetType('OdriveWheel.SimHubPlugin.OdriveHidReader', $true)
$reader = [Activator]::CreateInstance($readerType, [object[]]@(
    $snapshot, $settingsFactory, $doubleFactory, $doubleFactory,
    $doubleFactory, $doubleFactory, $logAction
))
$parse = $readerType.GetMethod('ParseAndPublish', [Reflection.BindingFlags]'Instance, NonPublic')
$parse.Invoke($reader, [object[]]@($report, $report.Length)) | Out-Null

if ([uint64]$snapshot.ButtonsBitmask -ne $buttons) {
    throw ('ButtonsBitmask mismatch: expected 0x{0:X16}, got 0x{1:X16}' -f $buttons, $snapshot.ButtonsBitmask)
}
for ($index = 0; $index -lt 64; $index++) {
    $expected = $index -ge 8 -and $index -le 31
    if ([bool]$snapshot.GetButton($index) -ne $expected) {
        throw "Button index $index did not match the HEF HID mask"
    }
}
if ($snapshot.GetButton(-1) -or $snapshot.GetButton(64)) {
    throw 'Out-of-range button indexes must be false'
}
if (-not $snapshot.Connected -or -not $snapshot.AnyError -or $snapshot.AxisState -ne 8) {
    throw 'HID telemetry snapshot did not retain the report status fields'
}

$decoder = $assembly.GetType('OdriveWheel.SimHubPlugin.OdriveErrorDecoder', $true)
$decodedState = $decoder.GetMethod('DecodeAxisState').Invoke($null, @([int]8))
if ($decodedState -notmatch 'CLOSED_LOOP_CONTROL') {
    throw "Axis-state decoder mismatch: $decodedState"
}

$snapshot.MarkDisconnected()
if ($snapshot.Connected -or $snapshot.ReportRateHz -ne 0) {
    throw 'Disconnected state was not published correctly'
}

Write-Output 'PASS: SimHub HID byte parser, HEF button mask, Button01-Button32 indexing, telemetry snapshot and status decoding'
