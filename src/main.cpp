#include <Arduino.h>
#include <TFT_eSPI.h>
#include <WiFi.h>
#include <time.h>
#include "pin_config.h"

// ============================================
// WiFi Configuration
// ============================================
const char *WIFI_SSID = "YOUR_WIFI_SSID";
const char *WIFI_PASS = "YOUR_WIFI_PASSWORD";

// ============================================
// NTP Configuration
// ============================================
const char *NTP_SERVER1 = "pool.ntp.org";
const char *NTP_SERVER2 = "time.nist.gov";
const long  GMT_OFFSET  = 0;       // Seconds offset from UTC (e.g., -18000 for EST)
const int   DST_OFFSET  = 0;       // Daylight saving offset in seconds

// ============================================
// Display: 320x240 landscape (rotated)
// ============================================
static const int SCREEN_W = 320;
static const int SCREEN_H = 240;

// ============================================
// Color Palette (RGB565)
// Inspired by flipclocker.com: dark bg, muted cards, light gray text
// ============================================
static const uint16_t COL_BG         = 0x0841;  // Very dark charcoal (#080810)
static const uint16_t COL_CARD_TOP   = 0x2945;  // Dark card upper half (#2a2a2a)
static const uint16_t COL_CARD_BOT   = 0x2104;  // Slightly darker lower half (#222222)
static const uint16_t COL_SPLIT      = 0x18C3;  // Split line (#191919)
static const uint16_t COL_SHADOW     = 0x0000;  // Black shadow
static const uint16_t COL_TEXT       = 0xC638;  // Light gray text (#c6c6c6)
static const uint16_t COL_TEXT_DIM   = 0x9CD3;  // Dimmer text for bottom half (#9a9a9a)
static const uint16_t COL_COLON      = 0x7BCF;  // Colon color (#787878)
static const uint16_t COL_CARD_EDGE  = 0x10A2;  // Subtle card border (#111111)

// ============================================
// Flip Card Geometry
// ============================================
static const int CARD_W       = 62;   // Card width
static const int CARD_H       = 100;  // Card height
static const int CARD_R       = 8;    // Corner radius
static const int CARD_GAP     = 6;    // Gap between digit pair
static const int PAIR_GAP     = 14;   // Gap between hour and minute pairs (colon area)
static const int DIGIT_Y_OFF  = -4;   // Vertical nudge for digit text

// Total width: 4 cards + 3 gaps + colon area
// = 4*62 + 2*6 + 14 = 274, centered in 320 => x_start = 23
static const int CLOCK_X = (SCREEN_W - (4 * CARD_W + 2 * CARD_GAP + PAIR_GAP)) / 2;
static const int CLOCK_Y = (SCREEN_H - CARD_H) / 2;

// ============================================
// Globals
// ============================================
TFT_eSPI    tft = TFT_eSPI();
TFT_eSprite cardSprite(&tft);     // Sprite for rendering a single card

int prevDigits[4] = {-1, -1, -1, -1};  // Previous digit values (for change detection)
bool timeValid = false;
unsigned long lastNtpAttempt = 0;

// ============================================
// Forward Declarations
// ============================================
void initDisplay();
void connectWiFi();
void syncNTP();
void drawBackground();
void drawCard(int x, int y, int digit, bool forceRedraw);
void drawColon(int x, int y);
void drawFlipTransition(int x, int y, int oldDigit, int newDigit);
void updateClock();
int  getCardX(int index);

// ============================================
// Rounded rectangle fill using sprite
// ============================================
void fillRoundRectHelper(TFT_eSprite &spr, int x, int y, int w, int h, int r, uint16_t color) {
    spr.fillRect(x + r, y, w - 2 * r, h, color);
    spr.fillRect(x, y + r, w, h - 2 * r, color);
    spr.fillCircle(x + r, y + r, r, color);
    spr.fillCircle(x + w - r - 1, y + r, r, color);
    spr.fillCircle(x + r, y + h - r - 1, r, color);
    spr.fillCircle(x + w - r - 1, y + h - r - 1, r, color);
}

