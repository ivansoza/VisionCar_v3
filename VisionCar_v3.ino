/*
 * ============================================================
 *  FIRMWARE DEL VEHÍCULO - ESP32-CAM (AI-Thinker)   · versión 3
 *  Proyecto VisionCar · Célula 7°A
 * ============================================================
 *  El ESP32 crea su PROPIA red Wi-Fi (modo punto de acceso).
 *  Conéctense a esa red desde el celular o la laptop y abran:
 *        http://192.168.4.1/          (control)
 *        http://192.168.4.1:81/stream (video MJPEG)
 *
 *    1. Control web (botones o W A S D) con video y análisis
 *       de visión en el navegador
 *    2. Graba rutas manuales, las reproduce y las guarda en la
 *       flash del ESP32 (LittleFS)
 *    3. Ajustes (red, clave, motores, velocidades) editables
 *       desde la web y guardados en la flash (Preferences)
 *    4. FAIL-SAFE: sin comandos en el tiempo configurado, se detiene
 *
 *  ¿Olvidaron la contraseña?  Enciendan el ESP32 y, en los
 *  primeros 3 s, mantengan presionado BOOT (o unan IO0 con GND)
 *  otros 3 s: vuelve a los valores de fábrica de abajo.
 *
 *  Formato de una ruta (texto, una línea por paso):
 *     duracion_ms,rueda_izq,rueda_der
 *
 *  IA desde la laptop (carpeta ia/): comandos por UDP, puerto 4210
 *     Laptop -> auto:  CLAVE;SEQ;COMANDO;P1;P2   (CLAVE = la de la página)
 *        AVANZAR, RETROCEDER, GIRAR_IZQ, GIRAR_DER: P1 = velocidad (0 = normal)
 *        MOVER: P1 = rueda izquierda, P2 = rueda derecha (-255 a 255)
 *        DETENER
 *     Auto -> laptop:  ACK;SEQ     comando aplicado
 *                      ERR;SEQ     comando desconocido
 *                      MANUAL;SEQ  la página tiene el control: no se aplicó
 *     La página siempre gana: al usarla, la IA queda bloqueada hasta
 *     presionar "Permitir IA". El video solo admite UN cliente a la vez.
 *
 *  Placa en Arduino: "ESP32 Dev Module"
 *  Archivos del sketch: VisionCar_v3.ino y pagina.h
 * ============================================================
 */

#include "esp_camera.h"
#include <WiFi.h>
#include <WiFiUdp.h>
#include "esp_http_server.h"
#include <LittleFS.h>
#include <Preferences.h>
#include "pagina.h"

// ============ VALORES DE FÁBRICA (se cambian desde la web) ============
const char* DEF_AP_NOMBRE   = "VisionCar-7A";  // nombre de la red
const char* DEF_AP_PASSWORD = "visioncar7a";   // mínimo 8 caracteres
const char* DEF_CLAVE       = "visioncar7a";   // clave que pide la página
const int   DEF_CANAL       = 6;
const bool  DEF_INV_IZQ     = true;
const bool  DEF_INV_DER     = true;
const bool  DEF_INTERCAMBIO = false;
const int   DEF_VEL_MINIMA  = 110;   // debajo de esto los motores TT no giran
const int   DEF_VEL_INICIAL = 200;   // velocidad con la que abre la página
const float DEF_FACTOR_IZQ  = 0.96;  // bajen el motor más rápido si se desvía
const float DEF_FACTOR_DER  = 1.00;
const int   DEF_FAILSAFE_MS = 500;
const bool  DEF_VOLTEAR     = false; // imagen de cabeza
const bool  DEF_ESPEJO      = true;  // imagen en espejo

// ==================== FIJOS ====================
const int AP_MAX_CLIENTES = 4;
const IPAddress AP_IP     (192, 168, 4, 1);
const IPAddress AP_MASCARA(255, 255, 255, 0);
const int PIN_BOOT = 0;              // botón BOOT de la placa

// Control desde la laptop (IA)
const uint16_t UDP_PORT       = 4210;
const uint16_t IA_FAILSAFE_MS = 500;   // máximo sin comandos de la IA
const uint16_t IA_ACTIVA_MS   = 1500;  // sin mensajes por más tiempo = desconectada
const int      IA_VEL_DEFECTO = 200;   // si la laptop manda velocidad 0
const int      IA_VEL_GIRO    = 170;

// Rutas grabadas
const int    MAX_PASOS = 1000;      // cambios de movimiento por ruta
const size_t MAX_TEXTO = 24000;     // tamaño máximo de una ruta en texto

// Pines hacia el L298N
const int PIN_IN1 = 14;  // cable verde   -> IN1
const int PIN_IN2 = 15;  // cable azul    -> IN2
const int PIN_IN3 = 13;  // cable naranja -> IN3
const int PIN_IN4 = 12;  // cable amarillo-> IN4

// PWM. El canal 0 lo usa la cámara; los motores usan 2, 3, 4 y 5.
const int PWM_FREQ = 1000;
const int PWM_RES  = 8;

// ============ PINES DE LA CÁMARA (AI-Thinker) ============
#define PWDN_GPIO_NUM     32
#define RESET_GPIO_NUM    -1
#define XCLK_GPIO_NUM      0
#define SIOD_GPIO_NUM     26
#define SIOC_GPIO_NUM     27
#define Y9_GPIO_NUM       35
#define Y8_GPIO_NUM       34
#define Y7_GPIO_NUM       39
#define Y6_GPIO_NUM       36
#define Y5_GPIO_NUM       21
#define Y4_GPIO_NUM       19
#define Y3_GPIO_NUM       18
#define Y2_GPIO_NUM        5
#define VSYNC_GPIO_NUM    25
#define HREF_GPIO_NUM     23
#define PCLK_GPIO_NUM     22
#define LED_FLASH_PIN      4

// ==================== CONFIGURACIÓN GUARDADA ====================
struct Config {
  char     apNombre[33];
  char     apPassword[64];
  char     clave[21];
  uint8_t  canal;
  bool     invIzq, invDer, intercambio;
  uint8_t  velMinima, velInicial;
  float    factorIzq, factorDer;
  uint16_t failsafeMs;
  bool     voltear, espejo;
};
Config cfg;
Preferences prefs;

