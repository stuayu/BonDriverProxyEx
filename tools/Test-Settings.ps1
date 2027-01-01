# IniDocument.ps1 の試験。Windows PowerShell 5.1 と pwsh の両方で実行する。
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'IniDocument.ps1')
$script:failed = 0

# 日本語版 Windows の動きを、ほかの言語の Windows (CI) でも確かめる
function Get-AnsiEncoding {
    try { [Text.Encoding]::RegisterProvider([Text.CodePagesEncodingProvider]::Instance) } catch { }
    [Text.Encoding]::GetEncoding(932)
}

function Check($Condition, [string]$What) {
    if (-not $Condition) { Write-Host "FAIL: $What"; $script:failed++ }
}

$work = Join-Path ([IO.Path]::GetTempPath()) "bdpex-settings-test-$PID"
New-Item -ItemType Directory -Force $work | Out-Null
try {
    $ansi = Get-AnsiEncoding
    $text = @(
        '; 先頭の説明', '[OPTION]', 'ADDRESS=127.0.0.1', '; ポートの説明', 'PORT=1192', 'UNKNOWN=keep', '',
        '[BONDRIVER]', '; グループの説明', '00=PT;BonDriver_A.dll;BonDriver_B.dll;', '01=SAT;BonDriver_S.dll', '', 'DIR_PATH=C:\drv', '',
        '; 次のセクションの説明', '[SYSTEM]', 'PROCESSPRIORITY=NORMAL', '[PUBLISH]', 'ALL=GR,BS ; 行末の説明', '') -join "`r`n"
    $file = Join-Path $work 'a.ini'
    [IO.File]::WriteAllBytes($file, $ansi.GetBytes($text))
    $doc = Read-IniDocument $file
    Check ((ConvertTo-IniText $doc) -ceq $text) '読み込んだだけなら変わらない'

    $groups = @(Get-TunerGroups $doc)
    Check ($groups.Count -eq 2 -and $groups[0].Name -eq 'PT' -and $groups[0].Drivers.Count -eq 2) 'グループを読める'
    $pub = @(Get-PublishNames $doc)
    Check ($pub.Count -eq 1 -and ($pub[0].Kinds -join ',') -eq 'GR,BS') '公開名を読める'

    Set-TunerGroups $doc $groups
    Set-PublishNames $doc $pub
    Set-Bonds $doc @(Get-Bonds $doc)
    Check ((ConvertTo-IniText $doc) -ceq $text) '同じ内容を書き戻しても変わらない (行末の ; もそのまま)'

    # グループを削除して追加する
    $edited = @($groups[1], [pscustomobject]@{ Name = 'CAT'; Drivers = @('BonDriver_C1.dll', 'BonDriver_C2.dll'); Type = 'ISDBC' })
    Set-TunerGroups $doc $edited
    $now = @(Get-TunerGroups $doc)
    Check ($now.Count -eq 2 -and $now[0].Name -eq 'SAT' -and $now[1].Name -eq 'CAT' -and $now[1].Type -eq 'ISDBC') 'グループを書き換えられる'
    Check (@($doc.Lines | Where-Object { $_ -eq '00=SAT;BonDriver_S.dll' }).Count -eq 1) '番号を振り直す'
    Check ((Get-IniValue $doc 'BONDRIVER' 'DIR_PATH') -eq 'C:\drv') 'DIR_PATH を残す'
    foreach ($comment in '; 先頭の説明', '; ポートの説明', '; グループの説明', '; 次のセクションの説明') {
        Check ($doc.Lines.Contains($comment)) "コメントを残す: $comment"
    }
    Check ($doc.Lines.Contains('UNKNOWN=keep') -and $doc.Lines.Contains('ALL=GR,BS ; 行末の説明')) '触っていない行を残す'

    Set-Bonds $doc @([pscustomobject]@{ Name = 'BS8K'; Tuners = 'CAT'; Channels = '29Ch/RAW,30Ch/RAW,31Ch/RAW' })
    Check ((Get-IniValue $doc 'BOND' 'BS8K') -eq 'CAT;29Ch/RAW,30Ch/RAW,31Ch/RAW') '8K の定義を追加できる'
    Set-IniValue $doc 'OPTION' 'port' '2000'
    Set-IniValue $doc 'OPTION' 'B25' '0'
    Check ((Get-IniValue $doc 'OPTION' 'PORT') -eq '2000') '値を変えられる'
    $range = Get-IniSectionRange $doc 'OPTION'
    $at = $doc.Lines.IndexOf('B25=0')
    Check ($at -gt $range.Start -and $at -lt $range.End) '新しい項目はそのセクションに入る'
    Set-PublishNames $doc @()
    Check (@(Get-PublishNames $doc).Count -eq 0) '公開名を全部消せる'

    $backup = Save-IniDocument $doc $file
    Check ($backup -and (Test-Path -LiteralPath $backup)) '控えを作る'
    Check (([IO.File]::ReadAllBytes($backup) -join ',') -eq ($ansi.GetBytes($text) -join ',')) '控えは元の内容'
    Check ((ConvertTo-IniText (Read-IniDocument $file)) -ceq (ConvertTo-IniText $doc)) '保存して読み直せる'
    Check ($null -eq (Save-IniDocument $doc $file)) '変更がなければ控えを作らない'
    Set-IniValue $doc 'OPTION' 'PORT' '2001'; $second = Save-IniDocument $doc $file
    Set-IniValue $doc 'OPTION' 'PORT' '2002'; $third = Save-IniDocument $doc $file
    Check ($second -ne $backup -and $third -ne $second) '続けて保存しても控えは別の名前'
    Check (([IO.File]::ReadAllBytes($backup) -join ',') -eq ($ansi.GetBytes($text) -join ',')) '最初の控えは残る'

    $bad = Copy-IniDocument $doc
    $bad.Lines.Add('; ' + [char]::ConvertFromUtf32(0x1F4FA))
    $refused = $false
    try { [void](Save-IniDocument $bad $file) } catch { $refused = $true }
    Check $refused '表せない文字があれば保存しない'

    # 文字コード
    $utf8 = Join-Path $work 'u.ini'
    $body = "[OPTION]`n; 日本語の説明`nPORT=1`n"
    [IO.File]::WriteAllBytes($utf8, (New-Object Text.UTF8Encoding $false).GetBytes($body))
    $doc = Read-IniDocument $utf8
    [void](Save-IniDocument $doc $utf8)
    Check (([IO.File]::ReadAllBytes($utf8) -join ',') -eq ((New-Object Text.UTF8Encoding $false).GetBytes($body) -join ',')) 'BOM なし UTF-8 と LF を保つ'
    [IO.File]::WriteAllText($utf8, $body, (New-Object Text.UTF8Encoding $true))
    $doc = Read-IniDocument $utf8
    Check ($doc.Note -ne '' -and $doc.Lines[0] -eq '[OPTION]') 'BOM 付き UTF-8 を読める'
    [void](Save-IniDocument $doc $utf8)
    Check ([IO.File]::ReadAllBytes($utf8)[0] -eq 0x5B) 'BOM を付けずに保存する'

    Check ((Test-IniName 'PT') -eq '' -and (Test-IniName 'a;b') -ne '' -and (Test-IniName '') -ne '' -and (Test-IniName ' x') -ne '') '名前の検査'

    # 項目の間のコメントは、その項目と一緒に動く
    $body = '[BONDRIVER]', '; 節の説明', '00=A;a.dll', '; Bの説明', '01=B;b.dll', '', '; Cの説明', '02=C;c.dll', 'OTHER=1', '; 末尾'
    $doc = ConvertFrom-IniText (($body -join "`r`n") + "`r`n")
    $g = @(Get-TunerGroups $doc)
    $g[1].Name = 'B2'
    Set-TunerGroups $doc $g
    $want = $body.Clone(); $want[4] = '01=B2;b.dll'
    Check (($doc.Lines -join '|') -ceq ($want -join '|')) '名前を変えた行だけが変わる'
    $g = @(Get-TunerGroups $doc)
    Set-TunerGroups $doc @($g[2], $g[0], $g[1])
    Check (($doc.Lines -join '|') -ceq ('[BONDRIVER]', '; 節の説明', '', '; Cの説明', '00=C;c.dll', '01=A;a.dll', '; Bの説明', '02=B2;b.dll', 'OTHER=1', '; 末尾' -join '|')) '並べ替えるとコメントも動く'
    $g = @(Get-TunerGroups $doc)
    Set-TunerGroups $doc @($g[0], $g[2])
    Check (($doc.Lines -join '|') -ceq ('[BONDRIVER]', '; 節の説明', '', '; Cの説明', '00=C;c.dll', '; Bの説明', '01=B2;b.dll', 'OTHER=1', '; 末尾' -join '|')) '削除してもほかのコメントは残る'

    # ないセクションの追加
    $doc = ConvertFrom-IniText "[BONDRIVER]`r`n"
    Set-TunerGroups $doc @([pscustomobject]@{ Name = 'G'; Drivers = @('a.dll'); Type = '' })
    Check ((ConvertTo-IniText $doc) -ceq "[BONDRIVER]`r`n00=G;a.dll`r`n") '空の ini に追加できる'
} finally {
    Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue
}
if ($script:failed) { Write-Host "$($script:failed) failure(s)"; exit 1 }
Write-Host 'settings tests passed'
