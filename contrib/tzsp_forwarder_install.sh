#!/bin/sh
# Installs tzsp_forwarder on a router, so it sends a copy of its traffic to Arkime and keeps doing
# so after a reboot. Run it on the router as root, it is safe to run again:
#
#   sh tzsp_forwarder_install.sh <arkime host>[:<port>] [<interface> [<bpf filter>]]
#   sh tzsp_forwarder_install.sh --status
#   sh tzsp_forwarder_install.sh --remove
#
# Knows UniFi, OpenWrt (and GL.iNet), Firewalla, Asuswrt-Merlin and anything with systemd. On other
# Linux routers it starts the forwarder and prints the command to add to the router's startup script.
#
# From the environment:
#   TZSP_BIN  a tzsp_forwarder already copied to the router, instead of downloading one
#   TZSP_DIR  where to install, a directory just for this that is kept when the router reboots.
#             Set it for --status and --remove too, and --remove before changing it
#   TZSP_URL  where to download from
#
# SPDX-License-Identifier: Apache-2.0
#
# ---- END OF HELP, everything above is what --help prints ----
#
# FOR ANYONE CHECKING THIS SCRIPT BEFORE RUNNING IT
#
# Only functions are defined until the last line of the file, which calls main. Start reading there.
#
# What it does to the router:
#   1. Downloads one file, the tzsp_forwarder program for this CPU, and runs it as root. The source is
#      contrib/tzsp_forwarder.c, and contrib/tzsp_forwarder_build.sh is how it was built.
#   2. Writes these files in the install directory (DIR, see choose_dir):
#        tzsp_forwarder  the program
#        run.sh          runs the program with the interface, host and filter you picked
#        service.sh      restarts run.sh when it stops, only where the router can't do that itself
#   3. Sets it to start at boot. This is all that changes outside of DIR:
#        OpenWrt    creates /etc/init.d/tzsp_forwarder and its /etc/rc.d link,
#                   adds 3 lines to /etc/sysupgrade.conf so a firmware upgrade keeps the files
#        UniFi, systemd
#                   creates /etc/systemd/system/tzsp_forwarder.service and enables it
#        Firewalla  creates /home/pi/.firewalla/config/post_main.d/tzsp_forwarder.sh
#        Merlin     adds 1 line to /jffs/scripts/services-start,
#                   turns on the nvram setting jffs2_scripts if it is off
#        others     nothing, it prints the line for you to add
#   While running, service.sh also has /var/run/tzsp_forwarder.pid.
#
# What it doesn't do: change firewall rules, open a port, add a user, install packages, or send
# anything anywhere other than the download and the packets that go to the host you name.
#
# --remove undoes all of that, other than jffs2_scripts, since other scripts may need it by then, and
# the services-start file itself, which may be left with nothing in it but its first line. The router's
# own post_main.d and /jffs/scripts directories stay too, if they had to be created.
#
# What to know before trusting it:
#   - Arkime gets whole packets, over UDP and not encrypted. Keep Arkime on a network you trust.
#   - The download is only protected by https, and there is no signature. BusyBox wget may not check the
#     server's certificate, curl is used when there is one. The SHA-256 is printed, to compare with
#     the one GitHub shows for the file. To check it before it ever runs, download or build the
#     program yourself and use TZSP_BIN.
#
# Only uses what BusyBox has, so no bash, and no mktemp or install.

# Stop at the first command that fails, or variable that isn't set
set -eu

