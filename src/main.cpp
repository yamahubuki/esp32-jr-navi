#include <M5Unified.h>
#include <Wire.h>
#include "aquestalk.h"

uint32_t tsLastReport = 0;
static constexpr uint8_t LEN_FRAME = 32;

static uint32_t workbuf[AQ_SIZE_WORKBUF];
static TaskHandle_t task_handle = nullptr;
volatile bool is_talking = false;

static void talk_task(void*) {
  int16_t wav[3][LEN_FRAME];
  int tri_index = 0;
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);  // wait notify
    while (is_talking) {
      uint16_t len;
      if (CAqTkPicoF_SyntheFrame(wav[tri_index], &len)) {
        is_talking = false;
        break;
      }
      //   M5.Log.println("Playing frame...");
      M5.Speaker.playRaw(wav[tri_index], len, 8000, false, 1);
      tri_index = tri_index < 2 ? tri_index + 1 : 0;
      vTaskDelay(4);  // yield to other task
    }
  }
}

/// 音声再生の終了を待機する;
static void waitAquesTalk(void) {
  while (is_talking) {
    vTaskDelay(1);
  }
}

/// 音声再生を停止する;
static void stopAquesTalk(void) {
  if (is_talking) {
    is_talking = false;
    vTaskDelay(1);
  }
}

/// 音声再生を開始する。(再生中の場合は中断して新たな音声再生を開始する) ;
static void playAquesTalk(const char* koe) {
  stopAquesTalk();

  M5.Log.printf("Play:%s\n", koe);

  int iret = CAqTkPicoF_SetKoe((const uint8_t*)koe, 100, 0xFFu);
  if (iret) {
    M5.Log.println("ERR:CAqTkPicoF_SetKoe");
  }

  is_talking = true;
  xTaskNotifyGive(task_handle);
}

String toRomaji(float value) {
  long val10 = (long)(value * 10 + 0.5);
  int num = val10 / 10;
  int dec = val10 % 10;

  if (num == 0 && dec == 0) return "zero";
  if (num >= 1000) return "sen";  // 簡易的な上限

  String s = "";

  // 100の位
  int h = num / 100;
  if (h > 0) {
    if (h == 3)
      s += "sanbyaku";
    else if (h == 6)
      s += "roppyaku";
    else if (h == 8)
      s += "happyaku";
    else {
      if (h != 1) {
        const char* d[] = {"",   "", "ni",   "", "yon",
                           "go", "", "nana", "", "kyuu"};
        s += d[h];
      }
      s += "hyaku";
    }
  }
  num %= 100;

  // 10の位
  int t = num / 10;
  if (t > 0) {
    if (t != 1) {
      const char* d[] = {"",   "",     "ni",   "san",   "yon",
                         "go", "roku", "nana", "hachi", "kyuu"};
      s += d[t];
    }
    s += "jyuu";
  }
  num %= 10;

  // 1の位
  if (num > 0) {
    const char* d[] = {"",   "ichi", "ni",   "san",   "yon",
                       "go", "roku", "nana", "hachi", "kyuu"};
    s += d[num];
  }

  // 小数点以下
  if (dec > 0) {
    s += "ten";
    const char* d[] = {"",   "ichi", "ni",   "san",   "yon",
                       "go", "roku", "nana", "hachi", "kyuu"};
    s += d[dec];
  }

  return s;
}

void setup() {
  M5.begin();
  M5.Speaker.begin();
  M5.Speaker.setVolume(128);
  xTaskCreateUniversal(talk_task, "talk_task", 4096, nullptr, 1, &task_handle,
                       APP_CPU_NUM);
  int iret = CAqTkPicoF_Init(workbuf, LEN_FRAME, nullptr);
  if (iret) {
    M5.Log.println("ERR:CAqTkPicoF_Init");
  }
  playAquesTalk("kido-shima'_shita.");
  waitAquesTalk();
}

void loop() {
  // Make sure to call update as fast as possible
  M5.update();

  if (M5.BtnA.wasPressed()) {
    M5.Log.println("A pressed");
    String read_str = toRomaji(13.0);
    playAquesTalk(read_str.c_str());
    waitAquesTalk();
  }
  delay(100);
}

