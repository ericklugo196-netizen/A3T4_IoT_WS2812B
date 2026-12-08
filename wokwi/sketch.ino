/**
 * @file    main.cpp
 * @brief   Control de una tira WS2812B desde el celular a través de la nube.
 *
 * Un celular publica comandos en un broker MQTT público (HiveMQ). El ESP32
 * está suscrito a ese tópico, interpreta el comando y cambia la animación
 * de la tira. El estado actual se publica de regreso para que la página del
 * celular lo muestre.
 *
 *  Comando | Efecto
 *  --------|-------------------------------------------------------------
 *    B     | Reversa: parpadean los primeros y últimos 15 LEDs en blanco
 *    I     | Intermitentes: parpadean los primeros y últimos 15 en ámbar
 *    L     | Izquierda: dos LEDs ámbar recorren la tira hacia la izquierda
 *    R     | Derecha: dos LEDs ámbar recorren la tira hacia la derecha
 *    S     | Alto: los primeros y últimos 15 LEDs encendidos en rojo
 *  (otra vez el mismo comando) -> regresa al estado por defecto: RGB
 *
 * Tareas de FreeRTOS (el ESP32 ya trae FreeRTOS integrado):
 *  - tareaRed       (núcleo 0, prioridad 1): WiFi, MQTT y comandos por serie.
 *  - tareaAnimacion (núcleo 1, prioridad 2): dibuja un cuadro cada 20 ms.
 *  - tareaMonitor   (núcleo 0, prioridad 1): reporta el estado cada 5 s.
 * Comunicación: cola colaModo (Red -> Animación) y mutex del puerto serie.
 *
 * Proyecto: A3T4 - Práctica IoT
 * Materia:  Teoría y práctica del IoT de sistemas embebidos
 * Autor:    Erick Alberto Lugo García
 */
#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <FastLED.h>
#include "config.h"

/* ========================================================================= */
/*  Tipos y datos globales                                                   */
/* ========================================================================= */

/// Estados de la tira. MODO_RGB es el estado por defecto.
enum Modo : uint8_t {
  MODO_RGB = 0,
  MODO_REVERSA,       // B
  MODO_INTERMITENTES, // I
  MODO_IZQUIERDA,     // L
  MODO_DERECHA,       // R
  MODO_ALTO,          // S
  TOTAL_MODOS
};

/// Letra y nombre de cada modo (se publican en el tópico de estado).
static const char LETRA_MODO[TOTAL_MODOS]           = {'-', 'B', 'I', 'L', 'R', 'S'};
static const char *const NOMBRE_MODO[TOTAL_MODOS]   = {
  "RGB", "Reversa", "Intermitentes", "Izquierda", "Derecha", "Alto"
};

/// Colores de los efectos.
static const CRGB COLOR_BLANCO = CRGB(255, 255, 255);
static const CRGB COLOR_AMBAR  = CRGB(255, 110, 0);
static const CRGB COLOR_ROJO   = CRGB(255, 0, 0);

static CRGB leds[NUM_LEDS];                 ///< búfer de la tira
static QueueHandle_t colaModo = nullptr;     ///< Red -> Animación (1 elemento)
static SemaphoreHandle_t mutexSerial = nullptr;

static WiFiClient clienteWiFi;
static PubSubClient mqtt(clienteWiFi);

/// Modo vigente. Solo lo modifica tareaRed; Monitor únicamente lo lee.
static volatile Modo modoActual = MODO_RGB;
static volatile uint32_t comandosRecibidos = 0;
/// Copia del estado de la conexión MQTT para que Monitor no toque el cliente.
static volatile bool mqttConectado = false;

static TaskHandle_t hAnimacion = nullptr, hRed = nullptr, hMonitor = nullptr;

/* ========================================================================= */
/*  Utilidades                                                               */
/* ========================================================================= */

/// Imprime una línea en el monitor serie sin mezclarse con otras tareas.
static void logSeguro(const char *texto) {
  if (xSemaphoreTake(mutexSerial, pdMS_TO_TICKS(50)) == pdTRUE) {
    Serial.println(texto);
    xSemaphoreGive(mutexSerial);
  }
}

/// Convierte la letra recibida en un modo. Regresa false si no es válida.
static bool letraAModo(char c, Modo *modo) {
  switch (toupper(c)) {
    case 'B': *modo = MODO_REVERSA;       return true;
    case 'I': *modo = MODO_INTERMITENTES; return true;
    case 'L': *modo = MODO_IZQUIERDA;     return true;
    case 'R': *modo = MODO_DERECHA;       return true;
    case 'S': *modo = MODO_ALTO;          return true;
    default:  return false;
  }
}

/// Publica el modo actual como JSON retenido: {"modo":"I","nombre":"Intermitentes"}
static void publicarEstado() {
  if (!mqtt.connected()) return;
  char json[64];
  snprintf(json, sizeof(json), "{\"modo\":\"%c\",\"nombre\":\"%s\"}",
           LETRA_MODO[modoActual], NOMBRE_MODO[modoActual]);
  mqtt.publish(TOPICO_ESTADO, json, true);
}

