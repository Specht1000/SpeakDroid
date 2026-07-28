# 🤖 SpeakDroid

An embedded Battle Droid voice assistant running on the **ESP32-S3-Korvo-2**, developed using **ESP-IDF** and **ESP-SR**.

SpeakDroid combines offline speech recognition, wake-word detection, audio playback, RGB LED control, physical buttons, and a modular firmware architecture to create an interactive voice-controlled embedded system.

---

# Features

- 🎤 Offline wake-word detection ("Hi ESP")
- 🧠 MultiNet speech command recognition
- 🔊 Battle Droid audio responses
- 💡 24-pixel WS2812B RGB LED ring
- 🎛 Physical button support
- 🎚 Volume control
- 💻 Serial command interface
- ⚡ ESP32-S3 optimized firmware
- 🔄 Modular software architecture
- 📦 ESP-IDF Component Manager support

---

# Hardware

- ESP32-S3-Korvo-2
- 24x WS2812B LED Ring
- On-board microphones
- On-board speaker
- Audio Codec
- Push Buttons
- USB Serial

---

# Software Stack

| Component | Version |
|-----------|----------|
| ESP-IDF | 5.5.4 |
| ESP-SR | 2.4.6 |
| ESP Codec Dev | 1.1.0 |
| FreeRTOS | Built-in |
| ESP-DSP | 1.8.0 |
| DL FFT | 0.6.0 |

---

# Architecture

```
                +------------------+
                |   Microphones    |
                +--------+---------+
                         |
                         |
                 ESP-SR Audio Front-End
                         |
                         |
                    WakeNet (Hi ESP)
                         |
                         |
                MultiNet Speech Model
                         |
          +--------------+--------------+
          |                             |
          |                             |
      Command Queue                 LED Feedback
          |                             |
          |                             |
     Audio Playback                 WS2812 Ring
          |
          |
      Speaker Output
```

---

# Project Structure

```
SpeakDroid_Korvo
│
├── main
│   ├── audio
│   ├── buttons
│   ├── commands
│   ├── led
│   ├── voice
│   ├── assets
│   ├── include
│   ├── main.c
│   └── CMakeLists.txt
│
├── managed_components
│
├── sdkconfig
├── CMakeLists.txt
└── dependencies.lock
```

---

# Voice Pipeline

```
Microphones

↓

Audio Front-End

↓

WakeNet

↓

MultiNet

↓

Confidence Filter

↓

Command Queue

↓

Audio Response
```

---

# Voice Commands

Current implemented commands:

| Command | Action |
|----------|---------|
| Hi Droid | Greeting |
| Attack | Battle response |
| Stop | Stop response |
| Status | System response |
| Roger Roger | Battle Droid phrase |
| What Was That | Audio response |
| Oh No | Audio response |
| Ouch | Audio response |
| Astro Droid | Audio response |
| Random Sound | Random playback |

---

# AI

SpeakDroid uses two neural models from **ESP-SR**.

## WakeNet

Responsible for detecting

```
Hi ESP
```

Once detected:

- WakeNet is disabled
- Green LED feedback
- Wake sound
- Permanent command mode

---

## MultiNet

Responsible for recognizing predefined speech commands.

Unlike Whisper or Speech-to-Text models, MultiNet performs **closed vocabulary command recognition**.

---

# Confidence Filter

```
Confidence >= 0.55

↓

Execute immediately
```

```
0.14 <= Confidence < 0.55

↓

Store candidate

↓

Need 3 confirmations

↓

Execute
```

```
Confidence < 0.14

↓

Ignore
```

This significantly reduces false positives.

---

# Audio System

Twenty Battle Droid WAV files are embedded directly into firmware using

```
EMBED_FILES
```

During compilation ESP-IDF automatically creates linker symbols.

The firmware locates the PCM chunk dynamically before playback.

---

# LED Feedback

| Color | Meaning |
|---------|----------|
| 🟢 Green | Wake detected |
| 🟠 Orange | Waiting confirmation |
| 🔴 Red | Alert / Attack |
| ⚫ Off | Idle |

---

# Buttons

| Button | Function |
|----------|-----------|
| PLAY | Random sound |
| VOL+ | Increase volume |
| VOL- | Decrease volume |
| SET | Reserved |
| REC | Reserved |
| MUTE | Reserved |

---

# Build

```
idf.py build
```

Flash

```
idf.py -p COM6 flash
```

Monitor

```
idf.py monitor
```

---

# Required ESP-IDF

```
ESP-IDF 5.5.4
```

---

# Dependencies

```
espressif/esp-sr
espressif/esp_codec_dev
esp-dsp
dl_fft
cJSON
```

---

# Future Improvements

- Better command recognition
- Custom CNN keyword spotting
- BLE support
- Wi-Fi support
- MQTT integration
- OTA updates
- Mobile application
- LED animations
- Motor control
- Autonomous droid behaviors
- TensorFlow Lite Micro support
- Dynamic audio responses
- Text-to-Speech integration

---

# Author

**Guilherme Specht**

Computer Engineer

Polytech Montpellier

PUCRS

Rivinnov

---

# License

This project is intended for educational and research purposes.