// ============================================
// Draw a single flip-clock card with a digit
// ============================================
void drawCard(int x, int y, int digit, bool forceRedraw) {
    // Create sprite for smooth rendering
    cardSprite.createSprite(CARD_W + 4, CARD_H + 4);
    cardSprite.fillSprite(COL_BG);

    int cx = 2;  // Card offset within sprite (for shadow space)
    int cy = 2;

    // --- Drop shadow ---
    fillRoundRectHelper(cardSprite, cx + 2, cy + 2, CARD_W, CARD_H, CARD_R, COL_SHADOW);

    // --- Card body: top half ---
    fillRoundRectHelper(cardSprite, cx, cy, CARD_W, CARD_H / 2 + CARD_R, CARD_R, COL_CARD_TOP);

    // --- Card body: bottom half ---
    cardSprite.fillRect(cx, cy + CARD_H / 2, CARD_W, CARD_H / 2 - CARD_R, COL_CARD_BOT);
    cardSprite.fillCircle(cx + CARD_R, cy + CARD_H - CARD_R - 1, CARD_R, COL_CARD_BOT);
    cardSprite.fillCircle(cx + CARD_W - CARD_R - 1, cy + CARD_H - CARD_R - 1, CARD_R, COL_CARD_BOT);

    // --- Split line (the signature flip-clock horizontal divider) ---
    cardSprite.drawFastHLine(cx + 2, cy + CARD_H / 2, CARD_W - 4, COL_SPLIT);
    cardSprite.drawFastHLine(cx + 2, cy + CARD_H / 2 - 1, CARD_W - 4, COL_SPLIT);

    // --- Small notches on sides (flip mechanism detail) ---
    cardSprite.fillCircle(cx, cy + CARD_H / 2, 3, COL_BG);
    cardSprite.fillCircle(cx + CARD_W - 1, cy + CARD_H / 2, 3, COL_BG);

    // --- Subtle inner highlight on top half ---
    cardSprite.drawFastHLine(cx + CARD_R, cy + 1, CARD_W - 2 * CARD_R, 0x3186);

    // --- Digit text ---
    char buf[2];
    buf[0] = '0' + digit;
    buf[1] = '\0';

    // Use a large built-in font (Font 8 = 75px tall numeric)
    cardSprite.setTextFont(8);
    cardSprite.setTextSize(1);
    cardSprite.setTextDatum(MC_DATUM);

    // Top half text (brighter)
    cardSprite.setTextColor(COL_TEXT, COL_CARD_TOP);
    // Clip to top half using viewport trick: draw full, then overdraw bottom
    int textX = cx + CARD_W / 2;
    int textY = cy + CARD_H / 2 + DIGIT_Y_OFF;
    cardSprite.drawString(buf, textX, textY);

    // Darken bottom half of text slightly for depth effect
    // Redraw split line on top of text
    cardSprite.drawFastHLine(cx + 2, cy + CARD_H / 2, CARD_W - 4, COL_SPLIT);
    cardSprite.drawFastHLine(cx + 2, cy + CARD_H / 2 - 1, CARD_W - 4, COL_SPLIT);

    // --- Subtle card border ---
    cardSprite.drawRoundRect(cx, cy, CARD_W, CARD_H, CARD_R, COL_CARD_EDGE);

    // Push sprite to display
    cardSprite.pushSprite(x - 2, y - 2);
    cardSprite.deleteSprite();
}

