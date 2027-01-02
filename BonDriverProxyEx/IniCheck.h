// ini の検査。サーバーの起動時と --check で使う。ドライバーは読み込まない。
// UTF-8 (BOM 付き)。文字列は u8 で持ち、表示する側で変換する。
#ifndef __BDPEX_INICHECK_H__
#define __BDPEX_INICHECK_H__

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>
#include "Routing.h"

namespace inicheck {

struct Issue {
	bool error;		// true: その項目は働かない / false: 無視されるか、意図と違う可能性がある
	int line;		// 0 = 行に依らない
	std::string message;	// UTF-8
};

struct Env {
	std::function<bool(const std::string &)> fileExists;		// ini に書かれたパス (ANSI)
	std::function<std::string(const std::string &)> toUtf8;		// ANSI -> UTF-8
	bool b25Dll = false;	// B25Decoder.dll を使うビルド
};

struct Entry {
	int line;
	std::string key, value;
};

struct Section {
	int line;
	std::string name;
	std::vector<Entry> entries;
};

inline std::string upper(std::string s)
{
	for (char &c : s)
		c = route::upperAscii(c);
	return s;
}

inline std::string trim(const std::string &s)
{
	const size_t a = s.find_first_not_of(" \t\r");
	if (a == std::string::npos)
		return "";
	return s.substr(a, s.find_last_not_of(" \t\r") - a + 1);
}

inline bool isNumber(const std::string &v)
{
	size_t i = (!v.empty() && (v[0] == '-' || v[0] == '+')) ? 1 : 0;
	return i < v.size() && v[i] >= '0' && v[i] <= '9';	// GetPrivateProfileInt は先頭の数字だけを読む
}

class Checker {
public:
	Checker(const Env &env) : env_(env) {}

	std::vector<Issue> run(const std::string &text)
	{
		parse(text);
		checkSections();
		checkOption();
		checkSystem();
		checkCardReader();
		checkCas();
		const std::vector<std::string> groups = checkBonDriver();
		checkRouting(groups);
		checkBond(groups);
		std::stable_sort(issues_.begin(), issues_.end(), [](const Issue &a, const Issue &b) { return a.line < b.line; });
		return issues_;
	}

private:
	const Env &env_;
	std::vector<Issue> issues_;
	std::vector<Section> sections_;

	std::string u(const std::string &s) const { return env_.toUtf8 ? env_.toUtf8(s) : s; }
	void error(int line, const std::string &m) { issues_.push_back({ true, line, m }); }
	void warn(int line, const std::string &m) { issues_.push_back({ false, line, m }); }

	void parse(const std::string &text)
	{
		size_t pos = 0;
		int line = 0;
		if (text.compare(0, 3, "\xEF\xBB\xBF") == 0)
		{
			error(1, u8"ファイルが BOM 付き UTF-8 です。先頭の行が読めません。文字コードを ANSI (Shift_JIS) にして保存してください");
			pos = 3;
		}
		Section *current = nullptr;
		while (pos < text.size())
		{
			size_t end = text.find('\n', pos);
			if (end == std::string::npos)
				end = text.size();
			const std::string s = trim(text.substr(pos, end - pos));
			pos = end + 1;
			++line;
			if (s.empty() || s[0] == ';' || s[0] == '#')
				continue;
			if (s[0] == '[')
			{
				const size_t close = s.find(']');
				if (close == std::string::npos)
				{
					error(line, u8"[ に対応する ] がありません: " + u(s));
					current = nullptr;
					continue;
				}
				sections_.push_back({ line, trim(s.substr(1, close - 1)), {} });
				current = &sections_.back();
				continue;
			}
			const size_t eq = s.find('=');
			if (eq == std::string::npos)
			{
				warn(line, u8"= がないので無視されます。コメントは ; で始めてください: " + u(s));
				continue;
			}
			if (!current)
			{
				warn(line, u8"[セクション名] より前の行は無視されます");
				continue;
			}
			std::string value = trim(s.substr(eq + 1));
			if (value.size() >= 2 && (value[0] == '"' || value[0] == '\'') && value.back() == value[0])
				value = value.substr(1, value.size() - 2);
			current->entries.push_back({ line, trim(s.substr(0, eq)), value });
		}
	}

