#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClient.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <vector>

// =========================================================================
// Лёгкий MQTT 3.1.1 клиент + Home Assistant Auto-Discovery для Радио Wинегрет
// - Без внешних библиотек (работает на штатном WiFiClient, порт 1883 без TLS)
// - 0 байт DRAM и 0 нагрузки на CPU, когда MQTT выключен
// - Работает в фоновой задаче netBackgroundTask; команды выполняются в loop()
// =========================================================================

struct MqttConfig {
  bool     enabled     = false;
  String   host        = "";
  uint16_t port        = 1883;
  String   user        = "";
  String   pass        = "";
  String   baseTopic   = "winegret";
  bool     haDiscovery = true;
};

struct MqttStateSnap {
  bool   powerOn    = true;
  bool   paused     = false;
  bool   ampEnabled = false;
  bool   ampOn      = false;
  int    volume     = 10;
  int    brightPct  = 100;
  String mode       = "radio";
  String modeRu     = "Радио";
  String station    = "";
  String track      = "";
  int    rssi       = 0;
  float  chipTemp   = 0.0f;
  String fwVersion  = "";
  String ipAddr     = "";
  String deviceId   = "winegret";
};

struct MqttCmdItem {
  String subtopic;
  String payload;
};

class MqttHaClient {
public:
  MqttConfig cfg;
  volatile bool connected = false;
  String statusText = "Выключен";

  void begin() {
    if (!mtx_) mtx_ = xSemaphoreCreateMutex();
  }

  void setWeatherTopic(const String& t) {
    String nt = t;
    nt.trim();
    if (mtx_) xSemaphoreTake(mtx_, portMAX_DELAY);
    bool changed = (weatherTopic_ != nt);
    weatherTopic_ = nt;
    if (changed && connected && weatherTopic_.length() > 0) weatherSubPending_ = true;
    if (mtx_) xSemaphoreGive(mtx_);
  }

  void setConfig(const MqttConfig& newCfg) {
    if (mtx_) xSemaphoreTake(mtx_, portMAX_DELAY);
    cfg = newCfg;
    cfg.host.trim();
    cfg.baseTopic.trim();
    while (cfg.baseTopic.startsWith("/")) cfg.baseTopic.remove(0, 1);
    while (cfg.baseTopic.endsWith("/")) cfg.baseTopic.remove(cfg.baseTopic.length() - 1);
    if (cfg.baseTopic.isEmpty()) cfg.baseTopic = "winegret";
    if (cfg.port == 0) cfg.port = 1883;
    reconnectNow_ = true;
    if (!cfg.enabled) statusText = "Выключен";
    else if (cfg.host.isEmpty()) statusText = "Не указан адрес брокера";
    else statusText = "Подключение...";
    if (mtx_) xSemaphoreGive(mtx_);
  }

  void updateState(const MqttStateSnap& s, bool forcePublish = false) {
    if (mtx_) xSemaphoreTake(mtx_, portMAX_DELAY);
    bool changed = forcePublish ||
      (s.powerOn != snap_.powerOn) ||
      (s.paused != snap_.paused) ||
      (s.ampOn != snap_.ampOn) ||
      (s.ampEnabled != snap_.ampEnabled) ||
      (s.volume != snap_.volume) ||
      (s.brightPct != snap_.brightPct) ||
      (s.mode != snap_.mode) ||
      (s.station != snap_.station) ||
      (s.track != snap_.track);
    snap_ = s;
    if (changed) stateDirty_ = true;
    if (mtx_) xSemaphoreGive(mtx_);
  }

  bool popCommand(MqttCmdItem& out) {
    bool ok = false;
    if (mtx_) xSemaphoreTake(mtx_, portMAX_DELAY);
    if (!cmdQueue_.empty()) {
      out = cmdQueue_.front();
      cmdQueue_.erase(cmdQueue_.begin());
      ok = true;
    }
    if (mtx_) xSemaphoreGive(mtx_);
    return ok;
  }

  String getStatusText() {
    String res;
    if (mtx_) xSemaphoreTake(mtx_, portMAX_DELAY);
    res = statusText;
    if (mtx_) xSemaphoreGive(mtx_);
    return res;
  }

