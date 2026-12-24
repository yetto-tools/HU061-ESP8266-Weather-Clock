// Reloj del clima (es-GT) para ESP-01 con OLED I2C: Wi-Fi + NTP + Open-Meteo, sin cuentas ni claves.
// Página en http://relojclima.local y actualización por Wi-Fi (OTA). Usuario: admin.
// Botón (KEY1, GPIO3/RX a GND): pulsación corta = encender pantalla / cambiar vista;
// larga = Wi-Fi y página web 5 minutos; presionado al encender = portal de configuración.
// El Wi-Fi solo se enciende para consultar el clima, para que el chip caliente menos.
#include <Arduino.h>
#include <ArduinoJson.h>
#include <ArduinoOTA.h>
#include <EEPROM.h>
#include <ESP8266HTTPClient.h>
#include <ESP8266WebServer.h>
#include <ESP8266WiFi.h>
#include <ESP8266mDNS.h>
#include <SSD1306Wire.h>
#include <WiFiManager.h>
#include <Wire.h>
#include <time.h>

#include "meteocons.h"

struct Config {
  uint32_t magic;
  char city[48];
  char country[3];  // código ISO de 2 letras, opcional
  char pass[33];    // protege los cambios desde la web y el OTA
};
const uint32_t MAGIC = 0x434C4B32;
const unsigned long WEATHER_OK_MS = 30UL * 60 * 1000;
const unsigned long WEATHER_RETRY_MS = 5UL * 60 * 1000;
const unsigned long SCREEN_MS = 60UL * 1000;
const unsigned long WEB_MS = 5UL * 60 * 1000;
const unsigned long CONNECT_MS = 30UL * 1000;
const uint8_t BUTTON = 3;

Config cfg;
float lat, lon;
bool located = false;
long utcOffset = 0;  // segundos; Open-Meteo lo da según la ciudad, con horario de verano
bool haveOffset = false;
unsigned long nextWeather = 0, lastDraw = 0;
ESP8266WebServer server(80);
struct Day { float max, min, rain, uv; int code; };
struct { bool ok; float temp, feels, wind; int hum, code, dir; bool night; Day day[3]; } weather;
SSD1306Wire oled(0x3C, 0, 2);  // SDA = IO0, SCL = IO2 (esquema HU-061)
bool radioOn = true, screenOn = true;
uint8_t page = 0;
unsigned long screenUntil, webUntil, radioSince, pageSince;
const unsigned long PAGE_MS = 5000;  // las vistas avanzan solas

void message(const String &a, const String &b = "", const String &c = "") {
  oled.clear();
  oled.setTextAlignment(TEXT_ALIGN_CENTER);
  oled.setFont(ArialMT_Plain_10);
  oled.drawString(64, 10, a);
  oled.drawString(64, 26, b);
  oled.drawString(64, 42, c);
  oled.display();
}

// Texto con un bloque que va y viene: la espera no tiene un porcentaje conocido.
void loading(const String &text) {
  int x = millis() / 15 % 152;
  if (x > 76) x = 152 - x;
  oled.clear();
  oled.setTextAlignment(TEXT_ALIGN_CENTER);
  oled.setFont(ArialMT_Plain_10);
  oled.drawString(64, 18, text);
  oled.drawRect(14, 38, 100, 8);
  oled.fillRect(16 + x, 40, 20, 4);
  oled.display();
}

void saveConfig() {
  EEPROM.put(0, cfg);
  EEPROM.commit();
}