	// 最初に現れたセクションだけが使われる
	const Section *find(const char *name) const
	{
		for (const auto &s : sections_)
			if (route::equalsNoCase(s.name.c_str(), name))
				return &s;
		return nullptr;
	}

	const Entry *get(const Section *s, const char *key) const
	{
		if (s)
			for (const auto &e : s->entries)
				if (route::equalsNoCase(e.key.c_str(), key))
					return &e;
		return nullptr;
	}

	void checkSections()
	{
		static const char *known[] = { "OPTION", "SYSTEM", "BONDRIVER", "CARDREADER", "CAS", "PUBLISH", "TYPE", "BOND" };
		std::set<std::string> seen;
		for (const auto &s : sections_)
		{
			const std::string name = upper(s.name);
			bool ok = false;
			for (const char *k : known)
				ok = ok || name == k;
			if (!ok)
				warn(s.line, u8"知らないセクションです: [" + u(s.name) + "]");
			if (!seen.insert(name).second)
				error(s.line, u8"[" + u(s.name) + u8"] が 2 回あります。後ろの方は読まれません。1 つにまとめてください");
			std::set<std::string> keys;
			for (const auto &e : s.entries)
				if (!keys.insert(upper(e.key)).second)
					warn(e.line, u8"同じ項目が 2 回あります。後ろの行は使われません: " + u(e.key));
		}
	}

	void checkKeys(const Section *s, const std::set<std::string> &known)
	{
		if (s)
			for (const auto &e : s->entries)
				if (!known.count(upper(e.key)))
					warn(e.line, u8"知らない項目です (綴りを確認してください): " + u(e.key));
	}

	void number(const Section *s, const char *key, long long min, long long max)
	{
		const Entry *e = get(s, key);
		if (!e || e->value.empty())
			return;
		if (!isNumber(e->value))
		{
			error(e->line, std::string(key) + u8" は数字で指定してください: " + u(e->value));
			return;
		}
		const long long n = std::atoll(e->value.c_str());
		if (n < min || n > max)
			error(e->line, std::string(key) + u8" は " + std::to_string(min) + u8" から " + std::to_string(max) + u8" の範囲で指定してください: " + u(e->value));
	}

	void choice(const Section *s, const char *key, const std::vector<std::string> &values)
	{
		const Entry *e = get(s, key);
		if (!e || e->value.empty())
			return;
		std::string list;
		for (const auto &v : values)
		{
			if (e->value == v)
				return;
			list += (list.empty() ? "" : " / ") + v;
		}
		const bool comment = e->value.find_first_of(";#") != std::string::npos;
		error(e->line, std::string(key) + u8" の値が違います: " + u(e->value) + u8" (使える値: " + list + u8")" + (comment ? u8"。行末にコメントは書けません" : u8""));
	}

