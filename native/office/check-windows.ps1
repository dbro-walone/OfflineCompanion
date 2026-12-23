$OutputDirectory = "$PSScriptRoot/bin/Release/net48"
$ErrorActionPreference = 'Stop'
dotnet build "$PSScriptRoot/Wangzai.Office.csproj" -c Release --nologo
if ($LASTEXITCODE -ne 0) { throw 'Office host build failed' }
$office = (Resolve-Path $OutputDirectory).Path
function Invoke-OfficeCheck([string]$Argument) {
    $app = Start-Process -FilePath "$office/Wangzai.Office.exe" -ArgumentList $Argument -PassThru -NoNewWindow
    try {
        if (!$app.WaitForExit(60000)) { $app.Kill(); throw "Timeout $Argument" }
        if ($app.ExitCode -ne 0) { throw "Failed $Argument (exit $($app.ExitCode))" }
        Write-Host "PASS Office $Argument"
    } finally { $app.Dispose() }
}
try { Invoke-OfficeCheck '--self-test' }
finally { Invoke-OfficeCheck '--ui-test' }
# Preserve dependency notices alongside the redistributable DLLs.
$nuget=(Get-Content "$PSScriptRoot/obj/project.assets.json" -Raw | ConvertFrom-Json)
$packages=$nuget.packageFolders.PSObject.Properties.Name | Select-Object -First 1
foreach ($lib in $nuget.libraries.PSObject.Properties) {
    if ($lib.Name -notmatch '^(Newtonsoft.Json|Microsoft.Web.WebView2)/') { continue }
    $path=Join-Path $packages $lib.Value.path
    $tag=$lib.Name.Replace('/','-')
    Get-ChildItem -LiteralPath $path -File | Where-Object Name -Match '(?i)license|notice' | ForEach-Object {
        Copy-Item $_.FullName (Join-Path $office "$tag-$($_.Name)")
    }
}
