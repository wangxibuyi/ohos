#!/system/bin/sh
# safesplash v27: v22 + 开发板方案开关（stock/llvmpipe 可切，默认 stock）；v22=RS 绑大核+停后台；v21=引导优化+延迟 SystemUI+导航栏自检+看护
for P in /sys/devices/system/cpu/cpufreq/policy*; do
  [ -f "$P/scaling_governor" ] || continue
  echo performance > "$P/scaling_governor" 2>/dev/null
  MAXF=$(cat "$P/cpuinfo_max_freq" 2>/dev/null)
  [ -n "$MAXF" ] && echo "$MAXF" > "$P/scaling_min_freq" 2>/dev/null
done
param set rosen.uni.partialrender.enabled 0 2>/dev/null
param set persist.sys.graphic.solidLayer.Enabled 1 2>/dev/null
param set persist.rosen.parallelcomposition.enabled 1 2>/dev/null
param set rosen.ui.first.enabled 0 2>/dev/null
LOG_DEV=/dev/kmsg
log(){ echo "safesplash27: $*" > $LOG_DEV 2>/dev/null; }
istrue(){ case "$1" in true*) return 0;; esac; return 1; }
ZERO=5bd572786f925ee65aac391c841bd8c7

# v27: ---- 开发板方案开关（默认 stock，零改动；开关文件在 /data）----
# /data/ohosd_llvmpipe 存在 → 2D/GLES 实现切换到 /vendor/payload 下的 llvmpipe 版 swrast + libLLVM-15
#                            （llvmpipe 已修 Mesa build_id 崩溃；实测 UI 帧率无提升，仅作开发板能力验证）
# /data/ohosd_engine   存在 → 同时尝试切渲染引擎后端参数（未验证，实验用）
# 无开关文件 → stock：/system/lib64/dri/swrast_dri.so 恢复为 payload 里的 softpipe 实体文件，
#                     并删除 /system/lib64/libLLVM-15.so，保证回到与发布镜像一致的软渲染路径。
PAY=/vendor/payload
DEVDIR=/system/lib64/dri
ohosd_board(){
  if [ ! -f /system/etc/init/graphic.cfg ]; then log "ohosd off reason=no_graphic_cfg"; return 1; fi
  if [ -e /data/ohosd_llvmpipe ] && [ -f $PAY/dri/swrast_dri.so ] && [ -f $PAY/libLLVM-15.so ]; then
    mount -o remount,rw / 2>/dev/null
    if [ ! -f $PAY/dri/softpipe_dri.so ] && [ -f $DEVDIR/swrast_dri.so ]; then
      cp -f $DEVDIR/swrast_dri.so $PAY/dri/softpipe_dri.so 2>/dev/null
    fi
    ln -sf $PAY/dri/swrast_dri.so $DEVDIR/swrast_dri.so 2>/dev/null
    ln -sf $PAY/libLLVM-15.so /system/lib64/libLLVM-15.so 2>/dev/null
    if [ -e /data/ohosd_engine ]; then
      param set persist.rosen.backend.gl.enable false 2>/dev/null
      param set persist.rosen.backend.engine.enable true 2>/dev/null
      log "ohosd mode=llvmpipe engine=1"
    else
      param set persist.rosen.backend.gl.enable true 2>/dev/null
      param set persist.rosen.backend.engine.enable false 2>/dev/null
      log "ohosd mode=llvmpipe engine=0"
    fi
    return 0
  fi
  if [ -L $DEVDIR/swrast_dri.so ] || [ -L /system/lib64/libLLVM-15.so ]; then
    mount -o remount,rw / 2>/dev/null
    if [ -f $PAY/dri/softpipe_dri.so ]; then
      rm -f $DEVDIR/swrast_dri.so 2>/dev/null
      cp -f $PAY/dri/softpipe_dri.so $DEVDIR/swrast_dri.so 2>/dev/null
      chmod 755 $DEVDIR/swrast_dri.so 2>/dev/null
    fi
    rm -f /system/lib64/libLLVM-15.so 2>/dev/null
    log "ohosd mode=stock restored=$(md5sum $DEVDIR/swrast_dri.so 2>/dev/null | cut -d' ' -f1)"
  else
    log "ohosd mode=stock clean"
  fi
  return 0
}
ohosd_board
[ -e /dev/fb0 ] || mknod /dev/fb0 c 29 0 2>/dev/null
# v16: param_watcher 若在 samgr 就绪前启动，SA:3901 注册失败 → 所有 ArkUI 应用卡在
#      UIContentImpl::Initialize→WatchParameter→GetSystemAbility，表现为启动白屏/不显示。
#      系统起来后重启一次该服务（init 自动拉起），即可成功 Publish SA:3901。
paramfix(){
  i=0; P=""
  while [ $i -lt 20 ]; do P=$(pidof param_watcher); [ -n "$P" ] && break; sleep 1; i=$((i+1)); done
  if [ -z "$P" ]; then log "paramfix no_param_watcher_uptime=$(cut -d' ' -f1 /proc/uptime)"; return 1; fi
  sleep 2
  kill -9 $P 2>/dev/null
  i=0
  while [ $i -lt 10 ]; do
    P=$(pidof param_watcher)
    if [ -n "$P" ] && hilog -x 2>/dev/null | sed -n "/Publish SA:3901 result:0/p" | tail -1 | grep -q "result:0"; then
      log "paramfix ok pid=$P uptime=$(cut -d' ' -f1 /proc/uptime)"; return 0
    fi
    sleep 1; i=$((i+1))
  done
  log "paramfix NOT_CONFIRMED uptime=$(cut -d' ' -f1 /proc/uptime)"; return 1
}
# v17: softbus_server 启动早期会卡在 "server not init" 半初始化状态（wifi SA:1120 缺位拖垮
#      LnnInit 的启动时序），SA:4700 的 stub 一直拒绝请求 → device_manager GetLocalDeviceInfo
#      失败 → distributeddata SA:1301 的 OnStart 无限重试 → RDB/DataShare/settingsdata 全链
#      不可用 → SystemUI 导航栏 NavigationBarViewModel initHelper 报 15700010、不显示。
#      实测：系统起来后重启一次 softbus_server 即恢复（SA:1301 随即发布、设置库正常开库）。

