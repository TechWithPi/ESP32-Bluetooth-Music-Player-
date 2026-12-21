ESP32 Bluetooth Music Player

A DIY Digital Music Player with Bluetooth Audio, SD Card Playback and Rotary Encoder Control

An ESP32-based music player designed to bring together local MP3 playback and wireless audio in a single compact system.

The project uses an ESP32 WROOM-32, OLED display, rotary encoder and Micro SD card to provide a simple interface for browsing and controlling music. It supports playback through a wired I2S audio output as well as compatible Bluetooth headphones and speakers.

It also includes a Phone Music mode, allowing the ESP32 to work as a Bluetooth audio receiver for a smartphone.

---

Project Overview

The main idea behind this project was to build a standalone music player without depending on a smartphone for local music playback.

The ESP32 handles the audio processing, display interface, user input and Bluetooth communication. Music files are read from a Micro SD card, while the rotary encoder provides navigation and playback control.

The interface is displayed on a 128×64 OLED screen, showing the available options and playback information.

Project Gallery

Main Project

### Main Project

<img src="images/IMG_20261217_161450_248.jpg"
     alt="ESP32 Bluetooth Music Player"
     width="250">

Project Overview – Second View

<img src="images/IMG_20261217_161450_357.jpg"
     alt="ESP32 Bluetooth Music Player"
     width="250">
---

Features

- MP3 playback directly from a Micro SD card.
- Bluetooth audio output to compatible wireless headphones and speakers.
- Phone Music mode with Bluetooth audio reception.
- Wired audio output through an I2S DAC or amplifier.
- 128×64 OLED display with a custom graphical interface.
- Rotary encoder for menu navigation and volume adjustment.
- Play and pause functionality.
- Next-track control.
- Track information and scrolling titles.
- Playback progress bar and elapsed-time display.
- Volume level indicator.
- Automatic playback on startup in speaker mode.
- Saved settings and Bluetooth device information using ESP32 Preferences.

---

Operating Modes

The project includes four main menu options.

1. Music

Plays MP3 files stored on the Micro SD card through the wired I2S audio output.

2. Phone Music

Turns the ESP32 into a Bluetooth audio receiver. Connect a smartphone and stream audio to the ESP32.

3. Bluetooth

Allows the music player to scan for compatible Bluetooth audio devices and connect to a selected headphone or speaker for SD card playback.

4. Headphones

Provides an automatic connection mode for a previously saved Bluetooth audio device.

---

Hardware Requirements

The following components are used in this project.

Component| Quantity
ESP32 DevKit V1 (WROOM-32)| 1
0.96-inch OLED Display (SSD1306)| 1
Rotary Encoder (KY-040)| 1
Micro SD Card Module| 1
Micro SD Card| 1
I2S DAC / Audio Amplifier| 1
Compatible Speaker| 1
Push Button| 1
Jumper Wires| As required
5V Regulated Power Supply| 1
Bluetooth Headphones / Speaker| 1

Note: Bluetooth headphones are used for wireless playback. A compatible I2S DAC or amplifier is needed for wired speaker output.

Hardware Reference Images

ESP32 Development Board

![ESP32 Bluetooth Music Player](images/Screenshot_20261221_101940_Video Player.jpg) 

OLED Display

"OLED Display" (images/hardware2.jpg)

Rotary Encoder

"Rotary Encoder" (images/hardware3.jpg)

SD Card and Audio Module

"SD Card and Audio Module" (images/hardware4.jpg)

---

Circuit Connections

The following GPIO assignments are taken from the project source code.

OLED Display – I2C

OLED Pin| ESP32 GPIO
SDA| GPIO 21
SCL| GPIO 22
VCC| 3.3V
GND| GND

I2C Address: "0x3C"

Rotary Encoder

Encoder Pin| ESP32 GPIO
CLK| GPIO 32
DT| GPIO 33
SW| GPIO 25
VCC| 3.3V
GND| GND

Next Song Button

Connection| ESP32 GPIO
Signal| GPIO 26
Other terminal| GND

Micro SD Card Module – SPI