void configFabrica(Config& c) {
  strlcpy(c.apNombre,   DEF_AP_NOMBRE,   sizeof(c.apNombre));
  strlcpy(c.apPassword, DEF_AP_PASSWORD, sizeof(c.apPassword));
  strlcpy(c.clave,      DEF_CLAVE,       sizeof(c.clave));
  c.canal       = DEF_CANAL;
  c.invIzq      = DEF_INV_IZQ;
  c.invDer      = DEF_INV_DER;
  c.intercambio = DEF_INTERCAMBIO;
  c.velMinima   = DEF_VEL_MINIMA;
  c.velInicial  = DEF_VEL_INICIAL;
  c.factorIzq   = DEF_FACTOR_IZQ;
  c.factorDer   = DEF_FACTOR_DER;
  c.failsafeMs  = DEF_FAILSAFE_MS;
  c.voltear     = DEF_VOLTEAR;
  c.espejo      = DEF_ESPEJO;
}

// Texto imprimible sin caracteres raros (para nombre de red y contraseña)
bool textoImprimible(const char* s, size_t min, size_t max) {
  size_t n = strlen(s);
  if (n < min || n > max) return false;
  for (size_t i = 0; i < n; i++) if (s[i] < 32 || s[i] > 126) return false;
  return true;
}

bool claveValida(const char* s) {
  size_t n = strlen(s);
  if (n < 4 || n > 20) return false;
  for (size_t i = 0; i < n; i++) if (!isalnum((unsigned char)s[i])) return false;
  return true;
}

bool configValida(const Config& c) {
  return textoImprimible(c.apNombre, 1, 32) &&
         textoImprimible(c.apPassword, 8, 63) &&
         claveValida(c.clave) &&
         c.canal >= 1 && c.canal <= 11 &&
         c.velMinima <= 200 && c.velInicial >= 60 &&
         c.factorIzq >= 0.5 && c.factorIzq <= 1.0 &&
         c.factorDer >= 0.5 && c.factorDer <= 1.0 &&
         c.failsafeMs >= 200 && c.failsafeMs <= 5000;
}

void cargarConfig() {
  configFabrica(cfg);
  prefs.begin("visioncar", true);
  if (prefs.isKey("ap")) {
    Config c = cfg;
    prefs.getString("ap",    c.apNombre,   sizeof(c.apNombre));
    prefs.getString("pass",  c.apPassword, sizeof(c.apPassword));
    prefs.getString("clave", c.clave,      sizeof(c.clave));
    c.canal       = prefs.getUChar ("canal", c.canal);
    c.invIzq      = prefs.getBool  ("invI",  c.invIzq);
    c.invDer      = prefs.getBool  ("invD",  c.invDer);
    c.intercambio = prefs.getBool  ("swap",  c.intercambio);
    c.velMinima   = prefs.getUChar ("vmin",  c.velMinima);
    c.velInicial  = prefs.getUChar ("vini",  c.velInicial);
    c.factorIzq   = prefs.getFloat ("fI",    c.factorIzq);
    c.factorDer   = prefs.getFloat ("fD",    c.factorDer);
    c.failsafeMs  = prefs.getUShort("fs",    c.failsafeMs);
    c.voltear     = prefs.getBool  ("vflip", c.voltear);
    c.espejo      = prefs.getBool  ("hmir",  c.espejo);
    if (configValida(c)) cfg = c;
    else Serial.println("AVISO: ajustes guardados no validos, uso los de fabrica");
  }
  prefs.end();
}

bool guardarConfig(const Config& c) {
  if (!prefs.begin("visioncar", false)) return false;
  bool ok = true;
  ok &= prefs.putString("ap",    c.apNombre)   > 0;
  ok &= prefs.putString("pass",  c.apPassword) > 0;
  ok &= prefs.putString("clave", c.clave)      > 0;
  prefs.putUChar ("canal", c.canal);
  prefs.putBool  ("invI",  c.invIzq);
  prefs.putBool  ("invD",  c.invDer);
  prefs.putBool  ("swap",  c.intercambio);
  prefs.putUChar ("vmin",  c.velMinima);
  prefs.putUChar ("vini",  c.velInicial);
  prefs.putFloat ("fI",    c.factorIzq);
  prefs.putFloat ("fD",    c.factorDer);
  prefs.putUShort("fs",    c.failsafeMs);
  prefs.putBool  ("vflip", c.voltear);
  prefs.putBool  ("hmir",  c.espejo);
  prefs.end();
  return ok;
}

void borrarConfig() {
  prefs.begin("visioncar", false);
  prefs.clear();
  prefs.end();
}

// ==================== TIPOS ====================
struct Paso {
  uint32_t ms;
  int16_t  izq;
  int16_t  der;
};

// ==================== VARIABLES ====================
uint32_t ultimoComandoMs = 0;
bool     enFailsafe      = true;   // arranca detenido
uint32_t reiniciarEn     = 0;      // != 0: reiniciar en ese millis()
httpd_handle_t servidorWeb    = NULL;
httpd_handle_t servidorStream = NULL;
bool camaraLista = false;

// Control desde la laptop (IA)
WiFiUDP   udp;
bool      iaPermitida   = true;    // false: la página tiene el control
bool      iaVista       = false;   // ya llegó algún mensaje válido
bool      comandoDeIA   = false;   // el último comando aplicado fue de la IA
uint32_t  ultimoIaMs    = 0;
long      ultimoSeq     = 0;
IPAddress iaIP;
uint16_t  iaPuerto      = 0;
char      iaComando[12] = "-";
int       ruedaIzq = 0, ruedaDer = 0;   // última velocidad pedida a cada rueda

// El loop() y el servidor web corren en tareas distintas:
// este candado evita que modifiquen la ruta o los motores a la vez.
SemaphoreHandle_t candado = NULL;

