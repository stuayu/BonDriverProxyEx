# BonDriverProxyEx の設定画面。「設定.bat」から起動する。
# このファイルと IniDocument.ps1 は BonDriverProxyEx の exe と同じフォルダーに置く。
param(
    [string]$Dir = '',          # exe のあるフォルダー (既定はこのスクリプトの場所)
    [string]$Screenshot = ''    # 指定すると各タブを PNG にして終了する (確認用)
)

Set-StrictMode -Version 2
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName PresentationFramework, PresentationCore, WindowsBase, System.Windows.Forms
# bat から起動すると黒い画面がないので、起動に失敗した理由はここで出す
trap {
    if ($Screenshot) { Write-Host ($_ | Out-String) }
    else { [void][Windows.MessageBox]::Show(($_ | Out-String), 'BonDriverProxyEx の設定', 'OK', 'Error') }
    exit 1
}
. (Join-Path $PSScriptRoot 'IniDocument.ps1')
if (-not $Dir) { $Dir = $PSScriptRoot }
$Dir = (Resolve-Path -LiteralPath $Dir).Path

[xml]$xaml = @'
<Window xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
        xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml"
        Title="BonDriverProxyEx の設定" Width="920" Height="720" MinWidth="760" MinHeight="560"
        WindowStartupLocation="CenterScreen" FontFamily="Yu Gothic UI, Meiryo UI" FontSize="14" Background="#F5F6F8">
  <Window.Resources>
    <Style TargetType="Button"><Setter Property="Padding" Value="14,5"/><Setter Property="Margin" Value="0,0,8,0"/></Style>
    <Style TargetType="TextBox"><Setter Property="Padding" Value="4,3"/><Setter Property="VerticalContentAlignment" Value="Center"/></Style>
    <Style TargetType="CheckBox"><Setter Property="Margin" Value="0,4,18,4"/></Style>
    <Style x:Key="Head" TargetType="TextBlock"><Setter Property="FontWeight" Value="SemiBold"/><Setter Property="Margin" Value="0,12,0,4"/></Style>
    <Style x:Key="Help" TargetType="TextBlock"><Setter Property="Foreground" Value="#5B6270"/><Setter Property="TextWrapping" Value="Wrap"/><Setter Property="Margin" Value="0,2,0,6"/></Style>
  </Window.Resources>
  <DockPanel Margin="14">
    <DockPanel DockPanel.Dock="Top" Margin="0,0,0,10">
      <TextBlock Text="設定ファイル" VerticalAlignment="Center" Margin="0,0,10,0" FontWeight="SemiBold"/>
      <Button x:Name="OpenIni" DockPanel.Dock="Right" Content="別のファイルを開く..." Margin="8,0,0,0"/>
      <ComboBox x:Name="IniList"/>
    </DockPanel>
    <TextBlock x:Name="Note" DockPanel.Dock="Top" Foreground="#A15C00" TextWrapping="Wrap" Margin="0,0,0,6" Visibility="Collapsed"/>

    <DockPanel DockPanel.Dock="Bottom" Margin="0,10,0,0">
      <StackPanel DockPanel.Dock="Bottom" Orientation="Horizontal" HorizontalAlignment="Right" Margin="0,8,0,0">
        <Button x:Name="Check" Content="検査する"/>
        <Button x:Name="Save" Content="保存"/>
        <Button x:Name="SaveRestart" Content="保存して再起動" Background="#1F6FEB" Foreground="White" Margin="0"/>
      </StackPanel>
      <TextBox x:Name="Result" Height="96" IsReadOnly="True" TextWrapping="Wrap" VerticalScrollBarVisibility="Auto"
               VerticalContentAlignment="Top" Background="White" Text="「検査する」で、設定の間違いを確認できます。"/>
    </DockPanel>

    <TabControl x:Name="Tabs">
      <TabItem Header="  チューナー  ">
        <Grid Margin="12">
          <Grid.ColumnDefinitions><ColumnDefinition Width="210"/><ColumnDefinition Width="14"/><ColumnDefinition Width="*"/></Grid.ColumnDefinitions>
          <DockPanel>
            <TextBlock DockPanel.Dock="Top" Text="チューナーのグループ" FontWeight="SemiBold" Margin="0,0,0,4"/>
            <WrapPanel DockPanel.Dock="Bottom" Margin="0,8,0,0">
              <Button x:Name="GroupAdd" Content="追加"/><Button x:Name="GroupDel" Content="削除"/>
              <Button x:Name="GroupUp" Content="↑" Padding="8,5" Margin="0,0,4,0"/><Button x:Name="GroupDown" Content="↓" Padding="8,5" Margin="0"/>
            </WrapPanel>
            <ListBox x:Name="GroupList"/>
          </DockPanel>
          <Grid Grid.Column="2">
            <Grid.RowDefinitions>
              <RowDefinition Height="Auto"/><RowDefinition Height="Auto"/><RowDefinition Height="*"/><RowDefinition Height="Auto"/>
            </Grid.RowDefinitions>
            <DockPanel>
              <TextBlock Text="グループ名" Width="80" VerticalAlignment="Center"/>
              <ComboBox x:Name="GroupType" DockPanel.Dock="Right" Width="170"/>
              <TextBlock DockPanel.Dock="Right" Text="放送の種類" VerticalAlignment="Center" Margin="14,0,8,0"/>
              <TextBox x:Name="GroupName"/>
            </DockPanel>
            <TextBlock Grid.Row="1" Style="{StaticResource Help}" Margin="0,6,0,0"
                       Text="クライアントはグループ名を指定して接続します。チューナー 1 台につき BonDriver を 1 つ (同じ種類を複数台使うときは名前を変えてコピー) 登録します。"/>
            <Grid Grid.Row="2">
              <Grid.ColumnDefinitions><ColumnDefinition Width="*"/><ColumnDefinition Width="12"/><ColumnDefinition Width="*"/></Grid.ColumnDefinitions>
              <DockPanel>
                <TextBlock DockPanel.Dock="Top" Text="このグループの BonDriver" Style="{StaticResource Head}"/>
                <Button DockPanel.Dock="Bottom" x:Name="DriverRemove" Content="グループから外す" HorizontalAlignment="Left" Margin="0,8,0,0"/>
                <ListBox x:Name="Drivers" SelectionMode="Extended"/>
              </DockPanel>
              <DockPanel Grid.Column="2">
                <TextBlock DockPanel.Dock="Top" Text="フォルダーで見つかった BonDriver" Style="{StaticResource Head}"/>
                <Button DockPanel.Dock="Bottom" x:Name="DriverAdd" Content="← グループに追加" HorizontalAlignment="Left" Margin="0,8,0,0"/>
                <ListBox x:Name="Found" SelectionMode="Extended"/>
              </DockPanel>
            </Grid>
            <StackPanel Grid.Row="3">
              <TextBlock Text="BonDriver を置いたフォルダー (空なら exe と同じ場所)" Style="{StaticResource Head}"/>
              <DockPanel>
                <Button x:Name="Browse" DockPanel.Dock="Right" Content="参照..." Margin="8,0,0,0"/>
                <TextBox x:Name="DirPath"/>
              </DockPanel>
            </StackPanel>
          </Grid>
        </Grid>
      </TabItem>

      <TabItem Header="  公開名  ">
        <Grid Margin="12">
          <Grid.ColumnDefinitions><ColumnDefinition Width="210"/><ColumnDefinition Width="14"/><ColumnDefinition Width="*"/></Grid.ColumnDefinitions>
          <DockPanel>
            <TextBlock DockPanel.Dock="Top" Text="公開名" FontWeight="SemiBold" Margin="0,0,0,4"/>
            <WrapPanel DockPanel.Dock="Bottom" Margin="0,8,0,0"><Button x:Name="PubAdd" Content="追加"/><Button x:Name="PubDel" Content="削除"/></WrapPanel>
            <ListBox x:Name="PubList"/>
          </DockPanel>
          <StackPanel Grid.Column="2">
            <TextBlock Style="{StaticResource Help}" Text="公開名は、複数のグループをまとめた「受付名」です。クライアントが公開名で接続すると、選んだ放送を受けられる空きチューナーを自動で割り当てます。地デジ専用チューナーがあれば、地デジは先にそちらを使います。使わないなら空のままで構いません。"/>
            <TextBlock Text="名前" Style="{StaticResource Head}"/>
            <TextBox x:Name="PubName" Width="260" HorizontalAlignment="Left"/>
            <TextBlock Text="配る放送" Style="{StaticResource Head}"/>
            <WrapPanel>
              <CheckBox x:Name="KindGR" Content="地デジ (GR)"/><CheckBox x:Name="KindBS" Content="BS"/><CheckBox x:Name="KindCS" Content="CS"/>
              <CheckBox x:Name="KindISDBC" Content="CATV (ISDB-C)"/><CheckBox x:Name="KindJ83B" Content="J.83B"/>
            </WrapPanel>
          </StackPanel>
        </Grid>
      </TabItem>

      <TabItem Header="  8K  ">
        <Grid Margin="12">
          <Grid.ColumnDefinitions><ColumnDefinition Width="210"/><ColumnDefinition Width="14"/><ColumnDefinition Width="*"/></Grid.ColumnDefinitions>
          <DockPanel>
            <TextBlock DockPanel.Dock="Top" Text="8K の合成 (開発中)" FontWeight="SemiBold" Margin="0,0,0,4"/>
            <WrapPanel DockPanel.Dock="Bottom" Margin="0,8,0,0"><Button x:Name="BondAdd" Content="追加"/><Button x:Name="BondDel" Content="削除"/></WrapPanel>
            <ListBox x:Name="BondList"/>
          </DockPanel>
          <StackPanel Grid.Column="2">
            <TextBlock Style="{StaticResource Help}" Text="ケーブルテレビの BS8K のように、複数の搬送波に分けて送られる放送を 1 本にまとめます。搬送波の数だけチューナーを使います。受けられない地域や機器では設定しないでください。"/>
            <TextBlock Text="名前 (クライアントが指定する名前)" Style="{StaticResource Head}"/>
            <TextBox x:Name="BondName" Width="260" HorizontalAlignment="Left"/>
            <TextBlock Text="搬送波を受けるグループ名または公開名" Style="{StaticResource Head}"/>
            <ComboBox x:Name="BondTuners" Width="260" HorizontalAlignment="Left"/>
            <TextBlock Text="搬送波のチャンネル ( , で区切る)" Style="{StaticResource Head}"/>
            <TextBox x:Name="BondChannels"/>
            <TextBlock Style="{StaticResource Help}" Text="TSMF をそのまま出すチャンネルの名前、または「空間番号/チャンネル番号」を書きます。例: 29Ch/RAW,30Ch/RAW,31Ch/RAW"/>
          </StackPanel>
        </Grid>
      </TabItem>

      <TabItem Header="  詳細  ">
        <ScrollViewer VerticalScrollBarVisibility="Auto">
          <StackPanel Margin="12">
            <TextBlock Text="待ち受けるアドレス" Style="{StaticResource Head}" Margin="0,0,0,4"/>
            <TextBox x:Name="Address" Width="360" HorizontalAlignment="Left"/>
            <TextBlock Style="{StaticResource Help}" Text="この PC だけで使うなら 127.0.0.1、ほかの PC からも接続するなら 0.0.0.0。「,」で複数書けます。外部のネットワークには公開しないでください。"/>
            <TextBlock Text="ポート番号" Style="{StaticResource Head}"/>
            <TextBox x:Name="Port" Width="120" HorizontalAlignment="Left"/>
            <TextBlock Text="スクランブル解除" Style="{StaticResource Head}"/>
            <CheckBox x:Name="B25" Content="B25 デコードを行う (地デジ・BS・CS)"/>
            <CheckBox x:Name="B61" Content="B61 デコードを行う (4K・8K。B61Decoder.dll が必要)"/>
            <CheckBox x:Name="B61Strip" Content="B61 で空のパケット (TLV Null) を取り除く"/>
            <TextBlock Text="自動更新" Style="{StaticResource Head}"/>
            <ComboBox x:Name="AutoUpdate" Width="360" HorizontalAlignment="Left"/>
            <TextBlock Text="プロセスの優先度" Style="{StaticResource Head}"/>
            <ComboBox x:Name="Priority" Width="200" HorizontalAlignment="Left"/>
          </StackPanel>
        </ScrollViewer>
      </TabItem>
    </TabControl>
  </DockPanel>
