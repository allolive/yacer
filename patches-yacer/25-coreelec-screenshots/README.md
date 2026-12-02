# Screenshots with the video

A screenshot taken while a film plays shows the GUI over black: the Amlogic
video layer is not in the framebuffer.

Kodi patch 01 reads the video layer from the capture driver and puts the GUI
over it, so a menu or the OSD can be checked on a picture.