  // Вызывается периодически из netBackgroundTask (Core 1)
  void service() {
    MqttConfig localCfg;
    bool needReconn = false;
    if (mtx_) xSemaphoreTake(mtx_, portMAX_DELAY);
    localCfg = cfg;
    needReconn = reconnectNow_;
    reconnectNow_ = false;
    if (mtx_) xSemaphoreGive(mtx_);

    if (!localCfg.enabled || localCfg.host.isEmpty() || WiFi.status() != WL_CONNECTED) {
      if (cli_.connected() || connected) {
        sendDisconnect_();
        cli_.stop();
        connected = false;
      }
      setStatus_(!localCfg.enabled ? "Выключен" :
                 (localCfg.host.isEmpty() ? "Не указан адрес брокера" : "Ожидание Wi-Fi"));
      return;
    }

    if (needReconn && cli_.connected()) {
      sendDisconnect_();
      cli_.stop();
      connected = false;
    }

    const unsigned long now = millis();
    if (!cli_.connected()) {
      connected = false;
      if (!needReconn && lastConnectTryMs_ != 0 && (now - lastConnectTryMs_ < 15000UL)) {
        return;
      }
      lastConnectTryMs_ = now;
      if (!connectBroker_(localCfg)) {
        return;
      }
    }

    // Подписка на внешний топик погоды, если его изменили на лету
    String pendingWt;
    if (mtx_) xSemaphoreTake(mtx_, portMAX_DELAY);
    if (weatherSubPending_ && weatherTopic_.length() > 0) {
      pendingWt = weatherTopic_;
      weatherSubPending_ = false;
    }
    if (mtx_) xSemaphoreGive(mtx_);
    if (pendingWt.length() > 0) subscribe_(pendingWt);

    // Чтение входящих пакетов без блокировки
    readIncoming_(localCfg);
    if (!cli_.connected()) {
      connected = false;
      setStatus_("Соединение разорвано");
      return;
    }

    // Keep-Alive PINGREQ каждые 20 сек
    if (now - lastPingSentMs_ >= 20000UL) {
      uint8_t ping[2] = { 0xC0, 0x00 };
      if (cli_.write(ping, 2) == 2) {
        lastPingSentMs_ = now;
      } else {
        cli_.stop();
        connected = false;
        setStatus_("Потеря связи с брокером");
        return;
      }
    }
    if (now - lastRxMs_ >= 55000UL) {
      cli_.stop();
      connected = false;
      setStatus_("Таймаут keep-alive");
      return;
    }

    // Публикация состояния при изменении (не чаще раза в 450 мс) или раз в 30 сек
    bool dirty = false;
    MqttStateSnap s;
    if (mtx_) xSemaphoreTake(mtx_, portMAX_DELAY);
    dirty = stateDirty_;
    s = snap_;
    if (mtx_) xSemaphoreGive(mtx_);

    if ((dirty && (now - lastStatePubMs_ >= 450UL)) || (now - lastStatePubMs_ >= 30000UL)) {
      if (mtx_) xSemaphoreTake(mtx_, portMAX_DELAY);
      stateDirty_ = false;
      if (mtx_) xSemaphoreGive(mtx_);
      publishState_(localCfg, s);
      lastStatePubMs_ = now;
    }
  }

private:
  WiFiClient cli_;
  SemaphoreHandle_t mtx_ = nullptr;
  MqttStateSnap snap_;
  std::vector<MqttCmdItem> cmdQueue_;
  String weatherTopic_ = "";
  bool weatherSubPending_ = false;
  bool reconnectNow_ = false;
  bool stateDirty_   = false;
  uint16_t pktId_    = 1;
  unsigned long lastConnectTryMs_ = 0;
  unsigned long lastPingSentMs_   = 0;
  unsigned long lastRxMs_         = 0;
  unsigned long lastStatePubMs_   = 0;

  void setStatus_(const String& s) {
    if (mtx_) xSemaphoreTake(mtx_, portMAX_DELAY);
    statusText = s;
    if (mtx_) xSemaphoreGive(mtx_);
  }

