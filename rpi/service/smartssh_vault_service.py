#!/usr/bin/env python3
"""SmartSSH 2.0 — Ephemeral Raspberry Pi Vault Service.

Designed to be invoked as a one-shot ephemeral command over SSH stdio:
  ssh <user>@<rpi> smartssh-vault-service <command>

Security properties:
- No persistent daemon, no open network ports, no long-lived unlocked state.
- Per-vault 16-byte random salt + Argon2id key derivation.
- AES-256-GCM authenticated encryption with header bound as AAD.
- Unique 12-byte random nonce on every write.
- Monotonic 64-bit vault version counter to prevent stale sync overwrites.
- 32-character CSPRNG password generation (upper + lower + digits + specials).
- Atomic writes with versioned backup rotation (vault.enc.1 .. vault.enc.3).
- Best-effort zeroing of sensitive bytearray buffers before exit.
"""

from __future__ import annotations

import argparse
import base64
import json
import os
import secrets
import shutil
import string
import struct
import sys
import tempfile
from dataclasses import dataclass
from pathlib import Path
from typing import Any

from argon2.low_level import Type, hash_secret_raw
from cryptography.exceptions import InvalidTag
from cryptography.hazmat.primitives.ciphers.aead import AESGCM

# Binary vault header:
#   4s : magic ("SMV2")
#   H  : format_version (1)
#   Q  : monotonic vault_version (starts at 1)
#   I  : argon2 time_cost
#   I  : argon2 memory_cost (KiB)
#   I  : argon2 parallelism
#   16s: per-vault salt
#   12s: per-write AES-GCM nonce
HEADER_STRUCT = struct.Struct(">4sHQIII16s12s")
MAGIC = b"SMV2"
FORMAT_VERSION = 1

DEFAULT_TIME_COST = 3
DEFAULT_MEMORY_COST = 65536  # 64 MiB
DEFAULT_PARALLELISM = 2
KEY_LEN = 32  # 256-bit AES key
SALT_LEN = 16
NONCE_LEN = 12
BACKUP_GENERATIONS = 3

PASSWORD_LENGTH = 32
UPPER_CHARS = string.ascii_uppercase
LOWER_CHARS = string.ascii_lowercase
DIGIT_CHARS = string.digits
SPECIAL_CHARS = "!@#$%^&*()-_=+[]{}|;:,.<>?"
ALL_CHARS = UPPER_CHARS + LOWER_CHARS + DIGIT_CHARS + SPECIAL_CHARS


class VaultError(Exception):
    """Base error for vault operations."""


class VaultAuthError(VaultError):
    """Raised when master password is wrong or vault is tampered."""


class VaultVersionError(VaultError):
    """Raised when attempting to sync a stale or older vault."""


@dataclass
class VaultHeader:
    format_version: int
    vault_version: int
    time_cost: int
    memory_cost: int
    parallelism: int
    salt: bytes
    nonce: bytes


def zero_bytearray(buf: bytearray | None) -> None:
    """Overwrite a mutable bytearray with zeros."""
    if buf is None:
        return
    for i in range(len(buf)):
        buf[i] = 0


def generate_strong_password(length: int = PASSWORD_LENGTH) -> str:
    """Generate a CSPRNG password with guaranteed upper, lower, digit, and special chars."""
    if length < 4:
        raise ValueError("Password length must be at least 4")

    chars = [
        secrets.choice(UPPER_CHARS),
        secrets.choice(LOWER_CHARS),
        secrets.choice(DIGIT_CHARS),
        secrets.choice(SPECIAL_CHARS),
    ]
    chars.extend(secrets.choice(ALL_CHARS) for _ in range(length - 4))

    # Unbiased Fisher-Yates shuffle using CSPRNG
    for i in range(len(chars) - 1, 0, -1):
        j = secrets.randbelow(i + 1)
        chars[i], chars[j] = chars[j], chars[i]

    return "".join(chars)


def derive_key(
    master_password: bytearray,
    salt: bytes,
    time_cost: int = DEFAULT_TIME_COST,
    memory_cost: int = DEFAULT_MEMORY_COST,
    parallelism: int = DEFAULT_PARALLELISM,
) -> bytearray:
    """Derive a 256-bit AES key using Argon2id."""
    raw = hash_secret_raw(
        secret=bytes(master_password),
        salt=salt,
        time_cost=time_cost,
        memory_cost=memory_cost,
        parallelism=parallelism,
        hash_len=KEY_LEN,
        type=Type.ID,
    )
    return bytearray(raw)


