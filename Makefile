.POSIX:
.SILENT:

MAKEFLAGS += --no-print-directory -s

# ----------------------------------------------------------------
# Makefile: Posix Socket Web Server (Root Orchestrator)
# License: MIT (c) 2026 GabrielFrigo
# ----------------------------------------------------------------

.PHONY: actions actions-audit actions-logs actions-logs-all actions-rerun actions-cancel all help build run update clean erase clangd format clang-format prettier lint hooks ci

ACTIONS_REPOS = .
UI            = sh .scripts/ui.sh

### ================================
### HELP & DOCUMENTATION
### ================================
help:
	. ./.scripts/ui.sh; \
	printf "\n  Posix Socket — Servidor HTTP Concorrente C23 / FreeBSD kqueue\n"; \
	_ui_help_sec "Compilação & Execução:"; \
	_ui_help_cmd "build"          "Compila o servidor HTTP concorrente em Project/"; \
	_ui_help_cmd "run"            "Executa o servidor localmente (porta padrão/admin)"; \
	_ui_help_cmd "update"         "Dispara deploy e sincronização com o servidor Oracle"; \
	_ui_help_cmd "clean"          "Remove objetos e binários compilados em Project/"; \
	_ui_help_cmd "erase"          "Remove objetos, binários e a pasta de dados data/"; \
	_ui_help_cmd "clangd"         "Gera compile_commands.json via bear para o LSP clangd"; \
	_ui_help_sec "Qualidade & Governança:"; \
	_ui_help_cmd "format"         "Formata fontes C (clang-format) e Markdown (Prettier)"; \
	_ui_help_cmd "clang-format"   "Formata arquivos C com clang-format"; \
	_ui_help_cmd "prettier"       "Formata arquivos Markdown com Prettier"; \
	_ui_help_cmd "lint"           "Valida formatação com Prettier sem alterar arquivos"; \
	_ui_help_cmd "hooks"          "Configura e ativa os quality gates locais (.githooks)"; \
	_ui_help_cmd "ci"             "Executa pipeline local de validação e compilação"; \
	_ui_help_sec "CI/CD & GitHub Actions:"; \
	_ui_help_cmd "actions"          "Resumo enxuto dos últimos runs de CI/CD (via gh)"; \
	_ui_help_cmd "actions-audit"    "Auditoria estruturada de CI/CD (jobs, falhas e sinais)"; \
	_ui_help_cmd "actions-logs"     "Exibe logs de falha dos últimos runs (via gh)"; \
	_ui_help_cmd "actions-logs-all" "Exibe log completo de todos os últimos runs (via gh)"; \
	_ui_help_cmd "actions-rerun"    "Re-executa apenas jobs falhos/cancelados"; \
	_ui_help_cmd "actions-cancel"   "Cancela todos os runs ativos/travados"; \
	printf '\n'

all: help

### ================================
### BUILD & EXECUTION PROJECT
### ================================
build:
	$(UI) step "Delegando compilação para Project/Makefile..."
	(cd Project && $(MAKE) build)

run:
	echo "🟢 Iniciando servidor a partir de Project/..."
	(cd Project && $(MAKE) run)

update:
	$(UI) step "Disparando atualização remota via Project/..."
	(cd Project && $(MAKE) update)

clean:
	$(UI) step "Limpando artefatos de compilação em Project/, caches e .venv..."
	(cd Project && $(MAKE) clean)
	rm -rf .venv
	find . -type d -name "__pycache__" -exec rm -rf {} + 2> "/dev/null" || true

erase:
	echo "🔥 Executando apagamento total em Project/..."
	(cd Project && $(MAKE) erase)

clangd:
	echo "📝 Atualizando compile_commands.json em Project/..."
	(cd Project && $(MAKE) clangd)

### ================================
### GOVERNANCE & QUALITY GATES
### ================================
format: clang-format prettier
	$(UI) ok "Formatação concluída!"
clang-format:
	$(UI) step "Formatando arquivos C/Header com clang-format..."
	if command -v clang-format > "/dev/null" 2>&1; then \
		find Project/src Project/inc -type f \( -name "*.c" -o -name "*.h" \) -exec clang-format -i {} + 2> "/dev/null" || true; \
	fi

