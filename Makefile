# ------------------------------------------------------------
# Makefile CEdev — SUBWAYS (Subway Surfer pour TI-83 Premium CE)
# ------------------------------------------------------------

NAME = SUBWAYS
ICON = src/gfx/icon.png
DESCRIPTION = "Subway Surfer CE - Endless Runner"
COMPRESSED = YES
ARCHIVED = NO

CFLAGS = -Wall -Wextra -Oz
CXXFLAGS = -Wall -Wextra -Oz

include $(shell cedev-config --makefile)