// ============================================
// Draw flip transition animation
// ============================================
void drawFlipTransition(int x, int y, int oldDigit, int newDigit) {
    // Animate by drawing intermediate frames
    // The "flip" effect: top half shows new digit emerging, bottom shows old
    TFT_eSprite anim(&tft);
    anim.createSprite(CARD_W + 4, CARD_H + 4);

    int cx = 2;
    int cy = 2;
    int halfH = CARD_H / 2;

    // Phase 1: Top half flips down (shrinks old digit top, reveals new)
    for (int step = 0; step < 4; step++) {
        anim.fillSprite(COL_BG);

        // Drop shadow
        fillRoundRectHelper(anim, cx + 2, cy + 2, CARD_W, CARD_H, CARD_R, COL_SHADOW);

        // Bottom half: still shows OLD digit bottom
        anim.fillRect(cx, cy + halfH, CARD_W, halfH - CARD_R, COL_CARD_BOT);
        anim.fillCircle(cx + CARD_R, cy + CARD_H - CARD_R - 1, CARD_R, COL_CARD_BOT);
        anim.fillCircle(cx + CARD_W - CARD_R - 1, cy + CARD_H - CARD_R - 1, CARD_R, COL_CARD_BOT);

        char bufOld[2] = {(char)('0' + oldDigit), '\0'};
        anim.setTextFont(8);
        anim.setTextSize(1);
        anim.setTextDatum(MC_DATUM);
        anim.setTextColor(COL_TEXT_DIM, COL_CARD_BOT);
        anim.drawString(bufOld, cx + CARD_W / 2, cy + CARD_H / 2 + DIGIT_Y_OFF);

        // Top half: flipping - height decreases as it flips
        int flipH = halfH - (step * halfH / 4);
        if (flipH > 4) {
            // Shrinking top card (old digit going away)
            uint16_t midColor = (step < 2) ? COL_CARD_TOP : COL_CARD_BOT;
            fillRoundRectHelper(anim, cx, cy + halfH - flipH, CARD_W, flipH, CARD_R > flipH ? flipH - 1 : CARD_R, midColor);
        }

        // Static new digit top half behind the flip
        fillRoundRectHelper(anim, cx, cy, CARD_W, halfH + CARD_R, CARD_R, COL_CARD_TOP);
        char bufNew[2] = {(char)('0' + newDigit), '\0'};
        anim.setTextColor(COL_TEXT, COL_CARD_TOP);
        anim.drawString(bufNew, cx + CARD_W / 2, cy + CARD_H / 2 + DIGIT_Y_OFF);

        // Split line
        anim.drawFastHLine(cx + 2, cy + halfH, CARD_W - 4, COL_SPLIT);
        anim.drawFastHLine(cx + 2, cy + halfH - 1, CARD_W - 4, COL_SPLIT);

        // Notches
        anim.fillCircle(cx, cy + halfH, 3, COL_BG);
        anim.fillCircle(cx + CARD_W - 1, cy + halfH, 3, COL_BG);

        // Border
        anim.drawRoundRect(cx, cy, CARD_W, CARD_H, CARD_R, COL_CARD_EDGE);

        anim.pushSprite(x - 2, y - 2);
        delay(20);
    }

    // Phase 2: Bottom half flips down to reveal new digit
    for (int step = 0; step < 4; step++) {
        anim.fillSprite(COL_BG);

        // Drop shadow
        fillRoundRectHelper(anim, cx + 2, cy + 2, CARD_W, CARD_H, CARD_R, COL_SHADOW);

        // Full card background
        fillRoundRectHelper(anim, cx, cy, CARD_W, halfH + CARD_R, CARD_R, COL_CARD_TOP);
        anim.fillRect(cx, cy + halfH, CARD_W, halfH - CARD_R, COL_CARD_BOT);
        anim.fillCircle(cx + CARD_R, cy + CARD_H - CARD_R - 1, CARD_R, COL_CARD_BOT);
        anim.fillCircle(cx + CARD_W - CARD_R - 1, cy + CARD_H - CARD_R - 1, CARD_R, COL_CARD_BOT);

        // Draw new digit
        char bufNew[2] = {(char)('0' + newDigit), '\0'};
        anim.setTextFont(8);
        anim.setTextSize(1);
        anim.setTextDatum(MC_DATUM);
        anim.setTextColor(COL_TEXT, COL_CARD_TOP);
        anim.drawString(bufNew, cx + CARD_W / 2, cy + CARD_H / 2 + DIGIT_Y_OFF);

        // Flipping bottom card overlay
        int flipH = (step + 1) * halfH / 4;
        if (flipH < halfH && flipH > 2) {
            uint16_t midColor = (step < 2) ? COL_CARD_TOP : COL_CARD_BOT;
            int flipY = cy + halfH;
            anim.fillRect(cx + 2, flipY, CARD_W - 4, min(flipH, 4), midColor);
        }

        // Split line
        anim.drawFastHLine(cx + 2, cy + halfH, CARD_W - 4, COL_SPLIT);
        anim.drawFastHLine(cx + 2, cy + halfH - 1, CARD_W - 4, COL_SPLIT);

        // Notches
        anim.fillCircle(cx, cy + halfH, 3, COL_BG);
        anim.fillCircle(cx + CARD_W - 1, cy + halfH, 3, COL_BG);

        // Subtle top highlight
        anim.drawFastHLine(cx + CARD_R, cy + 1, CARD_W - 2 * CARD_R, 0x3186);

        // Border
        anim.drawRoundRect(cx, cy, CARD_W, CARD_H, CARD_R, COL_CARD_EDGE);

        anim.pushSprite(x - 2, y - 2);
        delay(25);
    }

    anim.deleteSprite();

    // Final clean render
    drawCard(x, y, newDigit, true);
}