/**
 * @brief Aplica un comando con lógica de interruptor (toggle).
 *
 * Si el comando corresponde al modo que ya está activo, se desactiva y la
 * tira regresa a la animación RGB; en otro caso se activa el nuevo modo.
 * El resultado se envía a tareaAnimacion por la cola y se publica en la nube.
 */
static void procesarComando(char c, const char *origen) {
  Modo pedido;
  char linea[96];
  if (!letraAModo(c, &pedido)) {
    snprintf(linea, sizeof(linea), "[Red] Comando '%c' no valido (%s)", c, origen);
    logSeguro(linea);
    return;
  }
  Modo nuevo = (pedido == modoActual) ? MODO_RGB : pedido;
  modoActual = nuevo;
  comandosRecibidos++;
  xQueueOverwrite(colaModo, &nuevo);
  publicarEstado();

  snprintf(linea, sizeof(linea), "[Red] Comando %c (%s) -> modo %s",
           toupper(c), origen, NOMBRE_MODO[nuevo]);
  logSeguro(linea);
}

/// Se ejecuta dentro de mqtt.loop() cuando llega un mensaje al tópico de comandos.
static void alRecibirMQTT(char *topico, byte *datos, unsigned int largo) {
  (void)topico;
  for (unsigned int i = 0; i < largo; i++) {   // primer carácter no vacío
    if (!isspace(datos[i])) {
      procesarComando((char)datos[i], "nube");
      return;
    }
  }
}

/* ========================================================================= */
/*  Efectos de la tira                                                       */
/* ========================================================================= */

/// Enciende los primeros y los últimos LEDS_EXTREMO LEDs de un color.
static void pintarExtremos(const CRGB &color) {
  fill_solid(leds, NUM_LEDS, CRGB::Black);
  fill_solid(leds, LEDS_EXTREMO, color);
  fill_solid(leds + NUM_LEDS - LEDS_EXTREMO, LEDS_EXTREMO, color);
}

/// Parpadeo de los extremos: encendido y apagado cada PERIODO_PARPADEO_MS.
static void parpadearExtremos(const CRGB &color, uint32_t t) {
  bool encendido = ((t / PERIODO_PARPADEO_MS) % 2) == 0;
  pintarExtremos(encendido ? color : CRGB(CRGB::Black));
}

/// Dos LEDs ámbar recorren la tira. haciaIzquierda: del final hacia el LED 0.
static void direccional(bool haciaIzquierda, uint32_t t) {
  const uint16_t recorrido = NUM_LEDS - 1;           // posiciones del par
  uint16_t paso = (t / PASO_DIRECCIONAL_MS) % recorrido;
  uint16_t pos = haciaIzquierda ? (recorrido - 1 - paso) : paso;
  fill_solid(leds, NUM_LEDS, CRGB::Black);
  leds[pos] = COLOR_AMBAR;
  leds[pos + 1] = COLOR_AMBAR;
}

/// Estado por defecto: arcoíris que se desplaza por toda la tira.
static void animacionRGB(uint8_t tono) {
  fill_rainbow(leds, NUM_LEDS, tono, 255 / NUM_LEDS);
}

/* ========================================================================= */
/*  Tareas                                                                   */
/* ========================================================================= */

/**
 * @brief Dibuja un cuadro cada 20 ms según el modo recibido por la cola.
 *        Corre en el núcleo 1 para no competir con el WiFi (núcleo 0).
 */
static void tareaAnimacion(void *) {
  Modo modo = MODO_RGB;
  uint8_t tono = 0;
  TickType_t inicioModo = xTaskGetTickCount();
  TickType_t ultimo = xTaskGetTickCount();

  for (;;) {
    Modo nuevo;
    if (xQueueReceive(colaModo, &nuevo, 0) == pdTRUE) {
      modo = nuevo;
      inicioModo = xTaskGetTickCount();             // cada efecto inicia en t = 0
    }
    uint32_t t = (xTaskGetTickCount() - inicioModo) * portTICK_PERIOD_MS;

    switch (modo) {
      case MODO_REVERSA:       parpadearExtremos(COLOR_BLANCO, t); break;
      case MODO_INTERMITENTES: parpadearExtremos(COLOR_AMBAR, t);  break;
      case MODO_IZQUIERDA:     direccional(true, t);               break;
      case MODO_DERECHA:       direccional(false, t);              break;
      case MODO_ALTO:          pintarExtremos(COLOR_ROJO);         break;
      default:                 animacionRGB(tono += 2);            break;
    }
    FastLED.show();
    vTaskDelayUntil(&ultimo, pdMS_TO_TICKS(PERIODO_FRAME_MS));
  }
}

