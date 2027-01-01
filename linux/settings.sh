#!/bin/bash
# BonDriverProxyEx.ini 設定編集メニューです。
# ini に日本語の別の文字コードが混じっていても、awk や sed がバイトのまま扱えるようにします。
export LC_ALL=C

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)

if [ $# -ge 1 ]; then
    INI_FILE=$1
else
    INI_FILE="$SCRIPT_DIR/BonDriverProxyEx.ini"
fi

TMP_BASE=$(mktemp -d) || exit 1
WORK="$TMP_BASE/work.ini"
CHECK_TMP=
trap 'rm -rf "$TMP_BASE"; [ -z "$CHECK_TMP" ] || rm -f "$CHECK_TMP"' EXIT
trap 'exit 0' INT TERM

CRLF=0
DIRTY=0
INI_EXISTS=1

# プロンプトを表示して1行読みます。EOF の場合は保存せず終了します。
ask() {
    printf '%s' "$1"
    if ! IFS= read -r ASK_REPLY; then
        exit 0
    fi
}

# 有効な名前かどうかを調べます。空白・; = [ ] を含んではいけません。
valid_name() {
    case "$1" in
        ''|*[[:space:]]*|*';'*|*'='*|*'['*|*']'*|*$'\n'*)
            return 1
            ;;
    esac
    return 0
}

prompt_name() {
    while :; do
        ask "$1"
        if valid_name "$ASK_REPLY"; then
            PROMPT_VALUE=$ASK_REPLY
            return 0
        fi
        printf '%s\n' '名前が不正です。改めて入力してください。'
    done
}

prompt_yes() {
    ask "$1"
    case "$ASK_REPLY" in
        y|Y|yes|YES|Yes)
            return 0
            ;;
        *)
            return 1
            ;;
    esac
}

# --- ini ファイル操作用の共通処理 ---

