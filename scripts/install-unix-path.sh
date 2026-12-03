#!/bin/sh
# Add badger's bin directory to the current user's shell startup, once.
# A new login or interactive shell then finds `badger` without a further step.
# The directory is the first argument, an absolute path.

set -eu

if [ "$#" -ne 1 ] || [ -z "$1" ]; then
    echo "usage: install-unix-path.sh BIN" >&2
    exit 2
fi

bin=$1
marker="# Tenacious Badger adds this directory to PATH."
home=${HOME:?}
shell_name=$(basename "${SHELL:-/bin/sh}")

case "$shell_name" in
    zsh) set -- "$home/.zprofile" "$home/.zshrc" ;;
    bash) set -- "$home/.profile" "$home/.bashrc" ;;
    *) set -- "$home/.profile" ;;
esac

for file in "$@"; do
    if [ -f "$file" ] && grep -F -q "$marker" "$file"; then
        continue
    fi
    {
        printf '\n%s\n' "$marker"
        printf 'case ":%s:" in\n' '$PATH'
        printf '  *":%s:"*) ;;\n' "$bin"
        printf '  *) PATH="%s:%s" ;;\n' "$bin" '$PATH'
        printf 'esac\n'
        printf 'export PATH\n'
    } >> "$file"
done
