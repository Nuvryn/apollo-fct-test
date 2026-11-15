"""PC-side echo verification; run while `fct run ethernet` listens."""
import argparse
import ipaddress
import os
import socket
import struct


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", default="192.168.88.210")
    parser.add_argument("--port", type=int, default=5001)
    parser.add_argument("--bind", help="PC wired IPv4, e.g. 192.168.88.10")
    args = parser.parse_args()
    if not 1 <= args.port <= 65535:
        parser.error("port must be 1..65535")
    try:
        host = str(ipaddress.IPv4Address(args.host))
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as client:
            client.settimeout(2.0)
            if args.bind:
                client.bind((str(ipaddress.IPv4Address(args.bind)), 0))
            for sequence in range(10):
                size = (64, 512, 1200)[sequence % 3]
                payload = b"APOLLO" + struct.pack("!I", sequence) + os.urandom(size - 10)
                client.sendto(payload, (host, args.port))
                reply, sender = client.recvfrom(2048)
                if sender != (host, args.port) or reply != payload:
                    raise RuntimeError(f"packet {sequence}: source or payload mismatch")
                print(f"PASS {sequence + 1}/10: {len(reply)} bytes echoed exactly")
        print("PASS: 10 payloads verified; confirm pass in serial after board summary")
    except (OSError, ValueError, RuntimeError) as error:
        parser.exit(1, f"FAIL: {error}\n")


if __name__ == "__main__":
    main()
