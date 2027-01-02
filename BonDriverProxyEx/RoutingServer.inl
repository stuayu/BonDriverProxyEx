// Server side of publish names (included from BonDriverProxyEx.cpp).
// A client that selects a publish name has no tuner until it selects a channel.
// ASCII only. Every function here must be called while holding g_Lock.

static void LoadRoutingSettings(const char *szIniPath)
{
	static char buf[16384];
	g_Publish.clear();
	g_GroupInfo.clear();
	g_TableCache.clear();
	strncpy(g_RouteLogPath, szIniPath, sizeof(g_RouteLogPath) - 16);
	g_RouteLogPath[sizeof(g_RouteLogPath) - 16] = '\0';
	strcat(g_RouteLogPath, ".route.log");
	remove(g_RouteLogPath);	// one log per run

	buf[0] = buf[1] = '\0';
	GetPrivateProfileSectionA("PUBLISH", buf, sizeof(buf), szIniPath);
	for (const char *p = buf; *p; p += strlen(p) + 1)
	{
		const char *eq = strchr(p, '=');
		if (!eq || *p == ';')
			continue;
		std::string name(p, eq - p);
		while (!name.empty() && (name.back() == ' ' || name.back() == '\t'))
			name.pop_back();
		std::string unknown;
		const unsigned kinds = route::parseKinds(eq + 1, &unknown);
		if (!unknown.empty())
			RouteLog("warning: [PUBLISH] %s: unknown kind \"%s\"", name.c_str(), unknown.c_str());
		if (name.empty())
			continue;
		if (!kinds)
		{
			RouteLog("warning: [PUBLISH] %s: no kind, ignored", name.c_str());
			continue;
		}
		g_Publish.push_back({ name, kinds });
	}
}

