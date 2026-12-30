# SPDX-License-Identifier: GPL-3.0-only
"""Local Lyra test receiver for LumiShare. Never advertises or scans.

Only the phone's Express proxy negotiation and accept/reject behavior are
simulated. Uses anDrop's Receiver, Control, Inbox and block validation over
actual UDP and TCP sockets. No files, directories or external identities.
"""
import asyncio
from contextlib import asynccontextmanager
import secrets
import socket
from types import SimpleNamespace

from cryptography.hazmat.primitives.ciphers.aead import AESGCM
from lyra_control import Control, fields, message
from lyra_express import Express, choice, node, number, value
from lyra_receiver import Inbox, Receiver, manifest, read_block
from lyra_session import LOCAL, require

HOST = '127.0.0.1'


async def _serve(udp, dev, scenario):
    loop = asyncio.get_running_loop()
    packet, caller = await loop.sock_recvfrom(udp, 65535)
    require(caller[0] == HOST, 'loopback_only')
    udp.connect(caller)
    control = Control(udp)
    await control.input(packet)
    session = Receiver(control)
    await session.accept_service(secrets.token_bytes(4), b'Lab receiver', lambda _: None)

    proxy = Express(session)
    init = fields(await proxy.read(5))
    require(init.get(2) == LOCAL, 'local_channel')
    proxy.channel = 7
    await proxy.write(6, message((2, proxy.channel), (3, 0)))
    inbox = Inbox(session)
    inbox.lane = proxy
    inbox.serial = 1
    key = secrets.token_bytes(16)
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as listener:
        listener.bind((HOST, 0))
        listener.setblocking(False)
        listener.listen(1)
        await proxy.post(choice(1, number(3, listener.getsockname()[1]), node(5, 4, key),
                                node(1, 5, b'\x01')))
        offer = await inbox.request(1)
        name, size, identity, _ = manifest(offer)
        require(name == 'SAMPLE.JPG' and 0 < size <= 1024 * 1024, 'test_sample_only')
        client, addr = await loop.sock_accept(listener)

    try:
        require(addr[0] == HOST, 'local_lane')
        reader, writer = await asyncio.open_connection(sock=client)
    except BaseException:
        client.close()
        raise
    try:
        reject = scenario == 'reject'
        await inbox.respond(2, offer, int(reject))
        if reject:
            require(await reader.read(1) == b'', 'unauthorized_payload')
            return
        row = await proxy.event(3)
        require(value(row, 1, 3) == 1 and value(row, 4, 5) == name.encode()
                and value(row, 5, 5) == identity
                and value(row, 2, 4) == size.to_bytes(8, 'big'), 'wrong_manifest')
        await proxy.post(choice(4, number(1, 1), number(2, 1)))
        cipher = AESGCM(key)
        payload = bytearray()
        while True:
            block = await read_block(reader, cipher, 1, len(payload), size - len(payload))
            if not block:
                break
            payload.extend(block)
        require(len(payload) == size, 'wrong_length')
        dev.received = bytes(payload)
        await proxy.post(choice(5, number(1, 1), number(2, 1)))
        end = await inbox.request(7)
        require(end.get(2) == offer.get(3), 'wrong_task')
        await inbox.respond(8, end, int(scenario == 'no_receipt'))
    finally:
        writer.close()
        await writer.wait_closed()


@asynccontextmanager
async def peer(scenario='accept'):
    """Use dev.port for loopback. Await dev.task before checking dev.received.

    'no_receipt' returns a negative completion response after receiving all
    bytes. 'reject' responds negatively before the sender may send any bytes.
    """
    if scenario not in ('accept', 'reject', 'no_receipt'):
        raise ValueError('Unsupported test scenario')
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as udp:
        udp.bind((HOST, 0))
        udp.setblocking(False)
        dev = SimpleNamespace(port=udp.getsockname()[1], received=b'')
        dev.task = asyncio.create_task(asyncio.wait_for(_serve(udp, dev, scenario), 12))
        try:
            yield dev
        finally:
            if not dev.task.done():
                dev.task.cancel()
            try:
                await dev.task
            except asyncio.CancelledError:
                if not dev.task.cancelled():
                    raise
