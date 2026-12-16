# U30 Pro 低电量关机（2026-12-17）

U30 Pro 启用公共的 `unisoc-battery`。F50 Pro 没有电池，不启用。
判断规则和原厂依据见 [低电量原厂对照](LOW-BATTERY-STOCK-20261018.zh-CN.md)，这里只写 Pro 的差异。

**以下是源码核对和离线测试，没有在 U30 Pro 上运行过。**

## 改之前

Pro 镜像带着 `unisoc-battery` 的文件，但打包脚本没有启用它，服务、hotplug 入口和适配也都只认 `u30air`。
Pro 内核没有 charger-manager，充电和电量计驱动没有关机调用，温控只在 SoC 115 °C 时关机。
所以电量耗尽时系统会一直运行到硬件断电。

`native/` 里的 `u30pro-safety` 仍不进镜像：它的 3%、3.35 V 和温度阈值是自定的，另开轮询，
并且用 `charge_behaviour` 暂停和恢复充电，会和 `mu300-charge` 抢同一个开关。

## Pro 的适配

| 项目 | 做法 |
| --- | --- |
| 机型 | 平台标记 `u30pro` 且 `/etc/mu300/model` 为 `u30pro`；F50 Pro 平台标记相同，靠产品名排除 |
| 临界状态 | 不用驱动的 `capacity_level`：`u30pro-ump965x-fgu.c` 在低于 5% 时就报 Critical，不看是否在充电，不是原厂 HAL 的关机决定。改用 Android 对没有该状态的电池的规则：0% 且不在充电 |
| 充电状态 | 电量计没有 `status`，读 `u30pro-charger-master` |
| 接着外部电源 | 充电芯片有输入，或 Type-C 受电端接着时，只认“充电中”，其他状态按“未定”处理，等下一次事件。开始充电的瞬间会报“已满”，PD 硬复位时输入会丢失约 2 秒，用户暂停充电时报“未充电”，都不等于拔线。电源太弱、电压撑不住时仍由欠压规则关机 |
| 持续欠压 | 门槛电压取自本机原厂设备树的 `cm-shutdown-voltage`，其余沿用公共规则（+120 mV、5 次、800 ms、低于 3.40 V 才复查）。设备树里没有该值时写一条日志，只保留 0% 规则，不自定电压。这条规则和 U30 Air 一样不看是否在充电 |
| 事件来源 | 电量计不发电量或电压变化的内核事件。`u30pro-battlog` 本来就每 10 秒读一次，读数时顺带发 `unisoc.battery`；在写记录之前发，磁盘写满也不影响。没有新增轮询，没有改内核 |

关机仍是正常的 `/sbin/poweroff`。

## 还没有证实的

- Pro 原厂设备树里 `cm-shutdown-voltage` 的实际值。
- Pro 原厂的欠压参数和 CRITICAL 条件。+120 mV、5 次、800 ms、3.40 V 来自 U30 Air 的原厂模块。
- 电量计的 0% 只是从开机时估计的起点累计出来的，没有用电压校正，可能来得偏早。U30 Air 的驱动在停在 0% 之前会核对电压。
- 真实放电到关机、低电量时带充电器开机、PD 硬复位时的行为。

## 有实机时要看的

1. `ls /etc/rc.d | grep unisoc-battery`，`logread | grep battery-guard`：服务在运行，没有“no cm-shutdown-voltage”。
2. `hexdump -C /sys/firmware/devicetree/base/charger-manager/cm-shutdown-voltage`：记录实际值。
3. 先试低电量插着充电器开机：不应关机。0% 附近充电时重新协商 PD、暂停充电后仍接着电源，也不应关机。
4. 拔掉充电器放电到 0%：日志出现 `requesting orderly poweroff`，设备关机并保持关机。记下关机时的 `voltage_now` 和 `voltage_ocv`，
   如果明显高于 3.4 V，说明 0% 来早了。
