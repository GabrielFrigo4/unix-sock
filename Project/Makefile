.POSIX:
.SILENT:

MAKEFLAGS += --no-print-directory -s

CC       = cc
STD      = -std=c23
CFLAGS   = $(STD) -fstack-protector-strong -fPIE -O2
WFLAGS   = -Wformat=2 -Wall -Wextra -Wvla -Wpedantic -Wshadow -Wconversion -Wsign-conversion -Wstrict-prototypes -Wmissing-prototypes -Werror
CPPFLAGS = -I./inc -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=202405L -D_FORTIFY_SOURCE=2
LDFLAGS  = -pie -Wl,-z,relro,-z,now
LDLIBS   = -lcrypto
TARGET   = game

SRCDIR   = src
INCDIR   = inc
OBJDIR   = obj
DATADIR  = data
TESTDIR  = tests

HEADERS  = $(INCDIR)/api.h $(INCDIR)/auth.h $(INCDIR)/game.h $(INCDIR)/http.h $(INCDIR)/main.h $(INCDIR)/server.h
OBJECTS  = $(OBJDIR)/api.o $(OBJDIR)/auth.o $(OBJDIR)/game.o $(OBJDIR)/http.o $(OBJDIR)/main.o $(OBJDIR)/server.o

.PHONY: all build debug debug-musl test run update clean clear erase clangd
all: build

build: $(TARGET)

debug:
	$(MAKE) CFLAGS="$(STD) -fstack-protector-strong -fPIE -O1 -g -fsanitize=address,undefined" clean build

debug-musl:
	$(MAKE) CFLAGS="$(STD) -fstack-protector-strong -fPIE -O1 -g -fno-omit-frame-pointer" clean build

$(TARGET): $(OBJECTS)
	$(CC) $(CFLAGS) $(WFLAGS) $(LDFLAGS) $(OBJECTS) $(LDLIBS) -o $@

$(OBJDIR)/api.o: $(SRCDIR)/api.c $(HEADERS)
	mkdir -p $(OBJDIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WFLAGS) -c $(SRCDIR)/api.c -o $@

$(OBJDIR)/auth.o: $(SRCDIR)/auth.c $(HEADERS)
	mkdir -p $(OBJDIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WFLAGS) -c $(SRCDIR)/auth.c -o $@

$(OBJDIR)/game.o: $(SRCDIR)/game.c $(HEADERS)
	mkdir -p $(OBJDIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WFLAGS) -c $(SRCDIR)/game.c -o $@

$(OBJDIR)/http.o: $(SRCDIR)/http.c $(HEADERS)
	mkdir -p $(OBJDIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WFLAGS) -c $(SRCDIR)/http.c -o $@

$(OBJDIR)/main.o: $(SRCDIR)/main.c $(HEADERS)
	mkdir -p $(OBJDIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WFLAGS) -c $(SRCDIR)/main.c -o $@

$(OBJDIR)/server.o: $(SRCDIR)/server.c $(HEADERS)
	mkdir -p $(OBJDIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WFLAGS) -c $(SRCDIR)/server.c -o $@

test: build
	mkdir -p $(OBJDIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WFLAGS) $(TESTDIR)/test_game.c $(SRCDIR)/game.c $(LDFLAGS) $(LDLIBS) -o $(OBJDIR)/test_game
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WFLAGS) $(TESTDIR)/test_auth.c $(SRCDIR)/auth.c $(LDFLAGS) $(LDLIBS) -o $(OBJDIR)/test_auth
	./$(OBJDIR)/test_game
	./$(OBJDIR)/test_auth
	python3 -m unittest $(TESTDIR)/test_http_integration.py

run: build
	./$(TARGET)

update: build
	./update-server.sh $(TARGET)
	./update-server.sh web

clean clear:
	rm -rf $(OBJDIR) $(TARGET)

erase: clean
	rm -rf $(DATADIR)

clangd: clean
	command -v bear >/dev/null 2>&1 && bear -- $(MAKE) build || echo "bear não instalado"