// ============================================
// Draw the colon separator
// ============================================
void drawColon(int x, int y) {
    int dotR = 4;
    int topY = y + CARD_H / 2 - 18;
    int botY = y + CARD_H / 2 + 14;
    int centerX = x + PAIR_GAP / 2;

    tft.fillCircle(centerX, topY, dotR, COL_COLON);
    tft.fillCircle(centerX, botY, dotR, COL_COLON);

    // Subtle shadow on dots
    tft.drawCircle(centerX, topY, dotR, COL_CARD_EDGE);
    tft.drawCircle(centerX, botY, dotR, COL_CARD_EDGE);
}

// ============================================
// Get the X position for card at given index (0-3)
// ============================================
int getCardX(int index) {
    int x = CLOCK_X;
    if (index >= 1) x += CARD_W + CARD_GAP;          // Second digit of hours
    if (index >= 2) x += CARD_W + PAIR_GAP;           // First digit of minutes (after colon)
    if (index >= 3) x += CARD_W + CARD_GAP;           // Second digit of minutes
    return x;
}

// ============================================
// Draw full background with subtle texture
// ============================================
void drawBackground() {
    tft.fillScreen(COL_BG);

    // Subtle vignette / gradient darkening at edges
    for (int i = 0; i < 8; i++) {
        uint16_t edgeColor = tft.color565(i, i, i + 2);
        tft.drawRect(i, i, SCREEN_W - 2 * i, SCREEN_H - 2 * i, edgeColor);
    }

    // Draw "flip clock" base shelf line
    int shelfY = CLOCK_Y + CARD_H + 14;
    tft.drawFastHLine(CLOCK_X - 10, shelfY, 4 * CARD_W + 2 * CARD_GAP + PAIR_GAP + 20, 0x2104);
    tft.drawFastHLine(CLOCK_X - 10, shelfY + 1, 4 * CARD_W + 2 * CARD_GAP + PAIR_GAP + 20, 0x18C3);
}

// ============================================
// WiFi Connection
// ============================================
void connectWiFi() {
    Serial.print("Connecting to WiFi");
    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASS);

    int attempts = 0;
    while (WiFi.status() != WL_CONNECTED && attempts < 40) {
        delay(500);
        Serial.print(".");
        attempts++;
    }

    if (WiFi.status() == WL_CONNECTED) {
        Serial.println("\nWiFi connected: " + WiFi.localIP().toString());
    } else {
        Serial.println("\nWiFi connection failed - clock will show 00:00");
    }
}

// ============================================
// NTP Sync
// ============================================
void syncNTP() {
    configTime(GMT_OFFSET, DST_OFFSET, NTP_SERVER1, NTP_SERVER2);
    Serial.println("NTP time sync requested");

    // Wait for time to be set
    struct tm timeinfo;
    int retries = 0;
    while (!getLocalTime(&timeinfo) && retries < 10) {
        delay(500);
        retries++;
    }

    if (getLocalTime(&timeinfo)) {
        timeValid = true;
        Serial.printf("Time synced: %02d:%02d:%02d\n",
                       timeinfo.tm_hour, timeinfo.tm_min, timeinfo.tm_sec);
    } else {
        Serial.println("NTP sync failed");
    }
}

