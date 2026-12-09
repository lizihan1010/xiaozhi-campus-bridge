import asyncio
import unittest
from unittest.mock import patch

import connect


class ClosedSocket:
    async def __aenter__(self):
        return self

    async def __aexit__(self, *args):
        return False

    async def __aiter__(self):
        if False:
            yield ""


class IdleProcess:
    def __init__(self):
        self.returncode = None
        self.closed = asyncio.Event()
        self.stdout = self

    async def readline(self):
        await self.closed.wait()
        return b""

    def terminate(self):
        self.returncode = 0
        self.closed.set()

    async def wait(self):
        await self.closed.wait()


class RetryReached(Exception):
    pass


class RelayTest(unittest.IsolatedAsyncioTestCase):
    def test_speaker_id_probe_checks_only_rpc_metadata(self):
        self.assertTrue(connect.has_speaker_id({"params": {"_meta": {"speakerId": "id-1"}}}))
        self.assertFalse(connect.has_speaker_id({"params": {"arguments": {"speakerId": "id-1"}}}))
        self.assertFalse(connect.has_speaker_id({"params": {"_meta": {"speakerName": "A"}}}))

    async def test_clean_socket_close_reaches_retry(self):
        process = IdleProcess()

        async def create_process(*args, **kwargs):
            return process

        async def stop_before_delay(seconds):
            raise RetryReached

        with patch.object(connect.websockets, "connect", return_value=ClosedSocket()), \
                patch.object(connect.asyncio, "create_subprocess_exec", side_effect=create_process), \
                patch.object(connect.asyncio, "sleep", side_effect=stop_before_delay):
            with self.assertRaises(RetryReached):
                await asyncio.wait_for(connect.relay("wss://example.invalid"), timeout=0.2)
        self.assertEqual(process.returncode, 0)


if __name__ == "__main__":
    unittest.main()

