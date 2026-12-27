#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <HTTPClient.h>
#include <WebServer.h>
#include <vector>

// =========================================================================
// Лёгкий DLNA: Клиент (DMS — медиасерверы в LAN) + Рендерер (DMR — приём со смартфона)
// - Без сторонних библиотек, чистый HTTP/UDP (без TLS, не тратит DRAM)
// - Когда DMR выключен: 0 сокетов и 0 нагрузки на CPU
// =========================================================================

struct DlnaServer {
  String name;
  String baseUrl;
  String controlUrl;
  String location;
};

struct DlnaEntry {
  bool   isFolder = false;
  String id;
  String title;
  String url;
  String coverUrl;
};

enum DlnaDmrAction : uint8_t {
  DLNA_ACT_NONE = 0,
  DLNA_ACT_PLAY_URL,
  DLNA_ACT_PLAY,
  DLNA_ACT_PAUSE,
  DLNA_ACT_STOP,
  DLNA_ACT_VOLUME
};

struct DlnaDmrCmd {
  DlnaDmrAction act = DLNA_ACT_NONE;
  String url;
  String title;
  String coverUrl;
  int    volPct = -1;
};

class DlnaManager {
public:
  bool dmrEnabled = false;
  std::vector<DlnaServer> servers;
  std::vector<DlnaEntry>  entries;
  String lastError;
  String activeDmrUri;
  String activeDmrTitle;

  void begin(const String& devUuid) {
    uuid_ = devUuid.length() ? devUuid : "winegret-esp32s3-0001";
    if (!mtx_) mtx_ = xSemaphoreCreateMutex();
  }

  void setDmrEnabled(bool en) {
    dmrEnabled = en;
    if (!en && udpStarted_) {
      udp_.stop();
      udpStarted_ = false;
    }
  }

  // Вызывается в netBackgroundTask: отвечает на SSDP M-SEARCH для DMR
  void serviceDmr() {
    if (!dmrEnabled || WiFi.status() != WL_CONNECTED) {
      if (udpStarted_) { udp_.stop(); udpStarted_ = false; }
      return;
    }
    if (!udpStarted_) {
      if (udp_.beginMulticast(IPAddress(239, 255, 255, 250), 1900)) {
        udpStarted_ = true;
      } else {
        return;
      }
    }
    int pktLen = udp_.parsePacket();
    if (pktLen <= 0) return;
    char buf[512];
    int n = udp_.read(buf, min(pktLen, (int)sizeof(buf) - 1));
    if (n <= 0) return;
    buf[n] = '\0';
    String req(buf);
    if (req.indexOf("M-SEARCH") < 0) return;

    String st;
    if (req.indexOf("urn:schemas-upnp-org:device:MediaRenderer:1") >= 0)
      st = "urn:schemas-upnp-org:device:MediaRenderer:1";
    else if (req.indexOf("urn:schemas-upnp-org:service:AVTransport:1") >= 0)
      st = "urn:schemas-upnp-org:service:AVTransport:1";
    else if (req.indexOf("upnp:rootdevice") >= 0)
      st = "upnp:rootdevice";
    else if (req.indexOf("ssdp:all") >= 0)
      st = "urn:schemas-upnp-org:device:MediaRenderer:1";
    else
      return;

    String ip = WiFi.localIP().toString();
    String resp;
    resp.reserve(320);
    resp += "HTTP/1.1 200 OK\r\n";
    resp += "CACHE-CONTROL: max-age=1800\r\n";
    resp += "EXT:\r\n";
    resp += "LOCATION: http://" + ip + "/dlna/desc.xml\r\n";
    resp += "SERVER: ESP32-S3/1.0 UPnP/1.0 Winegret/1.0\r\n";
    resp += "ST: " + st + "\r\n";
    resp += "USN: uuid:" + uuid_ + "::" + st + "\r\n\r\n";

    udp_.beginPacket(udp_.remoteIP(), udp_.remotePort());
    udp_.write((const uint8_t*)resp.c_str(), resp.length());
    udp_.endPacket();
  }

