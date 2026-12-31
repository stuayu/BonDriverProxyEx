# BonDriverProxyEx
- [BonDriverProxyEx](#bondriverproxyex)
	- [ダウンロード](#ダウンロード)
	- [BonDriverProxyExとは](#bondriverproxyexとは)
	- [BonDriverProxyとの設定方法の違い](#bondriverproxyとの設定方法の違い)
		- [1. サーバー側](#1-サーバー側)
		- [2. クライアント側](#2-クライアント側)
	- [スクランブル解除 (B25 / B1 / B61)](#スクランブル解除-b25--b1--b61)
	- [自動更新](#自動更新)
	- [タスクトレイと情報ウィンドウ](#タスクトレイと情報ウィンドウ)
	- [TS を捨てた時の記録 (drop.log)](#ts-を捨てた時の記録-droplog)
	- [サンプル](#サンプル)
	- [ビルド](#ビルド)
- [最後に](#最後に)
	- [LICENSE](#license)
	- [更新履歴](#更新履歴)

## ダウンロード
GitHub Releases のタグ付きリリースから、以下の 4 種の zip を配布しています。
ビルドは `.github/workflows/build.yml` の `build`（x64 / Win32 × Release / Release_DLL / Debug / Debug_DLL）と `release`（タグ時に Release / Release_DLL のみ zip 化）が生成します。

| ファイル | プラットフォーム | B25 | B61 | 備考 |
| --- | --- | --- | --- | --- |
| `BonDriverProxyEx_x64_Release.zip` | x64 | 埋め込み | `B61Decoder.dll` | |
| `BonDriverProxyEx_x64_Release_DLL.zip` | x64 | 外部 DLL | `B61Decoder.dll` | |
| `BonDriverProxyEx_Win32_Release.zip` | Win32 | 埋め込み | `B61Decoder.dll` | |
| `BonDriverProxyEx_Win32_Release_DLL.zip` | Win32 | 外部 DLL | `B61Decoder.dll` | |

- `Release` は `USE_B61_DECODER_DLL` のみでビルドし、B25 デコーダは `BonDriverProxyEx` に埋め込み、B61 デコーダは同梱の `B61Decoder.dll` を使います。
- `Release_DLL` は `USE_B25_DECODER_DLL` と `USE_B61_DECODER_DLL` の両方でビルドし、B25 も外部 DLL（`B25Decoder.dll` / `libaribb25.dll` / `B1Decoder.dll` / `libaribb1.dll` の順に探索）から読み込みます。これらの DLL は zip に含まれないため、別途用意してください。
- zip にはビルド成果物に加えて `BonDriver_Proxy_Sample.ini`、`BonDriverProxyEx_Sample.ini`、`LICENSE.txt`、`MEMO.txt`、`README.md` を同梱します。
- Debug / Debug_DLL も GitHub Actions でビルドされますが、Releases の zip には含めません。自動更新は UI 付き（非サービス）の Release / Release_DLL 向けです。


## BonDriverProxyExとは
オリジナルのテキストファイルをもとにMarkdown形式に変更しました。  
BonDriverProxyのサーバ側にBonDriver自動選択機能を加えたものです。  
dll側はバイナリ互換なので、BonDriverProxyの物を使用できます。  

<img src="image/image.png" width="50%">

## BonDriverProxyとの設定方法の違い
### 1. サーバー側
まずサーバ側のiniで、  
```ini
[BONDRIVER]  
00=PT-T;BonDriver_PT3-T0.dll;BonDriver_PT3-T1.dll  
01=PT-S;BonDriver_PT3-S0.dll;BonDriver_PT3-S1.dll  
```
の様な感じでチューナ空間とチャンネルの対応が同一のBonDriverを「;」区切りで並べます。  
なので、**グループ名やファイル名に「;」は使えません**  
<br>
- **BonDriverのグループ** は「00」「01」「02」...と言う感じで **「00」からの連番** で定義します。  
<br> 
- (標準では)「00」から「63」までの最大64種類定義できます。  

- 個々のグループのフォーマットは  
「グループ名;ドライバ1;ドライバ2;ドライバ3...」  
と言う感じになります。 

- **グループ名は必須** です。  
なお、1グループに指定できるドライバの数は、(これも標準では)最大63個まで  
- ＃あるいは、グループ名込みでの設定文字列の全体長がMAX_PATH(=260)*4文字まで  
となっています。  

### 2. クライアント側  
クライアント側のiniでは、  
```ini
[OPTION]  
BONDRIVER=PT-T  
```
の様な感じで、サーバ側iniのどのBonDriverグループを使用するか設定します。  
<br>
- 機能の要件上、一つのグループに二つ以上のドライバが設定されている場合、  
基本的には、クライアントからはそれらの内どれが使われるかは制御できなくなります。 

- 一応、グループ名の最後に **「:asc」及び「:desc」** を付けると、サーバ側で設定されている  
当該グループのドライバリストからの、**空きドライバの検索順序** を制御する事はできます。  

- **指定無し** の場合、あるいは **明示的に「:asc」** を指定した場合は、左から検索し、  
「:desc」を指定した場合は、右から検索します。  

- 例えば上記例の場合、  
	```ini
	BONDRIVER=PT-T:desc  
	```
	とした場合、BonDriver_PT3-T0.dllとBonDriver_PT3-T1.dllの両方が空きドライバであった場合、  
	BonDriver_PT3-T1.dllを使用するようになります。 
 
- ただし、あくまでも空きドライバの検索順序なので、空きが無い場合の使用ドライバをどれにするかを  
制御できるものではありません。  

- またこの機能の為、**グループ名として「:asc」もしくは「:desc」で終わる名称は使用できません ** 

<br>

- それら以外の設定は、元のBonDriverProxyと同じです。  
＃iniのファイル名の命名規則も同じで、サーバモジュールの実行ファイルやクライアントモジュールのdllの  
＃ファイル名の拡張子をiniに変更した物です。  
＃例えば、サーバモジュールが「BonDriverProxyEx.exe」なら「BonDriverProxyEx.ini」となります。  
<br>

- グループ内のどのBonDriverを選択するかのアルゴリズムは、  
	- 最初のリクエストではとりあえず可能であれば未使用の物を、それが無理ならなるべくチャンネルロックされていない  
  	物を優先して選択  
	- チャンネル変更時、同一グループの中で、既に目的のチャンネルを開いているのがいたらそれを共有  
  	その際、現在自分が持っているインスタンスは、他者と共有されていない限り開放する  
	- 共有状態からのチャンネル変更時は、最初のリクエストと同じ  
	- チャンネルロックされているインスタンスを共有している時のチャンネル変更は、未使用かチャンネルロックされていない  
  	インスタンスがある場合は使用インスタンスをそっちに切り替えて変更、無い場合は変更できない  

<br>

## スクランブル解除 (B25 / B1 / B61)
サーバー側とクライアント側の両方の ini で有効にした場合にだけ、サーバー側でスクランブル解除を行います（クライアント側 `B25` / `B61` は要求フラグとして送信されます）。

### B25
- サーバー側・クライアント側の `[OPTION] B25`（デフォルト 0）。`STRIP`（デフォルト 1）、`EMM`（デフォルト 0）、`MULTI2ROUND`（デフォルト 4）は `B25` 有効時のみ読み取ります。
- `Release_DLL` / `Debug_DLL` では B25 を外部 DLL から読み込みます。埋め込み版（`Release` / `Debug`）では `BonDriverProxyEx/Cas/` の `cCasDecoder` が B25 と B1 のデコーダを使い分けます。
- 埋め込み版のみ、以下の `[CardReader]` / `[CAS]` を読み取ります。

```ini
[CardReader]
Dll=      ; WinSCard 互換 DLL（空なら OS の WinSCard）。相対パスは ini のあるフォルダ基準
Name=     ; B-CAS カードリーダ名
B1Name=   ; B1 用カードリーダ名

[CAS]
; ONID(16進4桁)TSID(16進4桁)=B25 または B1。FFFF はワイルドカード。未指定は B25
;000AFFFF=B1
```

### B61（BS4K / BS8K の TLV / MMTS）
- サーバー側・クライアント側の `[OPTION] B61`（デフォルト 0）。`Release` / `Release_DLL` / `Debug_DLL`（`USE_B61_DECODER_DLL` 構成）で有効です。`Debug` とサービス版（`*_SVC`）は対応していません。
- `B61Decoder.dll` を `BonDriverProxyEx.exe` と同じフォルダに配置し、`CreateB61Decoder` で読み込みます。`B61` が有効な時だけ `B61_STRIP`（デフォルト 0、TLV の Null パケットを破棄）を読み取ります。

## 自動更新
UI 付き（非サービス）構成で、`BonDriverProxyEx.exe` の `[OPTION]` から読み取ります。

```ini
[OPTION]
AUTO_UPDATE=1          ; 1: 自動で適用 / 0: 確認のみ / -1: 確認しない（デフォルト 1）
UPDATE_CHECK_HOURS=6   ; 確認間隔（時間、デフォルト 6。0 以下は 24、上限は 24*365）
```

- 起動から 30 秒後、以降 `UPDATE_CHECK_HOURS` 時間ごとに GitHub の `stuayu/BonDriverProxyEx` の最新リリースを確認します。タスクトレイ右クリックメニューの「更新の確認」でも手動で確認できます。
- 適用対象は、実行中のプラットフォームと構成に応じた `BonDriverProxyEx_x64|Win32_Release|Release_DLL.zip` で、Release の `digest`（`sha256:`）と一致したものだけです。起動に失敗した版は `.update.skip` に控え、次回以降は適用しません。ダウンロードと適用の経過は exe 隣の `.update.log` に記録します。
- `AUTO_UPDATE=1` の場合、新版が見つかったら自動で適用します。接続中のクライアントがある間はダウンロードせず適用を保留し、接続が無くなったら適用します。手動で「更新」する場合は、接続中なら確認ダイアログを出します。
- 適用時は古い exe / `B61Decoder.dll` を `.old` に退避して新しい版に差し替え、起動して設定を読み終えたことを合図（30 秒以内）を確認してから旧プロセスを終了します。合図が来なければ新しい版を終了して退避しておいた版に戻します。手動適用は接続があっても適用します（`force`）。
- 更新直後に起動した版が 3 秒以内に待ち受けを開始できなければ、起動失敗として古い版（`.old`）に戻し直して再起動します（その版は `.update.skip` に控えます）。

## タスクトレイと情報ウィンドウ
- タスクトレイのアイコンを左クリックすると、タスクトレイのポップアップを開きます（もう一度クリックで閉じます）。ポップアップは 1 秒ごとに更新し、待ち受けアドレス、接続台数、更新状態を表示します。
- ポップアップの接続一覧は、接続ごとの相手アドレス、BonDriver、チャンネル、信号レベル（dB）、受信レート（Mbps）、送信ドロップ数、破棄回数を表示します。接続はあるが一覧に出ない分は「選局前の接続」として台数を表示します。新版がある場合は「更新」ボタンを押せます。
- タスクトレイのツールチップにも接続台数を 2 秒ごとに表示します。右クリックメニューからは情報ウィンドウの表示/非表示、ini の再読み込み、更新の確認、終了ができます。
- 情報ウィンドウ（MainView）にも、接続ごとの信号レベル、受信レート、送信ドロップ数、破棄回数を表示します。クライアント側の `eGetClientInfo`（`Signal` / `Rx` / `SendDrop` / `Discard`）にも同じ値が出ます。

## TS を捨てた時の記録 (drop.log)
サーバー側（`BonDriverProxyEx`）とクライアント側（`BonDriver_Proxy`）で、TS を黙って捨てた箇所を、各モジュール（exe / dll）隣の `<モジュール名>.drop.log` に追記します。記録するのは、サーバ側・クライアント側の FIFO が満杯で落とした TS と、クライアントの TS キューが満杯で古い TS を落としたもので、1 サイトにつき最大 10 秒に 1 回だけ書き込みます。大きな `GetTsStream` の戻り値は 1.1.7.0 から分割して順に送るため、サイズ超過で捨てることはありません。

## サンプル
クライアント用iniファイル: [BonDriver_Proxy_Sample.ini](./BonDriver_Proxy_Sample.ini)  
サーバ用iniファイル: [BonDriverProxyEx_Sample](./BonDriverProxyEx_Sample.ini)  
クライアント用BonDriver_Proxyリポジトリ(fork版): [BonDriverProxy](https://github.com/stuayu/BonDriverProxy)

## ビルド
Visual Studio の `BonDriverProxyEx.sln`（`v143`、Windows 10 SDK）からビルドできます。`.github/workflows/build.yml` の手順に合わせると、以下になります。

1. libaribb25 を取得する。GitHub Actions と同じ [`tsukumijima/libaribb25`](https://github.com/tsukumijima/libaribb25) のコミット `0676da1cb1e43792555e127a6c062363af7d35c7` を checkout し、その `aribb25` フォルダの中身を、このリポジトリの `BonDriverProxyEx/aribb25/` にコピーします。
2. `Release` / `Release_DLL` / `Debug_DLL` では B61 用の `B61Decoder.dll` が必要です。GitHub Actions では private リポジトリ `stuayu/B61Decoder` の `native/` を CMake（`Visual Studio 18 2026`）でビルドし、`B61Decoder/build/<Debug|Release>/B61Decoder.dll` を `BonDriverProxyEx/<Platform>/<Configuration>/` にコピーします。`B61DECODER_TOKEN`（`stuayu/B61Decoder` の読み取り権限を持つ PAT）を Secret に設定する必要があります。

構成の違いは `BonDriverProxyEx/BonDriverProxyEx.vcxproj` の定義で、以下が該当します。

- `Debug` / `Release`：B25 埋め込み。`Release` は `USE_B61_DECODER_DLL`。
- `Debug_DLL` / `Release_DLL`：`USE_B25_DECODER_DLL` と `USE_B61_DECODER_DLL`（B25 / B61 とも外部 DLL）。
- `Debug_SVC` / `Release_SVC`：`BUILD_AS_SERVICE`（UI なし。自動更新・タスクトレイ・情報ウィンドウなし）。

[MEMO.txt](./MEMO.txt) も参照ください。

# 最後に
こんな感じでしょうか？他にあるかな…  
ぶっちゃけ自分でも書いてて訳がわからなくなってますが、実際テストパターンの網羅性にイマイチ自信が持ててないので、  
何かしらバグがある可能性は高めです。  
よっしゃテストしたるわ、という方がいたら追試していただけたらと思います。  
<br>

## LICENSE
MITライセンスとします。
LICENSE.txt参照。

Jun/10/2014 unknown <unknown_@live.jp>

## 更新履歴
- version 1.1.7.0 (Dec/31/2026)
	- 自動更新を追加した（`AUTO_UPDATE` / `UPDATE_CHECK_HOURS`、起動失敗時は前の版へ戻る）
	- タスクトレイのポップアップを追加した（接続台数・接続一覧・更新状態）
	- TS を黙って捨てた箇所を `<モジュール名>.drop.log` に記録するようにした
	- `GetTsStream` が大きなデータを返すと全部捨てていたのを、分割して順に送るようにした

- version 1.1.6.9 (Dec/30/2026)
	- 情報ウィンドウを Windows 11 風の描画に刷新した
	- 情報ウィンドウの監視表示を追加した（信号・受信 Mbps・送信ドロップ・破棄）
	- 情報ウィンドウの監視値の描画で解放済みの文字列を参照して落ちる不具合を修正した
	- B1 対応（`[CardReader]` / `[CAS]`、tsukumijima 版 libaribb25）と B61（BS4K / BS8K）対応を追加した
	- B25 モジュールの解放・排他・入力値の不具合を修正した
	- チューナの使用枠とモジュールが解放されず、別チャンネルの選局が同じチューナになる不具合を修正した
	- チャンネル名の表示に対応した
	- サーバ側でクライアントのロック優先度を表示できるようにした

- version 1.1.6.8 (Jan/27/2024)
	- タスクバーのアイコンの色を指定できるようにした
	- GitHub Actions でのビルド・公開に対応した

- version 1.1.6.7 (Oct/29/2023)
	- Debug ログを ProxyEx 起動中に参照できない問題を修正した
	- ウィンドウ名を Infomation から実行ファイル名を表示するようにした
	- DLL インポートの名前を追加した

- version 1.1.6.6 (Aug/07/2016)
	- サーバ側にクライアントの接続状況を確認できるコマンドを追加した

- version 1.1.6.5 (Jan/17/2016)
	- 接続中のクライアントがいる場合はスリープを抑止するようにした

- version 1.1.6.4 (Nov/01/2015)
	- サーバ側の待ち受けIPアドレスを複数指定可能(ただし最大8つまで)にした

- version 1.1.6.3 (Sep/15/2015)
	- チャンネル変更を行う際に、その時点でのインスタンスがそのリクエストを出したクライアントに対して  
	  ロックされていなかった場合はそのままチャンネル変更していたのを、別インスタンスの最大優先度が  
	  現在のインスタンスの最大優先度よりも低かった場合にはそちらを選択するようにした  

- version 1.1.6.2 (Sep/13/2015)
	- サーバ側のTSパージ処理は実質不要なので簡素化した  
	  ＃TVTestはSetChannel()の前にPurgeTsStream()を呼ぶが、Ex版の場合はそのSetChannel()で別インスタンスを  
	  ＃使用するようになるかもしれないので、変更前インスタンスのTSデータをパージする必要は全く無い場合がある  
	  ＃この為、Ex版ではこの変更は特に都合が良い  

- version 1.1.6.1 (Sep/09/2015)
	- 排他ロックの先行優先に関して、2番手以降の排他権の獲得順序を厳密に要求順にした  

- version 1.1.6.0 (Sep/05/2015)
	- チャンネルロック機能で先行優先の排他ロックを可能にした  
	  ＃ついでに設定方式を数値による優先度指定方式にした  

- version 1.1.5.5 (May/07/2015)
	- サービス登録できるバージョンを追加した  
	- プロセスとスレッドの優先度を設定できるようにした  
	- UI有りバージョンにini再読み込み機能を追加した  
	- UI有りバージョンの情報窓を標準の閉じる操作で非表示にできるようにした  

- version 1.1.5.4 (May/06/2015)
	- タスクトレイから終了と接続クライアント情報の表示/非表示が出来るだけのUIを追加した  

- version 1.1.5.3 (Feb/23/2015)
	- BonDriverに対して実際にSetChannel()が行われた場合、それ以降に送信されるTSバッファとCNR値は、  
	  確実にチャンネル変更後に取得した物になるようにした  
	  ＃もっとも、結局はその先のBonDriver次第ではある  
	- TsReader()で使用する各変数を構造体にまとめた  

- version 1.1.5.2 (Feb/18/2015)
	- 特定条件において、ロック権を持っていないクライアントインスタンスの保持チャンネルと  
	  実際に選局されているチャンネルとの間にズレが生じる場合があったのを修正  

- version 1.1.5.1 (Feb/02/2015)
	- COMを使用するBonDriverへの対策を追加  
	  ＃BonDriverによっては内部でCOMの初期化/終了処理を行う物があるが、使い方によっては  
	  ＃初期化は呼ばれても終了処理が呼ばれない場合がある為、COMの初期化/終了処理を  
	  ＃サーバプロセス側で行っておくようにした  

- version 1.1.5.0 (Jan/30/2015)
	- サーバ側で一旦ロードしたBonDriverを、使用クライアントがいなくなった時にFreeLibrary()するのを  
	  許可しない設定を追加  

- version 1.1.4.11 (Jan/29/2015)
	- 通るべきCloseTuner()を通らないコードパスがあったのを修正  

- version 1.1.4.10 (Jan/28/2015)
	- BonDriverインスタンスを共有している複数のクライアントがほぼ同時にCloseTuner()した場合に、  
	  解放済みメモリにアクセスしてしまう場合があったのを修正  

- version 1.1.4.9 (Jan/28/2015)
	- Ex版のサーバに対してほぼ同時に複数のクライアントが接続してきた場合に、同一のBonDriverインスタンスに対して  
	  複数のTS配信スレッドをつくってしまう場合があったのを修正  

- version 1.1.4.8 (Jan/26/2015)
	- IBonDriver::Release()内部でのAccess Violation等の発生を無視する設定を追加

- version 1.1.4.7 (Dec/23/2014)
	- あるBonDriverグループに未使用BonDriverが無い状態で当該グループに更に使用要求が来た場合に、  
	  グループのBonDriverインスタンスにチャンネルロックされていない物が複数ある場合は、それらの中で  
	  ロード時刻あるいは使用要求時刻がもっとも古い物を、新規使用要求へのBonDriverインスタンスとして  
	  割り当てるようにした  

- version 1.1.4.6 (Dec/19/2014)
	- IPv6に対応した  
	- ホスト名として許可する長さを63文字以下から255文字以下にした  
	- サーバ側のlistenソケットのオプションをSO_EXCLUSIVEADDRUSEに変更した(winsockの仕様への対応)  
	- その他ロジックは変更無しでのソースコード整形  

- version 1.1.4.5 (Nov/21/2014)
	- あるBonDriverインスタンスをCloseTuner()する際はTS読み出しスレッドを必ず停止させておくようにした  
	- あるBonDriverインスタンスがCloseTuner()時に、チューナのオープン状態フラグが正しく反映されない  
	  パターンがあるのを修正  
	- レアケースだけどデッドロックするパターンへの対策を追加  
	- iniファイルが存在しなかった場合はエラーになるようにした  

- version 1.1.4.4 (Oct/17/2014)
	- OpenTuner()の呼び出しが完了した後、指定時間ディレイさせる事ができる機能を追加  
	  ＃BonDriver_PT(正確には、PT1/2-SDKを使用するBonDriver)へのad-hoc対応  
	  使用する場合は、サーバ側のiniの[OPTION]に追加で、  
	  ```ini
	  OPENTUNER_RETURN_DELAY=10
	  ```
	  の様な形で指定(単位はms)

- version 1.1.4.3 (Oct/11/2014)
	- 空きドライバの検索順序設定機能を追加

- version 1.1.4.2 (Aug/28/2014)
	- 受信スレッドの冗長なチェックを削除  
	- delete対象として、NULLでない場合が大半の物に付いてはNULLチェック削除  
	- delete後、即スコープを抜けるなどでNULLクリアが不要な物はNULLクリア削除  
	- その他ロジックは変更無しでのソースコード整形  

- version 1.1.4.0 (Jul/04/2014)
	- サーバ側のTSストリーム配信時のロック処理をロードしたBonDriverのインスタンス毎にグループ分けした  
	  これにより、グローバルなインスタンスリストのロックや他のBonDriverインスタンスのTSストリーム配信処理の影響を  
	  受けなくなるのと、個々のクライアントへのTSパケット作成時にロック及び比較処理が不要になる  
	- サーバ側のグローバルなインスタンスロック処理を厳密に行うのをデフォルトにした  
	  ＃詳細はBonDriverProxyの方のReadMe.txt参照  
	- チャンネル変更を行った際に、その対象BonDriverインスタンスを共有しているインスタンスが保持している  
	  スペース/チャンネル情報を更新していなかったのを修正  

- version 1.1.2.0 (Jun/19/2014)
	- SetChannel()内で、GetTsStream()でアプリに返したバッファを解放してしまうBonDriverを読み込んだ場合、  
	  タイミングが悪いと解放後メモリにアクセスしてしまう可能性があったのに対応  
	- その他ロジックは(ほぼ)変更無しでのソースコード整形  

- version 1.1.1.0 (Jun/10/2014)
	- 初版リリース