</Window>
'@

$window = [Windows.Markup.XamlReader]::Load((New-Object Xml.XmlNodeReader $xaml))
$ui = @{}
foreach ($node in $xaml.SelectNodes('//*[@*[local-name()="Name"]]')) {
    $name = $node.GetAttribute('Name', 'http://schemas.microsoft.com/winfx/2006/xaml')
    if ($name) { $ui[$name] = $window.FindName($name) }
}

$script:loading = $false
$script:doc = $null
$script:path = ''
$script:saved = ''
$script:groups = New-Object System.Collections.ArrayList
$script:publish = New-Object System.Collections.ArrayList
$script:bonds = New-Object System.Collections.ArrayList

$typeChoices = @(
    @('自動で判断', ''), @('地デジ (GR)', 'GR'), @('BS・CS', 'BS,CS'), @('地デジ・BS・CS', 'GR,BS,CS'),
    @('CATV (ISDB-C)', 'ISDBC'), @('J.83B', 'J83B'))
$updateChoices = @(
    @('接続がないときに自動で適用する (標準)', '1'), @('確認して知らせるだけ', '0'), @('確認しない', '-1'))
$priorityChoices = @('REALTIME', 'HIGH', 'ABOVE_NORMAL', 'NORMAL', 'BELOW_NORMAL', 'IDLE')
foreach ($c in $typeChoices) { [void]$ui.GroupType.Items.Add($c[0]) }
foreach ($c in $updateChoices) { [void]$ui.AutoUpdate.Items.Add($c[0]) }
foreach ($c in $priorityChoices) { [void]$ui.Priority.Items.Add($c) }