	void checkOption()
	{
		const Section *s = find("OPTION");
		checkKeys(s, { "ADDRESS", "PORT", "AUTO_UPDATE", "UPDATE_CHECK_HOURS", "OPENTUNER_RETURN_DELAY", "CREATE_TIMEOUT", "GROUP_LOCK", "SANDBOXED_RELEASE",
			"DISABLE_UNLOAD_BONDRIVER", "B25", "B61", "B61_STRIP", "STRIP", "EMM", "MULTI2ROUND", "ICON" });
		for (const char *key : { "SANDBOXED_RELEASE", "DISABLE_UNLOAD_BONDRIVER", "B25", "B61", "B61_STRIP", "STRIP", "EMM" })
			number(s, key, 0, 1);
		number(s, "AUTO_UPDATE", -1, 1);
		number(s, "UPDATE_CHECK_HOURS", 1, 24 * 365);
		number(s, "OPENTUNER_RETURN_DELAY", 0, 600000);
		number(s, "CREATE_TIMEOUT", 0, 600);
		number(s, "GROUP_LOCK", 0, 1);
		number(s, "MULTI2ROUND", 1, 1000);
		choice(s, "ICON", { "BDPEX_ICON_DEFAULT", "BDPEX_ICON_GREEN", "BDPEX_ICON_YELLO", "BDPEX_ICON_ORANGE", "BDPEX_ICON_BLUE" });
		if (const Entry *e = get(s, "PORT"))
		{
			// "," で区切って複数指定できる (すべてのアドレスが、すべてのポートで待ち受ける)
			std::vector<long long> ports;
			bool valid = true;
			for (size_t pos = 0; pos <= e->value.size();)
			{
				size_t comma = e->value.find(',', pos);
				if (comma == std::string::npos)
					comma = e->value.size();
				const std::string one = trim(e->value.substr(pos, comma - pos));
				pos = comma + 1;
				if (one.empty())
					continue;
				const bool digits = one.find_first_not_of("0123456789") == std::string::npos;
				const long long v = digits ? std::atoll(one.c_str()) : 0;
				if (v < 1 || v > 65535)
					valid = false;
				else if (std::find(ports.begin(), ports.end(), v) != ports.end())
					error(e->line, u8"PORT に同じ番号が 2 回書かれています: " + u(one));
				else
					ports.push_back(v);
			}
			if (!valid || ports.empty())
				error(e->line, u8"PORT は 1 から 65535 の数字を、複数なら , で区切って指定してください: " + u(e->value));
			const Entry *a = get(s, "ADDRESS");
			const size_t addresses = a ? 1 + std::count(a->value.begin(), a->value.end(), ',') : 1;
			if (ports.size() * addresses > 64)
				error(e->line, u8"待ち受けは「アドレスの数 × ポートの数」で 64 までです");
		}
		if (const Entry *e = get(s, "ADDRESS"))
			if (e->value.find_first_of(";#") != std::string::npos)
				error(e->line, u8"ADDRESS の行末にはコメントを書けません");
		dllOption(s, "B61", "B61Decoder.dll");
		if (env_.b25Dll)
			dllOption(s, "B25", "B25Decoder.dll");
	}

	void dllOption(const Section *s, const char *key, const char *dll)
	{
		const Entry *e = get(s, key);
		if (e && std::atoi(e->value.c_str()) != 0 && env_.fileExists && !env_.fileExists(dll))
			error(e->line, std::string(key) + u8"=1 ですが " + dll + u8" がありません。サーバーと同じフォルダーに置いてください");
	}

	void checkSystem()
	{
		const Section *s = find("SYSTEM");
		checkKeys(s, { "PACKET_FIFO_SIZE", "TS_FIFO_SIZE", "TSPACKET_BUFSIZE", "PROCESSPRIORITY", "THREADPRIORITY_TSREADER", "THREADPRIORITY_SENDER" });
		number(s, "PACKET_FIFO_SIZE", 1, 1000000);
		number(s, "TSPACKET_BUFSIZE", 188, 64 * 1024 * 1024);
		choice(s, "PROCESSPRIORITY", { "REALTIME", "HIGH", "ABOVE_NORMAL", "NORMAL", "BELOW_NORMAL", "IDLE" });
		for (const char *key : { "THREADPRIORITY_TSREADER", "THREADPRIORITY_SENDER" })
			choice(s, key, { "CRITICAL", "HIGHEST", "ABOVE_NORMAL", "NORMAL", "BELOW_NORMAL", "LOWEST", "IDLE" });
	}

	void checkCardReader()
	{
		const Section *s = find("CardReader");
		checkKeys(s, { "DLL", "NAME", "B1NAME" });
		const Entry *e = get(s, "Dll");
		if (e && !e->value.empty() && env_.fileExists && !env_.fileExists(e->value))
			error(e->line, u8"カードリーダーの DLL がありません: " + u(e->value));
	}

	void checkCas()
	{
		if (const Section *s = find("CAS"))
			for (const auto &e : s->entries)
			{
				const bool key = e.key.size() == 8 && e.key.find_first_not_of("0123456789abcdefABCDEF") == std::string::npos;
				const std::string v = upper(e.value);
				if (!key || (v != "B25" && v != "B1"))
					warn(e.line, u8"[CAS] は ONID と TSID (16 進 8 桁)=B25 または B1 の形です: " + u(e.key + "=" + e.value));
			}
	}