Paso     ruta[MAX_PASOS];
int      numPasos       = 0;
bool     grabando       = false;
bool     pasoAbierto    = false;   // ya empezó a moverse durante la grabación
int      abiertoIzq     = 0, abiertoDer = 0;
uint32_t abiertoDesde   = 0;
bool     reproduciendo  = false;
int      pasoActual     = 0;
uint32_t pasoDesde      = 0;
bool     memoriaLista   = false;   // LittleFS montado

// ==================== MOTORES ====================
// Compatible con el paquete esp32 2.x (PWM por canal) y 3.x (PWM por pin).
const int CANAL_IN1 = 2, CANAL_IN2 = 3, CANAL_IN3 = 4, CANAL_IN4 = 5;

void escribirPWM(int pin, int canal, int valor) {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWrite(pin, valor);
#else
  ledcWrite(canal, valor);
#endif
}

void prepararPWM(int pin, int canal) {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcAttachChannel(pin, PWM_FREQ, PWM_RES, canal);
#else
  ledcSetup(canal, PWM_FREQ, PWM_RES);
  ledcAttachPin(pin, canal);
#endif
}

// Ajusta una velocidad: factor del motor y velocidad mínima
int ajustar(int vel, float factor) {
  if (vel == 0) return 0;
  int signo = vel > 0 ? 1 : -1;
  int v = (int)(abs(vel) * factor);
  if (v < cfg.velMinima) v = cfg.velMinima;
  if (v > 255) v = 255;
  return signo * v;
}

// vel va de -255 (reversa) a 255 (adelante)
void motor(int pinA, int canalA, int pinB, int canalB, int vel) {
  if (vel > 0)      { escribirPWM(pinA, canalA, vel); escribirPWM(pinB, canalB, 0);    }
  else if (vel < 0) { escribirPWM(pinA, canalA, 0);   escribirPWM(pinB, canalB, -vel); }
  else              { escribirPWM(pinA, canalA, 0);   escribirPWM(pinB, canalB, 0);    }
}

void mover(int izq, int der) {
  izq = constrain(izq, -255, 255);
  der = constrain(der, -255, 255);
  ruedaIzq = izq;
  ruedaDer = der;
  if (cfg.intercambio) { int t = izq; izq = der; der = t; }
  if (cfg.invIzq) izq = -izq;
  if (cfg.invDer) der = -der;
  motor(PIN_IN1, CANAL_IN1, PIN_IN2, CANAL_IN2, ajustar(izq, cfg.factorIzq));
  motor(PIN_IN3, CANAL_IN3, PIN_IN4, CANAL_IN4, ajustar(der, cfg.factorDer));
}

void iniciarMotores() {
  prepararPWM(PIN_IN1, CANAL_IN1);
  prepararPWM(PIN_IN2, CANAL_IN2);
  prepararPWM(PIN_IN3, CANAL_IN3);
  prepararPWM(PIN_IN4, CANAL_IN4);
  mover(0, 0);
}

// ==================== GRABACIÓN Y REPRODUCCIÓN ====================
// Todas estas funciones se llaman con el candado tomado.

void agregarPaso(uint32_t ms, int izq, int der) {
  if (ms == 0 || numPasos >= MAX_PASOS) return;
  ruta[numPasos].ms  = ms;
  ruta[numPasos].izq = izq;
  ruta[numPasos].der = der;
  numPasos++;
}

// Anota un cambio de movimiento mientras se está grabando
void registrar(int izq, int der) {
  if (!grabando) return;
  uint32_t ahora = millis();
  if (!pasoAbierto) {
    if (izq == 0 && der == 0) return;   // se ignora la espera inicial
    pasoAbierto = true;
  } else {
    if (izq == abiertoIzq && der == abiertoDer) return;
    agregarPaso(ahora - abiertoDesde, abiertoIzq, abiertoDer);
    if (numPasos >= MAX_PASOS) {
      grabando = false;
      Serial.println("Ruta llena: grabacion detenida");
    }
  }
  abiertoIzq   = izq;
  abiertoDer   = der;
  abiertoDesde = ahora;
}

// Único punto desde donde se mueven los motores durante la operación
void conducir(int izq, int der) {
  izq = constrain(izq, -255, 255);
  der = constrain(der, -255, 255);
  mover(izq, der);
  registrar(izq, der);
}

void finGrabacion() {
  if (!grabando) return;
  if (pasoAbierto && (abiertoIzq != 0 || abiertoDer != 0))
    agregarPaso(millis() - abiertoDesde, abiertoIzq, abiertoDer);
  // Quita las pausas del final
  while (numPasos > 0 && ruta[numPasos - 1].izq == 0 && ruta[numPasos - 1].der == 0) numPasos--;
  grabando = false;
}

void detenerTodo() {
  reproduciendo = false;
  conducir(0, 0);
  enFailsafe = true;
}

void iniciarGrabacion() {
  detenerTodo();
  numPasos    = 0;
  pasoAbierto = false;
  grabando    = true;
}

bool iniciarReproduccion() {
  finGrabacion();
  detenerTodo();
  if (numPasos == 0) return false;
  reproduciendo = true;
  pasoActual    = 0;
  pasoDesde     = millis();
  mover(ruta[0].izq, ruta[0].der);
  return true;
}

void actualizarReproduccion() {
  if (!reproduciendo || millis() - pasoDesde < ruta[pasoActual].ms) return;
  pasoDesde += ruta[pasoActual].ms;
  pasoActual++;
  if (pasoActual >= numPasos) {
    detenerTodo();
    Serial.println("Ruta terminada");
    return;
  }
  mover(ruta[pasoActual].izq, ruta[pasoActual].der);
}

// Un comando manual siempre cancela la reproducción
void comandoManual(int izq, int der) {
  reproduciendo = false;
  conducir(izq, der);
  ultimoComandoMs = millis();
  enFailsafe      = false;
  comandoDeIA     = false;
}

// La página toma el control: la IA queda bloqueada hasta "Permitir IA"
void tomarControl() {
  if (comandoDeIA) detenerTodo();
  comandoDeIA = false;
  iaPermitida = false;
}

// ==================== COMANDOS DE LA IA (UDP) ====================
bool iaActiva() {
  return iaVista && millis() - ultimoIaMs < IA_ACTIVA_MS;
}

