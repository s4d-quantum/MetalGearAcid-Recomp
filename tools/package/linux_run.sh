#!/usr/bin/env bash
# Starts Metal Gear Acid from the folder this file is in. All arguments go to the game.
set -u

self=$(readlink -f -- "${BASH_SOURCE[0]}")
here=${self%/*}
mga=$here/bin/mga
if [[ -n ${APPIMAGE:-} && $(readlink -f -- "${APPDIR:-/}") == "$here" ]]; then
    self=$APPIMAGE   # inside an AppImage: what the player started
fi

usage() {
    cat <<EOF
Usage: $self [options]

  --game <disc.iso>      use this disc image
  --fullscreen           start full screen (F11 switches)
  --data-dir <folder>    keep settings, saves and logs in this folder
  --turn-speed <1-8>     speed up the other units' turns
  --pace <1-4>           shorten the waiting in actions
  --saves list           list your saves (also: backups, restore, export, import)

The F1 key opens the settings in the game. README.txt has more.
EOF
}

# The game parses its options itself. This only looks for what decides how to start it.
window=1        # no: the game starts without a window, or does not start at all
needs_disc=1
disc='' disc_from='' log='' data=${SR_DATA_DIR:-}
args=("$@")
for ((i = 0; i < ${#args[@]}; i++)); do
    case ${args[i]} in
        --game) disc=${args[++i]:-} disc_from='--game' ;;
        --data-dir) data=${args[++i]:-} ;;
        --log) log=${args[++i]:-} ;;
        --headless) window=0 ;;
        --boot | --image) window=0 needs_disc=0 ;;
        --configure | --configure-input) window=0 needs_disc=0 ;;
        --saves) window=0 needs_disc=0; break ;;   # the rest belongs to --saves
        -h | --help) usage; exit 0 ;;
    esac
done

# The game writes a log by default only when it is told a data folder. The default folder must
# not be passed as one: the game would then look for the saves in another subfolder.
[[ -n $data ]] || data=${XDG_DATA_HOME:-${HOME:-}/.local/share}/mga-remaster
if [[ -z $log && ${SR_LOG:-1} != 0 ]]; then
    log=${SR_LOG_FILE:-$data/logs/mga.log}
    export SR_LOG_FILE=$log
fi

# Started from the applications menu, nobody sees what is printed.
from_desktop=0
if ((window)) && [[ ! -t 0 && ! -t 1 && ! -t 2 && -n ${DISPLAY:-}${WAYLAND_DISPLAY:-} ]]; then
    from_desktop=1
fi

report() {
    printf '%s\n' "$1" >&2
    if [[ -n $log ]] && mkdir -p -- "$(dirname -- "$log")" 2>/dev/null; then
        printf 'run.sh: %(%Y-%m-%d %H:%M:%S)T\n%s\n' -1 "$1" 2>/dev/null >>"$log"
    fi
    ((from_desktop)) || return 0
    if command -v zenity >/dev/null; then
        zenity --error --no-markup --title='Metal Gear Acid' --text="$1"
    elif command -v kdialog >/dev/null; then
        kdialog --title 'Metal Gear Acid' --error "$1"
    elif command -v notify-send >/dev/null; then
        notify-send --urgency=critical 'Metal Gear Acid' "$1"
    elif command -v xmessage >/dev/null; then
        xmessage -center "$1"
    fi >/dev/null 2>&1
}

if ((needs_disc)); then
    if [[ -n $disc_from ]]; then
        :
    elif [[ -n ${PSP_ISO:-} ]]; then
        disc=$PSP_ISO disc_from='PSP_ISO'
    elif [[ -f $here/disc/ULUS-10006.iso ]]; then
        disc=$here/disc/ULUS-10006.iso disc_from='the copy in this folder'
    elif [[ -f $here/disc-path.txt ]]; then
        IFS= read -r disc <"$here/disc-path.txt" || true
        disc_from='disc-path.txt'
    fi
    if [[ ! -f $disc || ! -r $disc ]]; then
        report "Cannot find your Metal Gear Acid disc image.
Looked for: ${disc:-(no path is set)}${disc_from:+ (from $disc_from)}

If you moved it, start the game once like this:
  \"$self\" --game \"/path/to/your disc.iso\"
To keep the new place, make this folder again with --iso, or write the path into disc-path.txt."
        exit 2
    fi
    export PSP_ISO=$disc
fi

command=("$mga")
if ((window)); then
    # The generated image, its address and its entry point (config/mga.toml, [module]).
    command+=(--boot "$here/bin/mga_image.bin" 08804000 0880432c none --gui)
fi
command+=("$@")

((from_desktop)) || exec "${command[@]}"

"${command[@]}"
code=$?
case $code in
    0 | 129 | 130 | 143) ;;   # finished, or told to stop
    127) report "The game cannot start. Your system lacks something it needs:
$(LC_ALL=C ldd "$mga" 2>&1 | grep 'not found')" ;;
    *) report "The game stopped with an error (code $code).${log:+
The log is here: $log}" ;;
esac
exit "$code"