function Show-Message([string]$Text, [string]$Buttons = 'OK', [string]$Icon = 'Information') {
    [Windows.MessageBox]::Show($window, $Text, 'BonDriverProxyEx の設定', $Buttons, $Icon)
}

# イベントの中で起きた失敗は画面に出す
function Invoke-Safely([scriptblock]$Action) {
    try { & $Action } catch { [void](Show-Message $_.Exception.Message 'OK' 'Error') }
}

# ---- exe と ini ----

function Get-ServerExe {
    if (-not $script:path) { return $null }
    $same = Join-Path (Split-Path $script:path) ([IO.Path]::GetFileNameWithoutExtension($script:path) + '.exe')
    if (Test-Path -LiteralPath $same) { return $same }
    $null
}

function Find-IniFiles {
    $found = @()
    foreach ($exe in @(Get-ChildItem -LiteralPath $Dir -Filter 'BonDriverProxyEx*.exe' -File)) {
        $found += [IO.Path]::ChangeExtension($exe.FullName, 'ini')
    }
    foreach ($ini in @(Get-ChildItem -LiteralPath $Dir -Filter 'BonDriverProxyEx*.ini' -File)) {
        if ($ini.Name -notlike '*_Sample.ini' -and $ini.Name -notlike '_settings_check_*' -and $found -notcontains $ini.FullName) { $found += $ini.FullName }
    }
    if ($found.Count -eq 0) { $found += Join-Path $Dir 'BonDriverProxyEx.ini' }
    $found
}