def parse_header(blob: bytes) -> tuple[VaultHeader, bytes, bytes]:
    """Parse vault binary blob into (header, raw_header_bytes, ciphertext)."""
    if len(blob) < HEADER_STRUCT.size + 16:
        raise VaultError("Vault file is truncated or corrupt")

    raw_header = blob[: HEADER_STRUCT.size]
    magic, fmt_ver, vault_ver, t_cost, m_cost, par, salt, nonce = HEADER_STRUCT.unpack(raw_header)
    if magic != MAGIC:
        raise VaultError("Invalid vault magic header")
    if fmt_ver != FORMAT_VERSION:
        raise VaultError(f"Unsupported vault format version: {fmt_ver}")

    header = VaultHeader(
        format_version=fmt_ver,
        vault_version=vault_ver,
        time_cost=t_cost,
        memory_cost=m_cost,
        parallelism=par,
        salt=salt,
        nonce=nonce,
    )
    return header, raw_header, blob[HEADER_STRUCT.size :]


def encrypt_vault(
    entries: dict[str, str],
    master_password: bytearray,
    salt: bytes,
    vault_version: int,
    time_cost: int = DEFAULT_TIME_COST,
    memory_cost: int = DEFAULT_MEMORY_COST,
    parallelism: int = DEFAULT_PARALLELISM,
) -> bytes:
    """Encrypt vault entries dict into the SMV2 binary format."""
    nonce = os.urandom(NONCE_LEN)
    raw_header = HEADER_STRUCT.pack(
        MAGIC,
        FORMAT_VERSION,
        vault_version,
        time_cost,
        memory_cost,
        parallelism,
        salt,
        nonce,
    )
    plaintext = json.dumps({"entries": entries}, separators=(",", ":")).encode("utf-8")
    key = derive_key(master_password, salt, time_cost, memory_cost, parallelism)
    try:
        aesgcm = AESGCM(bytes(key))
        ciphertext = aesgcm.encrypt(nonce, plaintext, raw_header)
        return raw_header + ciphertext
    finally:
        zero_bytearray(key)


def decrypt_vault(blob: bytes, master_password: bytearray) -> tuple[VaultHeader, dict[str, str]]:
    """Decrypt an SMV2 binary vault blob and return (header, entries)."""
    header, raw_header, ciphertext = parse_header(blob)
    key = derive_key(
        master_password,
        header.salt,
        header.time_cost,
        header.memory_cost,
        header.parallelism,
    )
    try:
        aesgcm = AESGCM(bytes(key))
        try:
            plaintext = aesgcm.decrypt(header.nonce, ciphertext, raw_header)
        except InvalidTag as exc:
            raise VaultAuthError("Invalid master password or tampered vault") from exc
    finally:
        zero_bytearray(key)

    payload = json.loads(plaintext.decode("utf-8"))
    entries = payload.get("entries")
    if not isinstance(entries, dict):
        raise VaultError("Corrupt vault payload structure")
    return header, entries


def _set_owner_only_perms(path: Path) -> None:
    """Best-effort chmod 0600 on POSIX systems."""
    if os.name != "nt":
        os.chmod(path, 0o600)


def _rotate_backups(vault_path: Path) -> None:
    """Rotate vault.enc -> vault.enc.1 -> ... -> vault.enc.N."""
    if not vault_path.exists():
        return
    for idx in range(BACKUP_GENERATIONS, 1, -1):
        older = vault_path.with_name(f"{vault_path.name}.{idx}")
        newer = vault_path.with_name(f"{vault_path.name}.{idx - 1}")
        if newer.exists():
            os.replace(newer, older)
    first_backup = vault_path.with_name(f"{vault_path.name}.1")
    shutil.copy2(vault_path, first_backup)
    _set_owner_only_perms(first_backup)


def atomic_write_vault(vault_path: Path, blob: bytes) -> None:
    """Atomically write encrypted vault with 0600 permissions and backup rotation."""
    vault_path.parent.mkdir(parents=True, exist_ok=True)
    if os.name != "nt":
        os.chmod(vault_path.parent, 0o700)

    _rotate_backups(vault_path)

    fd, tmp_name = tempfile.mkstemp(prefix=".vault.tmp.", dir=str(vault_path.parent))
    tmp_path = Path(tmp_name)
    try:
        with os.fdopen(fd, "wb") as handle:
            handle.write(blob)
            handle.flush()
            os.fsync(handle.fileno())
        _set_owner_only_perms(tmp_path)
        os.replace(tmp_path, vault_path)
    except Exception:
        if tmp_path.exists():
            tmp_path.unlink(missing_ok=True)
        raise


def cmd_init(
    vault_path: Path,
    master_password: bytearray,
    time_cost: int = DEFAULT_TIME_COST,
    memory_cost: int = DEFAULT_MEMORY_COST,
    parallelism: int = DEFAULT_PARALLELISM,
) -> dict[str, Any]:
    if vault_path.exists():
        raise VaultError(f"Vault already exists at {vault_path}")

    salt = os.urandom(SALT_LEN)
    blob = encrypt_vault(
        entries={},
        master_password=master_password,
        salt=salt,
        vault_version=1,
        time_cost=time_cost,
        memory_cost=memory_cost,
        parallelism=parallelism,
    )
    atomic_write_vault(vault_path, blob)
    return {
        "status": "ok",
        "vault_version": 1,
        "vault_blob": base64.b64encode(blob).decode("ascii"),
    }