SD Pin| ESP32 GPIO
SCK| GPIO 18
MISO| GPIO 19
MOSI| GPIO 23
CS| GPIO 5
VCC| 3.3V
GND| GND

I2S Audio Output

I2S Signal| ESP32 GPIO
BCLK| GPIO 27
LRCLK / WS| GPIO 14
DOUT| GPIO 13

Connect the I2S signals to the corresponding inputs of your compatible DAC or amplifier module.

Check the module's voltage requirements before connecting the power supply.

---

Software & Development Environment

The project is developed using Arduino IDE and the ESP32 Arduino framework.

Board Configuration

Setting| Configuration
Board| ESP32 Dev Module
Microcontroller| ESP32 WROOM-32
Arduino ESP32 Core| 2.0.17
Partition Scheme| Huge APP (3MB No OTA)
Programming Language| C++

Required Libraries

Install the following libraries before compiling the project:

- ESP8266Audio – 1.9.7
- ESP32-A2DP by pschatzmann
- Adafruit SSD1306
- Adafruit GFX Library

The project also uses standard ESP32 and Arduino libraries, including SD, SPI, Wire and Preferences.

---

Installation & Upload

Follow these steps to get the project running.

1. Install Arduino IDE on your computer.
2. Install ESP32 board support.
3. Install the required libraries.
4. Download or clone this repository.
5. Open "ESP32_Music_Rotary.ino".
6. Select ESP32 Dev Module.
7. Select Huge APP (3MB No OTA) as the partition scheme.
8. Connect the ESP32 to your computer using USB.
9. Select the correct COM port.
10. Compile and upload the sketch.

After uploading, restart the ESP32 and check the OLED display.

---

SD Card Configuration

Format the Micro SD card using FAT32 and place your MP3 files in the root directory.

Example:

SD Card/
├── Song1.mp3
├── Song2.mp3
├── Song3.mp3
└── Song4.mp3

Insert the card into the SD card module before powering on the music player.

The project is configured to support up to 120 tracks.

---

User Controls

The rotary encoder is used for menu navigation and playback control.

Input| Function
Rotate encoder| Navigate menu
Short press| Select / Confirm
Long press| Go back
Rotate in player| Adjust volume
Short press in player| Play / Pause
Next button| Play next track

The controls change according to the currently selected operating mode.

---

Technical Details

Parameter| Details
Main Controller| ESP32 WROOM-32
Display| SSD1306 OLED
Display Resolution| 128 × 64
Audio Format| MP3
Storage| Micro SD
Storage Interface| SPI
Display Interface| I2C
Audio Interface| I2S
Wireless Audio| Bluetooth Classic A2DP
Settings Storage| ESP32 Preferences / NVS
Development Environment| Arduino IDE

---

Troubleshooting

OLED display is not working

- Check SDA and SCL connections.
- Verify the I2C address.
- Check the display power supply.

SD card is not detected

- Format the card with FAT32.
- Check SPI wiring and CS connection.
- Verify the SD card module voltage requirements.

Bluetooth headphones are not connecting

- Make sure the headphones support Bluetooth Classic A2DP.
- Keep the headphones in pairing mode.
- Check that the headphones are not already connected to another device.

Audio is distorted or unstable

- Check the audio module connections.
- Verify the power supply.
- Use a compatible I2S DAC or amplifier.

---

Repository Structure

ESP32-Bluetooth-Music-Player/
│
├── ESP32_Music_Rotary.ino
├── README.md
├── LICENSE
│
└── images/
    ├── main.jpg
    ├── main2.jpg
    ├── hardware1.jpg
    ├── hardware2.jpg
    ├── hardware3.jpg
    └── hardware4.jpg

---

License

This project is shared under a Personal Use Only – Non-Commercial License.

You may use and modify the source code for personal and educational purposes. Commercial use, selling and commercial redistribution are not permitted without prior written permission from the author.

Please read the "LICENSE" file for the complete terms.

---

Author

TechWithPi

An electronics and embedded systems project developed by TechWithPi.

Thank you for checking out this project. If you find it useful, consider starring the repository.

Built with ESP32, curiosity and a passion for electronics.
