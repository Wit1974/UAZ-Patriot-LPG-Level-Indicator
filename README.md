# Lucky Seven: LPG Level Indicator for the UAZ Patriot («Газомер ГБО для УАЗ Патриот»)

Прошивка и экран прибора на русском. Вопросы по проекту можно задавать по-русски.

Firmware version: **0.1.6**. Lucky Seven is an auxiliary liquefied petroleum gas (LPG) level indicator built for one UAZ Patriot. This release is based on the version the author tested in the vehicle. The public sketch has a customizable startup greeting; the measurement logic and hardware settings are unchanged. The ESP32-C3 and OTA experiments are not included.

## A note from the author

I'm not a programmer by trade. I built this gauge for my own Patriot and tested it in the vehicle. I'm sharing what worked for me in case it helps someone else build their own. AI assistants helped with the firmware, but my goal was to understand how the code works, not just get a finished sketch.

## How it started

The four LEDs on my LPG switch told me very little about how much fuel was left. I wanted a useful estimate in litres for the two tanks in my Patriot. The first breakthrough came in the kitchen: I held a DYP-L06 ultrasonic sensor against the bottom of a pot of water and watched the raw bytes in the Arduino serial monitor as the water moved. That showed me which bytes represented distance.

Then came about three months of building, road testing and revising the firmware. Bumps could make the readings jump or disappear. I tried different ways to filter them and settled on a baseline that limits sudden upward jumps and holds the last valid reading through temporary interruptions. My son designed protective housings for the sensors in KOMPAS-3D, and we printed them in flexible TPU.

Version 0.1.6 is the version that stayed on the car. The ESP32-C3 and OTA work came later and is not part of this release.

## What it does

- Reads two external ultrasonic sensor channels over UART.
- Displays an estimated level in percent, remaining fuel in litres, measured height in millimetres, and an estimate of how many litres are needed to refill.
- Shows a low-fuel warning and indicates when one or both sensor channels cannot be read.

## Hardware and sketch

- **ESP32-C6** using the Arduino-ESP32 board package.
- **SH1106 128 × 64 I²C OLED 1.3"**  using the U8g2 library.
- Two DYP-L06 ultrasonic level sensors, mounted externally.
- Open `sketch_uaz_gbo_v016_test/sketch_uaz_gbo_v016_test.ino` in Arduino IDE. The word `test` is part of the original filename.

The tank geometry and level-to-volume conversion are specific to the author's setup. Do not assume the same readings are accurate on a different tank. In one real-world refill, the gauge estimated 25 L and the pump dispensed 25.7 L. That is one observation, not an accuracy specification.

## Wiring (ESP32-C6, firmware v0.1.6)

| Connection | ESP32-C6 pin |
| --- | --- |
| OLED SDA | GPIO2 |
| OLED SCL | GPIO22 |
| Left DYP-L06 data out → ESP RX | GPIO7 |
| Left DYP-L06 trigger in ← ESP TX | GPIO6 |
| Right DYP-L06 data out → ESP RX | GPIO1 |
| Right DYP-L06 trigger in ← ESP TX | GPIO0 |
| Push button (other terminal to GND) | GPIO3 |

Use a common ground. The two sensors are polled in turn at 115200 baud. Check the supply and UART voltage levels for your exact sensor module before connecting it. Do not feed a 5 V signal directly into an ESP32-C6 GPIO.

## Customize the startup greeting

In Arduino IDE, search for `****!`. Replace only the four stars with your name and keep the quotation marks. For example, change `"****!"` to `"Alex!"`. The current display labels are in Russian.

## Photos and wiring diagrams
I plan to add photos of the finished gauge and its installation, along with a wiring diagram, in a future update.

## Safety

This is an auxiliary indicator, not a factory gauge, overfill protection device, or LPG diagnostic tool. Do not use its readings to decide how much fuel is safe to add. The project does not call for drilling, welding, or modifying the tank or its fittings.
