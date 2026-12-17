#!/bin/sh
#  Copyright (C) 2026  Baptiste Mazin (https://github.com/Etsitpab)
#
#  This program is free software; you can redistribute it and/or modify
#  it under the terms of the GNU General Public License as published by
#  the Free Software Foundation; either version 2 of the License, or
#  (at your option) any later version.
#
#  This program is distributed in the hope that it will be useful,
#  but WITHOUT ANY WARRANTY; without even the implied warranty of
#  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
#  GNU General Public License for more details.
#
#  You should have received a copy of the GNU General Public License along
#  with this program; if not, write to the Free Software Foundation, Inc.,
#  51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.

set -e
dir=$(cd "$(dirname "$0")" && pwd)
glslcompiler=${GLSLCOMPILER:?set GLSLCOMPILER to a CafeGLSL build with cafeglsl-no-sb.patch applied: the stock optimizer mis-encodes these shaders}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

header='/*\n *  Copyright (C) 2026  Baptiste Mazin (https://github.com/Etsitpab)\n *\n *  Generated from hardware/voodoo_shaders by voodoo_shaders/build.sh.\n *\n *  This program is free software; you can redistribute it and/or modify\n *  it under the terms of the GNU General Public License as published by\n *  the Free Software Foundation; either version 2 of the License, or\n *  (at your option) any later version.\n *\n *  This program is distributed in the hope that it will be useful,\n *  but WITHOUT ANY WARRANTY; without even the implied warranty of\n *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the\n *  GNU General Public License for more details.\n *\n *  You should have received a copy of the GNU General Public License along\n *  with this program; if not, write to the Free Software Foundation, Inc.,\n *  51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.\n */\n\n'

build() {
	"$glslcompiler" -vs "$dir/$2" -ps "$dir/$3" -o "$tmp/$1.gsh"
	{ printf '%b' "$header"; (cd "$tmp" && xxd -i "$1.gsh"); } |
		sed -e 's/^unsigned char/static const unsigned char/' \
		    -e 's/^unsigned int/static const unsigned int/' > "$dir/../$1_gsh.inc"
}

build voodoo_uber voodoo_uber.vs voodoo_uber.ps
build voodoo_blit voodoo_blit.vs voodoo_blit.ps
build voodoo_lfbcs voodoo_blit.vs voodoo_lfbcs.ps
