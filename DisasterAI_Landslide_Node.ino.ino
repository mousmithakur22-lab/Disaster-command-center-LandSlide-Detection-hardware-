#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <Wire.h>
#include <Adafruit_MPU6050.h>
#include <Adafruit_Sensor.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <math.h>

// ---------- HARDWARE ----------
#define SDA_PIN 21
#define SCL_PIN 22
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_ADDRESS 0x3C

Adafruit_MPU6050 mpu;
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);
WebServer server(80);

// ---------- WIFI HOTSPOT (Local Dashboard) ----------
const char* ap_ssid = "DisasterAI_Node";
const char* ap_password = "disaster123";

// ---------- HOME / ROUTER WIFI (For Internet & ntfy) ----------
const char* sta_ssid = "DisasterAI";         // <-- Change this
const char* sta_password = "12345678"; // <-- Change this

// ---------- NTFY SETTINGS ----------
const char* ntfy_topic = "disasterai_alert_7492"; // <-- Match your ntfy phone app topic
unsigned long lastNtfyTime = 0;
const unsigned long NTFY_COOLDOWN = 1000; // Wait 30 sec between repeated alerts
String prevRiskStatus = "NORMAL";

// ---------- RISK THRESHOLDS ----------
const float WARNING_ANGLE = 5.0;
const float DANGER_ANGLE = 12.0;

float baseX = 0, baseY = 0, baseZ = 0;
float tiltAngle = 0;
String riskStatus = "NORMAL";

// ---------- WEB DASHBOARD ----------
const char webpage[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>DisasterAI Monitor</title>
<style>
body { background:#101827; color:white; font-family:Arial; text-align:center; padding:20px; }
.card { background:#1e293b; padding:22px; margin:15px auto; border-radius:15px; max-width:400px; }
.value { font-size:38px; font-weight:bold; }
#status { font-size:25px; font-weight:bold; }
small { color:#aab5c5; }
</style>
</head>
<body>
<h1>DISASTERAI</h1>
<p>IoT Landslide Monitoring Node</p>
<div class="card">
  <small>LIVE TILT ANGLE</small>
  <div class="value" id="tilt">--</div>
  <small>Degrees</small>
</div>
<div class="card">
  <small>RISK STATUS</small>
  <div id="status">CONNECTING</div>
</div>
<div class="card">
  <p>Sensor: <b id="sensor">--</b></p>
  <p>Monitoring: <b id="monitor">--</b></p>
  <small>Local ESP32 monitoring dashboard</small>
</div>
<script>
async function updateData() {
  try {
    const response = await fetch('/data');
    const data = await response.json();
    document.getElementById('tilt').innerText = data.tilt + '°';
    document.getElementById('status').innerText = data.status;
    document.getElementById('sensor').innerText = data.sensor;
    document.getElementById('monitor').innerText = 'ACTIVE';
    let color = data.status === 'DANGER' ? '#ff4444' :
                data.status === 'WARNING' ? '#ffb020' : '#35df88';
    document.getElementById('status').style.color = color;
  } catch(error) {
    document.getElementById('monitor').innerText = 'CONNECTION LOST';
  }
}
setInterval(updateData, 1000);
updateData();
</script>
</body>
</html>
)rawliteral";

// ---------- SEND NTFY NOTIFICATION ----------
void sendNtfyAlert(String level, float angle) {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("Cannot send ntfy: No internet WiFi connected.");
    return;
  }

  WiFiClientSecure client;
  client.setInsecure();

  HTTPClient http;
  String url = String("https://ntfy.sh/") + ntfy_topic;

  if (http.begin(client, url)) {
    if (level == "DANGER") {
      http.addHeader("Title", "DISASTERAI: DANGER DETECTED!");
      http.addHeader("Priority", "urgent");
      http.addHeader("Tags", "rotating_light,warning");
    } else {
      http.addHeader("Title", "DISASTERAI: WARNING");
      http.addHeader("Priority", "high");
      http.addHeader("Tags", "warning");
    }

    String message = level + "! Tilt angle: " + String(angle, 1) + " deg.";
    int httpCode = http.POST(message);

    if (httpCode > 0) {
      Serial.print(level + " ntfy sent! HTTP Code: ");
      Serial.println(httpCode);
    } else {
      Serial.print("ntfy failed: ");
      Serial.println(http.errorToString(httpCode));
    }
    http.end();
  }
}

// ---------- SENSOR FUNCTION ----------
void readSensor() {
  sensors_event_t a, g, temp;
  mpu.getEvent(&a, &g, &temp);

  float x = a.acceleration.x;
  float y = a.acceleration.y;
  float z = a.acceleration.z;

  float magnitude = sqrt(x * x + y * y + z * z);
  if (magnitude < 0.1) return;

  x /= magnitude;
  y /= magnitude;
  z /= magnitude;

  float dot = x * baseX + y * baseY + z * baseZ;
  dot = constrain(dot, -1.0, 1.0);
  tiltAngle = acos(dot) * 180.0 / PI;

  if (tiltAngle >= DANGER_ANGLE) {
    riskStatus = "DANGER";
  } else if (tiltAngle >= WARNING_ANGLE) {
    riskStatus = "WARNING";
  } else {
    riskStatus = "NORMAL";
  }
}

// ---------- OLED FUNCTION ----------
void updateOLED() {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.println("DISASTERAI NODE");
  display.drawLine(0, 12, 128, 12, SSD1306_WHITE);
  display.setCursor(0, 20);
  display.println("Tilt Angle:");
  display.setTextSize(2);
  display.setCursor(0, 32);
  display.print(tiltAngle, 1);
  display.println(" deg");
  display.setTextSize(1);
  display.setCursor(0, 55);
  display.print("Risk: ");
  display.print(riskStatus);
  display.display();
}

// ---------- WEB SERVER ----------
void handleData() {
  String json = "{";
  json += "\"tilt\":" + String(tiltAngle, 1) + ",";
  json += "\"status\":\"" + riskStatus + "\",";
  json += "\"sensor\":\"MPU6050 ONLINE\"";
  json += "}";
  server.send(200, "application/json", json);
}

// ---------- SETUP ----------
void setup() {
  Serial.begin(115200);
  Wire.begin(SDA_PIN, SCL_PIN);

  if (!display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDRESS)) {
    Serial.println("OLED not found!");
    while (true) delay(100);
  }
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  display.println("DISASTERAI");
  display.println("Starting...");
  display.display();

  if (!mpu.begin(0x68)) {
    Serial.println("MPU6050 not found!");
    display.clearDisplay();
    display.setCursor(0, 0);
    display.println("MPU6050 ERROR");
    display.display();
    while (true) delay(100);
  }
  mpu.setAccelerometerRange(MPU6050_RANGE_4_G);
  mpu.setGyroRange(MPU6050_RANGE_500_DEG);
  mpu.setFilterBandwidth(MPU6050_BAND_21_HZ);

  display.clearDisplay();
  display.setCursor(0, 0);
  display.println("Keep sensor still");
  display.println("Calibrating...");
  display.display();

  float sx = 0, sy = 0, sz = 0;
  for (int i = 0; i < 100; i++) {
    sensors_event_t a, g, t;
    mpu.getEvent(&a, &g, &t);
    sx += a.acceleration.x;
    sy += a.acceleration.y;
    sz += a.acceleration.z;
    delay(20);
  }
  float mag = sqrt(sx * sx + sy * sy + sz * sz);
  baseX = sx / mag;
  baseY = sy / mag;
  baseZ = sz / mag;

  // Start BOTH Hotspot (AP) and Router Wi-Fi (STA)
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(ap_ssid, ap_password);
  Serial.print("Dashboard AP IP: ");
  Serial.println(WiFi.softAPIP());

  WiFi.begin(sta_ssid, sta_password);
  Serial.print("Connecting to WiFi for ntfy");
  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED && attempts < 20) {
    delay(500);
    Serial.print(".");
    attempts++;
  }
  Serial.println();
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("Internet WiFi Connected!");
  } else {
    Serial.println("WiFi connection timed out (offline mode).");
  }

  server.on("/", []() {
    server.send_P(200, "text/html", webpage);
  });
  server.on("/data", handleData);
  server.begin();
  Serial.println("DisasterAI Ready");
}

