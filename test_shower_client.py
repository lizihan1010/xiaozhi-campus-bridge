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
            shower_client.save_local({"key": "secret"}, "42")
            self.assertEqual(shower_client.load_local()["session"]["key"], "secret")
            self.assertNotIn(b"secret", shower_client.STATE.read_bytes())


if __name__ == "__main__":
    unittest.main()

