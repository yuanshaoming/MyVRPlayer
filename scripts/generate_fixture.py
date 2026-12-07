#!/usr/bin/env python3
"""Generate sparse 20-hour PCM WAV/RF64 with pulses at known positions."""
import argparse
import math
from pathlib import Path
import struct


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--hours", type=float, default=20)
    parser.add_argument("--rate", type=int, default=16000)
    parser.add_argument("--rf64", action="store_true")
    parser.add_argument("--demo", action="store_true", help="生成 3 分钟连续声音活动演示文件")
    args = parser.parse_args()
    if args.hours <= 0 or args.rate < 1000:
        parser.error("时长必须大于零，采样率至少为 1000 Hz")
    frames = int((180 if args.demo else args.hours * 3600) * args.rate)
    data_size = frames * 2
    fmt = b"fmt " + struct.pack("<IHHIIHH", 16, 1, 1, args.rate, args.rate * 2, 2, 16)
    if args.rf64:
        header = b"RF64\xff\xff\xff\xffWAVEds64" + struct.pack("<IQQQI", 28, data_size + 72, data_size, frames, 0)
        header += fmt + b"data\xff\xff\xff\xff"
    else:
        if data_size + 36 > 0xffffffff:
            parser.error("普通 RIFF 无法表达该大小，请加 --rf64")
        header = b"RIFF" + struct.pack("<I", data_size + 36) + b"WAVE" + fmt + b"data" + struct.pack("<I", data_size)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open("xb") as file:
        file.write(header)
        file.seek(len(header) + data_size - 1)
        file.write(b"\0")
        if args.demo:
            for second in range(180):
                block = bytearray()
                for i in range(args.rate):
                    t = second + i / args.rate
                    active = int(t / 7) % 4 != 0
                    envelope = (0.12 + 0.65 * math.sin(t * 2.1) ** 2) if active else 0.002
                    value = envelope * (0.7 * math.sin(t * 2 * math.pi * 220) + 0.3 * math.sin(t * 2 * math.pi * 347))
                    block += struct.pack("<h", int(value * 32767))
                file.seek(len(header) + second * args.rate * 2)
                file.write(block)
        else:
            positions = [args.rate // 2, frames // 2 + args.rate // 2, frames - args.rate // 2]
            for frame in positions:
                file.seek(len(header) + frame * 2)
                file.write(struct.pack("<h", 24576) * min(args.rate // 100, frames - frame))
    print(f"{args.output.resolve()}: {frames / args.rate / 3600:g} h, {args.output.stat().st_size:,} bytes (sparse)")


if __name__ == "__main__":
    main()
