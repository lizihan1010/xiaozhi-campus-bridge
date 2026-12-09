"""MCP tools for the XiaoZhi campus bridge.

Device mutations remain unavailable until account binding and a separate
confirmation path have been implemented and verified on real hardware.
"""

from mcp.server.fastmcp import FastMCP
from water_client import status as water_status
from shower_client import status as shower_status
from schedule import LOCAL_TIME, day_summary, next_summary
from datetime import date, datetime


mcp = FastMCP("Jiangcai Campus Life")


@mcp.tool()
def campus_integration_status() -> str:
    """Check whether campus water and shower integrations are ready."""
    try:
        result = water_status()
        water = f"饮水机只读查询可用，当前状态：{result['condition']}。"
    except Exception:
        water = "饮水机尚未完成电脑端登录与绑定，或当前查询失败。"
    try:
        result = shower_status()
        shower = f"洗浴设备只读查询可用，当前状态：{result['condition']}。"
    except Exception:
        shower = "洗浴设备尚未完成电脑端登录与绑定，或当前查询失败。"
    return f"{water}{shower}语音开水、关水均未启用。"


@mcp.tool()
def campus_water_status() -> str:
    """Query the bound Hui Shenghuo 798 water dispenser state (read-only)."""
    try:
        result = water_status()
        return f"{result['name']}：{result['condition']}。本工具不会开水或扣费。"
    except Exception as exc:
        return f"饮水机状态暂不可查：{exc}"


@mcp.tool()
def campus_shower_status() -> str:
    """Query the bound Zhu Li Sheng Huo shower device state (read-only)."""
    try:
        result = shower_status()
        location = f"，位置：{result['location']}" if result["location"] else ""
        return f"{result['name']}：{result['condition']}{location}。本工具不会开水或扣费。"
    except Exception as exc:
        return f"洗浴设备状态暂不可查：{exc}"


@mcp.tool()
def campus_today_classes() -> str:
    """Read today's actual CampusLife timetable, including week rules and locations."""
    try:
        return day_summary(datetime.now(LOCAL_TIME).date())
    except Exception as exc:
        return f"课表暂不可查：{exc}"


@mcp.tool()
def campus_classes_on(day: str) -> str:
    """Read CampusLife classes on an ISO date (YYYY-MM-DD)."""
    try:
        return day_summary(date.fromisoformat(day))
    except Exception as exc:
        return f"课表暂不可查：{exc}"


@mcp.tool()
def campus_next_class() -> str:
    """Read the next upcoming CampusLife class and its location."""
    try:
        return next_summary()
    except Exception as exc:
        return f"课表暂不可查：{exc}"


if __name__ == "__main__":
    mcp.run(transport="stdio")

