# Verify the exact offline dependency, not an arbitrary executable with a similar
# name. PeTools.ps1 is loaded by the caller before invoking this function.
function Get-UICreatorCorpusWorkbench([string]$Installer,[string]$Version,[ValidateSet('x64','x86')][string]$Architecture='x64'){
    if(!$Installer){throw "Supply the matching audited Windows $Architecture Corpus Workbench setup."}
    $Installer=[IO.Path]::GetFullPath($Installer)
    $name="CorpusWorkbench-$Version-windows-$Architecture-setup.exe"
    if([IO.Path]::GetFileName($Installer) -cne $name -or $Installer -match '[\x00-\x1f;"$]'){
        throw "Expected a safe path to $name"
    }
    foreach($path in @($Installer,($Installer+'.sha256'),($Installer+'.manifest.json'))){
        if(!(Test-Path -LiteralPath $path -PathType Leaf)){throw "Missing Corpus Workbench installer or producer sidecar: $path"}
    }
    $null=Get-UICreatorPeInfo $Installer -Required
    $hash=(Get-FileHash -LiteralPath $Installer -Algorithm SHA256).Hash.ToLowerInvariant()
    $bytes=(Get-Item -LiteralPath $Installer).Length
    $checksum=(Get-Content -LiteralPath ($Installer+'.sha256') -Raw).Trim()
    if($checksum -cne "$hash  $name"){throw 'Corpus Workbench checksum or sidecar filename does not match.'}
    $producer=Get-Content -LiteralPath ($Installer+'.manifest.json') -Raw | ConvertFrom-Json
    if($producer.file -cne $name -or $producer.version -cne $Version -or $producer.bytes -ne $bytes -or $producer.sha256 -cne $hash -or $producer.runtimeIdentifier -cne "win-$Architecture"){
        throw 'Corpus Workbench installer does not match its producer manifest/version.'
    }
    return @{file=$name;version=$Version;architecture=$Architecture;runtimeIdentifier="win-$Architecture";bytes=$bytes;sha256=$hash;automaticInstall=$true;path=$Installer}
}
