"""
Set the Memorator's RTC to your PC's clock. 

Check how far off the clock is
python syncRTC.py --check 

Sync the clock
python syncRTC.py 
"""

import argparse
import datetime
import time

from canlib import EAN, Device, canlib, kvmlib


def open_memorator():
    ean = canlib.ChannelData(0).card_upc_no
    dev = Device.find(ean=EAN(ean))
    return kvmlib.openDevice(dev.channel_number())


def print_offset(memo):
    # The memorator stores data in full seconds
    # Wait until the last second and add 0.05 as a safety margin
    time.sleep(1 - time.time() % 1 + 0.05)
    # Get current time and drop decimals
    pc_now = datetime.datetime.now().replace(microsecond=0)
    memo_now = memo.rtc
    offset = (memo_now - pc_now).total_seconds()
    print(f"PC:        {pc_now}")
    print(f"Memorator: {memo_now}")
    print(f"Offset:    {offset:+.0f} s (Memorator minus PC)")


def sync(memo):
    # Wait for the start of the next whole second, then write it
    time.sleep(1 - time.time() % 1)
    memo.rtc = datetime.datetime.now()


def main():
    parser = argparse.ArgumentParser(description="Sync the Memorator RTC to the PC clock")
    parser.add_argument("--check", action="store_true", help="only print the offset, don't set the clock")
    args = parser.parse_args()

    with open_memorator() as memo:
        print("Before:")
        print_offset(memo)
        if args.check:
            return
        sync(memo)
        print("\nAfter:")
        print_offset(memo)


if __name__ == "__main__":
    main()
