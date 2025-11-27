#include <Adafruit_MPU6050.h>
#include <Adafruit_Sensor.h>
#include <Wire.h>
#include <BleMouse.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

// --- OLED DISPLAY SETUP ---
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET -1
#define SCREEN_ADDRESS 0x3C

// Create separate I2C instances
TwoWire I2C_OLED = TwoWire(0);
TwoWire I2C_MPU = TwoWire(1);
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &I2C_OLED, OLED_RESET);

// --- PIN DEFINITIONS ---
const int LEFT_CLICK_PIN = 18;
const int RIGHT_CLICK_PIN = 19;
const int SCROLL_TOUCH_PIN = 5;
const int DWELL_TOUCH_PIN = 23;
const int OLED_SDA_PIN = 16;
const int OLED_SCL_PIN = 17;
const int MPU_SDA_PIN = 21;
const int MPU_SCL_PIN = 22;

// Create MPU6050 and BLE Mouse objects
Adafruit_MPU6050 mpu;
BleMouse bleMouse("ESP32 Air Mouse", "ESP32", 100);

// Sensitivity settings
const int MOUSE_SENSITIVITY = 10;
const int SCROLL_SENSITIVITY = 3;

// Button states
bool isLeftPressed = false;
bool isRightPressed = false;

// Scroll mode
bool isScrollMode = false;
bool wasScrollTouched = false;

// Dwell click
bool isDwelling = false;
bool wasDwellTouched = false;
unsigned long dwellStartTime = 0;
const unsigned long DWELL_TIME = 800;
const unsigned long COOLDOWN_TIME = 300;
unsigned long lastDwellClick = 0;
bool dwellClickTriggered = false;

// Connection tracking
bool wasConnected = false;

// Display timing
unsigned long lastDisplayUpdate = 0;
const unsigned long DISPLAY_UPDATE_INTERVAL = 50;

// Idle detection
unsigned long lastActivity = 0;
const unsigned long IDLE_TIMEOUT = 5000;
bool isIdle = false;

// Animation variables
unsigned long animationTimer = 0;
int animationFrame = 0;

// UI fade effects
int leftClickFade = 0;
int rightClickFade = 0;
unsigned long lastLeftClick = 0;
unsigned long lastRightClick = 0;

void setup() {
  Serial.begin(115200);  
  Serial.println("Booting ESP32 Air Mouse with Aesthetic UI...");
  
  // Initialize I2C buses
  I2C_OLED.begin(OLED_SDA_PIN, OLED_SCL_PIN, 400000);
  I2C_MPU.begin(MPU_SDA_PIN, MPU_SCL_PIN, 400000);
  
  // Initialize OLED
  if(!display.begin(SSD1306_SWITCHCAPVCC, SCREEN_ADDRESS)) {
    Serial.println("❌ OLED allocation failed");
  } else {
    Serial.println("✅ OLED Found!");
    showBootScreen();
  }
  
  // Initialize MPU6050
  Serial.println("Looking for MPU6050...");
  if (!mpu.begin(0x68, &I2C_MPU)) {
    Serial.println("❌ Failed to find MPU6050 chip");
    showErrorScreen();
    while (1) { delay(10); }
  }
  Serial.println("✅ MPU6050 Found!");
  
  // Configure MPU ranges
  mpu.setAccelerometerRange(MPU6050_RANGE_8_G);
  mpu.setGyroRange(MPU6050_RANGE_500_DEG);
  mpu.setFilterBandwidth(MPU6050_BAND_21_HZ);
  
  // Setup pins
  pinMode(LEFT_CLICK_PIN, INPUT);
  pinMode(RIGHT_CLICK_PIN, INPUT);
  pinMode(SCROLL_TOUCH_PIN, INPUT);
  pinMode(DWELL_TOUCH_PIN, INPUT);
  
  // Start BLE
  Serial.println("🔵 Starting BLE Mouse...");
  bleMouse.begin();
  
  Serial.println("✅ Setup Complete!");
  updateDisplay();
}

