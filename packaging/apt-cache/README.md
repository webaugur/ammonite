# Ammonite LAN APT cache

## Server

Install on the one machine that should cache packages:

    sudo apt update && sudo apt install ammonite-apt-cache ammonite-apt-proxy

ammonite-apt-cache installs apt-cacher-ng (port 3142). Upstream
apt-cacher-ng already ships /etc/avahi/services/apt-cacher-ng.service,
which advertises _apt_proxy._tcp (and _apt-proxy._tcp) on port 3142, so
this package does not ship its own copy (0.1.0-1 did, and dpkg refused to
unpack it over the upstream file). /etc/apt-cacher-ng/zz_ammonite.conf
allows HTTPS passthrough. Reinstalling apt-cacher-ng recreates the
discovery service.

## Clients

ammonite-desktop and ammonite-live-config depend on ammonite-apt-proxy.
APT runs /usr/lib/ammonite-apt-proxy/detect for HTTP downloads:

1. Use 127.0.0.1:3142 if a cache is listening locally.
2. If the host has an active RFC 1918 IPv4 address, browse for
   _apt_proxy._tcp for at most 2 seconds.
3. Use the first reachable advertised address in 10.0.0.0/8,
   172.16.0.0/12 or 192.168.0.0/16.
4. Otherwise return DIRECT.

HTTPS repositories, such as the Ammonite repository on GitHub Pages, are
downloaded directly.

Check discovery:

    avahi-browse -rt _apt_proxy._tcp
    /usr/lib/ammonite-apt-proxy/detect

## Build and test

    packaging/build-ammonite-apt-cache.sh
    python3 packaging/apt-proxy/test-detect.py

## Ubuntu multiverse

ammonite-apt-proxy 0.1.1-1 also ships /etc/apt/sources.list.d/ammonite-multiverse.sources.
ammonite-desktop 0.4.28-1 depends on midisport-firmware from Ubuntu multiverse.
Existing systems whose Ubuntu sources only enable main and universe must upgrade
ammonite-apt-proxy first, then refresh APT and upgrade ammonite-desktop:

    sudo apt update && sudo apt install ammonite-apt-proxy && sudo apt update && sudo apt install ammonite-desktop