void setupWiFi(bool portal) {
  WiFiManager wm;
  WiFiManagerParameter city("city", "Ciudad", cfg.city, sizeof(cfg.city) - 1);
  WiFiManagerParameter country("country", "País (2 letras, opcional)", cfg.country, 2);
  WiFiManagerParameter pass("pass", "Clave de administración (mínimo 8)", "", sizeof(cfg.pass) - 1, "type='password'");
  wm.addParameter(&pass);
  wm.addParameter(&city);
  wm.addParameter(&country);
  wm.setTitle("Reloj del clima");
  wm.setConfigPortalTimeout(300);
  wm.setBreakAfterConfig(true);
  wm.setAPCallback([](WiFiManager *) { message("Modo configuración", "Red: RelojClima", "IP: 192.168.4.1"); });
  loading("Conectando...");

  // Se conecta aquí primero para animar la barra: autoConnect bloquea y no deja dibujar.
  if (!portal && cfg.city[0] && cfg.pass[0] && WiFi.SSID().length()) {
    WiFi.mode(WIFI_STA);
    WiFi.begin();
    unsigned long start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < CONNECT_MS) {
      loading("Conectando...");
      delay(50);
    }
  }

  // Sin ciudad o clave guardadas se abre el portal aunque el Wi-Fi ya esté memorizado.
  if (!portal && cfg.city[0] && cfg.pass[0]) wm.autoConnect("RelojClima");
  else wm.startConfigPortal("RelojClima");

  if (city.getValue()[0]) {
    strlcpy(cfg.city, city.getValue(), sizeof(cfg.city));
    strlcpy(cfg.country, country.getValue(), sizeof(cfg.country));
    if (strlen(pass.getValue()) >= 8) strlcpy(cfg.pass, pass.getValue(), sizeof(cfg.pass));
    saveConfig();
  }
  if (WiFi.status() != WL_CONNECTED || !cfg.city[0] || !cfg.pass[0]) ESP.restart();
}

String urlEncode(const char *s) {
  String out;
  for (; *s; s++) {
    if (isalnum((unsigned char)*s)) out += *s;
    else {
      char hex[4];
      snprintf(hex, sizeof(hex), "%%%02X", (unsigned char)*s);
      out += hex;
    }
  }
  return out;
}

bool getJson(const String &url, JsonDocument &doc) {
  WiFiClient client;
  HTTPClient http;
  http.useHTTP10(true);  // evita respuestas troceadas al leer el stream
  if (!http.begin(client, url)) return false;
  int code = http.GET();
  bool ok = code == HTTP_CODE_OK && !deserializeJson(doc, http.getStream());
  if (!ok) Serial.printf("Error HTTP/JSON (%d)\n", code);
  http.end();
  return ok;
}

bool locateCity() {
  String url = "http://geocoding-api.open-meteo.com/v1/search?count=1&language=es&name=" + urlEncode(cfg.city);
  if (cfg.country[0]) url += "&countryCode=" + urlEncode(cfg.country);
  JsonDocument doc;
  if (!getJson(url, doc)) return false;
  JsonObject r = doc["results"][0];
  if (r.isNull()) {
    Serial.println("Ciudad no encontrada. Cámbiala en la página web.");
    return false;
  }
  lat = r["latitude"];
  lon = r["longitude"];
  Serial.printf("Ubicación: %s, %s\n", r["name"] | "?", r["country"] | "?");
  return true;
}

bool updateWeather() {
  if (!located && !(located = locateCity())) return false;
  String url = "http://api.open-meteo.com/v1/forecast?latitude=" + String(lat, 4) +
               "&longitude=" + String(lon, 4) +
               "&current=temperature_2m,apparent_temperature,relative_humidity_2m,weather_code,"
               "wind_speed_10m,wind_direction_10m,is_day"
               "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_sum,uv_index_max"
               "&forecast_days=3&timezone=auto";
  JsonDocument doc;
  if (!getJson(url, doc) || doc["current"].isNull()) return false;
  utcOffset = doc["utc_offset_seconds"];
  haveOffset = true;
  JsonObject c = doc["current"], d = doc["daily"];
  weather.ok = true;
  weather.temp = c["temperature_2m"];
  weather.feels = c["apparent_temperature"];
  weather.hum = c["relative_humidity_2m"];
  weather.code = c["weather_code"];
  weather.wind = c["wind_speed_10m"];
  weather.dir = c["wind_direction_10m"];
  weather.night = c["is_day"] == 0;
  for (int i = 0; i < 3; i++)
    weather.day[i] = {d["temperature_2m_max"][i], d["temperature_2m_min"][i], d["precipitation_sum"][i],
                      d["uv_index_max"][i], d["weather_code"][i]};
  Serial.printf("Clima: %.1f °C, humedad %d %%, código %d\n", weather.temp, weather.hum, weather.code);
  return true;
}

