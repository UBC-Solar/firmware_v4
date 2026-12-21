import can
import time
import struct
import platform
import os
import glob


BITRATE = 500000
CAN_ID_PACK_VOLTAGE = 0x201         # pack voltage in  mV
CAN_ID_PACK_CURRENT = 0x320         # pacj current in mA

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


class SOCTest:
    def __init__(self, bus):
        self.bus = bus
        self.prevswitch = 0

    def run_test(self):
        print("\nFull pack, resting")
        self.script_send_full_soc(self.bus)

        print("\nDischarging - SOC should drop")
        self.script_send_discharging_soc(self.bus)

        print("\nCharging - SOC should rise")
        self.script_send_charging_soc(self.bus)

        print("\nCurrent paused 3s - SOC timeout warning expected")
        self.script_test_current_timeout(self.bus)

        print("\nVoltage paused 3s - SOC timeout warning expected")
        self.script_test_volt_timeout(self.bus)

    def script_send_full_soc(self, can_bus):
        """Send voltage and current signals for a full soc."""
        current = 0
        voltage = 130000

        for _ in range(40):
            current_ma = int(current) & 0xFFFFFFFF
            send_message(CAN_ID_PACK_CURRENT, [(current_ma >> 24) & 0xFF, (current_ma >> 16) & 0xFF, (current_ma >> 8) & 0xFF, current_ma & 0xFF])
            voltage_mv = int(voltage)           # bit shifting because voltage value (mv) is too big
            send_message(CAN_ID_PACK_VOLTAGE, [voltage_mv & 0xFF, (voltage_mv >> 8) & 0xFF, (voltage_mv >> 16) & 0xFF, (voltage_mv >> 24) & 0xFF])
            time.sleep(0.250)

    def script_send_discharging_soc(self, can_bus):
        """Send current and voltage for discharging soc."""
        current = 20000        # note that SOC current units are mA
        voltage = 130000        # note that SOC voltage units are mV
        voltage_step = (voltage - 100000) / 40

        for _ in range(40):
            current_ma = int(current) & 0xFFFFFFFF
            send_message(CAN_ID_PACK_CURRENT, [(current_ma >> 24) & 0xFF, (current_ma >> 16) & 0xFF, (current_ma >> 8) & 0xFF, current_ma & 0xFF])
            voltage_mv = int(voltage)
            send_message(CAN_ID_PACK_VOLTAGE, [voltage_mv & 0xFF, (voltage_mv >> 8) & 0xFF, (voltage_mv >> 16) & 0xFF, (voltage_mv >> 24) & 0xFF])
            voltage -= voltage_step
            time.sleep(0.250)

    def script_send_charging_soc(self, can_bus):
        """Send current and voltage for charging soc."""
        current = -10000
        voltage = 100000      
        voltage_step = (voltage - 130000) / 40

        for _ in range(40):
            current_ma = int(current) & 0xFFFFFFFF 
            send_message(CAN_ID_PACK_CURRENT, [(current_ma >> 24) & 0xFF, (current_ma >> 16) & 0xFF, (current_ma >> 8) & 0xFF, current_ma & 0xFF])
            voltage_mv = int(voltage)
            send_message(CAN_ID_PACK_VOLTAGE, [voltage_mv & 0xFF, (voltage_mv >> 8) & 0xFF, (voltage_mv >> 16) & 0xFF, (voltage_mv >> 24) & 0xFF])
            voltage -= voltage_step
            time.sleep(0.250)

# NOTE ON SOC WARNING LATCHING --> TEST VOLT AND CURRENT TIMEOUT ONE AT A TIME  

    def script_test_current_timeout(self, can_bus):
        """Pause current readings for 3s. Should trigger SOC timeout"""
        voltage = 100000
        voltage_step = (voltage - 130000) / 12

        for _ in range(12):
            voltage_mv = int(voltage)
            send_message(CAN_ID_PACK_VOLTAGE, [voltage_mv & 0xFF, (voltage_mv >> 8) & 0xFF, (voltage_mv >> 16) & 0xFF, (voltage_mv >> 24) & 0xFF])
            voltage -= voltage_step
            time.sleep(0.250)

    def script_test_volt_timeout(self, can_bus):
        """Pause voltage readings for 3s. Should trigger SOC timeout"""
        current = 10000

        for _ in range(12):
            current_ma = int(current) & 0xFFFFFFFF  
            send_message(CAN_ID_PACK_CURRENT, [(current_ma >> 24) & 0xFF, (current_ma >> 16) & 0xFF, (current_ma >> 8) & 0xFF, current_ma & 0xFF])
            time.sleep(0.250)


if(__name__ == "__main__"):
    with select_can_interface() as bus:
        print("CAN bus initialized")
        soc_test = SOCTest(bus)

        soc_test.run_test()
        print("Test completed")