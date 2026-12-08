# A3T4 – Control de la tira WS2812B desde el celular a través de la nube

Práctica de la materia **Teoría y práctica del IoT de sistemas embebidos** (TecNM – Instituto Tecnológico de Nuevo León).
Autor: **Erick Alberto Lugo García**

Un celular abre una página web con cinco botones. Cada botón publica un comando en el
broker MQTT público de **HiveMQ** (la nube). Un **ESP32** suscrito a ese tópico recibe el
comando y cambia la animación de una tira de 60 LEDs WS2812B. Su estado se publica de
regreso para que la página lo muestre.

```
Celular (página web) ──WSS 8884──▶ broker.hivemq.com ──TCP 1883──▶ ESP32 ──GPIO16──▶ Tira WS2812B
        ▲                                   │
        └────────── estado / online ────────┘
```

## Comandos

| Comando | Nombre | Efecto |
|---------|--------|--------|
| **B** | Reversa | Parpadean los primeros y últimos 15 LEDs en blanco |
| **I** | Intermitentes | Parpadean los primeros y últimos 15 LEDs en ámbar |
| **L** | Izquierda | Dos LEDs ámbar recorren la tira hacia la izquierda |
| **R** | Derecha | Dos LEDs ámbar recorren la tira hacia la derecha |
| **S** | Alto | Primeros y últimos 15 LEDs encendidos en rojo |

Estado por defecto: **animación RGB** (arcoíris). Enviar de nuevo el comando activo lo desactiva
y regresa a RGB. Los comandos también se pueden escribir en el monitor serie.

## Tópicos MQTT

| Tópico | Dirección | Contenido |
|--------|-----------|-----------|
| `itnl/22481482/a3t4/cmd` | celular → ESP32 | Letra del comando |
| `itnl/22481482/a3t4/estado` | ESP32 → celular (retenido) | `{"modo":"I","nombre":"Intermitentes"}` |
| `itnl/22481482/a3t4/online` | ESP32 → celular (retenido, último deseo) | `1` en línea / `0` desconectado |

## Tareas de FreeRTOS (ESP32)

| Tarea | Núcleo | Prioridad | Función |
|-------|--------|-----------|---------|
| tareaAnimacion | 1 | 2 | Dibuja un cuadro cada 20 ms según el modo recibido por la cola |
| tareaRed | 0 | 1 | WiFi, MQTT, comandos de la nube y del monitor serie |
| tareaMonitor | 0 | 1 | Reporta modo, conexión y pila libre cada 5 s |

## Estructura

```
A3T4_IoT_WS2812B/
├── src/main.cpp        # programa del ESP32
├── include/config.h    # WiFi, broker, tópicos, tira, tiempos y tareas
├── platformio.ini      # tarjeta esp32dev + FastLED + PubSubClient
├── diagram.json        # circuito para el simulador Wokwi
├── wokwi.toml          # Wokwi dentro de VS Code
├── wokwi/              # los mismos archivos listos para wokwi.com
└── docs/               # página web del celular (GitHub Pages)
    ├── index.html
    └── mqtt.min.js     # librería MQTT.js 5.17.0 (licencia MIT)
```

## Cómo ejecutarlo

### 1. Simular el ESP32 en wokwi.com
1. Entra a https://wokwi.com, crea un proyecto **ESP32** (Arduino).
2. Reemplaza `sketch.ino` y `diagram.json` con los de la carpeta `wokwi/`.
3. Agrega un archivo nuevo `config.h` y pega el de `wokwi/config.h`.
4. En **Library Manager** agrega `FastLED` y `PubSubClient` (o pega `libraries.txt`).
5. Presiona ▶. En el monitor serie debe aparecer `MQTT conectado`.

### 2. Publicar la página en GitHub Pages
1. Sube el proyecto a GitHub.
2. En el repositorio: **Settings → Pages → Branch: main / folder: /docs → Save**.
3. Abre en el celular `https://ericklugo196-netizen.github.io/A3T4_IoT_WS2812B/`.

### 3. Con un ESP32 físico (opcional)
Cambia `WIFI_SSID`, `WIFI_PASS` y `WIFI_CANAL 0` en `include/config.h`, conecta DIN de la
tira al GPIO16 y carga con `pio run -t upload`.