// Hora local como texto; vacío mientras no haya NTP y zona horaria.
String localTime() {
  time_t now = time(nullptr);
  if (!haveOffset || now <= 1700000000) return "";
  now += utcOffset;
  char buf[24];
  strftime(buf, sizeof(buf), "%d/%m/%Y %H:%M:%S", gmtime(&now));
  return buf;
}

// Códigos WMO que devuelve Open-Meteo.
const char *describe(int code) {
  if (code == 0) return "Despejado";
  if (code <= 3) return "Nublado";
  if (code <= 48) return "Niebla";
  if (code <= 57) return "Llovizna";
  if (code <= 67) return "Lluvia";
  if (code <= 77) return "Nieve";
  if (code <= 82) return "Chubascos";
  if (code <= 86) return "Nevadas";
  return "Tormenta";
}

const char *const DAYS[] = {"dom", "lun", "mar", "mié", "jue", "vie", "sáb"};
const char *const WINDS[] = {"N", "NE", "E", "SE", "S", "SO", "O", "NO"};

// Diseño de pantallas inspirado en kyuucr/hu061-openmeteo-fw (MIT, Copyright (c) 2026 CR).

// Carácter de la fuente Meteocons para cada código WMO.
const char *weatherIcon(int code, bool day) {
  if (code == 0) return day ? "B" : "C";
  if (code == 1) return day ? "H" : "4";
  if (code == 2) return day ? "N" : "5";
  if (code == 3) return "Y";
  if (code <= 48) return "M";
  if (code <= 57) return day ? "Q" : "7";
  if (code <= 67 || (code >= 80 && code <= 82)) return day ? "R" : "8";
  if (code <= 86) return day ? "W" : "#";
  return day ? "P" : "6";
}

// Barra inferior: dato izquierdo, puntos de página y ciudad.
void footer(const String &left) {
  String place = cfg.city;
  place.replace("Ciudad de ", "");
  oled.setFont(ArialMT_Plain_10);
  while (place.length() && oled.getStringWidth(place) > 53) {
    int k = place.length() - 1;  // quita un carácter entero (UTF-8)
    while (k > 0 && (place[k] & 0xC0) == 0x80) k--;
    place.remove(k);
  }
  oled.drawHorizontalLine(0, 52, 128);
  oled.setTextAlignment(TEXT_ALIGN_LEFT);
  oled.drawString(1, 54, left);
  oled.setTextAlignment(TEXT_ALIGN_RIGHT);
  oled.drawString(127, 54, place);
  for (int i = 0; i < 3; i++) {
    if (i == page) oled.fillRect(58 + i * 5, 59, 3, 3);
    else oled.setPixel(59 + i * 5, 60);
  }
}

String range(const Day &d) { return String(d.min, 0) + "|" + String(d.max, 0); }