// Entero completo dentro de un rango; false si trae otra cosa
bool leerEntero(const char* s, long minimo, long maximo, long& valor) {
  if (!s || !*s) return false;
  char* fin;
  valor = strtol(s, &fin, 10);
  while (*fin == '\r' || *fin == '\n' || *fin == ' ') fin++;
  return *fin == '\0' && valor >= minimo && valor <= maximo;
}

// Convierte un comando de la IA en velocidades; false si no es válido
bool comandoARuedas(const char* c, const char* p1S, const char* p2S, int& izq, int& der) {
  long p1 = 0, p2 = 0;
  izq = der = 0;
  if (!strcmp(c, "DETENER")) return true;
  if (!strcmp(c, "MOVER")) {
    if (!leerEntero(p1S, -255, 255, p1) || !leerEntero(p2S, -255, 255, p2)) return false;
    izq = p1; der = p2;
    return true;
  }
  if (p1S && !leerEntero(p1S, 0, 255, p1)) return false;
  bool giro = !strcmp(c, "GIRAR_IZQ") || !strcmp(c, "GIRAR_DER");
  int v = p1 > 0 ? p1 : (giro ? IA_VEL_GIRO : IA_VEL_DEFECTO);
  if      (!strcmp(c, "AVANZAR"))    { izq =  v; der =  v; }
  else if (!strcmp(c, "RETROCEDER")) { izq = -v; der = -v; }
  else if (!strcmp(c, "GIRAR_IZQ"))  { izq = -v; der =  v; }
  else if (!strcmp(c, "GIRAR_DER"))  { izq =  v; der = -v; }
  else return false;
  return true;
}

// Procesa un mensaje. Con la clave mal o un SEQ repetido no responde.
void procesarMensajeIA(char* buf) {
  char* resto;
  char* clave = strtok_r(buf,  ";", &resto);
  char* seqS  = strtok_r(NULL,  ";", &resto);
  char* cmd   = strtok_r(NULL,  ";", &resto);
  char* p1S   = strtok_r(NULL,  ";", &resto);
  char* p2S   = strtok_r(NULL,  ";", &resto);
  long seq;
  if (!clave || !cmd || strcmp(clave, cfg.clave) != 0) return;
  if (!leerEntero(seqS, 1, 2147483647L, seq)) return;
  for (char* f = cmd + strlen(cmd); f > cmd && isspace((unsigned char)f[-1]); ) *--f = '\0';

  // Cada vez que se abre el programa usa otro puerto y SEQ vuelve a 1.
  // Solo se acepta otro programa si el anterior ya dejó de enviar.
  IPAddress ip     = udp.remoteIP();
  uint16_t  puerto = udp.remotePort();
  bool mismo = iaVista && ip == iaIP && puerto == iaPuerto;
  if (mismo ? seq <= ultimoSeq : iaActiva()) return;
  iaIP       = ip;
  iaPuerto   = puerto;
  ultimoSeq  = seq;
  ultimoIaMs = millis();
  iaVista    = true;

  int izq, der;
  const char* respuesta;
  if (!comandoARuedas(cmd, p1S, p2S, izq, der)) {
    respuesta = "ERR";
  } else if (!iaPermitida || reproduciendo) {
    respuesta = "MANUAL";
  } else {
    strlcpy(iaComando, cmd, sizeof(iaComando));
    conducir(izq, der);
    ultimoComandoMs = millis();
    enFailsafe      = false;
    comandoDeIA     = true;
    respuesta = "ACK";
  }
  udp.beginPacket(ip, puerto);
  udp.printf("%s;%ld", respuesta, seq);
  udp.endPacket();
}

// Atiende lo que haya llegado (con tope, para no frenar el fail-safe)
void atenderIA() {
  for (int i = 0; i < 8; i++) {
    int tam = udp.parsePacket();
    if (tam <= 0) return;
    char buf[80];
    int n = udp.read(buf, sizeof(buf) - 1);
    if (n <= 0 || tam >= (int)sizeof(buf)) continue;   // vacío o demasiado largo
    buf[n] = '\0';
    procesarMensajeIA(buf);
  }
}

// ---------- Rutas como texto ----------
String rutaATexto() {
  String s;
  s.reserve(numPasos * 18 + 1);
  char linea[32];
  for (int i = 0; i < numPasos; i++) {
    snprintf(linea, sizeof(linea), "%lu,%d,%d\n",
             (unsigned long)ruta[i].ms, ruta[i].izq, ruta[i].der);
    s += linea;
  }
  return s;
}

// Valida TODO el texto antes de reemplazar la ruta en memoria
bool textoARuta(const char* texto) {
  static Paso temporal[MAX_PASOS];
  int n = 0;
  const char* p = texto;
  while (*p) {
    if (*p == '\r' || *p == '\n') { p++; continue; }
    long ms; int izq, der, usados = 0;
    if (sscanf(p, "%ld,%d,%d%n", &ms, &izq, &der, &usados) != 3) return false;
    if (n >= MAX_PASOS || ms < 1 || ms > 600000 ||
        izq < -255 || izq > 255 || der < -255 || der > 255) return false;
    p += usados;
    if (*p && *p != '\r' && *p != '\n') return false;
    temporal[n].ms = ms; temporal[n].izq = izq; temporal[n].der = der;
    n++;
  }
  if (n == 0) return false;
  memcpy(ruta, temporal, n * sizeof(Paso));
  numPasos = n;
  return true;
}

// Solo letras, números, _ y - (máximo 20 caracteres)
bool nombreValido(const char* n) {
  size_t largo = strlen(n);
  if (largo == 0 || largo > 20) return false;
  for (size_t i = 0; i < largo; i++)
    if (!isalnum((unsigned char)n[i]) && n[i] != '_' && n[i] != '-') return false;
  return true;
}

String archivoDe(const char* nombre) { return String("/") + nombre + ".csv"; }

bool guardarRuta(const char* nombre) {
  if (!memoriaLista || numPasos == 0) return false;
  File f = LittleFS.open(archivoDe(nombre), "w");
  if (!f) return false;
  String s = rutaATexto();
  bool ok = f.print(s) == s.length();
  f.close();
  return ok;
}

