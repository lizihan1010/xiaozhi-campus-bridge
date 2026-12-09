"""MCP tools for the XiaoZhi campus bridge.

Opening water always requires a physical confirmation click on this computer.
"""

from mcp.server.fastmcp import FastMCP
from water_client import status as water_status, start as water_start, stop as water_stop
from shower_client import status as shower_status
from shower_control import prepare as shower_prepare, start as shower_start, stop as shower_stop
from local_confirmation import approved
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
    return f"{water}{shower}开水需在电脑上点击确认；设备实际动作和账单需本人核对。"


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
def campus_water_start() -> str:
    """Start water only on explicit user request and after a physical PC confirmation click."""
    try:
        before = water_status()
        if before["condition"] != "空闲":
            return f"饮水机当前为{before['condition']}，未发送开水请求。"
        if not approved(f"确认在 {before['name']} 开始接水？可能产生费用。请在设备旁核对。"):
            return "电脑端未确认，未发送开水请求。"
        return water_start()
    except Exception as exc:
        return f"开始接水结果未确认：{exc}。请检查设备，勿重复开水。"


@mcp.tool()
def campus_water_stop() -> str:
    """End water on explicit user request; keep emergency stop immediately available."""
    try:
        return water_stop()
    except Exception as exc:
        return f"结束接水结果未确认：{exc}。请在设备旁确认停止出水并核对账单。"


@mcp.tool()
def campus_shower_prepare() -> str:
    """Check bound shower device, cloud channel, balance, charges and orders without opening water."""
    try:
        plan = shower_prepare()
        if plan.get("running_order"):
            return "这台洗浴设备已有进行中的订单，可以请求关水；不会重复开水。"
        return (f"{plan['name']}，位置{plan['location'] or '未返回'}，账户余额 ¥{plan['balance']}，"
                f"预扣费 ¥{plan['prepaid']}。{plan['warning']}开水时还需在电脑上点击确认。")
    except Exception as exc:
        return f"洗浴设备暂不能开水：{exc}"


@mcp.tool()
def campus_shower_start() -> str:
    """Start shower only on explicit user request and after a physical PC confirmation click."""
    try:
        plan = shower_prepare()
        if plan.get("running_order"):
            return "已有进行中的洗浴订单，未重复开水；可以请求关水。"
        message = (f"确认在 {plan['location'] or plan['name']} 开始洗澡？"
                   f"预扣费 ¥{plan['prepaid']}，余额 ¥{plan['balance']}。{plan['warning']}")
        if not approved(message):
            return "电脑端未确认，未发送开水请求。"
        return shower_start(plan)
    except Exception as exc:
        return f"洗澡开水结果未确认：{exc}。请检查设备与订单，勿重复开水。"


@mcp.tool()
def campus_shower_stop() -> str:
    """End the current shower order on explicit user request; never require a confirmation click to stop."""
    try:
        return shower_stop()
    except Exception as exc:
        return f"洗澡关水结果未确认：{exc}。请立即检查设备，必要时用住理生活关水。"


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

