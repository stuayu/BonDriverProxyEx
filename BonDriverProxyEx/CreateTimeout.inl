// [OPTION] CREATE_TIMEOUT: do not wait for ever in CreateBonDriver (included from
// BonDriverProxyEx.cpp). ASCII only.
//
// A BonDriver that relays another server waits for its reply. If that server accepts the
// connection and then stays silent, CreateBonDriver never returns, and because commands
// are handled under g_Lock the whole server stops. With CREATE_TIMEOUT the call runs on
// its own thread and is given up after the timeout. Until it really returns, the same
// driver fails at once, so the wait happens only once per silent driver.
// Off by default: a driver that ties its object to the creating thread must not use it.

static DWORD g_CreateTimeout;	// seconds, 0 = call directly

namespace createtimeout
{
	struct Call
	{
		std::mutex lock;
		std::condition_variable finished;
		bool done = false, abandoned = false;
		IBonDriver *result = nullptr;
	};

	static std::mutex g_StuckLock;
	static std::set<std::string> g_Stuck;	// drivers whose CreateBonDriver has not returned

	static IBonDriver *Invoke(IBonDriver *(*f)())
	{
		try { return f(); }
		catch (...) { OutputDebugStringA("BonDriverProxyEx: CreateBonDriver() exception\n"); }
		return nullptr;
	}

	static IBonDriver *Create(IBonDriver *(*f)(), const char *path)
	{
		if (g_CreateTimeout == 0)
			return Invoke(f);
		const std::string name = path;
		{
			std::lock_guard<std::mutex> stuck(g_StuckLock);
			if (g_Stuck.count(name))
				return nullptr;
		}
		// the module must stay loaded while the abandoned thread is inside it
		const HMODULE module = ::LoadLibraryA(path);
		if (!module)
			return nullptr;
		auto call = std::make_shared<Call>();
		std::thread([call, f, name, module]()
		{
			const HRESULT hr = ::CoInitializeEx(NULL, COINIT_MULTITHREADED);
			IBonDriver *p = Invoke(f);
			bool abandoned;
			{
				std::lock_guard<std::mutex> state(call->lock);
				abandoned = call->abandoned;
				if (!abandoned)
				{
					call->result = p;
					call->done = true;
				}
			}
			if (abandoned)
			{
				if (p)
				{
					try { p->Release(); }
					catch (...) {}
				}
				std::lock_guard<std::mutex> stuck(g_StuckLock);
				g_Stuck.erase(name);
			}
			else
				call->finished.notify_one();
			::FreeLibrary(module);
			if (SUCCEEDED(hr))
				::CoUninitialize();
		}).detach();

		std::unique_lock<std::mutex> state(call->lock);
		if (!call->finished.wait_for(state, std::chrono::seconds(g_CreateTimeout), [&call] { return call->done; }))
		{
			// listed before the thread can see "abandoned", so that it always removes it
			std::lock_guard<std::mutex> stuck(g_StuckLock);
			g_Stuck.insert(name);
			call->abandoned = true;
			RouteLog("CreateBonDriver did not return in %lu s: %s", static_cast<unsigned long>(g_CreateTimeout), name.c_str());
			return nullptr;
		}
		return call->result;
	}
}
