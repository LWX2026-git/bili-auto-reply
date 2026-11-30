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
#
# 必须显式依赖全部 .so：bfd 只 include 头文件，源码层面看不出要这些库，
# 于是 make -j 会把链接和编译 .so 排到同一批里并行跑，
# 结果 ld 报 "cannot find -lbf_engine"。这里把 .so 列成前置依赖就串起来了。

$(BUILDDIR)/bfd: daemon/bfd.cpp $(SRCDIR)/bf_win32_posix.h \
                 $(addprefix $(BUILDDIR)/lib,$(addsuffix .so,$(LIBS))) | $(BUILDDIR)
	$(CXX) $(CXXFLAGS) -I$(SRCDIR) -o $@ $< -L$(BUILDDIR) \
	      -lbf_engine -lbf_report -lbf_core -lbf_bili -lbf_ai -lbf_net \
	      -Wl,-rpath,'$$ORIGIN:$$ORIGIN/../lib:$$ORIGIN/../lib/bigfish'

clean:
	rm -rf $(BUILDDIR)

install: all
	mkdir -p $(PREFIX)/lib/bigfish $(PREFIX)/bin
	cp $(BUILDDIR)/*.so $(PREFIX)/lib/bigfish/
	cp $(BUILDDIR)/bfd $(PREFIX)/bin/
	# 让动态链接器知道 $(PREFIX)/lib/bigfish 在哪。
	# 光把 .so 拷过去不够：bfd 的 RUNPATH 只覆盖了它自己所在目录的邻居，
	# 装到 /usr/local/bin 后就找不到 /usr/local/lib/bigfish 了。
	@if [ -d /etc/ld.so.conf.d ]; then \
	  echo "$(PREFIX)/lib/bigfish" > /etc/ld.so.conf.d/bigfish.conf 2>/dev/null || \
	  echo "  提示：没有写 /etc/ld.so.conf.d 的权限，请用 sudo make install"; \
	fi
	-ldconfig 2>/dev/null || true
	# systemd 单元只有存在 systemd 的机器才装
	@if [ -d /run/systemd/system ] && [ -f daemon/bigfish.service ]; then \
	  sed -e "s|@PREFIX@|$(PREFIX)|g" daemon/bigfish.service \
	      > /etc/systemd/system/bigfish.service 2>/dev/null && \
	  systemctl daemon-reload 2>/dev/null && \
	  echo "  已安装 systemd 单元：bigfish.service（systemctl enable --now bigfish 启用）" || \
	  echo "  提示：写 systemd 单元失败，请用 sudo make install"; \
	else \
	  echo "  这台机器没有 systemd，跳过服务注册（用 nohup setsid 直接跑 bfd 即可）"; \
	fi

uninstall:
	rm -rf $(PREFIX)/lib/bigfish $(PREFIX)/bin/bfd
