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
GitHub Releases で、次の4種類の zip を配布しています。
GitHub Actions（`.github/workflows/build.yml`）が x64 と Win32 の Release / Release_DLL / Debug / Debug_DLL をビルドし、タグを push したときに Release と Release_DLL だけを zip にします。

| ファイル | プラットフォーム | B25 | B61 | 備考 |
| --- | --- | --- | --- | --- |
| `BonDriverProxyEx_x64_Release.zip` | x64 | 埋め込み | `B61Decoder.dll` | |
| `BonDriverProxyEx_x64_Release_DLL.zip` | x64 | 外部 DLL | `B61Decoder.dll` | |
| `BonDriverProxyEx_Win32_Release.zip` | Win32 | 埋め込み | `B61Decoder.dll` | |
| `BonDriverProxyEx_Win32_Release_DLL.zip` | Win32 | 外部 DLL | `B61Decoder.dll` | |

- `Release` は `USE_B61_DECODER_DLL` だけを定義してビルドします。B25 デコーダは `BonDriverProxyEx` に埋め込み、B61 デコーダには同梱の `B61Decoder.dll` を使います。
- `Release_DLL` は `USE_B25_DECODER_DLL` と `USE_B61_DECODER_DLL` の両方でビルドし、B25 のデコーダも外部 DLL から読み込みます。`B25Decoder.dll`、`libaribb25.dll`、`B1Decoder.dll`、`libaribb1.dll` の順に探します。これらの DLL は zip に含まれないので、別に用意してください。
- zip にはビルド成果物に加えて `BonDriver_Proxy_Sample.ini`、`BonDriverProxyEx_Sample.ini`、`LICENSE.txt`、`MEMO.txt`、`README.md` を同梱します。
- 自動更新は UI 付き（サービスではない）の Release / Release_DLL で使えます。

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

- またこの機能の為、**グループ名として「:asc」もしくは「:desc」で終わる名称は使用できません** 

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
サーバー側とクライアント側の両方の ini で有効にした場合にだけ、サーバー側でスクランブルを解除します。クライアント側の `B25` / `B61` は、解除の要求としてサーバーへ送られます。

### B25
- サーバー側とクライアント側の `[OPTION] B25` で指定します（デフォルト 0）。`STRIP`（デフォルト 1）、`EMM`（デフォルト 0）、`MULTI2ROUND`（デフォルト 4）は、`B25` が有効なときだけ読み取ります。
- `Release_DLL` / `Debug_DLL` は B25 のデコーダを外部 DLL から読み込みます。埋め込み版（`Release` / `Debug`）では、`BonDriverProxyEx/Cas/` の `cCasDecoder` が B25 と B1 のデコーダを使い分けます。
- `[CardReader]` と `[CAS]` は、埋め込み版だけが読み取ります。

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
- サーバー側とクライアント側の `[OPTION] B61` で指定します（デフォルト 0）。`Release` / `Release_DLL` / `Debug_DLL`（`USE_B61_DECODER_DLL` 構成）で有効です。`Debug` とサービス版（`*_SVC`）は対応していません。
- `B61Decoder.dll` を `BonDriverProxyEx.exe` と同じフォルダに配置し、`CreateB61Decoder` で読み込みます。`B61_STRIP`（デフォルト 0）は `B61` が有効なときだけ読み取り、1にすると TLV の Null パケットを破棄します。

## 自動更新
UI 付き（サービスではない）構成の `BonDriverProxyEx.exe` が、次の設定を `[OPTION]` から読み取ります。

```ini
[OPTION]
AUTO_UPDATE=1          ; 1: 自動で適用 / 0: 確認のみ / -1: 確認しない（デフォルト 1）
UPDATE_CHECK_HOURS=6   ; 確認間隔（時間、デフォルト 6。0 以下は 24、上限は 24*365）
```

