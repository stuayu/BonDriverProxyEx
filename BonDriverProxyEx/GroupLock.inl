// [OPTION] GROUP_LOCK: which tuner groups share a lock (included from
// BonDriverProxyEx.cpp). ASCII only.
//
// Groups that can touch the same tuner share one lock: groups listing the same driver
// file, and, when there is any [PUBLISH] name, all groups. A bonded stream is a group too.
// Built once at start up and read only afterwards.

static std::vector<std::pair<std::string, std::shared_ptr<cCriticalSection>>> g_GroupLocks;

static std::string DriverFileKey(const char *path)
{
	std::string key = path;
#ifdef _WIN32
	char full[MAX_PATH + 1];
	const DWORD n = ::GetFullPathNameA(path, sizeof(full), full, NULL);
	if (n > 0 && n < sizeof(full))
		key = full;
	for (char &c : key)
		c = static_cast<char>(::tolower(static_cast<unsigned char>(c)));
#else
	char full[PATH_MAX];
	if (realpath(path, full))
		key = full;
#endif
	return key;
}

static void BuildGroupLocks(const char *szIniPath)
{
	g_GroupLocks.clear();
	g_GroupLock = GetPrivateProfileIntA("OPTION", "GROUP_LOCK", 1, szIniPath) != 0;
	if (!g_GroupLock)
		return;

	std::vector<std::string> names;
	for (int i = 0; i < MAX_DRIVERS && g_ppDriver[i] != NULL; ++i)
		names.push_back(g_ppDriver[i][0]);

	// union of the groups that share a driver file
	std::vector<size_t> parent(names.size());
	for (size_t i = 0; i < parent.size(); ++i)
		parent[i] = i;
	auto root = [&parent](size_t i)
	{
		while (parent[i] != i)
			i = parent[i];
		return i;
	};
	std::map<std::string, size_t> owner;
	for (size_t i = 0; i < names.size(); ++i)
	{
		if (!g_Publish.empty())
			parent[root(i)] = root(0);
		for (const auto &drv : DriversMap.at(g_ppDriver[i][0]))
		{
			const auto added = owner.insert(std::make_pair(DriverFileKey(drv.strBonDriver), i));
			if (!added.second)
				parent[root(i)] = root(added.first->second);
		}
	}

	std::vector<std::shared_ptr<cCriticalSection>> locks(names.size());
	for (size_t i = 0; i < names.size(); ++i)
	{
		auto &lock = locks[root(i)];
		if (!lock)
			lock = std::make_shared<cCriticalSection>();
		g_GroupLocks.push_back(std::make_pair(names[i], lock));
	}
}

// NULL when GROUP_LOCK is off or the name is unknown.
static cCriticalSection *GroupLockFor(const char *name)
{
	// with [PUBLISH] names every group has the same lock
	if (!g_Publish.empty() && !g_GroupLocks.empty())
		return g_GroupLocks.front().second.get();
	for (const auto &g : g_GroupLocks)
		if (g.first == name)
			return g.second.get();
	return nullptr;
}
