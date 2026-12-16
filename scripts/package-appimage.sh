#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
hokku=$(realpath "${1:?Usage: package-appimage.sh HOKKU_PREFIX CORE_BINARY CORE_LICENSE HOKKU_LICENSE}")
core=$(realpath "${2:?Missing Linux Chatmail RPC server}")
core_license=$(realpath "${3:?Missing Chatmail license}")
hokku_license=$(realpath "${4:?Missing Hokku license}")
shift 4
build=${BUILD_DIR:-"$root/build-linux"}
mkdir -p "$build" "$root/dist"
build=$(realpath "$build")
version=$(sed -n 's/^project(ParlaHaiku VERSION \([0-9.]*\) .*/\1/p' "$root/CMakeLists.txt")
test -n "$version"
test "$(uname -m)" = x86_64

appdir="$build/AppDir"
tools="$build/tools"
mkdir -p "$tools"
cmake -S "$root" -B "$build/gui" -G Ninja -DCMAKE_BUILD_TYPE=Release -DHOKKU_ROOT="$hokku" "$@"
cmake --build "$build/gui" --parallel "${JOBS:-4}"
ctest --test-dir "$build/gui" --output-on-failure

rm -rf "$appdir"
mkdir -p "$appdir/usr/bin" "$appdir/usr/lib/addons" "$appdir/usr/share/fonts" \
    "$appdir/usr/share/doc/parla" "$appdir/etc/fonts" "$build/desktop"
install -m 755 "$build/gui/Parla" "$appdir/usr/bin/Parla"
install -m 644 "$root/data/digues-poll-1.0.0.xdc" "$appdir/usr/bin/"
install -m 644 "$root/COPYING" "$appdir/usr/share/doc/parla/COPYING"
install -m 644 "$core_license" "$appdir/usr/share/doc/parla/Chatmail-LICENSE"
install -m 644 "$hokku_license" "$appdir/usr/share/doc/parla/Hokku-LICENSE"
install -m 644 "$root/data/nlohmann-LICENSE" "$appdir/usr/share/doc/parla/nlohmann-LICENSE"
install -m 644 "$root/data/Apache-2.0" "$appdir/usr/share/doc/parla/Apache-2.0"
cp -a "$hokku/share/cosmoe" "$appdir/usr/share/"
cp -a /usr/share/fonts/truetype/noto "$appdir/usr/share/fonts/"
install -m 644 /usr/share/doc/fonts-noto-core/copyright "$appdir/usr/share/doc/parla/Noto-LICENSE"
install -m 644 /usr/share/doc/fonts-noto-mono/copyright "$appdir/usr/share/doc/parla/NotoMono-LICENSE"
install -m 644 /usr/share/doc/fonts-noto-color-emoji/copyright "$appdir/usr/share/doc/parla/NotoColorEmoji-LICENSE"
cp -a "$hokku/lib/addons/Translators" "$hokku/lib/addons/control_look" "$appdir/usr/lib/addons/"
# Media and Translation are linked into libbe on Hokku.
for library in be tracker game decorator cosmoe-x11 cosmoe-wayland; do
    install -m 755 "$hokku/lib/lib$library.so" "$appdir/usr/lib/"
done
strip --strip-unneeded "$appdir/usr/bin/Parla"

cat > "$build/desktop/parla.desktop" <<'EOF'
[Desktop Entry]
Type=Application
Name=Parla
Comment=Chatmail and Delta Chat messaging
Exec=Parla
Icon=parla
Terminal=false
Categories=Network;InstantMessaging;
StartupWMClass=Parla
EOF
cp "$root/data/Parla.png" "$build/desktop/parla.png"
cat > "$appdir/etc/fonts/fonts.conf" <<'EOF'
<?xml version="1.0"?>
<!DOCTYPE fontconfig SYSTEM "urn:fontconfig:fonts.dtd">
<fontconfig>
    <include ignore_missing="yes">/etc/fonts/fonts.conf</include>
    <dir prefix="relative">../../usr/share/fonts</dir>