- 起動の30秒後と、その後 `UPDATE_CHECK_HOURS` 時間ごとに、GitHub の `stuayu/BonDriverProxyEx` の最新リリースを確認します。タスクトレイの右クリックメニューにある「更新の確認」でも確認できます。
- 実行中のプラットフォームと構成に合う zip（`BonDriverProxyEx_<x64またはWin32>_<ReleaseまたはRelease_DLL>.zip`）をダウンロードし、リリースの `digest`（`sha256:`）と一致した場合だけ適用します。起動に失敗した版は `.update.skip` に控え、次からは適用しません。確認と適用の結果は、exe の隣の `.update.log` に記録します。
- `AUTO_UPDATE=1` では、新しい版が見つかると自動で適用します。クライアントが接続している間はダウンロードせずに待ち、接続がなくなったら適用します。手動の「更新」は確認ダイアログで承諾すれば接続中でも適用します。
- 適用するときは、古い exe と `B61Decoder.dll` を `.old` に退避して新しい版に差し替え、新しい版を起動します。設定を読み終えた合図が30秒以内に届けば、古いプロセスを終了します。届かなければ新しい版を終了し、退避した版に戻します。
- 更新後の版が起動から3秒以内に待ち受けに失敗した場合は、古い版（`.old`）に戻して起動し直し、失敗した版を `.update.skip` に控えます。

## タスクトレイと情報ウィンドウ
- タスクトレイのアイコンを左クリックすると、ポップアップが開きます。もう一度クリックすると閉じます。ポップアップは1秒ごとに更新し、待ち受けアドレス、接続台数、更新の状態を表示します。
- ポップアップの接続一覧は接続ごとの相手アドレス、BonDriver、チャンネル、信号レベル（dB）、受信レート（Mbps）、送信ドロップ数、破棄回数を表示します。接続していても一覧に出ないクライアントは、「選局前の接続」として台数を表示します。新しい版がある場合は「更新」ボタンを押せます。
- タスクトレイのツールチップにも接続台数を 2 秒ごとに表示します。右クリックメニューでは情報ウィンドウの表示と非表示、ini の再読み込み、更新の確認、終了ができます。
- 情報ウィンドウ（MainView）にも、接続ごとの信号レベル、受信レート、送信ドロップ数、破棄回数を表示します。クライアント側の `eGetClientInfo`（`Signal` / `Rx` / `SendDrop` / `Discard`）にも同じ値が出ます。

## TS を捨てた時の記録 (drop.log)
サーバー側（`BonDriverProxyEx`）とクライアント側（`BonDriver_Proxy`）は、TS を捨てると、exe または dll の隣の `<モジュール名>.drop.log` に追記します。記録するのは、サーバー側とクライアント側の FIFO が満杯で捨てた TS と、クライアントの TS キューが満杯で捨てた古い TS です。書き込みは捨てた箇所ごとに10秒に1回までです。1.1.7.0 からは、大きな `GetTsStream` の戻り値を分割して順に送るので、サイズ超過で捨てることはありません。

