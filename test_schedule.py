import json
import tempfile
import unittest
from datetime import date, datetime, timedelta, timezone
from pathlib import Path
from unittest.mock import patch

import schedule


class ScheduleTests(unittest.TestCase):
    def setUp(self):
        self.start = datetime(2026, 9, 7, tzinfo=timezone(timedelta(hours=8))).timestamp()
        self.data = {"termStartTimestamp": self.start, "courses": [
            {"title": "程序设计基础", "location": "麦一教1503", "teacher": "", "weekday": 2,
             "startMinute": 480, "endMinute": 570, "firstWeek": 4, "lastWeek": 14,
             "weekMode": 0, "weekList": []},
            {"title": "晨读", "location": "麦一教1207", "teacher": "", "weekday": 2,
             "startMinute": 430, "endMinute": 460, "firstWeek": 1, "lastWeek": 20,
             "weekMode": 0, "weekList": []},
        ]}

    def test_week_number_and_order(self):
        day = date(2026, 11, 24)
        week, courses = schedule.classes_on(day, self.data)
        self.assertEqual(week, 12)
        self.assertEqual([item["title"] for item in courses], ["晨读", "程序设计基础"])

    def test_next_class_skips_started_class(self):
        now = datetime(2026, 11, 24, 8, 30, tzinfo=schedule.LOCAL_TIME)
        self.assertNotIn("程序设计基础", schedule.next_summary(now, self.data))

    def test_exact_week_list_overrides_range(self):
        self.data["courses"][0]["weekList"] = [4, 14]
        _, courses = schedule.classes_on(date(2026, 11, 24), self.data)
        self.assertEqual([item["title"] for item in courses], ["晨读"])

    def test_import_drops_tasks_notes_and_bindings(self):
        source = dict(self.data, tasks=[{"title": "私人待办"}], notes=[{"content": "私密笔记"}], bindings=[{"chaoxingName": "课程"}])
        with tempfile.TemporaryDirectory() as directory, patch.object(schedule, "STATE", Path(directory) / "schedule.json"):
            backup = Path(directory) / "backup.json"
            backup.write_text(json.dumps(source), encoding="utf-8")
            self.assertEqual(schedule.import_backup(backup), 2)
            saved = schedule.STATE.read_text(encoding="utf-8")
            self.assertNotIn("私人待办", saved)
            self.assertNotIn("私密笔记", saved)
            self.assertNotIn("bindings", saved)


if __name__ == "__main__":
    unittest.main()

