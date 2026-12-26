# Ammonite #41: detect a live boot without importing or changing any pool.
_ammonite_live_boot() {
    _ammonite_cl=
    for _ammonite_f in /etc/cmdline /etc/cmdline.d/*.conf /proc/cmdline; do
        if [ -r "$_ammonite_f" ]; then
            while IFS= read -r _ammonite_line || [ -n "$_ammonite_line" ]; do
                _ammonite_cl="$_ammonite_cl $_ammonite_line"
            done < "$_ammonite_f"
        fi
    done
    for _ammonite_arg in $_ammonite_cl; do
        case "$_ammonite_arg" in
            root=live|root=live:*|root=liveiso:*|rd.live.image|rd.live.image=1|rd.live.image=yes|rd.live.image=true|rd.live.image=on|boot=casper|boot=live) return 0 ;;
        esac
    done
    return 1
}