  static String escJson_(const String& s) {
    String out;
    out.reserve(s.length() + 8);
    for (size_t i = 0; i < s.length(); ++i) {
      char c = s[i];
      if (c == '\\') out += "\\\\";
      else if (c == '"') out += "\\\"";
      else if (c == '\n') out += "\\n";
      else if (c == '\r') continue;
      else if ((uint8_t)c >= 0x20) out += c;
    }
    return out;
  }

  static void appendUtf8Str_(std::vector<uint8_t>& buf, const String& s) {
    uint16_t len = (uint16_t)min((size_t)65535, (size_t)s.length());
    buf.push_back((uint8_t)(len >> 8));
    buf.push_back((uint8_t)(len & 0xFF));
    for (uint16_t i = 0; i < len; ++i) buf.push_back((uint8_t)s[i]);
  }

  static void encodeRemLen_(std::vector<uint8_t>& hdr, size_t len) {
    do {
      uint8_t b = (uint8_t)(len % 128);
      len /= 128;
      if (len > 0) b |= 0x80;
      hdr.push_back(b);
    } while (len > 0);
  }

  bool writePacket_(uint8_t firstByte, const std::vector<uint8_t>& body) {
    if (!cli_.connected()) return false;
    std::vector<uint8_t> hdr;
    hdr.reserve(5);
    hdr.push_back(firstByte);
    encodeRemLen_(hdr, body.size());
    if (cli_.write(hdr.data(), hdr.size()) != hdr.size()) return false;
    if (!body.empty()) {
      size_t sent = 0;
      while (sent < body.size()) {
        size_t chunk = min((size_t)512, body.size() - sent);
        size_t w = cli_.write(body.data() + sent, chunk);
        if (w == 0) return false;
        sent += w;
      }
    }
    return true;
  }

  bool publish_(const String& topic, const String& payload, bool retain = false) {
    std::vector<uint8_t> body;
    body.reserve(2 + topic.length() + payload.length());
    appendUtf8Str_(body, topic);
    for (size_t i = 0; i < payload.length(); ++i) body.push_back((uint8_t)payload[i]);
    return writePacket_(retain ? 0x31 : 0x30, body);
  }

  bool subscribe_(const String& filter) {
    std::vector<uint8_t> body;
    uint16_t id = ++pktId_;
    if (id == 0) id = ++pktId_;
    body.push_back((uint8_t)(id >> 8));
    body.push_back((uint8_t)(id & 0xFF));
    appendUtf8Str_(body, filter);
    body.push_back(0x00); // QoS 0
    return writePacket_(0x82, body);
  }

  void sendDisconnect_() {
    if (cli_.connected()) {
      uint8_t d[2] = { 0xE0, 0x00 };
      cli_.write(d, 2);
      cli_.flush();
    }
  }

