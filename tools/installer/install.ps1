# LPDFR installer. Puts LPDFR.asi in the game's mods folder, and the ViceHook.dll that comes with LPDFR when the
# folder has none or an older official one. As ViceHook's docs/SHIPPING.md asks: a ViceHook that is newer, or that
# isn't an official release (another mod's build), is left as it is; an older one replaced is kept in ViceHook-backup.
#   install.bat                      finds or asks for the mods folder
#   install.ps1 -ModsDir <folder>    or names it
param([string]$ModsDir)
$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot
$bundled = '0.36.0' # the ViceHook in ViceHook\ (official, unchanged)

# bin\ViceHook.dll of every official ViceHook release zip, by SHA-256 (from ViceHook's own install.ps1)
$official = @{
    '9b435f17e553fa431327961f1673b3838f9caf12c49714b34029a0fd33cd3ee2' = 'ViceHook.dll 0.1.0'
    'ba0123aa4eeb9c6dc11f0a5864d8af26f2da8e8da6649bec1eae2dd69b02ec80' = 'ViceHook.dll 0.2.0'
    '068737807e3f01cc96bb34fc6aaede4d74f26557ef607dcc5355ce078e39aab8' = 'ViceHook.dll 0.3.0'
    '2e711999c30252f9b89c1d08c594db6b117650cb01f24e6a6bda2b07908edfc9' = 'ViceHook.dll 0.3.1'
    'a3baf57ebe495979ee49126096110a0f1bd1db4a056108f329834700ab0981c3' = 'ViceHook.dll 0.3.2'
    'c6e9af5eed1462cee1ee4cd086648869287497785a5ddd7ceb9e34a8d808770e' = 'ViceHook.dll 0.4.0'
    'd6ac27e0499e0d890aaaa472f610ef471f5fbc3597494dbae69de6dba922e868' = 'ViceHook.dll 0.5.0'
    '6b2a1ce4b299d6d0c012e007afc63cbc9e0bde237807f15c5b7e0c86d772c8f0' = 'ViceHook.dll 0.5.1'
    'd571aabb9c8a4484b10b4f12c00e023dba1fb975e47dbe9b6ac34bfc93e2c284' = 'ViceHook.dll 0.6.0'
    '81adb1532212907b597b9acc150198626749b0fdee0d7ed48809e774a687f86c' = 'ViceHook.dll 0.6.1'
    '09a195f4ca558cf93ac284f2efb161a5bd6958c11a4fde89c2e689f049151541' = 'ViceHook.dll 0.9.0'
    'c9ae4e5ced8bfedee8fc0d67368f4afb9c897617d7a53eb7aa0c94e45fbcf7ea' = 'ViceHook.dll 0.9.1'
    'cff9d6d2a8a3e9999db6e93fe8c7d5f8e27f4dbb9f1ccacd666eaac42fa960bf' = 'ViceHook.dll 0.10.0'
    '12ac223233cce38eee97a0dc7c6c48bf5e71544c02b370b1b7abf786e55c2e32' = 'ViceHook.dll 0.10.1'
    'c586a3315f80a2dfc5789ca1ea329fdd1f96e6852af6744dad48ea8e5dee64a1' = 'ViceHook.dll 0.11.0'
    '16746888a07ffd1794960957131b22395408c18358c8df1c7836c319b00e7f7d' = 'ViceHook.dll 0.12.0'
    '0b316c85b3cd36aca827510235d914546a1233a048107ab2984a365e3b28b0c3' = 'ViceHook.dll 0.13.0'
    '4bfb5c67614bfe3fec5e1b5da1c352cfd3c5c7eded48dd2e4204508f92c68402' = 'ViceHook.dll 0.13.0'
    'db1dd0e7248a0ffa6cf22029a7b07bd73363ca6309f4d92b6ab5569efecaf8bc' = 'ViceHook.dll 0.14.0'
    '48f5215d116c32734857488be31939f8078da29715a8c74aead255017aeb018b' = 'ViceHook.dll 0.14.2'
    '99c7584c4381bf463f88f0ce6383a20e886876a850101d4ae8f1b9108a49a8ef' = 'ViceHook.dll 0.15.0'
    'ea74e546445708fda0ff6e2e033a631b95e57891275e1d9d680488c04504acde' = 'ViceHook.dll 0.16.0'
    '8d80252a8afabdb74e67cd1a5cebd384278a1b4f42485e7d0d3d976c1b71f404' = 'ViceHook.dll 0.17.0'
    '70a7f0c6e589ae377051515c7a808461e6fd84297f98fac8ba2aca4f19060629' = 'ViceHook.dll 0.18.0'
    '94ca6b73cba2758458484b5ae694b5912fc593fcf9daee14d278188276925c95' = 'ViceHook.dll 0.19.0'
    'f16a03e7bd13735acb4af59456485b8a8000900180034a5053b4ad982c46e681' = 'ViceHook.dll 0.20.0'
    '5dd41587d97260af4be7daf5b0b491b25cae72ca09d2dda0dfa56dc504cd2b17' = 'ViceHook.dll 0.21.0'
    'cd519c078012dac337229508ae917533e37f1762e4fa85199edf04ef9b22cf90' = 'ViceHook.dll 0.21.1'
    '89ef936661d8b86cdb10eff9716e91d8ad9b599ad12d68fa0cccf08dfc2536e9' = 'ViceHook.dll 0.22.0'
    '30ff39265c84a909d1c6bac1f4067eb90e9ae11631fd5b9db6d762da1514224b' = 'ViceHook.dll 0.23.0'
    'bd273938460b5717cbfe666119913b0a3a0713dc3504029b7fa80a3f3e9ef16c' = 'ViceHook.dll 0.24.0'
    '522cc3fda58973da3fcd277a20b66008f09cb92fcc9fe3f63b3e99c3539626e7' = 'ViceHook.dll 0.25.0'
    '7fa334ed8c5074491f20e02967de9ca5b97489c12d2c0473b1195c2a40698596' = 'ViceHook.dll 0.26.0'
    'd4c4d6c1fcb475333e0c69ca615f4578bce6fbd7fb050ddc78d6c392b7152f97' = 'ViceHook.dll 0.27.0'
    'a14609433e11a1ed94643b05dbdca4d6532ffb1a6c8bb3133f79d75ada842acf' = 'ViceHook.dll 0.27.1'
    'da4a5764db08ca018e5f50c747fec3d836994f03fd14404fa42aca9a755d5ad4' = 'ViceHook.dll 0.28.1'
    '46392d8109bb86ebf2135725b2ad0a5aefc13c855d362841b74a8f68cbeb6db0' = 'ViceHook.dll 0.29.2'
    '0b8416fbcf78ddceace2c2ef60ddd261437c609666d1826975e29f41b9caa17c' = 'ViceHook.dll 0.30.0'
    '81faa8379dff5af0fbd7de00aa120a9d9850e8a6c6912f29d3ba2862ac433adc' = 'ViceHook.dll 0.31.0'
    'c2bd4413f96243a32a7fdda116161ba47634e6c64f2e7fb02129cb95c71c1623' = 'ViceHook.dll 0.32.0'
    '5e119d75f41d8a36635056b25cb0cbff9c8e3d8ea0dbd563ce858852ae57df7d' = 'ViceHook.dll 0.33.0'
    '4fc23278bb75732f2dc8d54505fb02d4192cb61f18b0711edace2d9cd7df5868' = 'ViceHook.dll 0.33.2'
    'f5eb35aa9129bcfc2d0f89075ed2a00321270aec248fcb8d2fef77f749b9cbd8' = 'ViceHook.dll 0.34.0'
    '8a23190bd840d741e31838d3c08adbee7949986533a022630ef1b0b9851df192' = 'ViceHook.dll 0.35.0'
    '89f57942e101234732946901a0f1a494d11836335d24a78bf91e06b7d124819a' = 'ViceHook.dll 0.36.0'
}

