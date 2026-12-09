"""Cloud-only shower control with order checks matching the iPhone workflow."""

import json
import time
from datetime import datetime, timedelta, timezone
from decimal import Decimal, InvalidOperation

import shower_client


LOCAL_TIME = timezone(timedelta(hours=8))


def number(value, default=0):
    try:
        return int(value)
    except (TypeError, ValueError):
        return default


def money(value):
    try:
        return Decimal(str(value))
    except (TypeError, InvalidOperation):
        return Decimal(0)


def context():
    saved = shower_client.load_local()
    device_id = saved.get("device")
    if not device_id or not str(device_id).isdigit():
        raise ValueError("尚未绑定洗浴设备编号")
    session = saved["session"]
    if not shower_client.valid_base(session["base"]):
        raise ValueError("服务器地址未通过安全检查")
    common = {name: session[name] for name in ("user_id", "identitycode", "pid", "appid")}
    return session, str(device_id), common


def query(session, common, path, values):
    return shower_client.account_call(
        session, path, values, common,
        retry_on_expiry=path not in (
            "webapi/v1/consume/create_order", "webapi/v1/consume/remote_end_order",
            "webapi/v1/device/collect_gprs_device_status"),
    )


def diagnose_payment_gate():
    """Read only the server fields that determine the local balance gate."""
    session, device_id, common = context()
    device = query(session, common, "webapi/v1/device/get_by_id", {"id": device_id})
    profile = query(session, common, "webapi/v1/staff/get_user_detail_by_id", {"id": session["user_id"]})
    config = query(session, common, "webapi/v1/app_setting/get_config", {})
    if not all(isinstance(row, dict) for row in (device, profile, config)) or str(device.get("device_id")) != device_id:
        raise ValueError("设备或计费配置返回格式异常")
    balance = money(profile.get("balance"))
    minimum = money(config.get("minimum_consume_balance"))
    return {
        "账户余额": str(balance),
        "学校最低余额": str(minimum),
        "低余额允许继续": number(config.get("continue_use_on_min_consume_balance_enabled")) == 1,
        "设备空闲": number(device.get("status")) == 0 and number(device.get("consume_status"), 1) == 1,
    }


def running_order(session, common):
    try:
        row = query(session, common, "webapi/v1/consume/get_staff_last_record", {"staff_id": session["user_id"]})
    except ValueError as exc:
        if str(exc) == "error_record_not_exist":
            return None
        raise
    if not isinstance(row, dict) or row.get("status") not in ("created", "consuming"):
        return None
    order_id = str(row.get("order_id") or "")
    device_id = str(row.get("device_id") or "")
    if not order_id or not device_id.isdigit():
        raise ValueError("运行中订单数据不完整")
    return {"order_id": order_id, "device_id": device_id}


def cloud_channel(device, selection):
    if str(device.get("change_network") or ""):
        return None
    preferred = number(device.get("primary_consume_net_type"), number(device.get("net_type")))
    raw = str(device.get("net_module") or "")
    channels = [number(item, -1) for item in raw.split(",")] if raw else [number(device.get("net_type"))]
    if preferred not in (0, 4):
        return preferred
    if 7 in channels:
        return 7 if selection == 2 else 1
    return next((item for item in channels if item not in (-1, 4)), None)


def within_supply(raw):
    if not raw:
        return True
    try:
        rows = json.loads(raw)
    except (TypeError, ValueError):
        return True
    now = datetime.now(LOCAL_TIME)
    minute = now.hour * 60 + now.minute
    windows = []
    for row in rows if isinstance(rows, list) else []:
        try:
            start = str(row["start_time"]).split("T", 1)[1][:5]
            end = str(row["end_time"]).split("T", 1)[1][:5]
            sh, sm = map(int, start.split(":"))
            eh, em = map(int, end.split(":"))
            windows.append((sh * 60 + sm, eh * 60 + em))
        except (KeyError, IndexError, TypeError, ValueError):
            continue
    if not windows:
        return True
    return any(a <= minute <= b if a <= b else minute >= a or minute <= b for a, b in windows)


