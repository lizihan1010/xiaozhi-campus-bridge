import tempfile
import io
import json
import unittest
from pathlib import Path
from unittest.mock import patch

import shower_client


class ShowerClientTests(unittest.TestCase):
    def test_default_transport_uses_urlopen(self):
        payload = json.dumps({"result": True, "data": {"device_id": 42}}).encode()
        with patch.object(shower_client.urllib.request, "urlopen", return_value=io.BytesIO(payload)) as open_url:
            result = shower_client.call("https://pm.whxinna.com/", "webapi/v1/device/get_by_id", "key", {"id": 42})
        self.assertEqual(result, {"device_id": 42})
        open_url.assert_called_once()

    def test_signature_is_stable_for_fixed_nonce_and_time(self):
        first = shower_client.signed_params({"id": 12}, "key", {"user_id": "7"}, timestamp=123, nonce="abc")
        second = shower_client.signed_params({"id": 12}, "key", {"user_id": "7"}, timestamp=123, nonce="abc")
        self.assertEqual(first["sign"], second["sign"])
        self.assertEqual(len(first["sign"]), 32)

    def test_untrusted_redirect_host_rejected(self):
        self.assertFalse(shower_client.valid_base("https://whxinna.com.evil.test/"))
        self.assertTrue(shower_client.valid_base("https://pm.whxinna.com/"))

    def test_device_status_excludes_id_and_credentials(self):
        session = {"base": "https://pm.whxinna.com/", "key": "secret", "user_id": "1", "identitycode": "2", "pid": "3", "appid": "4"}
        device = {"device_id": 42, "device_name": "淋浴", "consume_status": 1, "building_name": "A栋"}
        with patch.object(shower_client, "load_local", return_value={"session": session, "device": "42"}), patch.object(shower_client, "call", return_value=device):
            result = shower_client.status()
        self.assertEqual(result, {"name": "淋浴", "location": "A栋", "condition": "空闲"})
        self.assertNotIn("secret", str(result))

    def test_session_encrypted_for_current_windows_user(self):
        with tempfile.TemporaryDirectory() as directory, patch.object(shower_client, "STATE", Path(directory) / "shower.bin"):
            shower_client.save_local({"key": "secret"}, "42", {"phone": "13800000000", "password": "123456"})
            self.assertEqual(shower_client.load_local()["session"]["key"], "secret")
            self.assertNotIn(b"secret", shower_client.STATE.read_bytes())
            self.assertNotIn(b"123456", shower_client.STATE.read_bytes())

    def test_expired_read_refreshes_login_and_keeps_device_binding(self):
        old = {"base": "https://pm.whxinna.com/", "key": "old", "user_id": "1", "identitycode": "2", "pid": "3", "appid": "4"}
        new = dict(old, key="new")
        saved = {"session": old, "device": "42", "login": {"phone": "13800000000", "password": "123456", "platform_key": "platform"}}
        common = {name: old[name] for name in ("user_id", "identitycode", "pid", "appid")}
        with patch.object(shower_client, "load_local", return_value=saved), \
                patch.object(shower_client, "login", return_value=new) as login, \
                patch.object(shower_client, "call", side_effect=[ValueError("login_timeout"), {"device_id": 42}]) as call:
            result = shower_client.account_call(old, "webapi/v1/device/get_by_id", {"id": "42"}, common)
        self.assertEqual(result, {"device_id": 42})
        self.assertEqual(old["key"], "new")
        login.assert_called_once_with("13800000000", "123456", platform_key="platform")
        self.assertEqual(call.call_count, 2)

    def test_expired_order_is_not_sent_twice(self):
        session = {"base": "https://pm.whxinna.com/", "key": "old", "user_id": "1", "identitycode": "2", "pid": "3", "appid": "4"}
        with patch.object(shower_client, "call", side_effect=ValueError("login_timeout")) as call, \
                patch.object(shower_client, "refresh_login", return_value=dict(session, key="new")):
            with self.assertRaisesRegex(ValueError, "避免重复扣费"):
                shower_client.account_call(session, "webapi/v1/consume/create_order", {}, {}, retry_on_expiry=False)
        call.assert_called_once()

    def test_expired_legacy_login_asks_for_one_time_manual_login(self):
        session = {"key": "old"}
        with patch.object(shower_client, "load_local", return_value={"session": session, "device": "42"}):
            with self.assertRaisesRegex(ValueError, "重新登录并启用自动登录"):
                shower_client.refresh_login(session)

    def test_manual_relogin_retains_only_same_accounts_device(self):
        response = {"server_info": {"server_addr": "https://pm.whxinna.com/", "session_secret": "new",
                                    "server_appid": "3", "server_id": "4"},
                    "user_info": {"id": "1", "identity_code": "2"}}
        old = {"base": "https://pm.whxinna.com/", "user_id": "1"}
        with tempfile.TemporaryDirectory() as directory:
            state = Path(directory) / "shower.bin"
            state.touch()
            with patch.object(shower_client, "STATE", state), \
                    patch.object(shower_client, "load_local", return_value={"session": old, "device": "42"}), \
                    patch.object(shower_client, "call", return_value=response), \
                    patch.object(shower_client, "save_local") as save:
                shower_client.login("13800000000", "123456", platform_key="platform")
                self.assertEqual(save.call_args.args[1], "42")
                response["user_info"]["id"] = "99"
                shower_client.login("13800000000", "123456", platform_key="platform")
                self.assertEqual(save.call_args.args[1], "")


if __name__ == "__main__":
    unittest.main()

