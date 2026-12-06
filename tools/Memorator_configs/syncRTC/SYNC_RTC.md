# Syncing the Memorator Clock

## What you need
- CANlib and the `canlib` Python package installed (see [README.md](README.md#setting-up-canlib-on-linux-and-windows))
- The Memorator plugged into your PC over USB
- No other app connected to the Memorator (close Memorator Config Tool)

## Steps
1. Check your computer time is synced

   **Linux:** run in terminal:
   ```
   timedatectl
   ``` 
   and confirm `System clock synchronized: yes`
   
   **Windows:** Settings → Time & language → Date & time → **Sync now**
2. **Check how far off the Memorator is** (changes nothing):
   ```
   python syncRTC.py --check
   ```
   It prints the PC time, the Memorator time, and the offset in seconds.
3. **Sync the clock:**
   ```
   python syncRTC.py
   ```
   It prints the offset before and after. "After" should be `+0 s`.
4. **Unplug the USB** to put the Memorator back in logging mode.