// Vistas: 0 reloj, 1 ahora y mañana, 2 pronóstico de 3 días.
void drawScreen() {
  time_t now = time(nullptr);
  if (!haveOffset || now <= 1700000000) {
    loading("Actualizando el clima...");
    return;
  }
  now += utcOffset;
  struct tm t = *gmtime(&now);
  char hm[6], full[9], date[32];
  strftime(hm, sizeof(hm), "%H:%M", &t);
  strftime(full, sizeof(full), "%H:%M:%S", &t);
  snprintf(date, sizeof(date), "%02d/%02d/%04d  %s", t.tm_mday, t.tm_mon + 1, t.tm_year + 1900, DAYS[t.tm_wday]);

  oled.clear();
  oled.setTextAlignment(TEXT_ALIGN_CENTER);
  if (page == 0 || !weather.ok) {
    oled.setFont(ArialMT_Plain_16);
    oled.drawString(64, 5, date);
    oled.setFont(ArialMT_Plain_24);
    oled.drawString(64, 22, full);
    footer(weather.ok ? String(weather.temp, 0) + "°C" : String());
  } else if (page == 1) {
    oled.setFont(Meteocons_Plain_36);
    oled.drawString(18, 0, weatherIcon(weather.code, !weather.night));
    oled.setTextAlignment(TEXT_ALIGN_LEFT);
    oled.setFont(ArialMT_Plain_24);
    oled.drawString(38, 0, String(weather.temp, 0) + "°C");
    oled.setFont(ArialMT_Plain_10);
    oled.drawString(38, 26, String(weather.feels, 0) + "° | " + weather.hum + "%");
    String line = String(describe(weather.code)) + " | " + String(weather.wind, 0) + "km/h";
    if (oled.getStringWidth(line) > 91) line = describe(weather.code);
    oled.drawString(0, 38, line);
    oled.drawVerticalLine(93, 2, 46);
    oled.setTextAlignment(TEXT_ALIGN_CENTER);
    oled.drawString(111, 0, DAYS[(t.tm_wday + 1) % 7]);
    oled.setFont(Meteocons_Plain_21);
    oled.drawString(111, 12, weatherIcon(weather.day[1].code, true));
    oled.setFont(ArialMT_Plain_10);
    oled.drawString(111, 36, range(weather.day[1]));
    footer(hm);
  } else {
    for (int i = 0; i < 3; i++) {
      int x = 20 + i * 44;
      time_t day = now + i * 86400;
      char label[6];
      strftime(label, sizeof(label), "%d/%m", gmtime(&day));
      oled.setFont(ArialMT_Plain_10);
      oled.drawString(x, 0, label);
      oled.drawString(x, 34, range(weather.day[i]));
      oled.setFont(Meteocons_Plain_21);
      oled.drawString(x, 12, weatherIcon(weather.day[i].code, true));
    }
    footer(hm);
  }
  oled.display();
}

String htmlEscape(const char *s) {
  String out = s;
  out.replace("&", "&amp;");
  out.replace("<", "&lt;");
  out.replace("\'", "&#39;");
  out.replace("\"", "&quot;");
  return out;
}

void handleRoot() {
  webUntil = millis() + WEB_MS;
  String now = localTime();
  String p = F("<!DOCTYPE html><html lang='es'><meta charset='utf-8'>"
               "<meta name='viewport' content='width=device-width,initial-scale=1'>"
               "<title>Reloj del clima</title>"
               "<style>body{font-family:sans-serif;max-width:22em;margin:auto;padding:1em;text-align:center}"
               "b{font-size:3em}input,button{font-size:1em;padding:.4em;margin:.2em}</style>");
  p += "<h2>" + htmlEscape(cfg.city) + "</h2><p>" + (now.length() ? now : String("Sincronizando hora...")) + "</p>";
  if (weather.ok) {
    p += "<b>" + String(weather.temp, 1) + " &deg;C</b><p>" + describe(weather.code) + "</p><p>Humedad " +
         weather.hum + " %<br>Sensaci&oacute;n " + String(weather.feels, 0) + " &deg;C</p>";
    p += F("<table style='width:100%'><tr><th>D&iacute;a</th><th>M&aacute;x / M&iacute;n</th><th>Lluvia</th></tr>");
    const char *names[] = {"Hoy", "Ma&ntilde;ana", "Pasado"};
    for (int i = 0; i < 3; i++)
      p += String("<tr><td>") + names[i] + "</td><td>" + String(weather.day[i].max, 0) + " / " +
           String(weather.day[i].min, 0) + " &deg;C</td><td>" + String(weather.day[i].rain, 1) + " mm</td></tr>";
    p += F("</table>");
  } else p += F("<p>Sin datos del clima todav&iacute;a</p>");
  p += F("<p><a href='/'>Actualizar</a></p><hr>"
         "<form method='post' action='/ciudad'><input name='city' placeholder='Ciudad' maxlength='47' required>"
         "<input name='country' placeholder='Pa&iacute;s (2 letras)' maxlength='2'><button>Cambiar ciudad</button></form>"
         "<form method='post' action='/borrar'><button>Borrar Wi-Fi y ajustes</button></form>"
         "<p><small>Datos: <a href='https://open-meteo.com'>Open-Meteo.com</a></small></p>");
  server.send(200, "text/html", p);
}

