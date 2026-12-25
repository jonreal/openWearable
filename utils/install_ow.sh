#!/bin/bash
# install_ow.sh -- set up a BeagleBone AI-64 for openWearable, from a fresh image.
#
# Before running it (docs/SETUP.md, Part A): flash the BeagleBoard.org Debian 12
# "Bookworm Minimal 2024-09-04" arm64 image, log in as root, and get the board on
# the network. Then:
#
#     git clone https://github.com/jonreal/openWearable.git /root/openWearable
#     cd /root/openWearable && git checkout am64x
#     utils/install_ow.sh
#
# The script works through the steps below in order. Each step first looks whether
# it is already done and does nothing if so, so it is safe to run again at any
# time. A new kernel and a new device tree only take effect after a reboot: when
# one is needed the script says so and stops; reboot and run it again. It is
# finished when it ends with the self-test passing.
#
#   1. packages     compilers (PRU, R5F), build tools, the pinned kernel, neovim
#   2. PRU headers  TI's PRU software support package, at a pinned tag
#   3. device tree  BeagleBoard-DeviceTrees at a pinned commit; build the
#                   openWearable tree and select it in the boot configuration
#   4. firmware     boot firmware for the R5F, the C7x and the two C66x cores, and
#                   the remoteproc module that lets apps swap C66x firmware
#   5. editor       neovim, plugins and shell settings from utils/dotfiles
#   6. build        the library and every app
#   7. self-test    every core type, with real firmware (test/README.md)
#
# Options:
#   --check          only report what is done and what is not; change nothing
#   --no-dotfiles    skip step 5
#   --force-dotfiles replace existing ~/.bashrc, ~/.vimrc and ~/.gitconfig (the old
#                    ones are kept as <file>.before-ow); by default an existing file
#                    is left alone
#   --git-name NAME --git-email EMAIL   set the git identity for commits on this board
#   --no-test        stop after the build
#
# Everything it does is also written to /root/install_ow.log.

set -u

# ---- pinned versions: the combination this branch is developed and tested on ------
KERNEL="6.12.57-ti-arm64-r64"          # has CONFIG_REMOTEPROC_CDEV, which the apps need
DT_REPO="https://github.com/beagleboard/BeagleBoard-DeviceTrees.git"
DT_COMMIT="d1782ecb"
PSSP_REPO="https://git.ti.com/git/pru-software-support-package/pru-software-support-package.git"
PSSP_TAG="v6.5.0"
VUNDLE_REPO="https://github.com/VundleVim/Vundle.vim.git"
PACKAGES="build-essential git make curl ca-certificates device-tree-compiler python3 dkms \
ti-pru-cgt-v2.3 gcc-arm-none-eabi libnewlib-arm-none-eabi neovim \
linux-image-$KERNEL linux-headers-$KERNEL"

# ---- places -----------------------------------------------------------------------
OW=/root/openWearable                  # several build files and the apps expect this path
DT_DIR=/root/BeagleBoard-DeviceTrees
PSSP_DIR=/root/pru-software-support-package
DTS=k3-j721e-boneai64-openWearable.dts
DTB=k3-j721e-boneai64-openWearable.dtb
EXTLINUX=/boot/firmware/extlinux/extlinux.conf
# Kernel arguments added to the boot entry. They stop Linux from switching off clocks
# and power domains it has no driver using. The DSP cores' tick timers are reserved
# in the device tree (Linux has no driver on them) and their firmware expects them
# to be powered already, so this is the configuration the C7x and C66x firmware has
# always been run with. Whether the cores also run without the arguments has not
# been tried; they cost nothing but a little idle power.
BOOT_ARGS="clk_ignore_unused pd_ignore_unused"
LOG=/root/install_ow.log