URL=${TZSP_URL:-https://github.com/arkime/arkime/releases/download/last-commit7}

# Everything outside of DIR that is written to
OPENWRT_INIT=/etc/init.d/tzsp_forwarder
OPENWRT_KEEP=/etc/sysupgrade.conf
SYSTEMD_UNIT=/etc/systemd/system/tzsp_forwarder.service
FIREWALLA_BOOT=/home/pi/.firewalla/config/post_main.d/tzsp_forwarder.sh
MERLIN_BOOT=/jffs/scripts/services-start

# Ends the line added to MERLIN_BOOT, which is how that line is found again
MERLIN_MARK='# tzsp_forwarder'

# Set by main
PLATFORM=   # openwrt, firewalla, unifi, merlin, systemd or other
DIR=        # install directory
HOST=       # where to send packets
IFACE=      # interface to copy packets from
FILTER=     # bpf filter, empty for the forwarder's own default

##############################################################################
# Helpers, none of these change anything on the router other than fetch and remove_lines
##############################################################################

die() { echo "ERROR - $*" >&2; exit 1; }

# The top of this file, from the 2nd line to END OF HELP, without the leading "# "
usage() { sed -n '2,/END OF HELP/{/END OF HELP/d;s/^# \{0,1\}//p;}' "$0"; }

# Prints $1 in single quotes, so a shell reading it back takes it as one plain word.
# A ' inside of it becomes '\''
quote() { printf "'%s'" "$(printf '%s' "$1" | sed "s/'/'\\\\''/g")"; }

interfaces() { ls /sys/class/net | tr '\n' ' '; }

# Saves the url $1 as the file $2
fetch() {
    if command -v curl > /dev/null 2>&1; then
        curl -fsSL -o "$2" "$1"
    else
        wget -q -O "$2" "$1"
    fi
}

# Takes lines out of the file $1 and leaves the rest, the other arguments are for grep and pick the
# lines to take out. Uses cat and not mv, so the file keeps its owner, mode and any link to it.
remove_lines() {
    file=$1
    shift
    [ -f "$file" ] || return 0
    # grep returns 1 when no lines are left, which is fine. 2 is an error such as a full disk
    grep -v "$@" "$file" > "$file.tzsp" || [ $? = 1 ] || { /bin/rm -f "$file.tzsp"; die "Couldn't edit $file"; }
    cat "$file.tzsp" > "$file"
    /bin/rm -f "$file.tzsp"
}

# Is the program we installed running? Reads /proc since ps differs between routers.
running() {
    for p in /proc/[0-9]*; do
        # 2> is first to also hide the error when a process ends before it is read
        case $(tr '\0' ' ' 2>/dev/null < "$p/cmdline" || true) in
            "$DIR/tzsp_forwarder "*) return 0 ;;
        esac
    done
    return 1
}

##############################################################################
# Working out what this router is
##############################################################################

find_platform() {
    if [ -f /etc/openwrt_release ]; then echo openwrt
    elif [ -d /home/pi/.firewalla ]; then echo firewalla
    elif command -v ubnt-device-info > /dev/null 2>&1 || [ -d /data/unifi ]; then echo unifi
    else
        case $(uname -o 2>/dev/null || true) in
            *[Mm]erlin*) echo merlin ;;
            *) if [ -d /run/systemd/system ]; then echo systemd; else echo other; fi ;;
        esac
    fi
}

# The end of the download's file name for this CPU
find_arch() {
    case $(uname -m) in
        x86_64) echo amd64 ;;
        aarch64|arm64) echo arm64 ;;
        armv7*|armv8*) echo armv7 ;;
        mips|mipsel)
            # Little endian ones can say mips too. The 6th byte of any program is 1 for little endian
            if [ "$(dd if=/bin/sh bs=1 skip=5 count=1 2>/dev/null)" = "$(printf '\001')" ]; then
                echo mipsel
            else
                echo mips
            fi ;;
        *) die "No tzsp_forwarder for $(uname -m), build your own and set TZSP_BIN" ;;
    esac
}