prettier:
	$(UI) step "Formatando arquivos com Prettier..."
	if command -v prettier > "/dev/null" 2>&1; then \
		find . -type f \( -name "*.md" -o -name "*.json" -o -name "*.jsonc" -o -name "*.yml" -o -name "*.yaml" -o -name "*.html" -o -name "*.css" \) \
			-not -path "*/.git/*" -not -path "*/.venv/*" -not -path "*/node_modules/*" \
			-not -path "*/var/*" -not -path "*/tmp/*" -not -path "*/build/*" -not -path "*/dist/*" \
			-not -path "*/target/*" -not -path "*/.cache/*" \
			-exec prettier --write {} + 2> "/dev/null" || true; \
	elif command -v npx > "/dev/null" 2>&1; then \
		find . -type f \( -name "*.md" -o -name "*.json" -o -name "*.jsonc" -o -name "*.yml" -o -name "*.yaml" -o -name "*.html" -o -name "*.css" \) \
			-not -path "*/.git/*" -not -path "*/.venv/*" -not -path "*/node_modules/*" \
			-not -path "*/var/*" -not -path "*/tmp/*" -not -path "*/build/*" -not -path "*/dist/*" \
			-not -path "*/target/*" -not -path "*/.cache/*" \
			-exec npx --yes prettier --write {} + 2> "/dev/null" || true; \
	fi

lint:
	$(UI) step "Validando formatação com Prettier..."
	if command -v prettier > "/dev/null" 2>&1; then \
		find . -type f \( -name "*.md" -o -name "*.json" -o -name "*.jsonc" -o -name "*.yml" -o -name "*.yaml" -o -name "*.html" -o -name "*.css" \) \
			-not -path "*/.git/*" -not -path "*/.venv/*" -not -path "*/node_modules/*" \
			-not -path "*/var/*" -not -path "*/tmp/*" -not -path "*/build/*" -not -path "*/dist/*" \
			-not -path "*/target/*" -not -path "*/.cache/*" \
			-exec prettier --check {} +; \
	elif command -v npx > "/dev/null" 2>&1; then \
		find . -type f \( -name "*.md" -o -name "*.json" -o -name "*.jsonc" -o -name "*.yml" -o -name "*.yaml" -o -name "*.html" -o -name "*.css" \) \
			-not -path "*/.git/*" -not -path "*/.venv/*" -not -path "*/node_modules/*" \
			-not -path "*/var/*" -not -path "*/tmp/*" -not -path "*/build/*" -not -path "*/dist/*" \
			-not -path "*/target/*" -not -path "*/.cache/*" \
			-exec npx --yes prettier --check {} +; \
	fi

hooks:
	echo "⚓ Configurando permissões e ativando .githooks..."
	chmod 0755 .githooks/* 2> "/dev/null" || true
	git config core.hooksPath .githooks 2> "/dev/null" || true
	$(UI) ok "Posix Socket: core.hooksPath -> .githooks"

ci: lint build
	$(UI) ok "Pipeline local de validação e build concluída com sucesso!"

### ================================
### GITHUB ACTIONS CLI
### ================================
actions:
	PYTHONDONTWRITEBYTECODE=1 python3 .scripts/actions.py summary $(ACTIONS_REPOS)

actions-audit:
	PYTHONDONTWRITEBYTECODE=1 python3 .scripts/actions.py audit $(ACTIONS_REPOS)

actions-logs:
	PYTHONDONTWRITEBYTECODE=1 python3 .scripts/actions.py logs-failed $(ACTIONS_REPOS)

actions-logs-all:
	PYTHONDONTWRITEBYTECODE=1 python3 .scripts/actions.py logs-all $(ACTIONS_REPOS)

actions-rerun:
	PYTHONDONTWRITEBYTECODE=1 python3 .scripts/actions.py rerun $(ACTIONS_REPOS)

actions-cancel:
	PYTHONDONTWRITEBYTECODE=1 python3 .scripts/actions.py cancel $(ACTIONS_REPOS)

.PHONY: test audit
test:
	$(MAKE) -C Project test

audit:
	$(MAKE) -C Project clean build test
