"""WebSocket server for tests/native/wininet_websocket.c: greets, then sends every message back.

Usage: websocket_server.py PORT_FILE [CERTIFICATE KEY]

Some messages do more: "ping" is answered after a ping, "split" in fragments, "bye" closes the WebSocket, and
"drop" ends the connection.
"""
import asyncio
import base64
import hashlib
import os
import ssl
import struct
import sys

GUID = '258EAFA5-E914-47DA-95CA-C5AB0DC85B11'
TEXT, CLOSE, PING = 1, 8, 9


async def read_frame(reader):
    first, length = await reader.readexactly(2)
    assert length & 0x80, 'a client has to mask its frames'
    length &= 0x7f
    if length == 126:
        length, = struct.unpack('>H', await reader.readexactly(2))
    elif length == 127:
        length, = struct.unpack('>Q', await reader.readexactly(8))
    mask = await reader.readexactly(4)
    data = await reader.readexactly(length)
    return first >> 7, first & 15, bytes(byte ^ mask[i & 3] for i, byte in enumerate(data))


def frame(opcode, data, final=True):
    if len(data) < 126:
        length = bytes([len(data)])
    elif len(data) < 65536:
        length = b'\x7e' + struct.pack('>H', len(data))
    else:
        length = b'\x7f' + struct.pack('>Q', len(data))
    return bytes([final << 7 | opcode]) + length + data


async def serve(reader, writer):
    head = (await reader.readuntil(b'\r\n\r\n')).decode()
    headers = {name.lower(): value.strip() for name, _, value in (line.partition(':') for line in head.split('\r\n')[1:])}
    assert headers['upgrade'].lower() == 'websocket' and headers['sec-websocket-version'] == '13'
    accept = base64.b64encode(hashlib.sha1((headers['sec-websocket-key'] + GUID).encode()).digest()).decode()
    writer.write(f'HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n'
                 f'Sec-WebSocket-Accept: {accept}\r\n\r\n'.encode() + frame(TEXT, b'hello'))
    message, kind = b'', TEXT
    while True:
        await writer.drain()
        final, opcode, data = await read_frame(reader)
        if opcode == CLOSE:
            writer.write(frame(CLOSE, data))
            return
        if opcode > CLOSE:
            continue
        kind = opcode or kind
        message += data
        if not final:
            continue
        if message == b'drop':
            return
        if message == b'bye':
            writer.write(frame(CLOSE, struct.pack('>H', 1001) + b'see you'))
        elif message == b'split':
            writer.write(frame(kind, b'one ', False) + frame(0, b'', False) + frame(0, b'two ', False) + frame(0, b'three'))
        else:
            writer.write((frame(PING, b'still there?') if message == b'ping' else b'') + frame(kind, message))
        message = b''


async def client(reader, writer):
    try:
        await serve(reader, writer)
    except (asyncio.IncompleteReadError, ConnectionError):
        pass
    finally:
        writer.close()


async def main():
    context = None
    if len(sys.argv) > 2:
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(sys.argv[2], sys.argv[3])
    options = {'ssl_shutdown_timeout': 1} if context else {}
    server = await asyncio.start_server(client, '127.0.0.1', 0, ssl=context, **options)
    with open(sys.argv[1] + '.new', 'w') as file:
        file.write(str(server.sockets[0].getsockname()[1]))
    os.rename(sys.argv[1] + '.new', sys.argv[1])
    async with server:
        await server.serve_forever()


asyncio.run(main())