CHECK=0; DOTFILES=1; FORCE_DOTFILES=0; RUN_TEST=1; GIT_NAME=""; GIT_EMAIL=""
while [ $# -gt 0 ]; do
  case "$1" in
    --check) CHECK=1 ;;
    --no-dotfiles) DOTFILES=0 ;;
    --force-dotfiles) FORCE_DOTFILES=1 ;;
    --no-test) RUN_TEST=0 ;;
    --git-name) GIT_NAME="$2"; shift ;;
    --git-email) GIT_EMAIL="$2"; shift ;;
    -h|--help) sed -n '2,38p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
    *) echo "unknown option: $1 (see --help)"; exit 2 ;;
  esac
  shift
done

# ---- reporting --------------------------------------------------------------------
NEED_REBOOT=0; TODO=0; FAILED=0
say()  { echo "$*" | tee -a "$LOG"; }
ok()   { say "  ok      $*"; }
todo() { say "  to do   $*"; TODO=$((TODO + 1)); }
fail() { say "  FAILED  $*"; FAILED=$((FAILED + 1)); }
run()  { echo "+ $*" >> "$LOG"; "$@" >> "$LOG" 2>&1; }      # a command, output to the log
step() { say ""; say "[$1] $2"; }

# One item of a step: `item "what" check_function do_function`.
# With --check it only reports. Otherwise it runs do_function when the check fails,
# then checks again.
item() {
  local what="$1" check="$2" do="$3"
  if $check; then ok "$what"; return 0; fi
  if [ $CHECK -eq 1 ]; then todo "$what"; return 1; fi
  say "  doing   $what"
  if $do && $check; then ok "$what"; return 0; fi
  fail "$what (details in $LOG)"
  return 1
}

# ---- 0. is this the right machine? ---------------------------------------------------
preflight() {
  [ "$(id -u)" = 0 ] || { echo "run as root"; exit 2; }
  grep -q "BeagleBone AI-64" /proc/device-tree/model 2>/dev/null ||
    { echo "this is not a BeagleBone AI-64 ($(tr -d '\0' < /proc/device-tree/model 2>/dev/null))"; exit 2; }
  grep -q 'VERSION_ID="12"' /etc/os-release ||
    { echo "expected Debian 12 (bookworm); see docs/SETUP.md for the image"; exit 2; }
  [ "$(cd "$(dirname "$0")/.." && pwd)" = "$OW" ] ||
    { echo "the repository must be at $OW (it is at $(cd "$(dirname "$0")/.." && pwd))"; exit 2; }
  : > /dev/null
}

# ---- 1. packages ---------------------------------------------------------------------
have_packages() {
  local p
  for p in $PACKAGES; do
    dpkg-query -W -f='${Status}' "$p" 2>/dev/null | grep -q "install ok installed" || return 1
  done
}
install_packages() {
  run apt-get update || return 1
  # only the packages named here: a general upgrade can replace the bootloader package
  DEBIAN_FRONTEND=noninteractive run apt-get install -y --no-install-recommends $PACKAGES
}
kernel_running() { [ "$(uname -r)" = "$KERNEL" ]; }

# ---- 2. PRU software support package ---------------------------------------------------
have_pssp() { [ -d "$PSSP_DIR/include/am64x" ] && [ "$(git -C "$PSSP_DIR" describe --tags 2>/dev/null)" = "$PSSP_TAG" ]; }
install_pssp() {
  [ -d "$PSSP_DIR/.git" ] || run git clone "$PSSP_REPO" "$PSSP_DIR" || return 1
  run git -C "$PSSP_DIR" fetch --tags
  run git -C "$PSSP_DIR" checkout "$PSSP_TAG"
}

