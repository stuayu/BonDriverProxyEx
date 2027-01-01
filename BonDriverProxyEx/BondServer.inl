// Virtual BonDriver which combines the carriers of one multi carrier (extended TSMF)
// stream into one TLV stream (included from BonDriverProxyEx.cpp). ASCII only.
//
// [BOND]
// name=tuners;channel,channel,...
//
// Every carrier is received by an internal session: a cProxyServerEx without a socket
// which is driven through its packet FIFOs. So tuners are chosen, shared and released
// exactly as for a network client. The bond thread is the only consumer of the replies
// and never takes g_Lock itself; the driver object is called under g_Lock and therefore
// only signals the thread, it never waits for it.

static const DWORD BOND_REPLY_WAIT = 30000;		// one request of an internal session
static const DWORD BOND_HEADER_WAIT = 10000;	// TSMF headers after tuning
static const DWORD BOND_STARTUP_STALL = 20000;	// no TLV output: realign, then retune
static const DWORD BOND_STALL = 10000;
static const size_t BOND_OUT_LIMIT = 64 * 1024 * 1024;

struct stBondDef {
	std::string name;					// group name clients select
	std::string tuners;					// group or publish name receiving the carriers
	std::vector<std::string> channels;	// channel name or "space/channel"
	std::string driver;					// "bond:<name>"
};
static std::vector<std::unique_ptr<stBondDef> > g_BondDefs;

static bool IsBondModule(HMODULE h)
{
	for (const auto &d : g_BondDefs)
		if ((HMODULE)d.get() == h)
			return true;
	return false;
}

static bool IsBondKey(const char *key)
{
	for (const auto &d : g_BondDefs)
		if (key && d->name == key)
			return true;
	return false;
}

static std::string BondTrim(const std::string &s)
{
	const size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
	return (a == std::string::npos) ? std::string() : s.substr(a, b - a + 1);
}

// Call after LoadRoutingSettings (publish names are known then).
static void LoadBondSettings(const char *szIniPath)
{
	static char buf[8192];
	g_BondDefs.clear();
	buf[0] = buf[1] = '\0';
	GetPrivateProfileSectionA("BOND", buf, sizeof(buf), szIniPath);
	for (const char *p = buf; *p; p += strlen(p) + 1)
	{
		const char *eq = strchr(p, '=');
		if (!eq || *p == ';')
			continue;
		std::unique_ptr<stBondDef> def(new stBondDef());
		def->name = BondTrim(std::string(p, eq - p));
		const std::string value(eq + 1);
		const size_t first = value.find(';');
		def->tuners = BondTrim(value.substr(0, first));
		if (first != std::string::npos)
		{
			std::string list = value.substr(first + 1);
			list = list.substr(0, list.find(';'));	// the rest is a comment
			for (size_t pos = 0; pos <= list.size();)
			{
				size_t comma = list.find(',', pos);
				if (comma == std::string::npos)
					comma = list.size();
				const std::string ch = BondTrim(list.substr(pos, comma - pos));
				if (!ch.empty())
					def->channels.push_back(ch);
				pos = comma + 1;
			}
		}
		bool ok = !def->name.empty() && def->channels.size() >= 2 && def->channels.size() <= 8;
		bool tunersKnown = false;
		for (const auto &pair : DriversMap)
		{
			if (route::equalsNoCase(pair.first, def->name.c_str()))
				ok = false;
			if (!IsBondKey(pair.first) && def->tuners == pair.first)
				tunersKnown = true;
		}
		for (const auto &pub : g_Publish)
		{
			if (route::equalsNoCase(pub.name.c_str(), def->name.c_str()))
				ok = false;
			if (route::equalsNoCase(pub.name.c_str(), def->tuners.c_str()))
				tunersKnown = true;
		}
		if (!ok || !tunersKnown)
		{
			RouteLog("warning: [BOND] %s: ignored (check the name, the tuner name and the channel list)", def->name.c_str());
			continue;
		}
		def->driver = "bond:" + def->name;
		char *key = new char[def->name.size() + 1];
		strcpy(key, def->name.c_str());
		std::vector<stDriver> &v = DriversMap.emplace(key, 1).first->second;
		stDriver &d = v[0];
		d.strBonDriver = &def->driver[0];
		d.hModule = (HMODULE)def.get();		// never loaded or freed, only compared
		d.bUsed = FALSE;
		d.bFailed = FALSE;
		d.dwLastAttempt = 0;
		d.nRetryCount = 0;
		d.loadCount = 0;
		d.bonNumber = 0;
		g_BondDefs.push_back(std::move(def));
	}
}