def cmd_get_or_create(
    vault_path: Path,
    master_password: bytearray,
    app_id: str,
    include_blob: bool = True,
) -> dict[str, Any]:
    if not app_id or not app_id.strip():
        raise VaultError("app_id must be non-empty")
    if not vault_path.exists():
        raise VaultError(f"Vault not found at {vault_path}")

    blob = vault_path.read_bytes()
    header, entries = decrypt_vault(blob, master_password)

    created = False
    vault_version = header.vault_version
    if app_id in entries:
        password = entries[app_id]
        current_blob = blob
    else:
        password = generate_strong_password(PASSWORD_LENGTH)
        entries[app_id] = password
        vault_version += 1
        current_blob = encrypt_vault(
            entries=entries,
            master_password=master_password,
            salt=header.salt,
            vault_version=vault_version,
            time_cost=header.time_cost,
            memory_cost=header.memory_cost,
            parallelism=header.parallelism,
        )
        atomic_write_vault(vault_path, current_blob)
        created = True

    response: dict[str, Any] = {
        "status": "ok",
        "app_id": app_id,
        "password": password,
        "created": created,
        "vault_version": vault_version,
    }
    if include_blob:
        response["vault_blob"] = base64.b64encode(current_blob).decode("ascii")
    return response


def cmd_sync(
    vault_path: Path,
    master_password: bytearray,
    incoming_blob_b64: str,
) -> dict[str, Any]:
    """Accept an encrypted vault blob from a client only if its version is strictly newer."""
    incoming_blob = base64.b64decode(incoming_blob_b64.encode("ascii"))
    incoming_header, _ = decrypt_vault(incoming_blob, master_password)

    if vault_path.exists():
        current_header, _, _ = parse_header(vault_path.read_bytes())
        if incoming_header.vault_version <= current_header.vault_version:
            raise VaultVersionError(
                f"Rejected stale sync: incoming v{incoming_header.vault_version} "
                f"<= server v{current_header.vault_version}"
            )

    atomic_write_vault(vault_path, incoming_blob)
    return {
        "status": "ok",
        "synced_version": incoming_header.vault_version,
    }


def cmd_export_blob(vault_path: Path) -> dict[str, Any]:
    if not vault_path.exists():
        raise VaultError(f"Vault not found at {vault_path}")
    blob = vault_path.read_bytes()
    header, _, _ = parse_header(blob)
    return {
        "status": "ok",
        "vault_version": header.vault_version,
        "vault_blob": base64.b64encode(blob).decode("ascii"),
    }


def default_vault_path() -> Path:
    return Path.home() / ".smartssh" / "vault.enc"


def main() -> int:
    parser = argparse.ArgumentParser(
        prog="smartssh-vault-service",
        description="Ephemeral per-user encrypted password vault service over SSH stdio.",
    )
    parser.add_argument(
        "command",
        choices=["init", "get-or-create", "sync", "export-blob"],
        help="Vault service operation to execute",
    )
    parser.add_argument(
        "--vault",
        type=Path,
        default=default_vault_path(),
        help="Path to encrypted vault file (default: ~/.smartssh/vault.enc)",
    )
    args = parser.parse_args()

    master_buf: bytearray | None = None
    try:
        if args.command == "export-blob":
            result = cmd_export_blob(args.vault)
        else:
            raw_stdin = sys.stdin.read()
            payload = json.loads(raw_stdin) if raw_stdin.strip() else {}
            mp_str = payload.get("master_password", "")
            if not isinstance(mp_str, str) or not mp_str:
                raise VaultError("master_password is required on stdin JSON")
            master_buf = bytearray(mp_str.encode("utf-8"))

            if args.command == "init":
                result = cmd_init(args.vault, master_buf)
            elif args.command == "get-or-create":
                result = cmd_get_or_create(
                    args.vault,
                    master_buf,
                    app_id=str(payload.get("app_id", "")),
                    include_blob=bool(payload.get("include_blob", True)),
                )
            elif args.command == "sync":
                blob_b64 = payload.get("vault_blob", "")
                if not isinstance(blob_b64, str) or not blob_b64:
                    raise VaultError("vault_blob is required for sync")
                result = cmd_sync(args.vault, master_buf, blob_b64)
            else:
                raise VaultError(f"Unknown command: {args.command}")

        sys.stdout.write(json.dumps(result) + "\n")
        return 0
    except VaultError as exc:
        sys.stdout.write(json.dumps({"status": "error", "error": str(exc)}) + "\n")
        return 1
    except Exception as exc:  # pragma: no cover - defensive catch
        sys.stdout.write(json.dumps({"status": "error", "error": f"Internal error: {exc}"}) + "\n")
        return 2
    finally:
        zero_bytearray(master_buf)


if __name__ == "__main__":
    sys.exit(main())
