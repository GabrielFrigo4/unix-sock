#!/usr/bin/env python3
"""Deploy portavel (Windows, Linux e FreeBSD) via tarfile + ssh nativo."""

from __future__ import annotations

import argparse
import io
import os
import shlex
import shutil
import subprocess
import sys
import tarfile
import time
from pathlib import Path

DEFAULT_TARGETS = ("game", "web")
CANDIDATE_KEYS = ("id_ed25519", "id_rsa", "id_ecdsa")


def discover_ssh_key() -> Path | None:
    """Resolve chave SSH via PERSONAL_SERVER_KEY ou caminhos padrao em ~/.ssh."""
    env_key = os.environ.get("PERSONAL_SERVER_KEY", "").strip()
    if env_key:
        path = Path(env_key).expanduser()
        if not path.is_file():
            raise FileNotFoundError(f"Chave SSH definida em PERSONAL_SERVER_KEY nao encontrada: {path}")
        return path

    ssh_dir = Path.home() / ".ssh"
    for name in CANDIDATE_KEYS:
        candidate = ssh_dir / name
        if candidate.is_file():
            return candidate
    return None


def build_tar_gz(targets: list[Path]) -> bytes:
    """Empacota arquivos e diretorios alvo em memoria como tar.gz."""
    buf = io.BytesIO()
    with tarfile.open(fileobj=buf, mode="w:gz") as tf:
        for target in targets:
            tf.add(str(target), arcname=target.name)
    return buf.getvalue()


def build_remote_script(app_dir: str, names: list[str], stamp: str) -> str:
    """Gera comando POSIX remoto com staging atomico e rollback em caso de falha."""
    q_app = shlex.quote(app_dir)
    stage = f"{app_dir}/.stage-{stamp}"
    backup = f"{app_dir}/.bak-{stamp}"
    q_stage = shlex.quote(stage)
    q_backup = shlex.quote(backup)

    move_cmds: list[str] = []
    for name in names:
        q_name = shlex.quote(name)
        q_dst = shlex.quote(f"{app_dir}/{name}")
        q_src = shlex.quote(f"{stage}/{name}")
        q_bak = shlex.quote(f"{backup}/{name}")
        move_cmds.append(
            f"if [ -e {q_dst} ]; then mv {q_dst} {q_bak}; fi; "
            f"if ! mv {q_src} {q_dst}; then "
            f"rollback=1; break; "
            f"fi; "
            f"moved=\"$moved {q_name}\""
        )

    rollback_body = (
        f"for item in $moved; do "
        f"if [ -e {q_backup}/\"$item\" ]; then mv {q_backup}/\"$item\" {q_app}/\"$item\"; fi; "
        f"done; "
        f"rm -rf {q_stage} {q_backup}; exit 1"
    )

    return (
        f"set -eu; "
        f"mkdir -p {q_app} {q_stage} {q_backup}; "
        f"tar -xzf - -C {q_stage}; "
        f"rollback=0; moved=\"\"; "
        f"{'; '.join(move_cmds)}; "
        f"if [ \"$rollback\" -ne 0 ]; then {rollback_body}; fi; "
        f"rm -rf {q_stage} {q_backup}"
    )


def deploy(targets: list[Path], dry_run: bool = False) -> int:
    server_ip = os.environ.get("PERSONAL_SERVER_IP", "").strip()
    if not server_ip and not dry_run:
        print("Erro: defina a variavel de ambiente PERSONAL_SERVER_IP.", file=sys.stderr)
        return 1

    server_user = os.environ.get("PERSONAL_SERVER_USER", "alpine").strip() or "alpine"
    app_dir = os.environ.get("GAME_APP_DIR", "/opt/game").strip() or "/opt/game"

    for t in targets:
        if not t.exists():
            print(f"Erro: alvo inexistente: {t}", file=sys.stderr)
            return 1

    ssh_bin = shutil.which("ssh")
    if not ssh_bin and not dry_run:
        print("Erro: executavel 'ssh' nao encontrado no PATH.", file=sys.stderr)
        return 1

    key = discover_ssh_key()
    stamp = f"{time.strftime('%Y%m%d%H%M%S', time.gmtime())}-{os.getpid()}"
    names = [t.name for t in targets]
    remote_cmd = build_remote_script(app_dir, names, stamp)

    ssh_cmd = [
        ssh_bin or "ssh",
        "-o",
        "BatchMode=yes",
        "-o",
        "StrictHostKeyChecking=accept-new",
    ]
    if key is not None:
        if os.name != "nt":
            try:
                key.chmod(0o600)
            except OSError:
                pass
        ssh_cmd.extend(["-i", str(key)])

    destination = f"{server_user}@{server_ip or '<PERSONAL_SERVER_IP>'}"
    ssh_cmd.append(destination)
    ssh_cmd.append(remote_cmd)

    payload = build_tar_gz(targets)

    if dry_run:
        print(f"[dry-run] alvos: {', '.join(str(t) for t in targets)}")
        print(f"[dry-run] pacote tar.gz: {len(payload)} bytes")
        print(f"[dry-run] chave ssh: {key if key else '(padrao do ssh)'}")
        print(f"[dry-run] destino: {destination}:{app_dir}")
        return 0

    proc = subprocess.run(ssh_cmd, input=payload, check=False)
    return proc.returncode


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Deploy portavel via tarfile + ssh.")
    parser.add_argument(
        "targets",
        nargs="*",
        help="Arquivos ou diretorios para publicar (padrao: game web).",
    )
    parser.add_argument(
        "--dry-run",
        action="store_true",
        help="Empacota e exibe o plano de deploy sem executar ssh.",
    )
    args = parser.parse_args(argv)
    raw_targets = args.targets if args.targets else list(DEFAULT_TARGETS)
    targets = [Path(item).resolve() for item in raw_targets]
    return deploy(targets, dry_run=args.dry_run)


if __name__ == "__main__":
    raise SystemExit(main())
