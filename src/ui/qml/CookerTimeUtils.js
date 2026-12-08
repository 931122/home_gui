.pragma library

// 轻量化电压力锅时间格式化工具，避免侧边栏在启动时加载全量 108 道菜谱库
function formatHms(hours, minutes, seconds) {
    if (hours > 0) {
        var res = hours + "小时";
        if (minutes > 0) res += minutes + "分钟";
        if (seconds > 0) res += seconds + "秒";
        return res;
    }
    if (minutes > 0) {
        var resM = minutes + "分钟";
        if (seconds > 0) resM += seconds + "秒";
        return resM;
    }
    if (seconds > 0) return seconds + "秒";
    return "即将完成";
}

function formatFromSeconds(totalSec) {
    var sec = Math.round(Number(totalSec));
    if (isNaN(sec) || sec <= 0) return "即将完成";
    var h = Math.floor(sec / 3600);
    var rem = sec % 3600;
    var m = Math.floor(rem / 60);
    var s = rem % 60;
    return formatHms(h, m, s);
}

function formatHmsString(hmsStr) {
    var parts = String(hmsStr).trim().split(":");
    if (parts.length === 3) {
        return formatHms(parseInt(parts[0], 10) || 0, parseInt(parts[1], 10) || 0, parseInt(parts[2], 10) || 0);
    } else if (parts.length === 2) {
        return formatHms(0, parseInt(parts[0], 10) || 0, parseInt(parts[1], 10) || 0);
    }
    return hmsStr;
}

function formatChineseTimeString(zhStr) {
    var h = 0, m = 0, s = 0;
    var matchH = zhStr.match(/(\d+)\s*小时/);
    if (matchH) h = parseInt(matchH[1], 10) || 0;
    var matchM = zhStr.match(/(\d+)\s*(?:分钟|分)/);
    if (matchM) m = parseInt(matchM[1], 10) || 0;
    var matchS = zhStr.match(/(\d+)\s*秒/);
    if (matchS) s = parseInt(matchS[1], 10) || 0;
    if (!matchH && !matchM && !matchS) return zhStr;
    return formatHms(h, m, s);
}

function formatCookerTime(rawVal) {
    if (rawVal === undefined || rawVal === null) return "--";

    if (typeof rawVal === "object") {
        var isKeepWarm = Boolean(rawVal.cookerIsKeepWarm || rawVal.is_keep_warm ||
                                 (rawVal.phase && rawVal.phase.indexOf("保温") !== -1) ||
                                 (rawVal.cookerPhase && rawVal.cookerPhase.indexOf("保温") !== -1) ||
                                 (rawVal.state && rawVal.state.indexOf("保温") !== -1) ||
                                 (rawVal.stateText && rawVal.stateText.indexOf("保温") !== -1));
        if (isKeepWarm) {
            var kwStr = rawVal.cookerKeepWarmFormatted || rawVal.keep_warm_formatted;
            if (kwStr) return formatChineseTimeString(kwStr);
            var kwSec = rawVal.cookerKeepWarmSeconds !== undefined ? rawVal.cookerKeepWarmSeconds : rawVal.keep_warm_seconds;
            if (typeof kwSec === "number" && kwSec > 0) return formatFromSeconds(kwSec);
        }

        var hms = rawVal.cookerRemainingTimeHms || rawVal.remaining_time_hms;
        if (hms && hms !== "00:00:00") return formatHmsString(hms);

        var zh = rawVal.cookerRemainingTimeFormatted || rawVal.remaining_time_formatted;
        if (zh && zh !== "0秒" && zh !== "00:00:00") return formatChineseTimeString(zh);

        var sec = rawVal.cookerTotalRemainingSeconds !== undefined ? rawVal.cookerTotalRemainingSeconds :
                  (rawVal.total_remaining_seconds !== undefined ? rawVal.total_remaining_seconds :
                  (rawVal.cookerRemainingSeconds !== undefined ? rawVal.cookerRemainingSeconds : rawVal.remaining_seconds));
        if (typeof sec === "number" && sec > 0) return formatFromSeconds(sec);

        var hours = rawVal.cookerRemainingHours !== undefined ? rawVal.cookerRemainingHours : rawVal.remaining_hours;
        var mins = rawVal.cookerRemainingMinutes !== undefined ? rawVal.cookerRemainingMinutes : rawVal.remaining_minutes;
        var secs = rawVal.cookerRemainingSeconds !== undefined ? rawVal.cookerRemainingSeconds : rawVal.remaining_seconds;
        if (hours !== undefined && mins !== undefined && secs !== undefined) {
            var h = parseInt(hours, 10) || 0;
            var m = parseInt(mins, 10) || 0;
            var s = parseInt(secs, 10) || 0;
            if (h > 0 || m > 0 || s > 0) return formatHms(h, m, s);
        }

        if (rawVal.cookerLeftTime !== undefined && rawVal.cookerLeftTime !== null) {
            return formatCookerTime(rawVal.cookerLeftTime);
        }
        return isKeepWarm ? "保温中" : "--";
    }

    var str = String(rawVal).trim();
    if (str === "" || str === "--" || str === "0" || str === "0.0" || str === "900") return "--";
    if (str.indexOf("分") !== -1 || str.indexOf("小时") !== -1 || str.indexOf("秒") !== -1) {
        return formatChineseTimeString(str);
    }
    if (str.indexOf(":") !== -1) return formatHmsString(str);

    var num = parseFloat(str);
    if (isNaN(num) || num <= 0) return "--";
    if (str.indexOf(".") !== -1) return formatFromSeconds(Math.round(num * 60));
    if (num > 240) return formatFromSeconds(num);
    return formatFromSeconds(num * 60);
}