def prepare():
    session, device_id, common = context()
    device = query(session, common, "webapi/v1/device/get_by_id", {"id": device_id})
    if not isinstance(device, dict) or str(device.get("device_id")) != device_id:
        raise ValueError("设备返回格式异常或编号不匹配")
    name = str(device.get("device_name") or "洗浴设备")
    location = " ".join(str(device.get(k) or "") for k in ("building_name", "floor_name", "room_name")).strip()
    running = running_order(session, common)
    if running:
        if running["device_id"] == device_id:
            return {"name": name, "location": location, "running_order": running["order_id"]}
        raise ValueError("另一台洗浴设备有进行中的订单，请先结束那一单")
    profile = query(session, common, "webapi/v1/staff/get_user_detail_by_id", {"id": session["user_id"]})
    config = query(session, common, "webapi/v1/app_setting/get_config", {})
    pending = query(session, common, "webapi/v1/staff/query_pending_order", {"order_status": "need_pay"})
    if not isinstance(profile, dict) or not isinstance(config, dict) or not isinstance(pending, list):
        raise ValueError("余额、配置或待支付订单返回格式异常")
    if number(config.get("bath_enable"), 1) != 1:
        raise ValueError("学校未开放洗浴服务")
    if number(device.get("device_type"), -1) != 0:
        raise ValueError("这台不是洗浴设备")
    if number(device.get("status")) != 0 or number(device.get("consume_status"), 1) != 1:
        raise ValueError("设备维护中或正在被使用")
    channel = cloud_channel(device, number(config.get("network_selection")))
    if channel is None:
        raise ValueError("这台设备目前只能走蓝牙，电脑无法云端开水")
    rules = profile.get("ChargeRules") or []
    rule = next((r for r in rules if number(r.get("device_type"), -1) == 0 and
                 number(r.get("device_group_id")) == number(device.get("group_id"))), None)
    if rule is None:
        raise ValueError("没有找到这台设备的计费规则")
    if str(rule.get("charge_money") or "").strip() == "":
        raise ValueError("计费规则未返回预扣费金额")
    if pending:
        raise ValueError(f"有 {len(pending)} 笔待支付订单，请先处理")
    balance = money(profile.get("balance"))
    minimum = money(config.get("minimum_consume_balance"))
    warning = ""
    if minimum > 0 and balance < minimum:
        if number(config.get("continue_use_on_min_consume_balance_enabled")) != 1:
            raise ValueError(f"余额不足学校要求的 ¥{minimum}")
        warning = "余额低于学校门槛。"
    if not within_supply(device.get("water_supply_time")):
        if number(config.get("force_supply_time")) == 1:
            raise ValueError("当前不在供水时段")
        warning += "当前不在供水时段，可能没有热水。"
    return {"name": name, "location": location, "channel": channel,
            "balance": str(balance), "prepaid": str(money(rule.get("charge_money"))), "warning": warning}


def start(expected):
    plan = prepare()
    if plan.get("running_order"):
        return "这台设备已有进行中的订单；请勿重复开水，可直接请求关水。"
    if any(plan[key] != expected[key] for key in ("channel", "prepaid", "balance", "warning", "name", "location")):
        raise ValueError("设备或计费状态已变化，请重新确认")
    session, device_id, common = context()
    params = {"device_id": device_id, "send_to_device": 1, "staff_id": session["user_id"],
              "act": "consume", "net_type": plan["channel"], "port_name": 0}
    try:
        query(session, common, "webapi/v1/device/collect_gprs_device_status", params)
    except ValueError:
        pass  # Waking the device is best effort; the order result is authoritative.
    try:
        order = query(session, common, "webapi/v1/consume/create_order", params)
    except Exception as exc:
        recovered = running_order(session, common)
        if recovered and recovered["device_id"] == device_id:
            return "开水结果未确认，但查到这台设备有进行中的订单；请确认是否出水，勿重复下单。"
        raise ValueError("开水结果未确认；请在设备旁和住理生活核对，勿重复下单") from exc
    if not isinstance(order, dict) or not str(order.get("order_id") or ""):
        raise ValueError("开水结果未确认；请检查设备和订单，勿重复下单")
    return "开水请求已接受；请在设备旁确认实际出水。"


def stop():
    session, device_id, common = context()
    running = running_order(session, common)
    if not running:
        return "没有查到进行中的洗浴订单；请查看设备和住理生活。"
    if running["device_id"] != device_id:
        raise ValueError("进行中的订单属于另一台设备，未发送关水请求")
    query(session, common, "webapi/v1/consume/remote_end_order",
          {"order_id": running["order_id"], "device_id": device_id})
    for attempt in range(10):
        bill = query(session, common, "webapi/v1/staff/get_bill_detail_by_id",
                     {"bill_id": running["order_id"], "use_type": "consume"})
        if isinstance(bill, dict) and str(bill.get("order_id")) == running["order_id"] and \
                bill.get("status") in ("finished", "refund"):
            return f"关水订单已结算，扣费 ¥{money(bill.get('consume_money'))}，退款 ¥{money(bill.get('refund_money'))}；请与设备和住理生活记录核对。"
        if attempt < 9:
            time.sleep(1.5)
    return "关水请求已发送，订单仍在处理；请确认设备停止出水并在住理生活核对账单。"


if __name__ == "__main__":
    import sys

    if len(sys.argv) == 2 and sys.argv[1] == "diagnose":
        print(json.dumps(diagnose_payment_gate(), ensure_ascii=False))
    else:
        raise SystemExit("用法: shower_control.py diagnose")

