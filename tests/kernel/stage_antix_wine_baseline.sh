#!/usr/bin/env bash
# Stage the local antiX disk without booting or writing the source image.
set -euo pipefail

if [[ $# != 3 || $EUID != 0 ]]; then
    echo "Usage as root: $0 SOURCE_RAW NEW_DIRECTORY HOST_OWNER" >&2
    exit 2
fi

source_disk=$(realpath -- "$1")
output=$(realpath -m -- "$2")
host_owner=$3
guest_user=lucas
fixture_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)

partition_offset=$(sfdisk --json "$source_disk" | python3 -c '
import json, sys
table = json.load(sys.stdin)["partitiontable"]
partitions = table["partitions"]
if len(partitions) != 1 or partitions[0]["type"] != "83":
    sys.exit("expected the antiX reference disk with one Linux partition")
print(partitions[0]["start"] * table["sectorsize"])
')

mkdir -- "$output"
disk=$output/control.raw
mount_dir=$output/root
cp --sparse=always -- "$source_disk" "$disk"
mkdir -- "$mount_dir"
mount -o "loop,offset=$partition_offset" -- "$disk" "$mount_dir"
trap 'umount -- "$mount_dir"' EXIT

if ! grep -q "^$guest_user:" "$mount_dir/etc/passwd"; then
    echo "Expected the existing antiX guest user $guest_user" >&2
    exit 1
fi

install -m 0644 "$fixture_dir/antix_wine_guest.py" "$mount_dir/opt/bk-wine-guest.py"
cp -- "$mount_dir/etc/slimski.conf" "$mount_dir/etc/slimski.conf.bk-original"
sed -i -e 's/^#autologin_enabled.*/autologin_enabled true/' \
    -e "s/^default_user[[:space:]]*$/default_user $guest_user/" "$mount_dir/etc/slimski.conf"
desktop_startup=$mount_dir/home/$guest_user/.desktop-session/startup
cp -p -- "$desktop_startup" "$desktop_startup.bk-original"
sed -i '/^network-check-antix[[:space:]]*&/s/^/# disabled for the offline benchmark: /' "$desktop_startup"
cp -- "$mount_dir/etc/rc.local" "$mount_dir/etc/rc.local.bk-original"
cat > "$mount_dir/etc/rc.local" <<'GUEST_STARTUP'
#!/bin/sh
stty -F /dev/ttyS0 115200 raw -echo
runuser -u lucas -- env HOME=/home/lucas XAUTHORITY=/home/lucas/.Xauthority \
    /usr/bin/python3 /opt/bk-wine-guest.py </dev/ttyS0 >/dev/ttyS0 2>&1 &
exit 0
GUEST_STARTUP
chmod 0755 "$mount_dir/etc/rc.local"
umount -- "$mount_dir"
trap - EXIT
chown -- "$host_owner" "$output" "$disk"
chmod 0600 "$disk"
printf '%s\n' "$disk"
