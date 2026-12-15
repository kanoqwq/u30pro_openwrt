/* Language of the screen UI: English (the default) or Chinese.
 *
 * The UI keeps its Chinese source strings as message identities: toasts, state and the feeder's labels stay Chinese inside the program,
 * and the text layer (gfx.h gx_text, gx_text_w, gx_fit, gx_has_all) shows the English line of a string that matches a key of the table
 * below exactly.  Text that is composed from a format (numbers, names) goes through TR() where it is formatted, with the same conversions
 * in the same order in both languages.  Anything without a line here (SMS, SSIDs, operator names the network sends, plugin output) is
 * drawn as it is.
 *
 * The language is shared with the web interface: it is LuCI's luci.main.lang (bus.h).  zh, zh_cn, zh_Hans, ... select Chinese; any other
 * value (en, auto, tr, unset) shows English.  Choosing a language on the screen writes "en" or "zh_cn" there, so the web interface follows,
 * and a change made in the web interface reaches the screen through the procd reload trigger of /etc/init.d/u30pro-panel. */
#ifndef U30PRO_UI_I18N_H
#define U30PRO_UI_I18N_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { LANG_EN, LANG_ZH, NLANG };
static int ui_lang = LANG_EN;
/* each name in its own language, so that it can be found whatever the screen shows */
static const char *const LANG_NAMES[NLANG] = { "English", "中文" };
/* the value written to luci.main.lang */
static const char *const LANG_CODES[NLANG] = { "en", "zh_cn" };

static int lang_from_code(const char *v)
{
	return v && (v[0] == 'z' || v[0] == 'Z') && (v[1] == 'h' || v[1] == 'H') ? LANG_ZH : LANG_EN;
}

typedef struct { const char *zh, *en; } TrPair;

