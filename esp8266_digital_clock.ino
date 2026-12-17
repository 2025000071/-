#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <DHT.h>
#include <time.h>

// WiFi 설정 (제출 요구사항 반영)
const char* ssid = "403CLASS";
const char* password = "403CLASS";

// NTP 시간 서버 설정 (한국 표준시 UTC+9)
const char* ntpServer = "pool.ntp.org";
const long gmtOffset_sec = 9 * 3600;
const int daylightOffset_sec = 0;

// 하드웨어 핀 설정 (검증 완료된 핀맵)
#define DHTPIN D4
#define DHTTYPE DHT11
#define BUZZER_PIN D5

LiquidCrystal_I2C lcd(0x27, 16, 2); // I2C 주소가 0x3F인 경우 0x3F로 변경
DHT dht(DHTPIN, DHTTYPE);
ESP8266WebServer server(80);

// 원격 제어 및 알람 상태 변수
bool lcdBacklight = true;
bool alarmEnabled = false;
int alarmHour = 7;
int alarmMinute = 0;
bool alarmTriggered = false;
float currentTemp = 0.0;
float currentHum = 0.0;
unsigned long lastSensorRead = 0;
unsigned long lastLcdUpdate = 0;

// 웹 대시보드 HTML (사용 설명 도움말 포함)
const char index_html[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="ko">
<head>
  <meta charset="UTF-8">
  <meta name="viewport" content="width=device-width, initial-scale=1.0">
  <title>NodeMCU 디지털 시계 제어 대시보드</title>
  <style>
    :root {
      --bg: #0f172a; --card: #1e293b; --text: #f8fafc; --muted: #94a3b8;
      --accent: #38bdf8; --success: #22c55e; --danger: #ef4444; --border: #334155;
    }
    * { box-sizing: border-box; margin: 0; padding: 0; font-family: 'Malgun Gothic', sans-serif; }
    body { background: var(--bg); color: var(--text); padding: 20px; line-height: 1.5; }
    .container { max-width: 820px; margin: 0 auto; }
    header { text-align: center; margin-bottom: 24px; }
    header h1 { font-size: 1.6rem; color: var(--accent); margin-bottom: 6px; }
    header p { color: var(--muted); font-size: 0.9rem; }
    .grid { display: grid; grid-template-columns: repeat(auto-fit, minmax(240px, 1fr)); gap: 16px; margin-bottom: 20px; }
    .card { background: var(--card); border: 1px solid var(--border); border-radius: 12px; padding: 20px; }
    .card h2 { font-size: 1.05rem; color: var(--accent); margin-bottom: 12px; border-bottom: 1px solid var(--border); padding-bottom: 6px; }
    .big-val { font-size: 2rem; font-weight: bold; margin: 6px 0; }
    .sub-val { color: var(--muted); font-size: 0.9rem; }
    .btn { display: inline-block; width: 100%; padding: 10px 14px; border: none; border-radius: 8px; font-weight: bold; cursor: pointer; margin-top: 8px; color: #fff; background: #0284c7; transition: 0.2s; }
    .btn:hover { opacity: 0.9; }
    .btn-success { background: var(--success); }
    .btn-danger { background: var(--danger); }
    .btn-secondary { background: #475569; }
    input[type="time"] { width: 100%; padding: 8px; border-radius: 6px; border: 1px solid var(--border); background: #0f172a; color: #fff; margin-top: 6px; font-size: 1rem; }
    .help-box { background: #162032; border-left: 4px solid var(--accent); }
    .help-box ul { padding-left: 18px; color: #cbd5e1; font-size: 0.92rem; }
    .help-box li { margin-bottom: 6px; }
    .status-badge { display: inline-block; padding: 3px 8px; border-radius: 999px; font-size: 0.8rem; font-weight: bold; background: #334155; }
    .on { background: #15803d; color: #fff; }
    .off { background: #b91c1c; color: #fff; }
  </style>
</head>
<body>
  <div class="container">
    <header>
      <h1>⏰ NodeMCU 디지털 시계 원격 제어 대시보드</h1>
      <p>WiFi(403CLASS) 기반 실시간 시간·온습도 모니터링 및 원격 제어</p>
    </header>

    <div class="grid">
      <div class="card">
        <h2>실시간 시계</h2>
        <div class="big-val" id="clock">--:--:--</div>
        <div class="sub-val" id="date">동기화 중...</div>
      </div>
      <div class="card">
        <h2>온습도 (DHT11)</h2>
        <div class="big-val"><span id="temp">--</span>°C / <span id="hum">--</span>%</div>
        <div class="sub-val">센서 핀: D4 (주기적 자동 갱신)</div>
      </div>
    </div>

    <div class="grid">
      <div class="card">
        <h2>💡 LCD 백라이트 원격 제어</h2>
        <p class="sub-val">현재 상태: <span id="lcdStatus" class="status-badge on">ON</span></p>
        <button class="btn btn-success" onclick="sendCmd('/lcd?state=on')">LCD 켜기 (ON)</button>
        <button class="btn btn-danger" onclick="sendCmd('/lcd?state=off')">LCD 끄기 (OFF)</button>
      </div>

      <div class="card">
        <h2>🔔 알람 및 부저 제어</h2>
        <p class="sub-val">알람 설정: <span id="alarmStatus" class="status-badge off">OFF</span> (<span id="alarmTimeText">07:00</span>)</p>
        <input type="time" id="alarmInput" value="07:00">
        <button class="btn" onclick="setAlarm()">알람 시간 저장 및 켜기</button>
        <button class="btn btn-secondary" onclick="sendCmd('/alarm?enable=0')">알람 끄기 / 소리 정지</button>
        <button class="btn btn-danger" onclick="sendCmd('/buzzer?test=1')">부저 테스트 (1초 울림)</button>
      </div>
    </div>

    <div class="card help-box">
      <h2>📘 사용 설명 도움말 (Help Guide)</h2>
      <ul>
        <li><strong>접속 방법:</strong> 스마트폰 또는 PC를 <strong>403CLASS</strong> WiFi에 연결한 뒤, LCD 화면 또는 시리얼 모니터에 표시된 IP 주소로 브라우저에 접속하세요.</li>
        <li><strong>LCD 백라이트 제어:</strong> <em>LCD 켜기 / 끄기</em> 버튼을 누르면 기기 화면의 백라이트를 원격으로 즉시 제어할 수 있습니다. (수면 모드 활용)</li>
        <li><strong>알람 설정 방법:</strong> 원하는 알람 시간을 선택한 뒤 <em>알람 시간 저장 및 켜기</em> 버튼을 누르면 지정 시각에 부저(D5)가 울립니다.</li>
        <li><strong>부저 테스트:</strong> 배선 이상 유무를 확인하려면 <em>부저 테스트</em> 버튼을 눌러 1초간 알림음이 정상 출력되는지 확인하세요.</li>
        <li><strong>알람/소리 정지:</strong> 알람이 울릴 때 <em>알람 끄기 / 소리 정지</em> 버튼을 누르면 즉시 소리가 멈춥니다.</li>
      </ul>
    </div>
  </div>

  <script>
    async function fetchStatus() {
      try {
        const res = await fetch('/status');
        const data = await res.json();
        document.getElementById('clock').innerText = data.time;
        document.getElementById('date').innerText = data.date;
        document.getElementById('temp').innerText = data.temp.toFixed(1);
        document.getElementById('hum').innerText = data.hum.toFixed(0);
        const lcdEl = document.getElementById('lcdStatus');
        lcdEl.innerText = data.lcd ? 'ON' : 'OFF';
        lcdEl.className = 'status-badge ' + (data.lcd ? 'on' : 'off');
        const alarmEl = document.getElementById('alarmStatus');
        alarmEl.innerText = data.alarmEnabled ? 'ON' : 'OFF';
        alarmEl.className = 'status-badge ' + (data.alarmEnabled ? 'on' : 'off');
        document.getElementById('alarmTimeText').innerText = data.alarmTime;
      } catch (e) { console.log(e); }
    }

    async function sendCmd(url) {
      await fetch(url);
      fetchStatus();
    }

    async function setAlarm() {
      const val = document.getElementById('alarmInput').value;
      if (!val) return;
      const [h, m] = val.split(':');
      await fetch(`/alarm?enable=1&hour=${h}&min=${m}`);
      fetchStatus();
    }

    setInterval(fetchStatus, 2000);
    fetchStatus();
  </script>
</body>
</html>
)rawliteral";

void handleRoot() {
  server.send_P(200, "text/html", index_html);
}

void handleStatus() {
  struct tm timeinfo;
  String timeStr = "--:--:--";
  String dateStr = "Syncing...";
  if (getLocalTime(&timeinfo)) {
    char bufT[16], bufD[20];
    strftime(bufT, sizeof(bufT), "%H:%M:%S", &timeinfo);
    strftime(bufD, sizeof(bufD), "%Y-%m-%d", &timeinfo);
    timeStr = String(bufT);
    dateStr = String(bufD);
  }
  char aBuf[8];
  sprintf(aBuf, "%02d:%02d", alarmHour, alarmMinute);

  String json = "{";
  json += "\"time\":\"" + timeStr + "\",";
  json += "\"date\":\"" + dateStr + "\",";
  json += "\"temp\":" + String(isnan(currentTemp) ? 0.0 : currentTemp) + ",";
  json += "\"hum\":" + String(isnan(currentHum) ? 0.0 : currentHum) + ",";
  json += "\"lcd\":" + String(lcdBacklight ? "true" : "false") + ",";
  json += "\"alarmEnabled\":" + String(alarmEnabled ? "true" : "false") + ",";
  json += "\"alarmTime\":\"" + String(aBuf) + "\"";
  json += "}";
  server.send(200, "application/json", json);
}

void handleLcd() {
  if (server.hasArg("state")) {
    if (server.arg("state") == "on") {
      lcdBacklight = true;
      lcd.backlight();
    } else {
      lcdBacklight = false;
      lcd.noBacklight();
    }
  }
  server.send(200, "text/plain", "OK");
}

void handleAlarm() {
  if (server.hasArg("enable")) {
    alarmEnabled = (server.arg("enable") == "1");
    if (!alarmEnabled) {
      alarmTriggered = false;
      digitalWrite(BUZZER_PIN, LOW);
    }
  }
  if (server.hasArg("hour") && server.hasArg("min")) {
    alarmHour = server.arg("hour").toInt();
    alarmMinute = server.arg("min").toInt();
    alarmTriggered = false;
  }
  server.send(200, "text/plain", "OK");
}

void handleBuzzer() {
  if (server.hasArg("test") && server.arg("test") == "1") {
    digitalWrite(BUZZER_PIN, HIGH);
    delay(1000);
    digitalWrite(BUZZER_PIN, LOW);
  }
  server.send(200, "text/plain", "OK");
}

void setup() {
  Serial.begin(115200);
  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);

  Wire.begin(D2, D1); // SDA=D2, SCL=D1
  lcd.init();
  lcd.backlight();
  dht.begin();

  lcd.setCursor(0, 0);
  lcd.print("Connecting WiFi");
  lcd.setCursor(0, 1);
  lcd.print(ssid);

  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nConnected! IP: " + WiFi.localIP().toString());

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("IP:");
  lcd.print(WiFi.localIP());
  delay(2000);
  lcd.clear();

  configTime(gmtOffset_sec, daylightOffset_sec, ntpServer);

  server.on("/", handleRoot);
  server.on("/status", handleStatus);
  server.on("/lcd", handleLcd);
  server.on("/alarm", handleAlarm);
  server.on("/buzzer", handleBuzzer);
  server.begin();
}

void loop() {
  server.handleClient();

  unsigned long now = millis();
  if (now - lastSensorRead >= 2000) {
    lastSensorRead = now;
    currentTemp = dht.readTemperature();
    currentHum = dht.readHumidity();
  }

  if (now - lastLcdUpdate >= 1000) {
    lastLcdUpdate = now;
    struct tm timeinfo;
    if (getLocalTime(&timeinfo)) {
      char line1[17], line2[17];
      sprintf(line1, "Time %02d:%02d:%02d   ", timeinfo.tm_hour, timeinfo.tm_min, timeinfo.tm_sec);
      sprintf(line2, "T:%.1fC H:%.0f%%  ", isnan(currentTemp) ? 0.0 : currentTemp, isnan(currentHum) ? 0.0 : currentHum);
      lcd.setCursor(0, 0);
      lcd.print(line1);
      lcd.setCursor(0, 1);
      lcd.print(line2);

      // 알람 체크
      if (alarmEnabled && timeinfo.tm_hour == alarmHour && timeinfo.tm_min == alarmMinute && timeinfo.tm_sec == 0) {
        alarmTriggered = true;
      }
      if (alarmTriggered) {
        digitalWrite(BUZZER_PIN, (timeinfo.tm_sec % 2 == 0) ? HIGH : LOW);
      }
    }
  }
}
