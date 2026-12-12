# 🛎️ NovaMed-NurseCall — Sistema de llamado de enfermería

![ESP32-S3](https://img.shields.io/badge/ESP32--S3-E7352C?style=flat&logo=espressif&logoColor=white) ![Arduino C++](https://img.shields.io/badge/Arduino%20C++-00979D?style=flat&logo=arduino&logoColor=white) ![HTML/JS](https://img.shields.io/badge/HTML/JS-E34F26?style=flat&logo=html5&logoColor=white) ![ThingSpeak](https://img.shields.io/badge/ThingSpeak-645AD4?style=flat&logo=mathworks&logoColor=white)

Sistema **nurse-call** desarrollado en el **Laboratorio de Sensores (Práctica 8: infrarrojo y ultrasonido)**. El paciente puede pedir ayuda con un **control remoto IR** y el sistema detecta presencia junto a la cama con un **sensor de ultrasonido**. Las alertas llegan en tiempo real a una **central de enfermería web**.

## ✨ Funcionalidades
- **Receptor IR (NEC)** con calibración del control remoto por puerto serie.
- **HC-SR04** para detección de presencia o caída cerca de la cama.
- Alertas por niveles con **LEDs verde/amarillo/rojo**, **buzzer** y **OLED**.
- **Punto de acceso WiFi** propio (`192.168.4.1`) con **servidor web asíncrono + WebSocket**.
- Reporte opcional de alertas críticas a **ThingSpeak**.

## 📁 Estructura
```
firmware/novamed_esp32_firmware/   Firmware del ESP32-S3 (~1600 líneas)
web/novamed_nurse_call.html        Interfaz de la central de enfermería
docs/                              Mapeo del control IR y guía de sustentación
```

## 🚀 Uso
1. Librerías: `ESPAsyncWebServer`, `AsyncTCP`, `ArduinoJson`, `IRremote`, `Adafruit SSD1306`.
2. Si usas ThingSpeak, cambia `TU_SSID`, `TU_PASSWORD` y `TU_API_KEY` en el firmware.
3. Conéctate a la red `NovaMed_NurseCall` y abre `http://192.168.4.1`.

---

Hecho por [Juan Esteban Artunduaga](https://github.com/JuanEstebanAG) · Bioingeniería, Universidad de Antioquia.
