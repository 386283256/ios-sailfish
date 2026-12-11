#!/bin/bash
# Build the OnePlus 3T iOS 16 HFS+ root image on a cloud Linux host.
# Needs: Ubuntu/Debian, root, >= 35 GB free, internet.
#   curl -fsSL <url>/cloud-build.sh | sudo bash
# Env: DIR=/root/iosroot  IMG_SIZE=16G
set -euo pipefail

DIR=${DIR:-/root/iosroot}
IMG_SIZE=${IMG_SIZE:-16G}
GH=https://raw.githubusercontent.com/386283256/ios-sailfish/main/oneplus3t
MIR=https://ghfast.top/$GH
IPSW='https://updates.cdn-apple.com/2025FallFCS/fullrestores/122-77002/0281BFC6-38ED-485A-A8BE-8871861174B1/iPhone_4.7_P3_16.7.16_20H392_Restore.ipsw'

mark() { echo; echo "=== $* @ $(date +%H:%M:%S) ==="; }
fail() { echo "=== FAILED: $1 @ $(date +%H:%M:%S) ==="; exit 1; }

mkdir -p "$DIR"
cd "$DIR"
exec > >(tee "$DIR/build.log") 2>&1

mark packages
export DEBIAN_FRONTEND=noninteractive
apt-get update
apt-get install -y --no-install-recommends ca-certificates curl git rsync python3 \
	fuse3 build-essential cmake libfuse3-dev libbz2-dev zlib1g-dev libssl-dev hfsprogs \
	|| fail apt
command -v mkfs.hfsplus fsck.hfsplus || fail hfsprogs
grep hfsplus /proc/filesystems || fail no-hfsplus
modprobe hfsplus 2>/dev/null || true

fetch() {  # fetch <name> <url>... (first that works)
	local name=$1; shift
	for u in "$@"; do
		[ -n "$u" ] || continue
		curl -fsSL -m 300 -o "$name" "$u" && return 0
	done
	return 1
}
mark scripts
[ -s mkiosroot.sh ] || fetch mkiosroot.sh "$GH/mkiosroot.sh" "$MIR/mkiosroot.sh" || fail mkiosroot-dl
[ -s img2simg.py ] || fetch img2simg.py "$GH/img2simg.py" "$MIR/img2simg.py" || fail img2simg-dl
[ -s apfs-fuse-src.tar.gz ] || fetch apfs-fuse-src.tar.gz "$GH/apfs-fuse-src.tar.gz" "$MIR/apfs-fuse-src.tar.gz" || fail apfs-dl

mark apfs-fuse
if ! command -v apfs-fuse >/dev/null; then
	rm -rf /tmp/apfs-fuse-master
	tar xzf apfs-fuse-src.tar.gz -C /tmp || fail apfs-extract
	cmake -S /tmp/apfs-fuse-master -B /tmp/apfs-fuse-master/build -DCMAKE_BUILD_TYPE=Release >/dev/null
	cmake --build /tmp/apfs-fuse-master/build -j"$(nproc)" >/dev/null
	cmake --install /tmp/apfs-fuse-master/build >/dev/null
fi
command -v apfs-fuse || fail apfs-missing

mark download
if [ ! -s OS.dmg ] || [ ! -s SYSTEMOS.dmg ] || [ ! -s APPOS.dmg ]; then
	curl -fL --retry 3 -o ipsw.zip "$IPSW" || fail ipsw-download
	ls -l ipsw.zip
	mark extract
	python3 - "$DIR/ipsw.zip" "$DIR" <<'PY' || fail extract
import zipfile, shutil, os, sys
z = zipfile.ZipFile(sys.argv[1])
m = {'087-86684-044.dmg': 'OS.dmg', '087-86580-047.dmg': 'SYSTEMOS.dmg', '087-86715-047.dmg': 'APPOS.dmg'}
for src, dst in m.items():
    out = os.path.join(sys.argv[2], dst)
    with z.open(src) as f, open(out, 'wb') as o:
        shutil.copyfileobj(f, o, 1 << 23)
    print(dst, os.path.getsize(out), flush=True)
PY
	rm -f ipsw.zip
fi

mark mkiosroot
rm -f ios16-root.img ios16-root.simg
time bash ./mkiosroot.sh OS.dmg SYSTEMOS.dmg APPOS.dmg ios16-root.img "$IMG_SIZE" || fail mkiosroot
ls -l ios16-root.img
rm -f OS.dmg SYSTEMOS.dmg APPOS.dmg
df -h "$DIR"

mark sparse
python3 img2simg.py ios16-root.img ios16-root.simg || fail img2simg
ls -lh ios16-root.img ios16-root.simg
rm -f ios16-root.img
sha256sum ios16-root.simg > ios16-root.simg.sha256
cat ios16-root.simg.sha256
df -h "$DIR"

mark serve
echo "=== READY: http://<host>:8090/ios16-root.simg ==="
cd "$DIR"
exec python3 -m http.server 8090