void showBootScreen() {
  display.clearDisplay();
  
  // Title with style
  display.setTextSize(2);
  display.setCursor(12, 10);
  display.println("ESP32");
  
  display.setTextSize(1);
  display.setCursor(20, 30);
  display.println("AIR  MOUSE");
  
  // Decorative lines
  display.drawLine(10, 45, 118, 45, SSD1306_WHITE);
  display.drawLine(10, 47, 118, 47, SSD1306_WHITE);
  
  display.setCursor(35, 52);
  display.println("v2.0");
  
  display.display();
  delay(2000);
}

void showErrorScreen() {
  display.clearDisplay();
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.println("ERROR:");
  display.println("MPU6050 not found!");
  display.println("");
  display.println("Check wiring:");
  display.println("SDA -> GPIO 21");
  display.println("SCL -> GPIO 22");
  display.display();
}

void handleScrollMode() {
  bool scrollTouched = digitalRead(SCROLL_TOUCH_PIN) == HIGH;
  
  if(scrollTouched && !wasScrollTouched) {
    isScrollMode = true;
    lastActivity = millis();
    Serial.println("🔄 Scroll Mode ENABLED");
  }
  
  if(!scrollTouched && wasScrollTouched) {
    isScrollMode = false;
    Serial.println("🔄 Scroll Mode DISABLED");
  }
  
  wasScrollTouched = scrollTouched;
}

void handleDwellClick() {
  bool dwellTouched = digitalRead(DWELL_TOUCH_PIN) == HIGH;
  unsigned long currentTime = millis();
  bool inCooldown = (currentTime - lastDwellClick) < COOLDOWN_TIME;
  
  if(dwellTouched && !wasDwellTouched && !inCooldown) {
    isDwelling = true;
    dwellStartTime = currentTime;
    dwellClickTriggered = false;
    lastActivity = currentTime;
    Serial.println("⏱️ Dwell Click started...");
  }
  
  if(isDwelling && dwellTouched) {
    unsigned long elapsedTime = currentTime - dwellStartTime;
    
    if(elapsedTime >= DWELL_TIME && !dwellClickTriggered) {
      if(bleMouse.isConnected()) {
        bleMouse.click(MOUSE_LEFT);
        Serial.println("✅ Dwell Click TRIGGERED!");
      }
      dwellClickTriggered = true;
      lastDwellClick = currentTime;
      isDwelling = false;
    }
  }
  
  if(!dwellTouched && wasDwellTouched) {
    if(isDwelling && !dwellClickTriggered) {
      Serial.println("❌ Dwell Click CANCELLED");
    }
    isDwelling = false;
    dwellClickTriggered = false;
  }
  
  wasDwellTouched = dwellTouched;
}

void updateIdleDetection() {
  bool hasActivity = false;
  
  if(digitalRead(LEFT_CLICK_PIN) == HIGH || 
     digitalRead(RIGHT_CLICK_PIN) == HIGH ||
     digitalRead(SCROLL_TOUCH_PIN) == HIGH ||
     digitalRead(DWELL_TOUCH_PIN) == HIGH) {
    hasActivity = true;
  }
  
  sensors_event_t a, g, temp;
  if(mpu.getEvent(&a, &g, &temp)) {
    if(abs(g.gyro.x * MOUSE_SENSITIVITY) > 2 || abs(g.gyro.y * MOUSE_SENSITIVITY) > 2) {
      hasActivity = true;
    }
  }
  
  if(bleMouse.isConnected() != wasConnected) {
    hasActivity = true;
  }
  
  if(hasActivity) {
    lastActivity = millis();
    if(isIdle) {
      isIdle = false;
      Serial.println("Exiting idle mode");
    }
  } else {
    if(!isIdle && (millis() - lastActivity > IDLE_TIMEOUT)) {
      isIdle = true;
      Serial.println("Entering idle mode");
    }
  }
}

// ============ AESTHETIC UI FUNCTIONS ============

