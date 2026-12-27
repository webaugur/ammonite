# Ammonite LAN APT cache

## Server

Install on the one machine that should cache packages:

    sudo apt update && sudo apt install ammonite-apt-cache ammonite-apt-proxy

ammonite-apt-cache installs apt-cacher-ng (port 3142) and advertises
_apt_proxy._tcp through /etc/avahi/services/apt-cacher-ng.service.
/etc/apt-cacher-ng/zz_ammonite.conf allows HTTPS passthrough. Reinstalling
this package recreates the discovery service.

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
