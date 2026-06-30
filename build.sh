#!/bin/sh
# Build weather.app for the PocketBook 614W using Docker.
# Run on the Raspberry Pi (or any machine with Docker + git). Produces ./weather.app.
set -eu

IMG="pb-weather-build"
DEVICE_IP="192.168.68.112"

# Register qemu so the 32-bit x86 (i386) toolchain image runs under emulation on
# a non-x86 host (e.g. the aarch64 Pi). Harmless / skipped on x86 hosts.
case "$(uname -m)" in
    x86_64|i686|i386) ;;
    *)
        echo "[*] Registering qemu binfmt (for i386 emulation)..."
        docker run --rm --privileged tonistiigi/binfmt --install all >/dev/null 2>&1 \
            || docker run --rm --privileged multiarch/qemu-user-static --reset -p yes >/dev/null 2>&1 \
            || echo "    (binfmt setup failed — if you see 'exec format error', install qemu-user-static)"
        ;;
esac

# Clone the SDK on the HOST (native git, fast, working CA certs). Only SDK_481.
if [ ! -d sdk/SDK_481 ]; then
    echo "[*] Cloning PocketBook SDK on the host (one-time)..."
    rm -rf sdk
    git clone --depth 1 --filter=blob:none --sparse \
        https://github.com/blchinezu/pocketbook-sdk.git sdk
    ( cd sdk && git sparse-checkout set SDK_481 )
fi

echo "[*] Building (i386 emulation — the toolchain runs emulated, compile is quick)..."
docker build --platform linux/386 -t "$IMG" .

echo "[*] Extracting weather.app from the image..."
cid="$(docker create --platform linux/386 "$IMG")"
docker cp "$cid:/work/weather.app" ./weather.app
docker rm "$cid" >/dev/null

echo "[*] Result:"
( file ./weather.app 2>/dev/null || head -c 20 ./weather.app | od -An -tx1 )

cat <<EOF

[*] Done -> ./weather.app

Install on the device (dropbear must be running — tap ssh-test.app first):

  cat weather.app | ssh -T -p 2222 -oHostKeyAlgorithms=+ssh-rsa \\
      sreader@${DEVICE_IP} \\
      'cat > /mnt/ext1/applications/weather.app; chmod 755 /mnt/ext1/applications/weather.app'

Then open the "weather" app from the device menu once. It self-refreshes after that.
EOF
