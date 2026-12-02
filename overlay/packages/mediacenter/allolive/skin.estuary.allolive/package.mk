# SPDX-License-Identifier: GPL-2.0-or-later

PKG_NAME="skin.estuary.allolive"
PKG_VERSION="4.1.0_237"
PKG_SHA256="0bb82bf4e895d7e1c8251e22e729f11e930be54006b6ac567862034c05521c97"
PKG_LICENSE="GPL-2.0-only AND CC-BY-SA-4.0"
PKG_SITE="https://github.com/allolive/kodi_addons"
PKG_URL="https://github.com/allolive/kodi_addons/releases/download/ce22/${PKG_NAME}-${PKG_VERSION}/${PKG_NAME}-${PKG_VERSION}.zip"
PKG_SOURCE_DIR="${PKG_NAME}"
PKG_DEPENDS_TARGET="toolchain"
PKG_LONGDESC="Estuary as these builds ship it, the skin a new profile starts on."
PKG_TOOLCHAIN="manual"

# the add-on as the allolive repository publishes it; a newer one from there
# installs into the user's add-ons and takes over
makeinstall_target() {
  mkdir -p ${INSTALL}/usr/share/kodi/addons
  cp -a ${PKG_BUILD} ${INSTALL}/usr/share/kodi/addons/${PKG_NAME}
}

post_makeinstall_target() {
  # a box coming from stock CoreELEC moves to this skin once
  mkdir -p ${INSTALL}/usr/lib/kodi ${INSTALL}/usr/lib/systemd/system/kodi.service.d
  cp ${PKG_DIR}/scripts/yacer-skin ${INSTALL}/usr/lib/kodi
  cp ${PKG_DIR}/system.d/kodi.service.d/yacer-skin.conf ${INSTALL}/usr/lib/systemd/system/kodi.service.d
}
