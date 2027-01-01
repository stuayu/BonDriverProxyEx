# BonDriverProxyEx の ini を、コメント・空行・知らない項目・文字コードを保ったまま編集する。
# Settings.ps1 と Test-Settings.ps1 から読み込む。Windows PowerShell 5.1 と pwsh の両方で動くこと。

Set-StrictMode -Version 2

# サーバー (Windows の ini API) が読む文字コード
function Get-AnsiEncoding {
    try { [Text.Encoding]::RegisterProvider([Text.CodePagesEncodingProvider]::Instance) } catch { }
    [Text.Encoding]::GetEncoding([Globalization.CultureInfo]::CurrentCulture.TextInfo.ANSICodePage)
}

function ConvertFrom-IniText([string]$Text) {
    $newline = if ($Text.Contains("`r`n") -or -not $Text.Contains("`n")) { "`r`n" } else { "`n" }
    $lines = New-Object 'System.Collections.Generic.List[string]'
    foreach ($l in ($Text -split "`r?`n")) { $lines.Add($l) }
    # 末尾の改行は保存時に付け直す
    if ($lines.Count -gt 0 -and $lines[$lines.Count - 1] -eq '') { $lines.RemoveAt($lines.Count - 1) }
    [pscustomobject]@{ Lines = $lines; Newline = $newline; Encoding = (Get-AnsiEncoding); Note = '' }
}

function Read-IniDocument([string]$Path) {
    $bytes = [IO.File]::ReadAllBytes($Path)
    $ansi = Get-AnsiEncoding
    $encoding = $ansi
    $skip = 0
    $note = ''
    if ($bytes.Length -ge 3 -and $bytes[0] -eq 0xEF -and $bytes[1] -eq 0xBB -and $bytes[2] -eq 0xBF) {
        # サーバーは BOM 付き UTF-8 の先頭行を読めないので、保存するときに直す
        $skip = 3
        $decoder = New-Object Text.UTF8Encoding $false
        $note = '文字コードが BOM 付き UTF-8 です。保存すると ANSI (Shift_JIS) になります。'
    } elseif ($bytes.Length -ge 2 -and $bytes[0] -eq 0xFF -and $bytes[1] -eq 0xFE) {
        $skip = 2
        $decoder = [Text.Encoding]::Unicode
        $encoding = [Text.Encoding]::Unicode
    } else {
        $decoder = $ansi
        if (@($bytes | Where-Object { $_ -ge 0x80 }).Count -gt 0) {
            # BOM のない UTF-8 (Linux で編集した ini など) は、そのまま UTF-8 で保存する
            try {
                $strict = New-Object Text.UTF8Encoding $false, $true
                [void]$strict.GetString($bytes)
                $decoder = New-Object Text.UTF8Encoding $false
                $encoding = $decoder
            } catch { }
        }
    }
    $doc = ConvertFrom-IniText ($decoder.GetString($bytes, $skip, $bytes.Length - $skip))
    $doc.Encoding = $encoding
    $doc.Note = $note
    $doc
}

function ConvertTo-IniText($Doc) {
    ($Doc.Lines -join $Doc.Newline) + $Doc.Newline
}

function Copy-IniDocument($Doc) {
    $lines = New-Object 'System.Collections.Generic.List[string]'
    $lines.AddRange($Doc.Lines)
    [pscustomobject]@{ Lines = $lines; Newline = $Doc.Newline; Encoding = $Doc.Encoding; Note = $Doc.Note }
}

# 書き込む。今のファイルがあれば ini.bak-日時 に控える。
# 戻り値は控えのパス (新しく作ったときと、内容が変わらず書かなかったときは $null)
function Save-IniDocument($Doc, [string]$Path) {
    $text = ConvertTo-IniText $Doc
    if ($Doc.Encoding.GetString($Doc.Encoding.GetBytes($text)) -cne $text) {
        throw "この ini の文字コードでは表せない文字があります。機種依存文字や絵文字を取り除いてください。"
    }
    $body = $Doc.Encoding.GetBytes($text)
    if ($Doc.Encoding.CodePage -eq 1200) { $body = [byte[]](0xFF, 0xFE) + $body }
    $backup = $null
    if (Test-Path -LiteralPath $Path) {
        if ([Convert]::ToBase64String([IO.File]::ReadAllBytes($Path)) -ceq [Convert]::ToBase64String($body)) { return $null }
        # 同じ秒に 2 回保存しても、前の控えは上書きしない
        $name = "$Path.bak-" + (Get-Date -Format 'yyyyMMdd-HHmmss')
        $backup = $name
        for ($n = 2; Test-Path -LiteralPath $backup; $n++) { $backup = "$name-$n" }
        Copy-Item -LiteralPath $Path -Destination $backup
    }
    [IO.File]::WriteAllBytes($Path, $body)
    $backup
}