/* Keep the English short: the window is a 216 px circle (pages.h).  Formats keep their conversions and order. */
static const TrPair tr_table[] = {
	/* pages, function menu, second-level pages */
	{ "主页", "Home" }, { "信号", "Signal" }, { "流量", "Data usage" }, { "功能", "Menu" },
	{ "电源", "Power" }, { "电池记录", "Battery log" }, { "系统", "System" }, { "显示", "Display" }, { "关于", "About" },
	{ "锁屏", "Screen lock" }, { "切换上网卡", "Data SIM" }, { "认证信息", "Certificates" }, { "小游戏", "Games" },
	{ "语言", "Language" }, { "短信", "Messages" }, { "数据", "Data" }, { "重新拨号", "Redial" },
	/* SIM cards (also the feeder's traffic label and the incoming call label) */
	{ "内置卡1", "Built-in 1" }, { "内置卡2", "Built-in 2" }, { "内置卡3", "Built-in 3" }, { "外置卡", "External" },
	{ "外置卡1", "External 1" }, { "外置卡2", "External 2" },
	{ "中国移动", "China Mobile" }, { "中国联通", "China Unicom" }, { "中国电信", "China Telecom" }, { "中国广电", "China Broadnet" },
	/* settings values */
	{ "30秒", "30 s" }, { "1分钟", "1 min" }, { "2分钟", "2 min" }, { "5分钟", "5 min" }, { "常亮", "Always" },
	{ "单击", "Tap" }, { "双击", "Double" }, { "关闭", "Off" },
	{ "切换 Wi-Fi", "Toggle Wi-Fi" }, { "刷新状态", "Refresh status" }, { "切换 Wi-Fi 频段", "Switch Wi-Fi band" },
	{ "切换 NFC", "Toggle NFC" }, { "自定义指令", "Custom command" },
	{ "5 分钟", "5 min" }, { "10 分钟", "10 min" }, { "30 分钟", "30 min" }, { "1 小时", "1 hour" }, { "2 小时", "2 hours" },
	{ "不休眠", "Never" },
	{ "海洋", "Ocean" }, { "极光", "Aurora" }, { "日落", "Sunset" }, { "紫罗兰", "Violet" },
	{ "夜蓝", "Navy" }, { "石墨", "Graphite" }, { "白雾", "Mist" }, { "主题色", "Accent" },
	{ "锁屏和主页", "Lock+home" }, { "全部界面", "All" }, { "自定义", "Custom" },
	{ "周日", "Sun" }, { "周一", "Mon" }, { "周二", "Tue" }, { "周三", "Wed" }, { "周四", "Thu" }, { "周五", "Fri" }, { "周六", "Sat" },
	/* charge-only screen */
	{ "正在读取电池", "Reading battery" }, { "正在读取状态", "Reading status" }, { "已充满", "Fully charged" },
	{ "正在充电", "Charging" }, { "充电已暂停", "Charging paused" }, { "长按电源键开机", "Hold power to start" },
	/* home */
	{ "已连接", "Connected" }, { "无SIM卡", "No SIM" }, { "正在识别SIM卡", "Detecting SIM" }, { "SIM卡已锁定", "SIM locked" },
	{ "无线电已关", "Radio off" }, { "数据已关闭", "Data off" }, { "基带无应答", "Modem silent" }, { "无数据", "No data" },
	{ "启动中", "Starting" }, { "拨号中…", "Dialing…" }, { "已运行 · 等待授时", "Uptime · no clock" },
	/* signal */
	{ "NR 空闲", "NR idle" }, { "频段", "Band" }, { "频点", "ARFCN" }, { "频宽", "BW" },
	/* data usage */
	{ "流量统计暂不可用", "Usage unavailable" }, { "请稍后重试", "Try again later" }, { "今日用量", "Today" },
	{ "套餐剩余", "Remaining" }, { "不限量", "Unlimited" }, { "已用 %s", "Used %s" }, { "已用 %s / %s %s", "Used %s / %s %s" },
	{ "套餐 %s", "Plan %s" }, { "未设置套餐额度", "No plan quota set" }, { "本周期剩余", "Left this cycle" },
	{ "本周期已用", "Used this cycle" }, { "上滑查看明细", "Swipe up" }, { "本月用量", "This month" },
	{ "下次重置", "Next reset" }, { "网卡累计下行", "Total down" }, { "网卡累计上行", "Total up" },
	{ "流量提醒", "Usage alert" }, { "今日", "today" }, { "本周期", "this cycle" },
	{ "已达断网线，上网已暂停", "Cutoff hit, data paused" }, { "已达断网线，正在暂停上网", "Cutoff hit, pausing data" },
	{ "已达提醒值，请留意用量", "Alert level reached" }, { "好的", "OK" },
	{ "SIM %d 已锁定", "SIM %d locked" }, { "请前往网页后台", "Open the web admin," }, { "SIM 卡管理", "SIM management," },
	{ "解锁 PIN / PUK 后使用", "unlock with PIN / PUK" },
	/* Wi-Fi */
	{ "Wi-Fi 休眠", "Wi-Fi sleep" }, { "已选", "Selected" }, { "热点已休眠", "Hotspot asleep" }, { "点按显示二维码", "Tap for QR code" },
	{ "热点未开启", "Hotspot is off" }, { "尚无热点配置", "No hotspot set up" }, { "热点", "Hotspot" }, { "自动休眠", "Auto sleep" },
	{ "%s%sCH%d · %d 台设备", "%s%sCH%d · %d clients" }, { "%d 台设备", "%d clients" }, { "未知设备", "Unknown" },
	{ "中继", "Relay" }, { "Wi-Fi 中继", "Wi-Fi relay" }, { "尚未设置上级网络", "No upstream network" },
	{ "请在网页中设置中继网络", "Set it up in the web UI" }, { "正在连接", "Connecting" }, { "上级网络", "Upstream" },
	/* power */
	{ " · 约%d时%02d分充满", " · full in %d:%02d" }, { " · 可用约%d时%02d分", " · %d:%02d left" },
	{ "温度过高 · 已暂停充电", "Too hot · paused" }, { "无电池数据", "No battery data" },
	{ "直供电 · 电池不充电", "Bypass · not charging" }, { "等待恢复充电", "Waiting to resume" },
	{ "已按上限暂停充电", "Paused at charge limit" }, { "充电中", "Charging" }, { "已接电源", "Plugged in" },
	{ "电池供电", "On battery" }, { "充电器", "Charger" }, { "电池", "Battery" }, { "直供电", "Bypass" },
	/* battery log */
	{ "充满", "Full" }, { "充电", "Chrg" }, { "暂无记录", "No records yet" }, { "每分钟记录一次电量", "Logged every minute" },
	{ "电量", "Level" }, { "耗电", "Drain" }, { "最近 24 小时", "Last 24 hours" }, { "最近 7 天", "Last 7 days" },
	{ "未充满过 · 全部记录", "Never full · all" }, { "未充过电 · 全部记录", "Never charged · all" },
	{ "充满后", "since full" }, { "开始充电", "charge start" }, { "电池 %s · 掉%d%%", "Batt %s · -%d%%" },
	{ "一直接着电源", "Always on power" }, { "%ld天%ld时", "%ldd %ldh" }, { "%ld时%02ld分", "%ldh %02ldm" },
	{ "%ld时%ld分", "%ldh %ldm" }, { "%ld分%ld秒", "%ldm %lds" },
	/* messages, system, about, certification */
	{ "暂无短信", "No messages" }, { "读取中…", "Loading…" }, { "未知号码", "Unknown" },
	{ "处理器", "CPU" }, { "内存", "Memory" }, { "运行 %s", "Up %s" }, { " · 槽位 ", " · slot " },
	{ "负载 %.2f · %.0f°C", "Load %.2f · %.0f°C" }, { "负载 %.2f · 内存 %d MB", "Load %.2f · mem %d MB" },
	{ "网页管理", "Web admin" }, { "网络未就绪", "Network not ready" }, { "仅限 USB 连接访问", "USB access only" },
	{ "设置登录密码后", "Set a login password" }, { "可在网页中对热点开放", "to allow hotspot access" },
	{ "设备型号", "Model" }, { "上滑查看更多", "Swipe up for more" }, { "进网许可", "Network license" }, { "设备号", "Device ID" },
	{ "中国制造", "Made in China" }, { "中兴通讯股份有限公司", "ZTE Corporation" },
	/* display, screen lock */
	{ "息屏", "Sleep" }, { "触摸亮屏", "Tap wake" }, { "主题", "Theme" }, { "玻璃透明度", "Glass" }, { "玻璃模糊", "Blur" },
	{ "玻璃颜色", "Tint" }, { "壁纸压暗", "Dimming" }, { "动态壁纸", "Live" },
	{ "锁屏密码", "Lock PIN" }, { "修改密码", "Change PIN" }, { "设置密码", "Set PIN" },
	{ "熄屏后需输入密码解锁", "PIN needed after sleep" }, { "开启后熄屏即锁定", "Locks on screen off" },
	{ "长按解锁", "Hold to unlock" }, { "滑动解锁", "Swipe to unlock" }, { "设置新密码", "New PIN" }, { "再次输入新密码", "Repeat PIN" },
	{ "‹ 取消", "‹ Cancel" }, { "至少 4 位数字", "Min. 4 digits" }, { "两次输入不一致", "PINs differ" },
	/* data SIM */
	{ "切换中…", "Switching…" }, { "使用中", "In use" }, { "卡槽信息暂不可用", "No SIM slot info" },
	{ "切换时网络将短暂中断", "Brief outage on switch" }, { "基带尚未就绪", "Modem not ready" },
	/* overlays */
	{ "名称或密码过长", "Name/password too long" }, { "管理页面 %s", "Admin %s" }, { "点按关闭", "Tap to close" },
	{ "确认关闭设备？", "Power off the device?" }, { "确认重启设备？", "Restart the device?" }, { "确认关机", "Power off" },
	{ "确认重启", "Restart" }, { "返回", "Back" }, { "关机", "Power off" }, { "重启", "Restart" }, { "取消", "Cancel" },
	{ "开启数据", "Turn on data" }, { "已触发达量断网", "Quota cutoff is active" }, { "关闭当前卡的达量断网", "Turn off this SIM's" },
	{ "功能并开启数据？", "cutoff and enable data?" }, { "关闭保护并开启", "Enable anyway" },
	{ "来电", "Incoming call" }, { "忽略", "Ignore" }, { "处理中", "Working" }, { "挂断", "Hang up" },
	/* toasts and notices (also those of u30pro-panel-control, u30pro-nfc-control and u30pro-ui-feed) */
	{ "直供电已开启", "Bypass on" }, { "直供电已关闭", "Bypass off" }, { "充电设置失败，请重试", "Charge setting failed" },
	{ "充电设置忙，请稍后重试", "Charger busy" }, { "充电控制暂不可用", "No charge control" },
	{ "设置已保存，服务应用失败", "Saved, not applied" }, { "密码已设置", "PIN set" },
	{ "已连接外部电源", "Plugged in" }, { "已断开外部电源", "Unplugged" }, { "执行中…", "Running…" },
	{ "请刷新短信列表后重试", "Refresh the SMS list" }, { "上网卡已切换", "Data SIM switched" },
	{ "切换失败，请稍后重试", "Switch failed" }, { "基带正忙，请稍后重试", "Modem busy" },
	{ "目标卡未就绪", "SIM not ready" }, { "数据设置已更新", "Data updated" },
	{ "数据开关操作失败，请重试", "Data switch failed" }, { "上网卡已变化，请重试", "Data SIM changed" },
	{ "网络操作正忙，请稍后重试", "Network busy" }, { "当前卡射频已关闭", "SIM radio is off" },
	{ "网络状态暂不可用", "Network not ready" }, { "正在关闭 Wi-Fi…", "Turning Wi-Fi off…" },
	{ "正在开启 Wi-Fi…", "Turning Wi-Fi on…" }, { "请先在网页设置中继", "Set up relay on web" },
	{ "正在开启中继…", "Turning relay on…" }, { "正在关闭中继…", "Turning relay off…" },
	{ "温度过高，已暂停充电", "Too hot, paused" }, { "正在应用充电设置", "Applying setting" },
	{ "已是当前上网卡", "Already in use" }, { "正在切换上网卡…", "Switching SIM…" }, { "正在重新拨号…", "Redialing…" },
	{ "锁屏已关闭", "Screen lock off" }, { "锁屏已开启", "Screen lock on" }, { "正在关机…", "Shutting down…" },
	{ "正在重启…", "Restarting…" }, { "NR 有流量时才连接", "NR joins with traffic" }, { "正在读取短信…", "Reading SMS…" },
	{ "设置暂不可用", "Setting unavailable" }, { "正在保存…", "Saving…" }, { "网络已连接", "Network connected" },
	{ "网络已断开", "Network lost" }, { "中继已连接 %.20s", "Relay on %.20s" }, { "Wi-Fi 中继已断开", "Wi-Fi relay lost" },
	{ "电量低 %d%%", "Battery low %d%%" }, { "新设备接入热点", "New hotspot client" }, { "收到新短信", "New message" },
	{ "挂断失败，请重试", "Hang-up failed" }, { "已执行", "Done" },
	{ "设置已保存", "Settings saved" }, { "保存失败，请重试", "Save failed" },
	{ "NFC 同步失败，请重试", "NFC sync failed" }, { "NFC 已关闭", "NFC off" }, { "NFC 已开启", "NFC on" },
	{ "当前热点暂不支持 NFC", "NFC not supported" }, { "短信读取失败，请稍后重试", "SMS read failed" },
	/* games */
	{ "贪吃蛇", "Snake" }, { "俄罗斯方块", "Blocks" }, { "打砖块", "Bricks" }, { "扫雷", "Mines" }, { "像素鸟", "Pixel Bird" },
	{ "得分 %d", "Score %d" }, { "最高 %d", "Best %d" }, { "重开", "Restart" }, { "退出", "Exit" }, { "当前得分 %d", "Score %d" },
	{ "暂停", "Paused" }, { "继续", "Resume" }, { "达成 2048 · 得分 %d", "2048! · Score %d" }, { "恭喜通关", "You win!" },
	{ "继续挑战", "Keep going" }, { "得分 %d · 最高 %d", "Score %d · Best %d" }, { "游戏结束", "Game over" },
	{ "再来一局", "Play again" }, { "分 %d", "%d pts" }, { "穿墙", "Wrap" }, { "撞墙", "Walls" }, { "下", "Next" },
	{ "速降", "Drop" }, { "得分 %d · 消行 %d", "Score %d · Lines %d" }, { "随机自由模式", "Random free play" },
	{ "选关或随机开局", "Pick a level or random" }, { "自由%d", "Free %d" }, { "第%d关", "Level %d" },
	{ "沿弧拖动发球", "Drag the arc to serve" }, { "%s%d · 得分 %d", "%s%d · Score %d" }, { "自由", "Free " },
	{ "第", "Level " }, { "返回选关", "Levels" }, { "雷 %02d", "Mines %02d" }, { "挖雷", "Dig" }, { "插旗", "Flag" },
	{ "当前: 简单 6x6", "Now: easy 6x6" }, { "当前: 标准 7x7", "Now: normal 7x7" }, { "当前: 困难 8x8", "Now: hard 8x8" },
	{ "切换 7x7", "Switch to 7x7" }, { "切换 8x8", "Switch to 8x8" }, { "切回 6x6", "Back to 6x6" },
	{ "用时 %d秒 · 最快 %d秒", "Time %ds · Best %ds" }, { "排雷成功", "Cleared!" }, { "已揭开 %d 格", "%d cells opened" },
	{ "踩雷了", "Boom!" }, { "轻点屏幕起飞", "Tap to fly" },
};
#define NTR ((int)(sizeof tr_table / sizeof *tr_table))

