"""Keep reading ESP32-C3 USB logs across a reset."""

import argparse
import time

import serial


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("port", help="USB serial port, for example COM3")
    args = parser.parse_args()
    print("Waiting for", args.port, "(Ctrl+C to stop)", flush=True)
    while True:
        try:
            with serial.Serial(args.port, 115200, timeout=0.5, rtscts=False, dsrdtr=False) as connection:
                print("Serial connected", flush=True)
                while True:
                    line = connection.readline()
                    if line:
                        print(line.decode("utf-8", errors="replace"), end="", flush=True)
        except serial.SerialException:
            time.sleep(0.2)


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        print("\nStopped")