# 最初に現れたセクションの行範囲 (サーバーは最初のものだけを読む)。なければ $null
function Get-IniSectionRange($Doc, [string]$Section) {
    $start = -1
    for ($i = 0; $i -lt $Doc.Lines.Count; $i++) {
        $s = $Doc.Lines[$i].Trim()
        if (-not $s.StartsWith('[')) { continue }
        $close = $s.IndexOf(']')
        if ($close -lt 0) { continue }
        if ($start -ge 0) { return [pscustomobject]@{ Start = $start; End = $i } }
        if ($s.Substring(1, $close - 1).Trim() -ieq $Section) { $start = $i }
    }
    if ($start -ge 0) { return [pscustomobject]@{ Start = $start; End = $Doc.Lines.Count } }
    $null
}

function Get-IniEntries($Doc, [string]$Section) {
    $range = Get-IniSectionRange $Doc $Section
    if ($null -eq $range) { return }
    for ($i = $range.Start + 1; $i -lt $range.End; $i++) {
        $s = $Doc.Lines[$i].Trim()
        if ($s -eq '' -or $s.StartsWith(';') -or $s.StartsWith('#')) { continue }
        $eq = $s.IndexOf('=')
        if ($eq -lt 0) { continue }
        $value = $s.Substring($eq + 1).Trim()
        if ($value.Length -ge 2 -and ($value[0] -eq '"' -or $value[0] -eq "'") -and $value[$value.Length - 1] -eq $value[0]) {
            $value = $value.Substring(1, $value.Length - 2)
        }
        [pscustomobject]@{ Index = $i; Key = $s.Substring(0, $eq).Trim(); Value = $value }
    }
}

function Get-IniValue($Doc, [string]$Section, [string]$Key, [string]$Default = '') {
    foreach ($e in @(Get-IniEntries $Doc $Section)) { if ($e.Key -ieq $Key) { return $e.Value } }
    $Default
}

# セクションの末尾 (後ろの空行と、次のセクションの説明コメントより前) の挿入位置
function Get-IniAppendIndex($Doc, $Range) {
    $entries = $Range.Start
    for ($i = $Range.Start + 1; $i -lt $Range.End; $i++) {
        $s = $Doc.Lines[$i].Trim()
        if ($s -ne '' -and -not $s.StartsWith(';') -and -not $s.StartsWith('#')) { $entries = $i }
    }
    $entries + 1
}

function Add-IniSection($Doc, [string]$Section) {
    $range = Get-IniSectionRange $Doc $Section
    if ($null -ne $range) { return $range }
    if ($Doc.Lines.Count -gt 0 -and $Doc.Lines[$Doc.Lines.Count - 1].Trim() -ne '') { $Doc.Lines.Add('') }
    $Doc.Lines.Add("[$Section]")
    Get-IniSectionRange $Doc $Section
}

function Set-IniValue($Doc, [string]$Section, [string]$Key, [string]$Value) {
    foreach ($e in @(Get-IniEntries $Doc $Section)) {
        if ($e.Key -ieq $Key) { $Doc.Lines[$e.Index] = "$($e.Key)=$Value"; return }
    }
    $range = Add-IniSection $Doc $Section
    $Doc.Lines.Insert((Get-IniAppendIndex $Doc $range), "$Key=$Value")
}

# セクションの項目をまとめて置き換える。$Keep の項目とコメントは残し、
# キーと値が変わらない項目は元の行をそのまま使う。
function Set-IniList($Doc, [string]$Section, [object[]]$Entries, [string[]]$Keep = @()) {
    $old = @(Get-IniEntries $Doc $Section | Where-Object { $Keep -notcontains $_.Key })
    if ($old.Count -eq 0 -and $Entries.Count -eq 0) { return }
    $new = New-Object 'System.Collections.Generic.List[string]'
    foreach ($entry in $Entries) {
        $same = @($old | Where-Object { $_.Key -ieq $entry.Key -and $_.Value -ceq $entry.Value })
        if ($same.Count -gt 0) { $new.Add($Doc.Lines[$same[0].Index]) } else { $new.Add("$($entry.Key)=$($entry.Value)") }
    }
    $range = Add-IniSection $Doc $Section
    $at = if ($old.Count -gt 0) { $old[0].Index } else { Get-IniAppendIndex $Doc $range }
    for ($i = $old.Count - 1; $i -ge 0; $i--) { $Doc.Lines.RemoveAt($old[$i].Index) }
    $Doc.Lines.InsertRange($at, $new)
}