# ---- 3. device tree --------------------------------------------------------------------
have_dt_repo() { [ "$(git -C "$DT_DIR" rev-parse --short=8 HEAD 2>/dev/null)" = "$DT_COMMIT" ]; }
install_dt_repo() {
  [ -d "$DT_DIR/.git" ] || run git clone "$DT_REPO" "$DT_DIR" || return 1
  run git -C "$DT_DIR" fetch origin
  run git -C "$DT_DIR" checkout "$DT_COMMIT"
}
# The tree is built from the repository's own source through a link, so editing
# device-tree/$DTS and running this script again is how a change gets installed.
dtb_installed() {
  [ "$(readlink "$DT_DIR/src/arm64/ti/$DTS")" = "$OW/device-tree/$DTS" ] || return 1
  [ -f "$DT_DIR/src/arm64/ti/$DTB" ] && [ ! "$OW/device-tree/$DTS" -nt "$DT_DIR/src/arm64/ti/$DTB" ] || return 1
  cmp -s "$DT_DIR/src/arm64/ti/$DTB" "/boot/firmware/ti/$DTB"
}
install_dtb() {
  ln -sf "$OW/device-tree/$DTS" "$DT_DIR/src/arm64/ti/$DTS"
  run make -C "$DT_DIR" all_arm64 || return 1
  touch "$DT_DIR/src/arm64/ti/$DTB"                 # built from the source as it is now
  mkdir -p /boot/firmware/ti
  if ! cmp -s "$DT_DIR/src/arm64/ti/$DTB" "/boot/firmware/ti/$DTB"; then   # only a changed tree needs a reboot
    cp "$DT_DIR/src/arm64/ti/$DTB" "/boot/firmware/ti/$DTB" && NEED_REBOOT=1
  fi
}
# The boot configuration: in the entry that boots by default, name our device tree
# and add the kernel arguments. The original file is kept, and a second entry that
# boots the stock device tree is added, so a tree that does not boot is recovered
# from by choosing that entry on the serial console.
default_label() { sed -n 's/^default[ \t][ \t]*//p' "$EXTLINUX" | head -1; }
boot_configured() {
  awk -v want="$(default_label)" -v dtb="/ti/$DTB" -v args="$BOOT_ARGS" '
    /^label[ \t]/ { sub(/^label[ \t]+/, ""); inside = ($0 == want) }
    inside && /^[ \t]*fdt[ \t]/ && index($0, dtb) { fdt = 1 }
    inside && /^[ \t]*append[ \t]/ { n = split(args, a, " "); good = 1
                                                 for (i = 1; i <= n; i++) if (!index($0, a[i])) good = 0
                                                 if (good) app = 1 }
    END { exit !(fdt && app) }' "$EXTLINUX"
}
configure_boot() {
  local label tmp
  label="$(default_label)"
  [ -n "$label" ] || { echo "no default entry in $EXTLINUX" >> "$LOG"; return 1; }
  [ -f "$EXTLINUX.before-ow" ] || cp "$EXTLINUX" "$EXTLINUX.before-ow"
  tmp="$(mktemp)"
  local have_stock=0
  grep -q "^label .*(stock device tree)" "$EXTLINUX" && have_stock=1
  awk -v want="$label" -v dtb="/ti/$DTB" -v args="$BOOT_ARGS" -v have_stock="$have_stock" '
    function flush_stock() {                       # the default entry as it was, under a new name
      if (stock != "" && !have_stock) { printf "\nlabel %s (stock device tree)\n%s\n\n", want, stock }
      stock = ""
    }
    /^label[ \t]/ {
      flush_stock()
      name = $0; sub(/^label[ \t]+/, "", name)
      inside = (name == want); print; next
    }
    inside {
      if ($0 !~ /^[ \t]*fdt[ \t]/) stock = stock (stock == "" ? "" : "\n") $0
      if ($0 ~ /^[ \t]*fdt[ \t]/) next                 # replaced below
      if ($0 ~ /^[ \t]*append[ \t]/) {
        n = split(args, a, " ")
        for (i = 1; i <= n; i++) if (!index($0, a[i])) $0 = $0 " " a[i]
      }
      print
      if ($0 ~ /^[ \t]*fdtdir[ \t]/) print "    fdt " dtb
      next
    }
    { print }
    END { flush_stock() }' "$EXTLINUX" > "$tmp" || return 1
  grep -q "fdt /ti/$DTB" "$tmp" || { echo "could not place the fdt line" >> "$LOG"; rm -f "$tmp"; return 1; }
  cat "$tmp" > "$EXTLINUX" && rm -f "$tmp" && NEED_REBOOT=1
}

