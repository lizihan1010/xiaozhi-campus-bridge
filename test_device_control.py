import unittest
from unittest.mock import patch

import campus_tools
import local_confirmation
import shower_control


SESSION = {"base": "https://pm.whxinna.com/", "key": "secret", "user_id": "9",
           "identitycode": "2", "pid": "3", "appid": "4"}
COMMON = {name: SESSION[name] for name in ("user_id", "identitycode", "pid", "appid")}
DEVICE = {"device_id": 42, "device_name": "宿舍淋浴", "device_type": 0,
          "status": 0, "consume_status": 1, "net_type": 1, "group_id": 5}
PROFILE = {"balance": "20", "ChargeRules": [{"device_type": 0, "device_group_id": 5, "charge_money": "5"}]}
CONFIG = {"bath_enable": 1, "minimum_consume_balance": "2", "network_selection": 0}


class DeviceControlTests(unittest.TestCase):
    def test_payment_diagnosis_only_reports_balance_gate(self):
        with patch.object(shower_control, "context", return_value=(SESSION, "42", COMMON)), \
                patch.object(shower_control, "query", side_effect=[DEVICE, PROFILE, CONFIG]):
            result = shower_control.diagnose_payment_gate()
        self.assertEqual(result, {"账户余额": "20", "学校最低余额": "2",
                                  "低余额允许继续": False, "设备空闲": True})
        self.assertNotIn("secret", str(result))

    def test_shower_prepare_blocks_pending_bills(self):
        results = [DEVICE, None, PROFILE, CONFIG, [{"order_id": "old"}]]
        with patch.object(shower_control, "context", return_value=(SESSION, "42", COMMON)), \
                patch.object(shower_control, "query", side_effect=results):
            with self.assertRaisesRegex(ValueError, "待支付订单"):
                shower_control.prepare()

    def test_shower_start_does_not_duplicate_running_order(self):
        with patch.object(shower_control, "prepare", return_value={"running_order": "old"}), \
                patch.object(shower_control, "query") as query:
            result = shower_control.start({})
        self.assertIn("勿重复", result)
        query.assert_not_called()

    def test_shower_start_rejects_changed_charge_before_order(self):
        expected = {"name": "宿舍淋浴", "location": "A栋", "channel": 1, "prepaid": "5", "balance": "20", "warning": ""}
        changed = dict(expected, prepaid="8")
        with patch.object(shower_control, "prepare", return_value=changed), \
                patch.object(shower_control, "query") as query:
            with self.assertRaisesRegex(ValueError, "已变化"):
                shower_control.start(expected)
        query.assert_not_called()

    def test_shower_stop_never_ends_another_device(self):
        with patch.object(shower_control, "context", return_value=(SESSION, "42", COMMON)), \
                patch.object(shower_control, "running_order", return_value={"order_id": "one", "device_id": "99"}), \
                patch.object(shower_control, "query") as query:
            with self.assertRaisesRegex(ValueError, "另一台设备"):
                shower_control.stop()
        query.assert_not_called()

    def test_water_starts_without_pc_confirmation_when_idle(self):
        with patch.object(campus_tools, "water_status", return_value={"name": "饮水机", "condition": "空闲"}), \
                patch.object(campus_tools, "water_start", return_value="已发送") as start:
            result = campus_tools.campus_water_start()
        self.assertEqual("已发送", result)
        start.assert_called_once_with()

    def test_water_does_not_start_when_busy(self):
        with patch.object(campus_tools, "water_status", return_value={"name": "饮水机", "condition": "正在使用"}), \
                patch.object(campus_tools, "water_start") as start:
            result = campus_tools.campus_water_start()
        self.assertIn("未发送", result)
        start.assert_not_called()

    def test_shower_starts_without_pc_confirmation_after_prepare(self):
        plan = {"name": "宿舍淋浴", "location": "A栋", "prepaid": "5", "balance": "20", "warning": ""}
        with patch.object(campus_tools, "shower_prepare", return_value=plan), \
                patch.object(campus_tools, "shower_start", return_value="已发送") as start:
            result = campus_tools.campus_shower_start()
        self.assertEqual("已发送", result)
        start.assert_called_once_with(plan)

    def test_zero_shower_balance_is_not_reported_as_a_block(self):
        plan = {"name": "洗浴设备", "location": "宿舍", "prepaid": "1", "balance": "0", "warning": ""}
        with patch.object(campus_tools, "shower_prepare", return_value=plan):
            result = campus_tools.campus_shower_prepare()
        self.assertIn("开水预检查已通过", result)
        self.assertIn("余额为零本身不代表不能开水", result)

    def test_confirmation_timeout_denies_control(self):
        import subprocess

        with patch.object(local_confirmation.subprocess, "run", side_effect=subprocess.TimeoutExpired("powershell", 60)):
            self.assertFalse(local_confirmation.approved("test"))


if __name__ == "__main__":
    unittest.main()