# Sets DIR, to a place each router keeps when it reboots
choose_dir() {
    case $PLATFORM in
        openwrt)   DIR=/etc/tzsp_forwarder ;;
        firewalla) DIR=/home/pi/.firewalla/config/tzsp_forwarder ;;
        unifi)     DIR=/data/tzsp_forwarder ;;
        merlin)    DIR=/jffs/tzsp_forwarder ;;
        systemd)   DIR=/usr/local/lib/tzsp_forwarder ;;
        other)     [ ! -d /jffs ] || DIR=/jffs/tzsp_forwarder ;;
    esac
    DIR=${TZSP_DIR:-$DIR}

    [ -n "$DIR" ] || die "Set TZSP_DIR to a directory that is kept when the router reboots, such as one on a USB disk"
    # DIR goes in the scripts below, so nothing in it can mean something to a shell
    case $DIR in /*/*) ;; *) die "TZSP_DIR must be a full path of its own, such as /opt/tzsp_forwarder" ;; esac
    case $DIR in *[!A-Za-z0-9/._-]*) die "TZSP_DIR can only have letters, numbers and / . _ -" ;; esac
}

##############################################################################
# Files written in DIR
##############################################################################

# DIR/tzsp_forwarder, the program. The one already there is only replaced once the new one is known
# to run on this router.
install_program() {
    new=$DIR/tzsp_forwarder.new
    if [ -n "${TZSP_BIN:-}" ]; then
        from=$TZSP_BIN
        cat "$from" > "$new"
    else
        arch=$(find_arch)
        from=$URL/tzsp_forwarder.linux-$arch
        fetch "$from" "$new" || {
            /bin/rm -f "$new"
            rmdir "$DIR" 2>/dev/null || true
            die "Couldn't download $from
Download it on another machine, copy it here with scp -O, and run this again with TZSP_BIN=/path/to/it in front"
        }
    fi
    echo "Program: $from"
    if command -v sha256sum > /dev/null 2>&1; then
        echo "SHA-256: $(sha256sum < "$new" | cut -d' ' -f1)"
    fi

    # With no arguments it only prints its usage
    chmod 755 "$new"
    "$new" 2>&1 | grep -q '^Usage' || { /bin/rm -f "$new"; die "tzsp_forwarder doesn't run on this router"; }

    stop_service
    /bin/mv -f "$new" "$DIR/tzsp_forwarder"
}

# DIR/run.sh, for example:
#   exec /data/tzsp_forwarder/tzsp_forwarder 'br0' '192.168.1.50' 'not port 32400'
write_run() {
    {
        echo '#!/bin/sh'
        echo '# Written by tzsp_forwarder_install.sh'
        printf 'exec %s %s %s' "$DIR/tzsp_forwarder" "$(quote "$IFACE")" "$(quote "$HOST")"
        [ -z "$FILTER" ] || printf ' %s' "$(quote "$FILTER")"
        echo
    } > "$DIR/run.sh"
    chmod 755 "$DIR/run.sh"
}

# DIR/service.sh, for Firewalla, Merlin and others, which have nothing to restart the program when it
# stops, such as when it starts before the network is up. OpenWrt and systemd do that themselves.
write_service() {
    {
        echo '#!/bin/sh'
        echo '# Written by tzsp_forwarder_install.sh'
        echo "DIR=$DIR"
        # From here to EOS is written exactly as it is, the quotes around EOS mean no $ is replaced
        cat <<'EOS'
PIDFILE=/var/run/tzsp_forwarder.pid

# Is the process in PIDFILE there, and is it this script and not something that reused its number?
alive() {
    [ -f $PIDFILE ] && grep -qF "$DIR/service.sh" "/proc/$(cat $PIDFILE)/cmdline" 2>/dev/null
}

case $1 in
    # Runs loop in the background, unless it already is
    start) alive || "$DIR/service.sh" loop < /dev/null > /dev/null 2>&1 & ;;

    # Stops loop, which stops the forwarder
    stop)
        ! alive || kill "$(cat $PIDFILE)"
        /bin/rm -f $PIDFILE ;;

    # Runs the forwarder, and again 10 seconds after it stops, until told to stop
    loop)
        echo $$ > $PIDFILE
        trap '' HUP                                     # Keep going when the ssh session ends
        trap 'kill $child 2>/dev/null; exit 0' TERM INT # From stop
        while :; do
            # In the background with a wait, since a shell only runs a trap between commands
            "$DIR/run.sh" & child=$!
            wait $child
            sleep 10 & child=$!
            wait $child
        done ;;
esac
EOS
    } > "$DIR/service.sh"
    chmod 755 "$DIR/service.sh"
}

##############################################################################
# Starting at boot. Each router has an enable_ that sets it up and starts it, and a disable_ right
# after that takes out what enable_ put in. stop_service has already run before either.
##############################################################################

stop_service() {
    case $PLATFORM in
        openwrt)       [ ! -x $OPENWRT_INIT ] || $OPENWRT_INIT stop > /dev/null 2>&1 || true ;;
        unifi|systemd) systemctl stop tzsp_forwarder 2>/dev/null || true ;;
        *)             [ ! -x "$DIR/service.sh" ] || "$DIR/service.sh" stop ;;
    esac
}

# ---- OpenWrt, a procd service

# What a firmware upgrade has to keep, one per line
openwrt_keep_lines() {
    echo "$DIR/"
    echo $OPENWRT_INIT
    echo /etc/rc.d/S99tzsp_forwarder    # The link that enable makes, from START=99
}

enable_openwrt() {
    # respawn is: a run under 3600 seconds counts as a failure, wait 10 seconds, never give up
    cat > $OPENWRT_INIT <<EOS
#!/bin/sh /etc/rc.common
# Written by tzsp_forwarder_install.sh
START=99
USE_PROCD=1
start_service() {
    procd_open_instance
    procd_set_param command $DIR/run.sh
    procd_set_param respawn 3600 10 0
    procd_set_param stderr 1
    procd_close_instance
}
EOS
    chmod 755 $OPENWRT_INIT
    openwrt_keep_lines | while read -r line; do
        grep -qxF "$line" $OPENWRT_KEEP 2>/dev/null || echo "$line" >> $OPENWRT_KEEP
    done
    $OPENWRT_INIT enable
    $OPENWRT_INIT start
}

disable_openwrt() {
    $OPENWRT_INIT disable || true
    /bin/rm -f $OPENWRT_INIT
    # -xF is only lines that are exactly one of ours
    remove_lines $OPENWRT_KEEP -xF "$(openwrt_keep_lines)"
}

# ---- UniFi and anything else with systemd

enable_systemd() {
    # Tries again every 10 seconds for as long as it takes
    cat > $SYSTEMD_UNIT <<EOS
# Written by tzsp_forwarder_install.sh
[Unit]
Description=Forward packets to Arkime with TZSP
Wants=network-online.target
After=network-online.target
StartLimitIntervalSec=0

[Service]
ExecStart=$DIR/run.sh
Restart=always
RestartSec=10

[Install]
WantedBy=multi-user.target
EOS
    systemctl daemon-reload
    systemctl enable tzsp_forwarder 2>/dev/null || die "Couldn't enable tzsp_forwarder.service"
    systemctl restart tzsp_forwarder
}

disable_systemd() {
    systemctl disable tzsp_forwarder 2>/dev/null || true
    /bin/rm -f $SYSTEMD_UNIT
    systemctl daemon-reload
}

# ---- Firewalla, which runs everything in post_main.d at boot as the user pi

enable_firewalla() {
    write_service
    mkdir -p "${FIREWALLA_BOOT%/*}"
    cat > $FIREWALLA_BOOT <<EOS
#!/bin/bash
# Written by tzsp_forwarder_install.sh
sudo $DIR/service.sh start
EOS
    chmod 755 $FIREWALLA_BOOT
    "$DIR/service.sh" start
}

disable_firewalla() {
    /bin/rm -f $FIREWALLA_BOOT
}

# ---- Asuswrt-Merlin, which runs services-start at boot. It may already have other things in it.

enable_merlin() {
    write_service
    mkdir -p "${MERLIN_BOOT%/*}"
    disable_merlin
    # Our line goes right after the #! line, in case what is already there ends with an exit
    {
        echo '#!/bin/sh'
        echo "$DIR/service.sh start $MERLIN_MARK"
        [ ! -f $MERLIN_BOOT ] || sed '1{/^#!/d;}' $MERLIN_BOOT
    } > $MERLIN_BOOT.tzsp
    cat $MERLIN_BOOT.tzsp > $MERLIN_BOOT
    /bin/rm -f $MERLIN_BOOT.tzsp
    chmod 755 $MERLIN_BOOT
    if [ "$(nvram get jffs2_scripts)" != 1 ]; then
        echo "Turning on 'JFFS custom scripts and configs', it is needed to start after a reboot"
        nvram set jffs2_scripts=1
        nvram commit
    fi
    "$DIR/service.sh" start
}

disable_merlin() {
    remove_lines $MERLIN_BOOT "$MERLIN_MARK\$"
}

# ---- Any other router, where starting at boot is left to the user

enable_other() {
    write_service
    "$DIR/service.sh" start
}

disable_other() {
    echo "Also take $DIR/service.sh out of the router's startup script"
}

##############################################################################
# The three things it can be asked to do
##############################################################################

do_status() {
    echo "Platform: $PLATFORM"
    [ -f "$DIR/run.sh" ] || die "Not installed in $DIR"
    sed -n 's/^exec //p' "$DIR/run.sh"      # The command it runs
    if running; then echo "Running"; else echo "Not running"; exit 1; fi
}

do_remove() {
    [ -f "$DIR/run.sh" ] || die "Not installed in $DIR"
    stop_service
    case $PLATFORM in
        openwrt)       disable_openwrt ;;
        unifi|systemd) disable_systemd ;;
        firewalla)     disable_firewalla ;;
        merlin)        disable_merlin ;;
        other)         disable_other ;;
    esac
    # Only what this script put there, and the directory only if that leaves it empty
    /bin/rm -f "$DIR/tzsp_forwarder" "$DIR/run.sh" "$DIR/service.sh"
    rmdir "$DIR" 2>/dev/null || true

    # Stopping can take a moment, don't say it is gone while it is still sending packets
    sleep 1
    ! running || die "Removed the files, but tzsp_forwarder is still running. Stop it with kill, or reboot"
    echo "Removed"
}

do_install() {
    HOST=$1
    IFACE=${2:-}
    FILTER=${3:-}

    # Check everything before changing anything
    case $HOST in *[!A-Za-z0-9.:,_-]*) die "'$HOST' isn't a hostname or IPv4 address" ;; esac
    if [ -z "$IFACE" ]; then
        # What the main LAN is called on OpenWrt, then on most others
        for i in br-lan br0; do
            [ ! -e "/sys/class/net/$i" ] || { IFACE=$i; break; }
        done
        [ -n "$IFACE" ] || die "Can't tell which interface is the LAN, add one after the host: $(interfaces)"
    fi
    [ -e "/sys/class/net/$IFACE" ] || die "No interface '$IFACE', there is: $(interfaces)"

    echo "Installing on $PLATFORM in $DIR"
    mkdir -p "$DIR"
    install_program
    write_run
    case $PLATFORM in
        openwrt)       enable_openwrt ;;
        unifi|systemd) enable_systemd ;;
        firewalla)     enable_firewalla ;;
        merlin)        enable_merlin ;;
        other)         enable_other ;;
    esac

    # A bad filter or host makes it exit. This can miss one that is still waiting on a slow DNS lookup,
    # --status shows it later
    sleep 3
    running || die "tzsp_forwarder isn't staying up, try it by hand: $DIR/run.sh"
    echo "Forwarding $IFACE to $HOST"

    if [ "$PLATFORM" = other ]; then
        echo "To start it after a reboot add this to the router's startup script:"
        echo "  $DIR/service.sh start"
    fi
    if [ "$PLATFORM" = openwrt ] && [ "$(uci -q get firewall.@defaults[0].flow_offloading || true)" = 1 ]; then
        echo "WARNING - Flow offloading is on, so Arkime only sees the start of most connections."
        echo "Turn it off in LuCI under Network, Firewall to see all of them, the router will use more CPU."
    fi
}

main() {
    case ${1:-} in
        ''|-h|--help) usage; exit 0 ;;
    esac
    [ "$(id -u)" = 0 ] || die "Run this as root, or with sudo"
    PLATFORM=$(find_platform)
    choose_dir
    case $1 in
        --status) do_status ;;
        --remove) do_remove ;;
        -*)       die "Unknown option $1, see --help" ;;
        *)        do_install "$@" ;;
    esac
}

# On the last line, so a download that was cut short does nothing
main "$@"
