#!/system/bin/sh
# D042: autostart the user-space desktop (drawn into the ABL splash framebuffer).
# Started at boot by /system/etc/init/ohos_desk.cfg (start-mode: boot, uid root).

LOG=/data/desk.log

echo "ohos_desk start uptime=$(cut -d' ' -f1 /proc/uptime)" >> "$LOG"

# wait for the framebuffer (driver is built into the kernel)
i=0
while [ ! -c /dev/fb0 ]; do
    sleep 1
    i=$((i + 1))
    [ $i -gt 30 ] && exit 0
done

# freeze the kernel console panel and detach fbcon so nothing overwrites our frame
echo 1 > /proc/d017fb_pause 2>/dev/null
if [ -e /sys/class/vtconsole/vtcon1/bind ]; then
    echo 0 > /sys/class/vtconsole/vtcon1/bind 2>/dev/null
fi
sleep 1

# keep it alive: if the process dies, bring it back
while true; do
    /system/bin/desk >> "$LOG" 2>&1
    echo "desk exited rc=$? uptime=$(cut -d' ' -f1 /proc/uptime)" >> "$LOG"
    sleep 3
done
