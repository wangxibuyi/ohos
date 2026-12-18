#!/bin/sh
# 长跑稳定性：顺序 600 进程 + 每 100 轮 4 并发 + meminfo 曲线
S=/data/soak_long.txt
: > $S
mem() { sed -n "/^$1:/p" /proc/meminfo; }
echo "== start $(date)" >> $S; mem MemFree >> $S; mem VmallocUsed >> $S; mem Slab >> $S
dmesg -c > /dev/null
bad=0; i=1
while [ $i -le 600 ]; do
  /data/gputest5 5 > /data/sl.log 2>&1
  sed -n '/bad=0/p' /data/sl.log | head -1 > /dev/null
  [ -n "$(sed -n '/bad=0/p' /data/sl.log | head -1)" ] || bad=$((bad+1))
  if [ $((i % 100)) -eq 0 ]; then
    echo "== $i: memfree=$(sed -n '/^MemFree:/p' /proc/meminfo )" >> $S
    for k in 1 2 3 4; do ( /data/gputest5 25 > /data/sl_c$k.log 2>&1 ) & done
    wait
    cb=0
    for k in 1 2 3 4; do [ -n "$(sed -n '/bad=0/p' /data/sl_c$k.log | head -1)" ] || cb=$((cb+1)); done
    echo "== $i: conc_bad=$cb" >> $S
  fi
  i=$((i+1))
done
echo "SEQ600 bad=$bad" >> $S
mem MemFree >> $S; mem VmallocUsed >> $S; mem Slab >> $S
dmesg > /data/sl_dmesg.txt
sed -i '/m2c2:/d' /data/sl_dmesg.txt
W=$(sed -n '/WARNING: CPU/p' /data/sl_dmesg.txt | wc -l | sed 's/ //g')
O=$(sed -n '/Unable to handle\|Oops\|kernel panic\|SError/p' /data/sl_dmesg.txt | wc -l | sed 's/ //g')
echo "WARN=$W OOPS=$O" >> $S
echo "== end $(date)" >> $S
echo "SOAK_DONE"