/// Conecta a la red WiFi (bloquea la tarea de red hasta lograrlo).
static void conectarWiFi() {
  logSeguro("[Red] Conectando a WiFi " WIFI_SSID " ...");
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS, WIFI_CANAL);
  while (WiFi.status() != WL_CONNECTED) {
    vTaskDelay(pdMS_TO_TICKS(250));
  }
  char linea[64];
  snprintf(linea, sizeof(linea), "[Red] WiFi conectado, IP %s", WiFi.localIP().toString().c_str());
  logSeguro(linea);
}

/// Conecta al broker con "último deseo" (online = 0) y se suscribe a los comandos.
static bool conectarMQTT() {
  char idCliente[32];
  snprintf(idCliente, sizeof(idCliente), "a3t4-esp32-%06lX", (unsigned long)(esp_random() & 0xFFFFFF));
  logSeguro("[Red] Conectando al broker " MQTT_HOST " ...");
  if (!mqtt.connect(idCliente, nullptr, nullptr, TOPICO_ONLINE, 0, true, "0")) {
    char linea[64];
    snprintf(linea, sizeof(linea), "[Red] Fallo MQTT (estado %d), reintento", mqtt.state());
    logSeguro(linea);
    return false;
  }
  mqtt.publish(TOPICO_ONLINE, "1", true);
  mqtt.subscribe(TOPICO_CMD);
  publicarEstado();
  logSeguro("[Red] MQTT conectado. Suscrito a " TOPICO_CMD);
  return true;
}

/**
 * @brief Mantiene la conexión con la nube y atiende comandos.
 *        Los comandos también se aceptan desde el monitor serie (pruebas).
 */
static void tareaRed(void *) {
  mqtt.setServer(MQTT_HOST, MQTT_PUERTO);
  mqtt.setCallback(alRecibirMQTT);
  TickType_t ultimoIntento = 0;

  for (;;) {
    if (WiFi.status() != WL_CONNECTED) {
      conectarWiFi();
    }
    if (!mqtt.connected()) {
      TickType_t ahora = xTaskGetTickCount();
      if (ultimoIntento == 0 || ahora - ultimoIntento >= pdMS_TO_TICKS(REINTENTO_MQTT_MS)) {
        ultimoIntento = ahora;
        conectarMQTT();
      }
    } else {
      mqtt.loop();                                  // procesa mensajes entrantes
    }
    mqttConectado = mqtt.connected();
    while (Serial.available() > 0) {                // comandos de prueba por serie
      char c = (char)Serial.read();
      if (!isspace((unsigned char)c)) procesarComando(c, "serie");
    }
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

/// Reporta cada 5 s el modo, la conexión y la pila libre de cada tarea.
static void tareaMonitor(void *) {
  char linea[160];
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(PERIODO_MONITOR_MS));
    snprintf(linea, sizeof(linea),
             "[Monitor] Modo=%s | WiFi=%s | MQTT=%s | Comandos=%lu | Pila libre: Anim=%u Red=%u Mon=%u",
             NOMBRE_MODO[modoActual],
             WiFi.status() == WL_CONNECTED ? "si" : "no",
             mqttConectado ? "si" : "no",
             (unsigned long)comandosRecibidos,
             (unsigned)uxTaskGetStackHighWaterMark(hAnimacion),
             (unsigned)uxTaskGetStackHighWaterMark(hRed),
             (unsigned)uxTaskGetStackHighWaterMark(hMonitor));
    logSeguro(linea);
  }
}

/* ========================================================================= */
/*  Arranque                                                                 */
/* ========================================================================= */

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println();
  Serial.println("A3T4 - Control de tira WS2812B por la nube (ESP32 + MQTT + FreeRTOS)");
  Serial.println("Comandos: B, I, L, R, S (tambien por este monitor serie)");

  FastLED.addLeds<WS2812B, LED_PIN, GRB>(leds, NUM_LEDS);
  FastLED.setBrightness(BRILLO);
  FastLED.setMaxPowerInVoltsAndMilliamps(5, CORRIENTE_MA);
  FastLED.clear(true);

  colaModo = xQueueCreate(1, sizeof(Modo));
  mutexSerial = xSemaphoreCreateMutex();
  if (colaModo == nullptr || mutexSerial == nullptr) {
    Serial.println("ERROR: no se pudo crear la cola o el mutex");
    for (;;) delay(1000);
  }

  xTaskCreatePinnedToCore(tareaAnimacion, "Animacion", PILA_ANIMACION, nullptr,
                          PRIO_ANIMACION, &hAnimacion, NUCLEO_ANIMACION);
  xTaskCreatePinnedToCore(tareaRed, "Red", PILA_RED, nullptr,
                          PRIO_RED, &hRed, NUCLEO_RED);
  xTaskCreatePinnedToCore(tareaMonitor, "Monitor", PILA_MONITOR, nullptr,
                          PRIO_MONITOR, &hMonitor, NUCLEO_RED);
}

/// En el ESP32 el planificador ya está activo; loop() no se necesita.
void loop() {
  vTaskDelete(nullptr);
}