function Get-Sha256([string]$path) {
    $sha = [Security.Cryptography.SHA256]::Create()
    try { [BitConverter]::ToString($sha.ComputeHash([IO.File]::ReadAllBytes($path))).Replace('-', '').ToLower() }
    finally { $sha.Dispose() }
}

function Find-ModsDir {
    # The zip unpacked inside the mods folder (or next to it), else a folder the player picks.
    foreach ($d in @((Split-Path $here -Parent), $here)) {
        if ($d -and (Test-Path (Join-Path $d 'ViceHook.dll'))) { return $d }
    }
    Add-Type -AssemblyName System.Windows.Forms
    $dlg = New-Object System.Windows.Forms.FolderBrowserDialog
    $dlg.Description = 'Pick the game''s mods folder (where ViceHook.dll and .asi mods go)'
    if ($dlg.ShowDialog() -eq 'OK') { return $dlg.SelectedPath }
    return $null
}

if (-not $ModsDir) { $ModsDir = Find-ModsDir }
if (-not $ModsDir -or -not (Test-Path $ModsDir -PathType Container)) { Write-Host 'No mods folder: nothing installed.'; exit 1 }
Write-Host "Mods folder: $ModsDir"

# LPDFR itself
Copy-Item (Join-Path $here 'mods\LPDFR.asi') (Join-Path $ModsDir 'LPDFR.asi') -Force
Write-Host 'LPDFR.asi installed.'

