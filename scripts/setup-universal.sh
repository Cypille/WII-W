#!/bin/bash
# Builds the Wii U system title bundles from a local dump, detecting each title by its RPX name so
# the same script works for every region (the title IDs differ: 00050010-10040200 EUR,
# 00050010-10040100 USA, ...).
#
# Usage: scripts/setup-universal.sh [--mode minimal|full] [--dumps <dir>] [--out <dir>]
#                                  [--fw <fw-body.bin>] [--nand <dir>] [--dry-run] [--jobs <n>]
# Env:   RECOMP_NAND, FW_BODY, JOBS
set -uo pipefail

repo=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
dumps=$repo/build/dumps/console
out=$repo/build/recomp
fw_body=${FW_BODY:-$repo/build/dumps/fw/fw-body.bin}
nand=${RECOMP_NAND:-${XDG_DATA_HOME:-$HOME/.local/share}/rpxrecomp/nand}
jobs=${JOBS:-$(nproc)}
mode=full
dry_run=0

while (($#)); do
    case $1 in
        --mode) mode=$2; shift 2 ;;
        --dumps) dumps=$2; shift 2 ;;
        --out) out=$2; shift 2 ;;
        --fw) fw_body=$2; shift 2 ;;
        --nand) nand=$2; shift 2 ;;
        --jobs) jobs=$2; shift 2 ;;
        --dry-run) dry_run=1; shift ;;
        -h|--help) sed -n '2,10p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *) echo "usage: $0 [--mode minimal|full] [--dumps <dir>] [--out <dir>] [--fw <file>] [--nand <dir>] [--dry-run] [--jobs <n>]" >&2; exit 2 ;;
    esac
done
[[ $mode == minimal || $mode == full ]] || { echo "setup-universal: --mode is minimal or full" >&2; exit 2; }

say() { printf '%s\n' "$*"; }
fail() { printf 'setup-universal: %s\n' "$*" >&2; exit 1; }

rpxrecomp=$repo/target/release/rpxrecomp
titles=$dumps/storage_mlc01/sys/title
syslibs=$dumps/system/title/00050010/1000400a/code

say "== Prerequisites"
[[ -d $titles/sys/title || -d $titles/00050010 || -d $titles/00050030 ]] || [[ -d $titles ]] ||
    fail "$titles: no system title dump (--dumps <dir>)"
[[ -f $fw_body ]] || fail "$fw_body: decrypted fw.img body not found (--fw, or FW_BODY)"
[[ -d $syslibs ]] || fail "$syslibs: OS title system libraries not found"
[[ -x $rpxrecomp ]] || fail "$rpxrecomp: build the recompiler first (make recompiler)"
[[ -d $nand ]] || say "note: NAND $nand not found; the run will need one"
say "  dumps:  $titles"
say "  fw:     $fw_body"
say "  libs:   $syslibs"
say "  out:    $out"
say "  nand:   $nand"
say "  mode:   $mode$([[ $dry_run == 1 ]] && echo ' (dry run)')"

# name:rpx:extra rpxrecomp options. minimal keeps the launcher, Mii Maker, HOME Menu and Settings.
entries=(
    "menu:men.rpx:"
    "hbm:hbm.rpx:--slot hbm"
    "mii:ffl_app.rpx:"
    "set:set.rpx:"
)
if [[ $mode == full ]]; then
    entries+=(
        "pcl:pcl.rpx:"
        "usersettings:acs.rpx:"
        "activitylog:ply.rpx:"
        "notif:inf.rpx:"
        "safe:safe.rpx:"
        "chat:doors.rpx:"
        "frd:frd.rpx:--slot overlay"
        "browser:surf.rpx:--slot overlay"
        "dlmgr:scope.rpx:--slot overlay"
        "eshop:wave.rpx:--slot overlay"
        "miiverse:wave.rpx:--slot overlay"
    )
fi

# The title directory holding code/<rpx>, searching the system title areas. Several titles share
# an RPX name (wave.rpx is eShop and Miiverse), so the OS/version directory distinguishes them.
os_suffix=${syslibs%/code}; os_suffix=${os_suffix##*/}; os_suffix=${os_suffix: -2}
find_all() {
    local match
    for match in "$titles"/000500?0/????????/code/"$1"; do
        [[ -f $match ]] && printf '%s\n' "${match%/code/*}"
    done
}
find_title() {
    local matches=() match
    mapfile -t matches < <(find_all "$1")
    # Several revisions of one title (00050030/10010209 and .../1001020a): take the one whose ID
    # ends like the OS title's, which is this console's region.
    for match in "${matches[@]}"; do
        [[ ${match: -2} == "$os_suffix" ]] && { printf '%s\n' "$match"; return; }
    done
    ((${#matches[@]})) && printf '%s\n' "${matches[0]}"
}

# eShop and Miiverse both run wave.rpx: match the regional title ID family, ignoring the 0xF00
# region nibble (eShop ...-1001?40A, Miiverse ...-1001?60A).
find_wave() {
    local base dir id dirs=()
    case $1 in eshop) base=$((0x400a)) ;; miiverse) base=$((0x600a)) ;; esac
    mapfile -t dirs < <(find_all wave.rpx)
    for dir in "${dirs[@]}"; do
        id=${dir##*/}
        (( (16#${id:4:4} & ~0xF00) == base )) && { printf '%s\n' "$dir"; return; }
    done
}

total=${#entries[@]}
index=0
missing=()
for entry in "${entries[@]}"; do
    IFS=: read -r name rpx options <<<"$entry"
    index=$((index + 1))
    case $name in
        eshop|miiverse) dir=$(find_wave "$name") ;;
        *) dir=$(find_title "$rpx" | head -1) ;;
    esac
    printf 'Bundle %d/%d: %-13s ' "$index" "$total" "$name"
    if [[ -z ${dir:-} ]]; then
        printf 'skipped (%s not in dump)\n' "$rpx"
        missing+=("$name")
        continue
    fi
    printf '%s\n' "${dir#"$titles"/}"
    # shellcheck disable=SC2086
    if [[ $dry_run == 1 ]]; then
        say "    would run: $rpxrecomp $dir -o $out/bundles/$name --nand --coreinit all --gx2 real $options"
    else
        # shellcheck disable=SC2086
        "$rpxrecomp" "$dir" -o "$out/bundles/$name" --nand --coreinit all --gx2 real $options || {
            printf 'setup-universal: %s failed\n' "$name" >&2
            exit 1
        }
    fi
done

say "== ${total} bundle(s), ${#missing[@]} not in the dump${missing[*]:+: ${missing[*]}}"
if [[ $dry_run == 1 ]]; then
    say "Dry run: nothing was built."
else
    say "Built into $out/bundles. Run: RECOMP_NAND=$nand $out/host/cafe"
fi