softbusfix(){
  B=""; i=0
  while [ $i -lt 20 ]; do B=$(pidof softbus_server); [ -n "$B" ] && break; sleep 1; i=$((i+1)); done
  if [ -z "$B" ]; then log "softbusfix no_softbus_uptime=$(cut -d' ' -f1 /proc/uptime)"; return 1; fi
  sleep 1
  kill -9 $B 2>/dev/null
  i=0
  while [ $i -lt 20 ]; do
    N=$(pidof softbus_server)
    if [ -n "$N" ] && [ "$N" != "$B" ]; then break; fi
    sleep 1; i=$((i+1))
  done
  sleep 3
  log "softbusfix old=$B new=$(pidof softbus_server) uptime=$(cut -d' ' -f1 /proc/uptime)"

  return 0
}
start_launcher(){ i=0; L=""; while [ $i -lt 30 ]; do aa start -b com.ohos.launcher -a com.ohos.launcher.MainAbility >/dev/null 2>&1; sleep 2; L=$(pidof com.ohos.launcher); [ -n "$L" ] && break; i=$((i+1)); done; echo "$L"; }
kill_ba(){ i=0; while [ $i -lt 3 ]; do BA=$(pidof bootanimation); if [ -n "$BA" ]; then kill -9 $BA 2>/dev/null; sleep 1; else return 0; fi; i=$((i+1)); done; return 0; }
stable_frame(){ H1=""; i=0; while [ $i -lt 15 ]; do H=$(dd if=/dev/fb0 bs=4320 skip=1170 count=1 2>/dev/null | md5sum | cut -d' ' -f1); U=$(cut -d' ' -f1 /proc/uptime); if [ "$H" != "$ZERO" ]; then if [ "$H" = "$H1" ]; then log "frame uptime=$U"; return 0; fi; H1=$H; else H1=""; fi; sleep 2; i=$((i+1)); done; return 1; }
start_systemui(){
  aa start -b com.ohos.systemui -a com.ohos.systemui.ServiceExtAbility >/dev/null 2>&1
  sleep 2
  aa start -b com.ohos.systemui -a com.ohos.systemui.navigationbar.ServiceExtAbility >/dev/null 2>&1
  i=0
  while [ $i -lt 8 ]; do
    sleep 2
    hilog -x > /data/.safesplash_nav.txt 2>/dev/null
    sed -n "/initHelper, helper:/p" /data/.safesplash_nav.txt > /data/.safesplash_nav2.txt 2>/dev/null
    if [ -s /data/.safesplash_nav2.txt ]; then
      log "nav ok pid=$(pidof com.ohos.systemui) uptime=$(cut -d' ' -f1 /proc/uptime)"
      rm -f /data/.safesplash_nav.txt /data/.safesplash_nav2.txt
      return 0
    fi
    aa start -b com.ohos.systemui -a com.ohos.systemui.ServiceExtAbility >/dev/null 2>&1
    aa start -b com.ohos.systemui -a com.ohos.systemui.navigationbar.ServiceExtAbility >/dev/null 2>&1
    i=$((i+1))
  done
  log "nav NOT_CONFIRMED uptime=$(cut -d' ' -f1 /proc/uptime)"
  rm -f /data/.safesplash_nav.txt /data/.safesplash_nav2.txt
  return 1
}
i=0; while [ $i -lt 40 ]; do pidof render_service >/dev/null 2>&1 && break; sleep 1; i=$((i+1)); done
log "fb_setup uptime=$(cut -d' ' -f1 /proc/uptime)"
i=0; while [ $i -lt 40 ]; do istrue "$(param get bootevent.renderservice.ready)" && break; sleep 1; i=$((i+1)); done
log "rs_ready i=$i uptime=$(cut -d' ' -f1 /proc/uptime)"
paramfix
softbusfix
echo 1 > /proc/d017fb_quiet 2>/dev/null
echo 1 > /proc/d017fb_pause 2>/dev/null
kill -9 $(pidof render_service) 2>/dev/null
sleep 2
L=$(start_launcher); log "launcher=$L uptime=$(cut -d' ' -f1 /proc/uptime)"
kill_ba; log "ba_killed uptime=$(cut -d' ' -f1 /proc/uptime)"
if stable_frame; then log "attempt=1 uptime=$(cut -d' ' -f1 /proc/uptime)"; else
  log "retry rs restart uptime=$(cut -d' ' -f1 /proc/uptime)"
  kill -9 $(pidof render_service) 2>/dev/null
  sleep 3
  L=$(start_launcher); log "retry launcher=$L uptime=$(cut -d' ' -f1 /proc/uptime)"
  kill_ba
  if stable_frame; then log "attempt=2 uptime=$(cut -d' ' -f1 /proc/uptime)"; else log "no_frame uptime=$(cut -d' ' -f1 /proc/uptime)"; fi
