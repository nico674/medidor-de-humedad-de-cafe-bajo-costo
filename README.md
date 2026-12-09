# medidor-de-humedad-de-cafe-bajo-costo
Medidor de humedad de café pergamino de bajo costo basado en ESP32, sensor capacitivo y telemetría MQTT. PCB fresada en CNC, carcasa 3D y GUI web con calibración remota. Proyecto desarrollado bajo la metodología CDIO.

# 📡 Servidor MQTT IoT con Docker y Túneles (`~/app`)

![Docker](https://shields.io)
![Eclipse Mosquitto](https://shields.io)
![Cloudflare](https://shields.io)
![ESP32](https://shields.io)

> Guía rápida y automatizada para desplegar un broker **Eclipse Mosquitto** en contenedores y exponerlo a internet sin abrir puertos en el router, trabajando directamente desde la carpeta **`~/app usando tunel`**.

---

## 🏗️ Arquitectura de Conexión

Así es como se comunican tus dispositivos y tu interfaz web con el servidor local:

```text
  [ 🌐 Interfaz Web ] ──(WSS / HTTPS)──▶ [ ☁️ Cloudflare Tunnel ] ──▶ Puerto 9001 ┐
                                                                                   ├──▶ [ 🐳 Mosquitto ]
  [ 🔌 ESP32 / IoT  ] ──(TCP / MQTT )──▶ [ 🔗 Pinggy Tunnel     ] ──▶ Puerto 1883 ┘
```
