#include <M5Unified.h>
#include <Wire.h>
#include <WiFi.h>
#include <LittleFS.h>
#include <algorithm>
#include "aquestalk.h"

// WiFi設定（ご自身の環境に合わせて変更してください）
const char* ssid = "LineA";
const char* password = "pass2525";

// NTP設定
const char* ntpServer = "ntp.nict.jp";
const long gmtOffset_sec = 9 * 3600;  // JST (UTC+9)
const int daylightOffset_sec = 0;
const int timeOffset_min = 3;  // 現在時刻に加算する分数

// 時刻表データ構造体
struct TrainEntry {
  int hour;
  int minute;
  String description;
};

// 時刻表データ（最大500件を想定）
std::vector<TrainEntry> timetable;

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

/// 時刻表データを読み込む
bool loadTimetable() {
  if (!LittleFS.begin(true)) {
    M5.Log.println("LittleFS Mount Failed");
    return false;
  }

  File file = LittleFS.open("/timetable.txt", "r");
  if (!file) {
    M5.Log.println("Failed to open timetable.txt");
    return false;
  }

  timetable.clear();
  while (file.available()) {
    String line = file.readStringUntil('\n');
    line.trim();
    if (line.length() == 0) continue;

    // "HH:MM 説明" の形式をパース
    int colonPos = line.indexOf(':');
    if (colonPos > 0) {
      int hour = line.substring(0, colonPos).toInt();
      int spacePos = line.indexOf(' ', colonPos);
      if (spacePos > 0) {
        int minute = line.substring(colonPos + 1, spacePos).toInt();
        String description = line.substring(spacePos + 1);
        description.trim();

        TrainEntry entry;
        entry.hour = hour;
        entry.minute = minute;
        entry.description = description;
        timetable.push_back(entry);
      }
    }
  }
  file.close();
  M5.Log.printf("Loaded %d train entries\n", timetable.size());
  return timetable.size() > 0;
}

/// 列車種別をローマ字化
String trainToRomaji(String description) {
  String result = "";

  // 種別の変換
  if (description.indexOf("特別快速") >= 0) {
    result += "tokubetsukaisoku ";
  } else if (description.indexOf("通勤快速") >= 0) {
    result += "tsuukinkaisoku ";
  } else if (description.indexOf("快速") >= 0) {
    result += "kaisoku ";
  } else if (description.indexOf("普通") >= 0) {
    result += "futsuu ";
  }

  // 行き先の変換
  if (description.indexOf("川越") >= 0) {
    result += "kawagoeiki ";
  } else if (description.indexOf("池袋") >= 0) {
    result += "ikebukuroiki ";
  } else if (description.indexOf("大宮") >= 0) {
    result += "oomiyaiki ";
  } else if (description.indexOf("赤羽") >= 0) {
    result += "akabaneiki ";
  } else if (description.indexOf("高崎") >= 0) {
    result += "takasakiiki ";
  } else if (description.indexOf("宇都宮") >= 0) {
    result += "utsunomiyaiki ";
  } else if (description.indexOf("籠原") >= 0) {
    result += "kagoharaiki ";
  } else if (description.indexOf("小金井") >= 0) {
    result += "koganeiiki ";
  } else if (description.indexOf("古河") >= 0) {
    result += "kogaiki ";
  } else if (description.indexOf("武蔵浦和") >= 0) {
    result += "musashiurawaiki ";
  } else if (description.indexOf("前橋") >= 0) {
    result += "maebashiiki ";
  } else if (description.indexOf("新宿") >= 0) {
    result += "shinjukuiki ";
  }

  // 路線名の変換
  if (description.indexOf("ＪＲ山手線") >= 0 || description.indexOf("JR山手線") >= 0) {
    result += "yamanotesen";
  } else if (description.indexOf("ＪＲ埼京線") >= 0 || description.indexOf("JR埼京線") >= 0) {
    result += "saikyousen";
  } else if (description.indexOf("ＪＲ湘南新宿ライン") >= 0 || description.indexOf("JR湘南新宿ライン") >= 0) {
    result += "shounannshinjukurain";
  }

  return result;
}

/// 山手線かどうかを判定
bool isYamanote(const TrainEntry& train) {
  return train.description.indexOf("ＪＲ山手線") >= 0 ||
         train.description.indexOf("JR山手線") >= 0;
}

/// 山手線の次のN本を取得
std::vector<TrainEntry> findNextYamanoteTrains(int currentTime, int count) {
  std::vector<TrainEntry> result;
  for (size_t i = 0; i < timetable.size() && result.size() < count; i++) {
    int trainTime = timetable[i].hour * 60 + timetable[i].minute;
    if (trainTime > currentTime && isYamanote(timetable[i])) {
      result.push_back(timetable[i]);
    }
  }
  return result;
}