// ---------- MAIN LOOP ----------
void loop() {
  server.handleClient();

  static unsigned long lastUpdate = 0;
  static unsigned long lastWarningTime = 0;
  static String lastStatus = "NORMAL";

  if (millis() - lastUpdate >= 100) {
    lastUpdate = millis();

    readSensor();
    updateOLED();

    Serial.print("Tilt: ");
    Serial.print(tiltAngle);
    Serial.print(" | Risk: ");
    Serial.println(riskStatus);

    // 1. WARNING: Send notification & keep reading sensor
    if (riskStatus == "WARNING") {
      if (lastStatus != "WARNING" || (millis() - lastWarningTime >= 1500)) {
        sendNtfyAlert("WARNING", tiltAngle);
        lastWarningTime = millis();
      }
    }

    // 2. DANGER: Send repeated alerts until sensor returns to NORMAL
    else if (riskStatus == "DANGER") {
      Serial.println("DANGER DETECTED! Sending repeated alerts until NORMAL...");

      while (true) {
        sendNtfyAlert("DANGER", tiltAngle);

        // Wait 3 seconds while checking sensor, OLED, and Web Dashboard
        unsigned long waitStart = millis();
        while (millis() - waitStart < 1000) {
          server.handleClient();
          readSensor();
          updateOLED();

          if (riskStatus == "NORMAL") {
            Serial.println("Back to NORMAL. Stopping DANGER alerts.");
            break;
          }
          delay(100);
        }

        if (riskStatus == "NORMAL") {
          break; // Exit the DANGER loop
        }
      }
    }

    lastStatus = riskStatus;
  }
}