/*
    Christmess Watch
    (c) Lukas Wild, Daniel Plattner
        Murx verändert durch Matthias Panny --> immer noch viel übrig
    change log:
        - 2025-10-26: Port zu PlatformIO --> proper imports, no shadowing names, etc.
        - 2022-02-20: Murx entfernt
        - not found
*/

#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <EEPROM.h>
#include <ESPAsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <time.h>
#include <math.h>

#define DEBUG

#ifdef DEBUG
  #define DEBUG_PRINT(...) Serial.print(__VA_ARGS__)
  #define DEBUG_PRINTLN(...) Serial.println(__VA_ARGS__)
#else
  #define DEBUG_PRINT(...)
  #define DEBUG_PRINTLN(...)
#endif

#define MY_NTP_SERVER "at.pool.ntp.org"
#define MY_TZ "CET-1CEST,M3.5.0/02,M10.5.0/03"

#define EEPROM_SSID_ADR 16
#define EEPROM_PASSWORD_ADR (EEPROM_SSID_ADR + 64) //SSID is always < 32 characters + 1 
#define EEPROM_NS_START_ADR (EEPROM_PASSWORD_ADR + 64)
#define EEPROM_NS_END_ADR (EEPROM_NS_START_ADR + 1)

#define PIN_SHIFT 7 // connected to SHCP
#define PIN_STORE 6 // connected to STCP
//#define PIN_DATA  4   // connected to DS
#define PIN_DATA 5 // connected to DS

// forward declarations for PlatformIO project instead of Arduino *.ino file
void EEPROM_READ(void);
void start_blinking(void);
void EEPROM_WRITE(void);
bool is_night_shutoff_active(void);
void shift_time_to_LED(void);
void shutoff_LEDS(void);

typedef struct SetupData{
    String ssid;
    String password;
    int ns_start; //night shutoff start
    int ns_end; //night shutoff end
} SetupData;

SetupData setup_data;

AsyncWebServer server(80);

time_t now; // this is the epoch
tm tm_; // time struct

int ssid_flag = 0;
int password_flag = 0;
int from_flag = 0;
int until_flag = 0;

int counter_Zeit_AP = 0;
int blink_counter = 0; //counter for blinking when connecting

//settings of AP opened by ESP for setting everything up
const char* ssid_AP = "Clock_Setup";
const char* password_AP = "Clock_Setup";

const char* PARAM_SSID = "SSID_____";
const char* PARAM_PW = "Passwort";

const char* PARAM_NA_START = "Von";
const char* PARAM_NA_END = "Bis";

// HTML web page to handle 4 input fields (SSID, Password, NS_start, NS_end)
const char index_html[] PROGMEM = R"rawliteral(
<!DOCTYPE HTML><html><head>
  <title>WiFi_Setup</title>
  <meta name="viewport" content="width=device-width, initial-scale=1">
  </head>
 
<body style="background-color:#A9BCF5;">
  <h1><center>WIFI Clock Setup</center></h1>
  <form action="/get">
   1) Network_SSID: <input type="text" name="SSID_____">
    <input type="submit" value="Submit">
  </form><br>
  <form action="/get">
  2)  Passwort:&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp; <input type="text" name="Passwort">
    <input type="submit" value="Submit">
  </form><br>
  
   <form action="/get">
    <h3>Nachtabschaltung (24h Format/inkl.): </h3>
    <br>
  3) Von (e.g. 23): <input type="text" name="Von">
  <input type="submit" value="Submit">
  </form><br>
 
  </form>
   <form action="/get">
   4) Bis (e.g. 7):&nbsp;&nbsp;&nbsp;&nbsp; <input type="text" name="Bis">
    <input type="submit" value="Submit">


  </form>
   <br>
      Alles ausfuellen!
      <br>
      Nach jedem Schritt Submit drücken!
</body></html>)rawliteral";

byte hours_U1[] = {
    0b00000000, //0
    0b00000000, //1
    0b00000000, //2
    0b00000000, //3
    0b00000000, //4
    0b00000000, //5
    0b00000000, //6
    0b00000000, //7
    0b00000000, //8
    0b00000000, //9
    0b00000000, //10
    0b00000000  //11
};

byte hours_U2[] = {
    0b00010000, //0
    0b00000000, //1
    0b00000000, //2
    0b00000000, //3
    0b00000000, //4
    0b00000000, //5
    0b00000000, //6
    0b00000000, //7
    0b00000000, //8
    0b10000000, //9
    0b01000000, //10
    0b00100000  //11
};

byte hours_U3[] = {
    0b00000000, //0
    0b10000000, //1
    0b01000000, //2
    0b00100000, //3
    0b00010000, //4
    0b00001000, //5
    0b00000100, //6
    0b00000010, //7
    0b00000001, //8
    0b00000000, //9
    0b00000000, //10
    0b00000000  //11
};

