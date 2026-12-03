import can
import time
import struct
import platform
import os
import glob

# 0x201: uint32 pack voltage in mV, LITTLE endian, bytes 0-3
# 0x320: int32 pack current in mA, BIG endian, bytes 0-3 (negative = charging)

BITRATE = 500000
CAN_ID_PACK_VOLTAGE = 0x201
CAN_ID_PACK_CURRENT = 0x320
PERIOD_S = 0.2

#Checks system and tries to find a CAN interface
def _try_bus(channel, interface):
    try:
        bus = can.interface.Bus(channel=channel, interface=interface, bitrate=BITRATE)
        print(f"Using CAN interface={interface} channel={channel}")
        return bus
    except Exception as e:
        print(f"  skip {interface}/{channel}: {e}")
        return None

def select_can_interface():
    env_iface = os.environ.get("CAN_INTERFACE")
    env_channel = os.environ.get("CAN_CHANNEL")
    if env_iface and env_channel:
        bus = _try_bus(env_channel, env_iface)
        if bus is not None:
            return bus
        raise RuntimeError(f"Failed to open CAN_INTERFACE={env_iface} CAN_CHANNEL={env_channel}")

    system = platform.system()

    if system == "Windows":
        candidates = [
            ("PCAN_USBBUS1", "pcan"),
            ("COM3", "slcan"),
        ]
    elif system == "Darwin":  #for mac
        candidates = [
            ("PCAN_USBBUS1", "pcan"), 
        ]
        # slcan 
        for port in sorted(glob.glob("/dev/cu.usbmodem*") + glob.glob("/dev/cu.usbserial*")):
            candidates.append((port, "slcan"))
    else:  # Linux
        candidates = [
            ("can0", "socketcan"),
            ("PCAN_USBBUS1", "pcan"),
            ("/dev/ttyACM0", "slcan"),
        ]

    for channel, interface in candidates:
        bus = _try_bus(channel, interface)
        if bus is not None:
            return bus

    raise RuntimeError(
        "No CAN adapter found. Plug in your adapter, or set:\n"
        "  CAN_INTERFACE=pcan CAN_CHANNEL=PCAN_USBBUS1\n"
        "  CAN_INTERFACE=slcan CAN_CHANNEL=/dev/cu.usbmodemXXXX\n"
        "  CAN_INTERFACE=socketcan CAN_CHANNEL=can0"
    )


def send_message(can_id, data, isextended_id=False):
    message = can.Message(arbitration_id=can_id, data=data, is_extended_id=isextended_id)
    try:
        bus.send(message)
        #print(f"Message sent on CANID {can_id}:{data}")
    except can.CanError as e:
        print(f"Message NOT sent {e}")


def ramp(v_start, v_end, current_a, seconds):
    # send voltage from v_start --> v_end at a fixed current, over a period of time (s).
    steps = int(seconds / PERIOD_S)
    for i in range(steps):
        v = v_start + (v_end - v_start) * i / max(steps - 1, 1)
        send_message(CAN_ID_PACK_VOLTAGE, list(struct.pack("<I", int(v * 1000))) + [0] * 4)
        send_message(CAN_ID_PACK_CURRENT, list(struct.pack(">i", int(current_a * 1000))) + [0] * 4)
        time.sleep(PERIOD_S)


if __name__ == "__main__":
    with select_can_interface() as bus:
        print("\nResting at full pack (134 V, 0 A) - Expected SOC ~100%")
        ramp(134.0, 134.0, 0.0, 3)

        print("\nDischarging 134 V -> 100 V at 20 A - SOC should drop")
        ramp(134.0, 100.0, 20.0, 15)

        print("\nCharging 100 V -> 120 V at -10 A - SOC should rise")
        ramp(100.0, 120.0, -10.0, 10)

        print("\nStopping messages for 3 s")
        time.sleep(3)

        print("\nCharging at 120 V, 0 A")
        ramp(100.0, 120.0, -10.0, 10)

        print("\nDischarging 134 V -> 100 V at 20 A - SOC should drop")
        ramp(120.0, 90.0, 20.0, 15)

        print("Test completed")