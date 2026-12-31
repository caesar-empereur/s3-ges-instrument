# S3 DRIVE USB tools for Windows 10/11 (64-bit)

Keep all files together in the updater folder. The tools run offline with Windows
PowerShell 5.1 and .NET Framework. If your PC blocks scripts or dynamic
compilation, contact your administrator.

## Update the firmware

Park the vehicle first. A full update replaces the software, images and
audio. It erases settings, pairings, calibration, fault logs and unsaved
trips. Export any fault logs you need before updating. There is no automatic
rollback. The wrong image may prevent the instrument from starting.

1. Obtain esp32s3-21-amoled-ges-enc.bin for your exact model from the manufacturer.
   Put the file next to update-firmware.bat
   and double-click the script, or drop the BIN file onto it.
2. Check the file path and build ID. Close serial monitors and connect the
   instrument directly to your PC with a USB data cable.
3. Enter the list number or port name (for example, COM47) and press Enter.
   Type R to refresh the list or press Enter with no input to exit.
4. Check the model and port. Type Y and press Enter to start. Any other
   input cancels the update.
5. Keep the instrument powered, leave USB connected and keep the PC awake.
   If you accidentally select text in the console, press Esc to clear the
   selection. Wait for [Success]. Press Q to exit the monitor before
   disconnecting USB.

For later updates, replace esp32s3-21-amoled-ges-enc.bin with the new file.

## Batch updates

Use update-batch.bat only with previously provisioned instruments of the
same model and key batch. The tool cannot identify the encryption key.
Use a separately powered data hub. Close all serial monitors and disconnect
unrelated boards. The full erase warning above applies to every selected unit.

- Review the listed ports and serial numbers. R refreshes. Enter cancels.
- Type UPDATE ALL to start all listed units, or UPDATE 1,3,COM48 for a subset.
- Up to ten units run at once. Wait for the final summary before unplugging.
  Each PASS requires startup and asset verification. A results file is saved
  in the Windows temporary folder. Check failed units individually.

## Recovery

If USB communication stops, the tool tries to reconnect to the same device
and rewrite the unfinished section. Wait for a result before taking action.

- If writing failed, turn the instrument fully off. Hold BOOT while
  reconnecting USB and powering on, then release BOOT. If available, you
  can instead hold BOOT, press and release RESET, then release BOOT.
  Run the updater again with the same full image. It starts from the beginning.
- If writing finished but startup was not confirmed, check the display.
  If it stays blank for 45 seconds, disconnect USB, turn the instrument
  fully off with the power button, wait 5 seconds and restart without
  holding BOOT. If the problem persists, send support a screenshot.

## Monitor the instrument

Connect USB and run monitor.bat to view live logs such as frame rate,
motion sensor and GPS data. A single instrument is selected automatically.
If several are connected, select a port. Press Q to release the port before
updating. Monitoring requires no BIN file and does not start an update.

## Export fault logs

1. Park the vehicle, keep the instrument powered and connect the USB data
   cable. Close monitor.bat and other serial tools.
2. Run export-fault-log.bat. Select the port if prompted. Wait for Exported.
3. Send the S3-faults-YYYYMMDD-HHmmss-fff.txt file to support. Include the
   screen you were using and what happened. The tool saves the report next
   to the script or on the desktop if that folder is not writable.

The tool reads up to four recent fault summaries without restarting,
updating or clearing the instrument. Zero records means none are currently
stored. No SD card or BIN file is needed. Export requires compatible
firmware, a running diagnostic service and an available serial port.