  bool connectBroker_(const MqttConfig& c) {
    setStatus_("Подключение к " + c.host + ":" + String(c.port) + "...");
    cli_.stop();
    cli_.setTimeout(1);
    if (!cli_.connect(c.host.c_str(), c.port, 450)) {
      setStatus_("Нет связи с " + c.host + ":" + String(c.port));
      return false;
    }

    MqttStateSnap s;
    if (mtx_) xSemaphoreTake(mtx_, portMAX_DELAY);
    s = snap_;
    if (mtx_) xSemaphoreGive(mtx_);

    String clientId = s.deviceId.length() ? s.deviceId : "winegret_esp32";
    String willTopic = c.baseTopic + "/availability";
    String willMsg   = "offline";

    uint8_t flags = 0x02 | 0x04 | 0x20; // CleanSession | WillFlag | WillRetain
    if (c.user.length() > 0) flags |= 0x80;
    if (c.pass.length() > 0) flags |= 0x40;

    std::vector<uint8_t> body;
    body.reserve(128);
    // Protocol Name "MQTT", Level 4 (3.1.1)
    body.push_back(0x00); body.push_back(0x04);
    body.push_back('M'); body.push_back('Q'); body.push_back('T'); body.push_back('T');
    body.push_back(0x04);
    body.push_back(flags);
    body.push_back(0x00); body.push_back(45); // KeepAlive 45s
    appendUtf8Str_(body, clientId);
    appendUtf8Str_(body, willTopic);
    appendUtf8Str_(body, willMsg);
    if (c.user.length() > 0) appendUtf8Str_(body, c.user);
    if (c.pass.length() > 0) appendUtf8Str_(body, c.pass);

    if (!writePacket_(0x10, body)) {
      cli_.stop();
      setStatus_("Ошибка отправки CONNECT");
      return false;
    }

    // Ждём CONNACK (до 800 мс)
    unsigned long deadline = millis() + 800UL;
    while (cli_.connected() && cli_.available() < 4 && millis() < deadline) {
      vTaskDelay(pdMS_TO_TICKS(10));
    }
    if (cli_.available() < 4) {
      cli_.stop();
      setStatus_("Нет ответа CONNACK");
      return false;
    }
    uint8_t ack[4];
    cli_.readBytes(ack, 4);
    if (ack[0] != 0x20 || ack[1] != 0x02 || ack[3] != 0x00) {
      cli_.stop();
      if (ack[3] == 4 || ack[3] == 5) setStatus_("Ошибка авторизации (логин/пароль)");
      else setStatus_("Брокер отклонил подключение (код " + String(ack[3]) + ")");
      return false;
    }

    connected = true;
    lastRxMs_ = millis();
    lastPingSentMs_ = millis();
    setStatus_("Подключён к " + c.host + ":" + String(c.port));

    publish_(willTopic, "online", true);
    subscribe_(c.baseTopic + "/cmd/#");
    String wt;
    if (mtx_) xSemaphoreTake(mtx_, portMAX_DELAY);
    wt = weatherTopic_;
    weatherSubPending_ = false;
    if (mtx_) xSemaphoreGive(mtx_);
    if (wt.length() > 0) subscribe_(wt);

    if (c.haDiscovery) {
      publishHaDiscovery_(c, s);
    }
    publishState_(c, s);
    lastStatePubMs_ = millis();
    return true;
  }

  void readIncoming_(const MqttConfig& c) {
    while (cli_.available() >= 2) {
      int b0 = cli_.read();
      if (b0 < 0) break;
      lastRxMs_ = millis();

      // Декодируем Remaining Length
      size_t remLen = 0;
      size_t mult = 1;
      bool lenOk = false;
      for (int i = 0; i < 4; ++i) {
        unsigned long dl = millis() + 150UL;
        while (!cli_.available() && cli_.connected() && millis() < dl) vTaskDelay(1);
        int eb = cli_.read();
        if (eb < 0) break;
        remLen += (size_t)(eb & 0x7F) * mult;
        if ((eb & 0x80) == 0) { lenOk = true; break; }
        mult *= 128;
      }
      if (!lenOk) break;

      uint8_t ptype = (uint8_t)(b0 >> 4);
      if (remLen > 1024) {
        // Слишком большой входящий пакет — безопасно пропускаем
        size_t skip = remLen;
        uint8_t tmp[64];
        while (skip > 0 && cli_.connected()) {
          size_t n = min(skip, sizeof(tmp));
          size_t r = cli_.readBytes(tmp, n);
          if (r == 0) break;
          skip -= r;
        }
        continue;
      }

      std::vector<uint8_t> buf(remLen);
      size_t got = 0;
      unsigned long dl = millis() + 300UL;
      while (got < remLen && cli_.connected() && millis() < dl) {
        if (cli_.available()) {
          size_t r = cli_.readBytes(buf.data() + got, remLen - got);
          got += r;
        } else {
          vTaskDelay(1);
        }
      }
      if (got < remLen) break;

      if (ptype == 3 && remLen >= 2) { // PUBLISH
        uint16_t tlen = ((uint16_t)buf[0] << 8) | buf[1];
        if (2 + tlen <= remLen) {
          String topic;
          topic.reserve(tlen);
          for (uint16_t i = 0; i < tlen; ++i) topic += (char)buf[2 + i];
          uint8_t qos = (b0 >> 1) & 0x03;
          size_t pOff = 2 + tlen + (qos > 0 ? 2 : 0);
          String payload;
          if (pOff < remLen) {
            payload.reserve(remLen - pOff);
            for (size_t i = pOff; i < remLen; ++i) payload += (char)buf[i];
          }
          String prefix = c.baseTopic + "/cmd/";
          String wt;
          if (mtx_) xSemaphoreTake(mtx_, portMAX_DELAY);
          wt = weatherTopic_;
          if (mtx_) xSemaphoreGive(mtx_);
          if (wt.length() > 0 && topic == wt) {
            if (mtx_) xSemaphoreTake(mtx_, portMAX_DELAY);
            if (cmdQueue_.size() < 12) {
              cmdQueue_.push_back({ "__weather", payload });
            }
            if (mtx_) xSemaphoreGive(mtx_);
          } else if (topic.startsWith(prefix)) {
            String sub = topic.substring(prefix.length());
            if (mtx_) xSemaphoreTake(mtx_, portMAX_DELAY);
            if (cmdQueue_.size() < 12) {
              cmdQueue_.push_back({ sub, payload });
            }
            if (mtx_) xSemaphoreGive(mtx_);
          }
        }
      }
    }
  }

