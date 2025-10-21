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
const int LEFT_CLICK_PIN = 18;  // GPIO for the left click touch sensor
const int RIGHT_CLICK_PIN = 19; // GPIO for the right click touch sensor
// OLED pins
const int OLED_SDA_PIN = 16;    // OLED SDA pin
const int OLED_SCL_PIN = 17;    // OLED SCL pin
// MPU6050 pins
const int MPU_SDA_PIN = 21;     // MPU6050 SDA pin
const int MPU_SCL_PIN = 22;     // MPU6050 SCL pin

// Create an MPU6050 object and a BLE Mouse object
Adafruit_MPU6050 mpu;
BleMouse bleMouse("ESP32 Air Mouse", "ESP32", 100);

// Sensitivity for cursor movement
const int MOUSE_SENSITIVITY = 10;

// Track button states
bool isLeftPressed = false;
bool isRightPressed = false;

// Track last connection state
bool wasConnected = false;

// Display and animation timing
unsigned long lastDisplayUpdate = 0;
const unsigned long DISPLAY_UPDATE_INTERVAL = 100; // Faster for smooth animations

// Idle detection
unsigned long lastActivity = 0;
const unsigned long IDLE_TIMEOUT = 5000; // 5 seconds of no activity = idle
bool isIdle = false;

// Animation variables
unsigned long animationTimer = 0;
int animationFrame = 0;

// Coolie logo animation variables
int coolieStage = 0; // 0=C, 1=O, 2=O, 3=L, 4=I, 5=E, 6=full logo
unsigned long coolieTimer = 0;
const unsigned long COOLIE_STAGE_DURATION = 800; // Each letter appears every 800ms
int sparkleX[5], sparkleY[5]; // Sparkle effects
bool sparkleActive[5];

// Display mode
enum DisplayMode {
  STATUS_MODE,    // Show connection status and controls
  COOLIE_MODE     // Show Coolie logo animation
};
DisplayMode currentMode = STATUS_MODE;

void setup() {
  Serial.begin(115200);  
  Serial.println("Booting ESP32 Air Mouse...");
  
  // --- I2C SETUP ---
  // Initialize OLED I2C on pins 16, 17
  I2C_OLED.begin(OLED_SDA_PIN, OLED_SCL_PIN, 400000);
  
  // Initialize MPU6050 I2C on pins 21, 22
  I2C_MPU.begin(MPU_SDA_PIN, MPU_SCL_PIN, 400000);
  
  // --- OLED DISPLAY SETUP ---
  if(!display.begin(SSD1306_SWITCHCAPVCC, SCREEN_ADDRESS)) {
    Serial.println("❌ OLED allocation failed");
    // Continue without OLED if it fails
  } else {
    Serial.println("✅ OLED Found!");
    display.clearDisplay();
    display.setTextSize(1);
    display.setCursor(0, 0);
    display.println("ESP32 Air Mouse");
    display.println("Starting...");
    display.display();
    delay(1000);
  }
  
  // Initialize sparkles for Coolie animation
  for(int i = 0; i < 5; i++) {
    sparkleX[i] = random(20, 108);
    sparkleY[i] = random(20, 50);
    sparkleActive[i] = false;
  }
  
  // --- SENSOR SETUP ---
  Serial.println("Looking for MPU6050...");
  if (!mpu.begin(0x68, &I2C_MPU)) {  // Specify address and I2C bus
    Serial.println("❌ Failed to find MPU6050 chip");
    Serial.println("Check wiring:");
    Serial.println("MPU6050 VCC -> 3.3V");
    Serial.println("MPU6050 GND -> GND");
    Serial.println("MPU6050 SDA -> GPIO 21");
    Serial.println("MPU6050 SCL -> GPIO 22");
    
    if(display.begin(SSD1306_SWITCHCAPVCC, SCREEN_ADDRESS)) {
      display.clearDisplay();
      display.setCursor(0, 0);
      display.println("ERROR:");
      display.println("MPU6050 not found!");
      display.println("Check wiring:");
      display.println("SDA -> GPIO 21");
      display.println("SCL -> GPIO 22");
      display.display();
    }
    while (1) { delay(10); }
  }
  Serial.println("✅ MPU6050 Found!");
  
  // Configure MPU ranges
  mpu.setAccelerometerRange(MPU6050_RANGE_8_G);
  mpu.setGyroRange(MPU6050_RANGE_500_DEG);
  mpu.setFilterBandwidth(MPU6050_BAND_21_HZ);
  
  // --- BUTTON SETUP ---
  pinMode(LEFT_CLICK_PIN, INPUT);
  pinMode(RIGHT_CLICK_PIN, INPUT);
  
  // --- BLE SETUP ---
  Serial.println("🔵 Starting BLE Mouse...");
  bleMouse.begin();
  
  updateDisplay();
}

