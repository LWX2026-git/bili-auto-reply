# ============================================================================
# B站自动回复 —— Linux/macOS 构建
#
#   make            构建全部 .so 和守护进程
#   make clean      清理
#   make install    装到 /usr/local
#
# 依赖：
#   Debian/Ubuntu:  apt install build-essential libcurl4-openssl-dev
#   RHEL/CentOS:    yum install gcc-c++ make libcurl-devel
#   macOS:          brew install curl
#
# 所有业务代码和 Windows 版完全共用，区别只在平台层：
#   网络  bf_net_posix.cpp (libcurl)   vs  bf_net.cpp (WinHTTP)
#   API   bf_win32_posix.h 兼容层       vs  <windows.h>
# ============================================================================

CXX      ?= g++
CXXFLAGS ?= -std=c++17 -O2 -fPIC -Wall -pthread
LDFLAGS  ?= -pthread
PREFIX   ?= /usr/local

SRCDIR   := src
BUILDDIR := build/linux

# 各模块（顺序即依赖顺序）
LIBS := bf_net bf_core bf_bili bf_ai bf_report bf_engine

.PHONY: all clean install uninstall daemon

all: $(addprefix $(BUILDDIR)/lib,$(addsuffix .so,$(LIBS))) $(BUILDDIR)/bfd

$(BUILDDIR):
	mkdir -p $(BUILDDIR)

# ---------------- 各模块 ----------------
#
# 每个 .so 都要带 $ORIGIN 的 rpath：RUNPATH 不传递给依赖库，
# libbf_bili.so 找 libbf_net.so 时用的是自己的 RUNPATH，不是 bfd 的。

$(BUILDDIR)/libbf_net.so: $(SRCDIR)/bf_net_posix.cpp $(SRCDIR)/bf_net.h | $(BUILDDIR)
	$(CXX) $(CXXFLAGS) -shared -o $@ $< -lcurl -Wl,-rpath,'$$ORIGIN'

$(BUILDDIR)/libbf_core.so: $(SRCDIR)/bf_core.cpp $(SRCDIR)/bf_core.h \
                           $(SRCDIR)/bf_win32_posix.h $(SRCDIR)/json.hpp | $(BUILDDIR)
	$(CXX) $(CXXFLAGS) -shared -o $@ $< -Wl,-rpath,'$$ORIGIN'

$(BUILDDIR)/libbf_bili.so: $(SRCDIR)/bf_bili.cpp $(SRCDIR)/bf_bili.h \
                           $(SRCDIR)/bf_win32_posix.h $(SRCDIR)/json.hpp | $(BUILDDIR)
	$(CXX) $(CXXFLAGS) -shared -o $@ $< -L$(BUILDDIR) -lbf_net -Wl,-rpath,'$$ORIGIN'

$(BUILDDIR)/libbf_ai.so: $(SRCDIR)/bf_ai.cpp $(SRCDIR)/bf_ai.h \
                         $(SRCDIR)/json.hpp | $(BUILDDIR)
	$(CXX) $(CXXFLAGS) -shared -o $@ $< -L$(BUILDDIR) -lbf_net -Wl,-rpath,'$$ORIGIN'

$(BUILDDIR)/libbf_report.so: $(SRCDIR)/bf_report.cpp $(SRCDIR)/bf_report.h \
                             $(SRCDIR)/bf_win32_posix.h $(SRCDIR)/json.hpp | $(BUILDDIR)
	$(CXX) $(CXXFLAGS) -shared -o $@ $< -L$(BUILDDIR) -lbf_core -lbf_bili -lbf_ai \
	      -Wl,-rpath,'$$ORIGIN'

$(BUILDDIR)/libbf_engine.so: $(SRCDIR)/bf_engine.cpp $(SRCDIR)/bf_engine.h \
                             $(SRCDIR)/bf_win32_posix.h $(SRCDIR)/json.hpp | $(BUILDDIR)
	$(CXX) $(CXXFLAGS) -shared -o $@ $< -L$(BUILDDIR) \
	      -lbf_core -lbf_bili -lbf_ai -lbf_report -Wl,-rpath,'$$ORIGIN'

# ---------------- 守护进程 ----------------
#
# 无界面版：跑引擎 + 提供 HTTP API 给 Windows 端远程查看。

$(BUILDDIR)/bfd: daemon/bfd.cpp $(SRCDIR)/bf_win32_posix.h | $(BUILDDIR)
	$(CXX) $(CXXFLAGS) -I$(SRCDIR) -o $@ $< -L$(BUILDDIR) \
	      -lbf_engine -lbf_report -lbf_core -lbf_bili -lbf_ai -lbf_net \
	      -Wl,-rpath,'$$ORIGIN:$$ORIGIN/../lib:$$ORIGIN/../lib/bigfish'

clean:
	rm -rf $(BUILDDIR)

install: all
	mkdir -p $(PREFIX)/lib/bigfish $(PREFIX)/bin
	cp $(BUILDDIR)/*.so $(PREFIX)/lib/bigfish/
	cp $(BUILDDIR)/bfd $(PREFIX)/bin/
	ldconfig 2>/dev/null || true

uninstall:
	rm -rf $(PREFIX)/lib/bigfish $(PREFIX)/bin/bfd