  void publishState_(const MqttConfig& c, const MqttStateSnap& s) {
    String nowPlaying = s.station;
    if (s.track.length() > 0 && s.track != "—") {
      if (nowPlaying.length() > 0) nowPlaying += " — ";
      nowPlaying += s.track;
    }
    if (nowPlaying.isEmpty()) nowPlaying = s.powerOn ? s.modeRu : "Ждущий режим";

    String j;
    j.reserve(384);
    j += "{";
    j += "\"power\":\"" + String(s.powerOn ? "ON" : "OFF") + "\",";
    j += "\"paused\":" + String(s.paused ? "true" : "false") + ",";
    j += "\"amp\":\"" + String(s.ampOn ? "ON" : "OFF") + "\",";
    j += "\"volume\":" + String(s.volume) + ",";
    j += "\"brightness\":" + String(s.brightPct) + ",";
    j += "\"mode\":\"" + escJson_(s.mode) + "\",";
    j += "\"mode_ru\":\"" + escJson_(s.modeRu) + "\",";
    j += "\"station\":\"" + escJson_(s.station) + "\",";
    j += "\"track\":\"" + escJson_(s.track) + "\",";
    j += "\"now_playing\":\"" + escJson_(nowPlaying) + "\",";
    j += "\"rssi\":" + String(s.rssi) + ",";
    j += "\"temp\":" + String(s.chipTemp, 1);
    j += "}";

    publish_(c.baseTopic + "/state", j, true);
  }

  void publishHaEntity_(const String& component, const String& objId, const String& devBlock,
                        const String& availTopic, const String& extraJson) {
    String topic = "homeassistant/" + component + "/" + objId + "/config";
    String p;
    p.reserve(512);
    p += "{";
    p += "\"uniq_id\":\"" + objId + "\",";
    p += "\"avty_t\":\"" + availTopic + "\",";
    p += extraJson;
    p += ",\"dev\":" + devBlock;
    p += "}";
    publish_(topic, p, true);
  }