# The plugins that come with LPDFR (Bodycam), into mods\lpdfr\plugins (turn them off in Settings > Plugins)
$plugins = Join-Path $ModsDir 'lpdfr\plugins'
New-Item -ItemType Directory -Force $plugins | Out-Null
Get-ChildItem (Join-Path $here 'plugins') -Filter *.dll -ErrorAction SilentlyContinue | ForEach-Object {
    Copy-Item $_.FullName (Join-Path $plugins $_.Name) -Force
    Write-Host "Plugin $($_.BaseName) installed."
}
if (Test-Path (Join-Path $ModsDir 'LPDFR.asi.disabled')) {
    Write-Host 'Note: LPDFR.asi.disabled is there too (a copy you turned off before). You can delete it.'
}

# The pictures of the driver license and the plates, into mods\lpdfr\cards
$cards = Join-Path $ModsDir 'lpdfr\cards'
New-Item -ItemType Directory -Force $cards | Out-Null
Copy-Item (Join-Path $here 'mods\lpdfr\cards\*') $cards -Recurse -Force -ErrorAction SilentlyContinue

# The translations that come with LPDFR, into mods\lpdfr\lang. One the player has changed is kept beside the new one, as .old.
$lang = Join-Path $ModsDir 'lpdfr\lang'
Get-ChildItem (Join-Path $here 'mods\lpdfr\lang') -Filter *.tsv -ErrorAction SilentlyContinue | ForEach-Object {
    New-Item -ItemType Directory -Force $lang | Out-Null
    $to = Join-Path $lang $_.Name
    if ((Test-Path $to) -and (Get-Sha256 $to) -ne (Get-Sha256 $_.FullName)) { Copy-Item $to "$to.old" -Force }
    Copy-Item $_.FullName $to -Force
    Write-Host "Translation $($_.BaseName) installed."
}

# ViceHook
$target = Join-Path $ModsDir 'ViceHook.dll'
$put = $false
if (-not (Test-Path $target)) {
    $put = $true
    Write-Host "No ViceHook in the folder: installing ViceHook $bundled."
} else {
    $hash = Get-Sha256 $target
    if ($official.ContainsKey($hash)) {
        $have = ($official[$hash] -split ' ')[1]
        if ([version]$have -lt [version]$bundled) {
            $backup = Join-Path $ModsDir 'ViceHook-backup'
            New-Item -ItemType Directory -Force $backup | Out-Null
            Copy-Item $target (Join-Path $backup "ViceHook-$have.dll") -Force
            $put = $true
            Write-Host "ViceHook $have is older: updating it to $bundled (the old one is in ViceHook-backup)."
        } else {
            Write-Host "ViceHook $have is already there: kept."
        }
    } else {
        Write-Host 'The ViceHook.dll there is not an official ViceHook release (another mod may have put its own build there): kept as it is.'
        Write-Host "LPDFR needs ViceHook $bundled or newer. If LPDFR doesn't start, copy ViceHook\ViceHook.dll from this zip over it."
    }
}
if ($put) {
    Copy-Item (Join-Path $here 'ViceHook\ViceHook.dll') $target -Force
    Copy-Item (Join-Path $here 'ViceHook\LICENSE') (Join-Path $ModsDir 'ViceHook-LICENSE.txt') -Force
    Copy-Item (Join-Path $here 'ViceHook\NOTICE.md') (Join-Path $ModsDir 'ViceHook-NOTICE.md') -Force
}
Write-Host 'Done. Start the game and load story mode: LPDFR starts by itself.'