fi
# v18/v19: 早启动（~33s）时导航栏窗口虽创建成功，但会被随后完成的 launcher 全屏窗口树
#     覆盖（日志层面与手动重启完全相同，仅可见性不同）。改为等桌面稳定
#     （bootevent.launcher.ready=true 且 uptime>=50s）后再启动，并常驻看护。
i=0; LR=""
while [ $i -lt 40 ]; do
  LR=$(param get bootevent.launcher.ready 2>/dev/null)
  UP=$(cut -d' ' -f1 /proc/uptime); UPN=${UP%%.*}
  if istrue "$LR" && [ "${UPN:-0}" -ge 50 ] 2>/dev/null; then break; fi
  sleep 2; i=$((i+1))
done
sleep 5
log "sysui_delay launcher_ready=$LR uptime=$(cut -d' ' -f1 /proc/uptime)"
start_systemui
# v21: 开机后导航栏时有时无。真因排查结论：只拉起 SystemUI 主进程不够，必须显式 start
#      navigationbar 扩展；且 kill 后 appspawn 重建期间立刻 aa start 可能被丢弃。
#      做法：启动 → 读 /dev/fb0 y=2286 一行像素指纹自检 → 不达标就 kill 后重试（≤3 次）。
NAVROW=9ca17271ac2c93de3b935a8586cf76f9   # 导航栏可见时 y=2286 行的 md5
NAVROW_NO=67f65f258668428b1ad4da209c67e785 # 无导航栏时该行 md5
navpix(){
  H=$(head -c 9879840 /dev/fb0 2>/dev/null | tail -c 4320 2>/dev/null | md5sum 2>/dev/null | cut -d' ' -f1)
  [ "$H" = "$NAVROW" ]
}
start_ext(){
  aa start -b com.ohos.systemui -a com.ohos.systemui.ServiceExtAbility >/dev/null 2>&1
  aa start -b com.ohos.systemui -a com.ohos.systemui.navigationbar.ServiceExtAbility >/dev/null 2>&1
}
navboot(){
  t=1
  while [ $t -le 3 ]; do
    P=$(pidof com.ohos.systemui)
    if [ -n "$P" ]; then kill -9 $P 2>/dev/null; fi
    while pidof com.ohos.systemui >/dev/null 2>&1; do sleep 1; done
    sleep 4
    start_ext
    sleep 10
    if navpix; then
      log "navpix ok try=$t pid=$(pidof com.ohos.systemui) uptime=$(cut -d' ' -f1 /proc/uptime)"
      return 0
    fi
    log "navpix retry try=$t row=$(head -c 9879840 /dev/fb0 2>/dev/null | tail -c 4320 2>/dev/null | md5sum | cut -d' ' -f1) uptime=$(cut -d' ' -f1 /proc/uptime)"
    t=$((t+1))
  done
  log "navpix FAIL uptime=$(cut -d' ' -f1 /proc/uptime)"
  return 1
}
log "sysui_delay launcher_ready=$LR uptime=$(cut -d' ' -f1 /proc/uptime)"
navboot

