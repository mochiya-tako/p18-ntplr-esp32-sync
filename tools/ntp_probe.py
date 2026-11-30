"""One-shot NTP diagnostic; never changes the host clock. Python standard library."""
import argparse
import json
import socket
import struct
import time

EPOCH = 2208988800


def timestamp(value):
    seconds = int(value) + EPOCH
    return struct.pack('!II', seconds & 0xffffffff, int((value % 1) * 2**32))


def unpack_timestamp(raw, pivot):
    seconds, fraction = struct.unpack('!II', raw)
    # Select era nearest to host time, including the 2036 wrap.
    era = round((pivot + EPOCH - seconds) / 2**32)
    return seconds + era * 2**32 - EPOCH + fraction / 2**32


def decode(data, request_stamp, t1, t4):
    if len(data) < 48:
        raise ValueError('short NTP packet')
    leap, version, mode = data[0] >> 6, (data[0] >> 3) & 7, data[0] & 7
    if version not in (3, 4) or mode != 4:
        raise ValueError('unexpected version or mode')
    if data[24:32] != request_stamp:
        raise ValueError('originate timestamp mismatch')
    stratum = data[1]
    if stratum == 0:
        raise ValueError('Kiss-o-Death: ' + repr(data[12:16]))
    if leap == 3 or not 1 <= stratum <= 15:
        raise ValueError('server is unsynchronized')
    if data[32:40] == bytes(8) or data[40:48] == bytes(8):
        raise ValueError('missing server timestamps')
    t2 = unpack_timestamp(data[32:40], t4)
    t3 = unpack_timestamp(data[40:48], t4)
    if t3 < t2:
        raise ValueError('transmit precedes receive')
    return {'stratum': stratum, 'leap': leap,
            'offset_ms': ((t2 - t1) + (t3 - t4)) * 500,
            'delay_ms': ((t4 - t1) - (t3 - t2)) * 1000,
            'root_dispersion_ms': struct.unpack('!I', data[8:12])[0] / 65536 * 1000}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('host')
    parser.add_argument('--port', type=int, default=123)
    args = parser.parse_args()
    try:
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
            sock.settimeout(3)
            sock.connect((args.host, args.port))
            t1 = time.time()
            start = time.monotonic()
            stamp = timestamp(t1)
            packet = bytearray(48)
            packet[0] = 0x23
            packet[40:48] = stamp
            sock.send(packet)
            data = sock.recv(4096)
            elapsed = time.monotonic() - start
            t4 = t1 + elapsed
            if abs(time.time() - t4) > .05:
                raise ValueError('host clock changed during query')
            print(json.dumps(decode(data, stamp, t1, t4), indent=2))
    except (OSError, ValueError) as error:
        parser.exit(1, str(error) + '\n')


if __name__ == '__main__':
    main()
