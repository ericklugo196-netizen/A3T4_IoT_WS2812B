/**
 * @file    config.h
 * @brief   Parámetros de red, nube (MQTT), tira de LED y tareas.
 *
 * Proyecto: A3T4 - Práctica IoT: control de la tira WS2812B desde el
 *           celular a través de la nube.
 * Autor:    Erick Alberto Lugo García
 */
#pragma once

/* ------------------------------------------------------------------------- */
/*  WiFi                                                                     */
/* ------------------------------------------------------------------------- */
// En el simulador Wokwi se usa la red abierta "Wokwi-GUEST" en el canal 6.
// Para una tarjeta física, escribe aquí tu red y usa WIFI_CANAL 0 (automático).
#define WIFI_SSID      "Wokwi-GUEST"
#define WIFI_PASS      ""
#define WIFI_CANAL     6

/* ------------------------------------------------------------------------- */
/*  Nube: broker MQTT público de HiveMQ                                      */
/* ------------------------------------------------------------------------- */
#define MQTT_HOST      "broker.hivemq.com"
#define MQTT_PUERTO    1883

// Tópicos (el prefijo con la matrícula evita choques con otros usuarios)
#define TOPICO_BASE    "itnl/22481482/a3t4"
#define TOPICO_CMD     TOPICO_BASE "/cmd"      // celular -> ESP32 (B, I, L, R, S)
#define TOPICO_ESTADO  TOPICO_BASE "/estado"   // ESP32 -> celular (retenido)
#define TOPICO_ONLINE  TOPICO_BASE "/online"   // "1" conectado / "0" (último deseo)

/* ------------------------------------------------------------------------- */
/*  Tira WS2812B                                                             */
/* ------------------------------------------------------------------------- */
#define LED_PIN        16      // GPIO16 -> DIN de la tira
#define NUM_LEDS       60      // longitud de la tira
#define LEDS_EXTREMO   15      // "primeros y últimos 15 LEDs"
#define BRILLO         120     // brillo global (0-255)
#define CORRIENTE_MA   1500    // límite de consumo para FastLED

/* ------------------------------------------------------------------------- */
/*  Tiempos (ms)                                                             */
/* ------------------------------------------------------------------------- */
#define PERIODO_FRAME_MS       20    // 50 cuadros por segundo
#define PERIODO_PARPADEO_MS    400   // encendido/apagado de B e I
#define PASO_DIRECCIONAL_MS    35    // avance de L y R por LED
#define PERIODO_MONITOR_MS     5000  // reporte por puerto serie
#define REINTENTO_MQTT_MS      3000  // espera entre intentos de conexión

/* ------------------------------------------------------------------------- */
/*  Tareas de FreeRTOS (ESP32 tiene dos núcleos: 0 y 1)                      */
/* ------------------------------------------------------------------------- */
#define PRIO_ANIMACION   2
#define PRIO_RED         1
#define PRIO_MONITOR     1
#define NUCLEO_ANIMACION 1     // núcleo de la aplicación
#define NUCLEO_RED       0     // núcleo del WiFi
#define PILA_ANIMACION   4096  // bytes
#define PILA_RED         6144
#define PILA_MONITOR     3072