static int tr_cmp(const void *a, const void *b) { return strcmp((*(const TrPair *const *)a)->zh, (*(const TrPair *const *)b)->zh); }

/* the English line of s, or s itself (Chinese selected, pure ASCII, or no line for it) */
static const char *tr(const char *s)
{
	static const TrPair *sorted[NTR];
	static int ready;
	const unsigned char *u = (const unsigned char *)s;
	int lo = 0, hi = NTR;

	if (ui_lang == LANG_ZH || !s) return s;
	while (*u && *u < 0x80) u++;
	if (!*u) return s;	/* every key has a non-ASCII character */
	if (!ready) {
		for (int i = 0; i < NTR; i++) sorted[i] = &tr_table[i];
		qsort(sorted, NTR, sizeof *sorted, tr_cmp);
		ready = 1;
	}
	while (lo < hi) {
		int mid = (lo + hi) / 2, d = strcmp(sorted[mid]->zh, s);

		if (!d) return sorted[mid]->en;
		if (d < 0) lo = mid + 1; else hi = mid;
	}
	return s;
}
#define TR(s) tr(s)

/* the date line of the home screen: "12月15日 周二" / "Tue, Dec 15" */
static void tr_date(char *b, size_t cap, int mon, int mday, const char *wday)
{
	static const char *const months[12] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };

	if (ui_lang == LANG_ZH) snprintf(b, cap, "%d月%d日 %s", mon + 1, mday, wday);
	else snprintf(b, cap, "%s, %s %d", tr(wday), months[mon % 12], mday);
}
#endif
