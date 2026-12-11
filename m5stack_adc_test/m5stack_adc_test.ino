// M5Stack CoreS3 : G10 (M-Bus 2番ピン) のアナログ電圧を画面に表示する
//  - 大きな数字で電圧を表示
//  - 電圧に応じて色が変わるバー（緑 → 黄 → 赤）
//  - 直近約15秒の推移グラフ
//  - 最小値と最大値の表示（画面タッチでリセット）
//
// 必要なライブラリ: M5Unified（M5GFX も一緒に入ります）
// 入力は 0〜3.3V 以内にしてください。

#include <M5Unified.h>

// ---------- 設定 ----------
constexpr int   ADC_PIN     = 10;     // M-Bus 2番ピン = G10
constexpr float V_MAX       = 3.3f;   // 表示レンジの上限 [V]
constexpr float WARN_RATIO  = 0.9f;   // レンジのこの割合を超えたら "HIGH" を表示
constexpr int   AVG_N       = 16;     // 1回の測定で平均するサンプル数
constexpr int   INTERVAL_MS = 50;     // 更新間隔 [ms]

// ---------- 画面レイアウト (320x240) ----------
constexpr int W = 320, H = 240;
constexpr int BAR_X = 10, BAR_Y = 100, BAR_W = 300, BAR_H = 28;
constexpr int GRAPH_X = 10, GRAPH_Y = 145, GRAPH_W = 300, GRAPH_H = 90;

M5Canvas canvas(&M5.Display);   // ちらつき防止用のオフスクリーンバッファ

float history[GRAPH_W];
int   histIdx  = 0;
int   histCount = 0;
float vMin = 99.0f, vMax = -1.0f;

// 0.0〜1.0 の割合から色を作る（緑 → 黄 → 赤）
uint16_t levelColor(float ratio) {
  ratio = constrain(ratio, 0.0f, 1.0f);
  uint8_t r, g;
  if (ratio < 0.5f) { r = (uint8_t)(510 * ratio);          g = 255; }
  else              { r = 255; g = (uint8_t)(510 * (1.0f - ratio)); }
  return canvas.color565(r, g, 0);
}

// 平均をとった電圧 [V]
float readVoltage() {
  uint32_t sum = 0;
  for (int i = 0; i < AVG_N; i++) sum += analogReadMilliVolts(ADC_PIN);
  return sum / (float)AVG_N / 1000.0f;
}

int voltToGraphY(float v) {
  float r = constrain(v / V_MAX, 0.0f, 1.0f);
  return GRAPH_Y + GRAPH_H - 1 - (int)(r * (GRAPH_H - 2));
}

void draw(float v) {
  float ratio = v / V_MAX;
  uint16_t col = levelColor(ratio);

  canvas.fillScreen(TFT_BLACK);

  // --- 見出し ---
  canvas.setFont(&fonts::Font2);
  canvas.setTextColor(TFT_LIGHTGREY);
  canvas.setTextDatum(top_left);
  canvas.drawString("G10 ADC", 10, 4);
  canvas.setTextDatum(top_right);
  canvas.drawString("range 0 - " + String(V_MAX, 1) + " V", W - 10, 4);

  // --- 電圧の数値（7セグ風フォント） ---
  canvas.setFont(&fonts::Font7);
  canvas.setTextColor(col);
  canvas.setTextDatum(top_right);
  canvas.drawString(String(v, 3), 250, 26);
  canvas.setFont(&fonts::Font4);
  canvas.setTextDatum(bottom_left);
  canvas.drawString("V", 258, 74);

  if (ratio >= WARN_RATIO) {
    canvas.setFont(&fonts::Font2);
    canvas.setTextColor(TFT_BLACK, TFT_RED);
    canvas.setTextDatum(top_left);
    canvas.drawString(" HIGH ", 10, 40);
  }

  // --- 最小値と最大値 ---
  canvas.setFont(&fonts::Font2);
  canvas.setTextColor(TFT_DARKGREY);
  canvas.setTextDatum(top_left);
  canvas.drawString("min " + String(vMin, 3) + " V   max " + String(vMax, 3) + " V", 10, 80);
  canvas.setTextDatum(top_right);
  canvas.drawString("touch: reset", W - 10, 80);

  // --- バー ---
  int fillW = (int)(constrain(ratio, 0.0f, 1.0f) * (BAR_W - 2));
  canvas.fillRect(BAR_X + 1, BAR_Y + 1, fillW, BAR_H - 2, col);
  canvas.drawRect(BAR_X, BAR_Y, BAR_W, BAR_H, TFT_LIGHTGREY);
  canvas.setFont(&fonts::Font0);
  canvas.setTextColor(TFT_LIGHTGREY);
  canvas.setTextDatum(top_center);
  for (float t = 0.0f; t <= V_MAX + 0.001f; t += 0.5f) {
    int x = BAR_X + (int)(t / V_MAX * (BAR_W - 1));
    canvas.drawFastVLine(x, BAR_Y + BAR_H, 3, TFT_LIGHTGREY);
    if (fmodf(t, 1.0f) < 0.01f) canvas.drawString(String((int)t), x, BAR_Y + BAR_H + 4);
  }

  // --- 推移グラフ ---
  canvas.drawRect(GRAPH_X, GRAPH_Y, GRAPH_W, GRAPH_H, TFT_DARKGREY);
  for (int gv = 1; gv <= (int)V_MAX; gv++) {
    canvas.drawFastHLine(GRAPH_X + 1, voltToGraphY(gv), GRAPH_W - 2, 0x2104);
  }
  // 古い順に左から描く
  int start = (histCount < GRAPH_W) ? 0 : histIdx;
  int prevY = -1;
  for (int i = 0; i < histCount; i++) {
    float hv = history[(start + i) % GRAPH_W];
    int x = GRAPH_X + i;
    int y = voltToGraphY(hv);
    uint16_t c = levelColor(hv / V_MAX);
    if (prevY < 0) canvas.drawPixel(x, y, c);
    else           canvas.drawLine(x - 1, prevY, x, y, c);
    prevY = y;
  }

  canvas.pushSprite(0, 0);
}

void setup() {
  auto cfg = M5.config();
  M5.begin(cfg);
  M5.Display.setRotation(0);
  M5.Display.setBrightness(128);

  analogReadResolution(12);   // 減衰の初期値は 11dB（約 0〜3.1V を測定可能）

  canvas.setColorDepth(16);
  canvas.setPsram(true);      // CoreS3 の PSRAM に画面バッファを置く
  canvas.createSprite(W, H);
}

void loop() {
  M5.update();

  // 画面タッチで最小値と最大値をリセット
  if (M5.Touch.getCount() > 0 && M5.Touch.getDetail().wasPressed()) {
    vMin = 99.0f;
    vMax = -1.0f;
  }

  float v = readVoltage();
  if (v < vMin) vMin = v;
  if (v > vMax) vMax = v;

  history[histIdx] = v;
  histIdx = (histIdx + 1) % GRAPH_W;
  if (histCount < GRAPH_W) histCount++;

  draw(v);
  delay(INTERVAL_MS);
}
