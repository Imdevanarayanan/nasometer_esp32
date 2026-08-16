#include <WiFi.h>
#include <WebServer.h>
#include <driver/adc.h>
#include <math.h>

#define SAMPLE_RATE 8000
#define GPIO_ORAL 39
#define GPIO_NASAL 36
#define NUM_SAMPLES 1000

const adc_bits_width_t adc_width = ADC_WIDTH_BIT_12;
const adc_atten_t adc_atten = ADC_ATTEN_DB_0;

float oralRMS = 0.0;
float nasalRMS = 0.0;
String userProfile = "male";

float lowCut = 250.0;
float highCut = 750.0;
float hp_Oral_prev = 0, hp_Nasal_prev = 0;
float lp_Oral_prev = 0, lp_Nasal_prev = 0;

WebServer server(80);


const char* ssid = "IIITDM";
const char* password = "pendrive";


const char* webpage = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
  <title>Nasalance Monitor</title>
  <style>
    body { font-family: Arial; text-align: center; margin-top: 50px; }
    select, button { padding: 10px; margin: 10px; }
    h2 { font-size: 24px; }
  </style>
</head>
<body>
  <h1>Nasalance Measurement</h1>
  <label>Select Profile:</label>
  <select id="profile">
    <option value="male">Male</option>
    <option value="female">Female</option>
    <option value="child">Child</option>
  </select>
  <button onclick="setProfile()">Set Profile</button>
  <h2 id="nasalance">Nasalance Score: --</h2>

  <script>
    function fetchNasalance() {
      fetch("/nasalance").then(res => res.text()).then(data => {
        document.getElementById("nasalance").innerText = "Nasalance Score: " + data + "%";
      });
    }

    function setProfile() {
      let profile = document.getElementById("profile").value;
      fetch("/setprofile?profile=" + profile);
    }

    setInterval(fetchNasalance, 10000); // Fetch every 10 seconds
    fetchNasalance(); // Initial fetch
  </script>
</body>
</html>
)rawliteral";

void setupADC() {
  adc1_config_width(adc_width);
  adc1_config_channel_atten(ADC1_CHANNEL_0, adc_atten);
  adc1_config_channel_atten(ADC1_CHANNEL_3, adc_atten);
}

void updateFilterParameters() {
  if (userProfile == "male") { lowCut = 250.0; highCut = 750.0; }
  else if (userProfile == "female") { lowCut = 300.0; highCut = 850.0; }
  else if (userProfile == "child") { lowCut = 350.0; highCut = 1000.0; }
}

float applyBandpass(float input, float &hp_prev, float &lp_prev, float lowCutFreq, float highCutFreq) {
  float dt = 1.0 / SAMPLE_RATE;
  float RC_high = 1.0 / (2.0 * PI * lowCutFreq);
  float alpha_high = RC_high / (RC_high + dt);
  float hp_output = alpha_high * (hp_prev + input - hp_prev);
  hp_prev = hp_output;

  float RC_low = 1.0 / (2.0 * PI * highCutFreq);
  float alpha_low = dt / (RC_low + dt);
  float lp_output = lp_prev + alpha_low * (hp_output - lp_prev);
  lp_prev = lp_output;

  return lp_output;
}

float calculateFilteredRMS(adc1_channel_t channel, bool isNasal, int num_samples) {
  float sum_squares = 0.0;
  for (int i = 0; i < num_samples; i++) {
    int adc_value = adc1_get_raw(channel);
    float signal = (float)adc_value - 2048.0;
    float filtered = isNasal
      ? applyBandpass(signal, hp_Nasal_prev, lp_Nasal_prev, lowCut, highCut)
      : applyBandpass(signal, hp_Oral_prev, lp_Oral_prev, lowCut, highCut);
    sum_squares += filtered * filtered;
    delayMicroseconds(125);
  }
  return sqrt(sum_squares / num_samples);
}

float computeNasalance(float oralRMS, float nasalRMS) {
  if (oralRMS + nasalRMS == 0) return 0;
  return (nasalRMS / (oralRMS + nasalRMS)) * 100.0;
}

void handleRoot() {
  server.send(200, "text/html", webpage);
}

void handleSetProfile() {
  if (server.hasArg("profile")) {
    userProfile = server.arg("profile");
    updateFilterParameters();
  }
  server.send(200, "text/plain", "OK");
}

void handleNasalance() {
  oralRMS = calculateFilteredRMS(ADC1_CHANNEL_3, false, NUM_SAMPLES);
  nasalRMS = calculateFilteredRMS(ADC1_CHANNEL_0, true, NUM_SAMPLES);
  float nasalance = computeNasalance(oralRMS, nasalRMS);
  server.send(200, "text/plain", String(nasalance, 2));
}

void setup() {
  Serial.begin(115200);
  setupADC();
  updateFilterParameters();

  WiFi.begin(ssid, password);
  Serial.print("Connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500); Serial.print(".");
  }
  Serial.println("\nConnected! IP address: " + WiFi.localIP().toString());

  server.on("/", handleRoot);
  server.on("/setprofile", handleSetProfile);
  server.on("/nasalance", handleNasalance);
  server.begin();
  Serial.println("Web server started");
}

void loop() {
  server.handleClient();
}