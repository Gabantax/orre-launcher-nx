#!/bin/sh
# Runs a command in the Switch build container, with the workspace mounted at the same path.
# (From the VS Code Flatpak sandbox podman is reached through flatpak-spawn --host.)
# (COLO_MOUNT: a folder to mount instead, e.g. one that holds this switch/ folder behind a symlink)
W=${COLO_MOUNT:-$(cd "$(dirname "$0")/../.." && pwd)}
PODMAN=podman
command -v podman >/dev/null 2>&1 || PODMAN="flatpak-spawn --host podman"
exec $PODMAN run --rm --userns=keep-id -v "$W:$W:z" -w "${CWD:-$PWD}" -e JOBS -e COLO_UNIT_CACHE -e COLO_GAME -e COLO_WBASE_ALIGN -e COLO_GAME_INLINE "${COLO_IMAGE:-localhost/colo-switch-build}" sh -c "$*"