/// 山手線以外の次のN本を取得
std::vector<TrainEntry> findNextOtherTrains(int currentTime, int count) {
  std::vector<TrainEntry> result;
  for (size_t i = 0; i < timetable.size() && result.size() < count; i++) {
    int trainTime = timetable[i].hour * 60 + timetable[i].minute;
    if (trainTime > currentTime && !isYamanote(timetable[i])) {
      result.push_back(timetable[i]);
    }
  }
  return result;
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

/// 時刻を日本語ローマ字に変換する
String timeToRomaji(int hour, int minute) {
  String s = "";

  // 時
  if (hour > 0) {
    s += toRomaji((float)hour);
    s += "ji";
  } else {
    s += "reiji";  // 0時
  }

  // 分
  if (minute > 0) {
    // 分の音便変化に対応
    int min = minute;
    if (min == 1 || min == 3 || min == 4 || min == 6 || min == 8 || min == 10 ||
        min == 30) {
      s += toRomaji((float)min);
      s += "pun";
    } else if (min % 10 == 1 || min % 10 == 3 || min % 10 == 6 || min % 10 == 8) {
      s += toRomaji((float)min);
      s += "pun";
    } else {
      s += toRomaji((float)min);
      s += "fun";
    }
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

  // 時刻表データを読み込む
  bool timetableLoaded = loadTimetable();

  // WiFi接続
  M5.Log.println("Connecting to WiFi...");
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    M5.Log.print(".");
  }
  M5.Log.println("\nWiFi connected");

  // NTP時刻同期
  configTime(gmtOffset_sec, daylightOffset_sec, ntpServer);
  M5.Log.println("Waiting for NTP time sync...");
  struct tm timeinfo;
  if (!getLocalTime(&timeinfo)) {
    M5.Log.println("Failed to obtain time");
  } else {
    M5.Log.println("Time synchronized");
  }

  // 起動メッセージと時刻表ファイルの確認結果を通知
  playAquesTalk("kido-shima'_shita.");
  waitAquesTalk();  if (!timetableLoaded) {
    playAquesTalk("jikokuhyoufairuganomisukaranaiyo.");
    waitAquesTalk();
  } else {
    String message = "jikokuhyouwo ";
    message += toRomaji((float)timetable.size());
    message += "ken yomikomimashita.";
    playAquesTalk(message.c_str());
    waitAquesTalk();
  }
}

void loop() {
  // Make sure to call update as fast as possible
  M5.update();

  if (M5.BtnA.wasPressed()) {
    M5.Log.println("A pressed");

    // 現在時刻を取得して3分加算
    struct tm timeinfo;
    if (getLocalTime(&timeinfo)) {
      int hour = timeinfo.tm_hour;
      int minute = timeinfo.tm_min + timeOffset_min;
      if (minute >= 60) {
        hour++;
        minute -= 60;
      }
      if (hour >= 24) {
        hour -= 24;
      }
      M5.Log.printf("Current time (with offset): %02d:%02d\n", hour, minute);
      int currentTime = hour * 60 + minute;

      // 山手線から2本、山手線以外から2本取得
      std::vector<TrainEntry> yamanoteTrains = findNextYamanoteTrains(currentTime, 2);
      std::vector<TrainEntry> otherTrains = findNextOtherTrains(currentTime, 2);

      // 4本を結合
      std::vector<TrainEntry> allTrains;
      allTrains.insert(allTrains.end(), yamanoteTrains.begin(), yamanoteTrains.end());
      allTrains.insert(allTrains.end(), otherTrains.begin(), otherTrains.end());

      if (allTrains.size() == 0) {
        M5.Log.println("No train found");
        playAquesTalk("denshaganomisukaranaiyo");
        waitAquesTalk();
        return;
      }

      // 山手線は発車時刻+4分で比較してソート
      std::sort(allTrains.begin(), allTrains.end(), [](const TrainEntry& a, const TrainEntry& b) {
        int timeA = a.hour * 60 + a.minute;
        int timeB = b.hour * 60 + b.minute;

        // 山手線の場合は4分加算
        if (isYamanote(a)) timeA += 4;
        if (isYamanote(b)) timeB += 4;

        return timeA < timeB;
      });

      // 4列車を順に読み上げ
      for (size_t i = 0; i < allTrains.size(); i++) {
        M5.Log.printf("Train %d: %02d:%02d %s\n", i + 1, allTrains[i].hour,
                      allTrains[i].minute, allTrains[i].description.c_str());

        String read_str = "";
        read_str += timeToRomaji(allTrains[i].hour, allTrains[i].minute);
        read_str += "hatsu, ";
        read_str += trainToRomaji(allTrains[i].description);

        M5.Log.printf("Speaking: %s\n", read_str.c_str());
        playAquesTalk(read_str.c_str());
        waitAquesTalk();
        delay(500);  // 列車間に少し間を空ける
      }
    } else {
      M5.Log.println("Failed to get time");
      playAquesTalk("jikangatorenaiyo");
      waitAquesTalk();
    }
  }
  delay(100);
}

