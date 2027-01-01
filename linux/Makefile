ROOT := ..
CXX ?= g++
CXXFLAGS ?= -O2 -g -Wall -Wextra -Wcomment -Wno-unused-parameter -Wno-sign-compare -std=c++17
COMMON_FLAGS := -I$(ROOT)/linux/compat -I$(ROOT) -I$(ROOT)/inc -I$(ROOT)/BonDriverProxyEx -I$(ROOT)/BonDriver_Proxy -I$(ROOT)/BonDriver_Proxy/inc -DUSE_B25_DECODER_DLL -DUSE_B61_DECODER_DLL -DNDEBUG
LDFLAGS := -pthread -ldl
# Upper bound for the whole end-to-end test (server start, client run, server stop).
TEST_TIMEOUT ?= 240

all: BonDriverProxyEx BonDriver_Proxy.so

BonDriverProxyEx: $(ROOT)/BonDriverProxyEx/BonDriverProxyEx.cpp
	$(CXX) $(CXXFLAGS) $(COMMON_FLAGS) $< -o $@ $(LDFLAGS)

BonDriver_Proxy.so: $(ROOT)/BonDriver_Proxy/BonDriver_Proxy.cpp
	$(CXX) $(CXXFLAGS) $(COMMON_FLAGS) -fPIC -shared $< -o $@ $(LDFLAGS)

# ---- end-to-end test ----
TESTDIR := test
test: BonDriverProxyEx BonDriver_Proxy.so $(TESTDIR)/DummyBonDriver.so $(TESTDIR)/test_proxy
	timeout -k 10 $(TEST_TIMEOUT) python3 $(TESTDIR)/run_test.py

$(TESTDIR)/DummyBonDriver.so: $(TESTDIR)/DummyBonDriver.cpp
	$(CXX) $(CXXFLAGS) $(COMMON_FLAGS) -fPIC -shared $< -o $@ $(LDFLAGS)

$(TESTDIR)/test_proxy: $(TESTDIR)/test_proxy.cpp
	$(CXX) $(CXXFLAGS) $(COMMON_FLAGS) $< -o $@ $(LDFLAGS)

clean:
	rm -f BonDriverProxyEx BonDriver_Proxy.so BonDriverProxyEx.ini BonDriver_Proxy.ini DummyBonDriver.so $(TESTDIR)/DummyBonDriver.so $(TESTDIR)/test_proxy

.PHONY: all test clean