// ============================================
// Initialize Display
// ============================================
void initDisplay() {
    tft.init();
    tft.setRotation(1);  // Landscape: 320x240
    tft.fillScreen(COL_BG);

    // Turn on backlight
    pinMode(LCD_BL, OUTPUT);
    digitalWrite(LCD_BL, HIGH);
}

// ============================================
// Draw startup screen while connecting
// ============================================
void drawStartupScreen() {
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(COL_TEXT, COL_BG);
    tft.setTextFont(4);
    tft.drawString("FLIP CLOCK", SCREEN_W / 2, SCREEN_H / 2 - 20);
    tft.setTextFont(2);
    tft.setTextColor(COL_COLON, COL_BG);
    tft.drawString("Connecting to WiFi...", SCREEN_W / 2, SCREEN_H / 2 + 20);
}

// ============================================
// Draw initial clock face (all cards + colon)
// ============================================
void drawClockFace() {
    drawBackground();

    // Draw colon
    int colonX = getCardX(1) + CARD_W + (PAIR_GAP - PAIR_GAP) / 2;
    drawColon(getCardX(1) + CARD_W, CLOCK_Y);

    // Draw all 4 cards with initial value
    for (int i = 0; i < 4; i++) {
        drawCard(getCardX(i), CLOCK_Y, 0, true);
        prevDigits[i] = 0;
    }
}

// ============================================
// Update clock display
// ============================================
void updateClock() {
    struct tm timeinfo;

    if (!getLocalTime(&timeinfo)) {
        return;
    }

    int hour = timeinfo.tm_hour;
    int minute = timeinfo.tm_min;

    int digits[4] = {
        hour / 10,
        hour % 10,
        minute / 10,
        minute % 10
    };

    // Update only changed digits (with flip animation)
    for (int i = 0; i < 4; i++) {
        if (digits[i] != prevDigits[i]) {
            if (prevDigits[i] >= 0 && prevDigits[i] <= 9) {
                drawFlipTransition(getCardX(i), CLOCK_Y, prevDigits[i], digits[i]);
            } else {
                drawCard(getCardX(i), CLOCK_Y, digits[i], true);
            }
            prevDigits[i] = digits[i];
        }
    }
}

// ============================================
// Blink colon (visual heartbeat)
// ============================================
static bool colonVisible = true;
static unsigned long lastColonToggle = 0;

void updateColon() {
    unsigned long now = millis();
    if (now - lastColonToggle >= 1000) {
        lastColonToggle = now;
        colonVisible = !colonVisible;

        int colonBaseX = getCardX(1) + CARD_W;
        if (colonVisible) {
            drawColon(colonBaseX, CLOCK_Y);
        } else {
            // Erase colon area
            int dotR = 5;
            int topY = CLOCK_Y + CARD_H / 2 - 18;
            int botY = CLOCK_Y + CARD_H / 2 + 14;
            int centerX = colonBaseX + PAIR_GAP / 2;
            tft.fillCircle(centerX, topY, dotR, COL_BG);
            tft.fillCircle(centerX, botY, dotR, COL_BG);
        }
    }
}

// ============================================
// Setup
// ============================================
void setup() {
    Serial.begin(115200);
    delay(500);
    Serial.println("\n=== ESP32-S3 Flip Clock ===");

    initDisplay();
    drawStartupScreen();

    connectWiFi();
    syncNTP();

    drawClockFace();

    // Initial clock update
    updateClock();
}

// ============================================
// Main Loop
// ============================================
void loop() {
    updateClock();
    updateColon();

    // Re-sync NTP every 6 hours
    if (millis() - lastNtpAttempt > 6UL * 60 * 60 * 1000) {
        lastNtpAttempt = millis();
        if (WiFi.status() == WL_CONNECTED) {
            syncNTP();
        } else {
            // Try to reconnect
            connectWiFi();
            if (WiFi.status() == WL_CONNECTED) {
                syncNTP();
            }
        }
    }

    delay(100);  // ~10 Hz update rate
}
