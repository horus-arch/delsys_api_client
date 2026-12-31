#!/bin/bash
# Builds the bridge: the small .NET program between this library and the library of Delsys.
#
#   tools/build_bridge.sh LINUX_ZIP RESULT [LIBRARIES]
#
#   LINUX_ZIP  "Delsys Linux.zip" of Delsys: the source of the USB driver, and the libraries of
#              Delsys for Linux
#   RESULT     a new folder: the setting api_folder. It must not be in a repository, because the
#              library of Delsys is in it
#   LIBRARIES  a folder with DelsysAPI.dll and the libraries that it needs, to use another version
#              than the one in the zip. In the examples of Delsys it is "Python/resources"
#
# It needs neither root nor the internet, and installs nothing.
set -euo pipefail

export DOTNET_CLI_TELEMETRY_OPTOUT=1  # dotnet tells nobody about this computer
export DOTNET_NOLOGO=1

fail() {
    echo "build_bridge.sh: $*" >&2
    exit 1
}

[ $# -eq 2 ] || [ $# -eq 3 ] || { sed -n '2,/^set/p' "$0" | sed 's/^# \{0,1\}//; /^set/d'; exit 1; }
[ -f "$1" ] || fail "there is no file '$1'"
[ ! -e "$2" ] || fail "'$2' is there already: give a new folder, or delete it"
[ $# -eq 2 ] || [ -f "$3/DelsysAPI.dll" ] || fail "there is no DelsysAPI.dll in '$3'"

linux_zip=$(realpath "$1")
result=$(realpath -m "$2")
libraries=${3:+$(realpath "$3")}
bridge=$(realpath "$(dirname "$0")/../bridge")

# --- the tools ---

missing=()
command -v dotnet >/dev/null || missing+=(dotnet-sdk-8.0)
command -v unzip >/dev/null || missing+=(unzip)
command -v cmake >/dev/null || missing+=(cmake)
command -v g++ >/dev/null || missing+=(g++)
command -v pkg-config >/dev/null || missing+=(pkg-config)
if command -v pkg-config >/dev/null; then
    pkg-config --exists libusb-1.0 || missing+=(libusb-1.0-0-dev)
    pkg-config --exists libudev || missing+=(libudev-dev)
fi
[ ${#missing[@]} -eq 0 ] || fail "install these first: sudo apt install ${missing[*]}"

work=$(mktemp -d)
trap 'chmod -R u+rwX "$work"; rm -rf "$work"' EXIT  # some folders in the zip are read-only

unzip -q "$linux_zip" -d "$work/linux"
if [ -z "$libraries" ]; then
    api=$(find "$work/linux" -name DelsysAPI.dll -print -quit)
    [ -n "$api" ] || fail "there is no DelsysAPI.dll in $linux_zip"
    libraries=$(dirname "$api")
fi

# --- the two drivers in C++, as SetupConsoleApp.sh of Delsys builds them ---

echo "== the drivers"
usb=$(find "$work/linux" -type d -name TrignoUSB -print -quit)
serial=$(find "$work/linux" -type d -path '*/dll/serialunix' -print -quit)
[ -n "$usb" ] || fail "there is no TrignoUSB in $linux_zip"
[ -n "$serial" ] || fail "there is no RJCP.DLL.SerialPortStream in $linux_zip"

read -ra usb_flags <<<"$(pkg-config --cflags --libs libusb-1.0)"
g++ -O2 -w -shared -fPIC -o "$work/TrignoCentro.so" "$usb/TrignoCentro.cpp" "$usb/Comm.cpp" "${usb_flags[@]}"
cmake -S "$serial" -B "$work/serial" -DCMAKE_BUILD_TYPE=Release >"$work/serial.log" 2>&1 &&
    cmake --build "$work/serial" --target nserial >>"$work/serial.log" 2>&1 ||
    { cat "$work/serial.log" >&2; fail "the serial driver does not build"; }

# --- the bridge ---

echo "== the bridge"
cp -r "$bridge" "$work/bridge"
dotnet build "$work/bridge/delsys_api_bridge.csproj" --configuration Release --output "$work/result" \
    -p:DelsysLibraries="$libraries"
[ -x "$work/result/delsys_api_bridge" ] || fail "dotnet has made no program delsys_api_bridge"

cp "$libraries"/*.dll "$work/TrignoCentro.so" "$work/result/"
# A driver of Silicon Labs, perhaps for a Trigno Lite: a guess, no text of Delsys says it.
find "$work/linux" -name libSiUSBXp.so -exec cp {} "$work/result/" \;
find "$work/serial" -name 'libnserial.so*' -exec cp -P {} "$work/result/" \;
mkdir -p "$(dirname "$result")"
mv "$work/result" "$result"

cat <<END

Done. The setting api_folder is: $result

The base at the USB port belongs to root. To let your user open it, find the line of the base with
'lsusb' (ID vendor:product), and write this line, with its two numbers, into
/etc/udev/rules.d/70-delsys.rules:

  SUBSYSTEM=="usb", ATTR{idVendor}=="VENDOR", ATTR{idProduct}=="PRODUCT", MODE="0660", GROUP="plugdev", TAG+="uaccess"

Then 'sudo udevadm control --reload', and plug the base in again.

Nobody has seen a Trigno Lite, the USB stick, work on Linux yet. The README says what to try.
END