## サンプル
クライアント用iniファイル: [BonDriver_Proxy_Sample.ini](./BonDriver_Proxy_Sample.ini)  
サーバ用iniファイル: [BonDriverProxyEx_Sample](./BonDriverProxyEx_Sample.ini)  
クライアント用BonDriver_Proxyリポジトリ(fork版): [BonDriverProxy](https://github.com/stuayu/BonDriverProxy)

## ビルド
Visual Studio の `BonDriverProxyEx.sln`（`v143`、Windows 10 SDK）からビルドできます。手順は `.github/workflows/build.yml` に合わせて次のとおりです。

1. libaribb25 を取得します。GitHub Actions と同じ [`tsukumijima/libaribb25`](https://github.com/tsukumijima/libaribb25) のコミット `0676da1cb1e43792555e127a6c062363af7d35c7` を checkout し、その `aribb25` フォルダの中身を、このリポジトリの `BonDriverProxyEx/aribb25/` にコピーします。
2. `Release` / `Release_DLL` / `Debug_DLL` では B61 用の `B61Decoder.dll` が必要です。GitHub Actions では private リポジトリ `stuayu/B61Decoder` の `native/` を CMake（`Visual Studio 18 2026`）でビルドし、`B61Decoder/build/<Debug|Release>/B61Decoder.dll` を `BonDriverProxyEx/<Platform>/<Configuration>/` にコピーします。`B61DECODER_TOKEN`（`stuayu/B61Decoder` の読み取り権限を持つ PAT）を Secret に設定する必要があります。

構成の違いは `BonDriverProxyEx/BonDriverProxyEx.vcxproj` の定義で、以下が該当します。

- `Debug` / `Release` は B25 を埋め込みます。`Release` は `USE_B61_DECODER_DLL` も定義します。
- `Debug_DLL` / `Release_DLL` は `USE_B25_DECODER_DLL` と `USE_B61_DECODER_DLL` を定義し、B25 と B61 の両方に外部 DLL を使います。
- `Debug_SVC` / `Release_SVC` は `BUILD_AS_SERVICE` を定義するサービス版で、自動更新、タスクトレイ、情報ウィンドウがありません。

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
	- TS を捨てた箇所を `<モジュール名>.drop.log` に記録するようにした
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

## 公開名と種類ごとの振り分け (開発中)

複数のチューナーグループを1つの名前にまとめたり、地上波だけを別名で公開したりできます。

```ini
[BONDRIVER]
00=MULTI;BonDriver_MLT1.dll;BonDriver_MLT2.dll
01=TERRA;BonDriver_T1.dll

[PUBLISH]
ALL=GR,BS,CS
TERR=GR
```

- クライアントは `BONDRIVER=ALL` のように公開名を指定します。グループ名を指定する従来の使い方は変わりません。
- チューナーは選局した時点で割り当てます。同じ局を受信中のチューナーがあれば相乗りし、なければ対応する種類が少ないチューナー (地上波専用など) を先に使います。
- グループ間の局は**チャンネル名の一致**で対応付けます。チャンネル一覧は、その種類を持つ最初のグループのものを使います。BonDriver 側のチャンネル名をそろえてください。
- 種類はチューニング空間の名前から判定します。判定できない場合は `[TYPE]` で指定します。
- 判定結果は `<exe名>.ini.route.log` に出力します。
- `[PUBLISH]` を書かなければ、動作は変わりません。
- チャンネル一覧は最初の接続時に読み込みます。ChSet などを変えた場合はサーバーを再起動してください。
- チューナーを他のプロセスと共用していて開けない場合、選局は失敗しますが接続は維持します。理由は `route.log` に残ります。
- 行末の `;` 以降はコメントとして扱います。種類の書き間違いは `route.log` に警告を出します。

### 確認した環境

| 項目 | 内容 |
|---|---|
| OS / CPU / メモリ | Windows 11 Pro (10.0.26300) / Intel Core i3-8100T / 16 GB |
| チューナー | PLEX PX-MLT5PE (px4_drv)、x64 Release 版 |
| 確認したこと | 空間の自動判定、地上波の相乗りと割り当て、CATV (ISDB-C) の受信、接続と切断の繰り返し、数分間の連続受信 |
| 未確認 | BS/CS の受信、地上波専用と衛星専用を分けた構成、J.83B、Release_DLL 版、サービス版 |

## 8K の合成 (開発中)

ケーブルテレビの BS8K のように、1 本の TLV を複数の搬送波 (拡張 TSMF) に分けて送る放送を、サーバー内で 1 本にまとめます。

```ini
[BONDRIVER]
00=PX4-C;BonDriver_A.dll;BonDriver_B.dll;BonDriver_C.dll

[BOND]
; 名前=搬送波を受けるグループ名または公開名;チャンネル,チャンネル,チャンネル
BS8K=PX4-C;29Ch/RAW,30Ch/RAW,31Ch/RAW
```

- チャンネルには、TSMF ヘッダーを含む全スロットをそのまま出すものを指定します (チャンネル名か `空間番号/チャンネル番号`)。並べる順は問いません。
- クライアントは `BONDRIVER=BS8K` で接続し、空間 0 のチャンネル 0 を選局します。出力は生の TLV です。
- 搬送波の数だけチューナーを使います。別のクライアントが同じチャンネルを受けていれば共有します。
- 復号 (B61) は合成の後に掛けます。クライアントが B61 を要求し、`B61=1` の場合です。B25 は掛けません。
- うまく合成できないときは `<ini名>.route.log` に理由を書き、選局し直します。

## ini の検査 (開発中)

```
BonDriverProxyEx.exe --check            ; exe と同じ名前の ini を検査
BonDriverProxyEx.exe --check 別の.ini   ; 指定した ini を検査
```

- ドライバーの読み込みや待ち受けはしないので、動作中でも実行できます。
- 行番号と直し方を表示します。終了コードは 0 (エラーなし) / 1 (エラーあり) / 2 (ini が読めない) です。
- PowerShell では `.\BonDriverProxyEx.exe --check | Out-String` のようにパイプすると、結果と終了コードを受け取れます。
- サーバーの起動時と「ini再読み込み」でも検査します。問題があれば通知を出し、`<ini名>.check.log` に書きます。起動は止めません。

## 設定画面 (開発中)

Windows では、exe と同じフォルダーにある `設定.bat` をダブルクリックすると、ini を画面で編集できます。

- チューナー: グループの追加と削除、フォルダーにある BonDriver の登録
- 公開名: 配る放送の種類をチェックで選択
- 8K: 搬送波と、受けるグループの指定
- 詳細: 待ち受けアドレス、ポート、スクランブル解除、自動更新、優先度

ポートは `PORT=1192,1193` のように複数指定できます。1 つのサーバーが全部のポートで同じグループを受け付けるので、複数に分けていたサーバーをまとめても、クライアントの設定を変えずに済みます。

ほかのサーバーへ中継する構成では `CREATE_TIMEOUT=10` を指定してください。返事をしない中継先があっても、待つのは 10 秒だけで、ほかのグループは使い続けられます (接続したあとに中継先が止まった場合は対象外です)。

処理の排他はグループ単位です (`GROUP_LOCK=1`、既定)。選局に時間がかかるチューナーや、接続後に返事が止まった中継先があっても、待たされるのはそのグループだけです。同じ BonDriver ファイルを並べたグループ同士は 1 つにまとめ、`[PUBLISH]` を使う場合は全グループが 1 つになります。複数のグループの BonDriver を同時に呼ぶと不具合が出る場合は、`GROUP_LOCK=0` でサーバー全体を 1 つずつ順に処理する従来の動作に戻せます。

「検査する」はサーバーの `--check` をそのまま使います。保存すると、元の内容を `ini 名.bak-日時` に残します。コメントと、画面にない項目は変わりません。
Windows PowerShell 5.1 か PowerShell 7 で動きます。自動更新は exe と DLL だけを入れ替えるので、更新で使い始めた場合は、リリースの zip から `設定.bat`、`Settings.ps1`、`IniDocument.ps1` を exe の場所にコピーしてください。

Linux では `linux/settings.sh` を実行すると、端末のメニューで同じ項目を編集できます (引数で ini を指定できます。省略すると、スクリプトと同じ場所の `BonDriverProxyEx.ini`)。

## Linux (開発中)

画面なしのサーバー `BonDriverProxyEx` と、クライアント `BonDriver_Proxy.so` をビルドできます。ini の書き方は Windows と同じです。

```sh
make -C linux        # ビルド
make -C linux test   # ダミードライバーを使った通し試験 (python3 が必要)
```

- チューナーは Linux 版 BonDriver (`.so`) 経由で使います。
- B25 / B61 のデコーダーは外部の共有ライブラリを読み込む方式です。Linux での動作は未確認です。
- 自動更新、タスクトレイ、画面表示はありません。

### 検証環境

| 項目 | 内容 |
|---|---|
| OS | Red Hat Enterprise Linux 9.9 (kernel 5.14.0) |
| CPU | Intel Core i3-6100T (x86_64) |
| メモリ | 16 GB |
| コンパイラ | GCC 11.5.0 |
| チューナー | なし |
| 確認した範囲 | ビルド、ダミードライバーを使った接続・チャンネル一覧・選局・受信データの連続性 |
| 未確認 | 実チューナーでの受信、B25 / B61 の復号、複数クライアント、再接続 |
