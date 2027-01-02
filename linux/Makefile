ROOT := ..
CXX ?= g++
CXXFLAGS ?= -O2 -g -Wall -Wextra -Wcomment -Wno-unused-parameter -Wno-sign-compare -std=c++17
COMMON_FLAGS := -I$(ROOT)/linux/compat -I$(ROOT) -I$(ROOT)/inc -I$(ROOT)/BonDriverProxyEx -I$(ROOT)/BonDriver_Proxy -I$(ROOT)/BonDriver_Proxy/inc -DUSE_B25_DECODER_DLL -DUSE_B61_DECODER_DLL -DNDEBUG
LDFLAGS := -pthread -ldl
# Upper bound for the whole end-to-end test (server start, client run, server stop).
TEST_TIMEOUT ?= 240

all: BonDriverProxyEx BonDriver_Proxy.so

BonDriverProxyEx: $(ROOT)/BonDriverProxyEx/BonDriverProxyEx.cpp $(ROOT)/BonDriverProxyEx/BonDriverProxyEx.h $(ROOT)/BonDriverProxyEx/Routing.h $(ROOT)/BonDriverProxyEx/RoutingServer.inl $(ROOT)/BonDriverProxyEx/IniCheck.h $(ROOT)/BonDriverProxyEx/IniCheckServer.inl $(ROOT)/BonDriverProxyEx/BondServer.inl $(ROOT)/BonDriverProxyEx/CreateTimeout.inl $(ROOT)/BonDriverProxyEx/GroupLock.inl $(ROOT)/BonDriverProxyEx/TsmfBond.h
	$(CXX) $(CXXFLAGS) $(COMMON_FLAGS) $< -o $@ $(LDFLAGS)

BonDriver_Proxy.so: $(ROOT)/BonDriver_Proxy/BonDriver_Proxy.cpp
	$(CXX) $(CXXFLAGS) $(COMMON_FLAGS) -fPIC -shared $< -o $@ $(LDFLAGS)

# ---- end-to-end test ----
TESTDIR := test
test: BonDriverProxyEx BonDriver_Proxy.so $(TESTDIR)/DummyBonDriver.so $(TESTDIR)/test_proxy $(TESTDIR)/test_route $(TESTDIR)/test_inicheck $(TESTDIR)/test_bond $(TESTDIR)/test_tsmfbond $(TESTDIR)/test_lock $(TESTDIR)/test_stress BonDriverProxyEx.asan
	bash $(TESTDIR)/test_settings.sh
	$(TESTDIR)/test_tsmfbond
	$(TESTDIR)/test_inicheck $(ROOT)/BonDriverProxyEx_Sample.ini
	timeout -k 10 $(TEST_TIMEOUT) python3 $(TESTDIR)/run_test.py
	timeout -k 10 $(TEST_TIMEOUT) python3 $(TESTDIR)/run_route_test.py
	timeout -k 10 $(TEST_TIMEOUT) python3 $(TESTDIR)/run_bond_test.py
	timeout -k 10 $(TEST_TIMEOUT) python3 $(TESTDIR)/run_lock_test.py
	timeout -k 10 600 python3 $(TESTDIR)/run_stress_test.py 60 3
	GROUP_LOCK=0 timeout -k 10 600 python3 $(TESTDIR)/run_stress_test.py 60 1
	NO_PUBLISH=1 timeout -k 10 600 python3 $(TESTDIR)/run_stress_test.py 60 3

$(TESTDIR)/test_route: $(TESTDIR)/test_route.cpp
	$(CXX) $(CXXFLAGS) $(COMMON_FLAGS) $< -o $@ $(LDFLAGS)

$(TESTDIR)/test_bond: $(TESTDIR)/test_bond.cpp
	$(CXX) $(CXXFLAGS) $(COMMON_FLAGS) $< -o $@ $(LDFLAGS)

$(TESTDIR)/test_lock: $(TESTDIR)/test_lock.cpp
	$(CXX) $(CXXFLAGS) $(COMMON_FLAGS) $< -o $@ $(LDFLAGS)

$(TESTDIR)/test_tsmfbond: $(TESTDIR)/test_tsmfbond.cpp $(ROOT)/BonDriverProxyEx/TsmfBond.h
	$(CXX) $(CXXFLAGS) $(COMMON_FLAGS) $< -o $@ $(LDFLAGS)

$(TESTDIR)/DummyBonDriver.so: $(TESTDIR)/DummyBonDriver.cpp
	$(CXX) $(CXXFLAGS) $(COMMON_FLAGS) -fPIC -shared $< -o $@ $(LDFLAGS)

$(TESTDIR)/test_proxy: $(TESTDIR)/test_proxy.cpp
	$(CXX) $(CXXFLAGS) $(COMMON_FLAGS) $< -o $@ $(LDFLAGS)

$(TESTDIR)/test_stress: $(TESTDIR)/test_stress.cpp
	$(CXX) $(CXXFLAGS) $(COMMON_FLAGS) $< -o $@ $(LDFLAGS)

$(TESTDIR)/test_inicheck: $(TESTDIR)/test_inicheck.cpp $(ROOT)/BonDriverProxyEx/IniCheck.h $(ROOT)/BonDriverProxyEx/Routing.h
	$(CXX) $(CXXFLAGS) $(COMMON_FLAGS) $< -o $@ $(LDFLAGS)

# load test; "make BonDriverProxyEx.asan" first to run the server under AddressSanitizer
stress: BonDriverProxyEx BonDriver_Proxy.so $(TESTDIR)/DummyBonDriver.so $(TESTDIR)/test_stress
	timeout -k 10 900 python3 $(TESTDIR)/run_stress_test.py 60 5

BonDriverProxyEx.asan: BonDriverProxyEx
	$(CXX) $(CXXFLAGS) $(COMMON_FLAGS) -fsanitize=address -fno-omit-frame-pointer $(ROOT)/BonDriverProxyEx/BonDriverProxyEx.cpp -o $@ $(LDFLAGS)

clean:
	rm -f $(TESTDIR)/test_inicheck BonDriverProxyEx BonDriverProxyEx.asan $(TESTDIR)/test_stress BonDriver_Proxy.so BonDriverProxyEx.ini BonDriver_Proxy.ini DummyBonDriver.so $(TESTDIR)/DummyBonDriver.so $(TESTDIR)/test_proxy $(TESTDIR)/test_route $(TESTDIR)/test_bond $(TESTDIR)/test_tsmfbond $(TESTDIR)/test_lock
	rm -rf $(TESTDIR)/route_work $(TESTDIR)/bond_work $(TESTDIR)/lock_work

.PHONY: all test stress clean
