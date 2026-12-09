# medidor-de-humedad-de-cafe-bajo-costo
Medidor de humedad de café pergamino de bajo costo basado en ESP32, sensor capacitivo y telemetría MQTT. PCB fresada en CNC, carcasa 3D y GUI web con calibración remota. Proyecto desarrollado bajo la metodología CDIO.

# 📡 Servidor MQTT IoT con Docker y Túneles (`~/app`)

![Docker](https://img.shields.io/badge/Docker-2496ED?style=for-the-badge&logo=docker&logoColor=white)
![Mosquitto](https://img.shields.io/badge/Mosquitto-3C5280?style=for-the-badge&logo=eclipsemosquitto&logoColor=white)
![Cloudflare](https://img.shields.io/badge/Cloudflare%20Tunnel-F38020?style=for-the-badge&logo=cloudflare&logoColor=white)
![ESP32](https://img.shields.io/badge/ESP32-E7352C?style=for-the-badge&logo=espressif&logoColor=white)

> Guía rápida y automatizada para desplegar un broker **Eclipse Mosquitto** en contenedores y exponerlo a internet sin abrir puertos en el router, trabajando directamente desde la carpeta **`~/app usando tunel`**.

---

## 🏗️ Arquitectura de Conexión

Así es como se comunican tus dispositivos y tu interfaz web con el servidor local:

```text
  [ 🌐 Interfaz Web ] ──(WSS / HTTPS)──▶ [ ☁️ Cloudflare Tunnel ] ──▶ Puerto 9001 ┐
                                                                                   ├──▶ [ 🐳 Mosquitto ]
  [ 🔌 ESP32 / IoT  ] ──(TCP / MQTT )──▶ [ 🔗 Pinggy Tunnel     ] ──▶ Puerto 1883 ┘
```