void initCoolieAnimation() {
  coolieStage = 0;
  coolieTimer = millis();
  for(int i = 0; i < 5; i++) {
    sparkleX[i] = random(20, 108);
    sparkleY[i] = random(20, 50);
    sparkleActive[i] = false;
  }
}

void updateIdleDetection() {
  // Check for any activity
  bool hasActivity = false;
  
  // Check button presses
  if(digitalRead(LEFT_CLICK_PIN) == HIGH || digitalRead(RIGHT_CLICK_PIN) == HIGH) {
    hasActivity = true;
  }
  
  // Check gyro movement
  sensors_event_t a, g, temp;
  if(mpu.getEvent(&a, &g, &temp)) {
    if(abs(g.gyro.x * MOUSE_SENSITIVITY) > 2 || abs(g.gyro.y * MOUSE_SENSITIVITY) > 2) {
      hasActivity = true;
    }
  }
  
  // Check connection state changes
  if(bleMouse.isConnected() != wasConnected) {
    hasActivity = true;
  }
  
  if(hasActivity) {
    lastActivity = millis();
    if(isIdle) {
      isIdle = false;
      currentMode = STATUS_MODE;
      Serial.println("Exiting idle mode");
    }
  } else {
    if(!isIdle && (millis() - lastActivity > IDLE_TIMEOUT)) {
      isIdle = true;
      currentMode = COOLIE_MODE;
      initCoolieAnimation();
      Serial.println("Entering idle mode - Coolie animation");
    }
  }
}

