$ErrorActionPreference = "Stop"

function Get-UniqueNonAsciiCharacters {
    param([string]$Text)

    $seen = @{}
    $characters = [System.Collections.Generic.List[string]]::new()

    foreach ($character in $Text.ToCharArray()) {
        $value = [int]$character
        if ($value -le 127 -or [char]::IsWhiteSpace($character)) {
            continue
        }

        $key = $character.ToString()
        if (-not $seen.ContainsKey($key)) {
            $seen[$key] = $true
            $characters.Add($key)
        }
    }

    return -join $characters
}

function Write-FontHeader {
    param(
        [string]$Path,
        [int[]]$Sizes
    )

    $declarations = $Sizes | ForEach-Object { "LV_FONT_DECLARE(app_font_$_);" }
    $content = @(
        "#ifndef APP_FONT_H"
        "#define APP_FONT_H"
        ""
        "#include `"lvgl.h`""
        ""
        $declarations
        ""
        "#endif"
        ""
    )
    Set-Content -LiteralPath $Path -Value $content -Encoding utf8
}

function Write-FontSourcesCMake {
    param(
        [string]$Path,
        [int[]]$Sizes
    )

    $sources = $Sizes | ForEach-Object { "    `"font/app-font-$_.c`"" }
    $content = @(
        "set(APP_FONT_SRCS"
        $sources
        ")"
        ""
    )
    Set-Content -LiteralPath $Path -Value $content -Encoding utf8
}

function Invoke-FontGeneration {
    param([int[]]$Sizes)

    $fontDirectory = $PSScriptRoot
    $projectRoot = Resolve-Path (Join-Path $fontDirectory "../../..")
    $translationsPath = Join-Path $fontDirectory "../i18n/translations.csv"
    $sourceFontPath = Join-Path $projectRoot "managed_components/lvgl__lvgl/scripts/built_in_font/SourceHanSansSC-Normal.otf"

    if (-not (Test-Path -LiteralPath $translationsPath)) {
        throw "Translation file not found: $translationsPath"
    }
    if (-not (Test-Path -LiteralPath $sourceFontPath)) {
        throw "Source font not found: $sourceFontPath"
    }
    if (-not (Get-Command npx -ErrorAction SilentlyContinue)) {
        throw "npx was not found. Install Node.js before generating fonts."
    }

    $fontSizes = $Sizes | Sort-Object -Unique
    if ($fontSizes.Count -eq 0 -or ($fontSizes | Where-Object { $_ -le 0 })) {
        throw "FontSizes must contain positive pixel sizes."
    }

    $translationRows = @(Import-Csv -LiteralPath $translationsPath -Encoding utf8)
    if ($translationRows.Count -eq 0) {
        throw "No translations found in $translationsPath"
    }

    $characters = Get-UniqueNonAsciiCharacters ($translationRows.zh_cn -join [Environment]::NewLine)
    # These labels are defined directly in the GPS UI, so include their glyphs too.
    $extraCharacters = [string]::Concat([char]0x5317, [char]0x4eac, [char]0x65f6, [char]0x95f4, [char]0x5e74, [char]0x6708, [char]0x65e5, [char]0x6e29, [char]0x5ea6)
    # Preserve glyphs used outside translations.csv by the existing firmware.
    $characters = Get-UniqueNonAsciiCharacters ($characters + $extraCharacters + "误驶错条辆弃束结制于退候仅少合再融")
    if ([string]::IsNullOrWhiteSpace($characters)) {
        throw "No non-ASCII characters found in the zh_cn column of $translationsPath"
    }

    Get-ChildItem -LiteralPath $fontDirectory -Filter "app-font-*.c" | ForEach-Object {
        if ($_.BaseName -match "^app-font-(\d+)$" -and [int]$Matches[1] -notin $fontSizes) {
            Remove-Item -LiteralPath $_.FullName
        }
    }

    foreach ($size in $fontSizes) {
        $outputPath = Join-Path $fontDirectory "app-font-$size.c"
        Write-Host "Generating app_font_$size ..."
        $glyphs = @('-r', '0x20-0x7f', '--symbols', $characters)
        if ($size -eq 22) {
            # OBD titles are LVGL text, independent of the external asset partition.
            $obd = "时钟水温电压油耗行驶间里程车辆码空燃比加速测试刹涡轮有效故障超报警低转点击查看增"
            $glyphs = @('-r', '0x20-0x7f', '--symbols', (Get-UniqueNonAsciiCharacters ($characters + $obd)))
        }
        if ($size -eq 18) {
            # Only the creator credit uses this size.
            $credit = $translationRows | Where-Object { $_.id -eq 'BRAND_CREATOR' }
            $glyphs = @('--symbols', ($credit.zh_cn + $credit.en))
        }
        & npx --yes lv_font_conv `
            --size $size `
            --bpp 4 `
            --format lvgl `
            --lv-include lvgl.h `
            --font $sourceFontPath `
            @glyphs `
            --no-compress `
            --no-prefilter `
            --force-fast-kern-format `
            --lv-font-name "app_font_$size" `
            -o $outputPath

        if ($LASTEXITCODE -ne 0) {
            throw "lv_font_conv failed while generating app_font_$size"
        }
    }

    Write-FontHeader -Path (Join-Path $fontDirectory "app-font.h") -Sizes $fontSizes
    Write-FontSourcesCMake -Path (Join-Path $fontDirectory "app-font-sources.cmake") -Sizes $fontSizes
    Write-Host "Generated font sizes from translations.csv: $($fontSizes -join ', ') px"
}

# Edit this list to generate the required LVGL font pixel sizes.
$FontSizes = @(18, 22, 28)
Invoke-FontGeneration -Sizes $FontSizes