class cProxyServerEx::cBondDriver : public IBonDriver3 {
	// shared by the driver object and the bond thread; the last one deletes it
	struct stState {
		stBondDef def;
		cEvent stop;
		cCriticalSection lock;				// guards out / bytes
		std::deque<std::vector<BYTE> > out;
		size_t bytes;
		std::atomic<float> signal;
		stState(const stBondDef &d) : def(d), stop(TRUE, FALSE), bytes(0), signal(0) {}
	};
	struct stMember {
		cProxyServerEx *p;
		HANDLE hThread;
	};

	stBondDef m_def;
	std::shared_ptr<stState> m_state;
	std::vector<BYTE> m_current;
	BOOL m_open;

	void Stop()
	{
		if (m_state)
		{
			m_state->stop.Set();
			m_state.reset();
		}
	}

	static DWORD WINAPI MemberThread(LPVOID pv)
	{
		cProxyServerEx *p = static_cast<cProxyServerEx *>(pv);
		HRESULT hr = ::CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE | COINIT_SPEED_OVER_MEMORY);
		p->Process();
		if (SUCCEEDED(hr))
			::CoUninitialize();
		return 0;
	}

	static void CloseMembers(std::vector<stMember> &members)
	{
		for (auto &m : members)
			m.p->m_Error.Set();
		for (auto &m : members)
		{
			::WaitForSingleObject(m.hThread, INFINITE);
			::CloseHandle(m.hThread);
			delete m.p;		// releases the tuner
		}
		members.clear();
	}

	// Next reply to `cmd`. NULL: timeout, stop requested or the session ended.
	static cPacketHolder *Reply(stState &st, stMember &m, enumCommand cmd)
	{
		const DWORD start = ::GetTickCount();
		while (::GetTickCount() - start < BOND_REPLY_WAIT)
		{
			if (st.stop.IsSet())
				return NULL;
			cPacketHolder *ph = NULL;
			m.p->m_fifoSend.Pop(&ph);
			if (ph)
			{
				if (ph->GetCommand() == cmd)
					return ph;
				delete ph;
				continue;
			}
			if (::WaitForSingleObject(m.hThread, 0) == WAIT_OBJECT_0)
				return NULL;
			HANDLE h[2] = { st.stop, m.p->m_fifoSend.GetEventHandle() };
			::WaitForMultipleObjects(2, h, FALSE, 100);
		}
		return NULL;
	}

	static void Request(stMember &m, enumCommand cmd, const void *body, size_t size)
	{
		cPacketHolder *ph = new cPacketHolder(cmd, size);
		if (size)
			::memcpy(ph->m_pPacket->payload, body, size);
		m.p->m_fifoRecv.Push(ph);
	}

	static bool Ask(stState &st, stMember &m, enumCommand cmd, const void *body, size_t size)
	{
		Request(m, cmd, body, size);
		std::unique_ptr<cPacketHolder> r(Reply(st, m, cmd));
		return r && r->GetBodyLength() >= 1 && r->m_pPacket->payload[0] != 0;
	}

	static bool AskName(stState &st, stMember &m, enumCommand cmd, const DWORD *args, size_t count, route::tstr &name)
	{
		DWORD body[2];
		for (size_t i = 0; i < count; ++i)
			body[i] = ::htonl(args[i]);
		Request(m, cmd, body, count * sizeof(DWORD));
		std::unique_ptr<cPacketHolder> r(Reply(st, m, cmd));
		if (!r || r->GetBodyLength() < sizeof(TCHAR))
			return false;
		std::vector<TCHAR> text(r->GetBodyLength() / sizeof(TCHAR) + 1, 0);
		::memcpy(text.data(), r->m_pPacket->payload, (r->GetBodyLength() / sizeof(TCHAR)) * sizeof(TCHAR));
		name = text.data();
		return !name.empty();
	}

	static bool FindChannel(stState &st, stMember &m, const std::string &want, DWORD &space, DWORD &channel)
	{
		unsigned s, c;
		char rest;
		if (sscanf(want.c_str(), "%u/%u%c", &s, &c, &rest) == 2)
		{
			space = s;
			channel = c;
			return true;
		}
		const route::tstr target = route::normalize(route::tstr(want.begin(), want.end()));
		route::tstr name;
		for (DWORD sp = 0; sp < 64; ++sp)
		{
			if (!AskName(st, m, eEnumTuningSpace, &sp, 1, name))
				break;
			for (DWORD ch = 0; ch < 1024; ++ch)
			{
				const DWORD args[2] = { sp, ch };
				if (!AskName(st, m, eEnumChannelName, args, 2, name))
					break;
				if (route::normalize(name) == target)
				{
					space = sp;
					channel = ch;
					return true;
				}
			}
		}
		return false;
	}

	static bool Tune(stState &st, std::vector<stMember> &members)
	{
		for (size_t i = 0; i < st.def.channels.size(); ++i)
		{
			stMember m;
			m.p = new cProxyServerEx();
			m.p->m_bInternal = true;
			m.hThread = ::CreateThread(NULL, 0, MemberThread, m.p, 0, NULL);
			if (!m.hThread)
			{
				delete m.p;
				return false;
			}
			members.push_back(m);
			const char *step = "SelectBonDriver";
			bool ok = Ask(st, members.back(), eSelectBonDriver, st.def.tuners.c_str(), st.def.tuners.size() + 1);
			if (ok)
			{
				step = "CreateBonDriver";
				ok = Ask(st, members.back(), eCreateBonDriver, NULL, 0);
			}
			if (ok)
			{
				step = "OpenTuner";
				ok = Ask(st, members.back(), eOpenTuner, NULL, 0);
			}
			DWORD space = 0, channel = 0;
			if (ok)
			{
				step = "channel lookup";
				ok = FindChannel(st, members.back(), st.def.channels[i], space, channel);
			}
			if (ok)
			{
				step = "SetChannel";
				BYTE body[sizeof(DWORD) * 2 + 1];
				const DWORD s = ::htonl(space), c = ::htonl(channel);
				::memcpy(body, &s, sizeof(s));
				::memcpy(body + sizeof(DWORD), &c, sizeof(c));
				body[sizeof(DWORD) * 2] = 0;	// no channel lock
				Request(members.back(), eSetChannel2, body, sizeof(body));
				std::unique_ptr<cPacketHolder> r(Reply(st, members.back(), eSetChannel2));
				DWORD code = 0xff;
				if (r && r->GetBodyLength() == sizeof(DWORD))
				{
					::memcpy(&code, r->m_pPacket->payload, sizeof(code));
					code = ::ntohl(code);
				}
				ok = (code == 0);
				if (ok)
					RouteLog("bond %s: carrier %s tuned", st.def.name.c_str(), st.def.channels[i].c_str());
				else if (code == 1)
					step = "SetChannel (no free tuner)";
			}
			if (!ok)
			{
				if (!st.stop.IsSet())
					RouteLog("bond %s: %s failed for carrier %s (%s)", st.def.name.c_str(), step, st.def.channels[i].c_str(), st.def.tuners.c_str());
				return false;
			}
		}
		return true;
	}

	static void Output(stState &st, tsmf::BondCombiner &comb)
	{
		const size_t chunk = g_TsPacketBufSize;
		LOCK(st.lock);
		while (comb.pending() > 0)
		{
			std::vector<BYTE> v((std::min)(chunk, comb.pending()));
			v.resize(comb.read(v.data(), v.size()));
			if (v.empty())
				break;
			st.bytes += v.size();
			st.out.push_back(std::move(v));
		}
		while (st.bytes > BOND_OUT_LIMIT && !st.out.empty())
		{
			st.bytes -= st.out.front().size();
			st.out.pop_front();
		}
	}

	// where the data was lost: what every carrier delivered since the last report
	static void ReportCarriers(const stState &st, const tsmf::BondCombiner &comb, std::vector<unsigned long long> &bytes, DWORD elapsed)
	{
		const tsmf::BondStats s = comb.stats();
		for (size_t i = 0; i < bytes.size(); ++i)
		{
			const tsmf::CarrierStats &c = s.carriers[i];	// combiner order = carrier_sequence
			RouteLog("bond %s: carrier %u of %u: %.1f Mbps in, frames %llu ok / %llu short / %llu dropped, sync lost %llu",
				st.def.name.c_str(), (unsigned)(i + 1), (unsigned)bytes.size(), elapsed ? bytes[i] * 8.0 / 1000.0 / elapsed : 0.0,
				(unsigned long long)c.complete_frames, (unsigned long long)c.incomplete_frames,
				(unsigned long long)c.discarded_frames, (unsigned long long)c.sync_losses);
			bytes[i] = 0;
		}
	}

	// Returns when the carriers have to be tuned again (or on stop).
	static void Receive(stState &st, std::vector<stMember> &members)
	{
		const size_t n = members.size();
		std::vector<std::vector<BYTE> > head(n);		// data until the carrier order is known
		std::vector<int> order(n, -1);					// order[member] = carrier index
		std::vector<float> signal(n, 0);
		tsmf::BondCombiner comb(n);
		bool ordered = false, realigned = false, produced = false;
		DWORD lastOutput = ::GetTickCount(), lastReport = lastOutput;
		unsigned reported = 0;							// resyncs already logged
		std::vector<unsigned long long> bytes(n, 0);	// per carrier, in combiner order

		// what arrived while the other carriers were being tuned is older than theirs
		for (auto &m : members)
		{
			cPacketHolder *ph = NULL;
			for (m.p->m_fifoSend.Pop(&ph); ph; m.p->m_fifoSend.Pop(&ph))
			{
				delete ph;
				ph = NULL;
			}
		}

		while (!st.stop.IsSet())
		{
			std::vector<HANDLE> h;
			h.push_back(st.stop);
			for (auto &m : members)
				h.push_back(m.p->m_fifoSend.GetEventHandle());
			::WaitForMultipleObjects((DWORD)h.size(), h.data(), FALSE, 100);

			const DWORD now = ::GetTickCount();
			for (size_t i = 0; i < n; ++i)
			{
				if (::WaitForSingleObject(members[i].hThread, 0) == WAIT_OBJECT_0)
				{
					RouteLog("bond %s: the session of carrier %s ended", st.def.name.c_str(), st.def.channels[i].c_str());
					return;
				}
				for (int k = 0; k < 64; ++k)
				{
					cPacketHolder *ph = NULL;
					members[i].p->m_fifoSend.Pop(&ph);
					if (!ph)
						break;
					std::unique_ptr<cPacketHolder> packet(ph);
					if (!ph->IsTS() || ph->GetBodyLength() < sizeof(DWORD) * 2)
						continue;
					DWORD size, level;
					::memcpy(&size, ph->m_pPacket->payload, sizeof(size));
					::memcpy(&level, ph->m_pPacket->payload + sizeof(DWORD), sizeof(level));
					size = ::ntohl(size);
					level = ::ntohl(level);
					::memcpy(&signal[i], &level, sizeof(level));
					if (size > ph->GetBodyLength() - sizeof(DWORD) * 2)
						continue;
					const BYTE *data = ph->m_pPacket->payload + sizeof(DWORD) * 2;
					if (ordered)
						comb.push((size_t)order[i], data, size, ::GetTickCount64()), bytes[order[i]] += size;
					else
						head[i].insert(head[i].end(), data, data + size);
				}
			}
			st.signal = *std::min_element(signal.begin(), signal.end());

			if (!ordered)
			{
				std::vector<tsmf::ExtHeader> hd(n);
				size_t found = 0;
				for (size_t i = 0; i < n; ++i)
				{
					const size_t frame = tsmf::PACKET * (tsmf::SLOTS + 1);
					if (head[i].size() > frame * 64)
						head[i].erase(head[i].begin(), head[i].end() - frame * 16);
					// the last header: a retuned tuner may still deliver old data first
					if (head[i].size() >= frame * 8 && tsmf::find_last_header(head[i].data(), head[i].size(), hd[i]))
						++found;
				}
				std::vector<char> seen(n, 0);
				bool ok = (found == n);
				for (size_t i = 0; ok && i < n; ++i)
				{
					ok = hd[i].is_multi_carrier() && hd[i].number_of_carriers == n && hd[i].group_id == hd[0].group_id
						&& !seen[hd[i].carrier_sequence - 1];
					if (ok)
					{
						seen[hd[i].carrier_sequence - 1] = 1;
						order[i] = hd[i].carrier_sequence - 1;
					}
				}
				if (ok)
				{
					ordered = true;
					lastOutput = now;
					for (auto &v : head)
						v.clear();
					RouteLog("bond %s: combining group %u (%u carriers)", st.def.name.c_str(), (unsigned)hd[0].group_id, (unsigned)n);
				}
				else if (now - lastOutput >= BOND_HEADER_WAIT)
				{
					for (size_t i = 0; i < n; ++i)
					{
						tsmf::ExtHeader e;
						if (head[i].empty() || !tsmf::find_last_header(head[i].data(), head[i].size(), e))
							RouteLog("bond %s: carrier %s: no TSMF header (%zu bytes)", st.def.name.c_str(), st.def.channels[i].c_str(), head[i].size());
						else
							RouteLog("bond %s: carrier %s: group %u, carrier %u of %u", st.def.name.c_str(), st.def.channels[i].c_str(),
								(unsigned)e.group_id, (unsigned)e.carrier_sequence, (unsigned)e.number_of_carriers);
					}
					return;
				}
				continue;
			}

			comb.pump();
			if (now - lastReport >= 10000)
			{
				const unsigned resyncs = (unsigned)comb.stats().resyncs;
				if (resyncs != reported)
				{
					RouteLog("bond %s: data was lost on a carrier, aligned again %u time(s)", st.def.name.c_str(), resyncs - reported);
					ReportCarriers(st, comb, bytes, now - lastReport);
				}
				else
					std::fill(bytes.begin(), bytes.end(), 0);
				reported = resyncs;
				lastReport = now;
			}
			if (comb.pending() > 0)
			{
				Output(st, comb);
				lastOutput = now;
				produced = true;
				realigned = false;
			}
			else if (now - lastOutput >= ((!produced && !realigned) ? BOND_STARTUP_STALL : BOND_STALL))
			{
				const tsmf::BondStats s = comb.stats();
				RouteLog("bond %s: no TLV output (resyncs %u, %s)", st.def.name.c_str(), (unsigned)s.resyncs,
					realigned ? "tuning again" : "aligning again");
				ReportCarriers(st, comb, bytes, now - lastReport);
				lastReport = now;
				if (realigned)
					return;
				comb.clear();
				realigned = true;
				lastOutput = now;
			}
		}
	}

	static DWORD WINAPI BondThread(LPVOID pv)
	{
		std::unique_ptr<std::shared_ptr<stState> > holder(static_cast<std::shared_ptr<stState> *>(pv));
		stState &st = **holder;
		std::vector<stMember> members;
		while (!st.stop.IsSet())
		{
			if (Tune(st, members))
				Receive(st, members);
			CloseMembers(members);
			HANDLE h = st.stop;
			::WaitForSingleObject(h, 3000);
		}
		holder.reset();
		--g_BondThreads;
		return 0;
	}