void drawCoolieAnimation() {
  unsigned long currentTime = millis();
  
  // Update Coolie stage progression
  if(currentTime - coolieTimer > COOLIE_STAGE_DURATION) {
    coolieStage++;
    coolieTimer = currentTime;
    
    // Reset after full logo + sparkles
    if(coolieStage > 8) {
      coolieStage = 0;
      // Reset sparkles
      for(int i = 0; i < 5; i++) {
        sparkleX[i] = random(20, 108);
        sparkleY[i] = random(20, 50);
        sparkleActive[i] = false;
      }
    }
  }
  
  // Draw title
  display.setTextSize(1);
  display.setCursor(35, 5);
  display.println("COOLIE");
  display.drawLine(25, 15, 103, 15, SSD1306_WHITE);
  
  // Draw letters progressively
  display.setTextSize(2);
  int startX = 15;
  int letterY = 25;
  int letterSpacing = 18;
  
  if(coolieStage >= 0) {
    display.setCursor(startX, letterY);
    display.print("C");
    // Add glow effect
    display.drawChar(startX-1, letterY-1, 'C', SSD1306_WHITE, SSD1306_BLACK, 2);
  }
  
  if(coolieStage >= 1) {
    display.setCursor(startX + letterSpacing, letterY);
    display.print("O");
    display.drawChar(startX + letterSpacing-1, letterY-1, 'O', SSD1306_WHITE, SSD1306_BLACK, 2);
  }
  
  if(coolieStage >= 2) {
    display.setCursor(startX + letterSpacing*2, letterY);
    display.print("O");
    display.drawChar(startX + letterSpacing*2-1, letterY-1, 'O', SSD1306_WHITE, SSD1306_BLACK, 2);
  }
  
  if(coolieStage >= 3) {
    display.setCursor(startX + letterSpacing*3, letterY);
    display.print("L");
    display.drawChar(startX + letterSpacing*3-1, letterY-1, 'L', SSD1306_WHITE, SSD1306_BLACK, 2);
  }
  
  if(coolieStage >= 4) {
    display.setCursor(startX + letterSpacing*4, letterY);
    display.print("I");
    display.drawChar(startX + letterSpacing*4-1, letterY-1, 'I', SSD1306_WHITE, SSD1306_BLACK, 2);
  }
  
  if(coolieStage >= 5) {
    display.setCursor(startX + letterSpacing*5, letterY);
    display.print("E");
    display.drawChar(startX + letterSpacing*5-1, letterY-1, 'E', SSD1306_WHITE, SSD1306_BLACK, 2);
  }
  
  // Add movie-style effects after full logo
  if(coolieStage >= 6) {
    // Draw underline with animation
    int lineLength = (animationFrame / 2) % 100;
    display.drawLine(15, 45, 15 + lineLength, 45, SSD1306_WHITE);
    
    // Add "MOVIE" text
    display.setTextSize(1);
    display.setCursor(45, 50);
    display.println("MOVIE");
    
    // Activate sparkles
    for(int i = 0; i < 3; i++) {
      sparkleActive[i] = true;
    }
  }
  
  // Draw sparkles
  if(coolieStage >= 7) {
    for(int i = 0; i < 5; i++) {
      if(sparkleActive[i]) {
        int sparkleSize = (animationFrame + i*10) % 8;
        if(sparkleSize < 4) {
          // Draw sparkle as cross pattern
          display.drawPixel(sparkleX[i], sparkleY[i], SSD1306_WHITE);
          display.drawPixel(sparkleX[i]-1, sparkleY[i], SSD1306_WHITE);
          display.drawPixel(sparkleX[i]+1, sparkleY[i], SSD1306_WHITE);
          display.drawPixel(sparkleX[i], sparkleY[i]-1, SSD1306_WHITE);
          display.drawPixel(sparkleX[i], sparkleY[i]+1, SSD1306_WHITE);
        }
        
        // Move sparkles
        if(animationFrame % 20 == 0) {
          sparkleX[i] = random(15, 113);
          sparkleY[i] = random(20, 50);
        }
      }
    }
  }
  
  // Add film reel animation in corners
  if(coolieStage >= 6) {
    int reelFrame = (animationFrame / 3) % 8;
    // Top left reel
    display.drawCircle(8, 8, 4, SSD1306_WHITE);
    for(int i = 0; i < 8; i++) {
      if(i == reelFrame) {
        float angle = i * PI / 4;
        int x = 8 + cos(angle) * 2;
        int y = 8 + sin(angle) * 2;
        display.fillCircle(x, y, 1, SSD1306_WHITE);
      }
    }
    
    // Top right reel
    display.drawCircle(120, 8, 4, SSD1306_WHITE);
    for(int i = 0; i < 8; i++) {
      if(i == reelFrame) {
        float angle = i * PI / 4;
        int x = 120 + cos(angle) * 2;
        int y = 8 + sin(angle) * 2;
        display.fillCircle(x, y, 1, SSD1306_WHITE);
      }
    }
  }
}

