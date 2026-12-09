"""Read-only Zhu Li Sheng Huo account and device status access."""

import base64
import binascii
import hashlib
import json
import os
import secrets
import string
import threading
import time
import urllib.parse
import urllib.request
from pathlib import Path


PLATFORM = "https://pm.whxinna.com/"
STATE = Path(__file__).with_name(".shower.bin")
_REFRESH_LOCK = threading.Lock()


def signed_params(values, key, common=None, *, timestamp=None, nonce=None):
    params = {}
    for name, value in values.items():
        if isinstance(value, (dict, list)):
            raw = json.dumps(value, ensure_ascii=False, sort_keys=True, separators=(",", ":")).encode()
            params["base64_" + name] = base64.b64encode(raw).decode().replace("+", "-").replace("/", "_")
        else:
            params[name] = str(value).lower() if isinstance(value, bool) else str(value)
    params["timestamp"] = str(timestamp if timestamp is not None else int(time.time()))
    params["noncestr"] = nonce or "".join(secrets.choice(string.ascii_letters + string.digits) for _ in range(32))
    params.update(common or {})
    canonical = "&".join(f"{name}={params[name]}" for name in sorted(params) if params[name])
    canonical = canonical.replace('"', "").replace(" ", "")
    params["sign"] = hashlib.md5(f"{canonical}&key={key}".encode()).hexdigest().upper()
    return params


def call(base, path, key, values, common=None, *, opener=None):
    params = signed_params(values, key, common)
    url = urllib.parse.urljoin(base, path) + "?" + urllib.parse.urlencode(sorted(params.items()))
    request = urllib.request.Request(url, headers={"Content-Type": "application/json"})
    open_url = opener.open if opener is not None else urllib.request.urlopen
    with open_url(request, timeout=15) as response:
        envelope = json.loads(response.read(1_048_577))
    if envelope.get("result") is not True:
        raise ValueError(envelope.get("msg") or envelope.get("err_msg") or "住理生活请求失败")
    data = envelope.get("data")
    if not isinstance(data, str):
        return data
    try:
        normalized = data.replace("-", "+").replace("_", "/")
        decoded = base64.b64decode(normalized + "=" * (-len(normalized) % 4)).decode()
        return json.loads(decoded)
    except (ValueError, UnicodeError, binascii.Error):
        return data


def valid_base(url):
    parts = urllib.parse.urlparse(url)
    host = (parts.hostname or "").lower()
    return parts.scheme == "https" and not parts.port and not parts.username and not parts.password and (host == "whxinna.com" or host.endswith(".whxinna.com"))


def save_local(session, device="", login_info=None):
    import win32crypt

    raw = json.dumps({"session": session, "device": device, "login": login_info}).encode()
    STATE.write_bytes(win32crypt.CryptProtectData(raw, "Campus shower login", None, None, None, 0))


def load_local():
    import win32crypt

    if not STATE.exists():
        raise ValueError("电脑端尚未登录住理生活；请先运行 shower_client.py login")
    return json.loads(win32crypt.CryptUnprotectData(STATE.read_bytes(), None, None, None, 0)[1])


def login(phone, password, *, platform_key=None):
    if len(phone) != 11 or not phone.isdigit() or len(password) != 6 or not password.isdigit():
        raise ValueError("手机号需为 11 位，密码需为 6 位数字")
    key = platform_key or os.environ.get("SHOWER_PLATFORM_KEY", "")
    if not key:
        raise ValueError("请在本机设置 SHOWER_PLATFORM_KEY")
    result = call(PLATFORM, "webapi/users/login", key, {
        "appVersion": "3.12.8", "systemType": "ios", "deviceModel": "CampusLife",
        "deviceToken": secrets.token_hex(16), "pwd": password, "phone": phone,
        "code": "", "user_extends": {"isAlipayAppExist": False},
    })
    server, user = result.get("server_info", {}), result.get("user_info", {})
    base = server.get("server_addr", "")
    if not valid_base(base):
        raise ValueError("登录返回的服务器地址未通过安全检查")
    session = {
        "base": base, "key": server.get("session_secret") or server.get("appsecret"),
        "user_id": str(user.get("id", "")), "identitycode": str(user.get("identity_code", "")),
        "pid": str(server.get("server_appid", "")), "appid": str(server.get("server_id", "")),
    }
    if not all(session.values()):
        raise ValueError("登录成功但会话信息不完整")
    device = ""
    if STATE.exists():
        previous = load_local()
        if previous.get("session", {}).get("user_id") == session["user_id"] and \
                previous.get("session", {}).get("base") == session["base"]:
            device = previous.get("device", "")
    save_local(session, device, {"phone": phone, "password": password, "platform_key": key})
    return session


