# SPDX-License-Identifier: GPL-2.0-or-later

# The yacer sync engine (https://github.com/allolive/yse): every audio mode Kodi plays
# goes through one ALSA device, hdmi:CARD=YSE,DEV=0, to the AML card.
#   - pcm_yse: the ALSA plugin Kodi opens (with no holder running it hands
#     Kodi the AML card's own PCM, as before);
#   - yse-holder: owns the AML card's PCMs, keeps the output running;
#   - yse-core: routing, bitstream handling, the landing and the clock trim.
# The source is yse's release tarball for the commit PKG_VERSION names (its
# 10-character short hash): the tree with the Rust core's crates vendored
# (yse's scripts/release-tarball.sh makes it; scripts/yse-source.sh in the
# yacer branch makes the same from a local checkout into the build's sources/
# before it is published); the Rust core is built with the build's own Rust
# (cargo:host, for the target triple the image is built for), offline.

PKG_NAME="yse"
PKG_VERSION="417154f642"
PKG_SHA256="6c1afdda7dfd3c4cb11e2b518401a0bc3f858ac8a2d48d37db75c1442ab016e3"
PKG_LICENSE="GPL-2.0-or-later"
PKG_SITE="https://github.com/allolive/yse"
PKG_URL="https://github.com/allolive/yse/releases/download/yse-${PKG_VERSION}/yse-${PKG_VERSION}.tar.xz"
PKG_DEPENDS_TARGET="toolchain alsa-lib cargo:host"
PKG_LONGDESC="yacer sync engine: one ALSA device for every audio mode, timed against the picture by the box's own drivers."
PKG_TOOLCHAIN="manual"

make_target() {
  make O=build CC="${CC}" CFLAGS="${CFLAGS}" ALSA_CFLAGS="" ALSA_LIBS="-lasound"
  # the Rust core with the build's own Rust, offline from the vendored crates
  # (cargo reads their config from where it runs: core)
  (cd core && cargo build --target ${TARGET_NAME} --release --offline --locked --bin yse-core)
}

makeinstall_target() {
  mkdir -p ${INSTALL}/usr/lib/alsa ${INSTALL}/usr/bin ${INSTALL}/usr/lib/yse ${INSTALL}/usr/share/alsa/cards ${INSTALL}/usr/etc/alsa/conf.d
  cp build/libasound_module_pcm_yse.so ${INSTALL}/usr/lib/alsa/
  cp build/yse-holder ${INSTALL}/usr/bin/
  cp ${PKG_BUILD}/.${TARGET_NAME}/target/${TARGET_NAME}/release/yse-core ${INSTALL}/usr/bin/
  cp ${PKG_DIR}/config/Dummy.conf ${INSTALL}/usr/share/alsa/cards/
  cp ${PKG_DIR}/config/50-yse.conf ${INSTALL}/usr/etc/alsa/conf.d/
  cp ${PKG_DIR}/scripts/yse-start ${PKG_DIR}/scripts/yse-kodi-devices ${INSTALL}/usr/lib/yse/
  chmod 0755 ${INSTALL}/usr/lib/yse/*
}

post_install() {
  enable_service yse-holder.service
  enable_service yse-core.service
  enable_service yse-kodi-devices.service
  enable_service yse-trim-setting.service
}
