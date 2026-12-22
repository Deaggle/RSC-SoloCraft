#!/bin/sh
# Bridge the Windows game in Whisky to the native macOS runtime.
set -eu

root=$(cd "$(dirname "$0")/../.." && pwd)
cd "$root"
runtime="$root/build-warcraftxl/bin/Release/bin/RSC.Runtime"
client=${RSC_CLIENT:-"$root/local/client/Wow.exe"}
wine=${RSC_WINE:-"$HOME/Library/Application Support/com.franke.Whisky/Libraries/Wine/bin/wine64"}

while [ "$#" -gt 0 ]; do
    case "$1" in
        --background) export WC_BACKGROUND=1 ;;
        --warcraftxl)
            client="$root/local/client-wxl/Wow.exe"
            for file in WarcraftXL.dll Extensions/RSCClient/RSCClient.dll; do
                if [ ! -s "$root/local/client-wxl/$file" ]; then
                    echo "Missing local/client-wxl/$file. See doc/WarcraftXL.md." >&2
                    exit 1
                fi
            done
            ;;
        *) break ;;
    esac
    shift
done

if [ ! -f "$client" ]; then
    echo "Missing Windows client. Check RSC_CLIENT." >&2
    exit 1
fi
client_dir=$(cd "$(dirname "$client")" && pwd)
if [ ! -x "$runtime" ] || [ ! -x "$wine" ]; then
    echo "Missing RSC.Runtime or Whisky Wine. Build RSC.Runtime and check RSC_WINE." >&2
    exit 1
fi

# Match the bottle by name instead of storing a machine-specific UUID in Git.
prefix=${RSC_WINEPREFIX:-}
if [ -z "$prefix" ]; then
    for metadata in "$HOME"/Library/Containers/com.franke.Whisky/Bottles/*/Metadata.plist; do
        [ -f "$metadata" ] || continue
        name=$(plutil -extract info.name raw -o - "$metadata" 2>/dev/null || true)
        [ "$name" = RSC ] || continue
        if [ -n "$prefix" ]; then
            echo "Multiple RSC bottles found. Set RSC_WINEPREFIX to the intended bottle." >&2
            exit 1
        fi
        prefix=$(dirname "$metadata")
    done
fi
if [ -z "$prefix" ] || [ ! -f "$prefix/system.reg" ] ||
   [ ! -s "$prefix/drive_c/windows/system32/kernel32.dll" ] ||
   [ ! -s "$prefix/drive_c/windows/syswow64/kernel32.dll" ]; then
    echo "Missing or incomplete Whisky bottle. Check the RSC bottle or set RSC_WINEPREFIX." >&2
    exit 1
fi

export WINEPREFIX="$prefix" WINEMSYNC=1 WINEESYNC=0 WINEFSYNC=0
export WINEDEBUG=${WINEDEBUG:--all}

# Only start the local server for the enUS loopback profile.
check_realm() {
    awk -v required="$2" '
        tolower($1) == "set" {
            key = tolower($2)
            sub(/\r$/, "", $3)
            gsub(/^"|"$/, "", $3)
            if (key == "locale" && tolower($3) != "enus") invalid = 1
            if (key == "realmlist") {
                found = 1
                if ($3 != "127.0.0.1" && $3 != "127.0.0.1:3724") invalid = 1
            }
        }
        END { exit invalid || (required && !found) }
    ' "$1" || { echo "Expected a local enUS profile in $1." >&2; exit 1; }
}
check_realm "$client_dir/Data/enUS/realmlist.wtf" 1
if [ -f "$client_dir/WTF/Config.wtf" ]; then
    check_realm "$client_dir/WTF/Config.wtf" 0
fi

unset RSC_RUNTIME_HOME RSC_MAC_SESSION
session=
if [ -f "$client_dir/Extensions/RSCClient/RSCClient.dll" ]; then
    session=$(mktemp -d /private/tmp/rsc-session.XXXXXXXX)
    trap 'rm -f "$session/start"; rmdir "$session"' EXIT
    RSC_MAC_SESSION=$(printf 'Z:%s' "$session" | tr '/' '\\')
    export RSC_MAC_SESSION
else
    echo "No RSCClient extension. Using the Whisky wrapper for the original client." >&2
fi

# Keep Wine as a child so its native PID is reaped when the game closes.
(cd "$client_dir" && exec "$wine" "./$(basename "$client")") &
game=$!
if [ -n "$session" ]; then
    attempts=0
    while [ ! -f "$session/start" ]; do
        if ! kill -0 "$game" 2>/dev/null || [ "$attempts" -ge 600 ]; then
            echo "No startup request from RSCClient. Check WarcraftXL's log." >&2
            exit 1
        fi
        sleep 0.1
        attempts=$((attempts + 1))
    done
    echo "RSCClient requested the native runtime (Wine PID $game)."
fi

"$runtime" --client-pid "$game" "$@" &
server=$!
status=0
wait "$game" || status=$?
wait "$server" || exit $?
exit "$status"
