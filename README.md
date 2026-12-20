🎧 ESP32 Bluetooth Music Player

A Smart DIY Music Player Powered by ESP32

A feature-rich DIY music player built using the ESP32 WROOM-32 development board. This project combines SD card MP3 playback, Bluetooth audio connectivity, an OLED display, and rotary encoder controls in one compact music system.

The player supports both wired speaker output and wireless Bluetooth headphone output. It also includes a Phone Music mode, where the ESP32 works as a Bluetooth speaker.

---

📸 Project Gallery

Main Project

"Main Project" (images/main.jpg)

Second Project View

"Second Project" (images/main2.jpg)

---

✨ Features

- 🎵 MP3 music playback from Micro SD card.
- 🎧 Wireless Bluetooth headphone connectivity.
- 🔊 Wired I2S speaker output.
- 📱 Phone Music mode – ESP32 works as a Bluetooth speaker.
- 📺 128x64 OLED display interface.
- 🎛️ Rotary encoder for menu navigation and volume control.
- ⏯️ Play and pause control.
- ⏭️ Next song button.
- ⏮️ Previous track control through player interface.
- 📊 Music progress bar and playback information.
- 🔄 Automatic reconnection to saved Bluetooth headphones.
- 💾 Remembers selected mode and headphone information.

---

🔧 Working Modes

1. Music Mode

Plays MP3 files directly from the SD card through a wired I2S audio output.

2. Phone Music Mode

The ESP32 works as a Bluetooth audio receiver. Connect your smartphone to the ESP32 and stream music wirelessly.

3. Bluetooth Headphone Mode

Scans for nearby Bluetooth audio devices and allows you to connect compatible Bluetooth headphones or speakers.

4. Auto Connect Mode

Automatically reconnects to a previously saved Bluetooth audio device.

---

🛠️ Hardware Components Required

No.| Component| Quantity
1| ESP32 DevKit V1 (WROOM-32)| 1
2| 0.96-inch OLED Display (SSD1306, I2C)| 1
3| Rotary Encoder (KY-040 or compatible)| 1
4| Micro SD Card Module| 1
5| Micro SD Card| 1
6| I2S DAC / Audio Amplifier Module| 1
7| Speaker (compatible with amplifier)| 1
8| Push Button| 1
9| Jumper Wires| As required
10| 5V Regulated Power Supply| 1
11| Bluetooth Headphones / Earbuds| 1

Note: The I2S DAC/amplifier and speaker are required for wired speaker output. Bluetooth audio uses the ESP32 Bluetooth functionality.

---

📷 Hardware Gallery

1. ESP32 Development Board

"ESP32 Board" (images/hardware1.jpg)

2. OLED Display

"OLED Display" (images/hardware2.jpg)

3. Rotary Encoder

"Rotary Encoder" (images/hardware3.jpg)

4. SD Card and Audio Module

"SD Card and Audio Module" (images/hardware4.jpg)

---

🔌 Pin Connections

The following connections are based on the actual Arduino source code.

OLED Display – I2C

OLED Pin| ESP32 Pin
SDA| GPIO 21
SCL| GPIO 22
VCC| 3.3V
GND| GND

I2C Address: "0x3C"

Rotary Encoder

Encoder Pin| ESP32 Pin
CLK| GPIO 32
DT| GPIO 33
SW| GPIO 25
+| 3.3V
GND| GND

Next Song Button

Button Connection| ESP32
Signal| GPIO 26
Other Terminal| GND

Micro SD Card Module – SPI

SD Card Pin| ESP32 Pin
SCK| GPIO 18
MISO| GPIO 19
MOSI| GPIO 23
CS| GPIO 5
VCC| 3.3V
GND| GND

I2S DAC / Audio Output

I2S Signal| ESP32 Pin
BCLK| GPIO 27
LRCLK / WS| GPIO 14
DIN| GPIO 13

Connect the DAC/amplifier output to a compatible speaker according to the module specifications.

---

💻 Software Requirements

Arduino IDE Settings

- Board: ESP32 Dev Module
- ESP32 Arduino Core: 2.0.17
- Partition Scheme: Huge APP (3MB No OTA)
- Upload Speed: According to your board configuration

Required Libraries

Install the following libraries in Arduino IDE:

1. ESP8266Audio – Version 1.9.7
2. ESP32-A2DP by pschatzmann
3. Adafruit SSD1306
4. Adafruit GFX Library

Other required libraries such as SD, SPI, Wire, Preferences and Arduino core components are included with the ESP32 Arduino environment.

---

🚀 Installation & Setup

1. Install Arduino IDE.
2. Install ESP32 board support.
3. Install all required libraries.
4. Download or clone this repository.
5. Open "ESP32_Music_Rotary.ino".
6. Select ESP32 Dev Module.
7. Select Huge APP (3MB No OTA) partition scheme.
8. Connect your ESP32 to the computer.
9. Select the correct COM port.
10. Upload the code.

---

🎵 SD Card Setup

1. Format your Micro SD card with FAT32.
2. Copy your MP3 files to the root directory of the SD card.
3. Insert the SD card into the module.
4. Power on the ESP32 music player.

Example SD card structure:

SD Card/
├── Song1.mp3
├── Song2.mp3
├── Song3.mp3
└── Song4.mp3

The player reads MP3 files from the root directory.

---

🎛️ Controls

Action| Function
Rotate Encoder| Navigate menu
Short Press| Select / OK
Long Press| Go back / Return to menu
Rotate in Player| Increase / Decrease volume
Short Press in Player| Play / Pause
Next Button| Next song

---

⚙️ Technical Information

- Microcontroller: ESP32 WROOM-32
- Programming Language: C++
- Development Environment: Arduino IDE
- Audio Format: MP3
- Display Resolution: 128 × 64
- Display Communication: I2C
- SD Card Communication: SPI
- Wireless Audio: Bluetooth Classic A2DP
- Audio Output: I2S
- Settings Storage: ESP32 Preferences (NVS)

---

⚠️ Important Notes

- This project is designed for the classic ESP32 WROOM-32.
- Bluetooth Classic A2DP is required for the Bluetooth audio functionality.
- Bluetooth headphone compatibility depends on the device and A2DP support.
- Use the correct voltage for each hardware module.
- Check all wiring before powering on the device.
- A suitable I2S DAC or amplifier is required for wired speaker output.

---

📂 Repository Structure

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

❤️ Support the Project

If you like this project:

- ⭐ Star this repository.
- 🍴 Fork the repository for personal experimentation.
- Share your ideas and suggestions.
- Follow for more DIY electronics projects.

---

📜 License

This project is licensed under a custom Personal Use Only – Non-Commercial License.

You are allowed to use and modify the source code for personal and educational purposes.

Commercial use, selling, and commercial redistribution are not permitted without prior written permission from the author.

See the "LICENSE" file for complete terms.

---

👨‍💻 Author

TechWithPi

DIY Electronics | ESP32 Projects | Arduino | Embedded Systems

Made with ❤️ by TechWithPi.

If you find this project interesting, don't forget to ⭐ Star the repository!

#ESP32 #BluetoothMusicPlayer #DIYElectronics #Arduino #ESP32Projects