void updateDisplay() {
  display.clearDisplay();
  
  if(currentMode == COOLIE_MODE) {
    // Show Coolie logo animation when idle
    drawCoolieAnimation();
  } else {
    // Show normal status interface
    // Title with animated effect
    display.setTextSize(1);
    display.setCursor(0, 0);
    display.print("ESP32 ");
    
    // Blinking "AIR MOUSE" text
    if((millis() / 1000) % 2 == 0) {
      display.print("AIR MOUSE");
    } else {
      display.print(">>> MOUSE");
    }
    
    // Animated separator line
    for(int x = 0; x < SCREEN_WIDTH; x += 4) {
      if((x + (animationFrame / 2)) % 8 < 4) {
        display.drawPixel(x, 10, SSD1306_WHITE);
      }
    }
    
    // Connection Status with animated indicator
    display.setCursor(0, 16);
    display.print("BLE: ");
    if (bleMouse.isConnected()) {
      display.println("CONNECTED");
      // Animated bluetooth icon
      int pulse = (animationFrame / 4) % 3;
      display.fillCircle(100, 20, 2 + pulse, SSD1306_WHITE);
      display.drawCircle(100, 20, 5 + pulse, SSD1306_WHITE);
    } else {
      display.println("NOT CONNECTED");
      // Animated scanning dots
      int scanPos = (animationFrame / 3) % 20;
      display.fillCircle(90 + scanPos, 20, 1, SSD1306_WHITE);
    }
    
    // Button status with icons
    display.setCursor(0, 30);
    display.print("L:");
    if(isLeftPressed) {
      display.println("PRESSED");
      display.fillRect(0, 54, 8, 8, SSD1306_WHITE);
    } else {
      display.println("FREE");
      display.drawRect(0, 54, 8, 8, SSD1306_WHITE);
    }
    
    display.setCursor(0, 40);
    display.print("R:");
    if(isRightPressed) {
      display.println("PRESSED");
      display.fillRect(120, 54, 8, 8, SSD1306_WHITE);
    } else {
      display.println("FREE");
      display.drawRect(120, 54, 8, 8, SSD1306_WHITE);
    }
    
    // Status text
    display.setCursor(12, 54);
    display.setTextSize(1);
    if(bleMouse.isConnected()) {
      display.print("READY TO USE!");
    } else {
      display.print("PAIR DEVICE...");
    }
  }
  
  display.display();
}

void loop() {
  bool connected = bleMouse.isConnected();
  
  // Print connection state changes
  if (connected && !wasConnected) {
    Serial.println("✅ BLE Mouse Connected!");
    wasConnected = true;
  }
  if (!connected && wasConnected) {
    Serial.println("🔴 BLE Mouse Disconnected!");
    wasConnected = false;
  }
  
  if (connected) {
    // --- CURSOR MOVEMENT ---
    sensors_event_t a, g, temp;
    mpu.getEvent(&a, &g, &temp);
    int dx = (g.gyro.x * MOUSE_SENSITIVITY);
    int dy = (g.gyro.y * MOUSE_SENSITIVITY);
    if (abs(dx) > 0 || abs(dy) > 0) {
      bleMouse.move(dx, dy);
    }
    
    // --- CLICK HANDLING ---
    if (digitalRead(LEFT_CLICK_PIN) == HIGH) {
      if (!isLeftPressed) {
        bleMouse.press(MOUSE_LEFT);
        isLeftPressed = true;
      }
    } else if (isLeftPressed) {
      bleMouse.release(MOUSE_LEFT);
      isLeftPressed = false;
    }
    
    if (digitalRead(RIGHT_CLICK_PIN) == HIGH) {
      if (!isRightPressed) {
        bleMouse.press(MOUSE_RIGHT);
        isRightPressed = true;
      }
    } else if (isRightPressed) {
      bleMouse.release(MOUSE_RIGHT);
      isRightPressed = false;
    }
  }
  
  // Update animations and display
  unsigned long currentTime = millis();
  if (currentTime - lastDisplayUpdate >= DISPLAY_UPDATE_INTERVAL) {
    updateIdleDetection(); // Check if we should switch modes
    animationFrame++; // Keep animations running
    updateDisplay();
    lastDisplayUpdate = currentTime;
  }
  
  delay(10);
}