bool cargarRuta(const char* nombre) {
  if (!memoriaLista || !LittleFS.exists(archivoDe(nombre))) return false;
  File f = LittleFS.open(archivoDe(nombre), "r");
  if (!f || f.size() > MAX_TEXTO) return false;
  String s = f.readString();
  f.close();
  return textoARuta(s.c_str());
}

// ==================== CÁMARA ====================
void aplicarImagen() {
  if (!camaraLista) return;
  sensor_t* s = esp_camera_sensor_get();
  if (!s) return;
  s->set_vflip(s, cfg.voltear ? 1 : 0);
  s->set_hmirror(s, cfg.espejo ? 1 : 0);
}

bool iniciarCamara() {
  camera_config_t config = {};
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer   = LEDC_TIMER_0;
  config.pin_d0 = Y2_GPIO_NUM;  config.pin_d1 = Y3_GPIO_NUM;
  config.pin_d2 = Y4_GPIO_NUM;  config.pin_d3 = Y5_GPIO_NUM;
  config.pin_d4 = Y6_GPIO_NUM;  config.pin_d5 = Y7_GPIO_NUM;
  config.pin_d6 = Y8_GPIO_NUM;  config.pin_d7 = Y9_GPIO_NUM;
  config.pin_xclk     = XCLK_GPIO_NUM;
  config.pin_pclk     = PCLK_GPIO_NUM;
  config.pin_vsync    = VSYNC_GPIO_NUM;
  config.pin_href     = HREF_GPIO_NUM;
  config.pin_sccb_sda = SIOD_GPIO_NUM;
  config.pin_sccb_scl = SIOC_GPIO_NUM;
  config.pin_pwdn     = PWDN_GPIO_NUM;
  config.pin_reset    = RESET_GPIO_NUM;
  config.xclk_freq_hz = 20000000;
  config.pixel_format = PIXFORMAT_JPEG;
  config.frame_size   = FRAMESIZE_QVGA;      // 320x240
  config.jpeg_quality = 20;
  config.grab_mode    = CAMERA_GRAB_LATEST;  // siempre el cuadro más reciente
  if (psramFound()) {
    config.fb_count    = 2;
    config.fb_location = CAMERA_FB_IN_PSRAM;
  } else {
    config.fb_count    = 1;
    config.fb_location = CAMERA_FB_IN_DRAM;
  }
  if (esp_camera_init(&config) != ESP_OK) return false;
  camaraLista = true;
  aplicarImagen();
  return true;
}

// ==================== SERVIDOR DE VIDEO MJPEG (puerto 81) ====================
#define PART_BOUNDARY "123456789000000000000987654321"
static const char* STREAM_CONTENT_TYPE = "multipart/x-mixed-replace;boundary=" PART_BOUNDARY;
static const char* STREAM_BOUNDARY     = "\r\n--" PART_BOUNDARY "\r\n";
static const char* STREAM_PART         = "Content-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n";

static esp_err_t manejadorStream(httpd_req_t* req) {
  char encabezado[64];
  esp_err_t res = httpd_resp_set_type(req, STREAM_CONTENT_TYPE);
  if (res != ESP_OK) return res;
  // Permite que la página lea los pixeles para el análisis de visión
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");

  while (true) {
    camera_fb_t* fb = esp_camera_fb_get();
    if (!fb) { res = ESP_FAIL; break; }
    size_t largo = snprintf(encabezado, sizeof(encabezado), STREAM_PART, fb->len);
    res = httpd_resp_send_chunk(req, STREAM_BOUNDARY, strlen(STREAM_BOUNDARY));
    if (res == ESP_OK) res = httpd_resp_send_chunk(req, encabezado, largo);
    if (res == ESP_OK) res = httpd_resp_send_chunk(req, (const char*)fb->buf, fb->len);
    esp_camera_fb_return(fb);
    if (res != ESP_OK) break;   // el navegador cerró la conexión
  }
  return res;
}

void iniciarServidorVideo() {
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.server_port      = 81;
  config.ctrl_port        = config.ctrl_port + 1;  // distinto al de la página
  config.max_open_sockets = 3;
  config.lru_purge_enable = true;
  if (httpd_start(&servidorStream, &config) != ESP_OK) {
    Serial.println("ERROR: no se pudo iniciar el video");
    return;
  }
  httpd_uri_t uriStream = {};
  uriStream.uri = "/stream"; uriStream.method = HTTP_GET; uriStream.handler = manejadorStream;
  httpd_register_uri_handler(servidorStream, &uriStream);
}

// ==================== SERVIDOR WEB (puerto 80) ====================
// Lee un parámetro de la URL (?nombre=valor)
bool parametro(httpd_req_t* req, const char* nombre, char* destino, size_t tam) {
  char consulta[160];
  if (httpd_req_get_url_query_str(req, consulta, sizeof(consulta)) != ESP_OK) return false;
  return httpd_query_key_value(consulta, nombre, destino, tam) == ESP_OK;
}

esp_err_t responder(httpd_req_t* req, const char* estado, const char* texto) {
  httpd_resp_set_status(req, estado);
  httpd_resp_set_type(req, "text/plain; charset=utf-8");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  return httpd_resp_sendstr(req, texto);
}

bool autorizado(httpd_req_t* req) {
  char k[64];
  bool ok = false;
  if (parametro(req, "k", k, sizeof(k))) {
    xSemaphoreTake(candado, portMAX_DELAY);
    ok = strcmp(k, cfg.clave) == 0;
    xSemaphoreGive(candado);
  }
  if (!ok) responder(req, "403 Forbidden", "Clave incorrecta");
  return ok;
}

// Lee todo el cuerpo de un POST. Hay que liberar el resultado con free().
char* leerCuerpo(httpd_req_t* req, size_t maximo) {
  size_t largo = req->content_len;
  if (largo == 0 || largo > maximo) return NULL;
  char* texto = (char*)malloc(largo + 1);
  if (!texto) return NULL;
  size_t leido = 0;
  while (leido < largo) {
    int r = httpd_req_recv(req, texto + leido, largo - leido);
    if (r <= 0) { free(texto); return NULL; }
    leido += r;
  }
  texto[largo] = '\0';
  return texto;
}

