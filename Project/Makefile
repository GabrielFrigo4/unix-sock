.POSIX:
.SILENT:

MAKEFLAGS += --no-print-directory -s

CC       = cc
CFLAGS   = -std=c23 -fstack-protector-strong -fPIE -flto -O2
WFLAGS   = -Wformat=2 -Wall -Wextra -Wvla -Wpedantic -Wshadow -Wconversion -Wsign-conversion -Werror -Wno-cpp -Wno-missing-field-initializers -Wno-unknown-warning-option
CPPFLAGS = -I./inc -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=202405L -D_FORTIFY_SOURCE=2
LDFLAGS  = -flto -pie -Wl,-z,relro,-z,now -lcrypto
TARGET   = game

SRCDIR   = src
INCDIR   = inc
OBJDIR   = obj
DATADIR  = data

HEADERS  = $(INCDIR)/api.h $(INCDIR)/auth.h $(INCDIR)/game.h $(INCDIR)/http.h $(INCDIR)/main.h $(INCDIR)/server.h
OBJECTS  = $(OBJDIR)/api.o $(OBJDIR)/auth.o $(OBJDIR)/game.o $(OBJDIR)/http.o $(OBJDIR)/main.o $(OBJDIR)/server.o

.PHONY: all
all: build

.PHONY: build
build: $(TARGET)

.PHONY: debug
debug:
	$(MAKE) CFLAGS="-std=c23 -fstack-protector-strong -fPIE -flto -O1 -g -fsanitize=address,undefined" clean build

$(TARGET): $(OBJECTS)
	echo "🔗 Ligando objetos e gerando binário '$(TARGET)'..."
	$(CC) $(CFLAGS) $(WFLAGS) $(LDFLAGS) $(OBJECTS) -o $@
	echo "✅ Executável '$(TARGET)' Gerado com Sucesso!"

$(OBJDIR)/api.o: $(SRCDIR)/api.c $(HEADERS)
	mkdir -p $(OBJDIR)
	echo "⚙️  Compilando $(SRCDIR)/api.c..."
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WFLAGS) -c $(SRCDIR)/api.c -o $@

$(OBJDIR)/auth.o: $(SRCDIR)/auth.c $(HEADERS)
	mkdir -p $(OBJDIR)
	echo "⚙️  Compilando $(SRCDIR)/auth.c..."
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WFLAGS) -c $(SRCDIR)/auth.c -o $@

$(OBJDIR)/game.o: $(SRCDIR)/game.c $(HEADERS)
	mkdir -p $(OBJDIR)
	echo "⚙️  Compilando $(SRCDIR)/game.c..."
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WFLAGS) -c $(SRCDIR)/game.c -o $@

$(OBJDIR)/http.o: $(SRCDIR)/http.c $(HEADERS)
	mkdir -p $(OBJDIR)
	echo "⚙️  Compilando $(SRCDIR)/http.c..."
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WFLAGS) -c $(SRCDIR)/http.c -o $@

$(OBJDIR)/main.o: $(SRCDIR)/main.c $(HEADERS)
	mkdir -p $(OBJDIR)
	echo "⚙️  Compilando $(SRCDIR)/main.c..."
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WFLAGS) -c $(SRCDIR)/main.c -o $@

$(OBJDIR)/server.o: $(SRCDIR)/server.c $(HEADERS)
	mkdir -p $(OBJDIR)
	echo "⚙️  Compilando $(SRCDIR)/server.c..."
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WFLAGS) -c $(SRCDIR)/server.c -o $@

.PHONY: run
run: build
	echo "🟢 Iniciando Servidor..."
	ADMIN_USER=admin ADMIN_PASS=admin ./$(TARGET)
	echo "🛑 Servidor Encerrado."

.PHONY: update
update: build
	echo "🚀 Enviando arquivos para o servidor Oracle..."
	./update-server.sh $(TARGET)
	./update-server.sh web
	echo "✅ Deploy concluído!"

.PHONY: clean clear
clean clear:
	rm -rf $(OBJDIR) $(TARGET)
	echo "🧹 Ambiente Limpo (Objetos e Binários Removidos)."

.PHONY: erase
erase: clean
	rm -rf $(DATADIR)
	echo "🔥 Apagamento Total! (Pasta de Dados também foi Destruída)."

.PHONY: clangd
clangd: clean
	bear -- $(MAKE) build
	echo "📝 Arquivo 'compile_commands.json' atualizado para o Clangd!"