# ---- 画面で扱う形との変換 ----

$script:KindNames = @('GR', 'BS', 'CS', 'ISDBC', 'J83B')

function ConvertTo-Kinds([string]$Value) {
    $text = ($Value -split '[;#]')[0]    # 行末のコメント
    $words = @($text -split ',' | ForEach-Object { $_.Trim().ToUpperInvariant() })
    @($script:KindNames | Where-Object { $words -contains $_ })
}

function Get-TunerGroups($Doc) {
    $numbered = @{}
    foreach ($e in @(Get-IniEntries $Doc 'BONDRIVER')) {
        if ($e.Key -match '^\d\d$' -and -not $numbered.ContainsKey($e.Key)) { $numbered[$e.Key] = $e.Value }
    }
    $types = @(Get-IniEntries $Doc 'TYPE')
    # 番号が抜けていても、画面では全部見せる (保存すると 00 から振り直す)
    foreach ($key in @($numbered.Keys | Sort-Object)) {
        $parts = @($numbered[$key] -split ';')
        $name = $parts[0]
        $drivers = @($parts | Select-Object -Skip 1 | ForEach-Object { $_.Trim() } | Where-Object { $_ -ne '' })
        $type = @($types | Where-Object { $_.Key -ieq $name } | Select-Object -First 1)
        [pscustomobject]@{
            Name = $name
            Drivers = $drivers
            Type = if ($type.Count) { (ConvertTo-Kinds $type[0].Value) -join ',' } else { '' }
        }
    }
}

function Set-TunerGroups($Doc, [object[]]$Groups) {
    $current = @(Get-TunerGroups $Doc)
    if ((ConvertTo-Signature $current) -ceq (ConvertTo-Signature $Groups)) { return }
    $entries = @()
    for ($i = 0; $i -lt $Groups.Count; $i++) {
        $g = $Groups[$i]
        $entries += @{ Key = '{0:D2}' -f $i; Value = (@($g.Name) + @($g.Drivers)) -join ';' }
    }
    Set-IniList $Doc 'BONDRIVER' $entries @('DIR_PATH')
    $types = @($Groups | Where-Object { $_.Type } | ForEach-Object { @{ Key = $_.Name; Value = $_.Type } })
    Set-IniList $Doc 'TYPE' $types
}

function ConvertTo-Signature([object[]]$Items) {
    ($Items | ForEach-Object { ($_.PSObject.Properties | ForEach-Object { "$($_.Name)=$(@($_.Value) -join '|')" }) -join ';' }) -join "`n"
}

function Get-PublishNames($Doc) {
    foreach ($e in @(Get-IniEntries $Doc 'PUBLISH')) {
        [pscustomobject]@{ Name = $e.Key; Kinds = @(ConvertTo-Kinds $e.Value) }
    }
}

function Set-PublishNames($Doc, [object[]]$Items) {
    if ((ConvertTo-Signature @(Get-PublishNames $Doc)) -ceq (ConvertTo-Signature $Items)) { return }
    Set-IniList $Doc 'PUBLISH' @($Items | ForEach-Object { @{ Key = $_.Name; Value = (@($_.Kinds) -join ',') } })
}

function Get-Bonds($Doc) {
    foreach ($e in @(Get-IniEntries $Doc 'BOND')) {
        $parts = @($e.Value -split ';')
        $channels = if ($parts.Count -gt 1) { @($parts[1] -split ',' | ForEach-Object { $_.Trim() } | Where-Object { $_ -ne '' }) } else { @() }
        [pscustomobject]@{ Name = $e.Key; Tuners = $parts[0].Trim(); Channels = $channels -join ',' }
    }
}

function Set-Bonds($Doc, [object[]]$Items) {
    if ((ConvertTo-Signature @(Get-Bonds $Doc)) -ceq (ConvertTo-Signature $Items)) { return }
    Set-IniList $Doc 'BOND' @($Items | ForEach-Object { @{ Key = $_.Name; Value = "$($_.Tuners);$($_.Channels)" } })
}

# 名前に使えない文字があれば理由を返す
function Test-IniName([string]$Name) {
    if ($Name.Trim() -eq '') { return '名前を入力してください。' }
    if ($Name -ne $Name.Trim()) { return "名前の前後に空白があります: `"$Name`"" }
    if ($Name -match '[;=\[\]\r\n]' -or $Name.StartsWith('#')) { return "名前に ; = [ ] は使えません: $Name" }
    ''
}