# セクションは最初に現れたものだけを扱い、コメント行は項目とみなしません。
AWK_COMMON='
function trim(v) { gsub(/^[[:space:]]+|[[:space:]]+$/, "", v); return v }
function header(l) { return l ~ /^[[:space:]]*\[[^]]*\]/ }
function secname(l) { sub(/^[[:space:]]*\[/, "", l); sub(/\].*$/, "", l); return trim(l) }
function entry(l) { return l !~ /^[[:space:]]*[;#]/ && index(l, "=") > 1 }
function keyof(l) { return trim(substr(l, 1, index(l, "=") - 1)) }
function valof(l) { return trim(substr(l, index(l, "=") + 1)) }
'

# 指定したセクションの全エントリを「キー<TAB>値」で表示します。
list_keys() {
    awk -v sec="$1" "$AWK_COMMON"'
        header($0) { insec = (!seen && toupper(secname($0)) == toupper(sec)); if (insec) seen = 1; next }
        insec && entry($0) { printf "%s\t%s\n", keyof($0), valof($0) }
    ' "$WORK"
}

get_key() {
    list_keys "$1" | KEY="$2" awk -F '\t' 'toupper($1) == toupper(ENVIRON["KEY"]) { print substr($0, length($1) + 2); exit }'
}

key_exists() {
    list_keys "$1" | KEY="$2" awk -F '\t' 'toupper($1) == toupper(ENVIRON["KEY"]) { found = 1 } END { exit(found ? 0 : 1) }'
}

# キーを設定します。なければセクションの最後の項目の直後に追加し、
# セクションがなければ末尾にセクションごと追加します。
set_key() {
    SEC="$1" KEY="$2" VAL="$3" awk "$AWK_COMMON"'
        BEGIN { sec = ENVIRON["SEC"]; key = ENVIRON["KEY"]; val = ENVIRON["VAL"] }
        {
            line[NR] = $0
            if (header($0)) {
                insec = (!seen && toupper(secname($0)) == toupper(sec))
                if (insec) { seen = 1; last = NR }
            } else if (insec && entry($0)) {
                last = NR
                if (!at && toupper(keyof($0)) == toupper(key)) at = NR
            }
        }
        END {
            for (i = 1; i <= NR; i++) {
                if (i == at) print keyof(line[i]) "=" val
                else print line[i]
                if (!at && seen && i == last) print key "=" val
            }
            if (!seen) { print "[" sec "]"; print key "=" val }
        }
    ' "$WORK" > "$WORK.tmp" && mv "$WORK.tmp" "$WORK"
    DIRTY=1
}

del_key() {
    SEC="$1" KEY="$2" awk "$AWK_COMMON"'
        header($0) { insec = (!seen && toupper(secname($0)) == toupper(ENVIRON["SEC"])); if (insec) seen = 1; print; next }
        insec && !done && entry($0) && toupper(keyof($0)) == toupper(ENVIRON["KEY"]) { done = 1; next }
        { print }
    ' "$WORK" > "$WORK.tmp" && mv "$WORK.tmp" "$WORK"
    DIRTY=1
}

# BONDRIVER のグループ行だけを、ENTRIES ファイルの内容に置き換えます。
# コメントや空行は、直後のグループ行と一緒に動かします (グループ名で対応させます)。
rebuild_groups() {
    ENTRIES="$1" awk "$AWK_COMMON"'
        function gname(l,   v) { v = valof(l); sub(/;.*/, "", v); return v }
        BEGIN {
            while ((getline el < ENVIRON["ENTRIES"]) > 0) elist[++n] = el
        }
        {
            line[NR] = $0
            if (header($0)) {
                insec = (!seen && toupper(secname($0)) == "BONDRIVER")
                if (insec) { seen = 1; last = NR }
            } else if (insec && entry($0)) {
                last = NR
                if (keyof($0) ~ /^[0-9][0-9]$/) { at[++m] = NR }
            }
        }
        END {
            for (j = 1; j <= n; j++)
                for (i = 1; i <= m; i++)
                    if (!used[i] && gname(line[at[i]]) == gname(elist[j])) { from[j] = i; used[i] = 1; break }
            i = 1
            for (j = 1; j <= n; j++) {
                if (from[j]) continue
                while (i <= m && used[i]) i++
                if (i <= m) { from[j] = i; used[i] = 1 }
            }
            # 消したグループの前の行は、次に残るグループの前に置く
            orphan = ""
            for (i = 1; i <= m; i++) {
                text = ""
                if (i > 1) for (r = at[i - 1] + 1; r < at[i]; r++) text = text line[r] "\n"
                if (used[i]) { above[i] = orphan text; orphan = "" } else orphan = orphan text
            }
            for (r = 1; r <= NR; r++) {
                if (m && r == at[1]) {
                    for (j = 1; j <= n; j++) { if (from[j]) printf "%s", above[from[j]]; print elist[j] }
                    printf "%s", orphan
                    r = at[m]
                    continue
                }
                print line[r]
                if (!m && seen && r == last) for (j = 1; j <= n; j++) print elist[j]
            }
            if (!seen) { print "[BONDRIVER]"; for (j = 1; j <= n; j++) print elist[j] }
        }
    ' "$WORK" > "$WORK.tmp" && mv "$WORK.tmp" "$WORK"
    DIRTY=1
}

# 番号順のグループの値を 1 行ずつ表示します。
group_values() {
    list_keys BONDRIVER | awk -F '\t' '$1 ~ /^[0-9][0-9]$/' | sort -s -k1,1 | cut -f2-
}

ini_dir() {
    case "$INI_FILE" in
        */*) printf '%s' "${INI_FILE%/*}" ;;
        *) printf '%s' . ;;
    esac
}

# --- 表示用ヘルパー ---

show_bondriver() {
    _dirpath=$(get_key BONDRIVER DIR_PATH)
    printf '%s\n' '--- チューナーグループの一覧です。---'
    _count=0
    _num=0
    while IFS="$(printf '\t')" read -r _k _v || [ -n "$_k" ]; do
        case "$_k" in
            [0-9][0-9])
                _num=$((_num + 1))
                _count=$_count
                _group=${_v%%;*}
                printf '%s: %s=%s\n' "$_num" "$_k" "$_v"
                printf '    グループ名: %s\n' "$_group"
                ;;
            DIR_PATH|dir_path|Dir_Path)
                printf '%s\n' "DIR_PATH=$_v"
                ;;
            *)
                # DIR_PATH 以外の未知のキーは表示しません。
                case "$(printf '%s' "$_k" | tr '[:lower:]' '[:upper:]')" in
                    DIR_PATH) printf '%s\n' "DIR_PATH=$_v" ;;
                esac
                ;;
        esac
    done <<EOF
$(list_keys BONDRIVER)
EOF
    if [ -z "$_dirpath" ]; then
        printf '%s\n' 'DIR_PATH は設定されていません。'
    fi
    printf '%s\n' '--- 以上です。---'
}

show_generic() {
    _sec=$1; _label=$2
    printf '%s\n' "--- $_label の一覧です。---"
    _found=0
    while IFS="$(printf '\t')" read -r _k _v || [ -n "$_k" ]; do
        if [ -n "$_k" ]; then
            printf '%s=%s\n' "$_k" "$_v"
            _found=1
        fi
    done <<EOF
$(list_keys "$_sec")
EOF
    if [ "$_found" = "0" ]; then
        printf '%s\n' '登録はまだありません。'
    fi
    printf '%s\n' '--- 以上です。---'
}

# --- サブメニュー ---

menu_bondriver() {
    while :; do
        printf '%s\n' '1. チューナーグループの一覧を表示します。'
        printf '%s\n' '2. チューナーグループを追加します。'
        printf '%s\n' '3. チューナーグループを削除します。'
        printf '%s\n' '4. DIR_PATH を設定します。'
        printf '%s\n' '0. 戻ります。'
        ask '選択してください: '
        case "$ASK_REPLY" in
            1) show_bondriver ;;
            2) add_bondriver ;;
            3) delete_bondriver ;;
            4) set_dir_path ;;
            0) return 0 ;;
            *) printf '%s\n' '番号が不正です。' ;;
        esac
    done
}

add_bondriver() {
    prompt_name 'グループ名を入力してください: '
    _name=$PROMPT_VALUE
    # 既存のグループ名と重複していないか確認します。
    while :; do
        _dup=0
        while IFS="$(printf '\t')" read -r _k _v || [ -n "$_k" ]; do
            case "$_k" in
                [0-9][0-9])
                    if [ "${_v%%;*}" = "$_name" ]; then _dup=1; fi
                    ;;
            esac
        done <<EOF
$(list_keys BONDRIVER)
EOF
        if [ "$_dup" = "1" ]; then
            printf '%s\n' 'そのグループ名は既に使用されています。'
            prompt_name 'グループ名を入力してください: '
            _name=$PROMPT_VALUE
        else
            break
        fi
    done

    # 既存のグループ数を数えます。
    _count=0
    while IFS="$(printf '\t')" read -r _k _v || [ -n "$_k" ]; do
        case "$_k" in [0-9][0-9]) _count=$((_count + 1)) ;; esac
    done <<EOF
$(list_keys BONDRIVER)
EOF
    if [ "$_count" -ge 64 ]; then
        printf '%s\n' 'グループはこれ以上追加できません。'
        return 0
    fi

    # 検索するディレクトリを決めます。相対指定は ini の場所から数えます。
    _dirpath=$(get_key BONDRIVER DIR_PATH)
    case "$_dirpath" in
        '') _search_dir=$(ini_dir) ;;
        /*) _search_dir=$_dirpath ;;
        *) _search_dir="$(ini_dir)/$_dirpath" ;;
    esac
    [ -d "$_search_dir" ] || _search_dir=$(ini_dir)

    _i=0
    _files=""
    for _f in "$_search_dir"/BonDriver*.so; do
        [ -f "$_f" ] || continue
        case "$(basename "$_f")" in
            BonDriver_Proxy*) continue ;;
        esac
        _i=$((_i + 1))
        printf '%s: %s\n' "$_i" "$(basename "$_f")"
        _files="$_files$_i $(basename "$_f")\n"
    done
    if [ "$_i" -eq 0 ]; then
        printf '%s\n' 'BonDriver のファイルが見つかりませんでした。'
        return 0
    fi

    while :; do
        ask '使用するファイルの番号を、空白区切りで入力してください（例: 1 2 3）: '
        _input=$ASK_REPLY
        [ -n "$_input" ] || { printf '%s\n' '番号が不正です。'; continue; }
        _selected=""
        _bad=0
        for _tok in $_input; do
            case "$_tok" in
                ''|*[!0-9]*) _bad=1 ;;
                *)
                    _n=$((10#$_tok))
                    if [ "$_n" -lt 1 ] || [ "$_n" -gt "$_i" ]; then
                        _bad=1
                    else
                        _name_of=$(printf '%b' "$_files" | awk -v n="$_n" 'NF>=2 && $1==n {print substr($0, index($0, $2))}')
                        if [ -n "$_name_of" ]; then
                            if [ -z "$_selected" ]; then
                                _selected=$_name_of
                            else
                                _selected="$_selected;$_name_of"
                            fi
                        else
                            _bad=1
                        fi
                    fi
                    ;;
            esac
        done
        if [ "$_bad" = "0" ] && [ -n "$_selected" ]; then
            break
        fi
        printf '%s\n' '番号が不正です。改めて入力してください。'
    done

    _entries="$TMP_BASE/groups.txt"
    { group_values; printf '%s\n' "$_name;$_selected"; } |
        awk '{ printf "%02d=%s\n", NR - 1, $0 }' > "$_entries"
    rebuild_groups "$_entries"
    printf '%s\n' '追加しました。'
}

delete_bondriver() {
    _entries="$TMP_BASE/groups.txt"
    : > "$_entries"
    _n=0
    while IFS="$(printf '\t')" read -r _k _v || [ -n "$_k" ]; do
        case "$_k" in
            [0-9][0-9])
                _n=$((_n + 1))
                printf '%s: %s=%s\n' "$_n" "$_k" "$_v"
                printf '%s\t%s\n' "$_n" "$_v" >> "$_entries"
                ;;
        esac
    done <<EOF
$(list_keys BONDRIVER | sort -s -k1,1)
EOF
    if [ "$_n" -eq 0 ]; then
        printf '%s\n' '削除できるグループがありません。'
        return 0
    fi
    while :; do
        ask '削除する番号を入力してください: '
        case "$ASK_REPLY" in
            ''|*[!0-9]*) printf '%s\n' '番号が不正です。' ;;
            *)
                _sel=$((10#$ASK_REPLY))
                if [ "$_sel" -lt 1 ] || [ "$_sel" -gt "$_n" ]; then
                    printf '%s\n' '番号が不正です。'
                else
                    break
                fi
                ;;
        esac
    done
    _remaining="$TMP_BASE/remaining.txt"
    : > "$_remaining"
    _idx=0
    while IFS="$(printf '\t')" read -r _num _v || [ -n "$_num" ]; do
        [ -n "$_num" ] || continue
        if [ "$_num" != "$_sel" ]; then
            printf '%02d=%s\n' "$_idx" "$_v" >> "$_remaining"
            _idx=$((_idx + 1))
        fi
    done < "$_entries"
    rebuild_groups "$_remaining"
    printf '%s\n' '削除して、番号を振り直しました。'
}

set_dir_path() {
    ask 'DIR_PATH を入力してください（空の場合は設定を解除します）: '
    set_key BONDRIVER DIR_PATH "$ASK_REPLY"
    printf '%s\n' 'DIR_PATH を設定しました。'
}

menu_publish() {
    while :; do
        printf '%s\n' '1. 公開名の一覧を表示します。'
        printf '%s\n' '2. 公開名を追加します。'
        printf '%s\n' '3. 公開名を削除します。'
        printf '%s\n' '0. 戻ります。'
        ask '選択してください: '
        case "$ASK_REPLY" in
            1) show_generic PUBLISH '公開名' ;;
            2) add_publish ;;
            3) delete_generic PUBLISH '公開名' ;;
            0) return 0 ;;
            *) printf '%s\n' '番号が不正です。' ;;
        esac
    done
}

add_publish() {
    while :; do
        prompt_name '公開名を入力してください: '
        if key_exists PUBLISH "$PROMPT_VALUE"; then
            printf '%s\n' 'その公開名は既に使用されています。'
        else
            break
        fi
    done
    _name=$PROMPT_VALUE
    while :; do
        ask '放送種別を、カンマ区切りで入力してください（GR,BS,CS,ISDBC,J83B のうちから）: '
        _input=$(printf '%s' "$ASK_REPLY" | tr '[:lower:]' '[:upper:]' | tr -d ' ')
        [ -n "$_input" ] || { printf '%s\n' '放送種別が不正です。'; continue; }
        _ok=1; _clean=""
        _oldifs=$IFS; IFS=,
        set -f
        for _tok in $_input; do
            case "$_tok" in
                GR|BS|CS|ISDBC|J83B)
                    if [ -z "$_clean" ]; then _clean=$_tok; else _clean="$_clean,$_tok"; fi
                    ;;
                *) _ok=0 ;;
            esac
        done
        IFS=$_oldifs
        set +f
        if [ "$_ok" = "1" ] && [ -n "$_clean" ]; then
            break
        fi
        printf '%s\n' '放送種別が不正です。改めて入力してください。'
    done
    set_key PUBLISH "$_name" "$_clean"
    printf '%s\n' '追加しました。'
}

menu_bond() {
    while :; do
        printf '%s\n' '1. 8K合成の一覧を表示します。'
        printf '%s\n' '2. 8K合成を追加します。'
        printf '%s\n' '3. 8K合成を削除します。'
        printf '%s\n' '0. 戻ります。'
        ask '選択してください: '
        case "$ASK_REPLY" in
            1) show_generic BOND '8K合成' ;;
            2) add_bond ;;
            3) delete_generic BOND '8K合成' ;;
            0) return 0 ;;
            *) printf '%s\n' '番号が不正です。' ;;
        esac
    done
}

add_bond() {
    # グループ名と公開名を集めます。
    _groups=$( { group_values | cut -d';' -f1; list_keys PUBLISH | cut -f1; } )
    if [ -z "$_groups" ]; then
        printf '%s\n' 'まずチューナーグループを追加してください。'
        return 0
    fi
    while :; do
        prompt_name '8K合成の名前を入力してください: '
        if key_exists BOND "$PROMPT_VALUE"; then
            printf '%s\n' 'その名前は既に使用されています。'
        else
            break
        fi
    done
    _name=$PROMPT_VALUE
    printf '%s\n' '搬送波を受けられる名前:' "$_groups"
    while :; do
        ask 'チューナーグループ名か公開名を入力してください: '
        if [ -n "$ASK_REPLY" ] && printf '%s\n' "$_groups" | grep -Fxq -- "$ASK_REPLY"; then
            _group=$ASK_REPLY
            break
        fi
        printf '%s\n' '存在しない名前です。改めて入力してください。'
    done
    while :; do
        printf '%s\n' 'チャンネル名か「空間番号/チャンネル番号」を、2 件から 8 件、カンマで区切って入力してください。'
        ask '例: 29Ch/RAW,30Ch/RAW,31Ch/RAW : '
        _count=$(printf '%s\n' "$ASK_REPLY" | awk -F, '{ for (i = 1; i <= NF; i++) if ($i !~ /^[[:space:]]*$/) n++ } END { print n + 0 }')
        case "$ASK_REPLY" in
            *';'*|*'='*) _count=0 ;;
        esac
        if [ "$_count" -ge 2 ] && [ "$_count" -le 8 ]; then
            break
        fi
        printf '%s\n' 'チャンネルの指定が不正です。改めて入力してください。'
    done
    set_key BOND "$_name" "$_group;$ASK_REPLY"
    printf '%s\n' '追加しました。'
}

# PUBLISH / BOND 共通の削除処理です。
delete_generic() {
    _sec=$1; _label=$2
    _list="$TMP_BASE/list.txt"
    : > "$_list"
    _n=0
    while IFS="$(printf '\t')" read -r _k _v || [ -n "$_k" ]; do
        [ -n "$_k" ] || continue
        _n=$((_n + 1))
        printf '%s: %s=%s\n' "$_n" "$_k" "$_v"
        printf '%s\t%s\n' "$_n" "$_k" >> "$_list"
    done <<EOF
$(list_keys "$_sec")
EOF
    if [ "$_n" -eq 0 ]; then
        printf '%s\n' "$_label を削除できるものがありません。"
        return 0
    fi
    while :; do
        ask '削除する番号を入力してください: '
        case "$ASK_REPLY" in
            ''|*[!0-9]*) printf '%s\n' '番号が不正です。' ;;
            *)
                _sel=$((10#$ASK_REPLY))
                if [ "$_sel" -lt 1 ] || [ "$_sel" -gt "$_n" ]; then
                    printf '%s\n' '番号が不正です。'
                else
                    break
                fi
                ;;
        esac
    done
    while IFS="$(printf '\t')" read -r _num _k || [ -n "$_num" ]; do
        if [ "$_num" = "$_sel" ]; then
            del_key "$_sec" "$_k"
            break
        fi
    done < "$_list"
    printf '%s\n' '削除しました。'
}

menu_option() {
    while :; do
        printf '%s\n' "現在の ADDRESS です: $(get_key OPTION ADDRESS)"
        printf '%s\n' "現在の PORT です: $(get_key OPTION PORT)"
        printf '%s\n' "現在の B25 です: $(get_key OPTION B25)"
        printf '%s\n' "現在の B61 です: $(get_key OPTION B61)"
        printf '%s\n' '1. ADDRESS を変更します。'
        printf '%s\n' '2. PORT を変更します。'
        printf '%s\n' '3. B25 を変更します。'
        printf '%s\n' '4. B61 を変更します。'
        printf '%s\n' '0. 戻ります。'
        ask '選択してください: '
        case "$ASK_REPLY" in
            1)
                ask '新しい ADDRESS を入力してください: '
                set_key OPTION ADDRESS "$ASK_REPLY"
                printf '%s\n' '変更しました。'
                ;;
            2)
                while :; do
                    ask '新しい PORT を、1から65535の数字で入力してください: '
                    case "$ASK_REPLY" in
                        ''|*[!0-9]*)
                            printf '%s\n' 'PORT が不正です。改めて入力してください。'
                            ;;
                        *)
                            if [ ${#ASK_REPLY} -gt 5 ]; then
                                printf '%s\n' 'PORT が不正です。改めて入力してください。'
                            else
                                _p=$((10#$ASK_REPLY))
                                if [ "$_p" -lt 1 ] || [ "$_p" -gt 65535 ]; then
                                    printf '%s\n' 'PORT が不正です。改めて入力してください。'
                                else
                                    set_key OPTION PORT "$ASK_REPLY"
                                    printf '%s\n' '変更しました。'
                                    break
                                fi
                            fi
                            ;;
                    esac
                done
                ;;
            3|4)
                if [ "$ASK_REPLY" = "3" ]; then _key=B25; else _key=B61; fi
                while :; do
                    ask "$_key を、0か1で入力してください: "
                    case "$ASK_REPLY" in
                        0|1)
                            set_key OPTION "$_key" "$ASK_REPLY"
                            printf '%s\n' '変更しました。'
                            break
                            ;;
                        *) printf '%s\n' '0か1で入力してください。' ;;
                    esac
                done
                ;;
            0) return 0 ;;
            *) printf '%s\n' '番号が不正です。' ;;
        esac
    done
}

do_check() {
    _dir=$(ini_dir)
    _exe="$_dir/BonDriverProxyEx"
    if [ ! -x "$_exe" ]; then
        printf '%s\n' 'BonDriverProxyEx が見つかりませんでした。'
        return 0
    fi
    _tmp=$(mktemp "$_dir/.BonDriverProxyEx-check.XXXXXX") || return 0
    CHECK_TMP=$_tmp
    if [ "$CRLF" = "1" ]; then
        sed -e 's/$/\r/' "$WORK" > "$_tmp"
    else
        cp "$WORK" "$_tmp"
    fi
    printf '%s\n' '--- チェックの結果です。---'
    "$_exe" --check "$_tmp"
    rm -f "$_tmp"
    printf '%s\n' '--- チェックを終了しました。---'
}

do_save() {
    _new="$TMP_BASE/save.ini"
    if [ "$CRLF" = "1" ]; then
        sed -e 's/$/\r/' "$WORK" > "$_new"
    else
        cp "$WORK" "$_new"
    fi
    if [ -f "$INI_FILE" ]; then
        if cmp -s "$_new" "$INI_FILE"; then
            DIRTY=0
            printf '%s\n' '変更はありません。'
            return 0
        fi
        # 同じ秒に 2 回保存しても、前の控えは上書きしません。
        _base="$INI_FILE.bak-$(date +%Y%m%d-%H%M%S)"
        _backup=$_base
        _n=2
        while [ -e "$_backup" ]; do _backup="$_base-$_n"; _n=$((_n + 1)); done
        cp -p "$INI_FILE" "$_backup" || { printf '%s\n' '控えを作れないため、保存を中止しました。'; return 0; }
    fi
    # 元のファイルの権限を保つため、中身だけを書き換えます。
    cat "$_new" > "$INI_FILE" || { printf '%s\n' '保存できませんでした。'; return 0; }
    DIRTY=0
    printf '%s\n' '保存しました。'
}

# --- 起動時の準備 ---

if [ -f "$INI_FILE" ]; then
    INI_EXISTS=1
    cp "$INI_FILE" "$WORK"
    if grep -q "$(printf '\r')" "$WORK"; then
        CRLF=1
    else
        CRLF=0
    fi
    # 内部では LF で編集し、保存時に元の改行スタイルへ戻します。
    if [ "$CRLF" = "1" ]; then
        sed -e 's/\r$//' "$WORK" > "$WORK.lf" && mv "$WORK.lf" "$WORK"
    fi
else
    INI_EXISTS=0
    CRLF=0
    printf '%s\n' '設定ファイルが存在しません。'
    if prompt_yes '最小限の内容で作成しますか？ (y/N): '; then
        printf '%s\n' '[OPTION]' > "$WORK"
        printf '%s\n' 'ADDRESS=127.0.0.1' >> "$WORK"
        printf '%s\n' 'PORT=1192' >> "$WORK"
        printf '%s\n' 'B25=1' >> "$WORK"
        printf '%s\n' '' >> "$WORK"
        printf '%s\n' '[BONDRIVER]' >> "$WORK"
        DIRTY=1
    else
        printf '%s\n' '終了します。'
        exit 0
    fi
fi

# --- メインメニュー ---

while :; do
    printf '%s\n' 'BonDriverProxyEx 設定メニューです。'
    printf '%s\n' '1. チューナーグループの編集をします。'
    printf '%s\n' '2. 公開名の編集をします。'
    printf '%s\n' '3. 8K合成の編集をします。'
    printf '%s\n' '4. 基本設定の編集をします。'
    printf '%s\n' '5. 設定のチェックをします。'
    printf '%s\n' '6. 設定を保存します。'
    printf '%s\n' '0. 終了します。'
    ask '選択してください: '
    case "$ASK_REPLY" in
        1) menu_bondriver ;;
        2) menu_publish ;;
        3) menu_bond ;;
        4) menu_option ;;
        5) do_check ;;
        6) do_save ;;
        0)
            if [ "$DIRTY" = "1" ]; then
                if prompt_yes '保存されていない変更があります。破棄して終了しますか？ (y/N): '; then
                    exit 0
                fi
            else
                exit 0
            fi
            ;;
        *) printf '%s\n' '番号が不正です。' ;;
    esac
done
