/*
 * NovaMed Health — Nurse Call System
 * ESP32-S3 Firmware
 *
 * Hardware Integrado:
 * - Sensor de Ultrasonido HC-SR04
 * - Receptor IR (HX1838 o TSOP38238)
 * - Pantalla OLED I2C 128x32 (SSD1306)
 * - Buzzer Activo/Pasivo
 * - 3 LEDs (Verde, Amarillo, Rojo)
 *
 * Funcionalidad:
 * - Servidor Web Asíncrono en AP Mode (192.168.4.1)
 * - WebSocket para comunicación interactiva con la interfaz web en tiempo real
 * - Cliente ThingSpeak (vía conexión WiFi STA opcional) para reporte de alertas
 * críticas
 * - Control por control remoto IR (NEC) con calibración en puerto serial
 */
#include <ArduinoJson.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <WiFi.h>

#define DECODE_NEC // Limitar decodificador IR solo a NEC (control remoto
                   // estándar)
#include <Adafruit_GFX.h>
#define SSD1306_NO_SPLASH
#include <Adafruit_SSD1306.h>
#include <HTTPClient.h>
#include <IRremote.hpp>
#include <Wire.h>
bool oled_ok = false;


// ==========================================
// CONFIGURACIÓN DE RED Y CLOUD
// ==========================================
// Configuración del Punto de Acceso (AP Mode) creado por el ESP32
const char *ap_ssid = "NovaMed_NurseCall";
const char *ap_password = ""; // Red abierta, sin contraseña

// Credenciales WiFi locales para ThingSpeak (STA Mode)
// Cambia esto por tu red local para que el ESP32 tenga internet
const char *wifi_ssid     = "TU_SSID";
const char *wifi_password = "TU_PASSWORD";

// Configuración ThingSpeak
const char *thingspeak_write_key = "TU_API_KEY";

// ==========================================
// ASIGNACIÓN DE PINES (ESP32-S3)
// ==========================================
#define PIN_IR_RECV 15      // Receptor Infrarrojo
#define PIN_HC_SR04_TRIG 10 // Ultrasonido Trig
#define PIN_HC_SR04_ECHO 11 // Ultrasonido Echo
#define PIN_BUZZER 12       // Buzzer
#define PIN_LED_GREEN 4     // Alerta Rutinaria
#define PIN_LED_YELLOW 5    // Alerta Urgente
#define PIN_LED_RED 6       // Alerta Emergencia

#define OLED_SDA 8 // SDA Pantalla OLED
#define OLED_SCL 9 // SCL Pantalla OLED

// ==========================================
// DEFINICIÓN DE BOTONES CONTROL IR (NEC)
// ==========================================
// Mapeo por defecto de comandos NEC (Car MP3 Remote)
#define IR_CMD_CH_MINUS 0x45 // Rutinaria
#define IR_CMD_CH 0x46       // Urgente
#define IR_CMD_CH_PLUS 0x47  // Emergencia
#define IR_CMD_PREV 0x44
#define IR_CMD_NEXT 0x40
#define IR_CMD_PLAY_PAUSE 0x43
#define IR_CMD_VOL_MINUS 0x07
#define IR_CMD_VOL_PLUS 0x15 // Silenciar Buzzer
#define IR_CMD_EQ 0x09       // Enviar Alerta
#define IR_CMD_0 0x16        // Resetear Alerta / Config
#define IR_CMD_100_PLUS 0x19
#define IR_CMD_200_PLUS 0x0D
#define IR_CMD_1 0x0C
#define IR_CMD_2 0x18
#define IR_CMD_3 0x5E
#define IR_CMD_4 0x08
#define IR_CMD_5 0x1C
#define IR_CMD_6 0x5A
#define IR_CMD_7 0x42
#define IR_CMD_8 0x52
#define IR_CMD_9 0x4A

// ==========================================
// CONSTANTES Y OBJETOS GLOBALES
// ==========================================
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 32
#define DEBUG_IR true // Activa para ver códigos hex en el monitor serial

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);
AsyncWebServer* server = nullptr;
AsyncWebSocket* ws = nullptr;

// Variables de estado
int current_distance = 0;
int temp_bed = 0;
String temp_level = "";

int active_bed = 0;
String active_level = "";
int active_type_idx = 0;
int active_dist = 0;
String active_time = "00:00";
bool has_active_alert = false;
bool buzzer_muted = false;

// Variables de reloj sincronizado por GUI
unsigned long last_second_millis = 0;
int current_hour = 0;
int current_minute = 0;
int current_second = 0;
bool time_synchronized = false;

// Monitoreo de WiFi IP
IPAddress last_sta_ip;

#define TEST_MINIMAL_MODE 0