// Convierte "%20" y "+" en caracteres normales (formularios web)
void decodificarURL(char* s) {
  char* out = s;
  for (char* p = s; *p; p++) {
    if (*p == '+') *out++ = ' ';
    else if (*p == '%' && isxdigit((unsigned char)p[1]) && isxdigit((unsigned char)p[2])) {
      char hex[3] = { p[1], p[2], 0 };
      *out++ = (char)strtol(hex, NULL, 16);
      p += 2;
    } else *out++ = *p;
  }
  *out = '\0';
}

// Lee un campo de un formulario (a=1&b=2); false si no viene
bool campo(const char* cuerpo, const char* nombre, char* destino, size_t tam) {
  if (httpd_query_key_value(cuerpo, nombre, destino, tam) != ESP_OK) return false;
  decodificarURL(destino);
  return true;
}

// Agrega texto a un JSON escapando comillas y diagonales
void jsonTexto(String& j, const char* s) {
  j += '"';
  for (; *s; s++) {
    if (*s == '"' || *s == '\\') j += '\\';
    j += *s;
  }
  j += '"';
}

static esp_err_t manejadorPagina(httpd_req_t* req) {
  httpd_resp_set_type(req, "text/html; charset=utf-8");
  return httpd_resp_send(req, PAGINA_HTML, HTTPD_RESP_USE_STRLEN);
}

// /cmd?k=CLAVE&i=200&d=200
static esp_err_t manejadorCmd(httpd_req_t* req) {
  if (!autorizado(req)) return ESP_OK;
  char i[8], d[8];
  if (!parametro(req, "i", i, sizeof(i)) || !parametro(req, "d", d, sizeof(d)))
    return responder(req, "400 Bad Request", "Faltan valores");
  xSemaphoreTake(candado, portMAX_DELAY);
  tomarControl();
  comandoManual(atoi(i), atoi(d));
  xSemaphoreGive(candado);
  return responder(req, "200 OK", "OK");
}

// /accion?k=CLAVE&a=grabar|fin|play|stop|guardar|cargar|borrar|ia&n=nombre
static esp_err_t manejadorAccion(httpd_req_t* req) {
  if (!autorizado(req)) return ESP_OK;
  char a[12] = "", n[24] = "";
  parametro(req, "a", a, sizeof(a));
  parametro(req, "n", n, sizeof(n));

  const char* estado = "200 OK";
  const char* texto  = "OK";

  xSemaphoreTake(candado, portMAX_DELAY);
  // Cualquier acción de la página bloquea a la IA, menos "ia" (que la permite)
  if (strcmp(a, "ia")) tomarControl();
  if (!strcmp(a, "ia")) {
    finGrabacion();
    detenerTodo();
    comandoDeIA = false;
    iaPermitida = true;
    texto = "IA permitida: el auto puede moverse solo";
  }
  else if (!strcmp(a, "grabar")) { iniciarGrabacion(); texto = "Grabando: maneja el auto"; }
  else if (!strcmp(a, "fin"))    { finGrabacion(); detenerTodo(); texto = "Grabacion terminada"; }
  else if (!strcmp(a, "stop"))   { finGrabacion(); detenerTodo(); texto = "Detenido"; }
  else if (!strcmp(a, "play")) {
    if (iniciarReproduccion()) texto = "Reproduciendo";
    else { estado = "409 Conflict"; texto = "No hay ruta en memoria"; }
  }
  else if (!strcmp(a, "guardar") || !strcmp(a, "cargar") || !strcmp(a, "borrar")) {
    if (grabando || reproduciendo) { estado = "409 Conflict"; texto = "Primero deten el auto"; }
    else if (!nombreValido(n))     { estado = "400 Bad Request"; texto = "Nombre no valido"; }
    else {
      detenerTodo();
      bool ok;
      if      (a[0] == 'g') ok = guardarRuta(n);
      else if (a[0] == 'c') ok = cargarRuta(n);
      else                  ok = memoriaLista && LittleFS.remove(archivoDe(n));
      if (!ok) { estado = "409 Conflict"; texto = "No se pudo completar"; }
    }
  }
  else { estado = "400 Bad Request"; texto = "Accion desconocida"; }
  xSemaphoreGive(candado);

  return responder(req, estado, texto);
}

static esp_err_t manejadorEstado(httpd_req_t* req) {
  if (!autorizado(req)) return ESP_OK;
  char json[320];
  xSemaphoreTake(candado, portMAX_DELAY);
  uint32_t total = 0;
  for (int i = 0; i < numPasos; i++) total += ruta[i].ms;
  snprintf(json, sizeof(json),
           "{\"grabando\":%s,\"reproduciendo\":%s,\"pasos\":%d,\"paso\":%d,\"ms\":%lu,"
           "\"ia\":%s,\"iaPermitida\":%s,\"iaCmd\":\"%s\",\"izq\":%d,\"der\":%d}",
           grabando ? "true" : "false", reproduciendo ? "true" : "false",
           numPasos, reproduciendo ? pasoActual + 1 : 0, (unsigned long)total,
           iaActiva() ? "true" : "false", iaPermitida ? "true" : "false",
           comandoDeIA && !enFailsafe ? iaComando : "-", ruedaIzq, ruedaDer);
  xSemaphoreGive(candado);
  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  return httpd_resp_sendstr(req, json);
}

// Lista de rutas guardadas, un nombre por línea
static esp_err_t manejadorLista(httpd_req_t* req) {
  if (!autorizado(req)) return ESP_OK;
  String lista;
  xSemaphoreTake(candado, portMAX_DELAY);
  if (memoriaLista) {
    File raiz = LittleFS.open("/");
    for (File f = raiz.openNextFile(); f; f = raiz.openNextFile()) {
      String n = f.name();
      if (n.startsWith("/")) n.remove(0, 1);
      if (n.endsWith(".csv")) lista += n.substring(0, n.length() - 4) + "\n";
    }
  }
  xSemaphoreGive(candado);
  return responder(req, "200 OK", lista.c_str());
}

