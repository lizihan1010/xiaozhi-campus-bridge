import json
import io
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

import water_client


class WaterClientTests(unittest.TestCase):
    def test_default_transport_uses_urlopen(self):
        payload = b'{"code":0}'
        with patch.object(water_client.urllib.request, "urlopen", return_value=io.BytesIO(payload)) as open_url:
            self.assertEqual(water_client.request("ui/app/dev/status"), payload)
        open_url.assert_called_once()

    def test_status_parses_idle_device_without_exposing_id(self):
        payload = {"code": 0, "data": {"device": {"name": "麦庐饮水机", "status": 1, "gene": {"status": 99}}}}
        with patch.object(water_client, "load_local", return_value={"token": "secret", "device": "123"}), patch.object(
            water_client, "request", return_value=json.dumps(payload).encode()
        ) as request:
            result = water_client.status()
        self.assertEqual(result, {"name": "麦庐饮水机", "condition": "空闲"})
        self.assertNotIn("123", str(result))
        request.assert_called_once()

    def test_status_rejects_unbound_device(self):
        with patch.object(water_client, "load_local", return_value={"token": "secret", "device": ""}):
            with self.assertRaisesRegex(ValueError, "尚未绑定"):
                water_client.status()

    def test_provider_rejection_is_not_success(self):
        with self.assertRaisesRegex(ValueError, "登录已过期"):
            water_client.checked_json('{"code":-99,"msg":"登录已过期"}'.encode())

    def test_windows_account_encryption_round_trip(self):
        with tempfile.TemporaryDirectory() as directory, patch.object(water_client, "STATE", Path(directory) / "account.bin"):
            water_client.save_local("secret-token", "123")
            self.assertEqual(water_client.load_local(), {"token": "secret-token", "device": "123"})
            self.assertNotIn(b"secret-token", water_client.STATE.read_bytes())

    def test_start_rechecks_idle_device_before_request(self):
        response = json.dumps({"code": 0}).encode()
        with patch.object(water_client, "load_local", return_value={"token": "secret", "device": "123"}), \
                patch.object(water_client, "status", return_value={"name": "饮水机", "condition": "空闲"}), \
                patch.object(water_client, "request", return_value=response) as request:
            result = water_client.start()
        self.assertIn("确认实际出水", result)
        self.assertEqual(request.call_args.args[0], "dev/start")
        self.assertEqual(request.call_args.kwargs["query"]["did"], "123")

    def test_start_rejects_busy_device_without_request(self):
        with patch.object(water_client, "load_local", return_value={"token": "secret", "device": "123"}), \
                patch.object(water_client, "status", return_value={"name": "饮水机", "condition": "正在使用或状态未知"}), \
                patch.object(water_client, "request") as request:
            with self.assertRaisesRegex(ValueError, "未发送开水请求"):
                water_client.start()
        request.assert_not_called()

    def test_stop_rejects_provider_error(self):
        response = json.dumps({"code": -1, "msg": "订单不存在"}).encode()
        with patch.object(water_client, "load_local", return_value={"token": "secret", "device": "123"}), \
                patch.object(water_client, "request", return_value=response):
            with self.assertRaisesRegex(ValueError, "订单不存在"):
                water_client.stop()


if __name__ == "__main__":
    unittest.main()

