.POSIX:
.SILENT:

MAKEFLAGS += --no-print-directory -s

# ----------------------------------------------------------------
# Makefile: Posix Socket Web Server (C23 Build & Test)
# License: MIT (c) 2026 GabrielFrigo
# ----------------------------------------------------------------

_PY_           = python3
_PY_Windows_NT = python
PYTHON        ?= $(_PY_$(OS))

PY       = $(PYTHON) -B -X utf8
UI       = $(PY) ../.scripts/_ui.py

CC       = cc
STD     != $(PY) -c "import shutil, subprocess; cc = shutil.which('$(CC)'); r = subprocess.run([cc, '-std=c23', '-x', 'c', '-c', '-', '-o', '/dev/null'], input=b'int main(void){return 0;}\n', stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL) if cc else None; print('-std=c23' if r and r.returncode == 0 else '-std=c2x')"
COMPAT  != $(PY) -c "import shutil, subprocess; cc = shutil.which('$(CC)'); r = subprocess.run([cc, '$(STD)', '-x', 'c', '-c', '-', '-o', '/dev/null'], input=b'int main(void){void *p = nullptr; return p != nullptr;}\n', stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL) if cc else None; print('' if r and r.returncode == 0 else '\"-Dnullptr=((void*)0)\"')"
CFLAGS   = $(STD) $(COMPAT) -fstack-protector-strong -fPIE -O2
WFLAGS   = -Wformat=2 -Wall -Wextra -Wvla -Wpedantic -Wshadow -Wconversion -Wsign-conversion -Wstrict-prototypes -Wmissing-prototypes -Werror
CPPFLAGS = -I./inc -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=202405L -D_FORTIFY_SOURCE=2
LDFLAGS  = -pie -Wl,-z,relro,-z,now
LDLIBS   = -lcrypto
TARGET   = game

SRCDIR   = src
INCDIR   = inc
OBJDIR   = build
DATADIR  = data
TESTDIR  = tests

MKDIR_OBJ = $(PY) -c "import os; os.makedirs('$(OBJDIR)', exist_ok=True)"

HEADERS  = $(INCDIR)/api.h $(INCDIR)/auth.h $(INCDIR)/game.h $(INCDIR)/http.h $(INCDIR)/main.h $(INCDIR)/net_io.h $(INCDIR)/poller.h $(INCDIR)/server.h
OBJECTS  = $(OBJDIR)/api.o $(OBJDIR)/auth.o $(OBJDIR)/game.o $(OBJDIR)/http.o $(OBJDIR)/main.o $(OBJDIR)/net_io.o $(OBJDIR)/poller.o $(OBJDIR)/server.o

.PHONY: all help build debug debug-musl test run deploy update clean clear erase clangd
all: build

help:
	$(UI) help-header "Posix Socket Project - Build & Test C23"
	$(UI) help-sec "Compilação & Execução:"
	$(UI) help-cmd "build"            "Compila o servidor HTTP concorrente ($(TARGET))"
	$(UI) help-cmd "debug"            "Compila com ASan/UBSan e símbolos de depuração"
	$(UI) help-cmd "debug-musl"       "Compila em modo debug compatível com musl"
	$(UI) help-cmd "test"             "Executa testes unitários C e integração HTTP"
	$(UI) help-cmd "run"              "Executa o binário ./$(TARGET)"
	$(UI) help-cmd "deploy"           "Publica $(TARGET) e web via scripts/deploy.py"
	$(UI) help-cmd "update"           "Alias para deploy"
	$(UI) help-cmd "clean"            "Remove $(OBJDIR)/ e $(TARGET)"
	$(UI) help-cmd "erase"            "Remove $(OBJDIR)/, $(TARGET) e $(DATADIR)/"
	$(UI) help-cmd "clangd"           "Gera compile_commands.json via bear"
	$(UI) blank

build: $(TARGET)

debug:
	$(MAKE) CFLAGS="$(STD) $(COMPAT) -fstack-protector-strong -fPIE -O1 -g -fsanitize=address,undefined" clean build

debug-musl:
	$(MAKE) CFLAGS="$(STD) $(COMPAT) -fstack-protector-strong -fPIE -O1 -g -fno-omit-frame-pointer" clean build

$(TARGET): $(OBJECTS)
	$(CC) $(CFLAGS) $(WFLAGS) $(LDFLAGS) $(OBJECTS) $(LDLIBS) -o $@

$(OBJDIR)/api.o: $(SRCDIR)/api.c $(HEADERS)
	$(MKDIR_OBJ)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WFLAGS) -c $(SRCDIR)/api.c -o $@

$(OBJDIR)/auth.o: $(SRCDIR)/auth.c $(HEADERS)
	$(MKDIR_OBJ)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WFLAGS) -c $(SRCDIR)/auth.c -o $@

$(OBJDIR)/game.o: $(SRCDIR)/game.c $(HEADERS)
	$(MKDIR_OBJ)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WFLAGS) -c $(SRCDIR)/game.c -o $@

$(OBJDIR)/http.o: $(SRCDIR)/http.c $(HEADERS)
	$(MKDIR_OBJ)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WFLAGS) -c $(SRCDIR)/http.c -o $@

$(OBJDIR)/main.o: $(SRCDIR)/main.c $(HEADERS)
	$(MKDIR_OBJ)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WFLAGS) -c $(SRCDIR)/main.c -o $@

$(OBJDIR)/net_io.o: $(SRCDIR)/net_io.c $(HEADERS)
	$(MKDIR_OBJ)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WFLAGS) -c $(SRCDIR)/net_io.c -o $@

$(OBJDIR)/poller.o: $(SRCDIR)/poller.c $(HEADERS)
	$(MKDIR_OBJ)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WFLAGS) -c $(SRCDIR)/poller.c -o $@

$(OBJDIR)/server.o: $(SRCDIR)/server.c $(HEADERS)
	$(MKDIR_OBJ)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WFLAGS) -c $(SRCDIR)/server.c -o $@

test: build
	$(MKDIR_OBJ)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WFLAGS) $(TESTDIR)/test_game.c $(SRCDIR)/game.c $(LDFLAGS) $(LDLIBS) -o $(OBJDIR)/test_game
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WFLAGS) $(TESTDIR)/test_auth.c $(SRCDIR)/auth.c $(LDFLAGS) $(LDLIBS) -o $(OBJDIR)/test_auth
	./$(OBJDIR)/test_game
	./$(OBJDIR)/test_auth
	$(PY) -m unittest $(TESTDIR)/test_http_integration.py

run: build
	./$(TARGET)

deploy: build
	$(PY) scripts/deploy.py $(TARGET) web

update: deploy

clean clear:
	$(PY) -c "import os, shutil; shutil.rmtree('$(OBJDIR)', ignore_errors=True); os.path.exists('$(TARGET)') and os.remove('$(TARGET)')"

erase: clean
	$(PY) -c "import shutil; shutil.rmtree('$(DATADIR)', ignore_errors=True)"

clangd: clean
	$(PY) -c "import shutil, subprocess; bear = shutil.which('bear'); subprocess.run([bear, '--', '$(MAKE)', 'build'], check=False) if bear else print('bear nao instalado')"