  void publishHaDiscovery_(const MqttConfig& c, const MqttStateSnap& s) {
    String id = s.deviceId.length() ? s.deviceId : "winegret";
    String stTopic = c.baseTopic + "/state";
    String avTopic = c.baseTopic + "/availability";
    String cmdBase = c.baseTopic + "/cmd/";

    String dev;
    dev.reserve(220);
    dev += "{\"ids\":[\"" + id + "\"],\"name\":\"Радио Wинегрет\",\"mf\":\"DIY ESP32-S3\",\"mdl\":\"Wi-Fi Radio\"";
    if (s.fwVersion.length()) dev += ",\"sw\":\"" + escJson_(s.fwVersion) + "\"";
    if (s.ipAddr.length()) dev += ",\"cu\":\"http://" + s.ipAddr + "/\"";
    dev += "}";

    // 1. Питание (Standby)
    publishHaEntity_("switch", id + "_power", dev, avTopic,
      "\"name\":\"Питание\",\"ic\":\"mdi:radio\",\"stat_t\":\"" + stTopic +
      "\",\"val_tpl\":\"{{ value_json.power }}\",\"cmd_t\":\"" + cmdBase + "power\",\"pl_on\":\"ON\",\"pl_off\":\"OFF\"");

    // 2. Усилитель (если включён в пинах)
    if (s.ampEnabled) {
      publishHaEntity_("switch", id + "_amp", dev, avTopic,
        "\"name\":\"Усилитель\",\"ic\":\"mdi:amplifier\",\"stat_t\":\"" + stTopic +
        "\",\"val_tpl\":\"{{ value_json.amp }}\",\"cmd_t\":\"" + cmdBase + "amp\",\"pl_on\":\"ON\",\"pl_off\":\"OFF\"");
    }

    // 3. Громкость (0..21)
    publishHaEntity_("number", id + "_volume", dev, avTopic,
      "\"name\":\"Громкость\",\"ic\":\"mdi:volume-high\",\"stat_t\":\"" + stTopic +
      "\",\"val_tpl\":\"{{ value_json.volume }}\",\"cmd_t\":\"" + cmdBase +
      "volume\",\"min\":0,\"max\":21,\"step\":1,\"mode\":\"slider\"");

    // 4. Яркость экрана (10..100%)
    publishHaEntity_("number", id + "_bright", dev, avTopic,
      "\"name\":\"Яркость экрана\",\"ic\":\"mdi:brightness-6\",\"stat_t\":\"" + stTopic +
      "\",\"val_tpl\":\"{{ value_json.brightness }}\",\"cmd_t\":\"" + cmdBase +
      "brightness\",\"min\":10,\"max\":100,\"step\":5,\"unit_of_meas\":\"%\",\"mode\":\"slider\"");

    // 5. Источник
    publishHaEntity_("select", id + "_mode", dev, avTopic,
      "\"name\":\"Источник\",\"ic\":\"mdi:playlist-music\",\"stat_t\":\"" + stTopic +
      "\",\"val_tpl\":\"{{ value_json.mode_ru }}\",\"cmd_t\":\"" + cmdBase +
      "mode\",\"ops\":[\"Радио\",\"Яндекс\",\"Облако\",\"SD / USB\",\"Подкасты\",\"Книга в ухе\",\"Аудиокниги\",\"Старое радио\",\"Торрент\"]");

    // 6-8. Кнопки управления
    publishHaEntity_("button", id + "_pause", dev, avTopic,
      "\"name\":\"Пауза / Пуск\",\"ic\":\"mdi:play-pause\",\"cmd_t\":\"" + cmdBase + "play_pause\",\"pl_prs\":\"1\"");
    publishHaEntity_("button", id + "_next", dev, avTopic,
      "\"name\":\"Следующий\",\"ic\":\"mdi:skip-next\",\"cmd_t\":\"" + cmdBase + "next\",\"pl_prs\":\"1\"");
    publishHaEntity_("button", id + "_prev", dev, avTopic,
      "\"name\":\"Предыдущий\",\"ic\":\"mdi:skip-previous\",\"cmd_t\":\"" + cmdBase + "prev\",\"pl_prs\":\"1\"");

    // 9-11. Сенсоры
    publishHaEntity_("sensor", id + "_now", dev, avTopic,
      "\"name\":\"Сейчас играет\",\"ic\":\"mdi:music-note\",\"stat_t\":\"" + stTopic +
      "\",\"val_tpl\":\"{{ value_json.now_playing }}\"");
    publishHaEntity_("sensor", id + "_temp", dev, avTopic,
      "\"name\":\"Температура чипа\",\"dev_cla\":\"temperature\",\"unit_of_meas\":\"°C\",\"stat_t\":\"" + stTopic +
      "\",\"val_tpl\":\"{{ value_json.temp }}\"");
    publishHaEntity_("sensor", id + "_rssi", dev, avTopic,
      "\"name\":\"Wi-Fi сигнал\",\"dev_cla\":\"signal_strength\",\"unit_of_meas\":\"dBm\",\"stat_t\":\"" + stTopic +
      "\",\"val_tpl\":\"{{ value_json.rssi }}\"");
  }
};