static void RouteLog(const char *fmt, ...)
{
	FILE *f = fopen(g_RouteLogPath, "a");
	if (!f)
		return;
	fseek(f, 0, SEEK_END);
	if (ftell(f) > 1024 * 1024)	// a client retrying for ever must not fill the disk
	{
		fclose(f);
		return;
	}
	SYSTEMTIME st;
	::GetLocalTime(&st);
	fprintf(f, "%04d-%02d-%02d %02d:%02d:%02d ", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
	va_list ap;
	va_start(ap, fmt);
	vfprintf(f, fmt, ap);
	va_end(ap);
	fputc('\n', f);
	fclose(f);
}

const stPublish *cProxyServerEx::FindPublish(const char *name)
{
	for (const auto &p : g_Publish)
		if (route::equalsNoCase(p.name.c_str(), name))
			return &p;
	return nullptr;
}

// Spaces and channels of one physical group, from a running or a temporary instance.
const route::Group *cProxyServerEx::GroupInfo(char *key)
{
	auto cached = g_GroupInfo.find(key);
	if (cached != g_GroupInfo.end())
		return &cached->second;

	route::Group group;
	group.key = key;
	char type[256];
	GetPrivateProfileStringA("TYPE", key, "", type, sizeof(type), g_IniPath);
	std::string unknown;
	group.type = route::parseKinds(type, &unknown);
	if (!unknown.empty())
		RouteLog("warning: [TYPE] %s: unknown kind \"%s\"", key, unknown.c_str());

	auto enumerate = [&group](IBonDriver2 *p)
	{
		for (DWORD s = 0; s < 64; ++s)
		{
			LPCTSTR name = p->EnumTuningSpace(s);
			if (!name || !name[0])
				break;
			route::Space space;
			space.name = name;
			for (DWORD c = 0; c < 1024; ++c)
			{
				LPCTSTR ch = p->EnumChannelName(s, c);
				if (!ch || !ch[0])
					break;
				space.channels.push_back(ch);
			}
			group.spaces.push_back(space);
		}
	};

	for (auto pInstance : g_InstanceList)
	{
		if (pInstance->m_pDriversMapKey == key && pInstance->m_pIBon2)
		{
			enumerate(pInstance->m_pIBon2);
			break;
		}
	}
	if (group.spaces.empty())
	{
		for (auto &drv : DriversMap.at(key))
		{
			if (drv.bUsed)
				continue;
			HMODULE hModule = drv.hModule ? drv.hModule : ::LoadLibraryA(drv.strBonDriver);
			if (!hModule)
				continue;
			IBonDriver *(*f)() = (IBonDriver *(*)())::GetProcAddress(hModule, "CreateBonDriver");
			IBonDriver *pIBon = nullptr;
			if (f)
			{
				// honours CREATE_TIMEOUT, like the normal connection path
				pIBon = createtimeout::Create(f, drv.strBonDriver);
			}
			if (pIBon)
			{
				IBonDriver2 *p2 = dynamic_cast<IBonDriver2 *>(pIBon);
				if (p2)
				{
					enumerate(p2);
					// some drivers (BonDriver_Proxy among them) list nothing before OpenTuner
					if (group.spaces.empty())
					{
						try
						{
							if (p2->OpenTuner())
							{
								enumerate(p2);
								p2->CloseTuner();
							}
						}
						catch (...) {}
					}
				}
				try { pIBon->Release(); }
				catch (...) {}
			}
			if (!drv.hModule)
			{
				if (g_DisableUnloadBonDriver)
					drv.hModule = hModule;
				else
					::FreeLibrary(hModule);
			}
			if (!group.spaces.empty())
				break;
		}
	}
	if (group.spaces.empty())
	{
		RouteLog("group %s: no tuning space could be read", key);
		return nullptr;	// not cached: try again next time
	}

	group.classify();
	RouteLog("group %s: type %s%s", key, route::kindsText(group.kinds).c_str(), group.type ? " ([TYPE])" : " (auto)");
	for (size_t s = 0; s < group.spaces.size(); ++s)
		RouteLog("group %s: space %zu = %s, %zu channels", key, s,
			route::kindsText(group.spaces[s].kinds).c_str(), group.spaces[s].channels.size());
	return &(g_GroupInfo[key] = group);
}

std::shared_ptr<const route::Table> cProxyServerEx::RouteTable(const stPublish &publish)
{
	auto cached = g_TableCache.find(publish.name);
	if (cached != g_TableCache.end())
		return cached->second;

	std::vector<const route::Group *> groups;
	bool complete = true;
	for (int i = 0; i < MAX_DRIVERS && g_ppDriver[i] != NULL; ++i)
	{
		const route::Group *g = GroupInfo(g_ppDriver[i][0]);
		if (g)
			groups.push_back(g);
		else
			complete = false;
	}
	for (const auto *g : groups)
		if (route::equalsNoCase(g->key, publish.name.c_str()))
			RouteLog("warning: publish name %s hides the group of the same name", publish.name.c_str());
	std::shared_ptr<const route::Table> table =
		std::make_shared<const route::Table>(route::buildTable(groups, publish.kinds));
	if (table->spaces.empty())
		RouteLog("warning: publish %s: no tuner can receive %s, connections will be refused",
			publish.name.c_str(), route::kindsText(publish.kinds).c_str());
	RouteLog("publish %s: %s, %zu spaces", publish.name.c_str(),
		route::kindsText(publish.kinds).c_str(), table->spaces.size());
	if (complete)
		g_TableCache[publish.name] = table;
	return table;
}

// Give up the current tuner (closing it when nobody else uses it).
void cProxyServerEx::DetachTuner()
{
	if (m_pIBon)
	{
		BOOL bShared = FALSE;
		for (auto pInstance : g_InstanceList)
		{
			if (pInstance != this && pInstance->m_pIBon == m_pIBon)
			{
				bShared = TRUE;
				break;
			}
		}
		if (!bShared)
		{
			if (m_hTsRead)
			{
				StopTsReaderThread();
				m_hTsRead = NULL;
			}
			CloseTuner();
			Release();
		}
		else if (m_hTsRead)
			StopTsReceive();
	}
	m_hModule = NULL;
	m_pIBon = m_pIBon2 = m_pIBon3 = NULL;
	m_bTunerOpen = FALSE;
	m_hTsRead = NULL;
	m_pTsReaderArg = NULL;
	m_pDriversMapKey = m_strBonDriver = NULL;
	m_iDriverNo = -1;
	m_dwSpace = m_dwChannel = 0x7fffffff;
	m_channelName = _T("");
	m_bChannelLock = 0;
	FreeUnusedDrivers(m_pGroupLock);
}

// 3: already receiving the channel, 2: a tuner is free, 1: a tuner can be taken over, 0: all locked
int cProxyServerEx::ScoreCandidate(const route::Candidate &c, BYTE bChannelLock)
{
	for (auto pInstance : g_InstanceList)
	{
		if (pInstance->m_pDriversMapKey == c.key && pInstance->m_pIBon != NULL && pInstance->m_bTunerOpen &&
			pInstance->m_dwSpace == c.space && pInstance->m_dwChannel == c.channel)
			return 3;
	}
	auto othersOn = [this](IBonDriver *pIBon, BYTE &maxLock)
	{
		BOOL found = FALSE;
		maxLock = 0;
		for (auto pInstance : g_InstanceList)
		{
			if (pInstance == this || pInstance->m_pIBon != pIBon)
				continue;
			found = TRUE;
			if (pInstance->m_bChannelLock > maxLock)
				maxLock = pInstance->m_bChannelLock;
		}
		return found;
	};
	BYTE maxLock;
	if (m_pDriversMapKey == c.key && m_pIBon != NULL && !othersOn(m_pIBon, maxLock))
		return 2;
	for (const auto &drv : DriversMap.at(c.key))
		if (!drv.bUsed && !drv.bFailed)
			return 2;
	for (auto pInstance : g_InstanceList)
	{
		if (pInstance == this || pInstance->m_pDriversMapKey != c.key || pInstance->m_pIBon == NULL)
			continue;
		othersOn(pInstance->m_pIBon, maxLock);
		if (maxLock != 0xff && maxLock <= bChannelLock)
			return 1;
	}
	// a group whose drivers all failed to load before is still worth another try
	for (const auto &drv : DriversMap.at(c.key))
		if (!drv.bUsed)
			return 1;
	return 0;
}

// Choose the tuner for a channel of the publish table and move to it. On ROUTE_OK
// space/channel are rewritten to the numbers of that tuner and the normal
// channel change code takes over.
cProxyServerEx::RouteResult cProxyServerEx::RouteChannel(DWORD &space, DWORD &channel, BYTE bChannelLock)
{
	const route::VChannel *vc = m_pRouteTable->find(space, channel);
	if (!vc || vc->candidates.empty())
		return ROUTE_NO_CHANNEL;

	std::vector<std::pair<int, const route::Candidate *> > order;
	for (const auto &c : vc->candidates)
		order.push_back(std::make_pair(ScoreCandidate(c, bChannelLock), &c));
	std::stable_sort(order.begin(), order.end(),
		[](const std::pair<int, const route::Candidate *> &a, const std::pair<int, const route::Candidate *> &b)
		{ return a.first > b.first; });

	for (const auto &item : order)
	{
		const int score = item.first;
		const route::Candidate &c = *item.second;
		// stay in the group: the normal code shares or changes the tuner
		if (m_pDriversMapKey == c.key && m_pIBon != NULL)
		{
			BYTE others = 0;
			for (auto pInstance : g_InstanceList)
				if (pInstance != this && pInstance->m_pIBon == m_pIBon)
					others = 1;
			if (score == 3 || !others || score == 1)
			{
				space = c.space;
				channel = c.channel;
				return ROUTE_OK;
			}
		}
		if (score == 0 && m_pIBon != NULL)
			return ROUTE_LOCKED;	// keep receiving what we have

		DetachTuner();
		if (score == 3)
		{
			// the normal code finds the instance receiving this channel and joins it
			m_pDriversMapKey = c.key;
		}
		else
		{
			if (!SelectBonDriver(c.key, bChannelLock))
			{
				RouteLog("group %s: no driver could be selected", c.key);
				DetachTuner();
				continue;
			}
			if (m_pIBon == NULL && (CreateBonDriver() == NULL || m_pIBon2 == NULL))
			{
				RouteLog("group %s: CreateBonDriver failed (%s)", c.key, m_strBonDriver);
				DetachTuner();
				continue;
			}
			if (!m_bTunerOpen)
			{
				m_bTunerOpen = OpenTuner();
				if (!m_bTunerOpen)
				{
					RouteLog("group %s: OpenTuner failed (%s)", c.key, m_strBonDriver);
					DetachTuner();
					continue;
				}
			}
		}
		space = c.space;
		channel = c.channel;
		return ROUTE_OK;
	}
	RouteLog("no tuner for space %u channel %u", space, channel);
	return ROUTE_NO_TUNER;
}