void drawClickIndicators() {
  // Left click indicator (L)
  if(isLeftPressed || leftClickFade > 0) {
    // Large L box on left side
    int brightness = isLeftPressed ? 255 : leftClickFade;
    int boxSize = isLeftPressed ? 28 : 24;
    int yPos = 18;
    
    // Draw rounded box
    display.fillRoundRect(5, yPos, boxSize, boxSize, 4, SSD1306_WHITE);
    display.fillRoundRect(7, yPos+2, boxSize-4, boxSize-4, 3, SSD1306_BLACK);
    
    // Draw L
    display.setTextSize(2);
    display.setCursor(12, yPos+6);
    display.println("L");
    
    if(leftClickFade > 0) leftClickFade -= 15;
  }
  
  // Right click indicator (R)
  if(isRightPressed || rightClickFade > 0) {
    int brightness = isRightPressed ? 255 : rightClickFade;
    int boxSize = isRightPressed ? 28 : 24;
    int yPos = 18;
    
    // Draw rounded box on right side
    display.fillRoundRect(95, yPos, boxSize, boxSize, 4, SSD1306_WHITE);
    display.fillRoundRect(97, yPos+2, boxSize-4, boxSize-4, 3, SSD1306_BLACK);
    
    // Draw R
    display.setTextSize(2);
    display.setCursor(101, yPos+6);
    display.println("R");
    
    if(rightClickFade > 0) rightClickFade -= 15;
  }
}

void drawScrollUI() {
  display.clearDisplay();
  
  // Title
  display.setTextSize(1);
  display.setCursor(28, 2);
  display.println("SCROLLING");
  
  // Animated scroll arrows
  int offset = (animationFrame / 4) % 12;
  
  // Up arrow
  display.fillTriangle(64, 20 - offset, 58, 26 - offset, 70, 26 - offset, SSD1306_WHITE);
  
  // Down arrow  
  display.fillTriangle(64, 44 + offset, 58, 38 + offset, 70, 38 + offset, SSD1306_WHITE);
  
  // Center line with movement
  for(int i = 0; i < 3; i++) {
    int y = 28 + i*4 + (animationFrame % 4);
    display.fillRect(62, y, 4, 2, SSD1306_WHITE);
  }
  
  // Direction text
  display.setTextSize(1);
  display.setCursor(26, 54);
  display.println("TILT TO SCROLL");
  
  display.display();
}

void drawDwellUI() {
  display.clearDisplay();
  
  // Title
  display.setTextSize(1);
  display.setCursor(22, 2);
  display.println("DWELL CLICK");
  
  unsigned long elapsedTime = millis() - dwellStartTime;
  int progress = map(elapsedTime, 0, DWELL_TIME, 0, 100);
  if(progress > 100) progress = 100;
  
  // Circular progress indicator
  int centerX = 64;
  int centerY = 32;
  int radius = 18;
  
  // Draw outer circle
  display.drawCircle(centerX, centerY, radius, SSD1306_WHITE);
  display.drawCircle(centerX, centerY, radius-1, SSD1306_WHITE);
  
  // Draw progress arc (simplified as segments)
  int segments = map(progress, 0, 100, 0, 16);
  for(int i = 0; i < segments; i++) {
    float angle = (i * 22.5) * PI / 180 - PI/2; // Start from top
    int x1 = centerX + cos(angle) * (radius - 3);
    int y1 = centerY + sin(angle) * (radius - 3);
    int x2 = centerX + cos(angle) * (radius + 1);
    int y2 = centerY + sin(angle) * (radius + 1);
    display.drawLine(x1, y1, x2, y2, SSD1306_WHITE);
  }
  
  // Center dot that grows
  int dotSize = map(progress, 0, 100, 2, 8);
  display.fillCircle(centerX, centerY, dotSize, SSD1306_WHITE);
  
  // Percentage text
  display.setTextSize(1);
  display.setCursor(52, 54);
  display.print(progress);
  display.println("%");
  
  display.display();
}

