#!/bin/bash
# settings.sh のテストです。失敗したら最初の時点で終了します。
export LC_ALL=C

fail() {
    printf '失敗しました: %s\n' "$1" >&2
    exit 1
}

TMP=$(mktemp -d) || exit 1
trap 'rm -rf "$TMP"' EXIT
TEST_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
SCRIPT_DIR=$(CDPATH= cd -- "$TEST_DIR/.." && pwd)

make_hand_ini() {
    # $1 = 出力先
    printf '%s\n' \
        '; テスト用コメントです。' \
        '[OPTION]' \
        'ADDRESS=127.0.0.1' \
        'PORT=1192' \
        'B25=1' \
        'B61=0' \
        'UNKNOWN_KEY=keepme' \
        '' \
        '[BONDRIVER]' \
        '; グループのコメントです。' \
        '00=GroupA;BonDriver_A.so' \
        '01=GroupB;BonDriver_B.so' \
        '' \
        '[PUBLISH]' \
        'OldPublish=GR' \
        '' \
        '[BOND]' \
        '' \
        '[EXTRA]' \
        'Foo=Bar' > "$1"
}

make_dummy_drivers() {
    # $1 = ディレクトリ
    touch "$1/BonDriver_A.so" "$1/BonDriver_B.so" "$1/BonDriver_C.so" "$1/BonDriver_ProxyX.so"
}

# --- 1. グループの追加と削除による繰り上げ、保存とバックアップ ---
D1="$TMP/t1"; mkdir -p "$D1"
make_hand_ini "$D1/test.ini"; make_dummy_drivers "$D1"
grep '^;' "$D1/test.ini" > "$D1/comments.before"
printf '%s\n' '1' '2' 'NewGroup' '1 3' '0' '1' '3' '1' '0' '6' '0' | timeout 10 bash "$SCRIPT_DIR/settings.sh" "$D1/test.ini" > "$D1/out.log" 2>&1 || fail 'グループ追加・削除の実行に失敗しました'
grep -q '^00=GroupB;BonDriver_B\.so$' "$D1/test.ini" || fail '削除後に 00 へ繰り上がっていません'
grep -q '^01=NewGroup;BonDriver_A\.so;BonDriver_C\.so$' "$D1/test.ini" || fail '追加したグループが正しくありません'
if grep -q 'GroupA' "$D1/test.ini"; then fail 'GroupA が削除されていません'; fi
grep '^;' "$D1/test.ini" > "$D1/comments.after"
diff "$D1/comments.before" "$D1/comments.after" > /dev/null || fail 'コメント行が保持されていません'
grep -q '^UNKNOWN_KEY=keepme$' "$D1/test.ini" || fail '未知のキーが保持されていません'
grep -q '^\[EXTRA\]$' "$D1/test.ini" || fail '未知のセクションが保持されていません'
ls "$D1"/test.ini.bak-* > /dev/null 2>&1 || fail 'バックアップが作成されていません'
printf 'ok: グループの追加・削除・繰り上げ・保存\n'

# --- 2. 公開名と 8K合成の追加・削除 ---
D2="$TMP/t2"; mkdir -p "$D2"
make_hand_ini "$D2/test.ini"
printf '%s\n' '2' '2' 'NewPub' 'GR,BS' '0' '2' '3' '1' '0' '3' '2' 'Bond1' 'NewPub' '29Ch/RAW,30Ch/RAW,3/454' '0' '6' '0' | timeout 10 bash "$SCRIPT_DIR/settings.sh" "$D2/test.ini" > "$D2/out.log" 2>&1 || fail '公開名・8K合成の実行に失敗しました'
grep -q '^NewPub=GR,BS$' "$D2/test.ini" || fail '公開名が追加されていません'
if grep -q '^OldPublish=' "$D2/test.ini"; then fail '公開名が削除されていません'; fi
grep -q '^Bond1=NewPub;29Ch/RAW,30Ch/RAW,3/454$' "$D2/test.ini" || fail '8K合成が追加されていません'
printf 'ok: 公開名と 8K合成\n'

# --- 3. PORT の変更（不正な値からの再入力を含む） ---
D3="$TMP/t3"; mkdir -p "$D3"
tr -d '\r' < "$SCRIPT_DIR/../BonDriverProxyEx_Sample.ini" > "$D3/sample.ini"
printf '%s\n' '4' '2' '99999' '2000' '0' '6' '0' | timeout 10 bash "$SCRIPT_DIR/settings.sh" "$D3/sample.ini" > "$D3/out.log" 2>&1 || fail 'PORT の変更に失敗しました'
grep -q '^PORT=2000$' "$D3/sample.ini" || fail 'PORT が変更されていません'
grep -q '^B25=1$' "$D3/sample.ini" || fail 'B25 が保持されていません'
grep -q '^\[BONDRIVER\]$' "$D3/sample.ini" || fail 'BONDRIVER セクションが保持されていません'
printf 'ok: PORT の変更\n'

# --- 4. 保存せずに終了したらファイルは変わらない ---
D4="$TMP/t4"; mkdir -p "$D4"
make_hand_ini "$D4/test.ini"; cp "$D4/test.ini" "$D4/orig.ini"
printf '%s\n' '4' '2' '3000' '0' '0' 'y' | timeout 10 bash "$SCRIPT_DIR/settings.sh" "$D4/test.ini" > "$D4/out.log" 2>&1 || fail '保存なし終了の実行に失敗しました'
diff "$D4/orig.ini" "$D4/test.ini" > /dev/null || fail '保存なしでファイルが変わっています'
printf 'ok: 保存なし終了\n'