// GET /ruta: descarga la ruta que está en memoria
static esp_err_t manejadorBajar(httpd_req_t* req) {
  if (!autorizado(req)) return ESP_OK;
  xSemaphoreTake(candado, portMAX_DELAY);
  String s = rutaATexto();
  xSemaphoreGive(candado);
  return responder(req, "200 OK", s.c_str());
}

// POST /ruta: sube una ruta desde el navegador a la memoria
static esp_err_t manejadorSubir(httpd_req_t* req) {
  if (!autorizado(req)) return ESP_OK;
  char* texto = leerCuerpo(req, MAX_TEXTO);
  if (!texto) return responder(req, "400 Bad Request", "Archivo vacio, muy grande o sin memoria");

  xSemaphoreTake(candado, portMAX_DELAY);
  bool ocupado = grabando || reproduciendo;
  bool ok = !ocupado && textoARuta(texto);
  xSemaphoreGive(candado);
  free(texto);

  if (ocupado) return responder(req, "409 Conflict", "Primero deten el auto");
  if (!ok)     return responder(req, "400 Bad Request", "Formato de ruta no valido");
  return responder(req, "200 OK", "Ruta cargada en memoria");
}

// GET /config: ajustes actuales en JSON
static esp_err_t manejadorVerConfig(httpd_req_t* req) {
  if (!autorizado(req)) return ESP_OK;
  xSemaphoreTake(candado, portMAX_DELAY);
  Config c = cfg;
  xSemaphoreGive(candado);

  char num[24];
  String j = "{\"ap\":";      jsonTexto(j, c.apNombre);
  j += ",\"pass\":";          jsonTexto(j, c.apPassword);
  j += ",\"clave\":";         jsonTexto(j, c.clave);
  j += ",\"canal\":";         j += c.canal;
  j += ",\"invI\":";          j += c.invIzq ? "true" : "false";
  j += ",\"invD\":";          j += c.invDer ? "true" : "false";
  j += ",\"swap\":";          j += c.intercambio ? "true" : "false";
  j += ",\"vmin\":";          j += c.velMinima;
  j += ",\"vini\":";          j += c.velInicial;
  snprintf(num, sizeof(num), "%.2f", c.factorIzq);  j += ",\"fI\":"; j += num;
  snprintf(num, sizeof(num), "%.2f", c.factorDer);  j += ",\"fD\":"; j += num;
  j += ",\"fs\":";            j += c.failsafeMs;
  j += ",\"vflip\":";         j += c.voltear ? "true" : "false";
  j += ",\"hmir\":";          j += c.espejo ? "true" : "false";
  j += ",\"camara\":";        j += camaraLista ? "true" : "false";
  j += "}";

  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  return httpd_resp_sendstr(req, j.c_str());
}

// POST /config: guarda los ajustes (formulario a=1&b=2, o fabrica=1)
static esp_err_t manejadorGuardarConfig(httpd_req_t* req) {
  if (!autorizado(req)) return ESP_OK;
  char* cuerpo = leerCuerpo(req, 1024);
  if (!cuerpo) return responder(req, "400 Bad Request", "Datos vacios o muy grandes");

  xSemaphoreTake(candado, portMAX_DELAY);
  Config c = cfg;
  xSemaphoreGive(candado);

  char v[200];
  bool fabrica = campo(cuerpo, "fabrica", v, sizeof(v)) && !strcmp(v, "1");
  if (fabrica) {
    configFabrica(c);
  } else {
    if (campo(cuerpo, "ap",    v, sizeof(v))) strlcpy(c.apNombre,   v, sizeof(c.apNombre));
    if (campo(cuerpo, "pass",  v, sizeof(v))) strlcpy(c.apPassword, v, sizeof(c.apPassword));
    if (campo(cuerpo, "clave", v, sizeof(v))) strlcpy(c.clave,      v, sizeof(c.clave));
    if (campo(cuerpo, "canal", v, sizeof(v))) c.canal       = constrain(atoi(v), 0, 255);
    if (campo(cuerpo, "invI",  v, sizeof(v))) c.invIzq      = !strcmp(v, "1");
    if (campo(cuerpo, "invD",  v, sizeof(v))) c.invDer      = !strcmp(v, "1");
    if (campo(cuerpo, "swap",  v, sizeof(v))) c.intercambio = !strcmp(v, "1");
    if (campo(cuerpo, "vmin",  v, sizeof(v))) c.velMinima   = constrain(atoi(v), 0, 255);
    if (campo(cuerpo, "vini",  v, sizeof(v))) c.velInicial  = constrain(atoi(v), 0, 255);
    if (campo(cuerpo, "fI",    v, sizeof(v))) c.factorIzq   = atof(v);
    if (campo(cuerpo, "fD",    v, sizeof(v))) c.factorDer   = atof(v);
    if (campo(cuerpo, "fs",    v, sizeof(v))) c.failsafeMs  = constrain(atoi(v), 0, 60000);
    if (campo(cuerpo, "vflip", v, sizeof(v))) c.voltear     = !strcmp(v, "1");
    if (campo(cuerpo, "hmir",  v, sizeof(v))) c.espejo      = !strcmp(v, "1");
  }
  free(cuerpo);

  if (!configValida(c))
    return responder(req, "400 Bad Request",
      "Ajustes no validos: red 1-32 caracteres, contrasena 8-63, clave 4-20 letras/numeros");

  xSemaphoreTake(candado, portMAX_DELAY);
  bool cambiaRed = strcmp(c.apNombre, cfg.apNombre) || strcmp(c.apPassword, cfg.apPassword) ||
                   c.canal != cfg.canal;
  bool ok = fabrica ? (borrarConfig(), true) : guardarConfig(c);
  if (ok) {
    tomarControl();
    detenerTodo();
    cfg = c;            // motores, cámara y clave se aplican al instante
    mover(0, 0);
    aplicarImagen();
    if (cambiaRed) reiniciarEn = millis() + 1500;
  }
  xSemaphoreGive(candado);

  if (!ok) return responder(req, "500 Internal Server Error", "No se pudo guardar");
  if (cambiaRed) return responder(req, "200 OK",
      "Guardado. El auto se reinicia: conectate otra vez a su red");
  return responder(req, "200 OK", "Ajustes guardados");
}