# ---- 一覧 ----

function Set-List($List, [object[]]$Names, [int]$Select) {
    $script:loading = $true
    $List.Items.Clear()
    foreach ($n in $Names) { [void]$List.Items.Add([string]$n) }
    $List.SelectedIndex = [Math]::Min($Select, $List.Items.Count - 1)
    $script:loading = $false
}

function Update-ListText($List, [string]$Text) {
    $i = $List.SelectedIndex
    if ($i -lt 0) { return }
    $script:loading = $true
    $List.Items[$i] = $Text
    $List.SelectedIndex = $i
    $script:loading = $false
}

function Get-Selected($Items, $List) {
    if ($List.SelectedIndex -ge 0 -and $List.SelectedIndex -lt $Items.Count) { return $Items[$List.SelectedIndex] }
    $null
}

function Get-DriverDirectory {
    $base = if ($script:path) { Split-Path $script:path } else { $Dir }
    $sub = $ui.DirPath.Text.Trim()
    if (-not $sub) { return $base }
    if ([IO.Path]::IsPathRooted($sub)) { return $sub }
    Join-Path $base $sub
}

function Update-Found {
    $ui.Found.Items.Clear()
    $folder = Get-DriverDirectory
    if (Test-Path -LiteralPath $folder -PathType Container) {
        foreach ($f in @(Get-ChildItem -LiteralPath $folder -Filter 'BonDriver*.dll' -File | Sort-Object Name)) { [void]$ui.Found.Items.Add($f.Name) }
    }
}

function Show-Group {
    $g = Get-Selected $script:groups $ui.GroupList
    $script:loading = $true
    foreach ($c in 'GroupName', 'GroupType', 'Drivers', 'DriverAdd', 'DriverRemove') { $ui[$c].IsEnabled = $null -ne $g }
    $ui.Drivers.Items.Clear()
    if ($g) {
        $ui.GroupName.Text = $g.Name
        $index = 0
        for ($i = 0; $i -lt $typeChoices.Count; $i++) { if ($typeChoices[$i][1] -eq $g.Type) { $index = $i } }
        # 一覧にない組み合わせは、そのまま残す
        if ($g.Type -and $index -eq 0) { $index = -1 }
        $ui.GroupType.SelectedIndex = $index
        foreach ($d in $g.Drivers) { [void]$ui.Drivers.Items.Add($d) }
    } else {
        $ui.GroupName.Text = ''
        $ui.GroupType.SelectedIndex = -1
    }
    $script:loading = $false
}

function Show-Publish {
    $p = Get-Selected $script:publish $ui.PubList
    $script:loading = $true
    $ui.PubName.IsEnabled = $null -ne $p
    $ui.PubName.Text = if ($p) { $p.Name } else { '' }
    foreach ($k in 'GR', 'BS', 'CS', 'ISDBC', 'J83B') {
        $ui["Kind$k"].IsEnabled = $null -ne $p
        $ui["Kind$k"].IsChecked = [bool]($p -and $p.Kinds -contains $k)
    }
    $script:loading = $false
}

