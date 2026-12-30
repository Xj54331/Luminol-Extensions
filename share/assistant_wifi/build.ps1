#Requires -Version 7.2
# Offline Windows build. The private key and its CurrentUser-protected
# password are outside assistant_wifi/. Never distribute build/android-local.
[CmdletBinding()]
param(
    [string] $Sdk = $env:ANDROID_SDK_ROOT,
    [string] $JavaHome = $env:JAVA_HOME,
    [string] $Tools = '35.0.0',
    [int] $Platform = 36
)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
$src = $PSScriptRoot
$local = [IO.Path]::GetFullPath((Join-Path $src '..\build\android-local'))
$key = Join-Path $local 'assistant_wifi-local.p12'
$sealed = Join-Path $local 'assistant_wifi-local.dpapi'
$work = Join-Path $local ('assistant_wifi-'+[guid]::NewGuid().ToString('N'))
$classes=Join-Path $work 'classes'
$dex=Join-Path $work 'dex'
$platformJar = Join-Path $Sdk "platforms\android-$Platform\android.jar"
$bin = Join-Path $JavaHome 'bin'
$bt = Join-Path $Sdk "build-tools\$Tools"
foreach($item in @($platformJar,"$bt\aapt2.exe","$bt\zipalign.exe","$bt\lib\d8.jar","$bt\lib\apksigner.jar","$bin\javac.exe","$bin\java.exe","$bin\keytool.exe","$bin\jar.exe")){
    if(!(Test-Path -LiteralPath $item -PathType Leaf)){throw "Missing tool $item"}
}
foreach($dir in ($classes,$dex,"$work/gen")){[IO.Directory]::CreateDirectory($dir)|Out-Null}
function Invoke-LocalBuildTool {
    param([string]$Exe,[string[]]$Arguments)
    & $Exe @Arguments
    if($LASTEXITCODE -ne 0){throw "Android build failed at $Exe"}
}
Invoke-LocalBuildTool "$bt/aapt2.exe" @('compile','--dir',"$src/res",'-o',"$work/res.zip")
Invoke-LocalBuildTool "$bt/aapt2.exe" @('link','-I',$platformJar,'--manifest',"$src/AndroidManifest.xml",'-o',"$work/base.apk",'--java',"$work/gen","$work/res.zip")
$sources = @('MainActivity','Wireless','WifiTile','Format') |
    ForEach-Object { (Resolve-Path -LiteralPath "$src/src/cn/lumishare/assist/$_.java").Path }
$sources += "$work/gen/cn/lumishare/assist/R.java"
Invoke-LocalBuildTool "$bin/javac.exe" (@('--release','8','-Xlint:-options','-encoding','UTF-8','-g:none','-cp',$platformJar,'-d',$classes)+$sources)
Invoke-LocalBuildTool "$bin/jar.exe" @('cf',"$work/classes.jar",'-C',$classes,'.')
Invoke-LocalBuildTool "$bin/java.exe" @('-cp',"$bt/lib/d8.jar",'com.android.tools.r8.D8','--release','--lib',$platformJar,'--min-api','30','--output',$dex,"$work/classes.jar")
$apk=[IO.Compression.ZipFile]::Open("$work/base.apk",[IO.Compression.ZipArchiveMode]::Update)
try {
    [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($apk,"$dex/classes.dex",'classes.dex',[IO.Compression.CompressionLevel]::Optimal)|Out-Null
} finally { $apk.Dispose() }
Invoke-LocalBuildTool "$bt/zipalign.exe" @('-p','4',"$work/base.apk","$work/aligned.apk")
$scope=[Security.Cryptography.DataProtectionScope]::CurrentUser
$oldPassword=[Environment]::GetEnvironmentVariable('LUMISHARE_LOCAL_ASSIST_PW')
try {
    if(Test-Path -LiteralPath $key) {
        $bytes=[Security.Cryptography.ProtectedData]::Unprotect([IO.File]::ReadAllBytes($sealed),$null,$scope)
    } else {
        if(Test-Path -LiteralPath $sealed){throw 'Missing original signing key. Restore it before rebuilding.'}
        $bytes=[Security.Cryptography.RandomNumberGenerator]::GetBytes(32)
    }
    $env:LUMISHARE_LOCAL_ASSIST_PW=[Convert]::ToHexString($bytes)
    if(!(Test-Path -LiteralPath $key)){
        Invoke-LocalBuildTool "$bin/keytool.exe" @('-genkeypair','-storetype','PKCS12','-keystore',$key,'-storepass:env','LUMISHARE_LOCAL_ASSIST_PW','-keypass:env','LUMISHARE_LOCAL_ASSIST_PW','-alias','assist','-keyalg','RSA','-keysize','3072','-validity','10000','-dname','CN=LumiShare Assist Local','-noprompt')
        [IO.File]::WriteAllBytes($sealed,[Security.Cryptography.ProtectedData]::Protect($bytes,$null,$scope))
    }
    $out=Join-Path $work 'S5-Share-Assistant-0.7.2.apk'
    Invoke-LocalBuildTool "$bin/java.exe" @('-jar',"$bt/lib/apksigner.jar",'sign','--ks',$key,'--ks-key-alias','assist','--ks-pass','env:LUMISHARE_LOCAL_ASSIST_PW','--v4-signing-enabled','false','--out',$out,"$work/aligned.apk")
} finally {
    if(Test-Path variable:bytes){[array]::Clear($bytes,0,$bytes.Length)}
    [Environment]::SetEnvironmentVariable('LUMISHARE_LOCAL_ASSIST_PW',$oldPassword)
}
Invoke-LocalBuildTool "$bin/java.exe" @('-jar',"$bt/lib/apksigner.jar",'verify','--verbose','--print-certs',$out)
Invoke-LocalBuildTool "$bt/zipalign.exe" @('-c','4',$out)
$info=& "$bt/aapt2.exe" dump badging $out
if($LASTEXITCODE -ne 0 -or !($info -match "package: name='cn.lumishare.assist'") -or !($info -match "launchable-activity: name='cn.lumishare.assist.MainActivity'")){
    throw 'Missing launcher or incorrect Android package'
}
$info | Where-Object {$_ -match '^(package:|sdkVersion:|targetSdkVersion:|launchable-activity:)'}
$dest=Join-Path $local 'S5-Share-Assistant-0.7.2.apk'
[IO.File]::Copy($out,$dest,$true)
$hash=(Get-FileHash -LiteralPath $out -Algorithm SHA256).Hash
if((Get-FileHash -LiteralPath $dest -Algorithm SHA256).Hash -ne $hash){throw 'APK copy mismatch'}
"PASS $dest $hash"