void registrarRuta(const char* uri, httpd_method_t metodo, esp_err_t (*manejador)(httpd_req_t*)) {
  httpd_uri_t u = {};
  u.uri     = uri;
  u.method  = metodo;
  u.handler = manejador;
  httpd_register_uri_handler(servidorWeb, &u);
}

void iniciarServidorWeb() {
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.server_port      = 80;
  config.max_open_sockets = 5;
  config.max_uri_handlers = 12;
  config.stack_size       = 8192;
  config.lru_purge_enable = true;
  if (httpd_start(&servidorWeb, &config) != ESP_OK) {
    Serial.println("ERROR: no se pudo iniciar la pagina web");
    return;
  }
  registrarRuta("/",       HTTP_GET,  manejadorPagina);
  registrarRuta("/cmd",    HTTP_GET,  manejadorCmd);
  registrarRuta("/accion", HTTP_GET,  manejadorAccion);
  registrarRuta("/estado", HTTP_GET,  manejadorEstado);
  registrarRuta("/rutas",  HTTP_GET,  manejadorLista);
  registrarRuta("/ruta",   HTTP_GET,  manejadorBajar);
  registrarRuta("/ruta",   HTTP_POST, manejadorSubir);
  registrarRuta("/config", HTTP_GET,  manejadorVerConfig);
  registrarRuta("/config", HTTP_POST, manejadorGuardarConfig);
}

// ==================== WI-FI (punto de acceso propio) ====================
void iniciarRedPropia() {
  WiFi.mode(WIFI_AP);
  WiFi.setSleep(false);
  WiFi.softAPConfig(AP_IP, AP_IP, AP_MASCARA);
  if (!WiFi.softAP(cfg.apNombre, cfg.apPassword, cfg.canal, 0, AP_MAX_CLIENTES)) {
    Serial.println("ERROR: no se pudo crear la red. Reiniciando...");
    delay(2000);
    ESP.restart();
  }
  WiFi.setTxPower(WIFI_POWER_19_5dBm);
  Serial.println("============================================");
  Serial.print  ("  Red del auto: ");
  Serial.println(cfg.apNombre);
  Serial.print  ("  Contrasena:   ");
  Serial.println(cfg.apPassword);
  Serial.print  ("  Control:      http://");
  Serial.println(WiFi.softAPIP());
  Serial.print  ("  Video:        http://");
  Serial.print  (WiFi.softAPIP());
  Serial.println(":81/stream");
  Serial.print  ("  IA (laptop):  UDP puerto ");
  Serial.println(UDP_PORT);
  Serial.println("============================================");
}

// Durante los primeros 3 s después de encender: si presionan BOOT
// (o unen IO0 con GND) y lo mantienen 3 s, se borran los ajustes.
// Ojo: si se presiona ANTES de encender, el ESP32 entra a modo programación.
void revisarReinicioFabrica() {
  pinMode(PIN_BOOT, INPUT_PULLUP);
  Serial.println("Para valores de fabrica: manten BOOT 3 s ahora...");
  uint32_t inicio = millis();
  while (millis() - inicio < 3000) {
    if (digitalRead(PIN_BOOT) == LOW) {
      uint32_t desde = millis();
      while (digitalRead(PIN_BOOT) == LOW) {
        if (millis() - desde > 3000) {
          borrarConfig();
          Serial.println("Ajustes borrados: valores de fabrica");
          return;
        }
        delay(10);
      }
    }
    delay(10);
  }
}

// ==================== SETUP ====================
void setup() {
  Serial.begin(115200);
  Serial.println("\nIniciando vehiculo (firmware v3)...");

  revisarReinicioFabrica();   // usa GPIO0: va ANTES de la cámara
  cargarConfig();
  pinMode(LED_FLASH_PIN, OUTPUT);
  digitalWrite(LED_FLASH_PIN, LOW);
  if (!iniciarCamara()) Serial.println("AVISO: camara no encontrada, sigo sin video");
  iniciarMotores();   // después de la cámara, motores apagados
  candado = xSemaphoreCreateMutex();
  memoriaLista = LittleFS.begin(true);   // true: formatea si hace falta
  if (!memoriaLista) Serial.println("AVISO: sin memoria para guardar rutas");
  iniciarRedPropia();
  iniciarServidorWeb();
  if (camaraLista) iniciarServidorVideo();
  if (!udp.begin(UDP_PORT)) Serial.println("ERROR: no se pudo abrir el puerto UDP de la IA");
  Serial.println("Listo. Esperando comandos (detenido).");
}

// ==================== LOOP ====================
void loop() {
  xSemaphoreTake(candado, portMAX_DELAY);

  // 0) Comandos de la IA
  atenderIA();

  // 1) Avanzar la ruta que se esté reproduciendo
  actualizarReproduccion();

  // 2) FAIL-SAFE: sin comandos recientes -> detenerse
  //    (con la IA nunca espera más de IA_FAILSAFE_MS)
  uint32_t limite = cfg.failsafeMs;
  if (comandoDeIA && limite > IA_FAILSAFE_MS) limite = IA_FAILSAFE_MS;
  if (!reproduciendo && !enFailsafe && millis() - ultimoComandoMs > limite) {
    detenerTodo();
    Serial.println("FAIL-SAFE: sin comandos, auto detenido");
  }

  // 3) Si se desconecta el último dispositivo de la red del auto, detenerse
  if (WiFi.softAPgetStationNum() == 0 && (reproduciendo || !enFailsafe)) {
    detenerTodo();
    Serial.println("Nadie conectado a la red del auto: detenido");
  }

  // 4) Reinicio pendiente (cambió el nombre o la contraseña de la red)
  bool reiniciar = reiniciarEn && (int32_t)(millis() - reiniciarEn) >= 0;
  xSemaphoreGive(candado);

  if (reiniciar) {
    Serial.println("Reiniciando para aplicar la nueva red...");
    delay(100);
    ESP.restart();
  }
  delay(1);
}