navok=$?
log "sysui_final navok=$navok pid=$(pidof com.ohos.systemui) uptime=$(cut -d' ' -f1 /proc/uptime)"
# v22: 轻量性能调优（用户反馈「太卡」）——RS 绑 A76 大核 + 停用无硬件/无用后台服务
tune_perf(){
  i=0; RS=""
  while [ $i -lt 20 ]; do
    RS=$(pidof render_service)
    [ -n "$RS" ] && break
    sleep 1; i=$((i+1))
  done
  if [ -n "$RS" ]; then
    taskset -a -p c0 $RS >/dev/null 2>&1

    log "perf_pin rs=$RS uptime=$(cut -d' ' -f1 /proc/uptime)"
  else
    log "perf_pin rs_missing uptime=$(cut -d' ' -f1 /proc/uptime)"
  fi
  for svc in softbus_server netmanager bluetooth_server wifinative; do
    begetctl stop_service $svc >/dev/null 2>&1
  done
  log "perf_nosvc uptime=$(cut -d' ' -f1 /proc/uptime)"
}

# a291: storage/account 自愈（boot 时 accountmgr 收不到 SA 5003 / storage_daemon 未发布 SA，user 100 未激活 → /storage/cloud 未挂载）
storage_fix(){
  if [ -d /storage/cloud/100 ] && [ -d /storage/media/100/local ]; then return 0; fi
  log "storage_fix restart uptime=$(cut -d' ' -f1 /proc/uptime)"
  kill -9 $(pidof accountmgr) $(pidof storage_manager) $(pidof storage_daemon) 2>/dev/null
  sleep 8
  if [ -d /storage/cloud/100 ] && [ -d /storage/media/100/local ]; then
    log "storage_fix ok uptime=$(cut -d' ' -f1 /proc/uptime)"
  else
    log "storage_fix failed uptime=$(cut -d' ' -f1 /proc/uptime)"
  fi
}
storage_fix
tune_perf
log "done uptime=$(cut -d' ' -f1 /proc/uptime)"
W=0
while true; do
  sleep 20
  if [ -z "$(pidof com.ohos.systemui)" ]; then
    W=$((W+1))
    log "watch_restart n=$W uptime=$(cut -d' ' -f1 /proc/uptime)"
    navboot
  fi
  storage_fix
done
