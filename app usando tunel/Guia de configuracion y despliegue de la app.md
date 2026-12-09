# 🚀 Guía de Despliegue: Servidor MQTT (Docker + Cloudflare Tunnel)

Esta guía explica cómo configurar y desplegar un broker **Eclipse Mosquitto** en Docker con soporte para **MQTT estándar (puerto 1883)** y **WebSockets (puerto 9001)**, además de preparar el cliente de **Cloudflare Tunnel (`cloudflared`)** para exponer el servicio.

---

## 📋 Requisitos Previos

* Sistema operativo Linux o entorno **Google Cloud Shell**.
* **Docker** instalado y en ejecución.
* Acceso a internet para descargar la imagen de Mosquitto y el binario de `cloudflared`.

---

## 🛠️ Instalación y Configuración Paso a Paso

### 1. Crear el directorio del proyecto
Crea una carpeta dedicada para almacenar la configuración y los binarios necesarios:

```bash
mkdir -p ~/servidor-mqtt
cd ~/servidor-mqtt
```

### 2. Generar el archivo de configuración (`mosquitto.conf`)
Crea el archivo `mosquitto.conf` habilitando el puerto `1883` para dispositivos IoT (como ESP32) y el puerto `9001` mediante WebSockets para interfaces web:

```bash
cat << 'CONF' > ~/servidor-mqtt/mosquitto.conf
listener 1883 0.0.0.0
allow_anonymous true
listener 9001 0.0.0.0
protocol websockets
allow_anonymous true
CONF
```

> **Nota:** `allow_anonymous true` permite conexiones sin usuario ni contraseña. Si vas a llevar este proyecto a producción, se recomienda configurar autenticación.

### 3. Desplegar el contenedor de Mosquitto en Docker
Elimina cualquier contenedor previo con el mismo nombre (si existe) y levanta una instancia limpia en segundo plano:

```bash
docker rm -f mi-servidor-mqtt 2>/dev/null

docker run -d --name mi-servidor-mqtt --restart always \
  -p 1883:1883 -p 9001:9001 \
  -v ~/servidor-mqtt/mosquitto.conf:/mosquitto/config/mosquitto.conf \
  eclipse-mosquitto >/dev/null
```
# Comandos de ayuda
docker logs mi-servidor-mqtt

printf "listener 1883 0.0.0.0\nallow_anonymous true\n\nlistener 9001 0.0.0.0\nprotocol websockets\nallow_anonymous true\n" > ~/servidor-mqtt/mosquitto.conf && docker restart mi-servidor-mqtt && sleep 2 && docker logs mi-servidor-mqtt

 docker ps --format "table {{.Names}}\t{{.Status}}\t{{.Ports}}" && docker logs --tail 10 mi-servidor-mqtt

Verifica que el contenedor esté corriendo correctamente:

```bash
docker ps
```

### 4. Descargar e instalar `cloudflared y pinggy`
Verifica si el binario de Cloudflare Tunnel ya existe en la carpeta; si no, descárgalo y asígnale permisos de ejecución:

'''
curl -L "https://github.com/cloudflare/cloudflared/releases/latest/download/cloudflared-linux-amd64" -o cloudflared && chmod +x cloudflared && ./cloudflared tunnel --url http://localhost:9001


ssh -p 443 -R0:localhost:1883 tcp@a.pinggy.io

'''

al ejecutarlos le van a dar una dirección para que se conecte

---

## 🌐 Exponer los Servicios (Túneles)

Una vez completados los pasos anteriores, puedes abrir los túneles hacia tus puertos locales:

* **Para la interfaz web (WebSockets - Puerto 9001):**
  ```bash
  ~/servidor-mqtt/cloudflared tunnel --url http://localhost:9001
  ```

* **Para microcontroladores / ESP32 (TCP - Puerto 1883):**
  ```bash
  ssh -p 443 -R0:localhost:1883 tcp@a.pinggy.io
  ```

---

## el siguiente script automático le va ayudar a desplegar la app

