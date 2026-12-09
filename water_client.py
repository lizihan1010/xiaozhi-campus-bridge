"""Hui Shenghuo 798 account and dispenser access."""

import hashlib
import http.cookiejar
import json
import os
import tempfile
import time
import urllib.parse
import urllib.request
from pathlib import Path


BASE = "https://i.ilife798.com/api/v1/"
STATE = Path(__file__).with_name(".water798.bin")


def request(path, *, query=None, body=None, token=None, login=False, opener=None):
    url = BASE + path.lstrip("/")
    if query:
        url += "?" + urllib.parse.urlencode(query)
    headers = {
        "VersionCode": "3.1.9" if login else "3.1.8",
        "User-Agent": (
            "iLife798/3.1.9 (iPhone; iOS 17.0; Scale/3.00) iOS_ilife798_3.1.9"
            if login else "Android_ilife798_3.1.8"
        ),
    }
    if token:
        headers["Authorization"] = token
    data = None
    if body is not None:
        headers["Content-Type"] = "application/json"
        data = json.dumps(body).encode("utf-8")
    req = urllib.request.Request(url, data=data, headers=headers)
    open_url = opener.open if opener is not None else urllib.request.urlopen
    with open_url(req, timeout=15) as response:
        return response.read()


def checked_json(data):
    value = json.loads(data)
    if not isinstance(value, dict) or value.get("code") != 0:
        raise ValueError(value.get("msg", "服务返回格式异常") if isinstance(value, dict) else "服务返回格式异常")
    return value


def save_local(token, device=""):
    import win32crypt

    raw = json.dumps({"token": token, "device": device}).encode("utf-8")
    encrypted = win32crypt.CryptProtectData(raw, "Campus water login", None, None, None, 0)
    STATE.write_bytes(encrypted)


def load_local():
    import win32crypt

    if not STATE.exists():
        raise ValueError("电脑端尚未登录慧生活798；请先运行 water_client.py login")
    return json.loads(win32crypt.CryptUnprotectData(STATE.read_bytes(), None, None, None, 0)[1])


def status():
    state = load_local()
    if not state.get("device"):
        raise ValueError("尚未绑定饮水机编号；请先运行 water_client.py bind")
    result = checked_json(request("ui/app/dev/status", query={"did": state["device"], "more": "false"}, token=state["token"]))
    device = result.get("data", {}).get("device", {})
    gene = device.get("gene", {})
    link, running = device.get("status"), gene.get("status")
    if link == 0:
        condition = "离线"
    elif running == 99:
        condition = "空闲"
    elif running == 98:
        condition = "停用"
    else:
        condition = "正在使用或状态未知"
    return {"name": device.get("name") or "饮水机", "condition": condition}


def start():
    state = load_local()
    if not state.get("device"):
        raise ValueError("尚未绑定饮水机编号")
    before = status()
    if before["condition"] != "空闲":
        raise ValueError(f"设备当前为{before['condition']}，未发送开水请求")
    checked_json(request("dev/start", query={
        "did": state["device"], "upgrade": "true", "ptype": "91",
        "args": "", "rcp": "false", "cnt": "1",
    }, token=state["token"]))
    return f"{before['name']}已接受开始接水请求；请在设备旁确认实际出水，勿重复发起。"


def stop():
    state = load_local()
    if not state.get("device"):
        raise ValueError("尚未绑定饮水机编号")
    checked_json(request("dev/end", query={"did": state["device"], "rcp": "false"}, token=state["token"]))
    return "结束接水请求已接受；请确认设备停止出水，并在慧生活798核对结算。"


def login():
    salt = os.environ.get("WATER798_LOGIN_SALT", "")
    if not salt:
        raise ValueError("请在本机设置 WATER798_LOGIN_SALT")
    jar = http.cookiejar.CookieJar()
    opener = urllib.request.build_opener(urllib.request.HTTPCookieProcessor(jar))
    seed = str(time.time())
    image = request("captcha/", query={"s": seed, "r": int(time.time() * 1000)}, opener=opener)
    with tempfile.NamedTemporaryFile(suffix=".png", delete=False) as file:
        file.write(image)
        image_path = file.name
    print("验证码图片：", image_path)
    os.startfile(image_path)
    phone = input("手机号：").strip()
    captcha = input("图片验证码：").strip()
    checked_json(request("acc/login/code", body={"s": seed, "authCode": captcha, "un": phone}, opener=opener))
    sms = input("短信验证码：").strip()
    sign = hashlib.md5(f"authCode={sms}&un={phone}{salt}".encode()).hexdigest()
    result = checked_json(request("acc/login", query={"sign": sign}, body={"authCode": sms, "un": phone}, login=True, opener=opener))
    token = result.get("data", {}).get("al", {}).get("token")
    if not token:
        raise ValueError("登录成功，但未取得会话凭证")
    save_local(token)
    print("电脑端登录已保存；会话使用当前 Windows 用户加密。")


if __name__ == "__main__":
    import sys

    if len(sys.argv) == 2 and sys.argv[1] == "login":
        login()
    elif len(sys.argv) == 3 and sys.argv[1] == "bind":
        current = load_local()
        if not sys.argv[2].isdigit():
            raise SystemExit("设备编号必须是数字")
        save_local(current["token"], sys.argv[2])
        print("设备编号已保存。")
    elif len(sys.argv) == 2 and sys.argv[1] == "status":
        print(status())
    else:
        raise SystemExit("用法: water_client.py login|bind 设备编号|status")