</fontconfig>
EOF
cat > "$build/desktop/AppRun" <<'EOF'
#!/bin/sh
set -eu
here=$(dirname "$(readlink -f "$0")")
export FONTCONFIG_FILE="$here/etc/fonts/fonts.conf"
export TRANSLATORS="$here/usr/lib/addons/Translators"
exec "$here/usr/bin/Parla" "$@"
EOF
chmod +x "$build/desktop/AppRun"

fetch() {
    local file=$1 url=$2 sha=$3
    if [[ ! -f $file ]]; then
        curl --fail --silent --show-error --location --retry 3 "$url" -o "$file.part"
        mv "$file.part" "$file"
    fi
    printf '%s  %s\n' "$sha" "$file" | sha256sum --check
}
fetch "$tools/linuxdeploy" \
    https://github.com/linuxdeploy/linuxdeploy/releases/download/1-alpha-20251107-1/linuxdeploy-x86_64.AppImage \
    c20cd71e3a4e3b80c3483cef793cda3f4e990aca14014d23c544ca3ce1270b4d
fetch "$tools/appimagetool" \
    https://github.com/AppImage/appimagetool/releases/download/1.9.1/appimagetool-x86_64.AppImage \
    ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0

# The pinned tool images store their SquashFS directly after the ELF sections.
extract_tool() {
    local name=$1 offset
    offset=$(LC_ALL=C readelf -h "$tools/$name" | awk '
        /Start of section headers:/ { start = $5 }
        /Size of section headers:/ { size = $5 }
        /Number of section headers:/ { count = $5 }
        END { if (!start || !size || !count) exit 1; print start + size * count }
    ')
    rm -rf "$tools/$name-root"
    unsquashfs -quiet -no-progress -offset "$offset" -dest "$tools/$name-root" "$tools/$name"
    if [[ $name == appimagetool ]]; then
        head -c "$offset" "$tools/$name" > "$tools/runtime"
    fi
}
extract_tool linuxdeploy
extract_tool appimagetool

# Reset Hokku's absolute install paths and visit the plug-ins loaded by name.
patchelf --set-rpath '$ORIGIN/../lib' "$appdir/usr/bin/Parla"
deps=()
for library in "$appdir"/usr/lib/*.so; do
    patchelf --set-rpath '$ORIGIN' "$library"
    deps+=("--deploy-deps-only=$library")
done
for plugin in "$appdir"/usr/lib/addons/{Translators,control_look}/*.so; do
    patchelf --set-rpath '$ORIGIN/../..' "$plugin"
    deps+=("--deploy-deps-only=$plugin")
done
executables=(--executable "$appdir/usr/bin/Parla")
core_destination="$appdir/usr/bin/deltachat-rpc-server"
if readelf -l "$core" | grep '^  INTERP' >/dev/null; then
    install -m 755 "$core" "$core_destination"
    executables+=(--executable "$core_destination")
fi
NO_STRIP=1 LD_LIBRARY_PATH="$appdir/usr/lib:$hokku/lib" "$tools/linuxdeploy-root/AppRun" \
    --appdir "$appdir" "${executables[@]}" "${deps[@]}" \
    --desktop-file "$build/desktop/parla.desktop" --icon-file "$build/desktop/parla.png" \
    --custom-apprun "$build/desktop/AppRun"

# linuxdeploy rewrites all executable RUNPATHs, which can break static PIEs.
if [[ ! -x $core_destination ]]; then
    install -m 755 "$core" "$core_destination"
fi
strip --strip-unneeded "$core_destination"
out="$root/dist/Parla-$version-x86_64.AppImage"
ARCH=x86_64 "$tools/appimagetool-root/AppRun" --runtime-file "$tools/runtime" --no-appstream "$appdir" "$out"
