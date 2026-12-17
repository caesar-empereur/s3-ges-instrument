param(
    [switch]$GenerateFonts
)

$ErrorActionPreference = "Stop"

function Escape-CString {
    param([string]$Text)
    return $Text.Replace("\", "\\").Replace('"', '\"').Replace("`r", "\r").Replace("`n", "\n")
}

$directory = $PSScriptRoot
$rows = @(Import-Csv -LiteralPath (Join-Path $directory "translations.csv") -Encoding utf8)
if ($rows.Count -eq 0) {
    throw "translations.csv contains no translations."
}

$languages = @("zh_cn", "en")
$ids = @{}
foreach ($row in $rows) {
    if ([string]::IsNullOrWhiteSpace($row.id) -or $row.id -notmatch '^[A-Z][A-Z0-9_]*$') {
        throw "Invalid translation id: '$($row.id)'"
    }
    if ($ids.ContainsKey($row.id)) {
        throw "Duplicate translation id: '$($row.id)'"
    }
    $ids[$row.id] = $true
    foreach ($language in $languages) {
        if ([string]::IsNullOrWhiteSpace($row.$language)) {
            throw "Missing '$language' translation for '$($row.id)'"
        }
    }
}

$header = [System.Collections.Generic.List[string]]::new()
$header.Add("/* 此文件由 generate-i18n.ps1 自动生成，请勿手动修改。 */")
$header.Add("#ifndef I18N_GENERATED_H")
$header.Add("#define I18N_GENERATED_H")
$header.Add("")
$header.Add("typedef enum {")
for ($index = 0; $index -lt $rows.Count; $index++) {
    $suffix = if ($index -eq 0) { " = 0," } else { "," }
    $header.Add("    I18N_$($rows[$index].id)$suffix")
}
$header.Add("    I18N_TEXT_COUNT")
$header.Add("} i18n_text_id_t;")
$header.Add("")
$header.Add("extern const char * const i18n_translations[][I18N_TEXT_COUNT];")
$header.Add("")
$header.Add("#endif")
$header.Add("")
Set-Content -LiteralPath (Join-Path $directory "i18n-generated.h") -Value $header -Encoding utf8

$source = [System.Collections.Generic.List[string]]::new()
$source.Add("/* 此文件由 generate-i18n.ps1 自动生成，请勿手动修改。 */")
$source.Add('#include "i18n-generated.h"')
$source.Add("")
$source.Add("const char * const i18n_translations[][I18N_TEXT_COUNT] = {")
foreach ($language in $languages) {
    $source.Add("    {")
    foreach ($row in $rows) {
        $source.Add("        [I18N_$($row.id)] = `"$(Escape-CString $row.$language)`",")
    }
    $source.Add("    },")
}
$source.Add("};")
$source.Add("")
Set-Content -LiteralPath (Join-Path $directory "i18n-generated.c") -Value $source -Encoding utf8

if ($GenerateFonts) {
    & (Join-Path $directory "../font/generate-fonts.ps1")
}

Write-Host "Generated $($rows.Count) translation IDs from translations.csv"