```
cat << 'EOF' > ~/iniciar_mqtt.sh
#!/bin/bash

mkdir -p ~/servidor-mqtt
cd ~/servidor-mqtt

# 1. Verificar si mosquitto.conf ya existe; si no, crearlo
if [ -f ~/servidor-mqtt/mosquitto.conf ]; then
    echo "[OK] Configuración mosquitto.conf ya existe."
else
    echo "[CREANDO] Generando mosquitto.conf..."
    cat << 'CONF' > ~/servidor-mqtt/mosquitto.conf
listener 1883 0.0.0.0
allow_anonymous true
listener 9001 0.0.0.0
protocol websockets
allow_anonymous true
CONF
fi

# 2. Verificar si el contenedor Docker está corriendo, detenido o no existe
if [ "$(docker ps -q -f name=^mi-servidor-mqtt$)" ]; then
    echo "[OK] Contenedor mi-servidor-mqtt ya está corriendo."
elif [ "$(docker ps -aq -f name=^mi-servidor-mqtt$)" ]; then
    echo "[INICIANDO] El contenedor ya existía detenido. Encendiendo..."
    docker start mi-servidor-mqtt >/dev/null
else
    echo "[CREANDO] Instalando y arrancando contenedor mi-servidor-mqtt..."
    docker run -d --name mi-servidor-mqtt --restart always \
      -p 1883:1883 -p 9001:9001 \
      -v ~/servidor-mqtt/mosquitto.conf:/mosquitto/config/mosquitto.conf \
      eclipse-mosquitto >/dev/null
fi

# 3. Verificar binario de cloudflared
if [ -x ~/servidor-mqtt/cloudflared ]; then
    echo "[OK] Binario cloudflared ya está instalado."
else
    echo "[DESCARGANDO] Instalando cloudflared..."
    curl -sL https://github.com/cloudflare/cloudflared/releases/latest/download/cloudflared-linux-amd64 -o ~/servidor-mqtt/cloudflared
    chmod +x ~/servidor-mqtt/cloudflared
fi

# 4. Renovar túneles (siempre se abren nuevos al ejecutar el script)
pkill -f "cloudflared tunnel" 2>/dev/null
pkill -f "tcp@a.pinggy.io" 2>/dev/null
sleep 1

nohup ~/servidor-mqtt/cloudflared tunnel --url http://localhost:9001 > ~/servidor-mqtt/cf.log 2>&1 &
nohup ssh -t -p 443 -o StrictHostKeyChecking=no -o ServerAliveInterval=30 -R0:localhost:1883 tcp@a.pinggy.io > ~/servidor-mqtt/pinggy.log 2>&1 &

echo "Abriendo túneles (8 segundos)..."
sleep 8

URL_WEB=$(grep -oE 'https://[a-zA-Z0-9-]+\.trycloudflare\.com' ~/servidor-mqtt/cf.log | head -n 1)
HOST_WEB=${URL_WEB#https://}
URL_ESP=$(grep -oE 'tcp://[a-zA-Z0-9.-]+:[0-9]+' ~/servidor-mqtt/pinggy.log | head -n 1)
HOST_ESP=$(echo "$URL_ESP" | sed -E 's|tcp://([^:]+):([0-9]+)|\1|')
PORT_ESP=$(echo "$URL_ESP" | sed -E 's|tcp://([^:]+):([0-9]+)|\2|')

echo ""
echo "=========================================================="
echo "  CREDENCIALES ACTIVAS"
echo "=========================================================="
echo "1. INTERFAZ WEB (index.html):"
echo "   Host: ${HOST_WEB:-'Revisa cat ~/servidor-mqtt/cf.log'}"
echo ""
echo "2. ESP32 (Arduino IDE):"
echo "   const char* mqtt_broker = \"${HOST_ESP:-'Revisa cat ~/servidor-mqtt/pinggy.log'}\";"
echo "   const int   mqtt_port   = ${PORT_ESP:-'0'};"
echo "=========================================================="
EOF
chmod +x ~/iniciar_mqtt.sh
```