bool authorized() {
  if (server.authenticate("admin", cfg.pass)) return true;
  server.requestAuthentication();
  return false;
}

void factoryReset() {
  cfg = Config{MAGIC, "Ciudad de Guatemala", "GT", ""};
  saveConfig();
  WiFiManager().resetSettings();
  ESP.restart();
}

void setupServices() {
  server.on("/", HTTP_GET, handleRoot);
  server.on("/ciudad", HTTP_POST, []() {
    if (!authorized()) return;
    String city = server.arg("city");
    city.trim();
    if (city.length()) {
      strlcpy(cfg.city, city.c_str(), sizeof(cfg.city));
      strlcpy(cfg.country, server.arg("country").c_str(), sizeof(cfg.country));
      saveConfig();
      located = false;
      weather.ok = false;
      nextWeather = millis();
    }
    server.sendHeader("Location", "/");
    server.send(303);
  });
  server.on("/borrar", HTTP_POST, []() {
    if (!authorized()) return;
    server.send(200, "text/plain; charset=utf-8", "Borrado. Conecta a la red RelojClima.");
    delay(500);
    factoryReset();
  });
  server.begin();

  ArduinoOTA.setHostname("relojclima");
  ArduinoOTA.setPassword(cfg.pass);
  ArduinoOTA.onStart([]() {
    oled.displayOn();
    message("Actualizando...", "No desconectar");
  });
  ArduinoOTA.onProgress([](unsigned int done, unsigned int total) {
    static int last = -1;
    int percent = done / (total / 100);
    if (percent == last) return;  // redibujar solo al cambiar, para no frenar la descarga
    last = percent;
    oled.clear();
    oled.setTextAlignment(TEXT_ALIGN_CENTER);
    oled.setFont(ArialMT_Plain_10);
    oled.drawString(64, 10, "Actualizando... " + String(percent) + "%");
    oled.drawProgressBar(14, 30, 100, 8, percent > 100 ? 100 : percent);
    oled.drawString(64, 46, "No desconectar");
    oled.display();
  });
  ArduinoOTA.begin();  // también anuncia relojclima.local
  MDNS.addService("http", "tcp", 80);
  Serial.print("Página: http://relojclima.local o http://");
  Serial.println(WiFi.localIP());
}

void radio(bool on) {
  if (on == radioOn) return;
  radioOn = on;
  if (on) {
    WiFi.forceSleepWake();
    delay(1);
    WiFi.mode(WIFI_STA);
    WiFi.setOutputPower(14);
    WiFi.begin();  // usa la red guardada
    radioSince = millis();
  } else {
    WiFi.mode(WIFI_OFF);
    WiFi.forceSleepBegin();
    delay(1);
  }
}

void wakeScreen() {
  if (!screenOn) oled.displayOn();
  screenOn = true;
  pageSince = millis();
  screenUntil = millis() + SCREEN_MS;
  lastDraw = 0;
}

void openWeb() {
  radio(true);
  webUntil = millis() + WEB_MS;
  wakeScreen();
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < CONNECT_MS) {
    loading("Conectando...");
    delay(50);
  }
  message("Página web (5 min)", WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString() : String("Sin conexión"),
          "relojclima.local");
  delay(4000);
}