#if !TEST_MINIMAL_MODE
// ==========================================
// CÓDIGO HTML INTEGRADO (Memoria Flash)
// ==========================================
const char index_html[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="es">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1.0">
<title>NovaMed Health — Nurse Call System</title>
<link href="https://fonts.googleapis.com/css2?family=Exo+2:ital,wght@0,300;0,400;0,500;0,600;0,700&family=JetBrains+Mono:wght@400;500&display=swap" rel="stylesheet">
<style>
* { margin: 0; padding: 0; box-sizing: border-box; }

:root {
  --navy:          #0A1628;
  --navy-light:    #132038;
  --blue:          #1565C0;
  --blue-mid:      #1976D2;
  --blue-bright:   #42A5F5;
  --blue-pale:     #E3F2FD;
  --bg:            #EEF2F7;
  --surface:       #FFFFFF;
  --border:        #CFD8DC;

  --emergency:        #C62828;
  --emergency-bg:     #FFEBEE;
  --emergency-border: #EF9A9A;

  --urgent:        #E65100;
  --urgent-bg:     #FFF3E0;
  --urgent-border: #FFCC80;

  --routine:        #1B5E20;
  --routine-bg:     #E8F5E9;
  --routine-border: #A5D6A7;

  --free:     #455A64;
  --free-bg:  #ECEFF1;

  --text:       #1A2332;
  --text-muted: #546E7A;
  --text-light: #90A4AE;
}

body {
  font-family: 'Exo 2', system-ui, sans-serif;
  background: var(--bg);
  color: var(--text);
  min-height: 100vh;
  display: flex;
  flex-direction: column;
}

/* ── HEADER ── */
header {
  background: var(--navy);
  padding: 0 24px;
  height: 62px;
  display: flex;
  align-items: center;
  justify-content: space-between;
  border-bottom: 2px solid var(--blue);
  flex-shrink: 0;
}

.logo { display: flex; align-items: center; gap: 12px; }

.logo-icon {
  width: 36px; height: 36px;
  background: var(--blue);
  border-radius: 8px;
  display: flex; align-items: center; justify-content: center;
  position: relative;
}
.logo-icon::before, .logo-icon::after {
  content: '';
  position: absolute;
  background: white;
  border-radius: 2px;
}
.logo-icon::before { width: 6px; height: 20px; left: 15px; top: 8px; }
.logo-icon::after  { width: 20px; height: 6px; left: 8px; top: 15px; }

.logo-text h1 {
  color: white;
  font-size: 17px;
  font-weight: 700;
  letter-spacing: 1.5px;
}
.logo-text p {
  color: var(--blue-bright);
  font-size: 10px;
  font-weight: 400;
  letter-spacing: 2.5px;
  text-transform: uppercase;
}

.header-right { display: flex; align-items: center; gap: 24px; }

.conn-status {
  display: flex; align-items: center; gap: 8px;
  font-size: 12px; color: var(--text-light);
}
.conn-dot {
  width: 8px; height: 8px;
  border-radius: 50%;
  background: #4CAF50;
  animation: pulse-green 2s ease-in-out infinite;
}
@keyframes pulse-green {
  0%,100% { box-shadow: 0 0 0 0 rgba(76,175,80,.5); }
  50%      { box-shadow: 0 0 0 5px rgba(76,175,80,0); }
}

.header-time {
  color: white;
  font-family: 'JetBrains Mono', monospace;
  font-size: 16px;
  font-weight: 500;
  letter-spacing: 1px;
}

/* ── MAIN GRID ── */
main {
  padding: 18px 24px;
  display: grid;
  grid-template-columns: 300px 1fr 300px;
  grid-template-rows: auto auto;
  gap: 14px;
  flex: 1;
}

/* ── CARD BASE ── */
.card {
  background: var(--surface);
  border-radius: 12px;
  border: 1px solid var(--border);
  overflow: hidden;
}
.card-header {
  padding: 11px 16px;
  border-bottom: 1px solid var(--border);
  display: flex; align-items: center; justify-content: space-between;
  background: #FAFBFC;
}
.card-title {
  font-size: 11px;
  font-weight: 600;
  text-transform: uppercase;
  letter-spacing: 1.8px;
  color: var(--text-muted);
}

/* ── ACTIVE ALERT ── */
#card-alert { grid-column:1; grid-row:1; }

.alert-inner { padding: 18px 16px; }

.level-badge {
  display: inline-flex; align-items: center; gap: 7px;
  padding: 5px 13px;
  border-radius: 20px;
  font-size: 10px;
  font-weight: 700;
  text-transform: uppercase;
  letter-spacing: 2px;
  margin-bottom: 14px;
}
.badge-dot { width: 7px; height: 7px; border-radius: 50%; }

.badge-none      { background: var(--free-bg);      color: var(--free); }
.badge-routine   { background: var(--routine-bg);   color: var(--routine); }
.badge-urgent    { background: var(--urgent-bg);    color: var(--urgent); }
.badge-emergency { background: var(--emergency-bg); color: var(--emergency); }

.dot-none      { background: var(--free); }
.dot-routine   { background: var(--routine); }
.dot-urgent    { background: var(--urgent); animation: blink 1.2s ease-in-out infinite; }
.dot-emergency { background: var(--emergency); animation: blink 0.7s ease-in-out infinite; }

@keyframes blink { 0%,100%{opacity:1} 50%{opacity:.2} }

.alert-bed-num {
  font-size: 52px;
  font-weight: 700;
  line-height: 1;
  margin-bottom: 2px;
  font-variant-numeric: tabular-nums;
  transition: color .4s;
}
.alert-bed-label { font-size: 15px; font-weight: 400; color: var(--text-muted); }

.alert-type {
  font-size: 18px;
  font-weight: 600;
  margin: 6px 0 12px;
  min-height: 27px;
  transition: color .4s;
}

.alert-meta {
  display: flex; gap: 16px;
  font-size: 12px;
  color: var(--text-muted);
  margin-bottom: 16px;
  min-height: 18px;
}

.ack-btn {
  width: 100%;
  padding: 11px;
  border: none;
  border-radius: 8px;
  font-family: 'Exo 2', sans-serif;
  font-size: 12px;
  font-weight: 700;
  cursor: pointer;
  text-transform: uppercase;
  letter-spacing: 1.5px;
  transition: all .2s;
}
.ack-btn:not(:disabled):hover  { opacity: .88; transform: translateY(-1px); }
.ack-btn:not(:disabled):active { transform: scale(.98); }
.ack-btn:disabled              { cursor: default; }
.ack-btn.none-style      { background: var(--border); color: var(--text-light); }
.ack-btn.routine-style   { background: var(--routine);   color: #fff; }
.ack-btn.urgent-style    { background: var(--urgent);    color: #fff; }
.ack-btn.emergency-style { background: var(--emergency); color: #fff; }

/* ── DISTANCE ── */
#card-dist { grid-column:1; grid-row:2; }

.dist-inner {
  padding: 14px 16px;
  display: flex; align-items: center; gap: 14px;
}
.dist-gauge { width: 80px; height: 80px; flex-shrink: 0; }

.dist-value {
  font-size: 38px;
  font-weight: 700;
  font-family: 'JetBrains Mono', monospace;
  color: var(--blue-mid);
  line-height: 1;
  transition: color .4s;
}
.dist-unit  { font-size: 14px; font-weight: 400; color: var(--text-muted); }
.dist-label { font-size: 11px; color: var(--text-light); text-transform: uppercase; letter-spacing: 1px; margin-top: 4px; }
.dist-ts    { font-size: 11px; color: var(--text-light); font-family: 'JetBrains Mono', monospace; margin-top: 3px; }

/* ── BED GRID ── */
#card-beds { grid-column:2; grid-row:1/3; }

.bed-grid {
  padding: 14px;
  display: grid;
  grid-template-columns: repeat(3, 1fr);
  gap: 10px;
}
.bed-cell {
  border-radius: 10px;
  padding: 14px 10px;
  text-align: center;
  cursor: pointer;
  transition: all .3s ease;
  border: 2px solid transparent;
  user-select: none;
}
.bed-cell:hover { filter: brightness(.94); transform: translateY(-1px); }

.bed-cell.free      { background: var(--free-bg);      border-color: var(--border); }
.bed-cell.routine   { background: var(--routine-bg);   border-color: var(--routine-border); }
.bed-cell.urgent    { background: var(--urgent-bg);    border-color: var(--urgent-border); }
.bed-cell.emergency {
  background: var(--emergency-bg);
  animation: flash-border .8s ease-in-out infinite;
}
@keyframes flash-border {
  0%,100% { border-color: var(--emergency-border); box-shadow: 0 0 0 0 transparent; }
  50%      { border-color: var(--emergency);        box-shadow: 0 0 10px rgba(198,40,40,.25); }
}

.bed-num  { font-size: 30px; font-weight: 700; line-height: 1.1; }
.bed-stxt { font-size: 10px; font-weight: 700; text-transform: uppercase; letter-spacing: 1px; margin-top: 2px; }
.bed-ts   { font-size: 10px; font-family: 'JetBrains Mono', monospace; margin-top: 3px; color: var(--text-light); }

.bed-cell.free      .bed-num  { color: var(--free); }
.bed-cell.free      .bed-stxt { color: var(--text-light); }
.bed-cell.routine   .bed-num  { color: var(--routine); }
.bed-cell.routine   .bed-stxt { color: var(--routine); }
.bed-cell.urgent    .bed-num  { color: var(--urgent); }
.bed-cell.urgent    .bed-stxt { color: var(--urgent); }
.bed-cell.emergency .bed-num  { color: var(--emergency); }
.bed-cell.emergency .bed-stxt { color: var(--emergency); }

.bed-stats-row {
  padding: 12px 14px;
  border-top: 1px solid var(--border);
  display: grid;
  grid-template-columns: repeat(4, 1fr);
  gap: 8px;
}
.stat-chip { border-radius: 8px; padding: 8px 6px; text-align: center; }
.stat-n    { font-size: 24px; font-weight: 700; line-height: 1; }
.stat-lbl  { font-size: 9px; font-weight: 600; text-transform: uppercase; letter-spacing: .8px; margin-top: 2px; color: var(--text-muted); }

.chip-emergency { background: var(--emergency-bg); }
.chip-emergency .stat-n { color: var(--emergency); }
.chip-urgent    { background: var(--urgent-bg); }
.chip-urgent    .stat-n { color: var(--urgent); }
.chip-routine   { background: var(--routine-bg); }
.chip-routine   .stat-n { color: var(--routine); }
.chip-free      { background: var(--free-bg); }
.chip-free      .stat-n { color: var(--free); }

/* ── LOG ── */
#card-log { grid-column:3; grid-row:1/3; }

.log-scroll {
  max-height: 530px;
  overflow-y: auto;
  padding: 6px 0;
}
.log-scroll::-webkit-scrollbar { width: 3px; }
.log-scroll::-webkit-scrollbar-thumb { background: var(--border); border-radius: 2px; }

.log-empty {
  text-align: center;
  padding: 40px 16px;
  color: var(--text-light);
  font-size: 13px;
}

.log-entry {
  padding: 10px 16px 10px 14px;
  border-left: 3px solid transparent;
  transition: background .18s;
  cursor: default;
}
.log-entry:hover         { background: var(--bg); }
.log-entry.emergency     { border-left-color: var(--emergency); }
.log-entry.urgent        { border-left-color: var(--urgent); }
.log-entry.routine       { border-left-color: var(--routine); }
.log-entry.acked         { opacity: .48; }

.log-row1 { display:flex; justify-content:space-between; align-items:center; margin-bottom:2px; }
.log-bed  { font-weight:700; font-size:14px; }
.log-time { font-size:11px; color:var(--text-light); font-family:'JetBrains Mono',monospace; }
.log-type { font-size:12px; color:var(--text-muted); margin-bottom:5px; }
.log-row2 { display:flex; justify-content:space-between; align-items:center; }
.log-dist { font-size:11px; color:var(--text-light); font-family:'JetBrains Mono',monospace; }

.log-ack-btn {
  font-size:10px; padding:3px 10px;
  border-radius:4px; border:1px solid var(--border);
  background:transparent; color:var(--text-muted);
  cursor:pointer; font-family:'Exo 2',sans-serif;
  font-weight:700; text-transform:uppercase; letter-spacing:.5px;
  transition:all .18s;
}
.log-ack-btn:hover:not(:disabled) { background:var(--blue); color:#fff; border-color:var(--blue); }
.log-ack-btn.done { background:var(--routine-bg); color:var(--routine); border-color:var(--routine-border); cursor:default; }

/* ── FOOTER ── */
footer {
  background: var(--navy);
  padding: 7px 24px;
  display: flex; align-items: center; justify-content: space-between;
  font-size: 11px; color: var(--text-light);
  flex-shrink: 0;
}
.footer-stats { display:flex; gap:22px; }
.fstat span   { color: var(--blue-bright); font-weight:600; }

/* ── CLEAR BTN ── */
.clear-btn {
  font-size:11px; padding:3px 10px;
  border:1px solid var(--border); border-radius:4px;
  background:transparent; color:var(--text-muted);
  cursor:pointer; font-family:'Exo 2',sans-serif; font-weight:500;
  transition:all .18s;
}
.clear-btn:hover { background:var(--emergency-bg); color:var(--emergency); border-color:var(--emergency-border); }

/* ── SCROLLBAR body ── */
::-webkit-scrollbar { width:5px; }
::-webkit-scrollbar-track { background:var(--bg); }
::-webkit-scrollbar-thumb { background:var(--border); border-radius:3px; }
</style>
</head>
<body>

<!-- ═══════════ HEADER ═══════════ -->
<header>
  <div class="logo">
    <div class="logo-icon"></div>
    <div class="logo-text">
      <h1>NOVAMED HEALTH</h1>
      <p>Nurse Call System &nbsp;·&nbsp; Sala 3</p>
    </div>
  </div>
  <div class="header-right">
    <div class="conn-status">
      <div class="conn-dot" id="conn-dot"></div>
      <span id="conn-text">ESP32 Conectado</span>
    </div>
    <div class="header-time" id="clock">00:00:00</div>
  </div>
</header>

<!-- ═══════════ MAIN ═══════════ -->
<main>

  <!-- ─── ALERTA ACTIVA ─── -->
  <div class="card" id="card-alert">
    <div class="card-header">
      <span class="card-title">Alerta Activa</span>
      <span id="alert-hdr-note" style="font-size:11px;color:var(--text-light)">— sin alerta —</span>
    </div>
    <div class="alert-inner" id="alert-inner"></div>
  </div>

  <!-- ─── DISTANCIA ─── -->
  <div class="card" id="card-dist">
    <div class="card-header">
      <span class="card-title">Ultrasonido — Distancia</span>
      <span style="font-size:11px;color:var(--text-light)">HC-SR04</span>
    </div>
    <div class="dist-inner">
      <svg class="dist-gauge" viewBox="0 0 80 80">
        <circle cx="40" cy="40" r="32" fill="none" stroke="#CFD8DC" stroke-width="6"/>
        <circle id="gauge-arc" cx="40" cy="40" r="32"
          fill="none" stroke="#1976D2" stroke-width="6"
          stroke-dasharray="201" stroke-dashoffset="180"
          stroke-linecap="round" transform="rotate(-90 40 40)"
          style="transition:stroke-dashoffset .5s ease,stroke .4s ease"/>
        <text x="40" y="36" text-anchor="middle" font-size="9"
          fill="#90A4AE" font-family="Exo 2,sans-serif" font-weight="500">dist</text>
        <text id="gauge-txt" x="40" y="52" text-anchor="middle" font-size="11"
          fill="#1976D2" font-family="JetBrains Mono,monospace" font-weight="500">—</text>
      </svg>
      <div>
        <div style="display:flex;align-items:baseline;gap:4px">
          <span class="dist-value" id="dist-val">—</span>
          <span class="dist-unit">cm</span>
        </div>
        <div class="dist-label">Última medición</div>
        <div class="dist-ts" id="dist-ts">—</div>
      </div>
    </div>
  </div>

  <!-- ─── GRID DE CAMAS ─── -->
  <div class="card" id="card-beds">
    <div class="card-header">
      <span class="card-title">Estado de Camas — Sala 3</span>
      <span style="font-size:11px;color:var(--text-light)">9 camas</span>
    </div>
    <div class="bed-grid" id="bed-grid"></div>
    <div class="bed-stats-row" id="bed-stats"></div>
  </div>

  <!-- ─── HISTORIAL ─── -->
  <div class="card" id="card-log">
    <div class="card-header">
      <span class="card-title">Historial de Alertas</span>
      <button class="clear-btn" onclick="clearLog()">Limpiar</button>
    </div>
    <div class="log-scroll" id="log-list">
      <div class="log-empty">Sin alertas registradas</div>
    </div>
  </div>

</main>

<!-- ═══════════ FOOTER ═══════════ -->
<footer>
  <div>NovaMed Health &nbsp;·&nbsp; Práctica 8 &nbsp;·&nbsp; Lab. Sensores &nbsp;·&nbsp; Universidad de Antioquia</div>
  <div class="footer-stats">
    <div class="fstat">Hoy: <span id="f-total">0</span></div>
    <div class="fstat">Pendientes: <span id="f-pend">0</span></div>
    <div class="fstat">Atendidas: <span id="f-ack">0</span></div>
  </div>
</footer>

<!-- ═══════════ SCRIPT ═══════════ -->
<script>
// ───── ESTADO ─────────────────────────────────────────────
const beds = {};
for (let i = 1; i <= 9; i++)
  beds[i] = { status: 'free', time: null, type: null, dist: null };

const log = [];
let activeAlert = null;
let totalToday = 0, totalAck = 0;

// ───── RELOJ ──────────────────────────────────────────────
function tick() {
  document.getElementById('clock').textContent =
    new Date().toLocaleTimeString('es-CO', { hour12: false });
}
setInterval(tick, 1000); tick();

// ───── TIPOS DE ALERTA ────────────────────────────────────
// Codificación botones IR:
//   CH- → rutinaria  (0)  CH → urgente  (1)  CH+ → emergencia  (2)
//   1-9 → ID de cama
//   EQ  → confirmar envío
const TYPES = {
  routine:   ['Solicitud de Agua', 'Cambio de Posición', 'Información General'],
  urgent:    ['Medicamento Requerido', 'Náuseas / Malestar', 'Asistencia Urgente'],
  emergency: ['Caída / Accidente', 'Dolor Agudo', 'Signos Vitales Críticos']
};
const PRIORITY = { routine: 1, urgent: 2, emergency: 3 };
const LBL = { routine: 'RUTINARIA', urgent: 'URGENTE', emergency: 'EMERGENCIA' };
const COLORS = {
  routine:   'var(--routine)',
  urgent:    'var(--urgent)',
  emergency: 'var(--emergency)',
  none:      'var(--free)'
};

// ───── RENDERIZAR ALERTA ACTIVA ───────────────────────────
function renderAlert() {
  const hdr  = document.getElementById('alert-hdr-note');
  const inner = document.getElementById('alert-inner');

  if (!activeAlert) {
    hdr.textContent = '— sin alerta —';
    inner.innerHTML = `
      <div class="level-badge badge-none">
        <div class="badge-dot dot-none"></div>
        <span>SISTEMA LISTO</span>
      </div>
      <div class="alert-bed-num" style="color:var(--text-muted)">
        <span class="alert-bed-label">Cama</span> —
      </div>
      <div class="alert-type" style="color:var(--text-muted)">Esperando señal IR...</div>
      <div class="alert-meta"><span>—</span></div>
      <button class="ack-btn none-style" disabled>Marcar como Atendido</button>`;
    return;
  }

  const a = activeAlert;
  hdr.innerHTML = `<span style="color:${COLORS[a.level]};font-weight:700">⚡ Nueva alerta</span>`;
  inner.innerHTML = `
    <div class="level-badge badge-${a.level}">
      <div class="badge-dot dot-${a.level}"></div>
      <span>${LBL[a.level]}</span>
    </div>
    <div class="alert-bed-num" style="color:${COLORS[a.level]}">
      <span class="alert-bed-label">Cama</span> ${a.bed}
    </div>
    <div class="alert-type" style="color:${COLORS[a.level]}">${a.type}</div>
    <div class="alert-meta">
      <span>🕐 ${a.time}</span>
      <span>📡 ${a.dist} cm</span>
    </div>
    <button class="ack-btn ${a.level}-style" onclick="ackActive()">✓ Marcar como Atendido</button>`;
}

function localAck(bedId) {
  beds[bedId] = { status: 'free', time: null, type: null, dist: null };
  const entry = [...log].reverse().find(e => e.bed === bedId && !e.acked);
  if (entry) { entry.acked = true; totalAck++; }
  if (activeAlert && activeAlert.bed === bedId) {
    activeAlert = null;
  }
  renderAlert();
  renderBeds();
  renderLog();
  updateFooter();
}

function ackActive() {
  if (!activeAlert) return;
  const bedId = activeAlert.bed;
  if (ws && ws.readyState === WebSocket.OPEN) {
    ws.send(JSON.stringify({ action: "ack", bed: bedId }));
  } else {
    localAck(bedId);
  }
}

// ───── RENDERIZAR CAMAS ───────────────────────────────────
function renderBeds() {
  const grid = document.getElementById('bed-grid');
  const stats = document.getElementById('bed-stats');
  const counts = { emergency: 0, urgent: 0, routine: 0, free: 0 };
  const labels = { free:'Libre', routine:'Rutinaria', urgent:'Urgente', emergency:'Emergencia' };

  grid.innerHTML = '';
  for (let i = 1; i <= 9; i++) {
    const b = beds[i];
    counts[b.status]++;
    const cell = document.createElement('div');
    cell.className = `bed-cell ${b.status}`;
    cell.onclick = () => {
      if (b.status !== 'free' && (!activeAlert || PRIORITY[b.status] > PRIORITY[activeAlert.level])) {
        activeAlert = { bed: i, level: b.status, type: b.type, time: b.time, dist: b.dist || '—' };
        renderAlert();
      }
    };
    cell.innerHTML = `
      <div class="bed-num">${i}</div>
      <div class="bed-stxt">${labels[b.status]}</div>
      ${b.time ? `<div class="bed-ts">${b.time}</div>` : ''}`;
    grid.appendChild(cell);
  }

  stats.innerHTML = `
    <div class="stat-chip chip-emergency"><div class="stat-n">${counts.emergency}</div><div class="stat-lbl">Emergencia</div></div>
    <div class="stat-chip chip-urgent">   <div class="stat-n">${counts.urgent}</div>   <div class="stat-lbl">Urgente</div></div>
    <div class="stat-chip chip-routine">  <div class="stat-n">${counts.routine}</div>  <div class="stat-lbl">Rutinaria</div></div>
    <div class="stat-chip chip-free">     <div class="stat-n">${counts.free}</div>     <div class="stat-lbl">Libres</div></div>`;
}

// ───── RENDERIZAR LOG ─────────────────────────────────────
function renderLog() {
  const el = document.getElementById('log-list');
  if (!log.length) {
    el.innerHTML = '<div class="log-empty">Sin alertas registradas</div>';
    return;
  }
  el.innerHTML = [...log].reverse().map((e, ri) => {
    const realIdx = log.length - 1 - ri;
    return `
    <div class="log-entry ${e.level} ${e.acked ? 'acked' : ''}">
      <div class="log-row1">
        <span class="log-bed" style="color:${COLORS[e.level]}">Cama ${e.bed}</span>
        <span class="log-time">${e.time}</span>
      </div>
      <div class="log-type">${e.type}</div>
      <div class="log-row2">
        <span class="log-dist">📡 ${e.dist} cm</span>
        <button class="log-ack-btn ${e.acked ? 'done' : ''}"
          onclick="ackLog(${realIdx})" ${e.acked ? 'disabled' : ''}>
          ${e.acked ? '✓ Atendido' : 'Atender'}
        </button>
      </div>
    </div>`;
  }).join('');
}

function ackLog(idx) {
  if (log[idx] && !log[idx].acked) {
    const bedId = log[idx].bed;
    if (ws && ws.readyState === WebSocket.OPEN) {
      ws.send(JSON.stringify({ action: "ack", bed: bedId }));
    } else {
      localAck(bedId);
    }
  }
}

function clearLog() {
  log.length = 0; totalToday = 0; totalAck = 0;
  renderLog(); updateFooter();
}

function updateFooter() {
  document.getElementById('f-total').textContent = totalToday;
  document.getElementById('f-pend').textContent  = log.filter(e => !e.acked).length;
  document.getElementById('f-ack').textContent   = totalAck;
}

// ───── DISTANCIA ──────────────────────────────────────────
function updateDist(cm) {
  const pct = Math.min(cm / 400, 1);
  const offset = 201 - pct * 201;
  const arc = document.getElementById('gauge-arc');
  arc.style.strokeDashoffset = offset;

  const color = cm < 50  ? 'var(--emergency)' :
                cm < 150 ? 'var(--urgent)'    :
                           'var(--blue-mid)';
  arc.style.stroke = color;
  document.getElementById('gauge-txt').style.fill = color.replace('var(', '').replace(')', '');
  document.getElementById('gauge-txt').setAttribute('fill', '#1976D2');

  document.getElementById('dist-val').textContent = cm;
  document.getElementById('dist-val').style.color = color;
  document.getElementById('gauge-txt').textContent = cm;
  document.getElementById('dist-ts').textContent =
    new Date().toLocaleTimeString('es-CO', { hour12: false });
}

// ───── RECIBIR ALERTA (WebSocket / polling) ───────────────
// Parámetros:
//   bedId   : 1-9  (botones numéricos del control)
//   level   : 'routine' | 'urgent' | 'emergency'  (CH-, CH, CH+)
//   typeIdx : 0-2  (sub-tipo de alerta dentro del nivel)
//   distCm  : cm del ultrasonido
//   customTime : hora opcional provista por el servidor
function receiveAlert(bedId, level, typeIdx, distCm, customTime) {
  const type = TYPES[level][typeIdx % 3];
  const time = customTime || new Date().toLocaleTimeString('es-CO', { hour12: false });

  beds[bedId] = { status: level, time, type, dist: distCm };
  log.push({ bed: bedId, level, type, time, dist: distCm, acked: false });
  totalToday++;

  if (!activeAlert || PRIORITY[level] > PRIORITY[activeAlert.level]) {
    activeAlert = { bed: bedId, level, type, time, dist: distCm };
    renderAlert();
  }

  updateDist(distCm);
  renderBeds();
  renderLog();
  updateFooter();
}

// ───── WEBSOCKET ESP32 ────────────────────────────────────
let ws = null;
let wsConnected = false;

function initWebSocket() {
  const gateway = `ws://${window.location.hostname}/ws`;
  console.log(`Conectando WebSocket en: ${gateway}`);
  ws = new WebSocket(gateway);

  ws.onopen = () => {
    wsConnected = true;
    document.getElementById('conn-dot').style.background = '#4CAF50';
    document.getElementById('conn-dot').style.animation = 'pulse-green 2s ease-in-out infinite';
    document.getElementById('conn-text').textContent = 'ESP32 Conectado';
    
    // Sincronizar la hora del navegador con el ESP32
    const timeString = new Date().toLocaleTimeString('es-CO', { hour12: false });
    ws.send(JSON.stringify({ action: "sync_time", time: timeString }));
  };

  ws.onclose = () => {
    wsConnected = false;
    document.getElementById('conn-dot').style.background = '#E53935';
    document.getElementById('conn-dot').style.animation = 'none';
    document.getElementById('conn-text').textContent = 'Sin conexión (Reconectando...)';
    setTimeout(initWebSocket, 2000); // Reintento automático
  };

  ws.onerror = () => {
    document.getElementById('conn-dot').style.background = '#FB8C00';
  };

  ws.onmessage = (e) => {
    try {
      const d = JSON.parse(e.data);
      console.log("Mensaje recibido:", d);
      
      if (d.action === "alert") {
        receiveAlert(d.bed, d.level, d.type, d.dist, d.time);
      } else if (d.action === "dist") {
        updateDist(d.dist);
      } else if (d.action === "ack") {
        localAck(d.bed);
      }
    } catch (err) {
      console.error("Error al procesar JSON del WebSocket:", err);
    }
  };
}

// ───── SIMULACIÓN DEMO (quitar para producción) ──────────
const DEMO = [
  [3, 'routine',   0, 210],
  [7, 'urgent',    1,  88],
  [1, 'emergency', 2,  45],
  [5, 'routine',   2, 175],
  [2, 'urgent',    0,  63],
  [9, 'emergency', 0,  31],
  [4, 'routine',   1, 255],
];
let demoIdx = 0;
function runDemo() {
  if (wsConnected) return; // Detener simulación si hay conexión real
  const d = DEMO[demoIdx++ % DEMO.length];
  receiveAlert(d[0], d[1], d[2], d[3]);
  setTimeout(runDemo, 3500 + Math.random() * 3000);
}

// Distancia en tiempo real (simulada si no está conectado)
setInterval(() => {
  if (!wsConnected && !activeAlert) {
    updateDist(Math.floor(80 + Math.random() * 250));
  }
}, 1800);

// ───── INIT ───────────────────────────────────────────────
renderBeds();
renderLog();
renderAlert();
updateFooter();
initWebSocket();
setTimeout(runDemo, 1800);
</script>
</body>
</html>

)rawliteral";

// ==========================================
// MÉTODOS DE SOPORTE
// ==========================================

// ThingSpeak Sender
void sendToThingSpeak(int bed, String level, int dist) {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println(
        "[ThingSpeak] Sin conexion WiFi STA. Omitiendo reporte a la nube.");
    return;
  }

  int lvl_code = 1;
  if (level == "urgent")
    lvl_code = 2;
  else if (level == "emergency")
    lvl_code = 3;

  HTTPClient http;
  String url = "http://api.thingspeak.com/update?api_key=" +
               String(thingspeak_write_key) + "&field1=" + String(bed) +
               "&field2=" + String(lvl_code) + "&field3=" + String(dist);

  Serial.print("[ThingSpeak] Reportando alerta: ");
  Serial.println(url);

  http.begin(url);
  int httpCode = http.GET();
  if (httpCode > 0) {
    Serial.printf("[ThingSpeak] Enviado exitosamente. HTTP Respuesta: %d\n",
                  httpCode);
  } else {
    Serial.printf("[ThingSpeak] Error HTTP: %s\n",
                  http.errorToString(httpCode).c_str());
  }
  http.end();
}

// OLED Updater
void updateOLED() {
  if (!oled_ok) return;
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);

  if (has_active_alert) {
    display.setCursor(0, 0);
    String lvl_upper = active_level;
    lvl_upper.toUpperCase();
    display.print("CAMA " + String(active_bed) + " - " + lvl_upper);

    display.setCursor(0, 16);
    display.print("Dist: " + String(active_dist) + " cm");
    display.setCursor(85, 16);
    display.print(active_time.substring(0, 5));
  } else if (temp_bed > 0 || temp_level != "") {
    display.setCursor(0, 0);
    display.print("CONFIGURANDO ALERTA");

    display.setCursor(0, 16);
    String lvl_str = (temp_level == "") ? "---" : temp_level;
    lvl_str.toUpperCase();
    String bed_str = (temp_bed == 0) ? "-" : String(temp_bed);
    display.print("C:" + bed_str + " L:" + lvl_str + " [EQ]");
  } else {
    display.setCursor(0, 0);
    display.print("SISTEMA listo");

    display.setCursor(0, 16);
    display.print("Dist. actual: " + String(current_distance) + "cm");
  }
  display.display();
}

// Alarm Runner (Leds y Buzzer - No bloqueante)
void runAlertIndicators() {
  static bool buzzer_active = false;

  if (!has_active_alert) {
    digitalWrite(PIN_LED_GREEN, LOW);
    digitalWrite(PIN_LED_YELLOW, LOW);
    digitalWrite(PIN_LED_RED, LOW);
    if (buzzer_active) {
      noTone(PIN_BUZZER);
      buzzer_active = false;
    }
    return;
  }

  unsigned long now = millis();

  if (active_level == "routine") {
    digitalWrite(PIN_LED_GREEN, HIGH);
    digitalWrite(PIN_LED_YELLOW, LOW);
    digitalWrite(PIN_LED_RED, LOW);

    // Sonido simple y corto solo al activarse
    static unsigned long routine_start = 0;
    static int last_routine_bed = 0;
    if (active_bed != last_routine_bed) {
      routine_start = now;
      last_routine_bed = active_bed;
      if (!buzzer_muted) {
        tone(PIN_BUZZER, 1000, 200);
        buzzer_active = true;
      }
    }
  } else if (active_level == "urgent") {
    digitalWrite(PIN_LED_GREEN, LOW);
    digitalWrite(PIN_LED_RED, LOW);

    // Led amarillo parpadea lento (ciclo 500ms)
    digitalWrite(PIN_LED_YELLOW, ((now / 500) % 2 == 0) ? HIGH : LOW);

    // Alarma sonora lenta: 500ms tono, 1500ms silencio
    if (!buzzer_muted && (now % 2000 < 500)) {
      tone(PIN_BUZZER, 1200);
      buzzer_active = true;
    } else {
      if (buzzer_active) {
        noTone(PIN_BUZZER);
        buzzer_active = false;
      }
    }
  } else if (active_level == "emergency") {
    digitalWrite(PIN_LED_GREEN, LOW);
    digitalWrite(PIN_LED_YELLOW, LOW);

    // Led rojo parpadea rápido (ciclo 150ms)
    digitalWrite(PIN_LED_RED, ((now / 150) % 2 == 0) ? HIGH : LOW);

    // Alarma sonora rápida: 150ms tono, 150ms silencio
    if (!buzzer_muted && (now % 300 < 150)) {
      tone(PIN_BUZZER, 1800);
      buzzer_active = true;
    } else {
      if (buzzer_active) {
        noTone(PIN_BUZZER);
        buzzer_active = false;
      }
    }
  }
}

// Receptor Infrarrojo
void handleIRCommand(uint16_t command) {
  switch (command) {
  // Teclas de Niveles de alerta
  case IR_CMD_CH_MINUS:
    temp_level = "routine";
    Serial.println("[IR] Seleccion temporal: RUTINARIA");
    updateOLED();
    break;
  case IR_CMD_CH:
    temp_level = "urgent";
    Serial.println("[IR] Seleccion temporal: URGENTE");
    updateOLED();
    break;
  case IR_CMD_CH_PLUS:
    temp_level = "emergency";
    Serial.println("[IR] Seleccion temporal: EMERGENCIA");
    updateOLED();
    break;

  // Selección de camas
  case IR_CMD_1:
    temp_bed = 1;
    Serial.println("[IR] Cama seleccionada: 1");
    updateOLED();
    break;
  case IR_CMD_2:
    temp_bed = 2;
    Serial.println("[IR] Cama seleccionada: 2");
    updateOLED();
    break;
  case IR_CMD_3:
    temp_bed = 3;
    Serial.println("[IR] Cama seleccionada: 3");
    updateOLED();
    break;
  case IR_CMD_4:
    temp_bed = 4;
    Serial.println("[IR] Cama seleccionada: 4");
    updateOLED();
    break;
  case IR_CMD_5:
    temp_bed = 5;
    Serial.println("[IR] Cama seleccionada: 5");
    updateOLED();
    break;
  case IR_CMD_6:
    temp_bed = 6;
    Serial.println("[IR] Cama seleccionada: 6");
    updateOLED();
    break;
  case IR_CMD_7:
    temp_bed = 7;
    Serial.println("[IR] Cama seleccionada: 7");
    updateOLED();
    break;
  case IR_CMD_8:
    temp_bed = 8;
    Serial.println("[IR] Cama seleccionada: 8");
    updateOLED();
    break;
  case IR_CMD_9:
    temp_bed = 9;
    Serial.println("[IR] Cama seleccionada: 9");
    updateOLED();
    break;

  // Botón 0: Resetear configuración temporal o apagar alerta activa
  case IR_CMD_0:
    if (has_active_alert) {
      int cleared_bed = active_bed;
      has_active_alert = false;
      active_bed = 0;
      updateOLED();

      // Notificar por WebSocket a la GUI
      String ack_json =
          "{\"action\":\"ack\",\"bed\":" + String(cleared_bed) + "}";
      ws->textAll(ack_json);
      Serial.printf("[IR] Alerta de Cama %d atendida via Control Remoto\n",
                    cleared_bed);
    } else {
      temp_bed = 0;
      temp_level = "";
      Serial.println("[IR] Seleccion temporal limpiada");
      updateOLED();
    }
    break;

  // Botón EQ: Confirmar y lanzar alerta
  case IR_CMD_EQ:
    if (temp_bed > 0 && temp_level != "") {
      active_bed = temp_bed;
      active_level = temp_level;
      active_type_idx = random(0, 3);
      active_dist = current_distance;

      char time_str[9];
      if (time_synchronized) {
        snprintf(time_str, sizeof(time_str), "%02d:%02d:%02d", current_hour,
                 current_minute, current_second);
        active_time = String(time_str);
      } else {
        active_time = "00:00";
      }

      has_active_alert = true;
      updateOLED();

      // Broadcast WebSocket
      String alert_json =
          "{\"action\":\"alert\",\"bed\":" + String(active_bed) +
          ",\"level\":\"" + active_level + "\"" +
          ",\"type\":" + String(active_type_idx) +
          ",\"dist\":" + String(active_dist) + ",\"time\":\"" + active_time +
          "\"}";
      ws->textAll(alert_json);
      Serial.printf(
          "[IR] LLAMADO ENVIADO - Cama: %d | Nivel: %s | Dist: %d cm\n",
          active_bed, active_level.c_str(), active_dist);

      // ThingSpeak para alertas críticas
      if (active_level == "urgent" || active_level == "emergency") {
        sendToThingSpeak(active_bed, active_level, active_dist);
      }

      // Reset selección temporal
      temp_bed = 0;
      temp_level = "";
    } else {
      Serial.println("[IR] Alerta incompleta. Seleccione CAMA (1-9) y NIVEL "
                     "(CH+/CH/CH-) primero.");
    }
    break;

  // Opciones secundarias (Vol+ silenciar buzzer local)
  case IR_CMD_VOL_PLUS:
    buzzer_muted = !buzzer_muted;
    Serial.printf("[IR] Estado del Buzzer: %s\n",
                  buzzer_muted ? "SILENCIADO" : "ACTIVO");
    break;
  }
}

// Websocket Handler
void onWebSocketEvent(AsyncWebSocket *server, AsyncWebSocketClient *client,
                      AwsEventType type, void *arg, uint8_t *data, size_t len) {
  if (type == WS_EVT_CONNECT) {
    Serial.printf("[WebSocket] Cliente conectado ID: %u\n", client->id());

    // Al conectarse enviar estado actual
    if (has_active_alert) {
      String json = "{\"action\":\"alert\",\"bed\":" + String(active_bed) +
                    ",\"level\":\"" + active_level + "\"" +
                    ",\"type\":" + String(active_type_idx) +
                    ",\"dist\":" + String(active_dist) + ",\"time\":\"" +
                    active_time + "\"}";
      client->text(json);
    } else {
      String json =
          "{\"action\":\"dist\",\"dist\":" + String(current_distance) + "}";
      client->text(json);
    }
  } else if (type == WS_EVT_DISCONNECT) {
    Serial.printf("[WebSocket] Cliente desconectado ID: %u\n", client->id());
  } else if (type == WS_EVT_DATA) {
    AwsFrameInfo *info = (AwsFrameInfo *)arg;
    if (info->final && info->index == 0 && info->len == len &&
        info->opcode == WS_TEXT) {
      data[len] = 0;
      String message = (char *)data;

      DynamicJsonDocument doc(256);
      DeserializationError error = deserializeJson(doc, message);
      if (!error) {
        String action = doc["action"];

        // Sincronización de hora del cliente
        if (action == "sync_time") {
          String t = doc["time"];
          current_hour = t.substring(0, 2).toInt();
          current_minute = t.substring(3, 5).toInt();
          current_second = t.substring(6, 8).toInt();
          time_synchronized = true;
          Serial.printf(
              "[Clock] Reloj sincronizado con la GUI: %02d:%02d:%02d\n",
              current_hour, current_minute, current_second);
        }
        // Acknowledgment desde la GUI
        else if (action == "ack") {
          int bedId = doc["bed"];
          if (has_active_alert && active_bed == bedId) {
            has_active_alert = false;
            active_bed = 0;
            updateOLED();
          }
          // Re-transmitir siempre a todos los clientes para mantener sincronizada la GUI
          String ack_json =
              "{\"action\":\"ack\",\"bed\":" + String(bedId) + "}";
          ws->textAll(ack_json);
          Serial.printf("[Alert] Alerta de Cama %d atendida via Web GUI\n",
                        bedId);
        }
      }
    }
  }
}

// Medición ultrasonido HC-SR04 (con filtro de suavizado y rechazo de ruido)
void readDistance() {
  static unsigned long last_dist_millis = 0;
  static int fail_count = 0;

  if (millis() - last_dist_millis >= 250) { // Medir más rápido (250ms) para mejorar respuesta
    last_dist_millis = millis();

    digitalWrite(PIN_HC_SR04_TRIG, LOW);
    delayMicroseconds(2);
    digitalWrite(PIN_HC_SR04_TRIG, HIGH);
    delayMicroseconds(10);
    digitalWrite(PIN_HC_SR04_TRIG, LOW);

    long duration = pulseIn(PIN_HC_SR04_ECHO, HIGH, 30000); // 30ms timeout (hasta 5 metros)
    
    if (duration > 0) {
      int raw_dist = duration * 0.034 / 2;

      // El sensor HC-SR04 es confiable entre 2cm y 400cm
      if (raw_dist >= 2 && raw_dist <= 400) {
        fail_count = 0;

        // Filtro EMA (Media Móvil Exponencial) para suavizar las lecturas
        if (current_distance <= 0 || current_distance >= 400) {
          current_distance = raw_dist; // Inicialización rápida
        } else {
          // 30% lectura nueva, 70% historia anterior (suavizado estable)
          current_distance = (raw_dist * 0.3) + (current_distance * 0.7);
        }
      }
    } else {
      fail_count++;
      // Solo asumimos que está fuera de rango (400cm) si falla 4 veces seguidas (1 segundo completo)
      if (fail_count >= 4) {
        current_distance = 400;
      }
    }

    // Si no hay alerta activa, enviar distancia en vivo por WebSocket a la
    // interfaz web
    if (!has_active_alert) {
      String json =
          "{\"action\":\"dist\",\"dist\":" + String(current_distance) + "}";
      ws->textAll(json);
      updateOLED();
    }
  }
}

// ==========================================
// CONFIGURACIÓN E INICIALIZACIÓN
// ==========================================
void setup() {
  Serial.begin(115200);
  delay(3000);
  Serial.println("\n--- NovaMed Nurse Call System Iniciando ---");

  // Pines I/O
  pinMode(PIN_LED_GREEN, OUTPUT);
  pinMode(PIN_LED_YELLOW, OUTPUT);
  pinMode(PIN_LED_RED, OUTPUT);
  pinMode(PIN_BUZZER, OUTPUT);

  pinMode(PIN_HC_SR04_TRIG, OUTPUT);
  pinMode(PIN_HC_SR04_ECHO, INPUT);

  // Inicialización I2C con pines específicos de ESP32-S3
  Wire.begin(OLED_SDA, OLED_SCL);
  Wire.setClock(100000);
  oled_ok = display.begin(SSD1306_SWITCHCAPVCC, 0x3C);
  if (!oled_ok) {
    oled_ok = display.begin(SSD1306_SWITCHCAPVCC, 0x3D);
  }
  if (!oled_ok) {
    Serial.println("[OLED] No encontrado, continuando sin pantalla...");
  } else {
    display.clearDisplay();
    display.display();
    Serial.println("[OLED] Inicializado correctamente");
  }

  // Inicialización Receptor IR
  IrReceiver.begin(PIN_IR_RECV, DISABLE_LED_FEEDBACK);
  Serial.println("[IR] Receptor IR inicializado");

  // Inicializar servidor y websocket
  server = new AsyncWebServer(80);
  ws = new AsyncWebSocket("/ws");

  // CONFIGURACIÓN WIFI DUAL: AP + STA
  Serial.println("[WiFi] Configurando WiFi AP...");
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(ap_ssid, ap_password);
  IPAddress apIP = WiFi.softAPIP();
  Serial.print("[WiFi] Punto de acceso iniciado. Conectate a: ");
  Serial.println(ap_ssid);
  Serial.print("[WiFi] IP del Servidor Web (AP): ");
  Serial.println(apIP);

  // Intentar conexión a red local (STA) para enviar a ThingSpeak
  if (strcmp(wifi_ssid, "YOUR_WIFI_SSID") != 0) {
    Serial.printf("[WiFi] Intentando conectar a la red local %s...\n",
                  wifi_ssid);
    WiFi.begin(wifi_ssid, wifi_password);

    // Esperar hasta 8 segundos
    int retries = 0;
    while (WiFi.status() != WL_CONNECTED && retries < 16) {
      delay(500);
      Serial.print(".");
      retries++;
    }

    if (WiFi.status() == WL_CONNECTED) {
      last_sta_ip = WiFi.localIP();
      Serial.println("\n[WiFi] Conectado exitosamente!");
      Serial.print("[WiFi] IP asignada en red local (STA): ");
      Serial.println(last_sta_ip);
    } else {
      Serial.println("\n[WiFi] No se pudo conectar a la red local. El sistema "
                     "operara solo en modo local AP.");
    }
  } else {
    Serial.println(
        "[WiFi] SSID de estacion por defecto. Operando solo en modo local AP.");
  }

  // Rutas Web Server
  server->on("/", HTTP_GET, [](AsyncWebServerRequest *request) {
    request->send_P(200, "text/html", index_html);
  });

  // WebSocket Server init
  ws->onEvent(onWebSocketEvent);
  server->addHandler(ws);
  server->begin();
  Serial.println("[Web Server] Servidor iniciado correctamente en puerto 80");

  Serial.println("\n==================================================");
  Serial.println("  ¡NOVAMED NURSE CALL SYSTEM LISTO PARA USAR!");
  Serial.print("  -> Conectate al WiFi del ESP32: ");
  Serial.println(ap_ssid);
  Serial.print("  -> IP para entrar a la Web (Modo AP): http://");
  Serial.println(WiFi.softAPIP());
  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("  -> IP para entrar a la Web (Modo Local): http://");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("  -> WiFi local: No conectado (Solo modo AP)");
  }
  Serial.println("==================================================\n");

  updateOLED();
}

// ==========================================
// LOOP PRINCIPAL
// ==========================================
void loop() {
  // 1. Limpiar WebSockets inactivos
  ws->cleanupClients();

  // 2. Medir distancia
  readDistance();

  // 3. Procesar alertas y alarmas
  runAlertIndicators();

  // 4. Reloj interno (simulación por software)
  if (millis() - last_second_millis >= 1000) {
    last_second_millis = millis();
    if (time_synchronized) {
      current_second++;
      if (current_second >= 60) {
        current_second = 0;
        current_minute++;
        if (current_minute >= 60) {
          current_minute = 0;
          current_hour++;
          if (current_hour >= 24) {
            current_hour = 0;
          }
        }
        // Actualizar hora en el oled cuando cambia el minuto
        updateOLED();
      }
    }
  }

  // 5. Monitorear si la IP de Station cambia o se asigna tarde
  if (WiFi.status() == WL_CONNECTED) {
    IPAddress current_ip = WiFi.localIP();
    if (current_ip != last_sta_ip) {
      Serial.print("[WiFi] ¡Nueva direccion IP de Estacion asignada!: ");
      Serial.println(current_ip);
      last_sta_ip = current_ip;
    }
  }

  // 6. Decodificar Receptor Infrarrojo
  if (IrReceiver.decode()) {
    uint16_t command = IrReceiver.decodedIRData.command;
    uint8_t protocol = IrReceiver.decodedIRData.protocol;

    if (DEBUG_IR && command != 0) {
      Serial.printf("[IR Debug] Protocolo: %d | Comando decodificado: 0x%02X\n",
                    protocol, command);
    }

    handleIRCommand(command);
    IrReceiver.resume();
  }
}
#else
void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("\n=========================================");
  Serial.println("  ESP32-S3 MODULO DE PRUEBA FISICA DE HARDWARE");
  Serial.println("=========================================\n");
  Serial.flush();

  // Pines I/O
  pinMode(PIN_LED_GREEN, OUTPUT);
  pinMode(PIN_LED_YELLOW, OUTPUT);
  pinMode(PIN_LED_RED, OUTPUT);
  pinMode(PIN_BUZZER, OUTPUT);
  pinMode(PIN_HC_SR04_TRIG, OUTPUT);
  pinMode(PIN_HC_SR04_ECHO, INPUT);

  // 1. Probar LEDs
  Serial.println("[PRUEBA] Encendiendo LED VERDE (GPIO 4) por 1 seg...");
  Serial.flush();
  digitalWrite(PIN_LED_GREEN, HIGH);
  delay(1000);
  digitalWrite(PIN_LED_GREEN, LOW);

  Serial.println("[PRUEBA] Encendiendo LED AMARILLO (GPIO 5) por 1 seg...");
  Serial.flush();
  digitalWrite(PIN_LED_YELLOW, HIGH);
  delay(1000);
  digitalWrite(PIN_LED_YELLOW, LOW);

  Serial.println("[PRUEBA] Encendiendo LED ROJO (GPIO 6) por 1 seg...");
  Serial.flush();
  digitalWrite(PIN_LED_RED, HIGH);
  delay(1000);
  digitalWrite(PIN_LED_RED, LOW);

  // 2. Probar Buzzer
  Serial.println("[PRUEBA] Pitido del BUZZER (GPIO 12)...");
  Serial.flush();
  tone(PIN_BUZZER, 1000, 500);
  delay(1000);

  // 3. Inicializar OLED
  Serial.println("[PRUEBA] Inicializando I2C y OLED...");
  Serial.flush();
  Wire.begin(OLED_SDA, OLED_SCL);
  oled_ok = display.begin(SSD1306_SWITCHCAPVCC, 0x3C);
  if (!oled_ok) oled_ok = display.begin(SSD1306_SWITCHCAPVCC, 0x3D);
  if (oled_ok) {
    display.clearDisplay();
    display.setTextSize(1);
    display.setTextColor(SSD1306_WHITE);
    display.setCursor(0, 0);
    display.print("PRUEBA FISICA OK");
    display.setCursor(0, 16);
    display.print("Revisa serial...");
    display.display();
    Serial.println("  -> OLED Inicializado y Encendido!");
  } else {
    Serial.println("  -> OLED NO DETECTADO en 0x3C o 0x3D!");
  }
  Serial.flush();

  // 4. Iniciar WiFi
  Serial.println("[PRUEBA] Iniciando WiFi AP y STA...");
  Serial.flush();
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(ap_ssid, ap_password);
  WiFi.begin(wifi_ssid, wifi_password);
  
  // Servidor Web básico
  server = new AsyncWebServer(80);
  server->on("/", HTTP_GET, [](AsyncWebServerRequest *request) {
    request->send(200, "text/plain", "PRUEBA OK - Servidor Web funcionando!");
  });
  server->begin();
}

void loop() {
  // 1. Mostrar estado de WiFi STA
  Serial.print("WiFi AP SSID: ");
  Serial.print(ap_ssid);
  Serial.print(" | IP AP: ");
  Serial.println(WiFi.softAPIP());

  Serial.print("WiFi STA (FamiliaRG): ");
  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("CONECTADO | IP local: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("DESCONECTADO (Intentando...)");
  }

  // 2. Medir ultrasonido
  digitalWrite(PIN_HC_SR04_TRIG, LOW);
  delayMicroseconds(2);
  digitalWrite(PIN_HC_SR04_TRIG, HIGH);
  delayMicroseconds(10);
  digitalWrite(PIN_HC_SR04_TRIG, LOW);

  long duration = pulseIn(PIN_HC_SR04_ECHO, HIGH, 30000);
  float distance = duration * 0.034 / 2;

  Serial.printf("Sensor Ultrasonido -> Eco: %ld us | Distancia: %.1f cm\n", duration, distance);
  Serial.println("--------------------------------------------------");
  Serial.flush();

  delay(2000);
}
#endif
