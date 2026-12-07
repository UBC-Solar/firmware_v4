# Memorator Configs

Tools for the **Kvaser Memorator Pro 2xHS v2**, the CAN logger that records the bus to its SD card and sends the RTC timestamp (`0x300`) on the bus.

| Folder | What it is |
|---|---|
| [`sendRTC/`](sendRTC/README.md) | t program that sends the Memorator's clock on CAN, plus how to configure and load it |
| [`syncRTC/`](syncRTC/SYNC_RTC.md) | Script to set the Memorator's clock to your PC's clock |

# Installing Kvaser on Linux

## 1. Download packages:
Install the following (Latest version) and unzip them: 
- [Kvaser Linux Drivers and SDK](https://kvaser.com/single-download/?download_id=1011691524): 
- [Kvaser Linux SDK Library](https://kvaser.com/single-download/?download_id=1011691636): 


## 2. Build and install the driver (linuxcan)
```
cd linuxcan
make
sudo make install
```

## 3. Build and install the SDK libraries (kvlibsdk)
Do this **after** linuxcan.
```
cd kvlibsdk
make
sudo make install
```

## 4. Install the Python package
Run from this folder (`firmware_v4/tools/Memorator_configs`). This creates a `.venv/` here, which git ignores.
```
python3 -m venv .venv
source .venv/bin/activate
pip install canlib
```