  void pushDmrCmd(const DlnaDmrCmd& c) {
    if (mtx_) xSemaphoreTake(mtx_, portMAX_DELAY);
    if (cmdQueue_.size() < 6) cmdQueue_.push_back(c);
    if (mtx_) xSemaphoreGive(mtx_);
  }

  bool popDmrCmd(DlnaDmrCmd& out) {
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

  // Регистрация UPnP DMR эндпоинтов на WebServer
  void attachWebRoutes(WebServer& srv, int (*getVolPctFn)(), bool (*isPlayingFn)(), bool (*isPausedFn)()) {
    srv.on("/dlna/desc.xml", HTTP_GET, [this, &srv]() {
      String xml;
      xml.reserve(1200);
      xml += "<?xml version=\"1.0\" encoding=\"utf-8\"?>";
      xml += "<root xmlns=\"urn:schemas-upnp-org:device-1-0\">";
      xml += "<specVersion><major>1</major><minor>0</minor></specVersion>";
      xml += "<device>";
      xml += "<deviceType>urn:schemas-upnp-org:device:MediaRenderer:1</deviceType>";
      xml += "<friendlyName>Радио Wинегрет</friendlyName>";
      xml += "<manufacturer>DIY ESP32-S3</manufacturer>";
      xml += "<modelName>Wi-Fi Radio Winegret</modelName>";
      xml += "<UDN>uuid:" + uuid_ + "</UDN>";
      xml += "<serviceList>";
      xml += "<service><serviceType>urn:schemas-upnp-org:service:AVTransport:1</serviceType>";
      xml += "<serviceId>urn:upnp-org:serviceId:AVTransport</serviceId>";
      xml += "<SCPDURL>/dlna/avt.xml</SCPDURL><controlURL>/dlna/avt/ctrl</controlURL><eventSubURL>/dlna/avt/ev</eventSubURL></service>";
      xml += "<service><serviceType>urn:schemas-upnp-org:service:RenderingControl:1</serviceType>";
      xml += "<serviceId>urn:upnp-org:serviceId:RenderingControl</serviceId>";
      xml += "<SCPDURL>/dlna/rc.xml</SCPDURL><controlURL>/dlna/rc/ctrl</controlURL><eventSubURL>/dlna/rc/ev</eventSubURL></service>";
      xml += "<service><serviceType>urn:schemas-upnp-org:service:ConnectionManager:1</serviceType>";
      xml += "<serviceId>urn:upnp-org:serviceId:ConnectionManager</serviceId>";
      xml += "<SCPDURL>/dlna/cm.xml</SCPDURL><controlURL>/dlna/cm/ctrl</controlURL><eventSubURL>/dlna/cm/ev</eventSubURL></service>";
      xml += "</serviceList></device></root>";
      srv.send(200, "text/xml; charset=utf-8", xml);
    });

    auto sendMinimalScpd = [&srv]() {
      srv.send(200, "text/xml; charset=utf-8",
        "<?xml version=\"1.0\"?><scpd xmlns=\"urn:schemas-upnp-org:service-1-0\">"
        "<specVersion><major>1</major><minor>0</minor></specVersion><actionList/><serviceStateTable/></scpd>");
    };
    srv.on("/dlna/avt.xml", HTTP_GET, sendMinimalScpd);
    srv.on("/dlna/rc.xml", HTTP_GET, sendMinimalScpd);
    srv.on("/dlna/cm.xml", HTTP_GET, sendMinimalScpd);

    srv.on("/dlna/cm/ctrl", HTTP_POST, [&srv]() {
      String body =
        "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
        "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\">"
        "<s:Body><u:GetProtocolInfoResponse xmlns:u=\"urn:schemas-upnp-org:service:ConnectionManager:1\">"
        "<Source></Source><Sink>http-get:*:audio/mpeg:*,http-get:*:audio/flac:*,http-get:*:audio/aac:*,http-get:*:audio/ogg:*,http-get:*:audio/wav:*</Sink>"
        "</u:GetProtocolInfoResponse></s:Body></s:Envelope>";
      srv.send(200, "text/xml; charset=utf-8", body);
    });

    srv.on("/dlna/avt/ctrl", HTTP_POST, [this, &srv, isPlayingFn, isPausedFn]() {
      String soap = srv.arg("plain");
      String respInner;
      if (soap.indexOf("SetAVTransportURI") >= 0) {
        String uri = unescapeXml_(extractTag_(soap, "CurrentURI"));
        String meta = unescapeXml_(extractTag_(soap, "CurrentURIMetaData"));
        String ttl = unescapeXml_(extractTag_(meta, "dc:title"));
        String cov = unescapeXml_(extractTag_(meta, "upnp:albumArtURI"));
        activeDmrUri = uri;
        activeDmrTitle = ttl.length() ? ttl : "DLNA поток";
        if (uri.startsWith("http://") || uri.startsWith("https://")) {
          DlnaDmrCmd c;
          c.act = DLNA_ACT_PLAY_URL;
          c.url = uri;
          c.title = activeDmrTitle;
          c.coverUrl = cov;
          pushDmrCmd(c);
        }
        respInner = "<u:SetAVTransportURIResponse xmlns:u=\"urn:schemas-upnp-org:service:AVTransport:1\"/>";
      } else if (soap.indexOf(":Play") >= 0 || soap.indexOf("<Play") >= 0) {
        DlnaDmrCmd c; c.act = DLNA_ACT_PLAY; pushDmrCmd(c);
        respInner = "<u:PlayResponse xmlns:u=\"urn:schemas-upnp-org:service:AVTransport:1\"/>";
      } else if (soap.indexOf(":Pause") >= 0 || soap.indexOf("<Pause") >= 0) {
        DlnaDmrCmd c; c.act = DLNA_ACT_PAUSE; pushDmrCmd(c);
        respInner = "<u:PauseResponse xmlns:u=\"urn:schemas-upnp-org:service:AVTransport:1\"/>";
      } else if (soap.indexOf(":Stop") >= 0 || soap.indexOf("<Stop") >= 0) {
        DlnaDmrCmd c; c.act = DLNA_ACT_STOP; pushDmrCmd(c);
        respInner = "<u:StopResponse xmlns:u=\"urn:schemas-upnp-org:service:AVTransport:1\"/>";
      } else if (soap.indexOf("GetTransportInfo") >= 0) {
        const char* st = isPlayingFn() ? (isPausedFn() ? "PAUSED_PLAYBACK" : "PLAYING") : "STOPPED";
        respInner = String("<u:GetTransportInfoResponse xmlns:u=\"urn:schemas-upnp-org:service:AVTransport:1\">") +
                    "<CurrentTransportState>" + st + "</CurrentTransportState>" +
                    "<CurrentTransportStatus>OK</CurrentTransportStatus><CurrentSpeed>1</CurrentSpeed></u:GetTransportInfoResponse>";
      } else if (soap.indexOf("GetPositionInfo") >= 0) {
        respInner = "<u:GetPositionInfoResponse xmlns:u=\"urn:schemas-upnp-org:service:AVTransport:1\">"
                    "<Track>1</Track><TrackDuration>00:00:00</TrackDuration><TrackMetaData></TrackMetaData>"
                    "<TrackURI>" + escapeXml_(activeDmrUri) + "</TrackURI>"
                    "<RelTime>00:00:00</RelTime><AbsTime>00:00:00</AbsTime><RelCount>0</RelCount><AbsCount>0</AbsCount></u:GetPositionInfoResponse>";
      } else {
        respInner = "<u:GetMediaInfoResponse xmlns:u=\"urn:schemas-upnp-org:service:AVTransport:1\">"
                    "<NrTracks>1</NrTracks><MediaDuration>00:00:00</MediaDuration><CurrentURI>" +
                    escapeXml_(activeDmrUri) + "</CurrentURI></u:GetMediaInfoResponse>";
      }
      String env = "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
                   "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\">"
                   "<s:Body>" + respInner + "</s:Body></s:Envelope>";
      srv.send(200, "text/xml; charset=utf-8", env);
    });

    srv.on("/dlna/rc/ctrl", HTTP_POST, [this, &srv, getVolPctFn]() {
      String soap = srv.arg("plain");
      String respInner;
      if (soap.indexOf("SetVolume") >= 0) {
        int v = extractTag_(soap, "DesiredVolume").toInt();
        DlnaDmrCmd c; c.act = DLNA_ACT_VOLUME; c.volPct = constrain(v, 0, 100);
        pushDmrCmd(c);
        respInner = "<u:SetVolumeResponse xmlns:u=\"urn:schemas-upnp-org:service:RenderingControl:1\"/>";
      } else if (soap.indexOf("GetVolume") >= 0) {
        respInner = "<u:GetVolumeResponse xmlns:u=\"urn:schemas-upnp-org:service:RenderingControl:1\"><CurrentVolume>" +
                    String(getVolPctFn()) + "</CurrentVolume></u:GetVolumeResponse>";
      } else if (soap.indexOf("SetMute") >= 0) {
        int m = extractTag_(soap, "DesiredMute").toInt();
        if (m) { DlnaDmrCmd c; c.act = DLNA_ACT_VOLUME; c.volPct = 0; pushDmrCmd(c); }
        respInner = "<u:SetMuteResponse xmlns:u=\"urn:schemas-upnp-org:service:RenderingControl:1\"/>";
      } else {
        respInner = "<u:GetMuteResponse xmlns:u=\"urn:schemas-upnp-org:service:RenderingControl:1\"><CurrentMute>0</CurrentMute></u:GetMuteResponse>";
      }
      String env = "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
                   "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\">"
                   "<s:Body>" + respInner + "</s:Body></s:Envelope>";
      srv.send(200, "text/xml; charset=utf-8", env);
    });
  }

  // =========================================================================
  // DLNA Клиент (DMS): поиск медиасерверов по SSDP + просмотр ContentDirectory
  // =========================================================================
  bool discoverServers() {
    servers.clear();
    lastError = "";
    if (WiFi.status() != WL_CONNECTED) { lastError = "Нет Wi-Fi"; return false; }

    WiFiUDP su;
    if (!su.begin(0)) { lastError = "Ошибка UDP"; return false; }
    const char* msearch =
      "M-SEARCH * HTTP/1.1\r\n"
      "HOST: 239.255.255.250:1900\r\n"
      "MAN: \"ssdp:discover\"\r\n"
      "MX: 2\r\n"
      "ST: urn:schemas-upnp-org:device:MediaServer:1\r\n\r\n";
    su.beginPacket(IPAddress(239, 255, 255, 250), 1900);
    su.write((const uint8_t*)msearch, strlen(msearch));
    su.endPacket();

    std::vector<String> locs;
    unsigned long t0 = millis();
    char buf[640];
    while (millis() - t0 < 2200UL && locs.size() < 12) {
      int len = su.parsePacket();
      if (len > 0) {
        int n = su.read(buf, min(len, (int)sizeof(buf) - 1));
        if (n > 0) {
          buf[n] = '\0';
          String s(buf);
          int lp = s.indexOf("LOCATION:");
          if (lp < 0) lp = s.indexOf("Location:");
          if (lp < 0) lp = s.indexOf("location:");
          if (lp >= 0) {
            int eol = s.indexOf('\n', lp);
            String loc = (eol > lp) ? s.substring(lp + 9, eol) : s.substring(lp + 9);
            loc.trim();
            if (loc.startsWith("http://")) {
              bool dup = false;
              for (const auto& ex : locs) if (ex == loc) { dup = true; break; }
              if (!dup) locs.push_back(loc);
            }
          }
        }
      } else {
        vTaskDelay(pdMS_TO_TICKS(20));
      }
    }
    su.stop();

    for (const auto& loc : locs) {
      DlnaServer ds;
      if (fetchServerDesc_(loc, ds)) servers.push_back(ds);
    }
    return true;
  }

  bool browse(int srvIdx, const String& objectId) {
    entries.clear();
    lastError = "";
    if (srvIdx < 0 || srvIdx >= (int)servers.size()) { lastError = "Выберите DLNA-сервер"; return false; }
    const DlnaServer& srv = servers[srvIdx];
    String soap;
    soap.reserve(512);
    soap += "<?xml version=\"1.0\" encoding=\"utf-8\"?>";
    soap += "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\">";
    soap += "<s:Body><u:Browse xmlns:u=\"urn:schemas-upnp-org:service:ContentDirectory:1\">";
    soap += "<ObjectID>" + escapeXml_(objectId) + "</ObjectID>";
    soap += "<BrowseFlag>BrowseDirectChildren</BrowseFlag>";
    soap += "<Filter>*</Filter><StartingIndex>0</StartingIndex><RequestedCount>80</RequestedCount><SortCriteria></SortCriteria>";
    soap += "</u:Browse></s:Body></s:Envelope>";

    WiFiClient cli;
    HTTPClient http;
    http.setConnectTimeout(4000);
    http.setTimeout(8000);
    if (!http.begin(cli, srv.controlUrl)) { lastError = "Неверный URL ContentDirectory"; return false; }
    http.addHeader("Content-Type", "text/xml; charset=\"utf-8\"");
    http.addHeader("SOAPACTION", "\"urn:schemas-upnp-org:service:ContentDirectory:1#Browse\"");
    int code = http.POST(soap);
    if (code < 200 || code >= 300) {
      lastError = "DLNA Browse HTTP " + String(code);
      http.end();
      return false;
    }
    char* rawBuf = (char*)ps_malloc(98304);
    if (!rawBuf) { http.end(); lastError = "Недостаточно PSRAM"; return false; }
    WiFiClient* st = http.getStreamPtr();
    size_t got = 0;
    unsigned long t0 = millis();
    while (st && got + 1 < 98304 && (millis() - t0) < 8000UL) {
      size_t av = st->available();
      if (av > 0) {
        int n = st->readBytes((uint8_t*)(rawBuf + got), min(av, (size_t)(98303 - got)));
        if (n > 0) { got += (size_t)n; t0 = millis(); }
      } else if (!http.connected()) break;
      else vTaskDelay(pdMS_TO_TICKS(5));
    }
    rawBuf[got] = '\0';
    http.end();

    String resp(rawBuf);
    free(rawBuf);
    String didl = unescapeXml_(extractTag_(resp, "Result"));
    parseDidl_(didl);
    return true;
  }

private:
  WiFiUDP udp_;
  bool udpStarted_ = false;
  String uuid_;
  SemaphoreHandle_t mtx_ = nullptr;
  std::vector<DlnaDmrCmd> cmdQueue_;

  static String escapeXml_(const String& s) {
    String o; o.reserve(s.length() + 12);
    for (size_t i = 0; i < s.length(); ++i) {
      char c = s[i];
      if (c == '&') o += "&amp;";
      else if (c == '<') o += "&lt;";
      else if (c == '>') o += "&gt;";
      else if (c == '"') o += "&quot;";
      else o += c;
    }
    return o;
  }

  static String unescapeXml_(const String& s) {
    String o = s;
    o.replace("&lt;", "<");
    o.replace("&gt;", ">");
    o.replace("&quot;", "\"");
    o.replace("&apos;", "'");
    o.replace("&amp;", "&");
    return o;
  }

  static String extractTag_(const String& xml, const char* tag) {
    String open1 = String("<") + tag + ">";
    String open2 = String("<") + tag + " ";
    String close = String("</") + tag + ">";
    int p = xml.indexOf(open1);
    int contentStart = -1;
    if (p >= 0) {
      contentStart = p + open1.length();
    } else {
      p = xml.indexOf(open2);
      if (p < 0) return "";
      int gt = xml.indexOf('>', p);
      if (gt < 0) return "";
      contentStart = gt + 1;
    }
    int e = xml.indexOf(close, contentStart);
    if (e < 0) return "";
    return xml.substring(contentStart, e);
  }

  static String extractAttr_(const String& tagHdr, const char* attr) {
    String pat = String(attr) + "=\"";
    int p = tagHdr.indexOf(pat);
    if (p < 0) return "";
    int s = p + pat.length();
    int e = tagHdr.indexOf('"', s);
    return (e > s) ? tagHdr.substring(s, e) : "";
  }

  static String urlOrigin_(const String& url) {
    int p = url.indexOf("://");
    if (p < 0) return url;
    int slash = url.indexOf('/', p + 3);
    return (slash > 0) ? url.substring(0, slash) : url;
  }

  bool fetchServerDesc_(const String& loc, DlnaServer& out) {
    WiFiClient cli;
    HTTPClient http;
    http.setConnectTimeout(3000);
    http.setTimeout(5000);
    if (!http.begin(cli, loc)) return false;
    int code = http.GET();
    if (code != 200) { http.end(); return false; }
    String xml = http.getString();
    http.end();

    int cdPos = xml.indexOf("ContentDirectory");
    if (cdPos < 0) return false;
    int svcEnd = xml.indexOf("</service>", cdPos);
    String svcBlock = (svcEnd > cdPos) ? xml.substring(cdPos, svcEnd) : xml.substring(cdPos);
    String ctrl = extractTag_(svcBlock, "controlURL");
    ctrl.trim();
    if (ctrl.isEmpty()) return false;

    String origin = urlOrigin_(loc);
    if (!ctrl.startsWith("http://")) {
      if (!ctrl.startsWith("/")) ctrl = "/" + ctrl;
      ctrl = origin + ctrl;
    }
    String fname = unescapeXml_(extractTag_(xml, "friendlyName"));
    fname.trim();
    out.name = fname.length() ? fname : origin;
    out.baseUrl = origin;
    out.controlUrl = ctrl;
    out.location = loc;
    return true;
  }

  void parseDidl_(const String& didl) {
    // 1. Папки (<container ...>...</container>)
    int pos = 0;
    while (entries.size() < 80) {
      int cs = didl.indexOf("<container", pos);
      if (cs < 0) break;
      int gt = didl.indexOf('>', cs);
      int ce = didl.indexOf("</container>", gt);
      if (gt < 0 || ce < 0) break;
      String hdr = didl.substring(cs, gt);
      String body = didl.substring(gt + 1, ce);
      DlnaEntry e;
      e.isFolder = true;
      e.id = extractAttr_(hdr, "id");
      e.title = unescapeXml_(extractTag_(body, "dc:title"));
      if (e.id.length() && e.title.length()) entries.push_back(e);
      pos = ce + 12;
    }
    // 2. Файлы (<item ...>...</item>)
    pos = 0;
    while (entries.size() < 80) {
      int is = didl.indexOf("<item", pos);
      if (is < 0) break;
      int gt = didl.indexOf('>', is);
      int ie = didl.indexOf("</item>", gt);
      if (gt < 0 || ie < 0) break;
      String hdr = didl.substring(is, gt);
      String body = didl.substring(gt + 1, ie);
      String resUrl = unescapeXml_(extractTag_(body, "res"));
      resUrl.trim();
      if (resUrl.startsWith("http://") || resUrl.startsWith("https://")) {
        DlnaEntry e;
        e.isFolder = false;
        e.id = extractAttr_(hdr, "id");
        e.title = unescapeXml_(extractTag_(body, "dc:title"));
        e.url = resUrl;
        e.coverUrl = unescapeXml_(extractTag_(body, "upnp:albumArtURI"));
        if (e.title.isEmpty()) e.title = "Аудио трек";
        entries.push_back(e);
      }
      pos = ie + 7;
    }
  }
};