// Destello cada 3 s con la pantalla apagada: indica que el reloj sigue encendido.
// El LED azul del ESP-01S está en IO2 (activo en bajo), que también es SCL. Con SDA en alto
// la OLED ignora el pulso, y el pin vuelve a INPUT_PULLUP, como lo deja Wire.
void heartbeat() {
  static unsigned long last = 0;
  if (screenOn || millis() - last < 3000) return;
  last = millis();
  digitalWrite(2, LOW);
  pinMode(2, OUTPUT);
  delay(30);
  pinMode(2, INPUT_PULLUP);
}

void handleButton() {
  static unsigned long pressed = 0;
  static bool handled = false;
  if (digitalRead(BUTTON) == LOW) {
    if (!pressed) pressed = millis();
    else if (!handled && millis() - pressed > 1500) {
      handled = true;
      openWeb();
    }
  } else if (pressed) {
    if (!handled && millis() - pressed > 30) {
      if (screenOn) page = (page + 1) % 3;
      else page = 0;
      wakeScreen();
    }
    pressed = 0;
    handled = false;
  }
}

void setup() {
  Serial.begin(115200, SERIAL_8N1, SERIAL_TX_ONLY);  // RX queda libre para el botón
  Serial.println();
  pinMode(BUTTON, INPUT_PULLUP);
  oled.init();
  // Menos calor: potencia Wi-Fi reducida (máximo 20.5 dBm) y radio en reposo entre balizas.
  WiFi.setOutputPower(14);
  WiFi.setSleepMode(WIFI_MODEM_SLEEP);
  message("Reloj del clima", "Mantén el botón", "para configurar");
  delay(2000);
  bool portal = digitalRead(BUTTON) == LOW;
  EEPROM.begin(sizeof(Config));
  EEPROM.get(0, cfg);
  if (cfg.magic != MAGIC) cfg = Config{MAGIC, "Ciudad de Guatemala", "GT", ""};
  cfg.city[sizeof(cfg.city) - 1] = 0;
  cfg.country[sizeof(cfg.country) - 1] = 0;
  cfg.pass[sizeof(cfg.pass) - 1] = 0;
  setupWiFi(portal);
  setupServices();
  configTime(0, 0, "pool.ntp.org", "time.google.com");
  radioSince = millis();
  webUntil = millis() + WEB_MS;
  screenUntil = millis() + SCREEN_MS;
  pageSince = millis();
}

void loop() {
  handleButton();
  heartbeat();

  bool due = (long)(millis() - nextWeather) >= 0;
  if (due && !radioOn) radio(true);
  if (radioOn) {
    static bool wasConnected = true;
    bool connected = WiFi.status() == WL_CONNECTED;
    if (connected && !wasConnected) configTime(0, 0, "pool.ntp.org", "time.google.com");  // resincroniza la hora
    wasConnected = connected;
    ArduinoOTA.handle();
    server.handleClient();
    MDNS.update();
    if (due && connected) {
      bool ok = updateWeather();
      nextWeather = millis() + (ok ? WEATHER_OK_MS : WEATHER_RETRY_MS);
    } else if (due && millis() - radioSince > CONNECT_MS) {
      nextWeather = millis() + WEATHER_RETRY_MS;
    }
    if ((long)(millis() - webUntil) >= 0 && (long)(millis() - nextWeather) < 0) {
      radio(false);
      wasConnected = false;
    }
  }

  if (screenOn && (long)(millis() - screenUntil) >= 0) {
    oled.displayOff();
    screenOn = false;
  }
  if (screenOn && millis() - pageSince >= PAGE_MS) {
    pageSince = millis();
    page = (page + 1) % 3;
  }
  if (screenOn && millis() - lastDraw >= (haveOffset ? 500UL : 100UL)) {
    lastDraw = millis();
    drawScreen();
  }
  delay(50);  // deja descansar la CPU y permite el reposo de la radio
}