# ---- 4. firmware for the cores -----------------------------------------------------------
park_installed() { [ -e /lib/firmware/j7-r5f0-park-fw.ow ] && [ -e /lib/firmware/j7-r5f1-park-fw.ow ]; }
install_park()   { run make -C "$OW/utils/r5f/park" install && NEED_REBOOT=1; }
c7x_installed()  { cmp -s "$OW/tidl/ow/firmware/vx_app_rtos_linux_c7x_1.out" "$(readlink -f /lib/firmware/j7-c71_0-fw)"; }
install_c7x()    { run make -C "$OW/tidl/ow" install && NEED_REBOOT=1; }
c66_installed()  { cmp -s "$OW/c66/ow/firmware/ow_c66_1.out" "$(readlink -f /lib/firmware/j7-c66_0-fw)" &&
                   cmp -s "$OW/c66/ow/firmware/ow_c66_2.out" "$(readlink -f /lib/firmware/j7-c66_1-fw)"; }
install_c66()    { run make -C "$OW/c66/ow" install && NEED_REBOOT=1; }
module_installed() { dkms status 2>/dev/null | grep -q "ow-k3-common.*$KERNEL.*installed"; }
install_module()   { run make -C "$OW/c66/ow/kernel" dkms-install && NEED_REBOOT=1; }

# ---- 5. editor and shell -------------------------------------------------------------------
dot_ok() { [ -f "$2" ] && { [ $FORCE_DOTFILES -eq 0 ] || cmp -s "$1" "$2"; }; }   # exists (or matches, with --force)
dot_install() {
  if [ -f "$2" ] && ! cmp -s "$1" "$2"; then cp "$2" "$2.before-ow"; fi
  cp "$1" "$2"
}
bashrc_ok()  { dot_ok "$OW/utils/dotfiles/bashrc" /root/.bashrc; }
bashrc_do()  { dot_install "$OW/utils/dotfiles/bashrc" /root/.bashrc; }
vimrc_ok()   { dot_ok "$OW/utils/dotfiles/vimrc" /root/.vimrc; }
vimrc_do()   { dot_install "$OW/utils/dotfiles/vimrc" /root/.vimrc; }
gitcfg_ok()  { dot_ok "$OW/utils/dotfiles/gitconfig" /root/.gitconfig; }
gitcfg_do()  { dot_install "$OW/utils/dotfiles/gitconfig" /root/.gitconfig; }
nvim_ok()    { [ "$(readlink /root/.config/nvim/init.vim)" = /root/.vimrc ]; }
nvim_do()    { mkdir -p /root/.config/nvim && ln -sf /root/.vimrc /root/.config/nvim/init.vim; }
plugins_ok() { [ -d /root/.vim/bundle/Vundle.vim ] && [ "$(ls /root/.vim/bundle | wc -l)" -gt 1 ]; }
plugins_do() {
  [ -d /root/.vim/bundle/Vundle.vim ] || run git clone "$VUNDLE_REPO" /root/.vim/bundle/Vundle.vim || return 1
  run timeout 300 nvim --headless +PluginInstall +qall
}
identity_ok() { [ -z "$GIT_NAME$GIT_EMAIL" ] ||
                { [ "$(git config --global user.name)" = "$GIT_NAME" ] && [ "$(git config --global user.email)" = "$GIT_EMAIL" ]; }; }
identity_do() { git config --global user.name "$GIT_NAME" && git config --global user.email "$GIT_EMAIL"; }

# ---- 6, 7. build and self-test -----------------------------------------------------------------
built()   { [ -f "$OW/library/lib/libow_pru.a" ] && [ -x "$OW/apps/bin/template" ] &&
            [ ! "$OW/library/a72/src/main.c" -nt "$OW/apps/bin/template" ]; }