void drawIdleUI() {
  display.clearDisplay();
  
  // Animated "AIR MOUSE" text with wave effect
  const char* text = "AIR MOUSE";
  int startX = 20;
  int baseY = 28;
  
  display.setTextSize(1);
  for(int i = 0; i < strlen(text); i++) {
    int wave = sin((animationFrame + i * 10) * 0.1) * 4;
    display.setCursor(startX + i * 11, baseY + wave);
    display.print(text[i]);
  }
  
  // Floating particles
  for(int i = 0; i < 8; i++) {
    int x = (animationFrame * (i + 1)) % 128;
    int y = 10 + (i * 6) % 44;
    int size = (animationFrame + i * 20) % 3;
    if(size > 0) {
      display.fillCircle(x, y, 1, SSD1306_WHITE);
    }
  }
  
  // Bottom status line
  display.drawLine(20, 50, 108, 50, SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(42, 54);
  display.println("READY");
  
  display.display();
}

void drawNormalUI() {
  // Connection status at top
  display.setTextSize(1);
  
  if(bleMouse.isConnected()) {
    display.setCursor(32, 2);
    display.println("CONNECTED");
    // Pulse indicator
    int pulse = (animationFrame / 6) % 4;
    display.fillCircle(100, 5, 2 + pulse, SSD1306_WHITE);
  } else {
    display.setCursor(26, 2);
    display.println("WAITING...");
    // Scanning animation
    int scanX = 20 + (animationFrame / 2) % 80;
    display.fillCircle(scanX, 5, 2, SSD1306_WHITE);
  }
  
  // Separator line
  display.drawLine(0, 12, 128, 12, SSD1306_WHITE);
  
  // Draw click indicators
  drawClickIndicators();
  
  // Small feature indicators at bottom
  display.setTextSize(1);
  display.setCursor(2, 54);
  display.print("SCR");
  display.setCursor(96, 54);
  display.print("DWEL");
  
  // Feature status dots
  display.fillCircle(30, 57, 2, isScrollMode ? SSD1306_WHITE : SSD1306_BLACK);
  display.drawCircle(30, 57, 2, SSD1306_WHITE);
  
  display.fillCircle(120, 57, 2, isDwelling ? SSD1306_WHITE : SSD1306_BLACK);
  display.drawCircle(120, 57, 2, SSD1306_WHITE);
}

void updateDisplay() {
  display.clearDisplay();
  
  if(isIdle) {
    drawIdleUI();
  } else if(isDwelling) {
    drawDwellUI();
  } else if(isScrollMode) {
    drawScrollUI();
  } else {
    drawNormalUI();
  }
  
  display.display();
}

void loop() {
  bool connected = bleMouse.isConnected();
  
  if (connected && !wasConnected) {
    Serial.println("✅ BLE Mouse Connected!");
    wasConnected = true;
    lastActivity = millis();
  }
  if (!connected && wasConnected) {
    Serial.println("🔴 BLE Mouse Disconnected!");
    wasConnected = false;
  }
  
  handleScrollMode();
  handleDwellClick();
  
  if (connected) {
    sensors_event_t a, g, temp;
    mpu.getEvent(&a, &g, &temp);
    
    if(isScrollMode) {
      int scrollAmount = -(g.gyro.y * SCROLL_SENSITIVITY);
      if (abs(scrollAmount) > 1) {
        bleMouse.move(0, 0, scrollAmount);
        lastActivity = millis();
      }
    } else {
      int dx = (g.gyro.x * MOUSE_SENSITIVITY);
      int dy = (g.gyro.y * MOUSE_SENSITIVITY);
      if (abs(dx) > 0 || abs(dy) > 0) {
        bleMouse.move(dx, dy);
        lastActivity = millis();
      }
    }
    
    // Left click handling
    if (digitalRead(LEFT_CLICK_PIN) == HIGH) {
      if (!isLeftPressed) {
        bleMouse.press(MOUSE_LEFT);
        isLeftPressed = true;
        leftClickFade = 255;
        lastLeftClick = millis();
        lastActivity = millis();
      }
    } else if (isLeftPressed) {
      bleMouse.release(MOUSE_LEFT);
      isLeftPressed = false;
    }
    
    // Right click handling
    if (digitalRead(RIGHT_CLICK_PIN) == HIGH) {
      if (!isRightPressed) {
        bleMouse.press(MOUSE_RIGHT);
        isRightPressed = true;
        rightClickFade = 255;
        lastRightClick = millis();
        lastActivity = millis();
      }
    } else if (isRightPressed) {
      bleMouse.release(MOUSE_RIGHT);
      isRightPressed = false;
    }
  }
  
  unsigned long currentTime = millis();
  if (currentTime - lastDisplayUpdate >= DISPLAY_UPDATE_INTERVAL) {
    updateIdleDetection();
    animationFrame++;
    updateDisplay();
    lastDisplayUpdate = currentTime;
  }
  
  delay(10);
}
