#!/usr/bin/env bash
# SmartSSH 2.0 — Idempotent per-user installer for RPi Ephemeral Vault Service
set -euo pipefail

SERVICE_DIR="$HOME/.smartssh/service"
VENV_DIR="$HOME/.smartssh/venv"
BIN_DIR="$HOME/.local/bin"
WRAPPER="$BIN_DIR/smartssh-vault-service"

mkdir -p "$HOME/.smartssh" "$SERVICE_DIR" "$BIN_DIR"
chmod 700 "$HOME/.smartssh" "$SERVICE_DIR"

if [ ! -f "$SERVICE_DIR/smartssh_vault_service.py" ]; then
    echo "Error: $SERVICE_DIR/smartssh_vault_service.py not found." >&2
    exit 1
fi

chmod 700 "$SERVICE_DIR/smartssh_vault_service.py"

# Fast path: system python3 already has required crypto libraries
if python3 -c "import argon2, cryptography" >/dev/null 2>&1; then
    PYTHON_BIN="$(command -v python3)"
else
    if [ ! -x "$VENV_DIR/bin/pip" ]; then
        rm -rf "$VENV_DIR"
        if ! python3 -m venv "$VENV_DIR" >/dev/null 2>&1; then
            # Fallback for Debian/Ubuntu systems without python3-venv (ensurepip)
            rm -rf "$VENV_DIR"
            python3 -m venv --without-pip "$VENV_DIR"
            GET_PIP_TMP="$(mktemp)"
            python3 -c "import urllib.request; urllib.request.urlretrieve('https://bootstrap.pypa.io/get-pip.py', '$GET_PIP_TMP')"
            "$VENV_DIR/bin/python" "$GET_PIP_TMP" --quiet
            rm -f "$GET_PIP_TMP"
        fi
    fi

    "$VENV_DIR/bin/pip" install --quiet --upgrade pip
    "$VENV_DIR/bin/pip" install --quiet -r "$SERVICE_DIR/requirements.txt"
    PYTHON_BIN="$VENV_DIR/bin/python"
fi

cat > "$WRAPPER" <<EOF
#!/usr/bin/env bash
exec "$PYTHON_BIN" "$SERVICE_DIR/smartssh_vault_service.py" "\$@"
EOF

chmod 700 "$WRAPPER"
echo "smartssh-vault-service installed successfully at $WRAPPER"
