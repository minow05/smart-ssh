"""Unit tests for SmartSSH 2.0 Ephemeral RPi Vault Service."""

from __future__ import annotations

import base64
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
RPI_SERVICE_DIR = REPO_ROOT / "rpi" / "service"
sys.path.insert(0, str(RPI_SERVICE_DIR))

import smartssh_vault_service as vault  # noqa: E402


class TestVaultService(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.vault_path = Path(self._tmp.name) / "vault.enc"
        self.master = b"Correct-Horse-Battery-Staple-2026!"

    def tearDown(self) -> None:
        self._tmp.cleanup()

    def test_password_policy_32_chars_all_classes(self) -> None:
        for _ in range(50):
            pw = vault.generate_strong_password()
            self.assertEqual(len(pw), 32)
            self.assertTrue(any(c in vault.UPPER_CHARS for c in pw))
            self.assertTrue(any(c in vault.LOWER_CHARS for c in pw))
            self.assertTrue(any(c in vault.DIGIT_CHARS for c in pw))
            self.assertTrue(any(c in vault.SPECIAL_CHARS for c in pw))

    def test_init_and_get_or_create_lifecycle(self) -> None:
        init_res = vault.cmd_init(
            self.vault_path,
            bytearray(self.master),
            time_cost=1,
            memory_cost=8192,
            parallelism=1,
        )
        self.assertEqual(init_res["status"], "ok")
        self.assertEqual(init_res["vault_version"], 1)
        self.assertTrue(self.vault_path.exists())

        # Double-init must fail instead of overwriting existing vault
        with self.assertRaises(vault.VaultError):
            vault.cmd_init(self.vault_path, bytearray(self.master), time_cost=1, memory_cost=8192, parallelism=1)

        # First pull -> creates password
        r1 = vault.cmd_get_or_create(self.vault_path, bytearray(self.master), "github.com")
        self.assertTrue(r1["created"])
        self.assertEqual(r1["vault_version"], 2)
        self.assertEqual(len(r1["password"]), 32)

        # Second pull -> returns exact same password, no version bump
        r2 = vault.cmd_get_or_create(self.vault_path, bytearray(self.master), "github.com")
        self.assertFalse(r2["created"])
        self.assertEqual(r2["vault_version"], 2)
        self.assertEqual(r2["password"], r1["password"])

        # Backup rotation created vault.enc.1
        self.assertTrue(self.vault_path.with_name("vault.enc.1").exists())

    def test_empty_app_id_rejected(self) -> None:
        vault.cmd_init(self.vault_path, bytearray(self.master), time_cost=1, memory_cost=8192, parallelism=1)
        with self.assertRaises(vault.VaultError):
            vault.cmd_get_or_create(self.vault_path, bytearray(self.master), "   ")

    def test_wrong_master_password_rejected(self) -> None:
        vault.cmd_init(self.vault_path, bytearray(self.master), time_cost=1, memory_cost=8192, parallelism=1)
        with self.assertRaises(vault.VaultAuthError):
            vault.cmd_get_or_create(self.vault_path, bytearray(b"wrong-password"), "steam")

    def test_tampered_header_detected_via_aad(self) -> None:
        vault.cmd_init(self.vault_path, bytearray(self.master), time_cost=1, memory_cost=8192, parallelism=1)
        raw = bytearray(self.vault_path.read_bytes())
        raw[13] ^= 0x01
        self.vault_path.write_bytes(bytes(raw))

        with self.assertRaises(vault.VaultAuthError):
            vault.cmd_get_or_create(self.vault_path, bytearray(self.master), "steam")

    def test_export_blob_returns_valid_encrypted_snapshot(self) -> None:
        vault.cmd_init(self.vault_path, bytearray(self.master), time_cost=1, memory_cost=8192, parallelism=1)
        exported = vault.cmd_export_blob(self.vault_path)
        self.assertEqual(exported["status"], "ok")
        self.assertEqual(exported["vault_version"], 1)
        raw = base64.b64decode(exported["vault_blob"])
        self.assertTrue(raw.startswith(vault.MAGIC))

    def test_sync_accepts_newer_and_rejects_stale(self) -> None:
        vault.cmd_init(self.vault_path, bytearray(self.master), time_cost=1, memory_cost=8192, parallelism=1)
        v1_blob = base64.b64encode(self.vault_path.read_bytes()).decode("ascii")

        mirror_path = Path(self._tmp.name) / "mirror.enc"
        mirror_path.write_bytes(self.vault_path.read_bytes())
        r_offline = vault.cmd_get_or_create(mirror_path, bytearray(self.master), "discord")
        self.assertEqual(r_offline["vault_version"], 2)

        sync_res = vault.cmd_sync(self.vault_path, bytearray(self.master), r_offline["vault_blob"])
        self.assertEqual(sync_res["synced_version"], 2)

        with self.assertRaises(vault.VaultVersionError):
            vault.cmd_sync(self.vault_path, bytearray(self.master), v1_blob)

        r_server = vault.cmd_get_or_create(self.vault_path, bytearray(self.master), "discord")
        self.assertFalse(r_server["created"])
        self.assertEqual(r_server["password"], r_offline["password"])

    def test_cli_stdio_ephemeral_flow(self) -> None:
        script = RPI_SERVICE_DIR / "smartssh_vault_service.py"

        def run_cli(cmd: str, payload: dict[str, object]) -> dict[str, object]:
            proc = subprocess.run(
                [sys.executable, str(script), cmd, "--vault", str(self.vault_path)],
                input=json.dumps(payload),
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertEqual(proc.returncode, 0, msg=proc.stdout + proc.stderr)
            return json.loads(proc.stdout)

        r_init = run_cli("init", {"master_password": self.master.decode()})
        self.assertEqual(r_init["status"], "ok")

        r_create = run_cli(
            "get-or-create",
            {"master_password": self.master.decode(), "app_id": "firefox:github.com"},
        )
        self.assertTrue(r_create["created"])
        self.assertEqual(len(r_create["password"]), 32)


if __name__ == "__main__":
    unittest.main()
