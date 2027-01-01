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
# 項目の前にあるコメントと空行は、その項目と一緒に動かす ($Id が同じ項目を対応させる)。
function Set-IniList($Doc, [string]$Section, [object[]]$Entries, [string[]]$Keep = @(), [scriptblock]$Id = { param($e) $e.Key }) {
    $old = @(Get-IniEntries $Doc $Section | Where-Object { $Keep -notcontains $_.Key })
    if ($old.Count -eq 0) {
        if ($Entries.Count -eq 0) { return }
        $range = Add-IniSection $Doc $Section
        $at = Get-IniAppendIndex $Doc $range
        foreach ($entry in $Entries) { $Doc.Lines.Insert($at, "$($entry.Key)=$($entry.Value)"); $at++ }
        return
    }
    # 新しい項目ごとに、元のどの項目だったかを決める。名前が変わったものは残り同士を順に対応させる
    $from = New-Object int[] $Entries.Count
    $used = New-Object bool[] $old.Count
    for ($j = 0; $j -lt $Entries.Count; $j++) {
        $from[$j] = -1
        for ($i = 0; $i -lt $old.Count; $i++) {
            if (-not $used[$i] -and (& $Id $old[$i]) -ieq (& $Id $Entries[$j])) { $from[$j] = $i; $used[$i] = $true; break }
        }
    }
    $i = 0
    for ($j = 0; $j -lt $Entries.Count; $j++) {
        if ($from[$j] -ge 0) { continue }
        while ($i -lt $old.Count -and $used[$i]) { $i++ }
        if ($i -lt $old.Count) { $from[$j] = $i; $used[$i] = $true }
    }
    # 最初の項目より前の説明は動かさない
    $first = $old[0].Index
    $above = @()
    for ($i = 0; $i -lt $old.Count; $i++) {
        $lines = @()
        if ($i -gt 0) { for ($n = $old[$i - 1].Index + 1; $n -lt $old[$i].Index; $n++) { $lines += $Doc.Lines[$n] } }
        $above += , $lines
    }
    # 消した項目の前にあった行は、次に残る項目の前に置く
    $orphan = @()
    for ($i = 0; $i -lt $old.Count; $i++) {
        if ($used[$i]) { $above[$i] = @($orphan) + @($above[$i]); $orphan = @() } else { $orphan += $above[$i] }
    }
    $new = New-Object 'System.Collections.Generic.List[string]'
    for ($j = 0; $j -lt $Entries.Count; $j++) {
        $entry = $Entries[$j]
        $i = $from[$j]
        if ($i -ge 0) { foreach ($l in $above[$i]) { $new.Add($l) } }
        if ($i -ge 0 -and $old[$i].Key -ieq $entry.Key -and $old[$i].Value -ceq $entry.Value) { $new.Add($Doc.Lines[$old[$i].Index]) }
        else { $new.Add("$($entry.Key)=$($entry.Value)") }
    }
    foreach ($l in $orphan) { $new.Add($l) }
    $Doc.Lines.RemoveRange($first, $old[$old.Count - 1].Index - $first + 1)
    $Doc.Lines.InsertRange($first, $new)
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
    # 番号でないキー (DIR_PATH や知らない項目) は残す
    $keep = @(Get-IniEntries $Doc 'BONDRIVER' | Where-Object { $_.Key -notmatch '^\d\d$' } | ForEach-Object { $_.Key })
    Set-IniList $Doc 'BONDRIVER' $entries $keep { param($e) ($e.Value -split ';')[0] }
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