	std::vector<std::string> checkBonDriver()
	{
		std::vector<std::string> groups;
		const Section *s = find("BONDRIVER");
		if (!s)
		{
			error(0, u8"[BONDRIVER] セクションがありません。使うチューナーを 00=グループ名;BonDriver.dll の形で書いてください");
			return groups;
		}
		std::string dir;
		if (const Entry *e = get(s, "DIR_PATH"))
		{
			dir = e->value;
			if (dir.find(';') != std::string::npos)
				error(e->line, u8"DIR_PATH の行末にはコメントを書けません");
		}
		if (!dir.empty() && dir.back() != '\\' && dir.back() != '/')
			dir += '\\';

		std::map<std::string, const Entry *> numbered;
		for (const auto &e : s->entries)
		{
			if (route::equalsNoCase(e.key.c_str(), "DIR_PATH"))
				continue;
			const bool digits = !e.key.empty() && e.key.find_first_not_of("0123456789") == std::string::npos;
			if (!digits)
				warn(e.line, u8"知らない項目です: " + u(e.key));
			else if (e.key.size() != 2 || std::atoi(e.key.c_str()) >= 64)
				error(e.line, u8"番号は 00 から 63 の 2 桁で書いてください。この行は読まれません: " + u(e.key));
			else
				numbered.insert(std::make_pair(e.key, &e));
		}

		std::set<std::string> names, dlls;
		int next = 0;
		for (const auto &item : numbered)
		{
			const Entry &e = *item.second;
			if (std::atoi(item.first.c_str()) != next)
			{
				char want[3] = { (char)('0' + next / 10), (char)('0' + next % 10), 0 };
				error(e.line, std::string(u8"番号 ") + want + u8" が抜けているので、この行は読まれません。00 から順に番号を付けてください");
				continue;
			}
			++next;
			std::vector<std::string> parts;
			for (size_t p = 0;;)
			{
				const size_t q = e.value.find(';', p);
				parts.push_back(e.value.substr(p, q == std::string::npos ? q : q - p));
				if (q == std::string::npos)
					break;
				p = q + 1;
			}
			const std::string &name = parts[0];
			if (name.empty())
				error(e.line, u8"グループ名がありません。00=グループ名;BonDriver.dll の形で書いてください");
			else if (!names.insert(name).second)
				error(e.line, u8"グループ名が重複しています: " + u(name));
			else
				groups.push_back(name);
			if (parts.size() == 1)
				error(e.line, u8"BonDriver の指定がありません。グループ名の後ろに ; で区切って書いてください");
			if (parts.size() > 64)
				error(e.line, u8"1 つのグループに書ける BonDriver は 63 個までです");
			std::string twice;	// この行で重複していた名前
			for (size_t i = 1; i < parts.size(); ++i)
			{
				if (parts[i].empty())
				{
					if (i + 1 == parts.size())
						warn(e.line, u8"行末の ; は不要です (中身のないチューナーが 1 つ増えます)");
					else
						warn(e.line, u8"; が続いています (中身のないチューナーが増えます)");
					continue;
				}
				if (parts[i] != trim(parts[i]))
				{
					error(e.line, u8"BonDriver 名の前後に空白があります。行末にコメントは書けません: \"" + u(parts[i]) + "\"");
					break;	// 行末のコメントは 1 件だけ指摘する
				}
				else if (env_.fileExists && !env_.fileExists(dir + parts[i]))
					error(e.line, u8"BonDriver がありません: " + u(dir + parts[i]));
				if (!dlls.insert(upper(parts[i])).second)
				{
					const std::string name2 = u(parts[i]);
					if (("," + twice + ",").find("," + name2 + ",") == std::string::npos)
						twice += (twice.empty() ? "" : ",") + name2;
				}
			}
			if (!twice.empty())
				warn(e.line, u8"同じ BonDriver が 2 回以上指定されています。実機のチューナー用なら、チューナーごとに別の名前でコピーしてください: " + twice);
		}
		if (next == 0)
			error(s->line, u8"使えるチューナーの行がありません。00= の行から書いてください");
		return groups;
	}

