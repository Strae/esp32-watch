# sdwriter: copy files to the microSD over the USB cable

A small app that writes files to the microSD **without taking it out of the watch**. It is installed in place of the firmware for the time of the copy, then the normal firmware goes back. It mounts the card like the BSP (1-bit SDMMC, never formatted), receives files from the USB port and checks each one with a CRC32. It writes `<file>.part` first and renames it only if the CRC matches; it deletes nothing else.

```bash
. ~/esp/esp-idf/export.sh
cd tools/sdwriter && idf.py build
esptool.py --chip esp32s3 -p /dev/ttyACM0 -b 921600 write_flash 0x20000 build/sdwriter.bin   # factory partition only

python push.py /dev/ttyACM0 --ls /                       # what is on the card
python push.py /dev/ttyACM0 ../../sdcard/lang:/lang \
    ../../../../patys-image-o-matic/dist-sd-watch/www:/www \
    ../../components/pet_app/wallpapers/sfondo.jpg:/sfondo.jpg

cd ../.. && idf.py -p /dev/ttyACM0 flash                 # the watch firmware again
```

While it runs the screen stays black. Measured speed: about 14 KB/s (461 KB in 34 s, on 2026-12-05).