function Show-Bond {
    $b = Get-Selected $script:bonds $ui.BondList
    $script:loading = $true
    foreach ($c in 'BondName', 'BondTuners', 'BondChannels') { $ui[$c].IsEnabled = $null -ne $b }
    $ui.BondTuners.Items.Clear()
    foreach ($n in @($script:groups | ForEach-Object { $_.Name }) + @($script:publish | ForEach-Object { $_.Name })) { [void]$ui.BondTuners.Items.Add($n) }
    if ($b -and $b.Tuners -and -not $ui.BondTuners.Items.Contains($b.Tuners)) { [void]$ui.BondTuners.Items.Add($b.Tuners) }
    $ui.BondName.Text = if ($b) { $b.Name } else { '' }
    $ui.BondTuners.SelectedItem = if ($b) { $b.Tuners } else { $null }
    $ui.BondChannels.Text = if ($b) { $b.Channels } else { '' }
    $script:loading = $false
}

# ---- 読み込みと書き出し ----

function Get-DetailForm {
    [ordered]@{
        ADDRESS     = $ui.Address.Text.Trim()
        PORT        = $ui.Port.Text.Trim()
        B25         = [string][int][bool]$ui.B25.IsChecked
        B61         = [string][int][bool]$ui.B61.IsChecked
        B61_STRIP   = [string][int][bool]$ui.B61Strip.IsChecked
        AUTO_UPDATE = if ($ui.AutoUpdate.SelectedIndex -ge 0) { $updateChoices[$ui.AutoUpdate.SelectedIndex][1] } else { '' }
        PRIORITY    = [string]$ui.Priority.SelectedItem
        DIR_PATH    = $ui.DirPath.Text.Trim()
    }
}

# 画面の内容を反映した ini を作る。詳細の項目は、画面で変えたものだけを書き換える
function Get-EditedDocument {
    $new = Copy-IniDocument $script:doc
    Set-TunerGroups $new @($script:groups)
    Set-PublishNames $new @($script:publish)
    Set-Bonds $new @($script:bonds)
    $form = Get-DetailForm
    foreach ($key in $form.Keys) {
        if ($form[$key] -ceq $script:loadedForm[$key]) { continue }
        switch ($key) {
            'PRIORITY' { Set-IniValue $new 'SYSTEM' 'PROCESSPRIORITY' $form[$key] }
            'DIR_PATH' { Set-IniValue $new 'BONDRIVER' 'DIR_PATH' $form[$key] }
            default { Set-IniValue $new 'OPTION' $key $form[$key] }
        }
    }
    $new
}

function Test-Names {
    $problems = @()
    foreach ($item in @($script:groups) + @($script:publish) + @($script:bonds)) {
        $m = Test-IniName $item.Name
        if ($m) { $problems += $m }
    }
    if ($problems.Count) { throw ($problems -join "`n") }
}

function Test-Dirty {
    if ($null -eq $script:doc) { return $false }
    (ConvertTo-IniText (Get-EditedDocument)) -cne $script:saved
}

function Open-Ini([string]$File) {
    if (Test-Path -LiteralPath $File) {
        $script:doc = Read-IniDocument $File
        $note = $script:doc.Note
    } else {
        $script:doc = ConvertFrom-IniText "[OPTION]`r`nADDRESS=127.0.0.1`r`nPORT=1192`r`nB25=1`r`n`r`n[BONDRIVER]`r`n"
        $note = 'このファイルはまだありません。保存すると新しく作ります。'
    }
    $script:path = $File
    $script:saved = ConvertTo-IniText $script:doc
    $ui.Note.Text = $note
    $ui.Note.Visibility = if ($note) { 'Visible' } else { 'Collapsed' }

    $script:groups.Clear(); foreach ($g in @(Get-TunerGroups $script:doc)) { [void]$script:groups.Add($g) }
    $script:publish.Clear(); foreach ($p in @(Get-PublishNames $script:doc)) { [void]$script:publish.Add($p) }
    $script:bonds.Clear(); foreach ($b in @(Get-Bonds $script:doc)) { [void]$script:bonds.Add($b) }

    $script:loading = $true
    $ui.DirPath.Text = Get-IniValue $script:doc 'BONDRIVER' 'DIR_PATH'
    $ui.Address.Text = Get-IniValue $script:doc 'OPTION' 'ADDRESS' '127.0.0.1'
    $ui.Port.Text = Get-IniValue $script:doc 'OPTION' 'PORT' '1192'
    $ui.B25.IsChecked = (Get-IniValue $script:doc 'OPTION' 'B25' '1').StartsWith('1')
    $ui.B61.IsChecked = (Get-IniValue $script:doc 'OPTION' 'B61' '0').StartsWith('1')
    $ui.B61Strip.IsChecked = (Get-IniValue $script:doc 'OPTION' 'B61_STRIP' '0').StartsWith('1')
    $update = Get-IniValue $script:doc 'OPTION' 'AUTO_UPDATE' '1'
    $ui.AutoUpdate.SelectedIndex = -1
    for ($i = 0; $i -lt $updateChoices.Count; $i++) { if ($updateChoices[$i][1] -eq $update) { $ui.AutoUpdate.SelectedIndex = $i } }
    $ui.Priority.SelectedItem = Get-IniValue $script:doc 'SYSTEM' 'PROCESSPRIORITY' 'NORMAL'
    $script:loading = $false
    $script:loadedForm = Get-DetailForm

    Set-List $ui.GroupList @($script:groups | ForEach-Object { $_.Name }) 0
    Set-List $ui.PubList @($script:publish | ForEach-Object { $_.Name }) 0
    Set-List $ui.BondList @($script:bonds | ForEach-Object { $_.Name }) 0
    Show-Group; Show-Publish; Show-Bond; Update-Found
}

