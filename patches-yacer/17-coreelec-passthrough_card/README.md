# Bitstreams for another card

Two Kodi changes the sync engine's device (YSE) relies on, a card other than
the AML one: the passthrough device the user chose keeps a stream it can play
instead of being passed over for the AML card (01), and a card other than the
AML one takes every format it offers (02). Virtual Sound itself no longer
goes through Kodi: the renderer reads Kodi's stream from the engine and the
engine routes its output, so the ALSA loopback, its kernel patches and the
renderer's own package are gone.
