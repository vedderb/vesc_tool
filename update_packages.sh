#!/bin/bash
# Gets the published VESC Packages. When vesc_pkg_all.rcc exists qmake builds it into VESC Tool. It is not in git. Needs curl.
set -e
cd "$(dirname "$0")"
# With the date from the server, as VESC Tool uses the newest of this one and the downloaded one
curl -fsSLR https://vesc-project.com/vesc_pkg/vesc_pkg_all.rcc -o vesc_pkg_all.rcc.tmp
mv vesc_pkg_all.rcc.tmp vesc_pkg_all.rcc
echo "vesc_pkg_all.rcc is from $(date -r vesc_pkg_all.rcc '+%Y-%m-%d %H:%M')"