build()   { run make -C "$OW"; }
cores_up() {            # the device tree and firmware are the ones just installed, and running
  grep -q "openWearable" /proc/device-tree/model 2>/dev/null || return 1
  local n
  n="$(grep -l running /sys/class/remoteproc/remoteproc*/state 2>/dev/null | wc -l)"
  [ "$n" -ge 3 ]        # the two C66x cores and the C7x; the R5F runs its park firmware
}

# ============================================================================================
preflight
say ""
say "openWearable install for the BeagleBone AI-64 -- $(date) $([ $CHECK -eq 1 ] && echo '(check only)')"

step 1 "packages"
item "compilers, build tools, kernel $KERNEL and its headers, neovim" have_packages install_packages
if kernel_running; then
  ok "running kernel $KERNEL"
else
  say "  note    running kernel is $(uname -r); $KERNEL takes over at the next reboot"
  NEED_REBOOT=1
fi

step 2 "PRU software support package"
item "$PSSP_DIR at $PSSP_TAG" have_pssp install_pssp

step 3 "device tree"
item "$DT_DIR at commit $DT_COMMIT" have_dt_repo install_dt_repo
item "$DTB built from device-tree/$DTS and copied to /boot/firmware/ti" dtb_installed install_dtb
item "boot entry \"$(default_label)\" uses it (original kept as extlinux.conf.before-ow)" boot_configured configure_boot

step 4 "firmware for the cores"
item "R5F park firmware" park_installed install_park
item "C7x firmware (tidl/ow)" c7x_installed install_c7x
item "C66x firmware (c66/ow)" c66_installed install_c66
if kernel_running; then
  item "remoteproc module for C66x reload, under DKMS" module_installed install_module
else
  say "  later   remoteproc module: it is built for the running kernel, so after the reboot"
  TODO=$((TODO + 1))
fi

step 5 "editor and shell"
if [ $DOTFILES -eq 1 ]; then
  item "~/.bashrc"                          bashrc_ok  bashrc_do
  item "~/.vimrc"                           vimrc_ok   vimrc_do
  item "~/.gitconfig"                       gitcfg_ok  gitcfg_do
  item "neovim reads ~/.vimrc"              nvim_ok    nvim_do
  item "neovim plugins (Vundle)"            plugins_ok plugins_do
  item "git identity"                       identity_ok identity_do
else
  say "  skipped (--no-dotfiles)"
fi

step 6 "build"
if kernel_running; then
  item "the library and every app" built build
else
  say "  later   after the reboot"
  TODO=$((TODO + 1))
fi

step 7 "self-test"
if [ $CHECK -eq 1 ]; then
  say "  not run with --check"
elif [ $FAILED -gt 0 ]; then
  say "  not run: $FAILED step(s) failed"
elif [ $NEED_REBOOT -eq 1 ] || ! cores_up; then
  NEED_REBOOT=1
  say "  not run yet: a reboot is needed first"
elif [ $RUN_TEST -eq 0 ]; then
  say "  skipped (--no-test)"
else
  say "  running (about four minutes) ..."
  if (cd "$OW" && python3 test/selftest.py --no-build 2>&1 | tee -a "$LOG" | sed 's/^/    /'; exit "${PIPESTATUS[0]}"); then
    say ""; say "Done: the board is set up and the self-test passes."; exit 0
  else
    say ""; say "Set up, but the self-test did not pass (see above and test/README.md)."; exit 1
  fi
fi

say ""
if [ $FAILED -gt 0 ]; then
  say "$FAILED step(s) failed. Details: $LOG"; exit 1
elif [ $CHECK -eq 1 ]; then
  say "Check only: $TODO item(s) to do$([ $NEED_REBOOT -eq 1 ] && echo ', and a reboot')."; exit 0
elif [ $NEED_REBOOT -eq 1 ]; then
  say "Reboot now (\`reboot\`), then run this script again to finish."; exit 3
else
  say "Set up. Run \`make test\` in $OW to check every core."; exit 0
fi