# --- 5. EOF では止まらない ---
D5="$TMP/t5"; mkdir -p "$D5"
make_hand_ini "$D5/test.ini"
printf '' | timeout 5 bash "$SCRIPT_DIR/settings.sh" "$D5/test.ini" > "$D5/out.log" 2>&1
[ $? -eq 0 ] || fail 'EOF で終了コードが 0 ではありません'
printf 'ok: EOF\n'

# --- 6. CRLF が保持される ---
D6="$TMP/t6"; mkdir -p "$D6"
make_hand_ini "$D6/test.ini"
sed -e 's/$/\r/' "$D6/test.ini" > "$D6/crlf.ini" && mv "$D6/crlf.ini" "$D6/test.ini"
printf '%s\n' '2' '2' 'CRLFPub' 'CS' '0' '6' '0' | timeout 10 bash "$SCRIPT_DIR/settings.sh" "$D6/test.ini" > "$D6/out.log" 2>&1 || fail 'CRLF の実行に失敗しました'
grep -q $'\r' "$D6/test.ini" || fail 'CRLF が保持されていません'
if grep -q '^CRLFPub=CS$' "$D6/test.ini"; then fail 'CRLF 行の判定が想定と異なります'; fi
grep -q $'CRLFPub=CS\r$' "$D6/test.ini" || fail '追加した行が CRLF になっていません'
printf 'ok: CRLF\n'

# --- 7. 存在しない ini を作成できる ---
D7="$TMP/t7"; mkdir -p "$D7"
printf '%s\n' 'y' '6' '0' | timeout 10 bash "$SCRIPT_DIR/settings.sh" "$D7/new.ini" > "$D7/out.log" 2>&1 || fail '新規作成に失敗しました'
grep -q '^PORT=1192$' "$D7/new.ini" || fail '新規作成の PORT が正しくありません'
grep -q '^\[BONDRIVER\]$' "$D7/new.ini" || fail '新規作成に BONDRIVER がありません'
printf 'ok: 新規作成\n'

# --- 8. コメント行は項目にしない。番号の抜け、相対 DIR_PATH、追加位置、控え ---
D8="$TMP/t8"; mkdir -p "$D8/drv"
printf '%s\n' '[BONDRIVER]' '02=Keep;BonDriver_K.so' 'DIR_PATH=drv' '' '; 次の説明' '[PUBLISH]' '; Old=GR' 'Real=GR' '' '; 8K の説明' '[BOND]' '; BS8K=Keep;a,b' > "$D8/test.ini"
make_dummy_drivers "$D8/drv"
printf '%s\n' '2' '3' '1' '0' '1' '2' 'Added' '1' '0' '6' '6' '4' '2' '2001' '0' '6' '4' '2' '2002' '0' '6' '0' |
    timeout 10 bash "$SCRIPT_DIR/settings.sh" "$D8/test.ini" > "$D8/out.log" 2>&1 || fail '8 の実行に失敗しました'
grep -q '^; Old=GR$' "$D8/test.ini" || fail 'コメント行が削除されました'
if grep -q '^Real=' "$D8/test.ini"; then fail 'コメント行を項目として数えています'; fi
grep -q '^00=Keep;BonDriver_K\.so$' "$D8/test.ini" || fail '番号に抜けがある行が失われました'
grep -q '^01=Added;BonDriver_A\.so$' "$D8/test.ini" || fail '相対 DIR_PATH の BonDriver を追加できません'
awk '/^\[OPTION\]/ { o = 1 } /^PORT=2002$/ { p = o } END { exit !p }' "$D8/test.ini" || fail 'PORT が OPTION にありません'
[ "$(ls "$D8"/test.ini.bak-* | wc -l)" -eq 3 ] || fail '控えが上書きされたか、変更なしで作られました'
grep -q '^02=Keep;' "$D8"/test.ini.bak-????????-?????? || fail '最初の控えが元の内容ではありません'
printf 'ok: コメントと番号と控え\n'

# --- 9. グループの間のコメントは、そのグループと一緒に残る ---
D9="$TMP/t9"; mkdir -p "$D9"
printf '%s\n' '[BONDRIVER]' '; head' '00=A;a.so' '; about B' '01=B;b.so' '; about C' '02=C;c.so' 'OTHER=1' > "$D9/test.ini"
make_dummy_drivers "$D9"
printf '%s\n' '1' '3' '1' '2' 'D' '1' '0' '6' '0' | timeout 10 bash "$SCRIPT_DIR/settings.sh" "$D9/test.ini" > "$D9/out.log" 2>&1 || fail '9 の実行に失敗しました'
printf '%s\n' '[BONDRIVER]' '; head' '; about B' '00=B;b.so' '; about C' '01=C;c.so' '02=D;BonDriver_A.so' 'OTHER=1' | diff - "$D9/test.ini" > /dev/null || fail 'コメントの位置が崩れています'
printf 'ok: グループ間のコメント\n'

printf '%s\n' 'settings tests passed'