	void checkBond(const std::vector<std::string> &groups)
	{
		const Section *s = find("BOND");
		if (!s)
			return;
		const Section *publish = find("PUBLISH");
		for (const auto &e : s->entries)
		{
			for (const auto &g : groups)
				if (route::equalsNoCase(g.c_str(), e.key.c_str()))
					error(e.line, u8"[BOND] の名前がグループ名と同じです。別の名前にしてください: " + u(e.key));
			if (get(publish, e.key.c_str()))
				error(e.line, u8"[BOND] の名前が公開名と同じです。別の名前にしてください: " + u(e.key));
			const size_t first = e.value.find(';');
			const std::string tuners = trim(e.value.substr(0, first));
			bool known = get(publish, tuners.c_str()) != nullptr;
			for (const auto &g : groups)
				known = known || g == tuners;
			if (!known)
				error(e.line, u8"搬送波を受けるチューナー名が、グループ名にも公開名にもありません: " + u(tuners));
			std::string list = first == std::string::npos ? "" : e.value.substr(first + 1);
			list = list.substr(0, list.find(';'));
			int count = 0;
			bool empty = false;
			for (size_t p = 0;;)
			{
				const size_t q = list.find(',', p);
				if (trim(list.substr(p, q == std::string::npos ? q : q - p)).empty())
					empty = true;
				else
					++count;
				if (q == std::string::npos)
					break;
				p = q + 1;
			}
			if (count < 2 || count > 8)
				error(e.line, u8"[BOND] は 名前=チューナー名;チャンネル,チャンネル,チャンネル の形で書いてください (搬送波は 2 から 8 本)");
			else if (empty)
				warn(e.line, u8"チャンネルの区切りの , が余分です");
		}
	}

	void checkRouting(const std::vector<std::string> &groups)
	{
		unsigned typed = 0;
		std::set<std::string> typedGroups;
		if (const Section *s = find("TYPE"))
			for (const auto &e : s->entries)
			{
				std::string unknown;
				const unsigned kinds = route::parseKinds(e.value.c_str(), &unknown);
				bool found = false;
				for (const auto &g : groups)
					found = found || route::equalsNoCase(g.c_str(), e.key.c_str());
				if (!found)
					warn(e.line, u8"[TYPE] の名前が [BONDRIVER] のグループ名にありません: " + u(e.key));
				if (!unknown.empty())
					error(e.line, u8"知らない種類です: " + u(unknown) + u8" (使える値: GR, BS, CS, ISDBC, J83B)");
				if (found && kinds)
				{
					typed |= kinds;
					typedGroups.insert(upper(e.key));
				}
			}
		const Section *s = find("PUBLISH");
		if (!s)
			return;
		for (const auto &e : s->entries)
		{
			std::string unknown;
			const unsigned kinds = route::parseKinds(e.value.c_str(), &unknown);
			if (!unknown.empty())
				error(e.line, u8"知らない種類です: " + u(unknown) + u8" (使える値: GR, BS, CS, ISDBC, J83B)");
			if (!kinds)
			{
				error(e.line, u8"公開名 " + u(e.key) + u8" に放送の種類がないので使えません");
				continue;
			}
			for (const auto &g : groups)
				if (route::equalsNoCase(g.c_str(), e.key.c_str()))
					warn(e.line, u8"公開名がグループ名と同じです。この名前では公開名の方が使われます: " + u(e.key));
			// 全グループの種類が指定されているときだけ、受けられるかをここで判断できる
			if (!groups.empty() && typedGroups.size() == groups.size() && !(kinds & typed))
				error(e.line, u8"公開名 " + u(e.key) + u8" の放送 (" + route::kindsText(kinds) + u8") を受けられるチューナーが [TYPE] にありません");
		}
	}
};

inline std::vector<Issue> check(const std::string &text, const Env &env)
{
	return Checker(env).run(text);
}

inline bool hasError(const std::vector<Issue> &issues)
{
	for (const auto &i : issues)
		if (i.error)
			return true;
	return false;
}

// 1 行に 1 件: "エラー 12行目: ..."
inline std::string format(const std::vector<Issue> &issues)
{
	std::string s;
	for (const auto &i : issues)
	{
		s += i.error ? u8"エラー" : u8"警告";
		if (i.line)
			s += " " + std::to_string(i.line) + u8"行目";
		s += ": " + i.message + "\n";
	}
	return s;
}

}	// namespace inicheck

#endif	// __BDPEX_INICHECK_H__
