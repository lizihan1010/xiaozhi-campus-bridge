"""Read a course-only copy of a CampusLife JSON backup."""

import json
import sys
from datetime import date, datetime, timedelta, timezone
from pathlib import Path


LOCAL_TIME = timezone(timedelta(hours=8))
STATE = Path(__file__).with_name(".schedule.json")
COURSE_FIELDS = ("title", "location", "teacher", "weekday", "startMinute", "endMinute", "firstWeek", "lastWeek", "weekMode", "weekList")


def import_backup(path):
    backup = json.loads(Path(path).read_text(encoding="utf-8-sig"))
    start = backup.get("termStartTimestamp")
    courses = backup.get("courses")
    if not isinstance(start, (int, float)) or start <= 0 or not isinstance(courses, list):
        raise ValueError("备份缺少有效的学期起始日期或课程列表")
    clean = []
    for item in courses:
        course = {key: item.get(key, [] if key == "weekList" else "" if key in ("title", "location", "teacher") else 0) for key in COURSE_FIELDS}
        if not course["title"] or course["weekday"] not in range(1, 8) or not 0 <= course["startMinute"] < course["endMinute"] <= 1440:
            raise ValueError("备份中存在无效课程")
        clean.append(course)
    output = {"termStartTimestamp": start, "courses": clean}
    STATE.write_text(json.dumps(output, ensure_ascii=False, indent=2), encoding="utf-8")
    return len(clean)


def load():
    if not STATE.exists():
        raise ValueError("尚未导入课表。请在江财生活台生成 JSON 备份，再在电脑运行 schedule.py import 备份路径")
    return json.loads(STATE.read_text(encoding="utf-8"))


def week_number(day, start_timestamp):
    start = datetime.fromtimestamp(start_timestamp, LOCAL_TIME).date()
    monday = start - timedelta(days=start.weekday())
    return max(0, (day - monday).days // 7 + 1)


def classes_on(day, data):
    week = week_number(day, data["termStartTimestamp"])
    if week == 0:
        return week, []
    result = []
    for course in data["courses"]:
        if course["weekday"] != day.isoweekday():
            continue
        weeks = course.get("weekList") or []
        if weeks:
            active = week in weeks
        else:
            mode = course.get("weekMode", 0)
            active = course["firstWeek"] <= week <= course["lastWeek"] and (mode == 0 or mode == 1 and week % 2 == 1 or mode == 2 and week % 2 == 0)
        if active:
            result.append(course)
    return week, sorted(result, key=lambda item: item["startMinute"])


def describe(course):
    start, end = course["startMinute"], course["endMinute"]
    place = f"，地点{course['location']}" if course.get("location") else ""
    return f"{start // 60:02d}:{start % 60:02d}至{end // 60:02d}:{end % 60:02d} {course['title']}{place}"


def day_summary(day, data=None):
    data = data or load()
    week, courses = classes_on(day, data)
    if not courses:
        return f"{day.isoformat()}第{week}周，没有安排课程。"
    return f"{day.isoformat()}第{week}周，共{len(courses)}节：" + "；".join(map(describe, courses)) + "。"


def next_summary(now=None, data=None):
    now = now or datetime.now(LOCAL_TIME)
    data = data or load()
    for offset in range(21):
        day = now.date() + timedelta(days=offset)
        _, courses = classes_on(day, data)
        for course in courses:
            start = datetime.combine(day, datetime.min.time(), LOCAL_TIME) + timedelta(minutes=course["startMinute"])
            if start > now:
                return f"下一节课是{day.isoformat()} {describe(course)}。"
    return "未来三周没有查到下一节课。"


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "import":
        print(f"已导入 {import_backup(sys.argv[2])} 门课程；待办和笔记未保存。")
    elif len(sys.argv) == 2 and sys.argv[1] == "today":
        print(day_summary(datetime.now(LOCAL_TIME).date()))
    elif len(sys.argv) == 2 and sys.argv[1] == "next":
        print(next_summary())
    else:
        raise SystemExit("用法: schedule.py import 备份路径 | today | next")

