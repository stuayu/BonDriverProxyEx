// ini の検査をサーバーから使う部分 (BonDriverProxyEx.cpp から include)
// UTF-8 (BOM 付き)

static std::vector<inicheck::Issue> g_IniIssues;

#ifdef _WIN32
static std::string AnsiToUtf8(const std::string &s)
{
	const int n = ::MultiByteToWideChar(CP_ACP, 0, s.c_str(), -1, NULL, 0);
	if (n <= 1)
		return "";
	std::vector<wchar_t> w(n);
	::MultiByteToWideChar(CP_ACP, 0, s.c_str(), -1, &w[0], n);
	const int m = ::WideCharToMultiByte(CP_UTF8, 0, &w[0], -1, NULL, 0, NULL, NULL);
	std::vector<char> u(m > 0 ? m : 1);
	::WideCharToMultiByte(CP_UTF8, 0, &w[0], -1, &u[0], m, NULL, NULL);
	return std::string(&u[0]);
}

static bool IniFileExists(const std::string &exeDir, const std::string &path)
{
	auto exists = [](const std::string &p)
	{
		const DWORD a = ::GetFileAttributesA(p.c_str());
		return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
	};
	const bool absolute = (path.size() > 1 && path[1] == ':') || (!path.empty() && (path[0] == '\\' || path[0] == '/'));
	return exists(path) || (!absolute && exists(exeDir + path));
}
#else
static bool IniFileExists(const std::string &exeDir, const std::string &path)
{
	std::string p = path;
	for (char &c : p)
		if (c == '\\')
			c = '/';
	std::vector<std::string> names = { p };
	if (p.size() > 4 && route::equalsNoCase(p.c_str() + p.size() - 4, ".dll"))
		names.push_back(p.substr(0, p.size() - 4) + ".so");
	for (const auto &n : names)
		if (::access(n.c_str(), F_OK) == 0 || (n[0] != '/' && ::access((exeDir + n).c_str(), F_OK) == 0))
			return true;
	return false;
}
#endif

// ini の内容を読む。UTF-16 (BOM 付き) は Windows の ini API が読めるので ANSI に直して調べる
static bool ReadIniText(const char *path, std::string &text)
{
	FILE *f = fopen(path, "rb");
	if (!f)
		return false;
	char buf[4096];
	size_t n;
	text.clear();
	while ((n = fread(buf, 1, sizeof(buf), f)) > 0 && text.size() < 4 * 1024 * 1024)
		text.append(buf, n);
	fclose(f);
#ifdef _WIN32
	if (text.size() >= 2 && text.compare(0, 2, "\xFF\xFE") == 0)
	{
		const wchar_t *w = reinterpret_cast<const wchar_t *>(text.data() + 2);
		const int len = static_cast<int>((text.size() - 2) / 2);
		const int m = len ? ::WideCharToMultiByte(CP_ACP, 0, w, len, NULL, 0, NULL, NULL) : 0;
		std::string a(m, '\0');
		if (m)
			::WideCharToMultiByte(CP_ACP, 0, w, len, &a[0], m, NULL, NULL);
		text = a;
	}
#endif
	return true;
}

static bool CheckIniFile(const char *szIniPath, std::vector<inicheck::Issue> &issues)
{
	std::string text;
	if (!ReadIniText(szIniPath, text))
		return false;
	char exe[MAX_PATH + 16] = { '\0' };
	::GetModuleFileNameA(NULL, exe, MAX_PATH);
	std::string exeDir = exe;
	exeDir = exeDir.substr(0, exeDir.find_last_of("\\/") + 1);

	inicheck::Env env;
	env.fileExists = [exeDir](const std::string &p) { return IniFileExists(exeDir, p); };
#ifdef _WIN32
	env.toUtf8 = AnsiToUtf8;
#endif
#ifdef USE_B25_DECODER_DLL
	env.b25Dll = true;
#endif
	issues = inicheck::check(text, env);
	return true;
}

// 起動時: 結果を <ini>.check.log に残す (問題がなければ消す)。起動は止めない
static void CheckIniAtStartup(const char *szIniPath)
{
	g_IniIssues.clear();
	const std::string log = std::string(szIniPath) + ".check.log";
	if (!CheckIniFile(szIniPath, g_IniIssues) || g_IniIssues.empty())
	{
		remove(log.c_str());
		return;
	}
	const std::string report = inicheck::format(g_IniIssues);
	if (FILE *f = fopen(log.c_str(), "wb"))
	{
		fputs("\xEF\xBB\xBF", f);
		fwrite(report.data(), 1, report.size(), f);
		fclose(f);
	}
#ifndef _WIN32
	fputs(report.c_str(), stderr);
#endif
}

// --check の出力。GUI サブシステムの exe なので、リダイレクトされていなければ親のコンソールに出す
static void PrintCheckResult(const std::string &utf8)
{
#ifdef _WIN32
	HANDLE h = ::GetStdHandle(STD_OUTPUT_HANDLE);
	if (h == NULL || h == INVALID_HANDLE_VALUE)
	{
		if (!::AttachConsole(ATTACH_PARENT_PROCESS))
			return;
		h = ::CreateFileA("CONOUT$", GENERIC_WRITE, FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
	}
	DWORD mode, written;
	if (::GetConsoleMode(h, &mode))
	{
		const int n = ::MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, NULL, 0);
		std::vector<wchar_t> w(n > 0 ? n : 1);
		::MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, &w[0], n);
		::WriteConsoleW(h, &w[0], n > 0 ? n - 1 : 0, &written, NULL);
	}
	else
		::WriteFile(h, utf8.data(), static_cast<DWORD>(utf8.size()), &written, NULL);
#else
	fputs(utf8.c_str(), stdout);
#endif
}

// --check [ini]  戻り値: 0 = エラーなし / 1 = エラーあり / 2 = ini が読めない
static int RunIniCheck(const char *path)
{
	char ini[MAX_PATH + 16] = { '\0' };
	if (path == NULL || path[0] == '\0')
	{
		::GetModuleFileNameA(NULL, ini, MAX_PATH);
#ifdef _WIN32
		char *slash = strrchr(ini, '\\');
#else
		char *slash = strrchr(ini, '/');
#endif
		char *dot = strrchr(slash ? slash : ini, '.');
		if (dot)
			*dot = '\0';
		strcat(ini, ".ini");
		path = ini;
	}
	std::vector<inicheck::Issue> issues;
	if (!CheckIniFile(path, issues))
	{
		PrintCheckResult(std::string(u8"エラー: ini が読めません: ") + path + "\n");
		return 2;
	}
	PrintCheckResult(issues.empty() ? std::string(u8"問題はありません\n") : inicheck::format(issues));
	return inicheck::hasError(issues) ? 1 : 0;
}