public:
	explicit cBondDriver(const stBondDef &def) : m_def(def), m_open(FALSE) {}
	virtual ~cBondDriver() {}

	// IBonDriver
	const BOOL OpenTuner() { m_open = TRUE; return TRUE; }
	void CloseTuner() { Stop(); m_open = FALSE; }
	const BOOL SetChannel(const BYTE) { return FALSE; }
	const float GetSignalLevel() { return m_state ? m_state->signal.load() : 0.0f; }
	const DWORD WaitTsStream(const DWORD = 0) { return WAIT_OBJECT_0; }
	const DWORD GetReadyCount()
	{
		if (!m_state)
			return 0;
		LOCK(m_state->lock);
		return (DWORD)m_state->out.size();
	}
	const BOOL GetTsStream(BYTE *pDst, DWORD *pdwSize, DWORD *pdwRemain)
	{
		BYTE *p = NULL;
		if (!GetTsStream(&p, pdwSize, pdwRemain))
			return FALSE;
		if (*pdwSize)
			::memcpy(pDst, p, *pdwSize);
		return TRUE;
	}
	const BOOL GetTsStream(BYTE **ppDst, DWORD *pdwSize, DWORD *pdwRemain)
	{
		*pdwSize = *pdwRemain = 0;
		if (!m_state)
			return TRUE;
		LOCK(m_state->lock);
		if (m_state->out.empty())
			return TRUE;
		m_current = std::move(m_state->out.front());
		m_state->out.pop_front();
		m_state->bytes -= m_current.size();
		*ppDst = m_current.data();
		*pdwSize = (DWORD)m_current.size();
		*pdwRemain = (DWORD)m_state->out.size();
		return TRUE;
	}
	void PurgeTsStream()
	{
		if (!m_state)
			return;
		LOCK(m_state->lock);
		m_state->out.clear();
		m_state->bytes = 0;
	}
	void Release() { Stop(); delete this; }

	// IBonDriver2
	LPCTSTR GetTunerName() { return _T("BonDriverProxyEx bond"); }
	const BOOL IsTunerOpening() { return FALSE; }
	LPCTSTR EnumTuningSpace(const DWORD dwSpace) { return dwSpace == 0 ? _T("BOND") : NULL; }
	LPCTSTR EnumChannelName(const DWORD dwSpace, const DWORD dwChannel) { return (dwSpace == 0 && dwChannel == 0) ? _T("BS8K") : NULL; }
	const BOOL SetChannel(const DWORD dwSpace, const DWORD dwChannel)
	{
		if (!m_open || dwSpace != 0 || dwChannel != 0)
			return FALSE;
		if (!m_state)
		{
			m_state = std::make_shared<stState>(m_def);
			std::shared_ptr<stState> *holder = new std::shared_ptr<stState>(m_state);
			++g_BondThreads;
			HANDLE h = ::CreateThread(NULL, 0, BondThread, holder, 0, NULL);
			if (!h)
			{
				--g_BondThreads;
				delete holder;
				m_state.reset();
				return FALSE;
			}
			::CloseHandle(h);
		}
		return TRUE;
	}
	const DWORD GetCurSpace() { return 0; }
	const DWORD GetCurChannel() { return 0; }

	// IBonDriver3
	const DWORD GetTotalDeviceNum() { return 1; }
	const DWORD GetActiveDeviceNum() { return m_state ? 1 : 0; }
	const BOOL SetLnbPower(const BOOL) { return FALSE; }
};

IBonDriver *cProxyServerEx::CreateBondDriver()
{
	for (const auto &d : g_BondDefs)
		if ((HMODULE)d.get() == m_hModule)
			return new cBondDriver(*d);
	return NULL;
}