# サーバー自身の --check で検査する (判定の規則を二重に持たない)
function Invoke-ServerCheck {
    $exe = Get-ServerExe
    if (-not $exe) { return '検査できません: この ini と同じ名前の exe がありません。' }
    # --check に対応していない版を起動すると、サーバーが動き出してしまう
    if (-not [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($exe)).Contains('--check')) {
        return '検査できません: この版の exe は検査に対応していません。新しい版に更新してください。'
    }
    $temp = Join-Path (Split-Path $exe) "_settings_check_$PID.ini"
    try {
        $copy = Get-EditedDocument
        [void](Save-IniDocument $copy $temp)
        $start = New-Object Diagnostics.ProcessStartInfo
        $start.FileName = $exe
        $start.Arguments = "--check `"$temp`""
        $start.WorkingDirectory = Split-Path $exe
        $start.UseShellExecute = $false
        $start.RedirectStandardOutput = $true
        $start.StandardOutputEncoding = [Text.Encoding]::UTF8
        $process = [Diagnostics.Process]::Start($start)
        $output = $process.StandardOutput.ReadToEndAsync()
        if (-not $process.WaitForExit(20000)) { $process.Kill(); return '検査が終わりませんでした。' }
        $output.Result.Trim()
    } finally {
        Remove-Item -LiteralPath $temp -ErrorAction SilentlyContinue
        Get-ChildItem -LiteralPath (Split-Path $exe) -Filter "_settings_check_$PID.ini.*" | Remove-Item -ErrorAction SilentlyContinue
    }
}

function Save-Current {
    Test-Names
    $new = Get-EditedDocument
    $backup = Save-IniDocument $new $script:path
    $file = $script:path
    Open-Ini $file
    $message = "保存しました: $file"
    if ($backup) { $message += "`r`n元の内容の控え: $backup" }
    $ui.Result.Text = $message
}

function Restart-Server {
    $exe = Get-ServerExe
    if (-not $exe) { throw 'この ini と同じ名前の exe がありません。' }
    $same = @(Get-Process -Name ([IO.Path]::GetFileNameWithoutExtension($exe)) -ErrorAction SilentlyContinue)
    # サービスや管理者として動いているものは場所が分からず、止められない。二重に起動しない
    if (@($same | Where-Object { -not $_.Path }).Count) {
        throw 'サーバーがサービスか管理者権限で動いているため、ここからは再起動できません。手動で再起動してください。'
    }
    $running = @($same | Where-Object { $_.Path -eq $exe })
    $question = if ($running.Count) { "サーバーを再起動します。接続中のクライアントは切断されます。よろしいですか?" } else { 'サーバーを起動します。よろしいですか?' }
    if ((Show-Message $question 'YesNo' 'Question') -ne 'Yes') { return }
    foreach ($p in $running) {
        Stop-Process -Id $p.Id -Force
        [void]$p.WaitForExit(10000)
    }
    Start-Process -FilePath $exe -WorkingDirectory (Split-Path $exe)
    $ui.Result.Text += "`r`nサーバーを起動しました: $exe"
}

# ---- イベント ----

$ui.IniList.Add_SelectionChanged({ Invoke-Safely {
    if ($script:loading -or $null -eq $ui.IniList.SelectedItem) { return }
    $next = [string]$ui.IniList.SelectedItem
    if ($next -eq $script:path) { return }
    if ((Test-Dirty) -and (Show-Message '保存していない変更があります。破棄して別のファイルを開きますか?' 'YesNo' 'Warning') -ne 'Yes') {
        $script:loading = $true; $ui.IniList.SelectedItem = $script:path; $script:loading = $false; return
    }
    Open-Ini $next
} })
$ui.OpenIni.Add_Click({ Invoke-Safely {
    $dialog = New-Object Microsoft.Win32.OpenFileDialog
    $dialog.Filter = '設定ファイル (*.ini)|*.ini'
    $dialog.InitialDirectory = $Dir
    if ($dialog.ShowDialog($window)) {
        if (-not $ui.IniList.Items.Contains($dialog.FileName)) { [void]$ui.IniList.Items.Add($dialog.FileName) }
        $ui.IniList.SelectedItem = $dialog.FileName
    }
} })

$ui.GroupList.Add_SelectionChanged({ if (-not $script:loading) { Invoke-Safely { Show-Group } } })
$ui.GroupName.Add_TextChanged({ if (-not $script:loading) {
    $g = Get-Selected $script:groups $ui.GroupList
    if ($g) { $g.Name = $ui.GroupName.Text; Update-ListText $ui.GroupList $g.Name }
} })
$ui.GroupType.Add_SelectionChanged({ if (-not $script:loading) {
    $g = Get-Selected $script:groups $ui.GroupList
    if ($g -and $ui.GroupType.SelectedIndex -ge 0) { $g.Type = $typeChoices[$ui.GroupType.SelectedIndex][1] }
} })
$ui.GroupAdd.Add_Click({ Invoke-Safely {
    $n = 1
    while (@($script:groups | Where-Object { $_.Name -eq "TUNER$n" }).Count) { $n++ }
    [void]$script:groups.Add([pscustomobject]@{ Name = "TUNER$n"; Drivers = @(); Type = '' })
    Set-List $ui.GroupList @($script:groups | ForEach-Object { $_.Name }) ($script:groups.Count - 1)
    Show-Group; Show-Bond
} })
$ui.GroupDel.Add_Click({ Invoke-Safely {
    $i = $ui.GroupList.SelectedIndex
    if ($i -lt 0) { return }
    $script:groups.RemoveAt($i)
    Set-List $ui.GroupList @($script:groups | ForEach-Object { $_.Name }) $i
    Show-Group; Show-Bond
} })
function Move-Group([int]$Step) {
    $i = $ui.GroupList.SelectedIndex
    $j = $i + $Step
    if ($i -lt 0 -or $j -lt 0 -or $j -ge $script:groups.Count) { return }
    $g = $script:groups[$i]
    $script:groups.RemoveAt($i)
    $script:groups.Insert($j, $g)
    Set-List $ui.GroupList @($script:groups | ForEach-Object { $_.Name }) $j
    Show-Group
}
$ui.GroupUp.Add_Click({ Invoke-Safely { Move-Group -1 } })
$ui.GroupDown.Add_Click({ Invoke-Safely { Move-Group 1 } })
$ui.DriverAdd.Add_Click({ Invoke-Safely {
    $g = Get-Selected $script:groups $ui.GroupList
    if (-not $g) { return }
    $g.Drivers = @($g.Drivers) + @($ui.Found.SelectedItems | Where-Object { $g.Drivers -notcontains $_ } | ForEach-Object { [string]$_ })
    Show-Group
} })
$ui.DriverRemove.Add_Click({ Invoke-Safely {
    $g = Get-Selected $script:groups $ui.GroupList
    if (-not $g) { return }
    $remove = @($ui.Drivers.SelectedItems | ForEach-Object { [string]$_ })
    $g.Drivers = @($g.Drivers | Where-Object { $remove -notcontains $_ })
    Show-Group
} })
$ui.DirPath.Add_LostFocus({ Invoke-Safely { Update-Found } })
$ui.Browse.Add_Click({ Invoke-Safely {
    $dialog = New-Object System.Windows.Forms.FolderBrowserDialog
    $dialog.SelectedPath = Get-DriverDirectory
    if ($dialog.ShowDialog() -eq 'OK') { $ui.DirPath.Text = $dialog.SelectedPath; Update-Found }
} })

$ui.PubList.Add_SelectionChanged({ if (-not $script:loading) { Invoke-Safely { Show-Publish } } })
$ui.PubName.Add_TextChanged({ if (-not $script:loading) {
    $p = Get-Selected $script:publish $ui.PubList
    if ($p) { $p.Name = $ui.PubName.Text; Update-ListText $ui.PubList $p.Name }
} })
foreach ($k in 'GR', 'BS', 'CS', 'ISDBC', 'J83B') {
    $ui["Kind$k"].Add_Click({ if (-not $script:loading) {
        $p = Get-Selected $script:publish $ui.PubList
        if ($p) { $p.Kinds = @('GR', 'BS', 'CS', 'ISDBC', 'J83B' | Where-Object { $ui["Kind$_"].IsChecked }) }
    } })
}
$ui.PubAdd.Add_Click({ Invoke-Safely {
    $n = 1
    while (@($script:publish | Where-Object { $_.Name -eq "PUBLIC$n" }).Count) { $n++ }
    [void]$script:publish.Add([pscustomobject]@{ Name = "PUBLIC$n"; Kinds = @('GR') })
    Set-List $ui.PubList @($script:publish | ForEach-Object { $_.Name }) ($script:publish.Count - 1)
    Show-Publish; Show-Bond
} })
$ui.PubDel.Add_Click({ Invoke-Safely {
    $i = $ui.PubList.SelectedIndex
    if ($i -lt 0) { return }
    $script:publish.RemoveAt($i)
    Set-List $ui.PubList @($script:publish | ForEach-Object { $_.Name }) $i
    Show-Publish; Show-Bond
} })

$ui.BondList.Add_SelectionChanged({ if (-not $script:loading) { Invoke-Safely { Show-Bond } } })
$ui.BondName.Add_TextChanged({ if (-not $script:loading) {
    $b = Get-Selected $script:bonds $ui.BondList
    if ($b) { $b.Name = $ui.BondName.Text; Update-ListText $ui.BondList $b.Name }
} })
$ui.BondTuners.Add_SelectionChanged({ if (-not $script:loading) {
    $b = Get-Selected $script:bonds $ui.BondList
    if ($b -and $ui.BondTuners.SelectedItem) { $b.Tuners = [string]$ui.BondTuners.SelectedItem }
} })
$ui.BondChannels.Add_TextChanged({ if (-not $script:loading) {
    $b = Get-Selected $script:bonds $ui.BondList
    if ($b) { $b.Channels = $ui.BondChannels.Text.Trim() }
} })
$ui.BondAdd.Add_Click({ Invoke-Safely {
    $tuners = if ($script:groups.Count) { $script:groups[0].Name } else { '' }
    [void]$script:bonds.Add([pscustomobject]@{ Name = 'BS8K'; Tuners = $tuners; Channels = '' })
    Set-List $ui.BondList @($script:bonds | ForEach-Object { $_.Name }) ($script:bonds.Count - 1)
    Show-Bond
} })
$ui.BondDel.Add_Click({ Invoke-Safely {
    $i = $ui.BondList.SelectedIndex
    if ($i -lt 0) { return }
    $script:bonds.RemoveAt($i)
    Set-List $ui.BondList @($script:bonds | ForEach-Object { $_.Name }) $i
    Show-Bond
} })
# 他のタブでグループ名を変えたら、8K の選択肢にも反映する
$ui.Tabs.Add_SelectionChanged({ if ($_.OriginalSource -eq $ui.Tabs -and -not $script:loading) { Invoke-Safely { Show-Bond } } })

$ui.Check.Add_Click({ Invoke-Safely { Test-Names; $ui.Result.Text = Invoke-ServerCheck } })
$ui.Save.Add_Click({ Invoke-Safely { Save-Current } })
$ui.SaveRestart.Add_Click({ Invoke-Safely {
    Test-Names
    $checked = Invoke-ServerCheck
    if ($checked -match '(?m)^エラー' -and (Show-Message "検査でエラーが出ています。このまま保存して再起動しますか?`n`n$checked" 'YesNo' 'Warning') -ne 'Yes') {
        $ui.Result.Text = $checked
        return
    }
    Save-Current
    Restart-Server
} })
$window.Add_Closing({
    if (-not $Screenshot -and (Test-Dirty) -and (Show-Message '保存していない変更があります。閉じますか?' 'YesNo' 'Warning') -ne 'Yes') {
        $_.Cancel = $true
    }
})

# ---- 起動 ----

foreach ($f in @(Find-IniFiles)) { [void]$ui.IniList.Items.Add($f) }
$script:loading = $true
$ui.IniList.SelectedIndex = 0
$script:loading = $false
Open-Ini ([string]$ui.IniList.Items[0])

if ($Screenshot) {
    New-Item -ItemType Directory -Force $Screenshot | Out-Null
    $window.Show()
    $ui.Result.Text = Invoke-ServerCheck
    for ($i = 0; $i -lt $ui.Tabs.Items.Count; $i++) {
        $ui.Tabs.SelectedIndex = $i
        $window.Dispatcher.Invoke([Action] { }, [Windows.Threading.DispatcherPriority]::ApplicationIdle)
        $root = $window.Content
        $width = [int]$root.ActualWidth + 28
        $height = [int]$root.ActualHeight + 28
        $visual = New-Object Windows.Media.DrawingVisual
        $context = $visual.RenderOpen()
        $context.DrawRectangle($window.Background, $null, (New-Object Windows.Rect 0, 0, $width, $height))
        $context.DrawRectangle((New-Object Windows.Media.VisualBrush $root), $null, (New-Object Windows.Rect 14, 14, ($width - 28), ($height - 28)))
        $context.Close()
        $bitmap = New-Object Windows.Media.Imaging.RenderTargetBitmap $width, $height, 96, 96, ([Windows.Media.PixelFormats]::Pbgra32)
        $bitmap.Render($visual)
        $encoder = New-Object Windows.Media.Imaging.PngBitmapEncoder
        $encoder.Frames.Add([Windows.Media.Imaging.BitmapFrame]::Create($bitmap))
        $stream = [IO.File]::Create((Join-Path $Screenshot "tab$($i + 1).png"))
        $encoder.Save($stream)
        $stream.Close()
    }
    $window.Close()
} else {
    [void]$window.ShowDialog()
}