def refresh_login(expected_session):
    with _REFRESH_LOCK:
        saved = load_local()
        if saved["session"] != expected_session:
            return saved["session"]
        credentials = saved.get("login") or {}
        if not all(credentials.get(name) for name in ("phone", "password", "platform_key")):
            raise ValueError("住理生活登录已过期；请运行 .\\bind-devices.cmd shower 重新登录并启用自动登录")
        try:
            return login(credentials["phone"], credentials["password"], platform_key=credentials["platform_key"])
        except Exception as exc:
            raise ValueError("住理生活自动登录失败；请运行 .\\bind-devices.cmd shower 更新登录") from exc


def account_call(session, path, values, common, *, retry_on_expiry=True):
    try:
        return call(session["base"], path, session["key"], values, common)
    except ValueError as exc:
        if str(exc) != "login_timeout":
            raise
        refreshed = refresh_login(dict(session))
        session.update(refreshed)
        common.update({name: refreshed[name] for name in ("user_id", "identitycode", "pid", "appid")})
        if not retry_on_expiry:
            raise ValueError("住理生活登录已自动更新；为避免重复扣费，请先核对设备和订单，再重试操作") from exc
        try:
            return call(session["base"], path, session["key"], values, common)
        except ValueError as retry_error:
            if str(retry_error) == "login_timeout":
                raise ValueError("住理生活自动登录后会话仍过期，请运行 .\\bind-devices.cmd shower") from retry_error
            raise


def status():
    saved = load_local()
    if not saved.get("device"):
        raise ValueError("尚未绑定洗浴设备编号；请先运行 shower_client.py bind")
    session = saved["session"]
    if not valid_base(session["base"]):
        raise ValueError("服务器地址未通过安全检查")
    common = {name: session[name] for name in ("user_id", "identitycode", "pid", "appid")}
    data = account_call(session, "webapi/v1/device/get_by_id", {"id": saved["device"]}, common)
    if not isinstance(data, dict) or str(data.get("device_id")) != saved["device"]:
        raise ValueError("设备返回格式异常或编号不匹配")
    place = " ".join(str(data.get(name, "")) for name in ("building_name", "floor_name", "room_name")).strip()
    return {"name": data.get("device_name") or "洗浴设备", "location": place,
            "condition": "空闲" if str(data.get("consume_status")) == "1" else "使用中或状态未知"}


if __name__ == "__main__":
    import getpass
    import sys

    if len(sys.argv) == 2 and sys.argv[1] == "login":
        login(input("手机号：").strip(), getpass.getpass("6 位密码："))
        print("电脑端登录已保存；会话使用当前 Windows 用户加密。")
    elif len(sys.argv) == 3 and sys.argv[1] == "bind":
        current = load_local()
        if not sys.argv[2].isdigit():
            raise SystemExit("设备编号必须是数字")
        save_local(current["session"], sys.argv[2], current.get("login"))
        print("设备编号已保存。")
    elif len(sys.argv) == 2 and sys.argv[1] == "bound":
        if not load_local().get("device"):
            raise SystemExit(1)
    elif len(sys.argv) == 2 and sys.argv[1] == "status":
        print(status())
    else:
        raise SystemExit("用法: shower_client.py login|bind 设备编号|bound|status")