byte minutes_U1[] = {
    0b00000001, //0
    0b00000000, //5
    0b00000000, //10
    0b00000000, //15
    0b00000000, //20
    0b10000000, //25
    0b01000000, //30
    0b00100000, //35
    0b00010000, //40
    0b00001000, //45
    0b00000100, //50
    0b00000010  //55
};

byte minutes_U2[] = {
    0b00010000, //0
    0b00001000, //5
    0b00000100, //10
    0b00000010, //15
    0b00000001, //20
    0b00000000, //25
    0b00000000, //30
    0b00000000, //35
    0b00000000, //40
    0b10000000, //45
    0b01000000, //50
    0b00100000  //55
};

byte minutes_U3[] = {
    0b00000000, //0
    0b10000000, //5
    0b01000000, //10
    0b00100000, //15
    0b00010000, //20
    0b00001000, //25
    0b00000100, //30
    0b00000010, //35
    0b00000001, //40
    0b00000000, //45
    0b00000000, //50
    0b00000000  //55
};

void notFound(AsyncWebServerRequest* request) {
    request->send(404, "text/plain", "Not found");
}

void setup() {
    Serial.begin(115200);

    pinMode(PIN_STORE, OUTPUT);
    pinMode(PIN_SHIFT, OUTPUT);
    pinMode(PIN_DATA, OUTPUT);
    digitalWrite(PIN_STORE, LOW);
    digitalWrite(PIN_SHIFT, LOW);
    digitalWrite(PIN_DATA, LOW);

    delay(200);

    EEPROM.begin(512); //Initialize EEPROM
    delay(100);

    EEPROM_READ();

    WiFi.begin(setup_data.ssid, setup_data.password);
    while (WiFi.status() != WL_CONNECTED && blink_counter <= 40) {
        delay(500);
        DEBUG_PRINTLN("Connecting-------------------------------");
        DEBUG_PRINTLN(setup_data.ssid);
        DEBUG_PRINTLN(setup_data.password);
        start_blinking();
    }

    configTime(MY_TZ, MY_NTP_SERVER);
    delay(1000);

    time(&now);
    localtime_r(&now, &tm_);
}

void loop() {

    time(&now); // read the current time
    localtime_r(&now, &tm_); // update the structure tm with the current time

    if (ssid_flag && password_flag && from_flag && until_flag) {
        ssid_flag = 0;
        password_flag = 0;
        from_flag = 0;
        until_flag = 0;

        WiFi.softAPdisconnect(true);
        EEPROM_WRITE();

        EEPROM_READ();

        WiFi.begin(setup_data.ssid, setup_data.password);
        while (WiFi.status() != WL_CONNECTED) {
            delay(500);
            DEBUG_PRINTLN("Connecting......................................");
            DEBUG_PRINTLN(setup_data.ssid);
            DEBUG_PRINTLN(setup_data.password);
            start_blinking();
        }

        time(&now); // read the current time
        localtime_r(&now, &tm_);
        delay(1000);
    }

    DEBUG_PRINT("counter_Zeit_AP=");
    DEBUG_PRINTLN(counter_Zeit_AP);

    if (counter_Zeit_AP == 0) {
        WiFi.softAP(ssid_AP, password_AP);

        IPAddress IP = WiFi.softAPIP();

        //Send web page with input fields to client
        server.on("/", HTTP_GET, [](AsyncWebServerRequest* request) {
            request->send_P(200, "text/html", index_html);
        });

        server.on("/get", HTTP_GET, [](AsyncWebServerRequest* request) {

            if (request->hasParam(PARAM_SSID)) {
                setup_data.ssid = request->getParam(PARAM_SSID)->value();
                DEBUG_PRINTLN(setup_data.ssid);
                ssid_flag = 1;

            } else if (request->hasParam(PARAM_PW)) {
                setup_data.password = request->getParam(PARAM_PW)->value();
                DEBUG_PRINTLN(setup_data.password);
                password_flag = 1;

            } else if (request->hasParam(PARAM_NA_START)) {
                setup_data.ns_start = request->getParam(PARAM_NA_START)->value().toInt();
                from_flag = 1;

            } else if (request->hasParam(PARAM_NA_END)) {
                setup_data.ns_end = request->getParam(PARAM_NA_END)->value().toInt();
                until_flag = 1;

            } else {
                Serial.println("No message/data!");
            }

            DEBUG_PRINTLN("-------------------------Eingabe---------------");

            request->send_P(200, "text/html", index_html);
        });

        server.onNotFound(notFound);
        server.begin();
    }

    DEBUG_PRINT(tm_.tm_hour);
    DEBUG_PRINT(":");
    DEBUG_PRINT(tm_.tm_min);
    DEBUG_PRINT(":");
    DEBUG_PRINTLN(tm_.tm_sec);

    if(is_night_shutoff_active()){
        shutoff_LEDS();
    }else{
        shift_time_to_LED();
    }

    if (counter_Zeit_AP <= 610) {
        counter_Zeit_AP++;
    }
    if (counter_Zeit_AP > 605) {
        WiFi.softAPdisconnect(true);
    }

    delay(1000);

    if (tm_.tm_hour == 4 && tm_.tm_min == 0 && tm_.tm_sec == 0 && WiFi.status() == WL_CONNECTED) {
        configTime(MY_TZ, MY_NTP_SERVER);
        time(&now); // read the current time
        localtime_r(&now, &tm_);
    }

}

