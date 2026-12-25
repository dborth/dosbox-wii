#!/bin/sh
# Installs what the host tests need on Debian / Ubuntu (run as root, or with sudo)
set -e
apt-get update -qq
apt-get install -y -qq g++ make python3 pkg-config libfreetype-dev libpng-dev
