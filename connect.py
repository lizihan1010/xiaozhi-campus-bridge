"""Connect a local MCP stdio server to the official XiaoZhi MCP endpoint."""

import asyncio
import os
import sys
from pathlib import Path
from urllib.parse import urlparse

import websockets


async def relay(endpoint: str) -> None:
    while True:
        process = None
        try:
            async with websockets.connect(endpoint, max_size=2**20) as socket:
                print("已连接小智 MCP 接入点；等待工具发现和语音调用。", flush=True)
                process = await asyncio.create_subprocess_exec(
                    sys.executable,
                    "-u",
                    str(Path(__file__).with_name("campus_tools.py")),
                    stdin=asyncio.subprocess.PIPE,
                    stdout=asyncio.subprocess.PIPE,
                    stderr=asyncio.subprocess.DEVNULL,
                )

                async def from_xiaozhi() -> None:
                    async for message in socket:
                        if not isinstance(message, str):
                            continue
                        process.stdin.write(message.encode("utf-8") + b"\n")
                        await process.stdin.drain()

                async def to_xiaozhi() -> None:
                    while line := await process.stdout.readline():
                        await socket.send(line.decode("utf-8").rstrip("\r\n"))

                await asyncio.gather(from_xiaozhi(), to_xiaozhi())
        except (OSError, websockets.WebSocketException) as exc:
            print(f"连接中断：{type(exc).__name__}；5 秒后重试", file=sys.stderr)
        finally:
            if process is not None and process.returncode is None:
                process.terminate()
                await process.wait()
        await asyncio.sleep(5)


def main() -> None:
    endpoint = os.environ.get("XIAOZHI_MCP_ENDPOINT", "")
    parsed = urlparse(endpoint)
    if parsed.scheme != "wss" or parsed.hostname != "api.xiaozhi.me":
        raise SystemExit("请设置从 xiaozhi.me 控制台复制的官方 wss MCP 接入点")
    asyncio.run(relay(endpoint))


if __name__ == "__main__":
    main()