bool is_night_shutoff_active(void){
    uint8_t current_ns_start = setup_data.ns_start;
    uint8_t current_ns_end = setup_data.ns_end;
    bool ns_switched = false;

    //if start > end e.g. start at 23, end at 5 then a normal comparison whether the value is in the range doesn't work anymore
    //solution is switching start and end values so that start < end and inverting the result of the comparison --> check attached EXCEL file
    if(setup_data.ns_start > setup_data.ns_end){
        uint8_t tmp = current_ns_start;
        current_ns_start = current_ns_end;
        current_ns_end = tmp;
        ns_switched = true;
    }

    bool ns_active = tm_.tm_hour >= current_ns_start && tm_.tm_hour < current_ns_end;
    ns_active = ns_switched ? !ns_active : ns_active;

    return ns_active;
}

void EEPROM_write_string(uint8_t adr, const String &str){
    uint8_t length = str.length();
    EEPROM.write(adr, length);
    for(int i = 0; i < length; i++)
        EEPROM.write(adr + 1 + i, str[i]);
}

void EEPROM_WRITE(void) {
    EEPROM_write_string(EEPROM_SSID_ADR, setup_data.ssid);
    delay(100);
    EEPROM_write_string(EEPROM_PASSWORD_ADR, setup_data.password);

    EEPROM.write(EEPROM_NS_START_ADR, setup_data.ns_start);
    EEPROM.write(EEPROM_NS_END_ADR, setup_data.ns_end);

    EEPROM.commit(); //Store data to EEPROM
    delay(100);
}

void EEPROM_READ(void) {
    uint8_t ssid_length = EEPROM.read(EEPROM_SSID_ADR);
    uint8_t password_length = EEPROM.read(EEPROM_PASSWORD_ADR);

    setup_data.ssid = "";
    for (int i = 0; i < ssid_length; i++)
        setup_data.ssid += char(EEPROM.read(EEPROM_SSID_ADR + 1 + i));

    setup_data.password = "";
    for (int i = 0; i < password_length; i++)
        setup_data.password += char(EEPROM.read(EEPROM_PASSWORD_ADR + 1 + i));

    DEBUG_PRINT("SSID=");
    DEBUG_PRINTLN(setup_data.ssid);
    DEBUG_PRINT("password=");
    DEBUG_PRINTLN(setup_data.password);

    setup_data.ns_start = EEPROM.read(EEPROM_NS_START_ADR);
    setup_data.ns_end = EEPROM.read(EEPROM_NS_END_ADR);
}

void shift_three_bytes(byte b1, byte b2, byte b3) {
    digitalWrite(PIN_STORE, LOW);
    shiftOut(PIN_DATA, PIN_SHIFT, MSBFIRST, b3);
    shiftOut(PIN_DATA, PIN_SHIFT, MSBFIRST, b2);
    shiftOut(PIN_DATA, PIN_SHIFT, MSBFIRST, b1);
    digitalWrite(PIN_STORE, HIGH);
}

void start_blinking(void) {
    blink_counter++;
    if(blink_counter % 2) {
        shift_three_bytes(0b00000000, 0b11110000, 0b11111111);
    }else{
        shift_three_bytes(0b11111111, 0b00001111, 0b00000000);
    }
}

void shutoff_LEDS(void) {
    shift_three_bytes(0, 0, 0);
}

void shift_time_to_LED(void) {
    if(tm_.tm_hour > 23 || tm_.tm_hour < 0)
        return;

    if(tm_.tm_min > 60 || tm_.tm_min < 0)
        return;

    int time_value = (int) round(tm_.tm_min / 5.0f); //from 0 to 12, round result before casting to int
    int minute_index = time_value % 12; //index for minutes bit pattern

    int hour_index = tm_.tm_hour % 12; // index for hour bit pattern --> breaks down 24h to 12h sections

    //ensures that the hour is also increased in the case where the minute hand has already jumped to 0
    //this only happens when tm_min is 58 or 59, which is equal to a time_value of 12 --> e.g. (int) round(58 / 5.0f)
    if(time_value == 12){
        hour_index = (tm_.tm_hour + 1) % 12;
        //addition has to happen before the mod operation, to ensure even when switching from 23 to 0 we get the correct value
    }

    byte bits_U1 = hours_U1[hour_index] | minutes_U1[minute_index];
    byte bits_U2 = hours_U2[hour_index] | minutes_U2[minute_index];
    byte bits_U3 = hours_U3[hour_index] | minutes_U3[minute_index];

    shift_three_bytes(bits_U1, bits_U2, bits_U3);
}
