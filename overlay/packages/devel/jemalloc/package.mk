# SPDX-License-Identifier: GPL-2.0-or-later

PKG_NAME="jemalloc"
PKG_VERSION="5.3.1"
PKG_SHA256="3826bc80232f22ed5c4662f3034f799ca316e819103bdc7bb99018a421706f92"
PKG_LICENSE="BSD-2-Clause"
PKG_SITE="https://jemalloc.net/"
PKG_URL="https://github.com/jemalloc/jemalloc/releases/download/${PKG_VERSION}/${PKG_NAME}-${PKG_VERSION}.tar.bz2"
PKG_DEPENDS_TARGET="toolchain"
PKG_LONGDESC="A general purpose malloc that returns freed memory to the system; Kodi allocates through it."
PKG_TOOLCHAIN="configure"

# The page size is built in, and jemalloc refuses to start on a kernel whose
# pages are larger than it was built for - and Kodi with it. Configure cannot
# ask the box, so it is read from the kernel config this build uses, and a
# change there rebuilds the library. A huge page is what one page-table page
# maps: 2^(2*lg_page-3), 2 MB for 4 KB pages (configure would otherwise read
# the build machine's /proc/meminfo).
PKG_KERNEL_CFG_FILE=$(kernel_config_path) || die
PKG_NEED_UNPACK="${PKG_KERNEL_CFG_FILE}"

pre_configure_target() {
  local lg_page=12
  grep -q '^CONFIG_ARM64_16K_PAGES=y' "${PKG_KERNEL_CFG_FILE}" && lg_page=14
  grep -q '^CONFIG_ARM64_64K_PAGES=y' "${PKG_KERNEL_CFG_FILE}" && lg_page=16

  # Only the build is set here; every runtime option keeps jemalloc's default,
  # which is what was measured on the box. MALLOC_CONF still reaches it (set in
  # /storage/.config/kodi.conf) to inspect or tune one box.
  # No C++ part: Kodi's new and delete reach this malloc through libstdc++
  # either way, and jemalloc's own sized delete would trust the size a binary
  # add-on built elsewhere passes in.
  PKG_CONFIGURE_OPTS_TARGET="--with-lg-page=${lg_page} \
                             --with-lg-hugepage=$((2 * lg_page - 3)) \
                             --disable-cxx \
                             --disable-static \
                             --disable-doc"
}

makeinstall_target() {
  make DESTDIR="${SYSROOT_PREFIX}" install_include install_lib_shared install_lib_pc
  make DESTDIR="${INSTALL}" install_lib_shared
  rm -f "${INSTALL}/usr/lib/libjemalloc.so"
}
