.POSIX:
.SILENT:

MAKEFLAGS += --no-print-directory -s

# ----------------------------------------------------------------
# Makefile: Posix Socket Web Server (Root Orchestrator)
# License: MIT (c) 2026 GabrielFrigo
# ----------------------------------------------------------------

_PY_           = python3
_PY_Windows_NT = python
PYTHON        ?= $(_PY_$(OS))

PY            = $(PYTHON) -B -X utf8
UI            = $(PY) .scripts/_ui.py
TASKS         = $(PY) .scripts/tasks
ACTIONS_REPOS = .

.PHONY: all help build run deploy update clean erase clangd format clang-format prettier lint hooks ci test audit actions actions-audit actions-logs actions-logs-all actions-rerun actions-cancel

all: help

### ================================
### HELP & DOCUMENTATION
### ================================
help:
	$(UI) help-header "Posix Socket - Servidor HTTP Concorrente C23 / kqueue / epoll / poll"
	$(UI) help-sec "Compilação & Execução:"
	$(UI) help-cmd "build"            "Compila o servidor HTTP concorrente em Project/"
	$(UI) help-cmd "run"              "Executa o servidor localmente (porta padrão/admin)"
	$(UI) help-cmd "test"             "Executa a suíte de testes em Project/"
	$(UI) help-cmd "audit"            "Executa clean build test em Project/"
	$(UI) help-cmd "deploy"           "Publica game e web via Python (tarfile + ssh)"
	$(UI) help-cmd "update"           "Alias para deploy"
	$(UI) help-cmd "clean"            "Remove objetos e binários compilados em Project/"
	$(UI) help-cmd "erase"            "Remove objetos, binários e a pasta de dados data/"
	$(UI) help-cmd "clangd"           "Gera compile_commands.json via bear para o LSP clangd"
	$(UI) help-sec "Qualidade & Governança:"
	$(UI) help-cmd "format"           "Formata fontes C (clang-format) e Markdown (Prettier)"
	$(UI) help-cmd "clang-format"     "Formata arquivos C com clang-format"
	$(UI) help-cmd "prettier"         "Formata arquivos Markdown com Prettier"
	$(UI) help-cmd "lint"             "Valida formatação com Prettier sem alterar arquivos"
	$(UI) help-cmd "hooks"            "Configura e ativa os quality gates locais (.githooks)"
	$(UI) help-cmd "ci"               "Executa pipeline local de validação e compilação"
	$(UI) help-sec "CI/CD & GitHub Actions:"
	$(UI) help-cmd "actions"          "Resumo enxuto dos últimos runs de CI/CD (via gh)"
	$(UI) help-cmd "actions-audit"    "Auditoria estruturada de CI/CD (jobs, falhas e sinais)"
	$(UI) help-cmd "actions-logs"     "Exibe logs de falha dos últimos runs (via gh)"
	$(UI) help-cmd "actions-logs-all" "Exibe log completo de todos os últimos runs (via gh)"
	$(UI) help-cmd "actions-rerun"    "Re-executa apenas jobs falhos/cancelados"
	$(UI) help-cmd "actions-cancel"   "Cancela todos os runs ativos/travados"
	$(UI) blank

### ================================
### BUILD & EXECUTION PROJECT
### ================================
build:
	$(UI) step "Delegando compilação para Project/Makefile..."
	$(MAKE) -C Project build

run:
	$(UI) info "Iniciando servidor a partir de Project/..."
	$(MAKE) -C Project run

deploy:
	$(UI) step "Disparando deploy portável via Project/scripts/deploy.py..."
	$(MAKE) -C Project deploy

update: deploy

clean:
	$(UI) step "Limpando artefatos de compilação em Project/, caches e .venv..."
	$(MAKE) -C Project clean
	$(PY) -c "import shutil; shutil.rmtree('.venv', ignore_errors=True)"
	$(TASKS) clean

erase:
	$(UI) warn "Executando apagamento total em Project/..."
	$(MAKE) -C Project erase

clangd:
	$(UI) info "Atualizando compile_commands.json em Project/..."
	$(MAKE) -C Project clangd

### ================================
### GOVERNANCE & QUALITY GATES
### ================================
format: clang-format prettier
	$(UI) ok "Formatação concluída!"

clang-format:
	$(UI) step "Formatando arquivos C/Header com clang-format..."
	$(PY) -c "import pathlib, shutil, subprocess; cf = shutil.which('clang-format'); files = [str(p) for d in ('Project/src', 'Project/inc') for p in pathlib.Path(d).rglob('*') if p.suffix in ('.c', '.h')]; subprocess.run([cf, '-i', *files], check=False) if cf and files else None"

prettier:
	$(UI) step "Formatando arquivos com Prettier..."
	$(TASKS) prettier --write

lint:
	$(UI) step "Validando formatação com Prettier..."
	$(TASKS) prettier --check

hooks:
	$(UI) step "Configurando permissões e ativando .githooks..."
	$(TASKS) hooks
	$(UI) ok "Posix Socket: core.hooksPath -> .githooks"

ci: lint build
	$(UI) ok "Pipeline local de validação e build concluída com sucesso!"

test:
	$(MAKE) -C Project test

audit:
	$(MAKE) -C Project clean build test

### ================================
### GITHUB ACTIONS CLI
### ================================
actions:
	$(PY) .scripts/actions.py summary $(ACTIONS_REPOS)

actions-audit:
	$(PY) .scripts/actions.py audit $(ACTIONS_REPOS)

actions-logs:
	$(PY) .scripts/actions.py logs-failed $(ACTIONS_REPOS)

actions-logs-all:
	$(PY) .scripts/actions.py logs-all $(ACTIONS_REPOS)

actions-rerun:
	$(PY) .scripts/actions.py rerun $(ACTIONS_REPOS)

actions-cancel:
	$(PY) .scripts/actions.py cancel $(ACTIONS_REPOS)
