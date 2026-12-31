#include <WiFi.h>
#include <esp_system.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <Update.h>
#include <LittleFS.h>
#include <SPI.h>
#include <SD.h>
#include <Preferences.h>
#include <USBHost.h>
#include <USBHostMSC.h>
#include <USBMSCFS.h>
#include <IRrecv.h>
#include <IRutils.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <esp_heap_caps.h>
#include <esp_freertos_hooks.h>
// Мониторинг системы ESP32-S3 (температура чипа, честная загрузка Core 0 / Core 1 через Tick Hook 1000 Гц)
static TaskHandle_t sysIdleHandle0 = nullptr;
static TaskHandle_t sysIdleHandle1 = nullptr;
volatile uint32_t sysIdleTicks0 = 0, sysTotalTicks0 = 0;
volatile uint32_t sysIdleTicks1 = 0, sysTotalTicks1 = 0;
uint8_t  sysCpuLoad0 = 0;
uint8_t  sysCpuLoad1 = 0;
float    sysChipTempC = 0.0f;
static bool IRAM_ATTR sysIdleHook0() { if (!sysIdleHandle0) sysIdleHandle0 = xTaskGetCurrentTaskHandle(); return true; }
static bool IRAM_ATTR sysIdleHook1() { if (!sysIdleHandle1) sysIdleHandle1 = xTaskGetCurrentTaskHandle(); return true; }
static void IRAM_ATTR sysTickHook0() {
  sysTotalTicks0++;
  if (sysIdleHandle0 && xTaskGetCurrentTaskHandle() == sysIdleHandle0) sysIdleTicks0++;
}
static void IRAM_ATTR sysTickHook1() {
  sysTotalTicks1++;
  if (sysIdleHandle1 && xTaskGetCurrentTaskHandle() == sysIdleHandle1) sysIdleTicks1++;
}
static void serviceSystemMonitor() {
  static unsigned long lastMs = 0;
  static uint8_t tempTick = 0;
  const unsigned long now = millis();
  if (now - lastMs < 1000UL) return;
  lastMs = now;
  uint32_t tot0 = sysTotalTicks0, idl0 = sysIdleTicks0;
  sysTotalTicks0 = 0; sysIdleTicks0 = 0;
  uint32_t tot1 = sysTotalTicks1, idl1 = sysIdleTicks1;
  sysTotalTicks1 = 0; sysIdleTicks1 = 0;
  if (tot0 > 0) sysCpuLoad0 = (uint8_t)constrain((int)(100UL - (idl0 * 100UL) / tot0), 0, 100);
  if (tot1 > 0) sysCpuLoad1 = (uint8_t)constrain((int)(100UL - (idl1 * 100UL) / tot1), 0, 100);
  if (++tempTick >= 2) {
    tempTick = 0;
    sysChipTempC = temperatureRead();
  }
}
#include <mbedtls/platform.h>
#include <vector>
#include <algorithm>
#include <time.h>
#include <math.h>
#include <dirent.h>
#include <sys/stat.h>
#include <LovyanGFX.hpp>
#include <U8g2lib.h>
#include "Audio.h"
#include "src/config.h"
#include "src/net/usb_audio_fs.h"
#if ENABLE_VLW_RU_FONTS
#include "src/ui/font_aa_vlw.h"
#endif
#if defined(__has_include) && __has_include("web_ui_gz.h")
#include "web_ui_gz.h"
#else
#include "src/web_ui.h"
#endif
#include "src/net/yandex_music.h"
#include "src/net/mailru_cloud.h"
#include "src/net/knigavuhe_source.h"
#include "src/net/local_book_source.h"
#include "src/net/podcast_source.h"
#include "src/net/staroe_radio_source.h"
#include "src/net/torrserver_source.h"
#include "src/net/mds_source.h"
#include "src/net/mqtt_ha.h"
#include "src/net/dlna_client.h"
#include "src/net/radio_recorder.h"
#include "src/net/iptv_source.h"
#include "src/ui/touch_input.h"
#include "src/skins/book_skin.h"
#include "src/skins/mds_skin.h"
#include "src/skins/podcast_skin.h"
#include "src/ui/default_stations.h"
#include "src/ui/boot_xp.h"
#include "src/ui/brand_logo_jpg.h"
#include "src/skins/player_skins.h"
#include "src/skins/custom_skin.h"

// MbedTLS defaults to internal RAM; prefer PSRAM for TLS buffers to save 40-80 KB of internal DRAM.
static void* tlsMbedtlsCalloc(size_t count, size_t size) {
void* ptr = heap_caps_calloc(count, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
if (!ptr) {
ptr = heap_caps_calloc(count, size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}
return ptr;
}
static void tlsMbedtlsFree(void* ptr) {
heap_caps_free(ptr);
}

// =========================================================================
// ТИПЫ ДАННЫХ — ОБЯЗАТЕЛЬНО ДО ЛЮБЫХ ФУНКЦИЙ!
// Arduino IDE вставляет автогенерированные прототипы в начало файла;
// если типы объявлены ниже — получаем "'Mp3Track' does not name a type" и т.п.
// =========================================================================
struct Station {
String name;
String url;
bool   favorite = false;
String genre    = "";
};
struct Mp3Track {
String path;
String displayName;
};
struct SdFolderItem {
String name;
String fullPath;
};
struct WifiCred {
String ssid;
String pass;
};
enum AppMode {
MODE_RADIO   = 0,
MODE_YANDEX  = 1,
MODE_MAILRU  = 2,
MODE_MP3     = 3,   // Объединённый «SD / USB» (носитель задаётся флагом activeLocalUsb)
MODE_PODCAST = 4,   // Подкасты (RSS + поиск iTunes)
MODE_BOOK    = 5,
MODE_LBOOK   = 6,
MODE_STAROE  = 7,   // Старое Радио (staroeradio.ru / staroeradio.com: 3 эфира + архив 40 000+)
MODE_TORRENT = 8,   // Торрент-раздачи через TorrServer (HTTP стриминг + загрузка на SD)
MODE_MDS     = 9    // МДС — Модель для сборки (x-c.su/mds/ каталог + mds-station.com эфир)
};
static constexpr const char* FW_VERSION = "v39.23";
static constexpr const char* GH_OTA_REPO = "greenmine2002-svg/wifi_radio_esp32s3";
constexpr uint8_t SOURCE_SKIN_CURRENT = 255;
enum UIState {
STATE_RADIO,
STATE_RADIO_MENU,
STATE_RADIO_ACTION,
STATE_YANDEX,
STATE_YANDEX_MENU,
STATE_YANDEX_TRACKS,
STATE_YANDEX_ACTION,
STATE_MAILRU,
STATE_MAILRU_MENU,
STATE_MAILRU_ACTION,
STATE_MP3,
STATE_MP3_MENU,
STATE_MP3_ACTION,
STATE_PODCAST,
STATE_PODCAST_SHELF,
STATE_PODCAST_EPISODES,
STATE_BOOK,
STATE_BOOK_MENU,
STATE_BOOK_CHAPTERS,
STATE_BOOK_ACTION,
STATE_LBOOK,
STATE_LBOOK_SHELF,
STATE_LBOOK_CHAPTERS,
STATE_STAROE,
STATE_STAROE_SHELF,
STATE_TORRENT,
STATE_TORRENT_LIST,
STATE_MDS,
STATE_MDS_MENU,
STATE_MDS_ACTION,
STATE_TV,
STATE_TV_MENU,
STATE_SOURCE_MENU,
STATE_SETTINGS,
STATE_AUTO_OFF,
STATE_SCREEN_DIM,
STATE_STARTUP_MODE,
STATE_SOURCE_TOGGLE,
STATE_EQUALIZER,
STATE_WIFI_AP,
STATE_IR_LEARN,
STATE_ALARM,
STATE_STANDBY
};

struct AlarmSlot {
  bool     enabled     = false;
  uint8_t  hour        = 7;
  uint8_t  minute      = 30;
  uint8_t  daysMask    = 0x7F; // bit0=Пн..bit6=Вс; 0=разовый
  uint8_t  volume      = 12;   // 1..21
  uint8_t  source      = 0;    // 0=последнее радио, 1=станция stationIdx, 2=SD/USB MP3
  uint16_t stationIdx  = 0;
  uint8_t  fadeSec     = 20;   // 0 / 15 / 30 с
  uint8_t  snoozeMin   = 5;    // 5 / 10 мин
  uint8_t  autoStopMin = 30;   // 30 / 60 мин
  // Сменный график (schedMode == 1): workDays (hour:minute) -> offDays -> [shift2Days (hour2:minute2) -> off2Days]
  uint8_t  schedMode   = 0;    // 0 = дни недели, 1 = сменный цикл
  uint8_t  workDays    = 2;    // 1..14
  uint8_t  offDays     = 2;    // 0..14
  uint8_t  shift2Days  = 0;    // 0 = выкл (простой 2/2, 4/4); 1..14 = 2-я смена
  uint8_t  off2Days    = 2;    // 0..14
  uint8_t  hour2       = 18;   // 0..23
  uint8_t  minute2     = 0;    // 0..59
  uint32_t startDay    = 0;    // календарный день начала цикла (дней с 1970-01-01)
};
extern AlarmSlot alarms[2];
extern bool alarmRinging;
extern unsigned long alarmSnoozeUntilMs;
enum ScreenTheme {
THEME_RADIO  = 0,
THEME_YANDEX = 1,
THEME_MAILRU = 2
};
enum ScreenDimMode : uint8_t {
SCREEN_DIM_REEL = 0,
SCREEN_DIM_SPECTRUM,
SCREEN_DIM_TURNTABLE,
SCREEN_DIM_DUAL_VU,
SCREEN_DIM_OUTRUN,
SCREEN_DIM_OUTRUN_DRIVE,
SCREEN_DIM_OUTRUN_SMOKE,
SCREEN_DIM_OUTRUN_NATURAL,
SCREEN_DIM_RAINY_BALCONY,
SCREEN_DIM_BOOMBOX_ROOM,
SCREEN_DIM_PIXEL_CAMPFIRE,
SCREEN_DIM_COVER_ART,
SCREEN_DIM_RANDOM,
SCREEN_DIM_ONLY,
SCREEN_DIM_OFF,
SCREEN_DIM_FLOAT_CLOCK
};
enum ScreenDimDropdownKind : uint8_t {
SCREEN_DIM_DROPDOWN_DIM_TIMER = 0,
SCREEN_DIM_DROPDOWN_SAVER_TIMER,
SCREEN_DIM_DROPDOWN_SOURCE,
SCREEN_DIM_DROPDOWN_STYLE
};
enum YmCmdType {
YM_CMD_NONE = 0,
YM_CMD_INIT_ACCOUNT,
YM_CMD_SELECT_SOURCE,
YM_CMD_PLAY_FAVS,        // Загрузить ymFavs в очередь и запустить трек #arg (isSkip = shuffle)
YM_CMD_PLAY_INDEX,
YM_CMD_NEXT,
YM_CMD_PREV
};
enum MrCmdType {
MR_CMD_NONE = 0,
MR_CMD_LOAD_ROOT,        // Загрузить корень (играть, если есть треки, иначе открыть файловый менеджер)
MR_CMD_REFRESH_DIR,      // Обновить текущую открытую папку
MR_CMD_OPEN_SUBDIR,      // Войти в подпапку browseFolders[arg] (без остановки музыки)
MR_CMD_PLAY_SUBDIR,      // Войти в подпапку browseFolders[arg] и сразу начать играть её 1-й трек
MR_CMD_PLAY_SHUFFLE_CUR, // Играть случайно из текущей открытой папки (включая все подпапки!)
MR_CMD_PLAY_SHUFFLE_SUB, // Играть случайно из подпапки browseFolders[arg] (включая вложенные!)
MR_CMD_UP_DIR,           // Подняться на уровень выше
MR_CMD_GOTO_DEPTH,       // Перейти на уровень хлебных крошек arg (0 = корень)
MR_CMD_PLAY_BROWSE,      // Сделать browse очередью воспроизведения и запустить трек #arg
MR_CMD_PLAY_FAVS,        // Загрузить mrFavs в playTracks и запустить трек #arg
MR_CMD_PLAY_FAVS_SHUFFLE,// Загрузить mrFavs, перемешать и запустить
MR_CMD_RESUME_PLAY,      // Возобновить текущий трек из playTracks
MR_CMD_RESTORE_PLAYBACK,  // Восстановить последний трек после перезагрузки
MR_CMD_NEXT,             // След. трек в текущей играющей папке / миксе
MR_CMD_PREV              // Пред. трек в текущей играющей папке / миксе
};

// =========================================================================
// ЯВНЫЕ ПРОТОТИПЫ ВСЕХ ФУНКЦИЙ
// Arduino IDE не должен генерировать их сам (он ставит их до типов и
// пропускает функции с аргументами по умолчанию / шаблонным возвратом).
// Аргументы по умолчанию оставлены в ОПРЕДЕЛЕНИЯХ — здесь их НЕ дублируем.
// =========================================================================
void setAmpPower(bool on);
void initAmpPower();
void scheduleAmpOn(unsigned long delayMs);
void enableAmpBeforeBootSound();
void encISR();
void initEncoder();
int  readEncoderDetents();
int  readEncoder2Detents();

bool     isValidUtf8(const String& s);
uint32_t nextUtf8Codepoint(const String& s, size_t& i);
void     appendUtf8Cp(String& out, uint32_t cp);
bool     hasCyrillicUtf8(const String& s);
String   cp1251BytesToUtf8(const String& raw);
String   normalizeCyrillicNfd(const String& s);
String   ensureUtf8(const String& s);
bool     hasReadableChars(const String& s);
String   urlEncodeUtf8(const String& s);
String   cleanSearchTerm(const String& raw);
bool     isJunkMetadata(const String& s);
String   extractJsonString(const String& json, const char* key, int startPos);
bool     extractJsonFloat(const String& json, const char* key, float& outVal, int startPos);
bool     parseJpgDimensions(const uint8_t* data, size_t len, uint16_t& w, uint16_t& h);
bool     decodeJpgToCoverSprite(const uint8_t* jpgData, size_t jpgLen);
static bool updateScreensaverCoverFromJpg(const uint8_t* jpgData, size_t jpgLen);
int      normalizeScreenDimSeconds(int seconds);
const char* screenDimModeName(int mode);
int      screenDimTimeoutIndex(int seconds);
int      screenDimTimeoutValue(int option);
int      normalizeScreensaverSeconds(int seconds);
int      screensaverTimeoutIndex(int seconds);
int      screensaverTimeoutValue(int option);
uint8_t  activeScreensaverMode();
bool     isScreensaverModeSupported(int mode);
void     saveScreenDimSettings();

void   saveWeatherConfig();
void   loadWeatherConfig();
void   setWeatherCity(const String& newCity);
String formatTempString();
String formatTempNumber();
int    measureTempGraphicWidth();

String cleanFavField(const String& s);
void   showToast(const String& msg, bool withStar);
void   saveYmFavs();
void   loadYmFavs();
bool   isYmFavIdUnlocked(const String& id);
bool   isYmFavId(const String& id);
bool   addYmFav(const YmTrack& tr);
bool   removeYmFav(const String& id);
void   saveMrFavs();
void   loadMrFavs();
bool   isMrFavWeblink(const String& wl);
bool   addMrFav(const MailruTrack& tr);
bool   removeMrFav(const String& wl);
void   saveLocalFavs();
void   loadLocalFavs(bool usb);
void   loadSdFavs();
void   loadUsbFavs();
bool   isLocalFavPath(const String& path);
bool   addLocalFav(const Mp3Track& tr);
bool   removeLocalFav(const String& path);
bool   isSdFavPath(const String& path);
bool   addSdFav(const Mp3Track& tr);
bool   removeSdFav(const String& path);
void   loadAllFavorites();
int    addStationToFavorites(int idx);
int    removeStationFromFavorites(int idx);
bool   isCurrentItemFav();
void   toggleCurrentFavorite();

bool isCoverDisabledForCurrentMode();
void requestCoverArt(const String& artist, const String& track, bool allowStationName = false);
void requestDirectCoverUrl(const String& url, const String& artist = "", const String& track = "");
void requestBookCoverArt(const String& bookTitle, const String& bookDir, bool isUsb);
void requestStaroeCoverArt(uint32_t id, const String& title, const String& cachedUrl = "");
void cancelCoverArt();
void serviceRadioCoverFallback();

void queueYandexCmd(YmCmdType cmd, int arg, bool isSkip);
void queueYandexTokenUpdate(const String& token);
bool isMrBrowseOnlyCmd(MrCmdType cmd);
void queueMailruCmd(MrCmdType cmd, int arg);

String httpGetShort(const String& url, size_t maxBytes, const char* stopToken);
bool   fetchWeatherOnce();
String searchItunesArtworkUrl(const String& query, const char* country);
String searchBookCoverArtworkUrl(const String& rawTitle);
size_t downloadJpgToBuffer(const String& url, uint8_t* dst, size_t maxBytes);
void   executeYandexCommand(YmCmdType cmd, int arg, bool isSkip, uint32_t playedSec, uint32_t gen, uint8_t* coverTmpBuf);
void   executeMailruCommand(MrCmdType cmd, int arg, uint32_t gen);
void   netBackgroundTask(void* param);
bool   loadLocalMp3Cover(const String& mp3Path);

FS&                    localFS();
File                   localOpen(const String& path, const char* mode);
bool                   localExists(const String& path);
bool                   localMounted();
String                 localStorageName();
std::vector<Mp3Track>& localFavs();
String                 localFavFile();

bool   isAudioFilename(const String& name);
String stripExtension(const String& filename);
String sdPathTitle(const String& path);
String sdParentPath(const String& path);
String sdPathAtDepth(int targetDepth);
String sdExtractTrackFolder(const String& fullPath);
bool   sdIsAtRoot();
bool   sdIsViewingPlayDir();
int    sdMenuHasShuffle();
int    sdMenuHasFavFolder();
int    sdMenuTotalItems();
bool   openSdDirectory(const String& dirPath);
void   collectSdRecursive(const String& dirPath, int depth, std::vector<Mp3Track>& outTracks, bool& hadSubfolders);
void   shuffleMp3Tracks(std::vector<Mp3Track>& vec);
bool   mountAndScanSD();
bool   mountAndScanUSB();
void   serviceUsbHost();

void   splitArtistAndTrack(const String& raw, String& outArtist, String& outTrack);
void   parseStreamTitle(const String& raw);
String formatStreamInfoLine();
void   handleAudioInfo(Audio::msg_t info);

uint16_t lerpColor565(uint16_t c1, uint16_t c2, float t);
void     drawGradientBg(uint16_t topCol, uint16_t botCol, int yStart, int yEnd);
void     drawThemeBg(ScreenTheme theme, int yStart, int yEnd);
void     drawBevelBox(int x, int y, int w, int h, uint16_t fill, bool sunken);
void     drawMiniWiFi(int x, int y, bool dimmed);
void     drawTopBar(const char* dateShort, const char* hmBuf, ScreenTheme theme);
void     drawRetroCover(int x, int y, int sz, int styleMode);
void     drawThermometerIcon(int x, int y, uint16_t col);
uint16_t tempColor();
void     drawWeatherIcon(int x, int y, int code);
void     drawTempGraphic(int x, int yCenter, uint16_t col);
void     drawSpeakerIcon(int x, int y, bool muted);
void     drawVuSection(ScreenTheme theme, int yTop);
void     drawBottomBar(ScreenTheme theme);
void     drawMiniStarIcon(int x, int y, uint16_t col);
void     drawTrackPanelRight(bool wifiOk);
void     drawStreamProgressBar(ScreenTheme theme, uint32_t knownDurSec);
void     drawYandexPanelRight(bool wifiOk);
void     drawMiniFolderIcon(int x, int y, uint16_t col);
void     drawMiniShuffleIcon(int x, int y, uint16_t col);
int      mrMenuHasShuffle();
int      mrMenuHasFavFolder();
bool     mrIsViewingPlayDirNow();
int      mrMenuTotalItems();
int      ymTracksTotalItems();
void     drawToastOverlay();
void     drawTrackContextPopup(const String& title, bool isFav, int cursor, ScreenTheme theme, bool winampStyle);
void     drawMailruPanelRight(bool wifiOk);
void     renderYandexFullScreen(const char* dateFull, const char* hmBuf, bool wifiOk);
void     renderMailruFullScreen(const char* dateFull, const char* hmBuf, bool wifiOk);
void     drawWinampTitlebar(int y, const char* title, const char* rightText);
void     drawWinampLcdBox();
void     drawWinampMarquee();
void     drawWinampProgressBar();
void     drawWinampTransportButton(int x, int y, int w, int h, int kind, bool active);
void     renderWinampFullScreen(const char* hmBuf);
void     drawWiFiBootIcon(int cx, int y, int activeBars, uint16_t color);
String   wifiStatusText(wl_status_t st);

void loadWifiCreds();
void saveWifiCreds();
void addOrUpdateWifiCred(const String& ssid, const String& pass);
void setupWebServer();
void drawApPortalScreen(const String& apIpStr, int clients);
bool runWifiApPortal();
bool startWifiAp();
void stopWifiAp();
void serviceWifiAp();
void pumpBootSound();
void stopBootSound();
void delayWithBootAudio(unsigned long ms);
void connectWiFi();
void beginWifiConnectionBackground();

void saveStations();
bool hasStationUrl(const String& url);
void loadStations();
void playStation(int index);
void deleteStationAt(int idx, bool keepMenuOpen, bool deferPlay = false);

void enterYandexMode();
void enterMailruMode();
void enterBookMode();
void bookPlayCurrentChapter(uint32_t resumeBytePos = 0);
void queueBookCmd(int cmd, const String& rawUrl, int chapterIdx = -1);
void processBookReady();
void drawBookListScreen();
void playMp3Track(int index);
void playNextMp3Track();
void playPrevMp3Track();
void playSdFromBrowse(int trackIdx);
void playSdFavs(int trackIdx, bool shuffleNow);
void playSdDir(const String& dirPath);
void playSdShuffle(const String& dirPath);
void enterMp3Mode();
void switchMode(AppMode target);
void cycleNextMode();
void enterStandby();
void exitStandby();
void processYandexStreamReady();
void processMailruStreamReady();
void processReadyCover();
String utf8ToLower(const char* s);
String jsonEscape(const String& s);
void renderFullScreen();
void updateLiveElements();
void updateBookLiveBar(bool updateDeck = true);
void enterLocalBookMode();
void saveCurrentLbookProgressSafe();
void lbookPlayCurrentChapter(uint32_t resumeBytePos = 0);
void drawLocalBookListScreen();
void enterPodcastMode();
void saveCurrentPodcastProgressSafe();
void saveCurrentStaroeProgressSafe();
void torrPlayTrack(int idx);
void enterTorrentMode();
void drawTorrentTrackListScreen();
void podcastPlayCurrentEpisode(uint32_t resumeBytePos = 0);
void queuePodcastCmd(int cmd, const String& argStr, int epIdx = -1);
void servicePodcastResult();
void drawPodcastListScreen();
void drawStaroeShelfScreen();
void drawMdsMenuScreen();
void drawMdsActionScreen();
void mdsRequestDownloadFile(const String& key, const String& title, bool toUsb);
void mdsRequestDownloadFolder(const String& path, bool toUsb);
bool mdsDeleteFileFromDisk(const String& title, bool delSd, bool delUsb);
void mdsCaptureFolderQueue(const String& activeKey);
void mdsStepTrack(int delta);
void enterMdsMode();
void mdsPlayLive();
void mdsRequestPlayKey(const String& key, const String& title);
void mdsRequestBrowse(const String& path);
void mdsRequestRandom();
static int spokenProgressiveSeek(int dir);

int  nextEnabledSource(int from, int direction);
void loadAutoOffSettings();
void saveAutoOffSettings();
void loadStandbySettings();
void saveStandbySettings(bool standby);
void serviceStandbyLed();
void noteUserActivity();
void serviceAutoOff();
void loadScreenDimSettings();
void saveScreenDimSettings();
void loadStartupSettings();
void saveStartupSettings();
void loadLastPlaybackState();
static void saveLastPlaybackCommon(AppMode mode);
void saveLastRadioPlayback();
void saveLastLocalPlayback();
void saveLastYandexPlayback(const String& trackId, int sourceIdx, bool shuffle);
void saveLastMailruPlayback(const String& trackWl, const String& playWl, const String& playTitle, bool shuffle, bool mix);
void persistCurrentMailruPlayback();
bool restoreLastLocalPlayback();
void serviceScreenDim();
bool drawMusicScreensaver(bool allowIncremental = false);
void serviceMusicScreensaver();
void loadSourceSettings();
void saveSourceSettings();
String stationLogoHash(const String& url);
String stationLogoPath(const String& url);
bool loadStationLogoToCover(const String& url);
void loadMqttSettings();
void saveMqttSettings();
void syncMqttState(bool force = false);
void serviceMqttCommands();
MqttHaClient mqttHa;
void loadDlnaSettings();
void saveDlnaSettings();
void serviceDlnaCommands();
DlnaManager dlnaMgr;
TouchInput touchInput;
RadioRecorder radioRec;
extern "C" void audio_raw_stream_chunk(const uint8_t* data, size_t len) {
  if (radioRec.active) {
    radioRec.pushChunk(data, len);
  }
}
volatile bool touchCalPending = false;
void serviceTouchInput();
volatile uint8_t dlnaPendingCmd = 0; // 1=discover, 2=browse
volatile bool    dlnaBusy       = false;
volatile bool    dlnaCmdDone    = false;
int              dlnaBrowseSrv  = 0;
String           dlnaBrowseObj  = "0";
bool   isSourceSkinSupported(int skinId);
bool   isSourceSkinAllowed(int skinId, int mode);
uint8_t activeSourceSkin();
int    activeSpokenSkinStyle(AppMode mode);
void   drawConfiguredPlayerSkin(const char* hmBuf);
void   drawRecBadgeOverlay();
void   toggleRadioRecFromUi();
void loadIrBindings();
void saveIrBinding(int action, const decode_results& r);
void saveIrBindingRaw(int action, uint16_t proto, uint64_t code, bool valid);
void clearIrBinding(int action);
static void drawSourceIcon(int idx, int x, int y, uint16_t col);
static void drawSourceTileIcon(int idx, int cx, int cy, bool sel, uint16_t bgOverride = 0xFFFF);
void drawSourceMenuScreen();
void drawSettingsScreen();
void drawEqualizerScreen();
void drawToggleSwitch(int x, int y, bool enabled, bool selected);
void loadEqualizerSettings();
void saveEqualizerSettings();
void applyEqualizerSettings();
extern uint8_t radioPrebufPct;
void loadAudioPrefs();
void saveRadioPrebufPct();
void flushVolumeSave();
void serviceVolumeSave();
extern IptvSource iptvSource;
extern volatile bool tvAudioForceReconnect;
struct LocalVideoItem {
  bool isUsb = false;
  String path;
  String name;
  uint32_t sizeMb = 0;
};
extern std::vector<LocalVideoItem> localVideos;
extern int localVideoIndex;
void enterTvMode(int chIdx = -1);
void enterLocalVideoMode(int fileIdx = 0);
void tvStepItem(int dir);
void scanLocalVideos();
int tvMenuTotalItems();
void exitTvMode(bool resumePrev = true);
void drawTvScreen();
void drawTvOsd(bool toCanvas, bool volOnly = false);
void drawTvMenuScreen();
void serviceTvAudio();
void drawWifiApSettingsScreen();
void drawStartupModeScreen();
void drawAutoOffScreen();
void drawAlarmScreen();
void loadAlarmSettings();
void saveAlarmSettings();
void serviceAlarms();
void snoozeActiveAlarm();
void dismissActiveAlarm();
String formatNextAlarmShort();
void drawScreenDimScreen();
void drawSourceToggleScreen();
void drawIrLearnScreen();
void handleIrAction(int a);
void serviceIrRemote();
void exitEqualizerToPlayer();
// --- ИК: движок удержания/автоповтора и действия ---
bool irActionRepeatable(int a);
void irApplyStep(int action, int step);
void irApplyHold(int action, unsigned long now);
void irDoBack();
void irDoPause();
void irDoStop();
void irDoMute();
void irDoShuffle();
void irDoSkip(int dir);
void irOpenPlaylist();
void irSelectSource(AppMode m);

// --- Кириллические шрифты U8g2 для LovyanGFX ---
// Встроенные fonts::DejaVuNN содержат ТОЛЬКО латиницу — русский текст ими
// рисовать нельзя (получаются пустые прямоугольники вместо букв).
static const lgfx::U8g2font fontRu20(u8g2_font_10x20_t_cyrillic);   // Крупный (трек)
static const lgfx::U8g2font fontRu16(u8g2_font_unifont_t_cyrillic); // Основной (станция, артист, меню)
static const lgfx::U8g2font fontRu12(u8g2_font_6x12_t_cyrillic);    // Мелкий (подсказки внизу экрана)
// --- Палитра тёмного скина Wi-Fi Радио ---
#define COL_BG_TOP      0x1127   // #10243C
#define COL_BG_BOT      0x0884   // #081221
#define COL_BAR_TOP     0x2A0B   // #28415C
#define COL_BAR_MID     0x21CA   // #203954
#define COL_DIVIDER     0x2A2D   // #29456B
#define COL_CREAM       0xE6B6   // #E6D6B3
#define COL_ICE         0xB69E   // #B5D2F4
#define COL_VU_OFF      0x29EC   // #283E63
#define COL_VOL_BG      0x3290   // #305284
// --- Палитра скина Яндекс Музыки (тёмный графит + жёлтый #FFCC00) ---
#define YM_BG_TOP       0x18E3
#define YM_BG_BOT       0x0841
#define YM_BAR_TOP      0x2124
#define YM_BAR_MID      0x18C3
#define YM_YELLOW       0xFE60
#define YM_AMBER        0xFD20
#define YM_CORAL        0xFA65
#define YM_DIVIDER      0x39E7
#define YM_VU_OFF       0x2965
#define YM_VOL_BG       0x39E7
// --- Палитра скина Облако Mail.ru (глубокий индиго + фирменный синий #0077FF / голубой) ---
#define MR_BG_TOP       0x0948   // #0A2844
#define MR_BG_BOT       0x0843   // #080A1C
#define MR_BAR_TOP      0x120D   // #10406C
#define MR_BAR_MID      0x09A9   // #0B344C
#define MR_BLUE         0x03DF   // #007BFF фирменный синий Облака
#define MR_CYAN         0x5EBF   // #5BD4FF светло-голубой акцент
#define MR_DIVIDER      0x1B2F   // #1A647B
#define MR_VU_OFF       0x1189   // #10304C
#define MR_VOL_BG       0x1A6E
// --- Палитра классического Winamp 2.x (для MP3 плеера) ---
#define WA_BG_DARK      0x18E4
#define WA_BG_MID       0x2967
#define WA_BEVEL_HI     0x6B6F
#define WA_BEVEL_LO     0x0841
#define WA_GOLD_HI      0xDE49
#define WA_GOLD_LO      0x8322
#define WA_LCD_BG       0x0000
#define WA_LCD_GRN      0x27E5
#define WA_LCD_DIM      0x0260
#define WA_BTN_FACE     0x8C71
// --- Константы обложки (единый квадрат 96x96) ---
static constexpr int    COVER_SIZE      = 96;
static constexpr int    RADIO_COVER_X   = 8;
static constexpr int    RADIO_COVER_Y   = 33;
static constexpr int    WA_COVER_X      = 8;
static constexpr int    WA_COVER_Y      = 140;
static constexpr size_t COVER_MAX_BYTES = 160 * 1024;
// --- Версия раскладки ИК-действий (при смене порядка привязки сбрасываются) ---
#define IR_BINDINGS_VER 3
// --- Runtime-конфигурация пинов (NVS "pins" + защита от boot-loop / сброс кнопкой BOOT) ---
enum TftType : uint8_t {
  TFT_TYPE_ST7789  = 0,  // 240x320
  TFT_TYPE_ILI9341 = 1,  // 240x320
  TFT_TYPE_ILI9488 = 2,  // 320x480 (авто-масштаб 320x240 -> 480x320)
  TFT_TYPE_ST7796  = 3,  // 320x480 (авто-масштаб 320x240 -> 480x320)
  TFT_TYPE_ILI9486 = 4,  // 320x480 (авто-масштаб 320x240 -> 480x320)
  TFT_TYPE_ILI9342 = 5,  // 320x240 (нативный ландшафт)
  TFT_TYPE_ILI9481 = 6,  // 320x480 (авто-масштаб 320x240 -> 480x320)
  TFT_TYPE_NONE    = 7   // Без дисплея (Headless — экономия CPU/PSRAM)
};

struct PinConfig {
  uint8_t tftType;
  uint8_t tftFreqMhz;
  int8_t  tftCs, tftDc, tftRst, tftBlk, tftSclk, tftMosi;
  bool    tftInvert, tftRgb;
  int8_t  i2sBclk, i2sLrc, i2sDout;
  bool    ampEn;
  int8_t  ampPin;
  bool    ampHigh;
  bool    sdShared;
  int8_t  sdCs, sdSck, sdMosi, sdMiso;
  bool    enc1En;
  int8_t  enc1Clk, enc1Dt, enc1Sw;
  uint8_t enc1Steps;
  bool    enc1Rev;
  bool    enc2En;
  int8_t  enc2Clk, enc2Dt, enc2Sw;
  bool    enc2Rev;
  int8_t  btnUp, btnDown, btnOk, btnPwr;
  bool    irEn;
  int8_t  irPin;
  int8_t  ledPin;
  uint8_t touchType;
  int8_t  touchCs, touchMiso, touchIrq, touchSda, touchScl, touchRst;
};

PinConfig pinCfg;
bool pinCustomLoaded = false;
bool pinSafeModeActive = false;
RTC_NOINIT_ATTR uint32_t rtcPinMagic;
RTC_NOINIT_ATTR uint8_t  rtcPinBootStrikes;
static bool pinBootStrikesCleared = false;

static bool isValidEsp32S3Gpio(int pin, bool allowDisabled = true) {
  if (pin < 0) return allowDisabled;
  if (pin > 48) return false;
  if (pin >= 22 && pin <= 37) return false; // 22..25 нет, 26..37 Flash/OPI PSRAM на N16R8
  return true;
}

static void setDefaultPinConfig(PinConfig &c) {
#if TFT_CONTROLLER_ILI9488
  c.tftType = TFT_TYPE_ILI9488;
#elif TFT_CONTROLLER_ST7796
  c.tftType = TFT_TYPE_ST7796;
#elif TFT_CONTROLLER_ILI9486
  c.tftType = TFT_TYPE_ILI9486;
#elif TFT_CONTROLLER_ILI9342
  c.tftType = TFT_TYPE_ILI9342;
#elif TFT_CONTROLLER_ILI9481
  c.tftType = TFT_TYPE_ILI9481;
#elif TFT_CONTROLLER_NONE
  c.tftType = TFT_TYPE_NONE;
#elif TFT_CONTROLLER_ILI9341
  c.tftType = TFT_TYPE_ILI9341;
#else
  c.tftType = TFT_TYPE_ST7789;
#endif
  c.tftFreqMhz = (c.tftType == TFT_TYPE_ST7789 && !SD_SHARED_SPI) ? 80 : 40;
  c.tftCs     = TFT_CS;
  c.tftDc     = TFT_DC;
  c.tftRst    = TFT_RST;
  c.tftBlk    = TFT_BLK;
  c.tftSclk   = TFT_SCLK;
  c.tftMosi   = TFT_MOSI;
  c.tftInvert = TFT_INVERT;
  c.tftRgb    = TFT_RGB_ORDER;
  c.i2sBclk   = I2S_BCLK;
  c.i2sLrc    = I2S_LRC;
  c.i2sDout   = I2S_DOUT;
  c.ampEn     = (ENABLE_AMP_CTRL != 0);
  c.ampPin    = AMP_PWR_PIN;
  c.ampHigh   = (AMP_ACTIVE_HIGH != 0);
  c.sdShared  = (SD_SHARED_SPI != 0);
  c.sdCs      = SD_CS;
  c.sdSck     = SD_SCK;
  c.sdMosi    = SD_MOSI;
  c.sdMiso    = SD_MISO;
  c.enc1En    = (ENABLE_ENCODER != 0);
  c.enc1Clk   = ENC_CLK;
  c.enc1Dt    = ENC_DT;
  c.enc1Sw    = ENC_SW;
  c.enc1Steps = ENC_STEPS_PER_DETENT;
  c.enc1Rev   = (ENC_REVERSE != 0);
  c.enc2En    = (ENABLE_ENCODER2 != 0);
  c.enc2Clk   = ENC2_CLK;
  c.enc2Dt    = ENC2_DT;
  c.enc2Sw    = ENC2_SW;
  c.enc2Rev   = (ENC2_REVERSE != 0);
  c.btnUp     = BTN_UP;
  c.btnDown   = BTN_DOWN;
  c.btnOk     = BTN_OK;
  c.btnPwr    = BTN_PWR;
  c.irEn      = (ENABLE_IR_REMOTE != 0);
  c.irPin     = IR_RECEIVE_PIN;
  c.ledPin    = STANDBY_LED_PIN;
  c.touchType = (uint8_t)TOUCH_TYPE;
  c.touchCs   = TOUCH_CS;
  c.touchMiso = TOUCH_MISO;
  c.touchIrq  = TOUCH_IRQ;
  c.touchSda  = TOUCH_SDA;
  c.touchScl  = TOUCH_SCL;
  c.touchRst  = TOUCH_RST;
}

static void savePinConfig(const PinConfig &c) {
  Preferences p;
  p.begin("pins", false);
  p.putBool("custom", true);
  p.putUChar("tftType", c.tftType);
  p.putUChar("tftFreq", c.tftFreqMhz);
  p.putChar("tftCs", c.tftCs);
  p.putChar("tftDc", c.tftDc);
  p.putChar("tftRst", c.tftRst);
  p.putChar("tftBlk", c.tftBlk);
  p.putChar("tftSclk", c.tftSclk);
  p.putChar("tftMosi", c.tftMosi);
  p.putBool("tftInv", c.tftInvert);
  p.putBool("tftRgb", c.tftRgb);
  p.putChar("i2sBclk", c.i2sBclk);
  p.putChar("i2sLrc", c.i2sLrc);
  p.putChar("i2sDout", c.i2sDout);
  p.putBool("ampEn", c.ampEn);
  p.putChar("ampPin", c.ampPin);
  p.putBool("ampHigh", c.ampHigh);
  p.putBool("sdShr", c.sdShared);
  p.putChar("sdCs", c.sdCs);
  p.putChar("sdSck", c.sdSck);
  p.putChar("sdMosi", c.sdMosi);
  p.putChar("sdMiso", c.sdMiso);
  p.putBool("e1En", c.enc1En);
  p.putChar("e1Clk", c.enc1Clk);
  p.putChar("e1Dt", c.enc1Dt);
  p.putChar("e1Sw", c.enc1Sw);
  p.putUChar("e1Stp", c.enc1Steps);
  p.putBool("e1Rev", c.enc1Rev);
  p.putBool("e2En", c.enc2En);
  p.putChar("e2Clk", c.enc2Clk);
  p.putChar("e2Dt", c.enc2Dt);
  p.putChar("e2Sw", c.enc2Sw);
  p.putBool("e2Rev", c.enc2Rev);
  p.putChar("btnUp", c.btnUp);
  p.putChar("btnDn", c.btnDown);
  p.putChar("btnOk", c.btnOk);
  p.putChar("btnPwr", c.btnPwr);
  p.putBool("irEn", c.irEn);
  p.putChar("irPin", c.irPin);
  p.putChar("ledPin", c.ledPin);
  p.putUChar("tType", c.touchType);
  p.putChar("tCs", c.touchCs);
  p.putChar("tMiso", c.touchMiso);
  p.putChar("tIrq", c.touchIrq);
  p.putChar("tSda", c.touchSda);
  p.putChar("tScl", c.touchScl);
  p.putChar("tRst", c.touchRst);
  p.end();
}

static void resetPinConfigNvs() {
  Preferences p;
  p.begin("pins", false);
  p.clear();
  p.end();
}

static void loadPinConfig() {
  setDefaultPinConfig(pinCfg);
  pinCustomLoaded = false;
  pinSafeModeActive = false;

  // Аварийный сброс пинов удержанием кнопки BOOT (GPIO 0) при подаче питания (>2.5 сек)
  pinMode(0, INPUT_PULLUP);
  if (digitalRead(0) == LOW) {
    unsigned long t0 = millis();
    while (digitalRead(0) == LOW && (millis() - t0) < 2500UL) delay(20);
    if (digitalRead(0) == LOW) {
      resetPinConfigNvs();
      rtcPinMagic = 0x50494E53UL;
      rtcPinBootStrikes = 0;
      Serial.println("[PINS] Аварийный сброс пинов по кнопке BOOT!");
      return;
    }
  }

  // Защита от циклической перезагрузки из-за неверных пинов
  esp_reset_reason_t rr = esp_reset_reason();
  bool abnormal = (rr == ESP_RST_PANIC || rr == ESP_RST_INT_WDT ||
                   rr == ESP_RST_TASK_WDT || rr == ESP_RST_WDT);
  if (rtcPinMagic != 0x50494E53UL) {
    rtcPinMagic = 0x50494E53UL;
    rtcPinBootStrikes = 0;
  }
  if (abnormal) {
    if (rtcPinBootStrikes < 10) rtcPinBootStrikes++;
  } else {
    rtcPinBootStrikes = 0;
  }
  if (rtcPinBootStrikes >= 3) {
    pinSafeModeActive = true;
    Serial.println("[PINS] SAFE MODE: 3 сбоя подряд -> загружаем пины по умолчанию");
    return;
  }

  Preferences p;
  p.begin("pins", true);
  if (!p.getBool("custom", false)) {
    p.end();
    return;
  }
  auto rdPin = [&](const char* k, int8_t defVal, bool allowOff) -> int8_t {
    int8_t v = p.getChar(k, defVal);
    return isValidEsp32S3Gpio(v, allowOff) ? v : defVal;
  };
  uint8_t tt = p.getUChar("tftType", pinCfg.tftType);
  pinCfg.tftType    = (tt <= TFT_TYPE_NONE) ? tt : pinCfg.tftType;
  uint8_t tf = p.getUChar("tftFreq", pinCfg.tftFreqMhz);
  pinCfg.tftFreqMhz = (tf >= 10 && tf <= 80) ? tf : pinCfg.tftFreqMhz;
  pinCfg.tftCs      = rdPin("tftCs", pinCfg.tftCs, true);
  pinCfg.tftDc      = rdPin("tftDc", pinCfg.tftDc, false);
  pinCfg.tftRst     = rdPin("tftRst", pinCfg.tftRst, true);
  pinCfg.tftBlk     = rdPin("tftBlk", pinCfg.tftBlk, true);
  pinCfg.tftSclk    = rdPin("tftSclk", pinCfg.tftSclk, false);
  pinCfg.tftMosi    = rdPin("tftMosi", pinCfg.tftMosi, false);
  pinCfg.tftInvert  = p.getBool("tftInv", pinCfg.tftInvert);
  pinCfg.tftRgb     = p.getBool("tftRgb", pinCfg.tftRgb);
  pinCfg.i2sBclk    = rdPin("i2sBclk", pinCfg.i2sBclk, false);
  pinCfg.i2sLrc     = rdPin("i2sLrc", pinCfg.i2sLrc, false);
  pinCfg.i2sDout    = rdPin("i2sDout", pinCfg.i2sDout, false);
  pinCfg.ampEn      = p.getBool("ampEn", pinCfg.ampEn);
  pinCfg.ampPin     = rdPin("ampPin", pinCfg.ampPin, true);
  pinCfg.ampHigh    = p.getBool("ampHigh", pinCfg.ampHigh);
  pinCfg.sdShared   = p.getBool("sdShr", pinCfg.sdShared);
  pinCfg.sdCs       = rdPin("sdCs", pinCfg.sdCs, true);
  pinCfg.sdSck      = rdPin("sdSck", pinCfg.sdSck, true);
  pinCfg.sdMosi     = rdPin("sdMosi", pinCfg.sdMosi, true);
  pinCfg.sdMiso     = rdPin("sdMiso", pinCfg.sdMiso, true);
  pinCfg.enc1En     = p.getBool("e1En", pinCfg.enc1En);
  pinCfg.enc1Clk    = rdPin("e1Clk", pinCfg.enc1Clk, true);
  pinCfg.enc1Dt     = rdPin("e1Dt", pinCfg.enc1Dt, true);
  pinCfg.enc1Sw     = rdPin("e1Sw", pinCfg.enc1Sw, true);
  uint8_t stp       = p.getUChar("e1Stp", pinCfg.enc1Steps);
  pinCfg.enc1Steps  = (stp == 2 || stp == 4) ? stp : 4;
  pinCfg.enc1Rev    = p.getBool("e1Rev", pinCfg.enc1Rev);
  pinCfg.enc2En     = p.getBool("e2En", pinCfg.enc2En);
  pinCfg.enc2Clk    = rdPin("e2Clk", pinCfg.enc2Clk, true);
  pinCfg.enc2Dt     = rdPin("e2Dt", pinCfg.enc2Dt, true);
  pinCfg.enc2Sw     = rdPin("e2Sw", pinCfg.enc2Sw, true);
  pinCfg.enc2Rev    = p.getBool("e2Rev", pinCfg.enc2Rev);
  pinCfg.btnUp      = rdPin("btnUp", pinCfg.btnUp, true);
  pinCfg.btnDown    = rdPin("btnDn", pinCfg.btnDown, true);
  pinCfg.btnOk      = rdPin("btnOk", pinCfg.btnOk, true);
  pinCfg.btnPwr     = rdPin("btnPwr", pinCfg.btnPwr, true);
  pinCfg.irEn       = p.getBool("irEn", pinCfg.irEn);
  pinCfg.irPin      = rdPin("irPin", pinCfg.irPin, true);
  pinCfg.ledPin     = rdPin("ledPin", pinCfg.ledPin, true);
  uint8_t tchT      = p.getUChar("tType", pinCfg.touchType);
  pinCfg.touchType  = (tchT <= TOUCH_TYPE_CST3530) ? tchT : TOUCH_TYPE_NONE;
  pinCfg.touchCs    = rdPin("tCs", pinCfg.touchCs, true);
  pinCfg.touchMiso  = rdPin("tMiso", pinCfg.touchMiso, true);
  pinCfg.touchIrq   = rdPin("tIrq", pinCfg.touchIrq, true);
  pinCfg.touchSda   = rdPin("tSda", pinCfg.touchSda, true);
  pinCfg.touchScl   = rdPin("tScl", pinCfg.touchScl, true);
  pinCfg.touchRst   = rdPin("tRst", pinCfg.touchRst, true);
  p.end();
  pinCustomLoaded = true;
}

// --- Конфигурация дисплея ST7789V / ILI9341 / ILI9488 / ST7796S (runtime) ---
class LGFX : public lgfx::LGFX_Device {
lgfx::Panel_Device* _panel_ptr = nullptr;
lgfx::Bus_SPI       _bus_instance;
lgfx::Light_PWM     _light_instance;
lgfx::Touch_XPT2046 _touch_xpt;
public:
bool isLarge480 = false;
bool isHeadless = false;
LGFX(void) {}
void initPanel(const PinConfig &pc) {
  if (pc.tftType == TFT_TYPE_NONE) { isHeadless = true; return; }
  if (_panel_ptr) return;
  switch (pc.tftType) {
    case TFT_TYPE_ILI9341: _panel_ptr = new lgfx::Panel_ILI9341(); break;
    case TFT_TYPE_ILI9488: _panel_ptr = new lgfx::Panel_ILI9488(); break;
    case TFT_TYPE_ST7796:  _panel_ptr = new lgfx::Panel_ST7796();  break;
    case TFT_TYPE_ILI9486: _panel_ptr = new lgfx::Panel_ILI9486(); break;
    case TFT_TYPE_ILI9342: _panel_ptr = new lgfx::Panel_ILI9342(); break;
    case TFT_TYPE_ILI9481: _panel_ptr = new lgfx::Panel_ILI9481(); break;
    default:               _panel_ptr = new lgfx::Panel_ST7789();  break;
  }
  isLarge480 = (pc.tftType == TFT_TYPE_ILI9488 || pc.tftType == TFT_TYPE_ST7796 ||
                pc.tftType == TFT_TYPE_ILI9486 || pc.tftType == TFT_TYPE_ILI9481);
  {
    auto cfg = _bus_instance.config();
    cfg.spi_host    = SPI2_HOST;
    cfg.spi_mode    = 0;
    cfg.freq_write  = (uint32_t)constrain((int)pc.tftFreqMhz, 10, 80) * 1000000UL;
    cfg.freq_read   = 16000000;
    cfg.spi_3wire   = (!pc.sdShared && pc.tftType == TFT_TYPE_ST7789);
    cfg.use_lock    = true;
    cfg.dma_channel = SPI_DMA_CH_AUTO;
    cfg.pin_sclk    = pc.tftSclk;
    cfg.pin_mosi    = pc.tftMosi;
    cfg.pin_miso    = pc.sdShared ? pc.sdMiso : ((pc.touchType == TOUCH_TYPE_XPT2046 && pc.touchMiso >= 0) ? pc.touchMiso : -1);
    cfg.pin_dc      = pc.tftDc;
    _bus_instance.config(cfg);
    _panel_ptr->setBus(&_bus_instance);
  }
  {
    auto cfg = _panel_ptr->config();
    cfg.pin_cs       = pc.tftCs;
    cfg.pin_rst      = pc.tftRst;
    cfg.pin_busy     = -1;
    cfg.panel_width  = isLarge480 ? 320 : ((pc.tftType == TFT_TYPE_ILI9342) ? 320 : 240);
    cfg.panel_height = isLarge480 ? 480 : ((pc.tftType == TFT_TYPE_ILI9342) ? 240 : 320);
    cfg.offset_x     = 0;
    cfg.offset_y     = 0;
    // Всегда false в базовой конфигурации панели: LovyanGFX делает (invert ^ _cfg.invert),
    // поэтому управляем инверсией исключительно через tft.invertDisplay(tftInvert) без двойного XOR.
    cfg.invert       = false;
    cfg.rgb_order    = pc.tftRgb;
    _panel_ptr->config(cfg);
  }
  if (pc.tftBlk >= 0) {
    auto cfg = _light_instance.config();
    cfg.pin_bl      = pc.tftBlk;
    cfg.invert      = false;
    cfg.freq        = 44100;
    cfg.pwm_channel = 7;
    _light_instance.config(cfg);
    _panel_ptr->setLight(&_light_instance);
  }
  if (pc.touchType == TOUCH_TYPE_XPT2046 && pc.touchCs >= 0 && pc.touchMiso >= 0) {
    auto tcfg = _touch_xpt.config();
    tcfg.spi_host = SPI2_HOST;
    tcfg.freq     = 2000000;
    tcfg.pin_sclk = pc.tftSclk;
    tcfg.pin_mosi = pc.tftMosi;
    tcfg.pin_miso = pc.touchMiso;
    tcfg.pin_cs   = pc.touchCs;
    tcfg.pin_int  = pc.touchIrq;
    tcfg.bus_shared = true;
    _touch_xpt.config(tcfg);
    _panel_ptr->setTouch(&_touch_xpt);
  }
  setPanel(_panel_ptr);
}
// Перевод частичных областей перерисовки (320x240 -> 480x320) при большом экране
inline void setClipRect(int32_t x, int32_t y, int32_t w, int32_t h) {
  if (isHeadless) return;
  if (isLarge480) {
    int32_t sx = (x * 3) / 2;
    int32_t sy = (y * 4) / 3;
    int32_t sw = ((x + w) * 3 + 1) / 2 - sx;
    int32_t sh = ((y + h) * 4 + 2) / 3 - sy;
    lgfx::LGFX_Device::setClipRect(sx, sy, sw, sh);
  } else {
    lgfx::LGFX_Device::setClipRect(x, y, w, h);
  }
}
};
LGFX tft;
class ScaledCanvas : public LGFX_Sprite {
  LGFX* _targetTft = nullptr;
  lgfx::swap565_t* _rowBuf[2] = {nullptr, nullptr};
public:
  explicit ScaledCanvas(LGFX* parent) : LGFX_Sprite(parent), _targetTft(parent) {}
  inline void pushSprite(int32_t x, int32_t y) {
    if (!_targetTft || _targetTft->isHeadless) return;
    if (_targetTft && _targetTft->isLarge480 && x == 0 && y == 0) {
      const lgfx::swap565_t* srcBase = static_cast<const lgfx::swap565_t*>(getBuffer());
      if (!srcBase) return;
      if (!_rowBuf[0]) {
        _rowBuf[0] = static_cast<lgfx::swap565_t*>(heap_caps_malloc(480 * sizeof(lgfx::swap565_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA));
        _rowBuf[1] = static_cast<lgfx::swap565_t*>(heap_caps_malloc(480 * sizeof(lgfx::swap565_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA));
      }
      if (!_rowBuf[0] || !_rowBuf[1]) {
        LGFX_Sprite::setPivot(160.0f, 120.0f);
        LGFX_Sprite::pushRotateZoom(_targetTft, 240.0f, 160.0f, 0.0f, 1.5f, 4.0f / 3.0f);
        return;
      }
      // Быстрый целочисленный скейлер 320x240 -> 480x320 (3:2 по X, 4:3 по Y) с поддержкой setClipRect и двойной DMA-буферизацией
      int32_t cx = 0, cy = 0, cw = 480, ch = 320;
      _targetTft->getClipRect(&cx, &cy, &cw, &ch);
      if (cx < 0) { cw += cx; cx = 0; }
      if (cy < 0) { ch += cy; cy = 0; }
      if (cx + cw > 480) cw = 480 - cx;
      if (cy + ch > 320) ch = 320 - cy;
      if (cw <= 0 || ch <= 0) return;

      _targetTft->startWrite();
      _targetTft->setAddrWindow(cx, cy, cw, ch);
      int prevSy = -1;
      int curBuf = 0;
      const int startSx = (cx * 2) / 3;
      const int startPhase = cx % 3;
      for (int32_t dy = cy; dy < cy + ch; ++dy) {
        const int sy = (dy * 3) >> 2; // 0..319 -> 0..239
        if (sy != prevSy) {
          curBuf ^= 1;
          const lgfx::swap565_t* srcRow = srcBase + sy * 320;
          lgfx::swap565_t* dst = _rowBuf[curBuf];
          int sx = startSx;
          int ph = startPhase;
          for (int32_t i = 0; i < cw; ++i) {
            dst[i] = srcRow[sx];
            if (++ph >= 3) { ph = 0; ++sx; }
            else if (ph == 2) { ++sx; }
          }
          prevSy = sy;
        }
        _targetTft->writePixelsDMA(_rowBuf[curBuf], cw);
      }
      _targetTft->endWrite();
    } else {
      LGFX_Sprite::pushSprite(x, y);
    }
  }
  using LGFX_Sprite::pushSprite;
  bool pushFrameDirect(const uint16_t* src, int yOff = 0, int h = 240) {
    if (!_targetTft || _targetTft->isHeadless || !src) return false;
    if (_targetTft->isLarge480) return false;
    int32_t cx = 0, cy = 0, cw = 320, ch = 240;
    _targetTft->getClipRect(&cx, &cy, &cw, &ch);
    if (cx != 0 || cy != 0 || cw != 320 || ch != 240) return false;
    if (yOff < 0 || h <= 0 || yOff + h > 240) { yOff = 0; h = 240; }
    _targetTft->startWrite();
    _targetTft->setAddrWindow(0, yOff, 320, h);
    // At most 28800 bytes per transfer, below the S3 SPI transaction limit.
    for (int line = 0; line < h; line += 45) {
      const int n = min(45, h - line);
      _targetTft->writePixelsDMA(reinterpret_cast<const lgfx::swap565_t*>(src + (size_t)(yOff + line) * 320), (size_t)320 * n);
      while (_targetTft->dmaBusy()) vTaskDelay(1);
    }
    _targetTft->endWrite();
    return true;
  }
};
ScaledCanvas canvas(&tft);
LGFX_Sprite coverSprite(&tft);
LGFX_Sprite brandLogoSprite(&tft);     // Предрендеренный логотип COVER_SIZE x COVER_SIZE (96x96)
LGFX_Sprite brandLogoBigSprite(&tft);  // Предрендеренный логотип 232x232 для скринсейвера «Большая обложка»
extern bool hasCoverArt;

static inline LGFX_Sprite* activeCoverSpritePtr() {
  if (hasCoverArt && coverSprite.width() > 0 && coverSprite.height() > 0) return &coverSprite;
  if (brandLogoSprite.width() > 0 && brandLogoSprite.height() > 0) return &brandLogoSprite;
  return nullptr;
}

// Быстрое неблокирующее чтение локального времени (в отличие от getLocalTime(..., 5) никогда не блокирует loop())
static inline bool getFastLocalTime(struct tm* out) {
  time_t now = time(nullptr);
  if (now < 1700000000L) return false;
  localtime_r(&now, out);
  return true;
}

// Шрифт для основного спрайта canvas. Делегирует в общий VLW-кэш setSkinFont,
// чтобы не было двух конкурирующих кэшей на одном объекте (после loadFont
// _runtime_font пересоздаётся, и «чужой» указатель мог вернуть не тот размер).
static void setRussianFont(uint8_t size)
{
  setSkinFont(canvas, size);
}

// То же, что setRussianFont, но для произвольного LovyanGFX (скины плеера
// получают ссылку на спрайт canvas через renderPlayerSkin). Используется в
// player_skins.cpp для сглаженных шрифтов во всех скинах плеера.
// Кэш (gfx, size) -> указатель на шрифт. В LovyanGFX у каждого LGFXBase
// один _runtime_font: loadFont() пересоздаёт его (new VLWfont), поэтому
// на один gfx может быть загружен только ОДИН VLW-шрифт одновременно.
// При загрузке нового шрифта на gfx сбрасываются все старые слоты этого
// gfx (иначе по совпадению адреса после переиспользования памяти слот
// мог считаться валидным и возвращал «чужой» размер — ломались шрифты).
// Статически предзагруженные VLW-шрифты (12/16/20): загружаются ОДИН раз при старте
// и переключаются мгновенно через gfx.setFont() без malloc/free и парсинга Flash на каждом кадре.
void setSkinFont(LovyanGFX& gfx, uint8_t size)
{
#if ENABLE_VLW_RU_FONTS
  static lgfx::PointerWrapper vlwWrap12(fontVlwRu12);
  static lgfx::PointerWrapper vlwWrap16(fontVlwRu16);
  static lgfx::PointerWrapper vlwWrap20(fontVlwRu20);
  static lgfx::VLWfont vlwFont12;
  static lgfx::VLWfont vlwFont16;
  static lgfx::VLWfont vlwFont20;
  static bool vlwReady12 = false, vlwReady16 = false, vlwReady20 = false;
  static bool vlwInitDone = false;
  if (!vlwInitDone) {
    vlwInitDone = true;
    vlwReady12 = vlwFont12.loadFont(&vlwWrap12);
    vlwReady16 = vlwFont16.loadFont(&vlwWrap16);
    vlwReady20 = vlwFont20.loadFont(&vlwWrap20);
  }
  const lgfx::IFont* target = nullptr;
  if (size == 12 && vlwReady12) target = &vlwFont12;
  else if (size == 20 && vlwReady20) target = &vlwFont20;
  else if (vlwReady16) target = &vlwFont16;
  if (target) {
    if (gfx.getFont() != target) gfx.setFont(target);
    return;
  }
#endif
  const lgfx::IFont* fb = (size == 12) ? (const lgfx::IFont*)&fontRu12
                        : ((size == 20) ? (const lgfx::IFont*)&fontRu20 : (const lgfx::IFont*)&fontRu16);
  if (gfx.getFont() != fb) gfx.setFont(fb);
}

SPIClass sdSPI(HSPI);
Audio audio;
WebServer server(80);
DNSServer dnsServer;
YandexMusicClient ym;
MailruCloudClient mr;
KnigaVUhSource bookSource;
// --- Универсальный обработчик кнопок ---
enum BtnEvent {
BTN_NONE,
BTN_SHORT,
BTN_LONG,
BTN_DOUBLE
};
struct Button {
int8_t pin;
int8_t altPin = -1;
bool lastRaw = false;
bool stable = false;
unsigned long lastChangeMs = 0;
unsigned long pressStartMs = 0;
unsigned long lastRepeatMs = 0;
bool longFired = false;
bool waitingSecondTap = false;
unsigned long firstReleaseMs = 0;
explicit Button(int8_t p, int8_t alt = -1) : pin(p), altPin(alt) {}
void setPins(int8_t p, int8_t alt = -1) {
pin = p;
altPin = alt;
}
void resetDoubleTap() {
waitingSecondTap = false;
}
void begin() {
if (pin >= 0)    pinMode(pin, INPUT_PULLUP);
if (altPin >= 0) pinMode(altPin, INPUT_PULLUP);
}
bool isPressedRaw() const {
if (pin >= 0 && digitalRead(pin) == LOW) return true;
if (altPin >= 0 && digitalRead(altPin) == LOW) return true;
return false;
}
bool pollStep() {
unsigned long now = millis();
bool raw = isPressedRaw();
if (raw != lastRaw) {
lastRaw = raw;
lastChangeMs = now;
}
if (now - lastChangeMs >= BTN_DEBOUNCE_MS) {
if (raw != stable) {
stable = raw;
if (stable) {
pressStartMs = now;
lastRepeatMs = now;
longFired = false;
return true;
}
} else if (stable &&
(now - pressStartMs >= BTN_REPEAT_DELAY_MS) &&
(now - lastRepeatMs >= BTN_REPEAT_RATE_MS)) {
lastRepeatMs = now;
return true;
}
}
return false;
}
// Быстрый ускоряющийся скролл для меню радиостанций и плейлистов:
// короткое нажатие = 1; удержание 0.35..1.0 с = шаг 1 (90 мс);
// 1.0..2.0 с = шаг 2 (65 мс); >2.0 с = шаг 5 (55 мс)
int pollStepFast() {
unsigned long now = millis();
bool raw = isPressedRaw();
if (raw != lastRaw) {
lastRaw = raw;
lastChangeMs = now;
}
if (now - lastChangeMs >= BTN_DEBOUNCE_MS) {
if (raw != stable) {
stable = raw;
if (stable) {
pressStartMs = now;
lastRepeatMs = now;
longFired = false;
return 1;
}
} else if (stable) {
unsigned long held = now - pressStartMs;
if (held >= 350UL) {
unsigned long rate = (held >= 2000UL) ? 55UL : ((held >= 1000UL) ? 65UL : 90UL);
int step           = (held >= 2000UL) ? 5    : ((held >= 1000UL) ? 2    : 1);
if (now - lastRepeatMs >= rate) {
lastRepeatMs = now;
return step;
}
}
}
}
return 0;
}
BtnEvent pollEvent(unsigned long longMs = LONG_PRESS_MS) {
waitingSecondTap = false;
unsigned long now = millis();
bool raw = isPressedRaw();
if (raw != lastRaw) {
lastRaw = raw;
lastChangeMs = now;
}
if (now - lastChangeMs >= BTN_DEBOUNCE_MS) {
if (raw != stable) {
stable = raw;
if (stable) {
pressStartMs = now;
longFired = false;
} else {
if (!longFired) return BTN_SHORT;
}
} else if (stable && !longFired && (now - pressStartMs >= longMs)) {
longFired = true;
return BTN_LONG;
}
}
return BTN_NONE;
}
// Поддержка одиночного тапа, двойного тапа (для избранного) и долгого удержания
BtnEvent pollEventDouble(unsigned long longMs = LONG_PRESS_MS, unsigned long doubleMs = DOUBLE_TAP_MS) {
unsigned long now = millis();
bool raw = isPressedRaw();
if (raw != lastRaw) {
lastRaw = raw;
lastChangeMs = now;
}
if (now - lastChangeMs >= BTN_DEBOUNCE_MS) {
if (raw != stable) {
stable = raw;
if (stable) {
pressStartMs = now;
if (waitingSecondTap && (now - firstReleaseMs <= doubleMs)) {
waitingSecondTap = false;
longFired = true; // Не срабатывать ни как SHORT на отпускании, ни как LONG при удержании
return BTN_DOUBLE;
}
waitingSecondTap = false;
longFired = false;
} else {
if (!longFired) {
waitingSecondTap = true;
firstReleaseMs = now;
}
}
} else if (stable && !longFired && (now - pressStartMs >= longMs)) {
longFired = true;
waitingSecondTap = false;
return BTN_LONG;
}
}
if (waitingSecondTap && !stable && (now - firstReleaseMs >= doubleMs)) {
waitingSecondTap = false;
return BTN_SHORT;
}
return BTN_NONE;
}
};
Button btnUp(BTN_UP);
Button btnDown(BTN_DOWN);
Button btnOk(BTN_OK);
Button btnPause(-1);
Button btnPwr(BTN_PWR);
void applyButtonPins() {
  btnUp.setPins(pinCfg.btnUp);
  btnDown.setPins(pinCfg.btnDown);
  int8_t encSw1 = (pinCfg.enc1En && pinCfg.enc1Sw >= 0) ? pinCfg.enc1Sw : -1;
  int8_t encSw2 = (pinCfg.enc2En && pinCfg.enc2Sw >= 0) ? pinCfg.enc2Sw : -1;
  if (encSw1 >= 0) {
    // Есть энкодер: ENC_SW -> Ввод/Меню, отдельная кнопка BTN_OK (GPIO 8) -> Пауза/Продолжить
    btnOk.setPins(encSw1, encSw2);
    btnPause.setPins((pinCfg.btnOk >= 0 && pinCfg.btnOk != encSw1 && pinCfg.btnOk != encSw2) ? pinCfg.btnOk : -1);
  } else if (encSw2 >= 0) {
    btnOk.setPins(encSw2, -1);
    btnPause.setPins((pinCfg.btnOk >= 0 && pinCfg.btnOk != encSw2) ? pinCfg.btnOk : -1);
  } else {
    // Сборка без энкодера: оставляем BTN_OK как Ввод/Меню
    btnOk.setPins(pinCfg.btnOk, -1);
    btnPause.setPins(-1);
  }
  btnPwr.setPins(pinCfg.btnPwr);
  btnUp.begin();
  btnDown.begin();
  btnOk.begin();
  btnPause.begin();
  btnPwr.begin();
}
// =========================================================================
// Управление питанием внешнего усилителя (анти-щелчок + сон)
// =========================================================================
bool          ampIsOn         = false;
bool          ampManualMute   = false;
bool          ampPendingOn    = false;
unsigned long ampTurnOnAtMs   = 0;
void setAmpPower(bool on) {
if (pinCfg.ampEn && pinCfg.ampPin >= 0) {
bool level = pinCfg.ampHigh ? on : !on;
digitalWrite(pinCfg.ampPin, level ? HIGH : LOW);
if (ampIsOn != on) {
ampIsOn = on;
Serial.printf("[AMP] Усилитель %s (GPIO %d = %s)\n",
on ? "ВКЛ" : "ВЫКЛ", (int)pinCfg.ampPin, level ? "HIGH" : "LOW");
}
} else {
ampIsOn = on;
}
}
void initAmpPower() {
if (pinCfg.ampEn && pinCfg.ampPin >= 0) {
pinMode(pinCfg.ampPin, OUTPUT);
// Сразу выключаем усилитель до инициализации I2S, чтобы избежать щелчка при подаче питания
digitalWrite(pinCfg.ampPin, pinCfg.ampHigh ? LOW : HIGH);
ampIsOn = false;
Serial.printf("[AMP] Инициализация: GPIO %d (Active%s)\n",
(int)pinCfg.ampPin, pinCfg.ampHigh ? "HIGH" : "LOW");
}
}
void scheduleAmpOn(unsigned long delayMs = AMP_ON_DELAY_MS) {
if (!pinCfg.ampEn || pinCfg.ampPin < 0) return;
if (ampManualMute || ampIsOn) return;
ampPendingOn  = true;
ampTurnOnAtMs = millis() + delayMs;
}
void enableAmpBeforeBootSound() {
if (!pinCfg.ampEn || pinCfg.ampPin < 0) return;
if (!ampManualMute) {
setAmpPower(true);
delay(60);
}
}
// =========================================================================
// Ротационный энкодер (EC11 / KY-040) на прерываниях + код Грея (IRAM_ATTR)
// Подавляет дребезг контактов и не теряет щелчки во время отрисовки TFT/Wi-Fi
// =========================================================================
static const DRAM_ATTR int8_t ENC_QUAD_TABLE[16] = {
0, -1,  1,  0,
1,  0,  0, -1,
-1,  0,  0,  1,
0,  1, -1,  0
};
DRAM_ATTR volatile int8_t  rtEnc1Clk = -1, rtEnc1Dt = -1;
DRAM_ATTR volatile int8_t  rtEnc2Clk = -1, rtEnc2Dt = -1;
volatile uint8_t encPrevState = 0;
volatile int32_t encRawCount  = 0;
portMUX_TYPE     encMux       = portMUX_INITIALIZER_UNLOCKED;
volatile uint8_t enc2PrevState = 0;
volatile int32_t enc2RawCount  = 0;
portMUX_TYPE     enc2Mux       = portMUX_INITIALIZER_UNLOCKED;
void IRAM_ATTR enc2ISR() {
int8_t cPin = rtEnc2Clk, dPin = rtEnc2Dt;
if (cPin < 0 || dPin < 0) return;
uint8_t cur   = ((uint8_t)gpio_get_level((gpio_num_t)cPin) << 1) | (uint8_t)gpio_get_level((gpio_num_t)dPin);
uint8_t idx   = (uint8_t)((enc2PrevState << 2) | cur);
int8_t  delta = ENC_QUAD_TABLE[idx];
if (delta != 0) {
portENTER_CRITICAL_ISR(&enc2Mux);
enc2RawCount += delta;
portEXIT_CRITICAL_ISR(&enc2Mux);
}
enc2PrevState = cur;
}
void IRAM_ATTR encISR() {
int8_t cPin = rtEnc1Clk, dPin = rtEnc1Dt;
if (cPin < 0 || dPin < 0) return;
uint8_t cur   = ((uint8_t)gpio_get_level((gpio_num_t)cPin) << 1) | (uint8_t)gpio_get_level((gpio_num_t)dPin);
uint8_t idx   = (uint8_t)((encPrevState << 2) | cur);
int8_t  delta = ENC_QUAD_TABLE[idx];
if (delta != 0) {
portENTER_CRITICAL_ISR(&encMux);
encRawCount += delta;
portEXIT_CRITICAL_ISR(&encMux);
}
encPrevState = cur;
}
void initEncoder() {
rtEnc1Clk = (pinCfg.enc1En && pinCfg.enc1Clk >= 0 && pinCfg.enc1Dt >= 0) ? pinCfg.enc1Clk : -1;
rtEnc1Dt  = (rtEnc1Clk >= 0) ? pinCfg.enc1Dt : -1;
if (rtEnc1Clk >= 0 && rtEnc1Dt >= 0) {
pinMode(rtEnc1Clk, INPUT_PULLUP);
pinMode(rtEnc1Dt,  INPUT_PULLUP);
encPrevState = ((uint8_t)digitalRead(rtEnc1Clk) << 1) | (uint8_t)digitalRead(rtEnc1Dt);
encRawCount  = 0;
attachInterrupt(digitalPinToInterrupt(rtEnc1Clk), encISR, CHANGE);
attachInterrupt(digitalPinToInterrupt(rtEnc1Dt),  encISR, CHANGE);
Serial.printf("[ENC] Готов: CLK=GPIO%d, DT=GPIO%d, SW=GPIO%d (шагов/щелчок=%d, rev=%d)\n",
(int)rtEnc1Clk, (int)rtEnc1Dt, (int)pinCfg.enc1Sw, (int)pinCfg.enc1Steps, (int)pinCfg.enc1Rev);
}
rtEnc2Clk = (pinCfg.enc2En && pinCfg.enc2Clk >= 0 && pinCfg.enc2Dt >= 0) ? pinCfg.enc2Clk : -1;
rtEnc2Dt  = (rtEnc2Clk >= 0) ? pinCfg.enc2Dt : -1;
if (rtEnc2Clk >= 0 && rtEnc2Dt >= 0) {
pinMode(rtEnc2Clk, INPUT_PULLUP);
pinMode(rtEnc2Dt,  INPUT_PULLUP);
enc2PrevState = ((uint8_t)digitalRead(rtEnc2Clk) << 1) | (uint8_t)digitalRead(rtEnc2Dt);
enc2RawCount  = 0;
attachInterrupt(digitalPinToInterrupt(rtEnc2Clk), enc2ISR, CHANGE);
attachInterrupt(digitalPinToInterrupt(rtEnc2Dt),  enc2ISR, CHANGE);
Serial.printf("[ENC2] Готов: CLK=GPIO%d, DT=GPIO%d, SW=GPIO%d (rev=%d)\n",
(int)rtEnc2Clk, (int)rtEnc2Dt, (int)pinCfg.enc2Sw, (int)pinCfg.enc2Rev);
}
}
int readEncoder2Detents() {
if (rtEnc2Clk < 0 || rtEnc2Dt < 0) return 0;
static int32_t       lastRaw2Seen   = 0;
static unsigned long lastRaw2MoveMs = 0;
int32_t raw = 0;
portENTER_CRITICAL(&enc2Mux);
raw = enc2RawCount;
portEXIT_CRITICAL(&enc2Mux);
if (raw != lastRaw2Seen) {
  lastRaw2Seen   = raw;
  lastRaw2MoveMs = millis();
} else if (raw != 0 && (millis() - lastRaw2MoveMs > 300UL)) {
  portENTER_CRITICAL(&enc2Mux);
  if (enc2RawCount == raw) enc2RawCount = 0;
  portEXIT_CRITICAL(&enc2Mux);
  lastRaw2Seen = 0;
  return 0;
}
int spd = (pinCfg.enc1Steps == 2) ? 2 : 4;
int steps = raw / spd;
if (steps != 0) {
  portENTER_CRITICAL(&enc2Mux);
  enc2RawCount -= (int32_t)steps * spd;
  portEXIT_CRITICAL(&enc2Mux);
  lastRaw2Seen = raw - (int32_t)steps * spd;
}
if (pinCfg.enc2Rev) steps = -steps;
return steps;
}
int readEncoderDetents() {
if (rtEnc1Clk < 0 || rtEnc1Dt < 0) return 0;
static int32_t       lastRawSeen    = 0;
static unsigned long lastRawMoveMs  = 0;
int32_t raw = 0;
int detents = 0;
int spd = (pinCfg.enc1Steps == 2) ? 2 : 4;
portENTER_CRITICAL(&encMux);
raw = encRawCount;
detents = (int)(raw / spd);
if (detents != 0) {
encRawCount = raw - (int32_t)detents * spd;
raw = encRawCount;
}
portEXIT_CRITICAL(&encMux);
// Самовосстановление: если ручка в покое на фиксаторе >300 мс, сбрасываем мелкий остаток помех
if (raw != lastRawSeen) {
lastRawSeen   = raw;
lastRawMoveMs = millis();
} else if (raw != 0 && (millis() - lastRawMoveMs > 300UL)) {
if (digitalRead(rtEnc1Clk) == digitalRead(rtEnc1Dt)) {
portENTER_CRITICAL(&encMux);
encRawCount = 0;
portEXIT_CRITICAL(&encMux);
lastRawSeen = 0;
}
}
if (pinCfg.enc1Rev) detents = -detents;
if (detents != 0) {
Serial.printf("[ENC] %+d\n", detents);
}
return detents;
}
// --- Глобальные данные режимов ---
std::vector<Station>      stations;
std::vector<Mp3Track>     mp3Tracks;       // Активная очередь воспроизведения с microSD
std::vector<SdFolderItem> sdBrowseFolders; // Подпапки в открытой директории microSD
std::vector<Mp3Track>     sdBrowseTracks;  // Треки в открытой директории microSD
std::vector<WifiCred>     wifiCreds;       // Сохранённые сети Wi-Fi (/wifi.txt)
std::vector<YmTrack>      ymFavs;          // Избранное Яндекс Музыки (/ym_favs.txt)
std::vector<MailruTrack>  mrFavs;          // Избранное Облака Mail.ru (/mr_favs.txt)
std::vector<Mp3Track>     sdFavs;          // Избранное MP3 с microSD (/sd_favs.txt)
std::vector<Mp3Track>     usbBrowseTracks;
std::vector<SdFolderItem> usbBrowseFolders;
std::vector<Mp3Track>     usbFavs;
bool usbMounted = false;
bool usbMountAttempted = false;
uint32_t usbMountLastAttemptMs = 0;
bool activeLocalUsb = false;
bool usbStreamReady = false;
String usbBrowsePath = "/";
String usbPlayPath = "";
String usbPlayTitle = "";
bool usbPlayIsMix = false;
bool usbShuffle = false;
String usbCurTrackFolder = "";
uint32_t usbBrowseVer = 0;
Preferences prefs;
bool sourceEnabled[10] = {SOURCE_RADIO_DEFAULT, SOURCE_YANDEX_DEFAULT, SOURCE_MAILRU_DEFAULT, SOURCE_SD_DEFAULT, SOURCE_USB_DEFAULT, SOURCE_BOOK_DEFAULT, SOURCE_LBOOK_DEFAULT, true, true, true};
uint8_t sourceSkinId[10] = {0, 0, 0, 0, 0, 0, 0, 23, 0, 26};
uint8_t sourceMenuStyle = 0; // 0=Классика, 1=Hi-Fi Карусель, 2=Glass Neon 3x3, 3=Banner + Dock
bool tftRotate180 = false;
bool tftInvert    = TFT_INVERT;
String tzInfo     = TZ_INFO;
int pendingRadioPlayIdx = -1;
bool pendingRadioKeepMenu = false;
uint8_t activeBrightness = ACTIVE_BRIGHT; // Настраиваемая рабочая яркость (25..255 = 10..100%)
bool brightnessEditing = false;
static inline void applyTftRotation() {
  uint8_t baseRot = (pinCfg.tftType == TFT_TYPE_ILI9342) ? 0 : 1;
  tft.setRotation(tftRotate180 ? (baseRot + 2) : baseRot);
}
// Буфер имён 7 станций текущего окна для передачи в радио-скины (PlayerState).
String radioSkinStationNames[7];
int radioSkinStationCount = 0;
uint8_t sourceScreensaverMode[10] = {
  SCREEN_DIM_COVER_ART, SCREEN_DIM_COVER_ART, SCREEN_DIM_COVER_ART,
  SCREEN_DIM_COVER_ART, SCREEN_DIM_COVER_ART, SCREEN_DIM_COVER_ART,
  SCREEN_DIM_COVER_ART, SCREEN_DIM_COVER_ART, SCREEN_DIM_COVER_ART,
  SCREEN_DIM_COVER_ART
};
int sourceMenuCursor = 0;
int settingsCursor = 0;
int equalizerCursor = 0;
int equalizerBassDb = 0;
int equalizerTrebleDb = 0;
int equalizerLoudness = 0; // 0..10, volume-dependent compensation
int equalizerBalance = 0;  // -10 (L) .. 0 (C) .. +10 (R)
volatile bool equalizerAutoNorm = false;     // Мягкая автонормализация громкости (AGC)
volatile bool autoNormResetPending = true;   // Сброс на -6 дБ при смене станции/трека
int wifiApCursor = 0;
int autoOffCursor = 0;
bool autoOffEditing = false;
int autoOffMinutes = 30;
bool autoOffEnabled = false;
int screenDimCursor = 0;
bool screenDimModeDropdownOpen = false;
int screenDimDropdownCursor = 0;
int screenDimDropdownKind = 0;
int screenDimSettingsSource = 0;
int screenDimSeconds = 30;
bool screenDimEnabled = false;
int screensaverSeconds = 10;
bool screensaverEnabled = false;
int legacyScreensaverMode = SCREEN_DIM_COVER_ART;
bool screenDimSettingsNeedsMigration = false;
int startupMode = 0; // 0 = последний источник/трек, 1 = выбор источника при запуске
int startupModeCursor = 0;
bool startupSourceMenuActive = false;
bool startupNetworkModePending = false;
bool localModeStartPending = false;
bool startupLocalRestorePending = false;
bool startupRestoreYandexPending = false;
bool startupRestoreMailruPending = false;
bool lastYmShuffle = false;
bool wifiBackgroundConnect = false;
uint8_t wifiBackgroundCredIndex = 0;
unsigned long wifiBackgroundCredStartMs = 0;
bool lastPlaybackValid = false;
AppMode lastPlayedMode = MODE_RADIO;
String lastRadioUrl = "";
String lastLocalTrackPath = "";
String lastLocalQueuePath = "/";
String lastLocalQueueTitle = "";
int lastLocalIndex = 0;
bool lastLocalUsb = false;
bool lastLocalShuffle = false;
bool lastLocalMix = false;
String lastYmTrackId = "";
int lastYmSourceIndex = 0;
String lastMrTrackWeblink = "";
String lastMrPlayWeblink = "";
String lastMrPlayTitle = "";
bool lastMrShuffle = false;
bool lastMrMix = false;
bool isScreenDimmed = false;
bool screenDimFadeActive = false;
unsigned long screenDimFadeStartMs = 0;
bool musicSaverActive = false;
uint8_t randomScreensaverSkin = 0;
unsigned long randomScreensaverChangedMs = 0;
unsigned long screensaverWakeGuardUntilMs = 0;
unsigned long lastScreensaverFrameMs = 0;
unsigned long lastUserActivityMs = 0;
int settingsScrollOffset = 0;
// Прокрутка (marquee) для длинных названий треков в скринсейверах
int           screensaverMarqueeOffset      = 0;
int           screensaverMarqueeDir         = 1;
unsigned long screensaverMarqueePauseUntil  = 0;
int           screensaverMarqueeRange       = 0;   // максимальный перелив текста (px) за кадр
int sourceToggleCursor = 0;
int irLearnCursor = 0;
bool irLearning = false;
unsigned long irLearnStartMs = 0;
// --- Инъекция команд ИК-пульта в общий тракт управления (кнопки/энкодер) ---
int      irInjectUpSteps   = 0;
int      irInjectDownSteps = 0;
BtnEvent irInjectOkEv      = BTN_NONE;
USBMSCFSClass USBMSCFS;
#if ENABLE_IR_REMOTE
struct IrKeyBinding { uint64_t code=0; uint16_t protocol=0; bool valid=false; };
IRrecv*       irRecv          = nullptr;
decode_results irResults;
String        irLastSeenText  = "";
unsigned long irLastSeenMs    = 0;
extern const char* irActionNames[];
// Порядок соответствует списку обучения. При изменении порядка поднимите IR_BINDINGS_VER.
enum IrAction {
IR_UP, IR_DOWN, IR_OK, IR_BACK, IR_SOURCE_MENU, IR_PLAYLIST,
IR_PAUSE, IR_NEXT, IR_PREV, IR_STOP,
IR_VOL_UP, IR_VOL_DOWN, IR_MUTE,
IR_FAVORITE, IR_SHUFFLE, IR_STANDBY,
IR_SRC_RADIO, IR_SRC_YANDEX, IR_SRC_MAILRU, IR_SRC_SD, IR_SRC_USB, IR_SRC_NEXT,
IR_ACTION_COUNT
};
IrKeyBinding irKeys[IR_ACTION_COUNT];
// Состояние удержания кнопки пульта (в ИК нет события "отпускание" — ловим по тишине)
int           irHoldAction   = -1;
unsigned long irHoldStartMs  = 0;
unsigned long irHoldLastMs   = 0;
unsigned long irLastFrameMs  = 0;
int           irLastAction   = -1;
int           irMuteSavedVol = 0;
#endif
int     currentStation    = 0;
int     currentMp3        = 0;
int     menuCursor        = 0;
int     radioActionTarget = 0;
int     radioActionCursor = 0;
uint32_t stationsVer      = 1;
String   radioGenreFilter = ""; // "" = Все, "__FAV__" = Избранное, иначе название жанра
int     ctxActionTarget   = 0;
int     ctxActionCursor   = 0;
bool    mrBrowseIsFavs    = false;
bool    sdBrowseIsFavs    = false;
bool    ymTracksViewingFavs = false;
bool    bootSoundActive   = false;
unsigned long bootSoundEndMs = 0;
// Всплывающее уведомление (Toast) на экране
String        toastMsg     = "";
bool          toastStar    = false;
unsigned long toastUntilMs = 0;
int     volume         = DEFAULT_VOLUME;
AppMode activeMode     = MODE_RADIO;
UIState uiState        = STATE_RADIO;
bool    sdMounted      = false;
bool    browseIsUsb    = false;   // Какой носитель сейчас показан в общем файловом браузере (SD/USB)
bool    audioPaused    = false;
bool    mp3EofPending  = false;
bool    ymEofPending   = false;
bool    mrEofPending   = false;
bool    bookEofPending = false;
uint32_t bookResumePos = 0; // отложенная позиция возобновления (байты), 0 = нет
unsigned long bookResumeWaitStartMs = 0; // когда начали ждать готовности файла для resume
// «Сторож» позиции книги: аудиобиблиотека при потере потока/ошибке декодера
// сама переподключается к URL с начала (connecttohost(m_lastHost)). Для
// knigavuhe.org (Accept-Ranges: bytes) позицию можно восстановить через
// setAudioFilePosition — храним последнюю «здоровую» позицию и флаг восстановления.
LocalBookSource lbookSource;
unsigned long bookSaveSoonAtMs = 0;
uint32_t lbookResumePos = 0;
unsigned long lbookResumeWaitStartMs = 0;
unsigned long lbookResumeRetryAtMs = 0;
unsigned long lbookSaveSoonAtMs = 0;
volatile bool lbookEofPending = false;
int lbookMenuCursor = 0;
bool lbookCardIsUsb = false;
String lbookCardPath = "";
std::vector<LocalBookChapter> lbookCardChapters;
// --- Подкасты (RSS + поиск iTunes, фоновая загрузка в netBackgroundTask) ---
enum PodCmdType {
  POD_CMD_NONE = 0,
  POD_CMD_OPEN_PLAY,
  POD_CMD_PLAY_EPISODE,
  POD_CMD_SEARCH
};
PodcastSource podcastSource;
StaroeRadioSource staroeSource;
uint32_t          staroeResumePos = 0;
unsigned long     staroeResumeWaitStartMs = 0;
unsigned long     staroeLastSaveMs = 0;
volatile uint32_t staroePendingTitleId = 0;
int               staroeMenuCursor     = 0;
volatile bool     staroeEofPending     = false;
volatile bool     staroeSearchPending  = false;
volatile bool     staroeSearchDone     = false;
String            staroeSearchQuery    = "";
String            staroeSearchJson     = "[]";
String            staroeSearchErr      = "";
// --- МДС — Модель для сборки (MODE_MDS) ---
enum MdsCmdType {
  MDS_CMD_NONE = 0,
  MDS_CMD_BROWSE,
  MDS_CMD_SEARCH,
  MDS_CMD_PLAY,
  MDS_CMD_RANDOM,
  MDS_CMD_DL_FILE,
  MDS_CMD_DL_FOLDER
};
MdsSource         mdsSource;
volatile MdsCmdType mdsPendingCmd      = MDS_CMD_NONE;
volatile bool     mdsBusy              = false;
volatile bool     mdsBrowseDone        = false;
volatile bool     mdsSearchDone        = false;
volatile bool     mdsPlayReady         = false;
volatile bool     mdsEofPending        = false;
String            mdsCmdArg1           = "";
String            mdsCmdArg2           = "";
String            mdsBrowsePath        = "";
std::vector<MdsCatalogItem> mdsBrowseItems;
std::vector<MdsCatalogItem> mdsPlayQueue;
int               mdsPlayIdx           = -1;
String            mdsBrowseJson        = "[]";
String            mdsBrowseErr         = "";
String            mdsSearchJson        = "[]";
String            mdsSearchErr         = "";
String            mdsReadyKey          = "";
String            mdsReadyTitle        = "";
String            mdsReadyUrl          = "";
uint32_t          mdsResumePos         = 0;
unsigned long     mdsResumeWaitStartMs = 0;
unsigned long     mdsLastSaveMs        = 0;
uint32_t          mdsWatchPos          = 0;
uint32_t          mdsLastFileSize      = 0;
uint32_t          mdsRestorePos        = 0;
unsigned long     mdsRestoreStartMs    = 0;
unsigned long     mdsWatchLastMs       = 0;
unsigned long     mdsProgressAtMs      = 0;
unsigned long     mdsLastReconnectMs   = 0;
uint8_t           mdsReconnectRetries  = 0;
uint32_t          mdsLastRetryPos      = 0;
int               mdsMenuCursor        = 0;
bool              mdsMenuInCatalog     = false;
int               mdsActionKind        = 0; // 0=файл каталога, 1=папка каталога, 2=полка
int               mdsActionCursor      = 0;
String            mdsActionKey         = "";
String            mdsActionTitle       = "";
String            mdsActionPath        = "";
volatile bool     mdsDlActive          = false;
volatile bool     mdsDlCancel          = false;
volatile uint8_t  mdsDlPct             = 0;
bool              mdsDlToUsb           = false;
String            mdsDlMsg             = "";
// --- Торрент-раздачи через TorrServer (MODE_TORRENT) ---
enum TorrCmdType {
  TORR_CMD_NONE = 0,
  TORR_CMD_PING,
  TORR_CMD_LIST,
  TORR_CMD_OPEN,
  TORR_CMD_ADD,
  TORR_CMD_UPLOAD,
  TORR_CMD_DEL,
  TORR_CMD_DL_SD
};
static constexpr size_t TORR_UPLOAD_MAX_BYTES = 262144;
uint8_t*          torrUploadBuf        = nullptr;
size_t            torrUploadLen        = 0;
String            torrUploadName       = "";
bool              torrUploadOverflow   = false;
TorrServerSource  torrSource;
volatile TorrCmdType torrPendingCmd    = TORR_CMD_NONE;
volatile bool     torrBusy             = false;
volatile bool     torrCmdDone          = false;
volatile bool     torrEofPending       = false;
volatile bool     torrAutoPlayReady    = false;
int               torrAutoPlayIdx      = 0;
int               torrTrackMenuCursor  = 0;
String            torrCmdArg1          = "";
String            torrResultJson       = "{}";
String            torrStatusText       = "";
String            torrLastErr          = "";
volatile bool     torrDlActive         = false;
volatile bool     torrDlCancel         = false;
int               torrDlCur            = 0;
int               torrDlTotal          = 0;
uint8_t           torrDlPct            = 0;
String            torrDlFile           = "";
String            torrDlMsg            = "";
// --- Облачное OTA-обновление с GitHub Releases ---
String            ghLatestVer          = "";
String            ghLatestUrl          = "";
bool              ghUpdateAvail        = false;
bool              ghCheckEnabled       = true;
bool              ghAutoUpdate         = false;
volatile bool     ghCheckPending       = false;
volatile bool     ghOtaStartPending    = false;
volatile bool     ghOtaRunning         = false;
volatile bool     ghOtaRestartPending  = false;
volatile uint8_t  ghOtaPct             = 0;
String            ghCheckMsg           = "";
unsigned long     ghLastCheckMs        = 0;
unsigned long     standbyEnteredMs     = 0;

static int compareFwVersions(const String& a, const String& b) {
  auto parseVer = [](const String& s, int& maj, int& minv) {
    maj = 0; minv = 0;
    size_t i = 0;
    while (i < s.length() && !isdigit((unsigned char)s[i])) ++i;
    while (i < s.length() && isdigit((unsigned char)s[i])) { maj = maj * 10 + (s[i] - '0'); ++i; }
    if (i < s.length() && s[i] == '.') {
      ++i;
      while (i < s.length() && isdigit((unsigned char)s[i])) { minv = minv * 10 + (s[i] - '0'); ++i; }
    }
  };
  int am, an, bm, bn;
  parseVer(a, am, an);
  parseVer(b, bm, bn);
  if (am != bm) return (am > bm) ? 1 : -1;
  if (an != bn) return (an > bn) ? 1 : -1;
  return 0;
}
uint32_t podResumePos = 0;
unsigned long podResumeWaitStartMs = 0;
unsigned long podResumeRetryAtMs = 0;
unsigned long podSaveSoonAtMs = 0;
volatile bool podEofPending = false;
int podMenuCursor = 0;
PodCmdType podPendingCmd = POD_CMD_NONE;
String podPendingArg = "";
int podPendingEp = -1;
uint32_t podCmdGen = 0;
volatile bool podBusy = false;
volatile bool podResultReady = false;
bool podResultOk = false;
PodCmdType podResultAction = POD_CMD_NONE;
String podResultErr = "";
volatile bool podSearchBusy = false;
String podSearchErr = "";
std::vector<PodcastSearchItem> podSearchResults;
uint32_t bookWatchPos = 0;            // последняя здоровая позиция (байты)
uint32_t bookRestorePos = 0;          // позиция, которую надо восстановить (0 = не надо)
unsigned long bookRestoreStartMs = 0; // когда обнаружили сброс
uint32_t bookWatchLastPos = 0;        // позиция на прошлом тике (для детекта сброса)
unsigned long bookWatchLastMs = 0;    // время прошлого тика
// Книжный UI: под-экран и курсоры
enum BookScreen {
  BOOK_SCR_PLAYER = 0,
  BOOK_SCR_SHELF,     // книжная полка
  BOOK_SCR_CARD       // карточка книги: главы + кнопка «Удалить»
};
BookScreen bookScreen = BOOK_SCR_PLAYER;
int bookMenuCursor = 0;
String bookStatusText = "";
String bookCardUrl = "";      // URL книги, открытой в карточке
int bookCardChapterCursor = 0; // курсор списка глав в карточке
// Фоновая очередь команд «Книга в ухе» (выполняется в netBackgroundTask без блокировки loop())
enum BookCmdType {
  BOOK_CMD_NONE = 0,
  BOOK_CMD_OPEN_PLAY,
  BOOK_CMD_PLAY_CHAPTER,
  BOOK_CMD_OPEN_CARD,
  BOOK_CMD_FETCH_CHAPTERS,
  BOOK_CMD_SEARCH
};
volatile bool bookBusy = false;
BookCmdType bookPendingCmd = BOOK_CMD_NONE;
String bookPendingUrl = "";
int bookPendingChapter = -1;
uint32_t bookCmdGen = 0;
bool bookResultReady = false;
bool bookResultOk = false;
BookCmdType bookResultAction = BOOK_CMD_NONE;
String bookResultUrl = "";
String bookResultErr = "";
// Кэш фоновой загрузки глав для веб-интерфейса (/api/book/chapters)
bool bookChaptersBusy = false;
bool bookSearchBusy = false;
String bookSearchQuery;
String bookSearchErr;
std::vector<BookSearchItem> bookSearchResults;
String bookFetchedChaptersUrl = "";
String bookFetchedChaptersTitle = "";
std::vector<BookChapter> bookFetchedChapters;
// Файловый менеджер microSD (Winamp)
String   sdBrowsePath     = "/";
String   sdPlayPath       = "";
String   sdPlayTitle      = "";
bool     sdPlayIsMix      = false;
bool     sdShuffle        = false;
String   sdCurTrackFolder = "";
uint32_t sdBrowseVer      = 0;
// Режим автоперехода: true = зациклить текущую папку, false = перейти к следующей папке
bool     sdAutoAdvanceFolder = false;
// Режим точки доступа Wi-Fi (AP Setup Portal)
bool     apPortalActive        = false;
bool     apConnectRequested    = false;
bool     staReconnectRequested = false;
unsigned long apNoClientsSinceMs = 0;
String   activeWifiSsid        = "";
// Метаданные потока / трека
String   streamStationName = "";
String   streamIcyDesc     = "";
String   streamRawTitle    = "";
String   trackArtist       = "";
String   trackName         = "";
String   trackAlbum        = "";
String   streamCodec       = "";
uint32_t streamBitrateKbps = 0;
uint32_t streamSampleRate  = 0;
// Состояние Яндекс Музыки (синхронизируется через netMutex)
int           ymSourceIdx        = 0;
int           ymTrackIdx         = -1;
bool          ymBusy             = false;
String        ymStatusText       = "";
uint32_t      ymTrackDurationSec = 0;
unsigned long ymTrackStartMs     = 0;
int           ymConsecutiveFails = 0;
YmCmdType     ymPendingCmd       = YM_CMD_NONE;
int           ymPendingArg       = 0;
bool          ymPendingSkip      = false;
uint32_t      ymPendingPlayedSec = 0;
uint32_t      ymCmdGen           = 0;
String        ymPendingToken     = "";
bool          ymTokenUpdatePending = false;
bool          ymTokenClearPending  = false;
bool          ymStreamReady      = false;
String        ymReadyUrl         = "";
String        ymReadyTitle       = "";
String        ymReadyArtist      = "";
String        ymReadyAlbum       = "";
String        ymReadyCoverUrl    = "";
uint32_t      ymReadyBitrate     = 0;
uint32_t      ymReadyDurationSec = 0;
// Состояние Облака Mail.ru (синхронизируется через netMutex)
int           mrTrackIdx         = 0;
bool          mrBusy             = false;
bool          mrShuffle          = false;
String        mrStatusText       = "";
int           mrConsecutiveFails = 0;
bool          mrMenuResetPending = false;
bool          mrOpenMenuPending  = false;
MrCmdType     mrPendingCmd       = MR_CMD_NONE;
int           mrPendingArg       = 0;
uint32_t      mrCmdGen           = 0;
bool          mrScanning         = false;
String        mrCurTrackFolder   = "";
bool          mrStreamReady      = false;
String        mrReadyUrl         = "";
String        mrReadyRawName     = "";
String        mrReadyCoverUrl    = "";
String        mrReadyTrackFolder = "";
// Бегущая строка
int           marqueeOffset     = 0;
int           marqueeDir        = 1;
unsigned long marqueePauseUntil = 0;
bool          classicPanelNeedsScroll = false;
// Бегущая строка для скинов плеера (0/1/11/12)
int           playerMarqueeOffset     = 0;
int           playerMarqueeDir        = 1;
unsigned long playerMarqueePauseUntil = 0;
int           playerMarqueeRange      = 0;
// Реальный стерео VU-метр (из Audio::evt_vu)
float         vuTargetL     = 0.0f;
float         vuTargetR     = 0.0f;
float         vuPeakTargetL = 0.0f;
float         vuPeakTargetR = 0.0f;
unsigned long vuLastEventMs = 0;
float vuSmoothL = 0.0f;
float vuSmoothR = 0.0f;
float vuPeakL   = 0.0f;
float vuPeakR   = 0.0f;
float screensaverSpectrumTarget[15] = {};
float screensaverSpectrumSmooth[15] = {};
float screensaverSpectrumPeak[15] = {};
unsigned long screensaverSpectrumLastEventMs = 0;
int   bufPercent = 0;
unsigned long menuLastActivity = 0;
bool needFullRedraw   = true;
bool wasWifiConnected = false;
// Умный сторож автопереподключения потока Интернет-радио (при живом Wi-Fi)
bool          radioEverPlayed         = false;
unsigned long radioConnectStartMs     = 0;
unsigned long radioStablePlayStartMs  = 0;
unsigned long radioLastAudioActiveMs  = 0;
unsigned long radioNextRetryMs        = 0;
uint8_t       radioRetryCount         = 0;
bool          radioDeadStopped        = false;

static void resetRadioWatchdog(bool startingConnect) {
  const unsigned long now = millis();
  radioEverPlayed        = false;
  radioConnectStartMs    = startingConnect ? now : 0;
  radioStablePlayStartMs = 0;
  radioLastAudioActiveMs = now;
  radioNextRetryMs       = 0;
  radioRetryCount        = 0;
  radioDeadStopped       = false;
}

static void serviceRadioStreamWatchdog() {
  if (activeMode != MODE_RADIO || uiState == STATE_STANDBY || uiState == STATE_TV || iptvSource.active || audioPaused || stations.empty()) {
    radioNextRetryMs = 0;
    return;
  }
  if (WiFi.status() != WL_CONNECTED || radioDeadStopped) return;
  const unsigned long now = millis();
  const bool flowing = audio.isRunning() && (audio.getBitRate() > 0 || audio.inBufferFilled() > 4096U);
  if (flowing) {
    radioLastAudioActiveMs = now;
    radioRetryCount = 0;
    radioNextRetryMs = 0;
    if (radioStablePlayStartMs == 0) radioStablePlayStartMs = now;
    if (!radioEverPlayed && (now - radioStablePlayStartMs >= 4000UL)) {
      radioEverPlayed = true;
    }
    if (trackName == "Переподключение...") {
      trackName = streamStationName.length() ? streamStationName : stations[currentStation].name;
      needFullRedraw = true;
    }
    return;
  }
  radioStablePlayStartMs = 0;
  if (radioRetryCount == 0 &&
      (now - radioConnectStartMs < 9000UL) &&
      (now - radioLastAudioActiveMs < 5500UL)) {
    return;
  }
  if (radioNextRetryMs == 0) {
    if (!radioEverPlayed && radioRetryCount >= 1) {
      radioDeadStopped = true;
      audio.stopSong();
      trackName = "Станция недоступна";
      trackArtist = "";
      needFullRedraw = true;
      Serial.println("[RADIO-WD] Station unreachable, stopped retries");
      return;
    }
    static const unsigned long kBackoffMs[5] = {6000UL, 10000UL, 15000UL, 30000UL, 60000UL};
    const uint8_t idx = (radioRetryCount < 5) ? radioRetryCount : 4;
    radioNextRetryMs = now + (radioEverPlayed ? kBackoffMs[idx] : 6000UL);
    if (trackName != "Переподключение...") {
      trackName = "Переподключение...";
      trackArtist = "";
      needFullRedraw = true;
    }
    return;
  }
  if (now >= radioNextRetryMs) {
    radioNextRetryMs = 0;
    if (radioRetryCount < 250) radioRetryCount++;
    radioConnectStartMs = now;
    radioLastAudioActiveMs = now;
    String stUrl = stations[currentStation].url;
    stUrl.trim();
    if (stUrl.startsWith("http://") || stUrl.startsWith("https://")) {
      Serial.printf("[RADIO-WD] Reconnect #%u (everPlayed=%d): %s\n",
                    (unsigned)radioRetryCount, (int)radioEverPlayed, stUrl.c_str());
      audio.stopSong();
      audio.connecttohost(stUrl.c_str());
    } else {
      radioDeadStopped = true;
      trackName = "Неверный URL";
      needFullRedraw = true;
    }
  }
}
bool standbyOnBoot = false;
bool standbyWasPlaying = true;
bool standbyLedPwmReady = false;
// --- Общие данные фоновой сетевой задачи (Яндекс + Облако Mail.ru + Погода + Обложки) ---
SemaphoreHandle_t netMutex = nullptr;
// Обложка
uint8_t*      coverJpgBuf      = nullptr;
size_t        coverJpgLen      = 0;
bool          coverJpgReady    = false;
bool          hasCoverArt      = false;
bool          coverRequestInFlight = false;
volatile bool coverRestoreStationLogo = false;
unsigned long radioCoverFallbackAtMs = 0;
String        currentCoverUrl  = "";
String        pendingCoverUrl  = "";
String        coverDirectUrl   = "";
String        coverReqArtist   = "";
String        coverReqTrack    = "";
String        coverLastQuery   = "";
bool          coverReqIsBook   = false;
String        coverSaveDir     = "";
bool          coverSaveIsUsb   = false;
uint32_t      coverReqStaroeId = 0;
bool          pendingCoverIsBook = false;
String        pendingCoverSaveDir = "";
bool          pendingCoverSaveIsUsb = false;
uint32_t      pendingCoverStaroeId = 0;
bool          coverReqPending  = false;
uint32_t      coverReqGen      = 0;
unsigned long coverNotBeforeMs = 0;
// Погода
String        weatherCity       = DEFAULT_WEATHER_CITY;
float         weatherLat        = DEFAULT_WEATHER_LAT;
float         weatherLon        = DEFAULT_WEATHER_LON;
bool          weatherCoordsOk   = true;
float         weatherTempC      = 0.0f;
int           weatherCode       = -1;
bool          weatherValid      = false;
int           weatherHumidity   = -1;     // % (-1 = нет данных)
int           weatherPressureMm = -1;     // мм рт. ст. (-1 = нет данных)
float         weatherWindMs     = -1.0f;  // м/с (<0 = нет данных)
uint8_t       weatherProvider   = 0;      // 0=Open-Meteo, 1=Narodmon, 2=OpenWeatherMap, 3=MQTT
String        weatherApiKey     = "";     // Ключ OWM или Narodmon
uint32_t      weatherSensorId   = 0;      // ID датчика Narodmon
String        weatherMqttTopic  = "";     // Топик MQTT температуры
unsigned long weatherMqttLastMs = 0;
bool          weatherReqNow     = true;
unsigned long lastWeatherMs     = 0;
// --- Автоопределение и ремонт кодировок (CP1251, CP1251-как-Latin1, двойной UTF-8, NFD) ---
bool isValidUtf8(const String& s) {
size_t i = 0, len = s.length();
while (i < len) {
uint8_t c = (uint8_t)s[i];
if (c < 0x80) {
i++;
} else if ((c & 0xE0) == 0xC0) {
if (c < 0xC2 || i + 1 >= len || ((uint8_t)s[i + 1] & 0xC0) != 0x80) return false;
i += 2;
} else if ((c & 0xF0) == 0xE0) {
if (i + 2 >= len || ((uint8_t)s[i + 1] & 0xC0) != 0x80 || ((uint8_t)s[i + 2] & 0xC0) != 0x80) return false;
i += 3;
} else if ((c & 0xF8) == 0xF0) {
if (i + 3 >= len || ((uint8_t)s[i + 1] & 0xC0) != 0x80 || ((uint8_t)s[i + 2] & 0xC0) != 0x80 || ((uint8_t)s[i + 3] & 0xC0) != 0x80) return false;
i += 4;
} else {
return false;
}
}
return true;
}
uint32_t nextUtf8Codepoint(const String& s, size_t& i) {
size_t len = s.length();
if (i >= len) return 0;
uint8_t c = (uint8_t)s[i];
if (c < 0x80) { i++; return c; }
if ((c & 0xE0) == 0xC0 && i + 1 < len) {
uint32_t cp = ((uint32_t)(c & 0x1F) << 6) | ((uint8_t)s[i + 1] & 0x3F);
i += 2;
return cp;
}
if ((c & 0xF0) == 0xE0 && i + 2 < len) {
uint32_t cp = ((uint32_t)(c & 0x0F) << 12) | ((uint32_t)((uint8_t)s[i + 1] & 0x3F) << 6) | ((uint8_t)s[i + 2] & 0x3F);
i += 3;
return cp;
}
if ((c & 0xF8) == 0xF0 && i + 3 < len) {
uint32_t cp = ((uint32_t)(c & 0x07) << 18) | ((uint32_t)((uint8_t)s[i + 1] & 0x3F) << 12) |
((uint32_t)((uint8_t)s[i + 2] & 0x3F) << 6) | ((uint8_t)s[i + 3] & 0x3F);
i += 4;
return cp;
}
i++;
return 0;
}
void appendUtf8Cp(String& out, uint32_t cp) {
if (cp < 0x80) {
out += (char)cp;
} else if (cp < 0x800) {
out += (char)(0xC0 | (cp >> 6));
out += (char)(0x80 | (cp & 0x3F));
} else if (cp < 0x10000) {
out += (char)(0xE0 | (cp >> 12));
out += (char)(0x80 | ((cp >> 6) & 0x3F));
out += (char)(0x80 | (cp & 0x3F));
}
}
bool hasCyrillicUtf8(const String& s) {
size_t i = 0;
while (i < s.length()) {
uint32_t cp = nextUtf8Codepoint(s, i);
if (cp >= 0x0400 && cp <= 0x04FF) return true;
}
return false;
}
String cp1251BytesToUtf8(const String& raw) {
String out;
out.reserve(raw.length() * 2);
for (size_t i = 0; i < raw.length(); i++) {
uint8_t c = (uint8_t)raw[i];
if (c < 0x80) {
if (c >= 0x20) out += (char)c;
} else if (c >= 0xC0) {
appendUtf8Cp(out, 0x0410 + (c - 0xC0));
} else if (c == 0xA8) {
out += "\xD0\x81"; // Ё
} else if (c == 0xB8) {
out += "\xD1\x91"; // ё
} else if (c == 0xB9) {
out += "No.";
} else if (c == 0x85) {
out += "...";
} else if (c == 0x91 || c == 0x92) {
out += '\'';
} else if (c == 0x93 || c == 0x94 || c == 0xAB || c == 0xBB) {
out += '"';
} else if (c == 0x96 || c == 0x97) {
out += '-';
} else if (c == 0xA0) {
out += ' ';
}
}
return out;
}
// Склейка macOS NFD-кириллицы (И+breve -> Й, Е+diaeresis -> Ё)
String normalizeCyrillicNfd(const String& s) {
String out;
out.reserve(s.length());
size_t i = 0;
uint32_t prev = 0;
bool hasPrev = false;
while (i < s.length()) {
uint32_t cp = nextUtf8Codepoint(s, i);
if (hasPrev) {
if (cp == 0x0306 && prev == 0x0418) { prev = 0x0419; continue; } // И + ˘ -> Й
if (cp == 0x0306 && prev == 0x0438) { prev = 0x0439; continue; } // и + ˘ -> й
if (cp == 0x0308 && prev == 0x0415) { prev = 0x0401; continue; } // Е + ¨ -> Ё
if (cp == 0x0308 && prev == 0x0435) { prev = 0x0451; continue; } // е + ¨ -> ё
appendUtf8Cp(out, prev);
}
prev = cp;
hasPrev = true;
}
if (hasPrev) appendUtf8Cp(out, prev);
return out;
}
// Умный ремонт кодировки: чинит и сырой CP1251, и CP1251 прочитанный библиотекой как ISO-8859-1 (À..ÿ -> А..я)
String ensureUtf8(const String& s) {
if (!isValidUtf8(s)) {
return cp1251BytesToUtf8(s);
}
// Анализируем валидный UTF-8: не попал ли туда CP1251 или двойной UTF-8 под видом Latin-1 (U+0080..U+00FF)
int cyrCnt = 0, latin1Cnt = 0, cp1251Letters = 0, asciiLetters = 0;
int consecCp1251 = 0, maxConsecCp1251 = 0;
bool allUnder256 = true;
size_t i = 0;
while (i < s.length()) {
uint32_t cp = nextUtf8Codepoint(s, i);
if (cp >= 0x0400 && cp <= 0x04FF) {
cyrCnt++;
allUnder256 = false;
consecCp1251 = 0;
} else if (cp >= 0x80 && cp <= 0xFF) {
latin1Cnt++;
bool isCpLetter = (cp >= 0xC0 && cp <= 0xFF) || cp == 0xA8 || cp == 0xB8;
if (isCpLetter) {
cp1251Letters++;
consecCp1251++;
if (consecCp1251 > maxConsecCp1251) maxConsecCp1251 = consecCp1251;
} else {
consecCp1251 = 0;
}
} else {
if (cp > 0xFF) allUnder256 = false;
if ((cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z')) asciiLetters++;
consecCp1251 = 0;
}
}
if (latin1Cnt > 0 && cyrCnt == 0 && allUnder256) {
String rawBytes;
rawBytes.reserve(s.length());
size_t j = 0;
while (j < s.length()) {
uint32_t cp = nextUtf8Codepoint(s, j);
rawBytes += (char)(uint8_t)(cp & 0xFF);
}
// 1) Двойной UTF-8 (ÐŸÑ€Ð¸Ð²ÐµÑ‚ -> Привет)
if (isValidUtf8(rawBytes) && hasCyrillicUtf8(rawBytes)) {
return normalizeCyrillicNfd(rawBytes);
}
// 2) CP1251, преобразованный ESP32-audioI2S из ISO-8859-1 в Latin-1 UTF-8 (Òðåê -> Трек)
if (maxConsecCp1251 >= 2 ||
(cp1251Letters >= 1 && asciiLetters == 0) ||
(cp1251Letters >= 2 && cp1251Letters >= asciiLetters)) {
return cp1251BytesToUtf8(rawBytes);
}
}
return normalizeCyrillicNfd(s);
}
// Защита от квадратиков □ на TFT: оставляет только глифы, которые есть в u8g2_font_*_t_cyrillic
String sanitizeForTft(const String& raw) {
String s = normalizeCyrillicNfd(raw);
String out;
out.reserve(s.length());
size_t i = 0;
while (i < s.length()) {
uint32_t cp = nextUtf8Codepoint(s, i);
if (cp >= 0x20 && cp <= 0x7E) {
out += (char)cp;
} else if (cp == 0x0401 || cp == 0x0451 || (cp >= 0x0410 && cp <= 0x044F)) {
appendUtf8Cp(out, cp);
} else if (cp == 0x0406) { out += 'I';
} else if (cp == 0x0456) { out += 'i';
} else if (cp == 0x0407) { out += 'I';
} else if (cp == 0x0457) { out += 'i';
} else if (cp == 0x0404) { appendUtf8Cp(out, 0x0415);
} else if (cp == 0x0454) { appendUtf8Cp(out, 0x0435);
} else if (cp == 0x0490) { appendUtf8Cp(out, 0x0413);
} else if (cp == 0x0491) { appendUtf8Cp(out, 0x0433);
} else if (cp == 0x040E) { appendUtf8Cp(out, 0x0423);
} else if (cp == 0x045E) { appendUtf8Cp(out, 0x0443);
} else if (cp == 0x00A0 || cp == '\t') { out += ' ';
} else if (cp == 0x2013 || cp == 0x2014 || cp == 0x2212 || cp == 0x00B7 || cp == 0x2022) { out += '-';
} else if (cp == 0x00AB || cp == 0x00BB || cp == 0x201C || cp == 0x201D || cp == 0x201E) { out += '"';
} else if (cp == 0x2018 || cp == 0x2019 || cp == 0x00B4) { out += '\'';
} else if (cp == 0x2026) { out += "...";
} else if (cp == 0x2116) { out += "No.";
} else if (cp >= 0x00C0 && cp <= 0x00C5) { out += 'A';
} else if (cp == 0x00C7) { out += 'C';
} else if (cp >= 0x00C8 && cp <= 0x00CB) { out += 'E';
} else if (cp >= 0x00CC && cp <= 0x00CF) { out += 'I';
} else if (cp == 0x00D1) { out += 'N';
} else if ((cp >= 0x00D2 && cp <= 0x00D6) || cp == 0x00D8) { out += 'O';
} else if (cp >= 0x00D9 && cp <= 0x00DC) { out += 'U';
} else if (cp == 0x00DD) { out += 'Y';
} else if (cp == 0x00DF) { out += "ss";
} else if (cp >= 0x00E0 && cp <= 0x00E5) { out += 'a';
} else if (cp == 0x00E7) { out += 'c';
} else if (cp >= 0x00E8 && cp <= 0x00EB) { out += 'e';
} else if (cp >= 0x00EC && cp <= 0x00EF) { out += 'i';
} else if (cp == 0x00F1) { out += 'n';
} else if ((cp >= 0x00F2 && cp <= 0x00F6) || cp == 0x00F8) { out += 'o';
} else if (cp >= 0x00F9 && cp <= 0x00FC) { out += 'u';
} else if (cp == 0x00FD || cp == 0x00FF) { out += 'y';
}
// Остальные неподдерживаемые символы (эмодзи, CJK, combining marks) пропускаем без □
}
out.trim();
return out;
}
bool hasReadableChars(const String& s) {
size_t i = 0;
while (i < s.length()) {
uint32_t cp = nextUtf8Codepoint(s, i);
if ((cp >= '0' && cp <= '9') || (cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z') ||
(cp >= 0x0400 && cp <= 0x04FF)) return true;
}
return false;
}
// --- Утилиты для сети, JSON и JPEG ---
String urlEncodeUtf8(const String& s) {
static const char hex[] = "0123456789ABCDEF";
String out;
out.reserve(s.length() * 3);
for (size_t i = 0; i < s.length(); i++) {
uint8_t c = (uint8_t)s[i];
if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
(c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
out += (char)c;
} else if (c == ' ') {
out += '+';
} else {
out += '%';
out += hex[(c >> 4) & 0x0F];
out += hex[c & 0x0F];
}
}
return out;
}
String cleanSearchTerm(const String& raw) {
String out;
out.reserve(raw.length());
int depthRound = 0, depthSquare = 0;
bool lastSpace = true;
for (size_t i = 0; i < raw.length(); i++) {
char c = raw[i];
if (c == '(') { depthRound++; continue; }
if (c == ')' && depthRound > 0) { depthRound--; continue; }
if (c == '[') { depthSquare++; continue; }
if (c == ']' && depthSquare > 0) { depthSquare--; continue; }
if (depthRound > 0 || depthSquare > 0) continue;
if (c == '\t' || c == '\r' || c == '\n' || c == '|' || c == '/' || c == '_') c = ' ';
if (c == ' ') {
if (!lastSpace) { out += ' '; lastSpace = true; }
} else {
out += c;
lastSpace = false;
}
}
out.trim();
return out;
}
bool isJunkMetadata(const String& s) {
if (s.length() < 3) return true;
String low = s;
low.toLowerCase();
if (low.indexOf("http://") >= 0 || low.indexOf("https://") >= 0) return true;
if (low.indexOf(".ru") >= 0 || low.indexOf(".com") >= 0 || low.indexOf("www.") >= 0) return true;
if (low.indexOf("реклам") >= 0 || low.indexOf("новост") >= 0) return true;
if (activeMode == MODE_RADIO && !stations.empty() && s.equalsIgnoreCase(stations[currentStation].name)) return true;
return false;
}
String extractJsonString(const String& json, const char* key, int startPos = 0) {
String pat = String("\"") + key + "\"";
int idx = json.indexOf(pat, startPos);
if (idx < 0) return "";
int colon = json.indexOf(':', idx + pat.length());
if (colon < 0) return "";
int q1 = json.indexOf('"', colon + 1);
if (q1 < 0) return "";
String val;
for (int i = q1 + 1; i < (int)json.length(); i++) {
char c = json[i];
if (c == '\\' && i + 1 < (int)json.length()) {
char next = json[++i];
if (next == '/' || next == '"' || next == '\\') val += next;
} else if (c == '"') {
break;
} else {
val += c;
}
}
return val;
}
bool extractJsonFloat(const String& json, const char* key, float& outVal, int startPos = 0) {
String pat = String("\"") + key + "\"";
int idx = json.indexOf(pat, startPos);
if (idx < 0) return false;
int colon = json.indexOf(':', idx + pat.length());
if (colon < 0) return false;
int p = colon + 1;
while (p < (int)json.length() && (json[p] == ' ' || json[p] == '\t')) p++;
if (p >= (int)json.length()) return false;
char c = json[p];
if (!((c >= '0' && c <= '9') || c == '-' || c == '+')) return false;
outVal = json.substring(p).toFloat();
return true;
}
bool parseJpgDimensions(const uint8_t* data, size_t len, uint16_t& w, uint16_t& h) {
if (!data || len < 4 || data[0] != 0xFF || data[1] != 0xD8) return false;
size_t i = 2;
while (i + 9 < len) {
if (data[i] != 0xFF) { i++; continue; }
while (i < len && data[i] == 0xFF) i++;
if (i >= len) break;
uint8_t marker = data[i++];
if (marker == 0xD9 || marker == 0xDA) break;
if (marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7)) continue;
if (i + 2 > len) break;
uint16_t segLen = ((uint16_t)data[i] << 8) | data[i + 1];
if (segLen < 2 || i + segLen > len) break;
if (marker == 0xC0 || marker == 0xC1 || marker == 0xC2) {
h = ((uint16_t)data[i + 3] << 8) | data[i + 4];
w = ((uint16_t)data[i + 5] << 8) | data[i + 6];
return (w > 0 && h > 0);
}
i += segLen;
}
return false;
}
bool decodeJpgToCoverSprite(const uint8_t* jpgData, size_t jpgLen) {
if (!jpgData || jpgLen < 128) return false;
uint16_t jw = 0, jh = 0;
float scale = 1.0f;
int ox = 0, oy = 0;
if (parseJpgDimensions(jpgData, jpgLen, jw, jh) && jw > 0 && jh > 0) {
uint16_t maxDim = max(jw, jh);
scale = (float)COVER_SIZE / (float)maxDim;
if (scale > 1.0f) scale = 1.0f; // JPEG-декодер LovyanGFX не умеет увеличивать изображение
int sw = (int)roundf(jw * scale);
int sh = (int)roundf(jh * scale);
ox = (COVER_SIZE - sw) / 2;
oy = (COVER_SIZE - sh) / 2;
}
coverSprite.fillScreen(0x0842);
// API LovyanGFX: drawJpg(..., float scale, jpeg_div_t div) — один масштаб, не два
const bool decoded = coverSprite.drawJpg(jpgData, jpgLen, ox, oy, COVER_SIZE, COVER_SIZE, 0, 0, scale);
if (decoded) updateScreensaverCoverFromJpg(jpgData, jpgLen);
return decoded;
}
// --- Сохранение и загрузка настроек погоды в LittleFS ---
void saveWeatherConfig() {
File f = LittleFS.open("/weather.txt", "w");
if (f) {
  f.println(weatherCity);
  f.printf("%.4f|%.4f|%d\n", weatherLat, weatherLon, weatherCoordsOk ? 1 : 0);
  f.printf("%u|%lu|%s|%s\n", (unsigned)weatherProvider, (unsigned long)weatherSensorId,
           weatherApiKey.c_str(), weatherMqttTopic.c_str());
  f.close();
}
mqttHa.setWeatherTopic(weatherProvider == 3 ? weatherMqttTopic : String(""));
}
void loadWeatherConfig() {
if (!LittleFS.exists("/weather.txt")) return;
File f = LittleFS.open("/weather.txt", "r");
if (!f) return;
String city = f.readStringUntil('\n');
city.trim();
String coords = f.readStringUntil('\n');
coords.trim();
String extra = f.available() ? f.readStringUntil('\n') : String("");
extra.trim();
f.close();
if (city.length() > 0) {
  weatherCity = city;
  int s1 = coords.indexOf('|');
  int s2 = coords.indexOf('|', s1 + 1);
  if (s1 > 0 && s2 > s1) {
    weatherLat = coords.substring(0, s1).toFloat();
    weatherLon = coords.substring(s1 + 1, s2).toFloat();
    weatherCoordsOk = (coords.substring(s2 + 1).toInt() == 1);
  } else {
    weatherCoordsOk = false;
  }
}
if (extra.length() > 0) {
  int p1 = extra.indexOf('|');
  int p2 = (p1 >= 0) ? extra.indexOf('|', p1 + 1) : -1;
  int p3 = (p2 >= 0) ? extra.indexOf('|', p2 + 1) : -1;
  if (p1 > 0 && p2 > p1 && p3 > p2) {
    int pv = extra.substring(0, p1).toInt();
    weatherProvider  = (uint8_t)constrain(pv, 0, 3);
    weatherSensorId  = (uint32_t)extra.substring(p1 + 1, p2).toInt();
    weatherApiKey    = extra.substring(p2 + 1, p3); weatherApiKey.trim();
    weatherMqttTopic = extra.substring(p3 + 1);     weatherMqttTopic.trim();
  }
}
mqttHa.setWeatherTopic(weatherProvider == 3 ? weatherMqttTopic : String(""));
}
void setWeatherCity(const String& newCity) {
String c = newCity;
c.trim();
if (c.length() == 0) return;
xSemaphoreTake(netMutex, portMAX_DELAY);
weatherCity     = c;
weatherCoordsOk = false;
weatherReqNow   = true;
weatherValid    = false;
xSemaphoreGive(netMutex);
saveWeatherConfig();
needFullRedraw = true;
}
// =========================================================================
// ИЗБРАННОЕ ДЛЯ ЯНДЕКС МУЗЫКИ (/ym_favs.txt), ОБЛАКА (/mr_favs.txt) И SD (/sd_favs.txt)
// =========================================================================
String cleanFavField(const String& s) {
String out = s;
out.replace("\t", " ");
out.replace("\r", " ");
out.replace("\n", " ");
out.trim();
return out;
}
void showToast(const String& msg, bool withStar = true) {
toastMsg     = msg;
toastStar    = withStar;
toastUntilMs = millis() + 1650UL;
needFullRedraw = true;
}
// --- Яндекс Музыка: Избранное ---
void saveYmFavs() {
std::vector<YmTrack> snap;
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
snap = ymFavs;
if (netMutex) xSemaphoreGive(netMutex);
File f = LittleFS.open("/ym_favs.txt", "w");
if (!f) return;
for (const auto& t : snap) {
f.print(cleanFavField(t.id)); f.print('\t');
f.print(cleanFavField(t.albumId)); f.print('\t');
f.print(cleanFavField(t.title)); f.print('\t');
f.print(cleanFavField(t.artist)); f.print('\t');
f.print(cleanFavField(t.album)); f.print('\t');
f.print(cleanFavField(t.coverUri)); f.print('\t');
f.println((unsigned long)t.durationSec);
}
f.close();
}
void loadYmFavs() {
std::vector<YmTrack> loaded;
if (LittleFS.exists("/ym_favs.txt")) {
File f = LittleFS.open("/ym_favs.txt", "r");
if (f) {
while (f.available() && loaded.size() < 300) {
String line = f.readStringUntil('\n');
line.replace("\r", "");
if (line.length() == 0) continue;
int p1 = line.indexOf('\t');
int p2 = (p1 >= 0) ? line.indexOf('\t', p1 + 1) : -1;
int p3 = (p2 >= 0) ? line.indexOf('\t', p2 + 1) : -1;
int p4 = (p3 >= 0) ? line.indexOf('\t', p3 + 1) : -1;
int p5 = (p4 >= 0) ? line.indexOf('\t', p4 + 1) : -1;
int p6 = (p5 >= 0) ? line.indexOf('\t', p5 + 1) : -1;
if (p1 > 0 && p3 > p2) {
YmTrack t;
t.id          = line.substring(0, p1);
t.albumId     = line.substring(p1 + 1, p2);
t.title       = line.substring(p2 + 1, p3);
t.artist      = (p4 > p3) ? line.substring(p3 + 1, p4) : line.substring(p3 + 1);
t.album       = (p5 > p4 && p4 > 0) ? line.substring(p4 + 1, p5) : "";
t.coverUri    = (p6 > p5 && p5 > 0) ? line.substring(p5 + 1, p6) : "";
t.durationSec = (p6 > 0) ? (uint32_t)line.substring(p6 + 1).toInt() : 0;
if (t.id.length() > 0 && t.title.length() > 0) loaded.push_back(std::move(t));
}
}
f.close();
}
}
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
ymFavs.swap(loaded);
int cnt = (int)ymFavs.size();
if (netMutex) xSemaphoreGive(netMutex);
ym.updateFavSourceCount(cnt);
}
bool isYmFavIdUnlocked(const String& id) {
if (id.length() == 0) return false;
for (const auto& t : ymFavs) if (t.id == id) return true;
return false;
}
bool isYmFavId(const String& id) {
if (id.length() == 0) return false;
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
bool found = isYmFavIdUnlocked(id);
if (netMutex) xSemaphoreGive(netMutex);
return found;
}
bool addYmFav(const YmTrack& tr) {
if (tr.id.length() == 0) return false;
bool added = false;
int cnt = 0;
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
if (!isYmFavIdUnlocked(tr.id)) {
ymFavs.insert(ymFavs.begin(), tr);
if (ymFavs.size() > 300) ymFavs.resize(300);
added = true;
}
cnt = (int)ymFavs.size();
if (netMutex) xSemaphoreGive(netMutex);
if (added) {
ym.updateFavSourceCount(cnt);
saveYmFavs();
}
return added;
}
bool removeYmFav(const String& id) {
if (id.length() == 0) return false;
bool removed = false;
int cnt = 0;
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
for (size_t i = 0; i < ymFavs.size(); i++) {
if (ymFavs[i].id == id) {
ymFavs.erase(ymFavs.begin() + i);
removed = true;
break;
}
}
cnt = (int)ymFavs.size();
if (netMutex) xSemaphoreGive(netMutex);
if (removed) {
ym.updateFavSourceCount(cnt);
saveYmFavs();
}
return removed;
}
// --- Облако Mail.ru: Избранное ---
void saveMrFavs() {
std::vector<MailruTrack> snap;
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
snap = mrFavs;
if (netMutex) xSemaphoreGive(netMutex);
File f = LittleFS.open("/mr_favs.txt", "w");
if (!f) return;
for (const auto& t : snap) {
f.print(cleanFavField(t.name)); f.print('\t');
f.print(cleanFavField(t.weblink)); f.print('\t');
f.print(cleanFavField(t.folderCover)); f.print('\t');
f.println((unsigned long)t.sizeBytes);
}
f.close();
}
void loadMrFavs() {
std::vector<MailruTrack> loaded;
if (LittleFS.exists("/mr_favs.txt")) {
File f = LittleFS.open("/mr_favs.txt", "r");
if (f) {
while (f.available() && loaded.size() < 300) {
String line = f.readStringUntil('\n');
line.replace("\r", "");
if (line.length() == 0) continue;
int p1 = line.indexOf('\t');
int p2 = (p1 >= 0) ? line.indexOf('\t', p1 + 1) : -1;
int p3 = (p2 >= 0) ? line.indexOf('\t', p2 + 1) : -1;
if (p1 > 0) {
MailruTrack t;
t.name        = line.substring(0, p1);
t.weblink     = (p2 > p1) ? line.substring(p1 + 1, p2) : line.substring(p1 + 1);
t.folderCover = (p3 > p2 && p2 > 0) ? line.substring(p2 + 1, p3) : "";
t.sizeBytes   = (p3 > 0) ? (uint32_t)line.substring(p3 + 1).toInt() : 0;
if (t.name.length() > 0 && t.weblink.length() > 0) loaded.push_back(std::move(t));
}
}
f.close();
}
}
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
mrFavs.swap(loaded);
if (netMutex) xSemaphoreGive(netMutex);
}
bool isMrFavWeblink(const String& wl) {
if (wl.length() == 0) return false;
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
bool found = false;
for (const auto& t : mrFavs) { if (t.weblink == wl) { found = true; break; } }
if (netMutex) xSemaphoreGive(netMutex);
return found;
}
bool addMrFav(const MailruTrack& tr) {
if (tr.weblink.length() == 0) return false;
bool added = false;
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
bool exists = false;
for (const auto& t : mrFavs) { if (t.weblink == tr.weblink) { exists = true; break; } }
if (!exists) {
mrFavs.insert(mrFavs.begin(), tr);
if (mrFavs.size() > 300) mrFavs.resize(300);
added = true;
}
if (netMutex) xSemaphoreGive(netMutex);
if (added) { mr.browseVer++; saveMrFavs(); }
return added;
}
bool removeMrFav(const String& wl) {
if (wl.length() == 0) return false;
bool removed = false;
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
for (size_t i = 0; i < mrFavs.size(); i++) {
if (mrFavs[i].weblink == wl) {
mrFavs.erase(mrFavs.begin() + i);
removed = true;
break;
}
}
if (netMutex) xSemaphoreGive(netMutex);
if (removed) { mr.browseVer++; saveMrFavs(); }
return removed;
}
// --- Локальные избранные: microSD и USB разделены ---
void saveLocalFavs() {
File f = LittleFS.open(localFavFile().c_str(), "w");
if (!f) return;
for (const auto& t : localFavs()) {
f.print(cleanFavField(t.path)); f.print('\t');
f.println(cleanFavField(t.displayName));
}
f.close();
}
void loadLocalFavs(bool usb) {
std::vector<Mp3Track>& v = usb ? usbFavs : sdFavs;
v.clear();
String fn = usb ? "/usb_favs.txt" : "/sd_favs.txt";
if (!LittleFS.exists(fn)) return;
File f=LittleFS.open(fn,"r");
if(!f) return;
while(f.available() && v.size()<500){
String line=f.readStringUntil('\n'); line.replace("\r","");
int p1=line.indexOf('\t');
if(p1>0){ String p=line.substring(0,p1), d=line.substring(p1+1); if(p.length()&&d.length()) v.push_back({p,d}); }
}
f.close();
}
void loadSdFavs(){ loadLocalFavs(false); }
void loadUsbFavs(){ loadLocalFavs(true); }
bool isLocalFavPath(const String& path) {
if(!path.length()) return false;
for(const auto& t:localFavs()) if(t.path==path) return true;
return false;
}
bool addLocalFav(const Mp3Track& tr) {
if(!tr.path.length() || isLocalFavPath(tr.path)) return false;
auto& v=localFavs(); v.insert(v.begin(),tr); if(v.size()>500) v.resize(500);
sdBrowseVer++; saveLocalFavs(); return true;
}
bool removeLocalFav(const String& path) {
auto& v=localFavs();
for(size_t i=0;i<v.size();i++) if(v[i].path==path){v.erase(v.begin()+i);sdBrowseVer++;saveLocalFavs();return true;}
return false;
}
bool isSdFavPath(const String& path) { bool old=activeLocalUsb; activeLocalUsb=false; bool r=isLocalFavPath(path); activeLocalUsb=old; return r; }
bool addSdFav(const Mp3Track& tr) { bool old=activeLocalUsb; activeLocalUsb=false; bool r=addLocalFav(tr); activeLocalUsb=old; return r; }
bool removeSdFav(const String& path) { bool old=activeLocalUsb; activeLocalUsb=false; bool r=removeLocalFav(path); activeLocalUsb=old; return r; }
void loadAllFavorites() {
loadYmFavs();
loadMrFavs();
loadSdFavs();
loadUsbFavs();
}
// Проверка, находится ли текущий играющий трек/станция в Избранном
bool isCurrentItemFav() {
if (activeMode == MODE_RADIO) {
return (!stations.empty() && currentStation >= 0 && currentStation < (int)stations.size() && stations[currentStation].favorite);
}
if (activeMode == MODE_YANDEX) {
bool res = false;
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
if (ymTrackIdx >= 0 && ymTrackIdx < (int)ym.queue.size()) {
res = isYmFavIdUnlocked(ym.queue[ymTrackIdx].id);
}
if (netMutex) xSemaphoreGive(netMutex);
return res;
}
if (activeMode == MODE_MAILRU) {
if (!mrBusy && mr.hasPlayTracks() && mrTrackIdx >= 0 && mrTrackIdx < (int)mr.playCount()) {
return isMrFavWeblink(String(mr.playTracks.weblinkCStr(mrTrackIdx)));
}
return false;
}
if (activeMode == MODE_MP3) {
if (!mp3Tracks.empty() && currentMp3 >= 0 && currentMp3 < (int)mp3Tracks.size()) {
return isLocalFavPath(mp3Tracks[currentMp3].path);
}
return false;
}
return false;
}
// Переключение избранного для текущего играющего трека/станции (двойной тап Меню или кнопка ★ в вебе)
void toggleCurrentFavorite() {
if (activeMode == MODE_RADIO) {
if (stations.empty() || currentStation < 0 || currentStation >= (int)stations.size()) return;
if (stations[currentStation].favorite) {
removeStationFromFavorites(currentStation);
showToast("Убрано из избранного", false);
} else {
addStationToFavorites(currentStation);
showToast("В избранном!", true);
}
return;
}
if (activeMode == MODE_YANDEX) {
YmTrack curTr;
bool valid = false;
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
if (ymTrackIdx >= 0 && ymTrackIdx < (int)ym.queue.size()) {
curTr = ym.queue[ymTrackIdx];
valid = true;
}
if (netMutex) xSemaphoreGive(netMutex);
if (!valid) { showToast("Трек не выбран", false); return; }
if (isYmFavId(curTr.id)) {
removeYmFav(curTr.id);
showToast("Убрано из избранного", false);
} else {
addYmFav(curTr);
showToast("В избранном!", true);
}
return;
}
if (activeMode == MODE_MAILRU) {
if (mrBusy || !mr.hasPlayTracks() || mrTrackIdx < 0 || mrTrackIdx >= (int)mr.playCount()) {
showToast("Трек не выбран", false);
return;
}
MailruTrack tr = mr.playTracks.get(mrTrackIdx);
if (isMrFavWeblink(tr.weblink)) {
removeMrFav(tr.weblink);
showToast("Убрано из избранного", false);
} else {
addMrFav(tr);
showToast("В избранном!", true);
}
return;
}
if (activeMode == MODE_MP3) {
if (mp3Tracks.empty() || currentMp3 < 0 || currentMp3 >= (int)mp3Tracks.size()) {
showToast("Трек не выбран", false);
return;
}
Mp3Track tr = mp3Tracks[currentMp3];
if (isLocalFavPath(tr.path)) {
removeLocalFav(tr.path);
showToast("Убрано из избранного", false);
} else {
addLocalFav(tr);
showToast("В избранном!", true);
}
return;
}
}
String formatTempString() {
if (!weatherValid) return "--°C";
int t = (int)roundf(weatherTempC);
if (t > 0) return "+" + String(t) + "°C";
return String(t) + "°C";
}
// --- Очередь обложек ---
bool isCoverDisabledForCurrentMode() {
if (activeMode == MODE_RADIO) {
uint8_t sid = sourceSkinId[MODE_RADIO];
if (sid == 21 || sid == 22) return true;
}
return false;
}
void requestCoverArt(const String& artist, const String& track, bool allowStationName) {
#if !ENABLE_COVER_ART
return;
#endif
if (!netMutex || !coverJpgBuf || isCoverDisabledForCurrentMode()) return;
String cArtist = cleanSearchTerm(artist);
String cTrack  = cleanSearchTerm(track);
String combined = (cArtist.length() > 0 && cTrack.length() > 0)
? (cArtist + " " + cTrack)
: (cTrack.length() > 0 ? cTrack : cArtist);
if (isJunkMetadata(combined) &&
    !(allowStationName && activeMode == MODE_RADIO &&
      combined.equalsIgnoreCase(streamStationName))) return;
xSemaphoreTake(netMutex, portMAX_DELAY);
if (combined.equalsIgnoreCase(coverLastQuery)) {
xSemaphoreGive(netMutex);
return;
}
coverLastQuery   = combined;
coverDirectUrl   = "";
coverReqArtist   = cArtist;
coverReqTrack    = cTrack;
coverReqIsBook   = false;
coverSaveDir     = "";
coverSaveIsUsb   = false;
coverReqStaroeId = 0;
coverReqGen++;
coverReqPending  = true;
coverJpgReady    = false;
coverRequestInFlight = false;
coverRestoreStationLogo = false;
// В режиме Радио не стираем уже загруженный логотип станции, пока ищется обложка трека!
if (!(activeMode == MODE_RADIO && currentCoverUrl.startsWith("/api/station/logo"))) {
  hasCoverArt      = false;
  updateScreensaverCoverFromJpg(nullptr, 0);
  currentCoverUrl  = "";
}
coverNotBeforeMs = millis() + ((activeMode == MODE_MP3) ? 450UL : 1100UL);
xSemaphoreGive(netMutex);
}
void requestDirectCoverUrl(const String& url, const String& artist, const String& track) {
#if !ENABLE_COVER_ART
return;
#endif
if (!netMutex || !coverJpgBuf || url.length() < 10 || isCoverDisabledForCurrentMode()) return;
xSemaphoreTake(netMutex, portMAX_DELAY);
coverLastQuery   = url;
coverDirectUrl   = url;
coverReqArtist   = cleanSearchTerm(artist);
coverReqTrack    = cleanSearchTerm(track);
coverReqIsBook   = false;
coverSaveDir     = "";
coverSaveIsUsb   = false;
coverReqStaroeId = 0;
coverReqGen++;
coverReqPending  = true;
coverJpgReady    = false;
coverRequestInFlight = false;
hasCoverArt      = false;
updateScreensaverCoverFromJpg(nullptr, 0);
currentCoverUrl  = "";
coverNotBeforeMs = millis() + 2200;
xSemaphoreGive(netMutex);
}
void requestBookCoverArt(const String& bookTitle, const String& bookDir, bool isUsb) {
#if !ENABLE_COVER_ART
return;
#endif
if (!netMutex || !coverJpgBuf) return;
String cleaned = bookTitle;
cleaned.replace('_', ' ');
cleaned.trim();
if (cleaned.length() < 2) return;
String key = String("BOOK:") + cleaned;
xSemaphoreTake(netMutex, portMAX_DELAY);
if (key.equalsIgnoreCase(coverLastQuery)) {
xSemaphoreGive(netMutex);
return;
}
coverLastQuery   = key;
coverDirectUrl   = "";
coverReqArtist   = "";
coverReqTrack    = cleaned;
coverReqIsBook   = true;
coverSaveDir     = bookDir;
coverSaveIsUsb   = isUsb;
coverReqStaroeId = 0;
coverReqGen++;
coverReqPending  = true;
coverJpgReady    = false;
coverRequestInFlight = false;
hasCoverArt      = false;
updateScreensaverCoverFromJpg(nullptr, 0);
currentCoverUrl  = "";
coverNotBeforeMs = millis() + 500UL;
xSemaphoreGive(netMutex);
}
void requestStaroeCoverArt(uint32_t id, const String& title, const String& cachedUrl) {
#if !ENABLE_COVER_ART
return;
#endif
if (id == 0 || !netMutex || !coverJpgBuf || isCoverDisabledForCurrentMode()) return;
String key = String("STAROE:") + String(id);
xSemaphoreTake(netMutex, portMAX_DELAY);
if (key.equalsIgnoreCase(coverLastQuery)) {
xSemaphoreGive(netMutex);
return;
}
coverLastQuery   = key;
coverDirectUrl   = (cachedUrl.length() > 10) ? cachedUrl : "";
coverReqArtist   = "";
coverReqTrack    = title;
coverReqIsBook   = true;
coverSaveDir     = "";
coverSaveIsUsb   = false;
coverReqStaroeId = id;
coverReqGen++;
coverReqPending  = true;
coverJpgReady    = false;
coverRequestInFlight = false;
hasCoverArt      = false;
updateScreensaverCoverFromJpg(nullptr, 0);
currentCoverUrl  = "";
coverNotBeforeMs = millis() + 450UL;
xSemaphoreGive(netMutex);
}
void cancelCoverArt() {
autoNormResetPending = true;
if (!netMutex) return;
xSemaphoreTake(netMutex, portMAX_DELAY);
coverReqGen++;
coverReqPending = false;
coverRequestInFlight = false;
coverJpgReady   = false;
coverDirectUrl  = "";
coverLastQuery  = "";
coverReqIsBook  = false;
coverSaveDir    = "";
coverSaveIsUsb  = false;
coverReqStaroeId = 0;
pendingCoverIsBook = false;
pendingCoverSaveDir = "";
pendingCoverSaveIsUsb = false;
pendingCoverStaroeId = 0;
hasCoverArt     = false;
updateScreensaverCoverFromJpg(nullptr, 0);
currentCoverUrl = "";
xSemaphoreGive(netMutex);
}
// --- Очередь фоновых команд Яндекс Музыки ---
void queueYandexCmd(YmCmdType cmd, int arg = 0, bool isSkip = false) {
if (!netMutex) return;
uint32_t played = 0;
if (ymTrackStartMs > 0) played = (uint32_t)((millis() - ymTrackStartMs) / 1000UL);
xSemaphoreTake(netMutex, portMAX_DELAY);
ymPendingCmd       = cmd;
ymPendingArg       = arg;
ymPendingSkip      = isSkip;
if (cmd == YM_CMD_PLAY_FAVS) lastYmShuffle = isSkip;
ymPendingPlayedSec = played;
ymCmdGen++;
ymBusy             = true;
ymStreamReady      = false;
if (cmd == YM_CMD_SELECT_SOURCE) ymStatusText = "Загрузка списка...";
else if (cmd == YM_CMD_INIT_ACCOUNT) ymStatusText = "Проверка токена...";
else ymStatusText = "Загрузка трека...";
xSemaphoreGive(netMutex);
if (cmd == YM_CMD_PLAY_FAVS) {
  prefs.begin("lastplay", false);
  prefs.putBool("ymRnd", isSkip);
  prefs.end();
}
needFullRedraw = true;
}
void queueYandexTokenUpdate(const String& token) {
if (!netMutex) return;
xSemaphoreTake(netMutex, portMAX_DELAY);
ymPendingToken       = token;
ymTokenUpdatePending = true;
ymPendingCmd         = YM_CMD_NONE;
ymCmdGen++;
ymTrackIdx           = -1;
ymSourceIdx          = 0;
ymBusy               = true;
ymStreamReady        = false;
ymStatusText         = "Сохранение токена...";
xSemaphoreGive(netMutex);
needFullRedraw = true;
}
// --- Очередь фоновых команд Облака Mail.ru ---
bool isMrBrowseOnlyCmd(MrCmdType cmd) {
return (cmd == MR_CMD_OPEN_SUBDIR || cmd == MR_CMD_UP_DIR ||
cmd == MR_CMD_GOTO_DEPTH  || cmd == MR_CMD_REFRESH_DIR);
}
void queueMailruCmd(MrCmdType cmd, int arg = 0) {
if (!netMutex) return;
xSemaphoreTake(netMutex, portMAX_DELAY);
mrPendingCmd  = cmd;
mrPendingArg  = arg;
mrCmdGen++;
mrBusy        = true;
if (!isMrBrowseOnlyCmd(cmd)) {
mrStreamReady = false;
mrScanning    = (cmd == MR_CMD_PLAY_SHUFFLE_CUR || cmd == MR_CMD_PLAY_SHUFFLE_SUB);
if (mrScanning) {
mrStatusText = "Сканирую папки...";
} else if (cmd == MR_CMD_LOAD_ROOT || cmd == MR_CMD_PLAY_SUBDIR) {
mrStatusText = "Открытие папки...";
} else {
mrStatusText = "Загрузка трека...";
}
} else {
mrScanning   = false;
mrStatusText = "Открытие папки...";
}
xSemaphoreGive(netMutex);
needFullRedraw = true;
}
// --- Сетевые запросы в фоновой FreeRTOS-задаче ---
// Автовыбор: для http:// — лёгкий WiFiClient (0 байт TLS!), для https:// — WiFiClientSecure
String httpGetShort(const String& url, size_t maxBytes = 6144, const char* stopToken = nullptr) {
const bool isHttps = url.startsWith("https://");
if (isHttps && ESP.getFreeHeap() < 52000) return "";
WiFiClient plainClient;
WiFiClientSecure secClient;
HTTPClient http;
http.setConnectTimeout(4500);
http.setTimeout(5000);
http.setReuse(false);
bool begun = false;
if (isHttps) {
  secClient.setInsecure();
  begun = http.begin(secClient, url);
} else {
  begun = http.begin(plainClient, url);
}
if (!begun) return "";
http.addHeader("Accept-Encoding", "identity");
int code = http.GET();
String body = "";
if (code == HTTP_CODE_OK) {
int totalLen = http.getSize();
WiFiClient* stream = http.getStreamPtr();
if (!stream) { http.end(); return ""; }
body.reserve(min((size_t)2048, maxBytes));
uint8_t tmp[256];
unsigned long t0 = millis();
while ((http.connected() || stream->available() > 0) && body.length() < maxBytes) {
if (totalLen > 0 && (int)body.length() >= totalLen) break;
int avail = stream->available();
if (avail > 0) {
int toRead = min(avail, (int)sizeof(tmp));
int n = stream->readBytes(tmp, toRead);
if (n > 0) body.concat((const char*)tmp, n);
t0 = millis();
if (stopToken && body.indexOf(stopToken) >= 0) break;
} else {
if (millis() - t0 > 1800) break;
vTaskDelay(pdMS_TO_TICKS(5));
}
}
}
http.end();
return body;
}
static int owmIdToWmoCode(int id) {
  if (id == 800) return 0;
  if (id == 801 || id == 802) return 2;
  if (id == 803 || id == 804) return 3;
  if (id >= 700 && id < 800) return 45;
  if (id >= 600 && id < 700) return 71;
  if (id >= 300 && id < 600) return 61;
  if (id >= 200 && id < 300) return 95;
  return 2;
}

static bool fetchOpenMeteoHttp(float lat, float lon, float& outTemp, int& outCode,
                               int& outHum, int& outPresMm, float& outWind) {
  char urlBuf[240];
  snprintf(urlBuf, sizeof(urlBuf),
    "http://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
    "&current=temperature_2m,relative_humidity_2m,surface_pressure,wind_speed_10m,weather_code"
    "&wind_speed_unit=ms&timezone=auto",
    lat, lon);
  String wJson = httpGetShort(String(urlBuf), 3072);
  int curIdx = wJson.indexOf("\"current\":{");
  if (curIdx < 0) curIdx = wJson.indexOf("\"current\":");
  if (curIdx < 0) return false;
  float temp = 0.0f, wcode = -1.0f, hum = -1.0f, pres = -1.0f, wind = -1.0f;
  if (!extractJsonFloat(wJson, "temperature_2m", temp, curIdx)) return false;
  extractJsonFloat(wJson, "weather_code", wcode, curIdx);
  extractJsonFloat(wJson, "relative_humidity_2m", hum, curIdx);
  extractJsonFloat(wJson, "surface_pressure", pres, curIdx);
  extractJsonFloat(wJson, "wind_speed_10m", wind, curIdx);
  outTemp   = temp;
  outCode   = (int)wcode;
  outHum    = (hum >= 0.0f && hum <= 100.0f) ? (int)roundf(hum) : -1;
  outPresMm = (pres > 500.0f && pres < 1200.0f) ? (int)roundf(pres * 0.75006f) : -1;
  outWind   = (wind >= 0.0f && wind < 100.0f) ? wind : -1.0f;
  return true;
}

static bool fetchNarodmonHttp(const String& apiKey, uint32_t sensorId, float& outTemp) {
  if (apiKey.length() < 4 || sensorId == 0) return false;
  // Детерминированный 32-симв hex UUID из MAC-адреса платы (Narodmon требует 32 hex-символа)
  uint64_t mac = ESP.getEfuseMac();
  char uuid[33];
  snprintf(uuid, sizeof(uuid), "%08lx%08lx%08lx%08lx",
           (unsigned long)(mac & 0xFFFFFFFFUL), (unsigned long)((mac >> 32) & 0xFFFFFFFFUL),
           (unsigned long)(mac ^ 0xA5A55A5AUL), (unsigned long)(sensorId ^ 0x55AA1234UL));
  WiFiClient cli;
  HTTPClient http;
  http.setConnectTimeout(4500);
  http.setTimeout(6000);
  if (!http.begin(cli, "http://narodmon.ru/api")) return false;
  http.addHeader("Content-Type", "application/json");
  String body = String("{\"cmd\":\"sensorsValues\",\"uuid\":\"") + uuid +
                "\",\"api_key\":\"" + apiKey + "\",\"sensors\":[" + String((unsigned long)sensorId) + "]}";
  int code = http.POST(body);
  String resp;
  if (code == 200) resp = http.getString();
  http.end();
  if (code != 200 || resp.length() < 8) return false;
  float v = 0.0f;
  if (extractJsonFloat(resp, "value", v)) {
    outTemp = v;
    return true;
  }
  return false;
}

bool fetchWeatherOnce() {
  String city, apiKey;
  float lat, lon;
  bool coordsOk;
  uint8_t prov;
  uint32_t sensorId;
  unsigned long mqttLast;
  xSemaphoreTake(netMutex, portMAX_DELAY);
  city     = weatherCity;
  lat      = weatherLat;
  lon      = weatherLon;
  coordsOk = weatherCoordsOk;
  prov     = weatherProvider;
  apiKey   = weatherApiKey;
  sensorId = weatherSensorId;
  mqttLast = weatherMqttLastMs;
  xSemaphoreGive(netMutex);

  if (!coordsOk && city.length() > 0) {
    String geoUrl = "http://geocoding-api.open-meteo.com/v1/search?name=" +
                    urlEncodeUtf8(city) + "&count=1&language=ru&format=json";
    String geoJson = httpGetShort(geoUrl, 4096);
    float newLat = 0, newLon = 0;
    if (extractJsonFloat(geoJson, "latitude", newLat) &&
        extractJsonFloat(geoJson, "longitude", newLon)) {
      lat = newLat;
      lon = newLon;
      coordsOk = true;
      xSemaphoreTake(netMutex, portMAX_DELAY);
      weatherLat      = lat;
      weatherLon      = lon;
      weatherCoordsOk = true;
      xSemaphoreGive(netMutex);
      saveWeatherConfig();
    } else if (prov == 0 || prov == 2) {
      return false;
    }
  }

  float temp = 0.0f, wind = -1.0f;
  int wcode = -1, hum = -1, presMm = -1;
  bool ok = false;

  if (prov == 2 && apiKey.length() >= 8) {
    // OpenWeatherMap (чистый HTTP, 0 байт TLS)
    char urlBuf[220];
    snprintf(urlBuf, sizeof(urlBuf),
      "http://api.openweathermap.org/data/2.5/weather?lat=%.4f&lon=%.4f&appid=%s&units=metric&lang=ru",
      lat, lon, apiKey.c_str());
    String j = httpGetShort(String(urlBuf), 3072);
    float t = 0, h = -1, p = -1, w = -1, wid = -1;
    int mainIdx = j.indexOf("\"main\"");
    if (mainIdx >= 0 && extractJsonFloat(j, "temp", t, mainIdx)) {
      extractJsonFloat(j, "humidity", h, mainIdx);
      extractJsonFloat(j, "pressure", p, mainIdx);
      int windIdx = j.indexOf("\"wind\"");
      if (windIdx >= 0) extractJsonFloat(j, "speed", w, windIdx);
      int wIdx = j.indexOf("\"weather\"");
      if (wIdx >= 0 && extractJsonFloat(j, "id", wid, wIdx)) wcode = owmIdToWmoCode((int)wid);
      temp = t;
      hum = (h >= 0 && h <= 100) ? (int)roundf(h) : -1;
      presMm = (p > 500 && p < 1200) ? (int)roundf(p * 0.75006f) : -1;
      wind = (w >= 0 && w < 100) ? w : -1.0f;
      ok = true;
    }
  }

  if (!ok) {
    // Базовый Open-Meteo (чистый HTTP) — основной для prov==0 и фоновый (иконка/давление/ветер) для Narodmon/MQTT
    ok = fetchOpenMeteoHttp(lat, lon, temp, wcode, hum, presMm, wind);
  }

  bool overrideTemp = false;
  float sensorTemp = temp;
  if (prov == 1 && fetchNarodmonHttp(apiKey, sensorId, sensorTemp)) {
    overrideTemp = true;
    ok = true;
  }

  if (!ok) return false;

  xSemaphoreTake(netMutex, portMAX_DELAY);
  // Для MQTT-режима не перетираем температуру, если свежие данные от MQTT-датчика приходили за последние 60 мин
  bool keepMqttTemp = (prov == 3 && mqttLast > 0 && (millis() - mqttLast < 3600000UL));
  if (!keepMqttTemp) {
    weatherTempC = overrideTemp ? sensorTemp : temp;
  }
  weatherCode       = wcode;
  weatherHumidity   = hum;
  weatherPressureMm = presMm;
  weatherWindMs     = wind;
  weatherValid      = true;
  xSemaphoreGive(netMutex);
  needFullRedraw = true;
  Serial.printf("[Weather prov=%u] %s: %.1f C, %d%%, %d mmHg, %.1f m/s\n",
                (unsigned)prov, city.c_str(), weatherTempC, hum, presMm, wind);
  return true;
}
// Лёгкий поиск обложки по чистому HTTP (Deezer API — 0 байт TLS, работает даже на https:// радиостанциях!)
String searchDeezerArtworkUrl(const String& query) {
if (query.length() < 2) return "";
String url = "http://api.deezer.com/search?q=" + urlEncodeUtf8(query) + "&limit=1";
String body = httpGetShort(url, 3072, "\"cover_big\"");
String cov = extractJsonString(body, "cover_medium");
if (cov.length() < 10) cov = extractJsonString(body, "cover_big");
if (cov.length() < 10) return "";
cov.replace("\\/", "/");
if (cov.startsWith("https://")) cov = "http://" + cov.substring(8);
return cov;
}
// Фоллбек-каталог футуристических / космических / киберпанк обложек для МДС (чистый HTTP, 0 TLS)
String searchMdsFuturisticArtworkUrl(const String& seedText) {
static const char* const kSciFiThemes[] = {
  "space ambient", "cyberpunk synthwave", "psybient", "sci-fi ambient",
  "deep space", "darksynth", "retrowave neon", "interstellar ambient",
  "cosmic electronic", "futuristic ambient"
};
static constexpr int kThemeCount = (int)(sizeof(kSciFiThemes) / sizeof(kSciFiThemes[0]));
uint32_t h = 2166136261UL;
for (size_t i = 0; i < seedText.length(); ++i) {
  h ^= (uint8_t)seedText[i];
  h *= 16777619UL;
}
if (seedText.length() < 2) h ^= millis();
int tIdx = (int)(h % (uint32_t)kThemeCount);
int offset = (int)((h >> 8) % 12U);
String url = "http://api.deezer.com/search/album?q=" + urlEncodeUtf8(kSciFiThemes[tIdx]) +
             "&index=" + String(offset) + "&limit=1";
String body = httpGetShort(url, 2048, "\"cover_big\"");
String cov = extractJsonString(body, "cover_medium");
if (cov.length() < 10) cov = extractJsonString(body, "cover_big");
if (cov.length() < 10 && offset > 0) {
  url = "http://api.deezer.com/search/album?q=" + urlEncodeUtf8(kSciFiThemes[tIdx]) + "&limit=1";
  body = httpGetShort(url, 2048, "\"cover_big\"");
  cov = extractJsonString(body, "cover_medium");
}
if (cov.length() < 10) return "";
cov.replace("\\/", "/");
if (cov.startsWith("https://")) cov = "http://" + cov.substring(8);
return cov;
}
String searchItunesArtworkUrl(const String& query, const char* country = nullptr) {
if (query.length() < 2 || ESP.getFreeHeap() < 55000) return "";
bool hasCyr = false;
for (size_t i = 0; i < query.length(); i++) {
  if ((uint8_t)query[i] >= 0xD0) { hasCyr = true; break; }
}
String url = "https://itunes.apple.com/search?term=" + urlEncodeUtf8(query) +
"&media=music&entity=song&limit=1";
if (country && country[0] != '\0') {
url += "&country=";
url += country;
} else if (hasCyr) {
url += "&country=RU";
}
String body = httpGetShort(url, 3072, "100x100bb.jpg\"");
String artworkUrl = extractJsonString(body, "artworkUrl100");
artworkUrl.replace("100x100bb", "300x300bb");
if (artworkUrl.startsWith("https://")) artworkUrl = "http://" + artworkUrl.substring(8);
return artworkUrl;
}
String searchBookCoverArtworkUrl(const String& rawTitle) {
if (rawTitle.length() < 2) return "";
auto stripBrackets = [](const String& in) -> String {
  String out;
  out.reserve(in.length());
  int depthSq = 0, depthRn = 0;
  for (size_t i = 0; i < in.length(); ++i) {
    char c = in[i];
    if (c == '[') { depthSq++; continue; }
    if (c == ']') { if (depthSq > 0) depthSq--; continue; }
    if (c == '(') { depthRn++; continue; }
    if (c == ')') { if (depthRn > 0) depthRn--; continue; }
    if (depthSq == 0 && depthRn == 0) out += (c == '_') ? ' ' : c;
  }
  out.replace("  ", " ");
  out.trim();
  while (out.length() > 0) {
    char last = out[out.length() - 1];
    if (last == '-' || last == ',' || last == '.' || last == ':' || last == ';' || last == ' ') {
      out.remove(out.length() - 1);
    } else break;
  }
  out.trim();
  return out;
};
auto tryQuery = [](const String& q) -> String {
  if (q.length() < 2) return "";
  bool hasCyr = false;
  for (size_t i = 0; i < q.length(); ++i) {
    if ((uint8_t)q[i] >= 0xD0) { hasCyr = true; break; }
  }
  String enc = urlEncodeUtf8(q);
  // 1. iTunes Search API: audiobook
  String u1 = "https://itunes.apple.com/search?term=" + enc + "&media=audiobook&limit=1";
  if (hasCyr) u1 += "&country=RU";
  String b1 = httpGetShort(u1, 3072, "100x100bb.jpg\"");
  String a1 = extractJsonString(b1, "artworkUrl100");
  if (a1.length() > 10) {
    a1.replace("100x100bb", "600x600bb");
    return a1;
  }
  // 2. iTunes Search API: ebook
  String u2 = "https://itunes.apple.com/search?term=" + enc + "&media=ebook&limit=1";
  if (hasCyr) u2 += "&country=RU";
  String b2 = httpGetShort(u2, 3072, "100x100bb.jpg\"");
  String a2 = extractJsonString(b2, "artworkUrl100");
  if (a2.length() > 10) {
    a2.replace("100x100bb", "600x600bb");
    return a2;
  }
  // 3. Google Books API
  String u3 = "https://www.googleapis.com/books/v1/volumes?q=" + enc +
              "&maxResults=1&fields=items(volumeInfo/imageLinks)";
  String b3 = httpGetShort(u3, 2048, nullptr);
  String a3 = extractJsonString(b3, "thumbnail");
  if (a3.length() < 10) a3 = extractJsonString(b3, "smallThumbnail");
  if (a3.length() > 10) {
    a3.replace("\\u0026", "&");
    a3.replace("http://", "https://");
    a3.replace("&edge=curl", "");
    return a3;
  }
  return "";
};
String cleaned = stripBrackets(rawTitle);
if (cleaned.length() < 2) cleaned = rawTitle;
String res = tryQuery(cleaned);
if (res.length() > 10) return res;
int dash = cleaned.indexOf(" - ");
if (dash > 0) {
  String right = cleaned.substring(dash + 3);
  right.trim();
  if (right.length() >= 3) {
    res = tryQuery(right);
    if (res.length() > 10) return res;
  }
}
return "";
}
size_t downloadJpgToBuffer(const String& url, uint8_t* dst, size_t maxBytes) {
if (url.length() < 10 || !dst) return 0;
const bool isHttps = url.startsWith("https://");
if (isHttps && ESP.getFreeHeap() < 52000) return 0;
WiFiClient plainClient;
WiFiClientSecure secClient;
HTTPClient http;
http.setConnectTimeout(4500);
http.setTimeout(5500);
http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
http.setReuse(false);
bool begun = false;
if (isHttps) {
  secClient.setInsecure();
  begun = http.begin(secClient, url);
} else {
  begun = http.begin(plainClient, url);
}
if (!begun) return 0;
http.addHeader("User-Agent", "Mozilla/5.0");
int code = http.GET();
size_t received = 0;
if (code == HTTP_CODE_OK) {
int totalLen = http.getSize();
if (totalLen <= (int)maxBytes) {
WiFiClient* stream = http.getStreamPtr();
if (!stream) { http.end(); return 0; }
unsigned long t0 = millis();
while ((http.connected() || stream->available() > 0) && (totalLen > 0 ? (int)received < totalLen : true)) {
size_t avail = stream->available();
if (avail > 0) {
size_t toRead = min(avail, maxBytes - received);
if (toRead == 0) break;
int n = stream->readBytes(dst + received, toRead);
if (n > 0) received += (size_t)n;
t0 = millis();
} else {
if (millis() - t0 > 3500) break;
vTaskDelay(pdMS_TO_TICKS(5));
}
}
}
}
http.end();
if (received < 128 || dst[0] != 0xFF || dst[1] != 0xD8) return 0;
return received;
}
// Выполнение команд Яндекс Музыки внутри фоновой задачи (потокобезопасно + без одновременных TLS)
void executeYandexCommand(YmCmdType cmd, int arg, bool isSkip, uint32_t playedSec, uint32_t gen, uint8_t* coverTmpBuf) {
auto isStale = [&]() -> bool {
xSemaphoreTake(netMutex, portMAX_DELAY);
bool stale = (gen != ymCmdGen);
xSemaphoreGive(netMutex);
return stale;
};
if (!ym.hasToken()) {
xSemaphoreTake(netMutex, portMAX_DELAY);
if (gen == ymCmdGen) {
ymBusy       = false;
ymStatusText = "Укажите токен на radio.local";
}
xSemaphoreGive(netMutex);
needFullRedraw = true;
return;
}
if (cmd == YM_CMD_INIT_ACCOUNT) {
if (ym.checkAccount() && !isStale()) {
ym.fetchPlaylists();
}
bool shouldContinue = false;
int  contSrcIdx = 0;
xSemaphoreTake(netMutex, portMAX_DELAY);
if (gen == ymCmdGen) {
if (ym.accountOk && activeMode == MODE_YANDEX && uiState != STATE_STANDBY) {
shouldContinue = true;
contSrcIdx     = ymSourceIdx;
ymStatusText   = "Загрузка списка...";
} else {
ymBusy       = false;
ymStatusText = ym.accountOk ? ("OK: " + ym.login) : ym.lastError;
}
}
xSemaphoreGive(netMutex);
needFullRedraw = true;
if (shouldContinue) {
cmd = YM_CMD_SELECT_SOURCE;
arg = contSrcIdx;
} else {
return;
}
}
if (!ym.accountOk) {
if (!ym.checkAccount()) {
xSemaphoreTake(netMutex, portMAX_DELAY);
if (gen == ymCmdGen) {
ymBusy = false;
ymStatusText = ym.lastError;
}
xSemaphoreGive(netMutex);
needFullRedraw = true;
return;
}
if (isStale()) return;
ym.fetchPlaylists();
}
if (isStale()) return;
bool ok = false;
int targetTrackIdx = ymTrackIdx;
if (cmd == YM_CMD_SELECT_SOURCE) {
if (startupRestoreYandexPending) arg = lastYmSourceIndex;
YmSource src;
xSemaphoreTake(netMutex, portMAX_DELAY);
if (ym.sources.empty()) {
// FIX: сбрасываем ymBusy, иначе экран навсегда зависает на "Загрузка списка..."
ymBusy       = false;
ymStatusText = "Список пуст. Обновите источник";
xSemaphoreGive(netMutex);
needFullRedraw = true;
return;
}
if (arg < 0 || arg >= (int)ym.sources.size()) arg = 0;
ymSourceIdx = arg;
src = ym.sources[ymSourceIdx];
xSemaphoreGive(netMutex);
if (src.type == YM_SRC_WAVE) {
ok = ym.fetchWaveBatch("", true);
if (ok && !isStale()) ym.sendWaveFeedback("radioStarted", nullptr);
} else if (src.type == YM_SRC_FAVS) {
std::vector<YmTrack> favCopy;
xSemaphoreTake(netMutex, portMAX_DELAY);
favCopy = ymFavs;
xSemaphoreGive(netMutex);
if (!favCopy.empty()) {
if (startupRestoreYandexPending && lastYmShuffle && favCopy.size() > 1) {
for (size_t k = favCopy.size() - 1; k > 0; --k) {
  size_t j = (size_t)(esp_random() % (uint32_t)(k + 1));
  if (j != k) std::swap(favCopy[k], favCopy[j]);
}
}
ym.setQueueFromTracks(favCopy);
ok = true;
} else {
ym.setError("Избранное пусто (2x Ввод)");
ok = false;
}
} else if (src.type == YM_SRC_LIKES) {
ok = ym.loadLikedTracks();
} else {
ok = ym.loadPlaylistTracks(src.kind);
}
targetTrackIdx = ok ? 0 : -1;
if (ok && startupRestoreYandexPending && lastYmTrackId.length() > 0) {
  xSemaphoreTake(netMutex, portMAX_DELAY);
  for (int k = 0; k < (int)ym.queue.size(); ++k) {
    if (ym.queue[k].id == lastYmTrackId) { targetTrackIdx = k; break; }
  }
  xSemaphoreGive(netMutex);
}
if (startupRestoreYandexPending) startupRestoreYandexPending = false;
} else if (cmd == YM_CMD_PLAY_FAVS) {
std::vector<YmTrack> favCopy;
xSemaphoreTake(netMutex, portMAX_DELAY);
favCopy = ymFavs;
for (size_t i = 0; i < ym.sources.size(); i++) {
if (ym.sources[i].type == YM_SRC_FAVS) { ymSourceIdx = (int)i; break; }
}
xSemaphoreGive(netMutex);
if (!favCopy.empty()) {
if (isSkip && favCopy.size() > 1) {
// isSkip = true используется как флаг случайного перемешивания избранного
for (size_t i = favCopy.size() - 1; i > 0; i--) {
size_t j = (size_t)(esp_random() % (uint32_t)(i + 1));
if (i != j) std::swap(favCopy[i], favCopy[j]);
}
arg = 0;
}
ym.setQueueFromTracks(favCopy);
targetTrackIdx = (arg >= 0 && arg < (int)favCopy.size()) ? arg : 0;
ok = true;
} else {
ym.setError("Избранное пусто");
ok = false;
}
} else if (cmd == YM_CMD_PLAY_INDEX) {
xSemaphoreTake(netMutex, portMAX_DELAY);
if (arg >= 0 && arg < (int)ym.queue.size()) {
targetTrackIdx = arg;
ok = true;
}
xSemaphoreGive(netMutex);
} else if (cmd == YM_CMD_NEXT) {
bool isWave = false, isLikes = false;
bool hasCurTr = false;
YmTrack curTrCopy;
String lastId = "";
int nextIdx = 0;
int qSize = 0;
xSemaphoreTake(netMutex, portMAX_DELAY);
if (ymSourceIdx >= 0 && ymSourceIdx < (int)ym.sources.size()) {
isWave  = (ym.sources[ymSourceIdx].type == YM_SRC_WAVE);
isLikes = (ym.sources[ymSourceIdx].type == YM_SRC_LIKES);
}
if (isWave && ymTrackIdx >= 0 && ymTrackIdx < (int)ym.queue.size()) {
curTrCopy = ym.queue[ymTrackIdx];
hasCurTr  = true;
}
nextIdx = ymTrackIdx + 1;
qSize   = (int)ym.queue.size();
if (isWave && nextIdx >= qSize) {
lastId = (!ym.queue.empty()) ? ym.queue.back().id : "";
if (ym.queue.size() > 40) {
ym.queue.erase(ym.queue.begin(), ym.queue.begin() + 30);
nextIdx = (int)ym.queue.size();
qSize   = nextIdx;
}
}
xSemaphoreGive(netMutex);
if (hasCurTr && !isStale()) {
ym.sendWaveFeedback(isSkip ? "skip" : "trackFinished", &curTrCopy, playedSec);
}
if (isStale()) return;
if (isWave && nextIdx >= qSize) {
ok = ym.fetchWaveBatch(lastId, false);
xSemaphoreTake(netMutex, portMAX_DELAY);
if (ok && nextIdx < (int)ym.queue.size()) targetTrackIdx = nextIdx;
else ok = false;
xSemaphoreGive(netMutex);
} else if (isLikes && nextIdx >= qSize) {
if (ym.loadMoreLikedTracks(YM_LIKES_PAGE_SIZE)) {
xSemaphoreTake(netMutex, portMAX_DELAY);
targetTrackIdx = nextIdx;
ok = (targetTrackIdx < (int)ym.queue.size());
xSemaphoreGive(netMutex);
} else if (qSize > 0) {
targetTrackIdx = 0;
ok = true;
}
} else if (qSize > 0) {
targetTrackIdx = nextIdx % qSize;
ok = true;
}
} else if (cmd == YM_CMD_PREV) {
xSemaphoreTake(netMutex, portMAX_DELAY);
if (!ym.queue.empty()) {
targetTrackIdx = (ymTrackIdx > 0) ? (ymTrackIdx - 1) : ((int)ym.queue.size() - 1);
ok = true;
}
xSemaphoreGive(netMutex);
}
if (isStale()) return;
YmTrack tr;
bool validTrack = false;
xSemaphoreTake(netMutex, portMAX_DELAY);
if (ok && targetTrackIdx >= 0 && targetTrackIdx < (int)ym.queue.size()) {
tr = ym.queue[targetTrackIdx];
validTrack = true;
} else if (gen == ymCmdGen) {
ymBusy = false;
ymStatusText = ym.lastError.length() > 0 ? ym.lastError : "Нет треков";
}
xSemaphoreGive(netMutex);
if (!validTrack) {
needFullRedraw = true;
return;
}
String mp3Url;
uint32_t bitrate = 0;
if (ym.resolveTrackUrl(tr.id, mp3Url, bitrate)) {
if (isStale()) return;
bool isWave = false;
xSemaphoreTake(netMutex, portMAX_DELAY);
if (ymSourceIdx >= 0 && ymSourceIdx < (int)ym.sources.size()) {
isWave = (ym.sources[ymSourceIdx].type == YM_SRC_WAVE);
}
xSemaphoreGive(netMutex);
if (isWave) ym.sendWaveFeedback("trackStarted", &tr);
if (isStale()) return;
// Скачиваем обложку Яндекса СЕЙЧАС — ДО старта audio.connecttohost(https://...),
// чтобы не открывать 2 одновременных TLS-соединения (экономия ~45 КБ внутренней DRAM!)
String coverUrl = YandexMusicClient::buildCoverUrl(tr.coverUri);
size_t preloadedJpgSize = 0;
#if ENABLE_COVER_ART
if (coverUrl.length() > 10 && coverTmpBuf && coverJpgBuf && ESP.getFreeHeap() >= 55000) {
preloadedJpgSize = downloadJpgToBuffer(coverUrl, coverTmpBuf, COVER_MAX_BYTES);
}
#endif
xSemaphoreTake(netMutex, portMAX_DELAY);
if (gen == ymCmdGen) {
if (preloadedJpgSize > 0 && coverJpgBuf) {
memcpy(coverJpgBuf, coverTmpBuf, preloadedJpgSize);
coverJpgLen     = preloadedJpgSize;
pendingCoverUrl = coverUrl;
coverJpgReady   = true;
coverReqPending = false;
}
ymTrackIdx         = targetTrackIdx;
ymReadyUrl         = mp3Url;
ymReadyTitle       = tr.title;
ymReadyArtist      = tr.artist;
ymReadyAlbum       = tr.album;
ymReadyCoverUrl    = coverUrl;
ymReadyBitrate     = bitrate;
ymReadyDurationSec = tr.durationSec;
ymStreamReady      = true;
ymBusy             = false;
ymStatusText       = "";
}
xSemaphoreGive(netMutex);
} else {
xSemaphoreTake(netMutex, portMAX_DELAY);
if (gen == ymCmdGen) {
ymBusy = false;
ymStatusText = ym.lastError;
}
xSemaphoreGive(netMutex);
needFullRedraw = true;
}
}
// Выполнение команд файлового менеджера Облака Mail.ru внутри фоновой задачи
void executeMailruCommand(MrCmdType cmd, int arg, uint32_t gen) {
if (!mr.hasLink()) {
xSemaphoreTake(netMutex, portMAX_DELAY);
if (gen == mrCmdGen) {
mrBusy = false;
mrStatusText = "Укажите ссылку на radio.local";
}
xSemaphoreGive(netMutex);
needFullRedraw = true;
return;
}
// --- А. Команды навигации по папкам (НЕ прерывают текущее воспроизведение) ---
if (isMrBrowseOnlyCmd(cmd)) {
String targetWl = mr.rootWeblink;
if (cmd == MR_CMD_OPEN_SUBDIR) {
if (arg >= 0 && arg < (int)mr.browseFolders.size()) {
targetWl = mr.browseFolders[arg].weblink;
} else {
targetWl = mr.browseWeblink;
}
} else if (cmd == MR_CMD_UP_DIR) {
String p = mr.parentWeblinkOf(mr.browseWeblink);
targetWl = (p.length() > 0) ? p : mr.rootWeblink;
} else if (cmd == MR_CMD_GOTO_DEPTH) {
targetWl = mr.weblinkAtDepth(arg);
} else if (cmd == MR_CMD_REFRESH_DIR) {
targetWl = (mr.browseWeblink.length() > 0) ? mr.browseWeblink : mr.rootWeblink;
}
bool ok = mr.openDirectory(targetWl);
if (!ok && gen == mrCmdGen) {
  Serial.printf("[MailRu] openDirectory failed (%s), retry... heap=%u\n", mr.lastError.c_str(), (unsigned)ESP.getFreeHeap());
  vTaskDelay(pdMS_TO_TICKS(150));
  ok = mr.openDirectory(targetWl);
}
xSemaphoreTake(netMutex, portMAX_DELAY);
if (gen == mrCmdGen) {
mrBusy             = false;
mrStatusText       = ok ? "" : mr.lastError;
mrMenuResetPending = true;
}
xSemaphoreGive(netMutex);
needFullRedraw = true;
return;
}
// --- Б. Команды, запускающие воспроизведение ---
int targetIdx = mrTrackIdx;
if (cmd == MR_CMD_RESTORE_PLAYBACK) {
  bool restored = false;
  if (lastMrPlayWeblink == "__favs__") {
    std::vector<MailruTrack> favCopy;
    xSemaphoreTake(netMutex, portMAX_DELAY);
    favCopy = mrFavs;
    xSemaphoreGive(netMutex);
    restored = mr.loadTracksIntoPlayQueue(favCopy, lastMrPlayTitle.length() ? lastMrPlayTitle : "Избранное", "__favs__", lastMrShuffle);
  } else if (lastMrMix) {
    String startWl = lastMrPlayWeblink.length() ? lastMrPlayWeblink : mr.rootWeblink;
    String startTitle = lastMrPlayTitle.length() ? lastMrPlayTitle : "Облако";
    auto onProg = [&](size_t trCnt, size_t fDone) {
      xSemaphoreTake(netMutex, portMAX_DELAY);
      if (gen == mrCmdGen) mrStatusText = "Восстанавливаю микс: " + String(trCnt) + " тр.";
      xSemaphoreGive(netMutex);
      needFullRedraw = true;
    };
    auto isCanc = [&]() -> bool { return (gen != mrCmdGen); };
    restored = mr.loadRecursiveShuffleIntoPlayQueue(startWl, startTitle, onProg, isCanc);
  } else {
    String folderWl = lastMrPlayWeblink.length() ? lastMrPlayWeblink : mr.rootWeblink;
    restored = mr.openDirectory(folderWl) && mr.activateBrowseAsPlayQueue();
  }
  if (!restored || !mr.hasPlayTracks()) {
    xSemaphoreTake(netMutex, portMAX_DELAY);
    if (gen == mrCmdGen) { mrBusy = false; mrStatusText = "Не удалось восстановить очередь"; }
    xSemaphoreGive(netMutex);
    needFullRedraw = true;
    return;
  }
  mrShuffle = lastMrShuffle;
  targetIdx = 0;
  for (int k = 0; k < (int)mr.playCount(); ++k) {
    if (String(mr.playTracks.weblinkCStr(k)) == lastMrTrackWeblink) { targetIdx = k; break; }
  }
} else if (cmd == MR_CMD_LOAD_ROOT) {
if (!mr.openDirectory(mr.rootWeblink)) {
xSemaphoreTake(netMutex, portMAX_DELAY);
if (gen == mrCmdGen) { mrBusy = false; mrStatusText = mr.lastError; }
xSemaphoreGive(netMutex);
needFullRedraw = true;
return;
}
if (activeMode != MODE_MAILRU || uiState == STATE_STANDBY) {
xSemaphoreTake(netMutex, portMAX_DELAY);
if (gen == mrCmdGen) { mrBusy = false; mrStatusText = ""; }
xSemaphoreGive(netMutex);
needFullRedraw = true;
return;
}
if (mr.browseTracks.empty()) {
// В корне только папки — открываем файловый менеджер на экране
xSemaphoreTake(netMutex, portMAX_DELAY);
if (gen == mrCmdGen) {
mrBusy             = false;
mrStatusText       = mr.browseFolders.empty() ? "Папка пуста" : "Выберите папку";
mrOpenMenuPending  = !mr.browseFolders.empty();
mrMenuResetPending = true;
}
xSemaphoreGive(netMutex);
needFullRedraw = true;
return;
}
mr.activateBrowseAsPlayQueue();
targetIdx = 0;
} else if (cmd == MR_CMD_PLAY_SUBDIR) {
String targetWl = mr.browseWeblink;
if (arg >= 0 && arg < (int)mr.browseFolders.size()) {
targetWl = mr.browseFolders[arg].weblink;
}
if (!mr.openDirectory(targetWl)) {
xSemaphoreTake(netMutex, portMAX_DELAY);
if (gen == mrCmdGen) { mrBusy = false; mrStatusText = mr.lastError; }
xSemaphoreGive(netMutex);
needFullRedraw = true;
return;
}
if (mr.browseTracks.empty()) {
xSemaphoreTake(netMutex, portMAX_DELAY);
if (gen == mrCmdGen) {
mrBusy             = false;
mrStatusText       = mr.browseFolders.empty() ? "В папке нет аудио" : "Выберите подпапку";
mrMenuResetPending = true;
}
xSemaphoreGive(netMutex);
needFullRedraw = true;
return;
}
mr.activateBrowseAsPlayQueue();
targetIdx = 0;
} else if (cmd == MR_CMD_PLAY_SHUFFLE_CUR || cmd == MR_CMD_PLAY_SHUFFLE_SUB) {
String startWl = (mr.browseWeblink.length() > 0) ? mr.browseWeblink : mr.rootWeblink;
String startTitle = mr.browseTitle.length() > 0 ? mr.browseTitle : (mr.rootTitle.length() > 0 ? mr.rootTitle : "Облако");
if (cmd == MR_CMD_PLAY_SHUFFLE_SUB && arg >= 0 && arg < (int)mr.browseFolders.size()) {
startWl    = mr.browseFolders[arg].weblink;
startTitle = mr.browseFolders[arg].name;
}
mrShuffle = true;
// Быстрый путь: текущая папка без подпапок -> без лишних HTTP-запросов
if (cmd == MR_CMD_PLAY_SHUFFLE_CUR && mr.browseLoaded && mr.browseFolderCount() == 0 && mr.browseTrackCount() > 0) {
mr.activateBrowseAsPlayQueue();
int total = (int)mr.playCount();
targetIdx = (total > 1) ? (int)(esp_random() % total) : 0;
} else {
auto onProg = [&](size_t trCnt, size_t fDone) {
xSemaphoreTake(netMutex, portMAX_DELAY);
if (gen == mrCmdGen) {
mrStatusText = "Сканирую (" + String(fDone) + "): " + String(trCnt) + " тр.";
}
xSemaphoreGive(netMutex);
needFullRedraw = true;
};
auto isCanc = [&]() -> bool {
return (gen != mrCmdGen);
};
bool ok = mr.loadRecursiveShuffleIntoPlayQueue(startWl, startTitle, onProg, isCanc);
if (!ok) {
xSemaphoreTake(netMutex, portMAX_DELAY);
if (gen == mrCmdGen) {
mrBusy     = false;
mrScanning = false;
mrStatusText = mr.lastError.length() > 0 ? mr.lastError : "Треки не найдены";
}
xSemaphoreGive(netMutex);
needFullRedraw = true;
return;
}
int total = (int)mr.playCount();
// Если собран микс из подпапок — очередь уже перемешана Фишером-Йетсом, стартуем с 0
// Если подпапок не было — берём случайный индекс
targetIdx = mr.playIsMix ? 0 : ((total > 1) ? (int)(esp_random() % total) : 0);
}
} else if (cmd == MR_CMD_PLAY_FAVS || cmd == MR_CMD_PLAY_FAVS_SHUFFLE) {
bool doShuf = (cmd == MR_CMD_PLAY_FAVS_SHUFFLE);
std::vector<MailruTrack> favCopy;
xSemaphoreTake(netMutex, portMAX_DELAY);
favCopy = mrFavs;
xSemaphoreGive(netMutex);
if (favCopy.empty()) {
xSemaphoreTake(netMutex, portMAX_DELAY);
if (gen == mrCmdGen) { mrBusy = false; mrStatusText = "Избранное пусто"; }
xSemaphoreGive(netMutex);
needFullRedraw = true;
return;
}
if (doShuf) mrShuffle = true;
mr.loadTracksIntoPlayQueue(favCopy, doShuf ? "Микс: Избранное" : "Избранное", "__favs__", doShuf);
int total = (int)mr.playCount();
targetIdx = (!doShuf && arg >= 0 && arg < total) ? arg : 0;
} else if (cmd == MR_CMD_PLAY_BROWSE) {
if (mr.browseTracks.empty()) {
xSemaphoreTake(netMutex, portMAX_DELAY);
if (gen == mrCmdGen) { mrBusy = false; mrStatusText = "В папке нет аудио"; }
xSemaphoreGive(netMutex);
needFullRedraw = true;
return;
}
if (!mr.isViewingPlayDir() || mr.playTracks.count() != mr.browseTracks.count()) {
mr.activateBrowseAsPlayQueue();
}
int total = (int)mr.playCount();
targetIdx = (arg >= 0 && arg < total) ? arg : 0;
} else if (cmd == MR_CMD_RESUME_PLAY) {
if (!mr.hasPlayTracks()) {
xSemaphoreTake(netMutex, portMAX_DELAY);
if (gen == mrCmdGen) { mrBusy = false; mrStatusText = "Выберите папку"; }
xSemaphoreGive(netMutex);
needFullRedraw = true;
return;
}
int total = (int)mr.playCount();
targetIdx = (mrTrackIdx >= 0 && mrTrackIdx < total) ? mrTrackIdx : 0;
} else if (cmd == MR_CMD_NEXT || cmd == MR_CMD_PREV) {
if (!mr.hasPlayTracks()) {
xSemaphoreTake(netMutex, portMAX_DELAY);
if (gen == mrCmdGen) { mrBusy = false; mrStatusText = "Выберите папку"; }
xSemaphoreGive(netMutex);
needFullRedraw = true;
return;
}
int total = (int)mr.playCount();
if (cmd == MR_CMD_NEXT) {
if (mr.playIsMix) {
// В рекурсивном миксе очередь уже перемешана Фишером-Йетсом (без повторов!)
targetIdx = (mrTrackIdx + 1) % total;
if (targetIdx == 0 && total > 2) {
mr.playTracks.shuffle();
}
} else if (mrShuffle && total > 1) {
int r = (int)(esp_random() % total);
if (r == mrTrackIdx) r = (r + 1) % total;
targetIdx = r;
} else {
targetIdx = (mrTrackIdx + 1) % total;
}
} else {
targetIdx = (mrTrackIdx - 1 + total) % total;
}
}
if (!mr.hasPlayTracks()) {
xSemaphoreTake(netMutex, portMAX_DELAY);
if (gen == mrCmdGen) { mrBusy = false; mrStatusText = "Выберите папку"; }
xSemaphoreGive(netMutex);
needFullRedraw = true;
return;
}
MailruTrack tr = mr.playTracks.get(targetIdx);
String playUrl;
if (mr.resolveTrackUrl(tr, playUrl)) {
String coverUrl = (tr.folderCover.length() > 0) ? mr.buildDirectFileUrl(tr.folderCover) : "";
String trFolder = mr.playIsMix
? MailruCloudClient::extractParentFolderName(tr.weblink, mr.rootWeblink, mr.playTitle)
: mr.playTitle;
xSemaphoreTake(netMutex, portMAX_DELAY);
if (gen == mrCmdGen) {
mrTrackIdx         = targetIdx;
mrReadyUrl         = playUrl;
mrReadyRawName     = tr.name;
mrReadyCoverUrl    = coverUrl;
mrReadyTrackFolder = trFolder;
mrStreamReady      = true;
mrBusy             = false;
mrScanning         = false;
mrStatusText       = "";
}
xSemaphoreGive(netMutex);
String coverArtist, coverTrack;
splitArtistAndTrack(tr.name, coverArtist, coverTrack);
if (coverUrl.length() > 0) {
requestDirectCoverUrl(coverUrl, coverArtist, coverTrack);
} else {
requestCoverArt(coverArtist, coverTrack);
}
} else {
xSemaphoreTake(netMutex, portMAX_DELAY);
if (gen == mrCmdGen) {
mrBusy = false;
mrScanning = false;
mrStatusText = mr.lastError.length() > 0 ? mr.lastError : "Ошибка открытия файла";
}
xSemaphoreGive(netMutex);
needFullRedraw = true;
}
}
// Единая фоновая задача: Яндекс + Облако Mail.ru + Погода + Обложки
void netBackgroundTask(void* param) {
uint8_t* localBuf = (uint8_t*)ps_malloc(COVER_MAX_BYTES);
for (;;) {
if (iptvSource.active) {
  vTaskDelay(pdMS_TO_TICKS(200));
  continue;
}
String tokenToSave;
uint32_t tokenGen = 0;
bool saveTokenPending = false;
xSemaphoreTake(netMutex, portMAX_DELAY);
if (ymTokenUpdatePending) {
tokenToSave = ymPendingToken;
ymPendingToken = "";
ymTokenUpdatePending = false;
tokenGen = ymCmdGen;
saveTokenPending = true;
}
xSemaphoreGive(netMutex);
if (saveTokenPending) {
ym.saveToken(tokenToSave);
bool hasToken = ym.hasToken();
xSemaphoreTake(netMutex, portMAX_DELAY);
if (tokenGen == ymCmdGen) {
ymTrackIdx = -1;
ymSourceIdx = 0;
if (hasToken) {
ymBusy = true;
ymStatusText = "Проверка токена...";
if (ymPendingCmd == YM_CMD_NONE) {
ymPendingCmd = YM_CMD_INIT_ACCOUNT;
ymPendingArg = 0;
ymPendingSkip = false;
ymPendingPlayedSec = 0;
}
} else {
ymBusy = false;
ymStatusText = "Токен удалён";
ymTokenClearPending = true;
}
}
xSemaphoreGive(netMutex);
needFullRedraw = true;
vTaskDelay(pdMS_TO_TICKS(40));
continue;
}
if (WiFi.status() != WL_CONNECTED) {
vTaskDelay(pdMS_TO_TICKS(400));
continue;
}
if (staroePendingTitleId > 0) {
  uint32_t sid = staroePendingTitleId;
  staroePendingTitleId = 0;
  String fetchedTitle, fetchedCover;
  StaroeRadioSource::fetchMetaForId(sid, fetchedTitle, fetchedCover, staroeSource.useSuMirror);
  if (fetchedTitle.length() > 0) {
    staroeSource.addOrUpdate(sid, fetchedTitle);
    if (activeMode == MODE_STAROE && staroeSource.playingArchive && staroeSource.activeArchId == sid) {
      trackName = fetchedTitle;
      streamRawTitle = fetchedTitle;
      needFullRedraw = true;
    }
  }
  if (fetchedCover.length() > 10) {
    staroeSource.setCoverUrl(sid, fetchedCover);
  }
}
if (staroeSearchPending) {
  String q;
  if (netMutex && xSemaphoreTake(netMutex, pdMS_TO_TICKS(200)) == pdTRUE) {
    q = staroeSearchQuery;
    staroeSearchPending = false;
    xSemaphoreGive(netMutex);
  } else {
    staroeSearchPending = false;
  }
  std::vector<StaroeSearchItem> res;
  bool ok = StaroeRadioSource::searchArchive(q, res, 35);
  String j = "[";
  for (size_t i = 0; i < res.size(); ++i) {
    if (i > 0) j += ",";
    j += "{\"id\":" + String(res[i].id) + ",\"title\":\"" + jsonEscape(res[i].title) + "\"}";
  }
  j += "]";
  if (netMutex && xSemaphoreTake(netMutex, pdMS_TO_TICKS(200)) == pdTRUE) {
    staroeSearchJson = j;
    staroeSearchErr  = ok ? "" : "Не удалось выполнить поиск (проверьте интернет или повторите)";
    staroeSearchDone = true;
    xSemaphoreGive(netMutex);
  } else {
    staroeSearchDone = true;
  }
}
// 0.45. Команды МДС — Модель для сборки (MODE_MDS)
if (mdsPendingCmd != MDS_CMD_NONE) {
  MdsCmdType mCmd = MDS_CMD_NONE;
  String a1, a2;
  if (netMutex && xSemaphoreTake(netMutex, pdMS_TO_TICKS(200)) == pdTRUE) {
    mCmd = mdsPendingCmd;
    a1 = mdsCmdArg1;
    a2 = mdsCmdArg2;
    mdsPendingCmd = MDS_CMD_NONE;
    mdsBusy = true;
    xSemaphoreGive(netMutex);
  } else {
    mCmd = mdsPendingCmd;
    mdsPendingCmd = MDS_CMD_NONE;
  }

  if (mCmd == MDS_CMD_BROWSE) {
    std::vector<MdsCatalogItem> items;
    bool ok = MdsSource::browse(a1, items, 90);
    Serial.printf("[MDS] browse(%s) ok=%d items=%u heap=%u\n", a1.c_str(), (int)ok, (unsigned)items.size(), (unsigned)ESP.getFreeHeap());
    String j = "[";
    for (size_t i = 0; i < items.size(); ++i) {
      if (i) j += ",";
      j += String("{\"isDir\":") + (items[i].isDir ? "true" : "false") +
           ",\"p\":\"" + jsonEscape(items[i].pathOrKey) + "\"" +
           ",\"t\":\"" + jsonEscape(items[i].title) + "\"" +
           ",\"s\":\"" + jsonEscape(items[i].sub) + "\"}";
    }
    j += "]";
    if (netMutex && xSemaphoreTake(netMutex, pdMS_TO_TICKS(300)) == pdTRUE) {
      mdsBrowsePath  = a1;
      mdsBrowseItems = std::move(items);
      mdsBrowseJson  = j;
      mdsBrowseErr   = ok ? "" : "Ошибка загрузки каталога МДС";
      mdsBrowseDone  = true;
      mdsBusy        = false;
      xSemaphoreGive(netMutex);
    } else {
      mdsBrowseDone = true;
      mdsBusy = false;
    }
    if (uiState == STATE_MDS_MENU && mdsMenuInCatalog) needFullRedraw = true;
  } else if (mCmd == MDS_CMD_SEARCH) {
    std::vector<MdsCatalogItem> items;
    bool ok = MdsSource::search(a1, items, 45);
    String j = "[";
    for (size_t i = 0; i < items.size(); ++i) {
      if (i) j += ",";
      j += String("{\"p\":\"") + jsonEscape(items[i].pathOrKey) + "\"" +
           ",\"t\":\"" + jsonEscape(items[i].title) + "\"" +
           ",\"s\":\"" + jsonEscape(items[i].sub) + "\"}";
    }
    j += "]";
    if (netMutex && xSemaphoreTake(netMutex, pdMS_TO_TICKS(300)) == pdTRUE) {
      mdsSearchJson = j;
      mdsSearchErr  = ok ? "" : "Ошибка поиска в архиве МДС";
      mdsSearchDone = true;
      mdsBusy       = false;
      xSemaphoreGive(netMutex);
    } else {
      mdsSearchDone = true;
      mdsBusy = false;
    }
  } else if (mCmd == MDS_CMD_PLAY) {
    String mp3Url, title = a2;
    bool ok = MdsSource::resolvePlayUrl(a1, mp3Url, title);
    if (netMutex && xSemaphoreTake(netMutex, pdMS_TO_TICKS(300)) == pdTRUE) {
      if (ok && mp3Url.length() > 12) {
        mdsReadyKey   = a1;
        mdsReadyTitle = title.length() ? title : ("МДС #" + a1.substring(0, 6));
        mdsReadyUrl   = mp3Url;
        mdsPlayReady  = true;
      }
      mdsBusy = false;
      xSemaphoreGive(netMutex);
    } else {
      mdsBusy = false;
    }
  } else if (mCmd == MDS_CMD_RANDOM) {
    MdsCatalogItem picked;
    String mp3Url, title;
    bool ok = MdsSource::pickRandom(picked);
    Serial.printf("[MDS] random pick ok=%d key=%s title=%s\n", (int)ok, picked.pathOrKey.c_str(), picked.title.c_str());
    if (ok) {
      title = picked.title;
      ok = MdsSource::resolvePlayUrl(picked.pathOrKey, mp3Url, title);
      Serial.printf("[MDS] random resolve ok=%d url=%s\n", (int)ok, mp3Url.c_str());
    }
    if (netMutex && xSemaphoreTake(netMutex, pdMS_TO_TICKS(300)) == pdTRUE) {
      if (ok && mp3Url.length() > 12) {
        mdsReadyKey   = picked.pathOrKey;
        mdsReadyTitle = title.length() ? title : picked.title;
        mdsReadyUrl   = mp3Url;
        mdsPlayReady  = true;
      }
      mdsBusy = false;
      xSemaphoreGive(netMutex);
    } else {
      mdsBusy = false;
    }
  } else if (mCmd == MDS_CMD_DL_FILE || mCmd == MDS_CMD_DL_FOLDER) {
    bool toUsb = mdsDlToUsb;
    mdsDlActive = true;
    mdsDlCancel = false;
    mdsDlPct    = 0;
    auto dlOne = [&](const String& key, const String& title, int curNum, int totNum) -> bool {
      if (mdsDlCancel) return false;
      String mp3Url, t = title;
      MdsShelfItem* sh = mdsSource.findByKey(key);
      if (sh && sh->mp3Url.startsWith("http://")) {
        mp3Url = sh->mp3Url;
        if (t.length() == 0) t = sh->title;
      } else {
        if (!MdsSource::resolvePlayUrl(key, mp3Url, t)) return false;
      }
      if (t.length() == 0) t = "mds_" + key.substring(0, 6);
      String prefix = (totNum > 1) ? ("[" + String(curNum) + "/" + String(totNum) + "] ") : "";
      if (netMutex && xSemaphoreTake(netMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        mdsDlMsg = prefix + t;
        xSemaphoreGive(netMutex);
      }
      String fullPath = MdsSource::savedFilePath(t, toUsb);
      File sdFile;
      FILE* usbFile = nullptr;
      if (toUsb) {
        if (!usbMounted) return false;
        mkdir("/usb/MDS", 0777);
        usbFile = fopen(fullPath.c_str(), "wb");
        if (!usbFile) return false;
      } else {
        if (!sdMounted) return false;
        if (!SD.exists("/MDS")) SD.mkdir("/MDS");
        sdFile = SD.open(fullPath.c_str(), FILE_WRITE);
        if (!sdFile) return false;
      }
      WiFiClient wc;
      HTTPClient http;
      http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
      http.setTimeout(15000);
      bool ok = false;
      if (http.begin(wc, mp3Url)) {
        http.addHeader("User-Agent", "ESP32-S3 Winegret");
        int code = http.GET();
        if (code == 200) {
          int totalLen = http.getSize();
          WiFiClient* st = http.getStreamPtr();
          uint8_t* buf = (uint8_t*)heap_caps_malloc(8192, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
          if (!buf) buf = (uint8_t*)malloc(4096);
          size_t bufSz = buf ? 8192 : 0;
          if (buf) {
            size_t got = 0;
            unsigned long lastData = millis();
            while (!mdsDlCancel && (http.connected() || st->available() > 0)) {
              if (totalLen > 0 && got >= (size_t)totalLen) break;
              int av = st->available();
              if (av <= 0) {
                if (millis() - lastData > 10000UL) break;
                vTaskDelay(2);
                continue;
              }
              lastData = millis();
              size_t toRead = min((size_t)av, bufSz);
              int n = st->readBytes(buf, toRead);
              if (n <= 0) break;
              if (toUsb) fwrite(buf, 1, (size_t)n, usbFile);
              else sdFile.write(buf, (size_t)n);
              got += (size_t)n;
              if (totalLen > 0) {
                uint8_t fp = (uint8_t)min(100UL, (unsigned long)((uint64_t)got * 100ULL / (uint64_t)totalLen));
                mdsDlPct = (totNum > 1) ? (uint8_t)(((curNum - 1) * 100 + fp) / totNum) : fp;
              }
              vTaskDelay(1);
            }
            free(buf);
            ok = (!mdsDlCancel && got > 4096);
          }
        }
        http.end();
      }
      if (toUsb) {
        if (usbFile) fclose(usbFile);
        if (!ok) unlink(fullPath.c_str());
      } else {
        sdFile.close();
        if (!ok) SD.remove(fullPath.c_str());
      }
      return ok;
    };

    int okCnt = 0, totCnt = 1;
    if (mCmd == MDS_CMD_DL_FILE) {
      if (dlOne(a1, a2, 1, 1)) okCnt = 1;
    } else {
      std::vector<MdsCatalogItem> items;
      MdsSource::browse(a1, items, 120);
      std::vector<MdsCatalogItem> files;
      for (const auto& it : items) if (!it.isDir) files.push_back(it);
      totCnt = (int)files.size();
      for (int i = 0; i < totCnt && !mdsDlCancel; ++i) {
        if (dlOne(files[i].pathOrKey, files[i].title, i + 1, totCnt)) ++okCnt;
      }
    }
    if (netMutex && xSemaphoreTake(netMutex, pdMS_TO_TICKS(150)) == pdTRUE) {
      if (mdsDlCancel) mdsDlMsg = "Загрузка отменена";
      else if (okCnt > 0) mdsDlMsg = "Сохранено (" + String(okCnt) + "/" + String(totCnt) + ") на " + String(toUsb ? "USB" : "microSD");
      else mdsDlMsg = "Ошибка сохранения (проверьте " + String(toUsb ? "USB" : "microSD") + ")";
      xSemaphoreGive(netMutex);
    }
    mdsDlPct    = (okCnt > 0 && !mdsDlCancel) ? 100 : 0;
    mdsDlActive = false;
    mdsBusy     = false;
  } else {
    mdsBusy = false;
  }
}
// 0.5. Команды TorrServer (MODE_TORRENT)
if (torrPendingCmd != TORR_CMD_NONE) {
  TorrCmdType tCmd = TORR_CMD_NONE;
  String arg1;
  int autoIdx = -1;
  if (netMutex && xSemaphoreTake(netMutex, pdMS_TO_TICKS(200)) == pdTRUE) {
    tCmd = torrPendingCmd;
    arg1 = torrCmdArg1;
    autoIdx = torrAutoPlayIdx;
    torrPendingCmd = TORR_CMD_NONE;
    torrBusy = true;
    xSemaphoreGive(netMutex);
  } else {
    tCmd = torrPendingCmd;
    torrPendingCmd = TORR_CMD_NONE;
  }

  String resJson = "{}";
  String errStr = "";
  bool ok = false;

  if (tCmd == TORR_CMD_PING) {
    String ver;
    ok = torrSource.ping(ver);
    errStr = ok ? "" : torrSource.lastError;
    resJson = String("{\"ok\":") + (ok ? "true" : "false") +
              ",\"ver\":\"" + jsonEscape(ver) + "\",\"err\":\"" + jsonEscape(errStr) + "\"}";
  } else if (tCmd == TORR_CMD_LIST) {
    ok = torrSource.fetchList();
    errStr = ok ? "" : torrSource.lastError;
    resJson = String("{\"ok\":") + (ok ? "true" : "false") + ",\"err\":\"" + jsonEscape(errStr) + "\"}";
  } else if (tCmd == TORR_CMD_OPEN) {
    ok = torrSource.fetchTracks(arg1);
    errStr = ok ? "" : torrSource.lastError;
    resJson = String("{\"ok\":") + (ok ? "true" : "false") + ",\"err\":\"" + jsonEscape(errStr) + "\"}";
    if (ok && autoIdx >= 0 && autoIdx < (int)torrSource.tracks.size()) {
      torrAutoPlayIdx = autoIdx;
      torrAutoPlayReady = true;
    }
  } else if (tCmd == TORR_CMD_ADD) {
    String newHash;
    ok = torrSource.addMagnet(arg1, newHash);
    if (ok) {
      vTaskDelay(pdMS_TO_TICKS(700));
      torrSource.fetchList();
      if (torrSource.fetchTracks(newHash) && autoIdx >= 0 && !torrSource.tracks.empty()) {
        torrAutoPlayIdx = 0;
        torrAutoPlayReady = true;
      }
    } else {
      errStr = torrSource.lastError;
    }
    resJson = String("{\"ok\":") + (ok ? "true" : "false") +
              ",\"hash\":\"" + jsonEscape(newHash) + "\",\"err\":\"" + jsonEscape(errStr) + "\"}";
  } else if (tCmd == TORR_CMD_UPLOAD) {
    String newHash;
    uint8_t* upBuf = nullptr;
    size_t upLen = 0;
    String upName;
    if (netMutex && xSemaphoreTake(netMutex, pdMS_TO_TICKS(200)) == pdTRUE) {
      upBuf = torrUploadBuf; torrUploadBuf = nullptr;
      upLen = torrUploadLen; torrUploadLen = 0;
      upName = torrUploadName; torrUploadName = "";
      xSemaphoreGive(netMutex);
    }
    ok = torrSource.uploadTorrentFile(upBuf, upLen, upName, newHash);
    if (upBuf) free(upBuf);
    if (ok) {
      vTaskDelay(pdMS_TO_TICKS(700));
      torrSource.fetchList();
      if (torrSource.fetchTracks(newHash) && autoIdx >= 0 && !torrSource.tracks.empty()) {
        torrAutoPlayIdx = 0;
        torrAutoPlayReady = true;
      }
    } else {
      errStr = torrSource.lastError;
    }
    resJson = String("{\"ok\":") + (ok ? "true" : "false") +
              ",\"hash\":\"" + jsonEscape(newHash) + "\",\"err\":\"" + jsonEscape(errStr) + "\"}";
  } else if (tCmd == TORR_CMD_DEL) {
    ok = torrSource.removeTorrent(arg1);
    if (ok) {
      if (torrSource.activeHash == arg1) {
        torrSource.activeHash = "";
        torrSource.activeTitle = "";
        torrSource.tracks.clear();
        torrSource.activeTrackIdx = -1;
      }
      torrSource.fetchList();
    } else {
      errStr = torrSource.lastError;
    }
    resJson = String("{\"ok\":") + (ok ? "true" : "false") + ",\"err\":\"" + jsonEscape(errStr) + "\"}";
  } else if (tCmd == TORR_CMD_DL_SD) {
    torrDlActive = true;
    torrDlCancel = false;
    torrDlCur = 0;
    torrDlPct = 0;
    torrDlFile = "";
    torrDlMsg = "Подготовка...";
    if (!sdMounted) {
      errStr = "microSD не подключена";
      torrDlMsg = errStr;
    } else {
      if (arg1.length() >= 8 && torrSource.activeHash != arg1) {
        torrSource.fetchTracks(arg1);
      }
      if (torrSource.tracks.empty()) {
        errStr = "Нет аудиофайлов для скачивания";
        torrDlMsg = errStr;
      } else {
        if (!SD.exists("/Torrents")) SD.mkdir("/Torrents");
        String dirPath = "/Torrents/" + TorrServerSource::sanitizeFatName(torrSource.activeTitle, 42);
        if (!SD.exists(dirPath.c_str())) SD.mkdir(dirPath.c_str());

        uint8_t* dlBuf = (uint8_t*)ps_malloc(8192);
        if (!dlBuf) {
          errStr = "Недостаточно PSRAM";
          torrDlMsg = errStr;
        } else {
          // Сначала сохраняем cover.jpg если есть
          if (torrSource.activeCoverUrl.length() > 10 && !SD.exists((dirPath + "/cover.jpg").c_str())) {
            WiFiClient cCli;
            HTTPClient cHttp;
            cHttp.setConnectTimeout(4000);
            cHttp.setTimeout(6000);
            if (cHttp.begin(cCli, torrSource.activeCoverUrl)) {
              String auth = torrSource.buildAuthHeader();
              if (auth.length() > 0) cHttp.addHeader("Authorization", auth);
              if (cHttp.GET() == 200) {
                File cf = SD.open((dirPath + "/cover.jpg").c_str(), FILE_WRITE);
                if (cf) {
                  WiFiClient* st = cHttp.getStreamPtr();
                  size_t got = 0;
                  unsigned long t0 = millis();
                  while (st && (cHttp.connected() || st->available() > 0) && got < 262144 && (millis() - t0) < 6000UL) {
                    size_t av = st->available();
                    if (av > 0) {
                      int n = st->readBytes(dlBuf, min(av, (size_t)8192));
                      if (n > 0) { cf.write(dlBuf, n); got += (size_t)n; t0 = millis(); }
                    } else vTaskDelay(pdMS_TO_TICKS(5));
                  }
                  cf.close();
                }
              }
              cHttp.end();
            }
          }

          torrDlTotal = (int)torrSource.tracks.size();
          int savedCount = 0;
          for (int i = 0; i < torrDlTotal && !torrDlCancel; ++i) {
            const auto& tr = torrSource.tracks[i];
            torrDlCur = i + 1;
            torrDlFile = tr.name;
            torrDlPct = (uint8_t)((i * 100) / max(1, torrDlTotal));
            torrDlMsg = String("Скачивание ") + String(i + 1) + "/" + String(torrDlTotal) + ": " + tr.name;

            // Определяем расширение
            String ext = ".mp3";
            int dot = tr.path.lastIndexOf('.');
            if (dot > 0 && dot + 1 < (int)tr.path.length()) {
              String e = tr.path.substring(dot);
              if (e.length() <= 5) ext = e;
            }
            char numPrefix[8];
            snprintf(numPrefix, sizeof(numPrefix), "%02d_", i + 1);
            String fpath = dirPath + "/" + String(numPrefix) + TorrServerSource::sanitizeFatName(tr.name, 40) + ext;

            String u = torrSource.streamUrl(torrSource.activeHash, tr.id, tr.path);
            WiFiClient fCli;
            HTTPClient fHttp;
            fHttp.setConnectTimeout(6000);
            fHttp.setTimeout(15000);
            if (fHttp.begin(fCli, u)) {
              int code = fHttp.GET();
              if (code == 200) {
                File out = SD.open(fpath.c_str(), FILE_WRITE);
                if (out) {
                  WiFiClient* st = fHttp.getStreamPtr();
                  uint64_t expected = (tr.size > 0) ? tr.size : (uint64_t)max(0, fHttp.getSize());
                  uint64_t written = 0;
                  unsigned long t0 = millis();
                  while (st && !torrDlCancel && (fHttp.connected() || st->available() > 0)) {
                    size_t av = st->available();
                    if (av > 0) {
                      int n = st->readBytes(dlBuf, min(av, (size_t)8192));
                      if (n > 0) {
                        out.write(dlBuf, n);
                        written += (uint64_t)n;
                        t0 = millis();
                        if (expected > 0) {
                          uint32_t filePct = (uint32_t)min((uint64_t)100, (written * 100ULL) / expected);
                          torrDlPct = (uint8_t)((i * 100 + (int)filePct) / max(1, torrDlTotal));
                        }
                      }
                    } else {
                      if (millis() - t0 > 15000UL) break;
                      vTaskDelay(pdMS_TO_TICKS(10));
                    }
                    if (expected > 0 && written >= expected) break;
                  }
                  out.close();
                  if (torrDlCancel) SD.remove(fpath.c_str());
                  else if (written > 1024) savedCount++;
                }
              }
              fHttp.end();
            }
          }
          free(dlBuf);
          ok = !torrDlCancel && savedCount > 0;
          torrDlPct = ok ? 100 : torrDlPct;
          torrDlMsg = torrDlCancel
            ? "Загрузка отменена"
            : (ok ? ("Готово! Сохранено в " + dirPath + " (" + String(savedCount) + " ф.)") : "Ошибка загрузки файлов");
          if (!ok && !torrDlCancel) errStr = torrDlMsg;
        }
      }
    }
    torrDlActive = false;
    resJson = String("{\"ok\":") + (ok ? "true" : "false") + ",\"msg\":\"" + jsonEscape(torrDlMsg) + "\"}";
  }

  if (netMutex && xSemaphoreTake(netMutex, pdMS_TO_TICKS(200)) == pdTRUE) {
    torrResultJson = resJson;
    torrLastErr    = errStr;
    torrBusy       = false;
    torrCmdDone    = true;
    xSemaphoreGive(netMutex);
  } else {
    torrBusy    = false;
    torrCmdDone = true;
  }
  needFullRedraw = true;
  vTaskDelay(pdMS_TO_TICKS(30));
  continue;
}
// 0.6. Облачное OTA с GitHub Releases (проверка и скачивание)
{
  const unsigned long nowMs = millis();
  bool autoCheckDue = ghCheckEnabled &&
                      ((ghLastCheckMs == 0 && nowMs > 45000UL) ||
                       (ghLastCheckMs > 0 && (nowMs - ghLastCheckMs) >= 86400000UL));
  if (ghCheckPending || (autoCheckDue && ESP.getFreeHeap() >= 65000 && !ghOtaRunning)) {
    bool manual = ghCheckPending;
    ghCheckPending = false;
    if (ESP.getFreeHeap() < 52000) {
      if (manual) ghCheckMsg = "Мало памяти DRAM, поставьте на паузу и повторите";
      else ghLastCheckMs = nowMs - 86400000UL + 60000UL;
    } else {
      ghLastCheckMs = nowMs;
      if (manual) ghCheckMsg = "Проверяю GitHub Releases...";
      WiFiClientSecure cli;
      cli.setInsecure();
      HTTPClient http;
      http.setConnectTimeout(5000);
      http.setTimeout(8000);
      String apiUrl = String("https://api.github.com/repos/") + GH_OTA_REPO + "/releases/latest";
      if (http.begin(cli, apiUrl)) {
        http.addHeader("User-Agent", "WiFi-Radio-ESP32");
        http.addHeader("Accept", "application/vnd.github+json");
        int code = http.GET();
        if (code == 200) {
          char* jbuf = (char*)ps_malloc(24576);
          if (jbuf) {
            WiFiClient* st = http.getStreamPtr();
            size_t got = 0;
            unsigned long t0 = millis();
            while (st && got + 1 < 24576 && (millis() - t0) < 7000UL) {
              size_t av = st->available();
              if (av > 0) {
                int n = st->readBytes((uint8_t*)(jbuf + got), min(av, (size_t)(24575 - got)));
                if (n > 0) { got += (size_t)n; t0 = millis(); }
              } else if (!http.connected()) break;
              else vTaskDelay(pdMS_TO_TICKS(5));
            }
            jbuf[got] = '\0';
            String tag = TorrServerSource::extractFieldStr(jbuf, jbuf + got, "tag_name");
            String bestUrl = "";
            const char* p = jbuf;
            while (p < jbuf + got) {
              const char* f = strstr(p, "\"browser_download_url\"");
              if (!f) break;
              String u = TorrServerSource::extractFieldStr(f, jbuf + got, "browser_download_url");
              if (u.endsWith("_ota.bin") || u.endsWith("_app.bin")) { bestUrl = u; break; }
              if (u.endsWith(".bin") && u.indexOf("factory") < 0 && bestUrl.length() == 0) bestUrl = u;
              p = f + 22;
            }
            free(jbuf);
            if (tag.length() > 0 && bestUrl.length() > 10) {
              ghLatestVer = tag;
              ghLatestUrl = bestUrl;
              ghUpdateAvail = (compareFwVersions(tag, FW_VERSION) > 0);
              ghCheckMsg = ghUpdateAvail
                ? ("Доступна новая прошивка " + tag + "!")
                : ("Установлена актуальная версия (" + String(FW_VERSION) + ")");
            } else if (manual) {
              ghCheckMsg = "Релиз с _ota.bin не найден на GitHub";
            }
          }
        } else if (manual) {
          ghCheckMsg = (code > 0) ? ("GitHub HTTP " + String(code)) : "Нет связи с GitHub";
        }
        http.end();
      } else if (manual) {
        ghCheckMsg = "Ошибка подключения к GitHub";
      }
      needFullRedraw = true;
    }
  }

  if (ghOtaStartPending && !ghOtaRunning && ghLatestUrl.length() > 10) {
    ghOtaStartPending = false;
    ghOtaRunning = true;
    ghOtaPct = 0;
    ghCheckMsg = "Подготовка к обновлению " + ghLatestVer + "...";
    setAmpPower(false);
    audio.stopSong();
    cancelCoverArt();
    needFullRedraw = true;
    vTaskDelay(pdMS_TO_TICKS(350));

    WiFiClientSecure cli;
    cli.setInsecure();
    HTTPClient http;
    http.setConnectTimeout(8000);
    http.setTimeout(15000);
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    bool ok = false;
    if (http.begin(cli, ghLatestUrl)) {
      http.addHeader("User-Agent", "WiFi-Radio-ESP32");
      int code = http.GET();
      if (code == 200) {
        int total = http.getSize();
        if (total <= 4194304 && Update.begin(total > 0 ? (size_t)total : UPDATE_SIZE_UNKNOWN, U_FLASH)) {
          uint8_t* otaBuf = (uint8_t*)ps_malloc(4096);
          if (otaBuf) {
            WiFiClient* st = http.getStreamPtr();
            size_t written = 0;
            uint8_t lastPct = 255;
            unsigned long t0 = millis();
            while (st && (http.connected() || st->available() > 0) && (total <= 0 || (int)written < total)) {
              size_t av = st->available();
              if (av > 0) {
                int n = st->readBytes(otaBuf, min(av, (size_t)4096));
                if (n > 0) {
                  if (Update.write(otaBuf, (size_t)n) != (size_t)n) {
                    ghCheckMsg = "Ошибка записи Flash: " + String(Update.errorString());
                    Update.abort();
                    break;
                  }
                  written += (size_t)n;
                  t0 = millis();
                  uint8_t pct = (total > 0) ? (uint8_t)min(99UL, (unsigned long)(written * 100ULL / (size_t)total)) : 50;
                  if (pct != lastPct && (pct >= lastPct + 2 || lastPct == 255)) {
                    lastPct = pct;
                    ghOtaPct = pct;
                    ghCheckMsg = "Загрузка " + ghLatestVer + ": " + String(pct) + "%";
                    needFullRedraw = true;
                  }
                }
              } else {
                if (millis() - t0 > 15000UL) {
                  ghCheckMsg = "Таймаут загрузки с GitHub";
                  Update.abort();
                  break;
                }
                vTaskDelay(pdMS_TO_TICKS(10));
              }
            }
            free(otaBuf);
            if (written > 500000 && Update.end(true)) {
              ghOtaPct = 100;
              ghCheckMsg = "Прошивка " + ghLatestVer + " установлена! Перезагрузка...";
              ok = true;
              ghOtaRestartPending = true;
              needFullRedraw = true;
            } else if (!Update.hasError()) {
              Update.abort();
              if (ghCheckMsg.startsWith("Загрузка")) ghCheckMsg = "Неполная загрузка прошивки";
            }
          } else {
            Update.abort();
            ghCheckMsg = "Недостаточно PSRAM для OTA";
          }
        } else {
          ghCheckMsg = "Ошибка Update.begin: " + String(Update.errorString());
        }
      } else {
        ghCheckMsg = (code > 0) ? ("Ошибка скачивания HTTP " + String(code)) : "Нет связи при скачивании";
      }
      http.end();
    } else {
      ghCheckMsg = "Не удалось открыть ссылку прошивки";
    }
    if (!ok) {
      ghOtaRunning = false;
      needFullRedraw = true;
    }
    vTaskDelay(pdMS_TO_TICKS(50));
    continue;
  }
}
// 1. Команды Яндекс Музыки
YmCmdType ymCmd = YM_CMD_NONE;
int ymArg = 0; bool ymSkip = false; uint32_t ymPlayed = 0; uint32_t ymGen = 0;
xSemaphoreTake(netMutex, portMAX_DELAY);
if (ymPendingCmd != YM_CMD_NONE) {
ymCmd        = ymPendingCmd;
ymArg        = ymPendingArg;
ymSkip       = ymPendingSkip;
ymPlayed     = ymPendingPlayedSec;
ymGen        = ymCmdGen;
ymPendingCmd = YM_CMD_NONE;
}
xSemaphoreGive(netMutex);
if (ymCmd != YM_CMD_NONE) {
executeYandexCommand(ymCmd, ymArg, ymSkip, ymPlayed, ymGen, localBuf);
vTaskDelay(pdMS_TO_TICKS(40));
continue;
}
// 2. Команды Облака Mail.ru
MrCmdType mrCmd = MR_CMD_NONE;
int mrArg = 0; uint32_t mrGen = 0;
xSemaphoreTake(netMutex, portMAX_DELAY);
if (mrPendingCmd != MR_CMD_NONE) {
mrCmd        = mrPendingCmd;
mrArg        = mrPendingArg;
mrGen        = mrCmdGen;
mrPendingCmd = MR_CMD_NONE;
}
xSemaphoreGive(netMutex);
if (mrCmd != MR_CMD_NONE) {
executeMailruCommand(mrCmd, mrArg, mrGen);
vTaskDelay(pdMS_TO_TICKS(40));
continue;
}
// 2.5. Команды аудиокниг «Книга в ухе» (HTTPS в фоне без зависания UI)
BookCmdType bCmd = BOOK_CMD_NONE;
String bUrl;
int bCh = -1;
uint32_t bGen = 0;
xSemaphoreTake(netMutex, portMAX_DELAY);
if (bookPendingCmd != BOOK_CMD_NONE) {
  bCmd           = bookPendingCmd;
  bUrl           = bookPendingUrl;
  bCh            = bookPendingChapter;
  bGen           = bookCmdGen;
  bookPendingCmd = BOOK_CMD_NONE;
}
xSemaphoreGive(netMutex);
if (bCmd != BOOK_CMD_NONE) {
  if (bCmd == BOOK_CMD_SEARCH) {
    std::vector<BookSearchItem> res;
    bool ok = bookSource.searchBooks(bUrl, res, 16);
    String err = ok ? "" : bookSource.getLastError();
    xSemaphoreTake(netMutex, portMAX_DELAY);
    bookSearchQuery   = bUrl;
    bookSearchErr     = err;
    bookSearchResults = std::move(res);
    bookSearchBusy    = false;
    xSemaphoreGive(netMutex);
  } else if (bCmd == BOOK_CMD_FETCH_CHAPTERS) {
    std::vector<BookChapter> chs;
    String ttl;
    bool ok = bookSource.fetchChaptersList(bUrl, chs, ttl);
    xSemaphoreTake(netMutex, portMAX_DELAY);
    if (ok) {
      bookFetchedChaptersUrl   = bUrl;
      bookFetchedChaptersTitle = ttl;
      bookFetchedChapters      = std::move(chs);
    }
    bookChaptersBusy = false;
    xSemaphoreGive(netMutex);
  } else {
    bool resume = (bCmd == BOOK_CMD_OPEN_PLAY || bCmd == BOOK_CMD_OPEN_CARD);
    bool ok = bookSource.loadBook(bUrl, resume, false);
    if (ok && bCmd == BOOK_CMD_PLAY_CHAPTER && bCh >= 0) {
      ok = bookSource.setChapter((size_t)bCh);
    }
    String err = ok ? "" : bookSource.getLastError();
    String preCovUrl = ok ? bookSource.getBookCoverUrl() : "";
    size_t preCovLen = 0;
    #if ENABLE_COVER_ART
    if (ok && preCovUrl.length() > 10 && preCovUrl != currentCoverUrl && localBuf && coverJpgBuf && ESP.getFreeHeap() >= 55000) {
      preCovLen = downloadJpgToBuffer(preCovUrl, localBuf, COVER_MAX_BYTES);
    }
    #endif
    xSemaphoreTake(netMutex, portMAX_DELAY);
    if (bGen == bookCmdGen) {
      if (preCovLen > 0 && coverJpgBuf) {
        memcpy(coverJpgBuf, localBuf, preCovLen);
        coverJpgLen     = preCovLen;
        pendingCoverUrl = preCovUrl;
        coverJpgReady   = true;
        coverReqPending = false;
      }
      bookBusy         = false;
      bookResultOk     = ok;
      bookResultAction = bCmd;
      bookResultUrl    = bUrl;
      bookResultErr    = err;
      bookResultReady  = true;
      bookStatusText   = ok ? "" : err;
    }
    xSemaphoreGive(netMutex);
    needFullRedraw = true;
  }
  vTaskDelay(pdMS_TO_TICKS(40));
  continue;
}
// 2.6. Команды Подкастов (RSS + iTunes Search в фоне без зависания UI)
PodCmdType pCmd = POD_CMD_NONE;
String pArg;
int pEp = -1;
uint32_t pGen = 0;
xSemaphoreTake(netMutex, portMAX_DELAY);
if (podPendingCmd != POD_CMD_NONE) {
  pCmd = podPendingCmd;
  pArg = podPendingArg;
  pEp  = podPendingEp;
  pGen = podCmdGen;
  podPendingCmd = POD_CMD_NONE;
}
xSemaphoreGive(netMutex);
if (pCmd != POD_CMD_NONE) {
  if (pCmd == POD_CMD_SEARCH) {
    std::vector<PodcastSearchItem> res;
    bool ok = podcastSource.searchItunes(pArg, res);
    String err = ok ? "" : podcastSource.getLastError();
    xSemaphoreTake(netMutex, portMAX_DELAY);
    podSearchResults = std::move(res);
    podSearchErr = err;
    podSearchBusy = false;
    xSemaphoreGive(netMutex);
  } else {
    bool resume = (pCmd == POD_CMD_OPEN_PLAY);
    bool ok = podcastSource.loadFeed(pArg, resume);
    if (ok && pCmd == POD_CMD_PLAY_EPISODE && pEp >= 0) {
      ok = podcastSource.setEpisode((size_t)pEp);
    }
    String err = ok ? "" : podcastSource.getLastError();
    String preCovUrl = ok ? podcastSource.getCoverUrl() : "";
    size_t preCovLen = 0;
    #if ENABLE_COVER_ART
    if (ok && localBuf && coverJpgBuf && ESP.getFreeHeap() >= 55000) {
      if (preCovUrl.length() > 10) {
        String dlUrl = preCovUrl;
        dlUrl.replace("3000x3000bb", "300x300bb");
        dlUrl.replace("1400x1400bb", "300x300bb");
        dlUrl.replace("1200x1200bb", "300x300bb");
        dlUrl.replace("600x600bb", "300x300bb");
        preCovLen = downloadJpgToBuffer(dlUrl, localBuf, COVER_MAX_BYTES);
        if (preCovLen > 0) preCovUrl = dlUrl;
      }
      // Если обложка в RSS слишком большая (>160 КБ), PNG или отсутствует — берём 300x300 JPEG из iTunes
      if (preCovLen == 0 && podcastSource.getTitle().length() >= 2) {
        std::vector<PodcastSearchItem> tmpRes;
        if (podcastSource.searchItunes(podcastSource.getTitle(), tmpRes) && !tmpRes.empty()) {
          String fbUrl = tmpRes[0].coverUrl;
          if (fbUrl.length() > 10) {
            preCovLen = downloadJpgToBuffer(fbUrl, localBuf, COVER_MAX_BYTES);
            if (preCovLen > 0) preCovUrl = fbUrl;
          }
        }
      }
    }
    #endif
    xSemaphoreTake(netMutex, portMAX_DELAY);
    if (pGen == podCmdGen) {
      if (preCovLen > 0 && coverJpgBuf) {
        memcpy(coverJpgBuf, localBuf, preCovLen);
        coverJpgLen = preCovLen;
        pendingCoverUrl = preCovUrl;
        coverJpgReady = true;
      }
      podResultAction = pCmd;
      podResultOk = ok;
      podResultErr = err;
      podResultReady = true;
      podBusy = false;
    }
    xSemaphoreGive(netMutex);
  }
  vTaskDelay(pdMS_TO_TICKS(40));
  continue;
}
// 3. Обновление погоды Open-Meteo
bool needWeather = false;
xSemaphoreTake(netMutex, portMAX_DELAY);
if (weatherReqNow || (lastWeatherMs > 0 && (millis() - lastWeatherMs >= WEATHER_REFRESH_MS))) {
needWeather   = true;
weatherReqNow = false;
}
xSemaphoreGive(netMutex);
if (needWeather) {
if (ESP.getFreeHeap() < 14000) {
// Не открываем второй TLS, если сейчас мало внутренней DRAM — отложим на 30 сек
lastWeatherMs = millis() - WEATHER_REFRESH_MS + 30000UL;
} else {
bool ok = fetchWeatherOnce();
lastWeatherMs = ok ? millis() : (millis() - WEATHER_REFRESH_MS + 60000UL);
}
vTaskDelay(pdMS_TO_TICKS(80));
continue;
}
// 4. Скачивание обложки (прямой URL, iTunes или поиск обложки аудиокниги / Старого Радио)
bool doCover = false;
bool isBookCover = false;
String directUrl, artist, track, saveDir;
bool saveIsUsb = false;
uint32_t staroeId = 0;
uint32_t gen = 0;
if (localBuf && uiState != STATE_STANDBY && !ymStreamReady && !mrStreamReady && !bookBusy && ESP.getFreeHeap() >= 14000) {
xSemaphoreTake(netMutex, portMAX_DELAY);
if (coverReqPending && millis() >= coverNotBeforeMs) {
doCover         = true;
directUrl       = coverDirectUrl;
artist          = coverReqArtist;
track           = coverReqTrack;
isBookCover     = coverReqIsBook;
saveDir         = coverSaveDir;
saveIsUsb       = coverSaveIsUsb;
staroeId        = coverReqStaroeId;
gen             = coverReqGen;
coverReqPending = false;
coverRequestInFlight = true;
}
xSemaphoreGive(netMutex);
}
if (!doCover) {
vTaskDelay(pdMS_TO_TICKS(120));
continue;
}
String artUrl = directUrl;
if (artUrl.length() == 0) {
if (staroeId > 0) {
  // 1) Сначала парсим оригинальную иллюстрацию со страницы staroeradio.ru/audio/<id>
  String fetchedTitle, fetchedCover;
  StaroeRadioSource::fetchMetaForId(staroeId, fetchedTitle, fetchedCover, staroeSource.useSuMirror);
  if (fetchedTitle.length() > 0) {
    const StaroeShelfItem* curIt = staroeSource.findById(staroeId);
    if (curIt && curIt->title.startsWith("Запись #")) {
      staroeSource.addOrUpdate(staroeId, fetchedTitle);
      if (activeMode == MODE_STAROE && staroeSource.playingArchive && staroeSource.activeArchId == staroeId) {
        trackName = fetchedTitle;
        streamRawTitle = fetchedTitle;
        needFullRedraw = true;
      }
    }
    if (track.length() == 0 || track.startsWith("Запись #")) track = fetchedTitle;
  }
  if (fetchedCover.length() > 10) {
    artUrl = fetchedCover;
  } else if (gen == coverReqGen && track.length() >= 2 && !track.startsWith("Запись #")) {
    // 2) Фоллбек: поиск обложки книги (iTunes audiobook/ebook + Google Books)
    artUrl = searchBookCoverArtworkUrl(track);
  }
} else if (isBookCover) {
artUrl = searchBookCoverArtworkUrl(track);
} else {
String query = (artist.length() > 0 && track.length() > 0)
? (artist + " " + track)
: (track.length() > 0 ? track : artist);
// 1) Сначала лёгкий HTTP Deezer (0 байт TLS — работает даже при 30 КБ DRAM на https:// станциях!)
artUrl = searchDeezerArtworkUrl(query);
if (artUrl.length() == 0 && artist.length() >= 3 && artist != "Модель для сборки" && track.length() > 0 && gen == coverReqGen) {
  artUrl = searchDeezerArtworkUrl(artist);
}
// 2) Запасной вариант: iTunes (только если хватает DRAM на TLS)
if (artUrl.length() == 0 && gen == coverReqGen && ESP.getFreeHeap() >= 55000) {
  artUrl = searchItunesArtworkUrl(query);
  if (artUrl.length() == 0 && artist.length() >= 3 && artist != "Модель для сборки" && track.length() > 0 && gen == coverReqGen) {
    artUrl = searchItunesArtworkUrl(artist);
  }
}
// 3) Для МДС: если обложка рассказа не найдена — берём футуристический / космический арт из каталога
if (artUrl.length() == 0 && activeMode == MODE_MDS && gen == coverReqGen) {
  artUrl = searchMdsFuturisticArtworkUrl(track + "|" + artist);
}
}
}
if (artUrl.length() > 0 && gen == coverReqGen) {
size_t jpgSize = downloadJpgToBuffer(artUrl, localBuf, COVER_MAX_BYTES);
// Для Старого Радио: если не скачалось с одного зеркала audiopedia — пробуем второе, затем книжный фоллбек.
if (jpgSize == 0 && staroeId > 0 && gen == coverReqGen) {
  String altUrl = "";
  if (artUrl.indexOf("server.audiopedia.su") >= 0) {
    altUrl = artUrl; altUrl.replace("server.audiopedia.su", "server.audiopedia.world");
  } else if (artUrl.indexOf("server.audiopedia.world") >= 0) {
    altUrl = artUrl; altUrl.replace("server.audiopedia.world", "server.audiopedia.su");
  }
  if (altUrl.length() > 10) {
    size_t altSz = downloadJpgToBuffer(altUrl, localBuf, COVER_MAX_BYTES);
    if (altSz > 0) { artUrl = altUrl; jpgSize = altSz; }
  }
  if (jpgSize == 0 && track.length() >= 2 && !track.startsWith("Запись #") && gen == coverReqGen) {
    String fbUrl = searchBookCoverArtworkUrl(track);
    if (fbUrl.length() > 10 && fbUrl != artUrl && gen == coverReqGen) {
      size_t fbSz = downloadJpgToBuffer(fbUrl, localBuf, COVER_MAX_BYTES);
      if (fbSz > 0) { artUrl = fbUrl; jpgSize = fbSz; }
    }
  }
}
// Если прямой URL облака недоступен, пробуем найти обложку по метаданным трека.
if (jpgSize == 0 && directUrl.length() > 0 && !isBookCover &&
    (artist.length() > 0 || track.length() > 0) && gen == coverReqGen) {
String query = (artist.length() > 0 && track.length() > 0)
? (artist + " " + track)
: (track.length() > 0 ? track : artist);
String fallbackUrl = searchItunesArtworkUrl(query);
if (fallbackUrl.length() > 0 && gen == coverReqGen) {
size_t fallbackSize = downloadJpgToBuffer(fallbackUrl, localBuf, COVER_MAX_BYTES);
if (fallbackSize > 0) {
artUrl = fallbackUrl;
jpgSize = fallbackSize;
}
}
}
if (jpgSize > 0) {
xSemaphoreTake(netMutex, portMAX_DELAY);
if (gen == coverReqGen && coverJpgBuf && jpgSize <= COVER_MAX_BYTES) {
    memcpy(coverJpgBuf, localBuf, jpgSize);
coverJpgLen     = jpgSize;
pendingCoverUrl = artUrl;
pendingCoverIsBook = isBookCover;
pendingCoverSaveDir = saveDir;
pendingCoverSaveIsUsb = saveIsUsb;
pendingCoverStaroeId = staroeId;
coverJpgReady   = true;
}
xSemaphoreGive(netMutex);
} else {
xSemaphoreTake(netMutex, portMAX_DELAY);
if (gen == coverReqGen) {
coverLastQuery = "";
coverRequestInFlight = false;
if (activeMode == MODE_RADIO) coverRestoreStationLogo = true;
}
xSemaphoreGive(netMutex);
}
} else if (artUrl.length() == 0) {
xSemaphoreTake(netMutex, portMAX_DELAY);
if (gen == coverReqGen) {
coverLastQuery = "";
coverRequestInFlight = false;
if (activeMode == MODE_RADIO) coverRestoreStationLogo = true;
}
xSemaphoreGive(netMutex);
}
mqttHa.service();
dlnaMgr.serviceDmr();
if (dlnaPendingCmd != 0) {
  uint8_t dCmd = dlnaPendingCmd;
  int sIdx = dlnaBrowseSrv;
  String oId = dlnaBrowseObj;
  dlnaPendingCmd = 0;
  dlnaBusy = true;
  if (dCmd == 1) dlnaMgr.discoverServers();
  else if (dCmd == 2) dlnaMgr.browse(sIdx, oId);
  dlnaBusy = false;
  dlnaCmdDone = true;
}
vTaskDelay(pdMS_TO_TICKS(50));
}
}
// --- Локальная обложка MP3 (ID3v2 APIC или cover.jpg на SD) ---
bool loadLocalMp3Cover(const String& mp3Path) {
#if !ENABLE_COVER_ART
return false;
#endif
if (!localMounted() || !coverJpgBuf) return false;
// Быстрый путь для USB: читаем ID3v2-заголовок прямо из уже открытого буфера usbAudioFS
// через usbAudioPeekAt() — без повторного fopen/fread через USBMSCFS.
// Поддерживает обложки до COVER_MAX_BYTES (160 КБ).
if (activeLocalUsb) {
  uint8_t hdr[10];
  if (usbAudioPeekAt(0, hdr, 10, 0) != 10) return false;
  if (hdr[0] != 'I' || hdr[1] != 'D' || hdr[2] != '3') return false;

  uint8_t ver = hdr[3];
  uint32_t tagSize = ((uint32_t)(hdr[6] & 0x7F) << 21) |
                     ((uint32_t)(hdr[7] & 0x7F) << 14) |
                     ((uint32_t)(hdr[8] & 0x7F) << 7)  |
                     ((uint32_t)(hdr[9] & 0x7F));
  uint32_t tagLimit = min(tagSize, (uint32_t)(COVER_MAX_BYTES + 16 * 1024));
  uint32_t tagEnd = 10 + tagLimit;
  uint32_t pos = 10;
  const uint32_t deadlineMs = millis() + 650UL;
  auto remWait = [&]() -> uint32_t {
    int32_t r = (int32_t)(deadlineMs - millis());
    return (r > 0) ? (uint32_t)r : 0;
  };

  if ((hdr[5] & 0x40) && pos + 4 <= tagEnd) {
    uint8_t ext[4];
    if (usbAudioPeekAt(pos, ext, 4, remWait()) == 4) {
      uint32_t extSize = (ver == 4)
        ? (((uint32_t)(ext[0] & 0x7F) << 21) | ((uint32_t)(ext[1] & 0x7F) << 14) |
           ((uint32_t)(ext[2] & 0x7F) << 7)  | (uint32_t)(ext[3] & 0x7F))
        : (((uint32_t)ext[0] << 24) | ((uint32_t)ext[1] << 16) |
           ((uint32_t)ext[2] << 8)  | (uint32_t)ext[3]);
      if (extSize >= 4 && pos + extSize <= tagEnd) pos += extSize;
    }
  }

  while (pos < tagEnd) {
    uint32_t fsize = 0;
    bool isPic = false;
    if (ver == 2) {
      if (pos + 6 > tagEnd) break;
      uint8_t fhdr[6];
      if (usbAudioPeekAt(pos, fhdr, 6, remWait()) != 6) break;
      if (fhdr[0] == 0) break;
      fsize = ((uint32_t)fhdr[3] << 16) | ((uint32_t)fhdr[4] << 8) | (uint32_t)fhdr[5];
      isPic = (memcmp(fhdr, "PIC", 3) == 0);
      pos += 6;
    } else {
      if (pos + 10 > tagEnd) break;
      uint8_t fhdr[10];
      if (usbAudioPeekAt(pos, fhdr, 10, remWait()) != 10) break;
      if (fhdr[0] == 0) break;
      fsize = (ver == 4)
        ? (((uint32_t)(fhdr[4] & 0x7F) << 21) | ((uint32_t)(fhdr[5] & 0x7F) << 14) |
           ((uint32_t)(fhdr[6] & 0x7F) << 7)  | (uint32_t)(fhdr[7] & 0x7F))
        : (((uint32_t)fhdr[4] << 24) | ((uint32_t)fhdr[5] << 16) |
           ((uint32_t)fhdr[6] << 8)  | (uint32_t)fhdr[7]);
      isPic = (memcmp(fhdr, "APIC", 4) == 0);
      pos += 10;
    }
    if (fsize == 0 || pos + fsize > tagEnd) break;
    if (isPic && fsize > 32 && fsize <= COVER_MAX_BYTES) {
      // Ждём подкачки обложки БЕЗ захвата netMutex
      if (usbAudioPeekAt(pos, nullptr, fsize, remWait()) < fsize) break;
      if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
      size_t rd = usbAudioPeekAt(pos, coverJpgBuf, fsize, 0);
      bool ok = false;
      size_t scanLimit = min(rd, (size_t)256);
      for (size_t i = 0; i + 3 < scanLimit; i++) {
        if (coverJpgBuf[i] == 0xFF && coverJpgBuf[i + 1] == 0xD8 && coverJpgBuf[i + 2] == 0xFF) {
          if (decodeJpgToCoverSprite(coverJpgBuf + i, rd - i)) {
            hasCoverArt = true;
            ok = true;
          }
          break;
        }
      }
      if (netMutex) xSemaphoreGive(netMutex);
      if (ok) return true;
      break;
    }
    pos += fsize;
  }
  // Для USB после быстрого пути (ID3-обложка не найдена) НЕ спускаемся в медленный
  // поиск cover.jpg/folder.jpg через USBMSCFS (каждый localExists/localOpen = USB-транзакция).
  return false;
}
File f = localOpen(mp3Path.c_str(), FILE_READ);
if (f) {
uint8_t hdr[10];
if (f.read(hdr, 10) == 10 && hdr[0] == 'I' && hdr[1] == 'D' && hdr[2] == '3') {
uint8_t ver = hdr[3];
uint32_t tagSize = ((uint32_t)(hdr[6] & 0x7F) << 21) |
((uint32_t)(hdr[7] & 0x7F) << 14) |
((uint32_t)(hdr[8] & 0x7F) << 7)  |
((uint32_t)(hdr[9] & 0x7F));
if (tagSize > 512 * 1024) tagSize = 512 * 1024;
if (hdr[5] & 0x40) {
uint8_t ext[4];
if (f.read(ext, 4) == 4) {
uint32_t extSize = (ver == 4)
? (((uint32_t)(ext[0] & 0x7F) << 21) | ((uint32_t)(ext[1] & 0x7F) << 14) |
((uint32_t)(ext[2] & 0x7F) << 7)  | (uint32_t)(ext[3] & 0x7F))
: (((uint32_t)ext[0] << 24) | ((uint32_t)ext[1] << 16) | ((uint32_t)ext[2] << 8) | ext[3]);
if (extSize > 4 && extSize < tagSize) f.seek(f.position() + extSize - 4);
}
}
uint32_t tagEnd = 10 + tagSize;
if (ver == 2) {
while (f.position() + 6 <= tagEnd && f.available()) {
uint8_t fhdr[6];
if (f.read(fhdr, 6) != 6) break;
if (fhdr[0] == 0) break;
uint32_t fsize = ((uint32_t)fhdr[3] << 16) |
                 ((uint32_t)fhdr[4] << 8) |
                 (uint32_t)fhdr[5];
if (fsize == 0 || f.position() + fsize > tagEnd) break;
if (memcmp(fhdr, "PIC", 3) == 0 && fsize > 32 && fsize <= COVER_MAX_BYTES) {
bool ok = false;
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
size_t rd = f.read(coverJpgBuf, fsize);
f.close();
size_t scanLimit = min(rd, (size_t)256);
for (size_t i = 0; i + 3 < scanLimit; i++) {
if (coverJpgBuf[i] == 0xFF && coverJpgBuf[i + 1] == 0xD8 && coverJpgBuf[i + 2] == 0xFF) {
if (decodeJpgToCoverSprite(coverJpgBuf + i, rd - i)) {
hasCoverArt = true;
ok = true;
}
break;
}
}
if (netMutex) xSemaphoreGive(netMutex);
if (ok) return true;
break;
} else {
f.seek(f.position() + fsize);
}
}
} else {
while (f.position() + 10 <= tagEnd && f.available()) {
uint8_t fhdr[10];
if (f.read(fhdr, 10) != 10) break;
if (fhdr[0] == 0) break;
uint32_t fsize = (ver == 4)
? (((uint32_t)(fhdr[4] & 0x7F) << 21) | ((uint32_t)(fhdr[5] & 0x7F) << 14) |
((uint32_t)(fhdr[6] & 0x7F) << 7)  | (uint32_t)(fhdr[7] & 0x7F))
: (((uint32_t)fhdr[4] << 24) | ((uint32_t)fhdr[5] << 16) | ((uint32_t)fhdr[6] << 8) | fhdr[7]);
if (fsize == 0 || f.position() + fsize > tagEnd) break;
if (memcmp(fhdr, "APIC", 4) == 0 && fsize > 32 && fsize <= COVER_MAX_BYTES) {
bool ok = false;
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
size_t rd = f.read(coverJpgBuf, fsize);
f.close();
size_t scanLimit = min(rd, (size_t)256);
for (size_t i = 0; i + 3 < scanLimit; i++) {
if (coverJpgBuf[i] == 0xFF && coverJpgBuf[i + 1] == 0xD8 && coverJpgBuf[i + 2] == 0xFF) {
if (decodeJpgToCoverSprite(coverJpgBuf + i, rd - i)) {
hasCoverArt = true;
ok = true;
}
break;
}
}
if (netMutex) xSemaphoreGive(netMutex);
if (ok) return true;
break;
} else {
f.seek(f.position() + fsize);
}
}
}
}
if (f) f.close();
}
int slash = mp3Path.lastIndexOf('/');
String dir = (slash > 0) ? mp3Path.substring(0, slash) : "";
static String cachedCoverDir = "";
static String cachedCoverFile = "";
static bool   cachedCoverIsUsb = false;
static bool   cachedCoverNone = false;
static unsigned long cachedCoverRetryMs = 0;
String dirKey = (dir.length() > 0) ? dir : "/";
if (cachedCoverIsUsb == activeLocalUsb && cachedCoverDir == dirKey) {
  if (cachedCoverNone) {
    if ((long)(millis() - cachedCoverRetryMs) < 0) return false;
  }
  if (cachedCoverFile.length() > 0 && localExists(cachedCoverFile.c_str())) {
    File cf = localOpen(cachedCoverFile.c_str(), FILE_READ);
    if (cf && cf.size() > 128 && cf.size() <= COVER_MAX_BYTES) {
      bool ok = false;
      if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
      size_t sz = cf.read(coverJpgBuf, cf.size());
      cf.close();
      if (decodeJpgToCoverSprite(coverJpgBuf, sz)) {
        hasCoverArt = true;
        ok = true;
      }
      if (netMutex) xSemaphoreGive(netMutex);
      if (ok) return true;
    } else if (cf) {
      cf.close();
    }
  }
}
cachedCoverIsUsb = activeLocalUsb;
cachedCoverDir = dirKey;
cachedCoverFile = "";
cachedCoverNone = true;
cachedCoverRetryMs = millis() + 60000UL;
static const char* coverNames[] = {
  "/cover.jpg", "/folder.jpg", "/Cover.jpg", "/Folder.jpg",
  "/cover.jpeg", "/folder.jpeg", "/Cover.jpeg", "/Folder.jpeg",
  "/album.jpg", "/Album.jpg", "/artwork.jpg", "/Artwork.jpg"
};
if (activeLocalUsb) {
  static const char* usbCoverNames[] = { "/cover.jpg", "/folder.jpg", "/Cover.jpg", "/Folder.jpg" };
  for (const char* cname : usbCoverNames) {
    String cpath = (dir.length() > 1) ? (dir + cname) : cname;
    if (!localExists(cpath.c_str())) continue;
    File cf = localOpen(cpath.c_str(), FILE_READ);
    if (cf && cf.size() > 128 && cf.size() <= COVER_MAX_BYTES) {
      bool ok = false;
      if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
      size_t sz = cf.read(coverJpgBuf, cf.size());
      cf.close();
      if (decodeJpgToCoverSprite(coverJpgBuf, sz)) {
        hasCoverArt = true;
        ok = true;
      }
      if (netMutex) xSemaphoreGive(netMutex);
      if (ok) { cachedCoverFile = cpath; cachedCoverNone = false; return true; }
    } else if (cf) {
      cf.close();
    }
  }
  return false;
}
String dirsToCheck[3];
dirsToCheck[0] = dir;
dirsToCheck[1] = (dir.length() > 1) ? sdParentPath(dir) : "";
dirsToCheck[2] = "/";
for (const String& coverDir : dirsToCheck) {
  for (const char* cname : coverNames) {
    String cpath = (coverDir.length() > 1) ? (coverDir + cname) : cname;
    if (!localExists(cpath.c_str())) continue;
    File cf = localOpen(cpath.c_str(), FILE_READ);
    if (cf && cf.size() > 128 && cf.size() <= COVER_MAX_BYTES) {
      bool ok = false;
      if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
      size_t sz = cf.read(coverJpgBuf, cf.size());
      cf.close();
      if (decodeJpgToCoverSprite(coverJpgBuf, sz)) {
        hasCoverArt = true;
        ok = true;
      }
      if (netMutex) xSemaphoreGive(netMutex);
      if (ok) { cachedCoverFile = cpath; cachedCoverNone = false; return true; }
    } else if (cf) {
      cf.close();
    }
  }
}
return false;
}
// --- Общий файловый backend для microSD и USB ---
FS& localFS() {
return activeLocalUsb ? (FS&)USBMSCFS : (FS&)SD;
}
File localOpen(const String& path, const char* mode = FILE_READ) {
return localFS().open(path.c_str(), mode);
}
bool localExists(const String& path) {
return localFS().exists(path.c_str());
}
bool localMounted() {
return activeLocalUsb ? usbMounted : sdMounted;
}
String localStorageName() {
return activeLocalUsb ? "USB" : "microSD";
}
std::vector<Mp3Track>& localFavs() {
return activeLocalUsb ? usbFavs : sdFavs;
}
String localFavFile() {
return activeLocalUsb ? "/usb_favs.txt" : "/sd_favs.txt";
}
// --- Работа с microSD ---
bool isAudioFilename(const String& name) {
const char* s = name.c_str();
if (!s || s[0] == '.') return false;
const char* dot = strrchr(s, '.');
if (!dot || dot == s) return false;
return strcasecmp(dot, ".mp3") == 0 || strcasecmp(dot, ".wav") == 0 ||
       strcasecmp(dot, ".flac") == 0 || strcasecmp(dot, ".aac") == 0 ||
       strcasecmp(dot, ".ogg") == 0 || strcasecmp(dot, ".m4a") == 0 ||
       strcasecmp(dot, ".m4b") == 0;
}
String stripExtension(const String& filename) {
int dot = filename.lastIndexOf('.');
return (dot > 0) ? filename.substring(0, dot) : filename;
}
String sdPathTitle(const String& path) {
if (path.length() == 0 || path == "/") return localStorageName();
int sl = path.lastIndexOf('/');
if (sl >= 0 && sl + 1 < (int)path.length()) return path.substring(sl + 1);
return path;
}
String sdParentPath(const String& path) {
if (path.length() <= 1 || path == "/") return "";
int sl = path.lastIndexOf('/');
if (sl <= 0) return "/";
return path.substring(0, sl);
}
String sdPathAtDepth(int targetDepth) {
if (targetDepth <= 0 || sdBrowsePath == "/") return "/";
String rel = sdBrowsePath.startsWith("/") ? sdBrowsePath.substring(1) : sdBrowsePath;
int slashCount = 0;
for (int i = 0; i < (int)rel.length(); i++) {
if (rel[i] == '/') {
slashCount++;
if (slashCount == targetDepth) return "/" + rel.substring(0, i);
}
}
return sdBrowsePath;
}
String sdExtractTrackFolder(const String& fullPath) {
int lastSl = fullPath.lastIndexOf('/');
if (lastSl <= 0) return localStorageName();
String dir = fullPath.substring(0, lastSl);
return sdPathTitle(dir);
}
bool sdIsAtRoot() {
return (sdBrowsePath.length() == 0 || sdBrowsePath == "/");
}
bool sdIsViewingPlayDir() {
if (sdBrowseIsFavs) return (!sdPlayIsMix && sdPlayPath == "__favs__");
return (!sdPlayIsMix && sdPlayPath.length() > 0 && sdBrowsePath == sdPlayPath);
}
int sdMenuHasMediaSwitch() {
return (!sdBrowseIsFavs && sdIsAtRoot()) ? 1 : 0;
}
int sdMenuHasShuffle() {
if (sdBrowseIsFavs) return localFavs().empty() ? 0 : 1;
return (localMounted() && (!sdBrowseFolders.empty() || !sdBrowseTracks.empty())) ? 1 : 0;
}
int sdMenuHasFavFolder() {
return (localMounted() && sdIsAtRoot() && !sdBrowseIsFavs) ? 1 : 0;
}
int sdMenuTotalItems() {
if (!localMounted()) return sdMenuHasMediaSwitch();
if (sdBrowseIsFavs) {
return 1 + (localFavs().empty() ? 0 : 1) + (int)localFavs().size();
}
int hasSw   = sdMenuHasMediaSwitch();
int hasUp   = sdIsAtRoot() ? 0 : 1;
int hasShuf = sdMenuHasShuffle();
int hasFav  = sdMenuHasFavFolder();
return hasSw + hasUp + hasShuf + hasFav + (int)sdBrowseFolders.size() + (int)sdBrowseTracks.size();
}
struct UsbDirCacheEntry {
  String path;
  std::vector<SdFolderItem> folders;
  std::vector<Mp3Track> tracks;
  uint32_t lastUseMs = 0;
};
static std::vector<UsbDirCacheEntry> usbDirCache;
void clearUsbDirCache() {
  usbDirCache.clear();
}
bool openSdDirectory(const String& dirPath) {
if (!localMounted()) return false;
String target = (dirPath.length() > 0) ? dirPath : "/";
if (activeLocalUsb) {
  for (auto& ce : usbDirCache) {
    if (ce.path == target) {
      ce.lastUseMs = millis();
      sdBrowsePath    = target;
      sdBrowseFolders = ce.folders;
      sdBrowseTracks  = ce.tracks;
      sdBrowseVer++;
      return true;
    }
  }
}
const size_t folderLimit = activeLocalUsb ? 100UL : (size_t)SD_MAX_FOLDERS;
const size_t trackLimit = activeLocalUsb ? 600UL : (size_t)SD_MAX_TRACKS;
std::vector<SdFolderItem> newFolders;
std::vector<Mp3Track>     newTracks;
newFolders.reserve(32);
newTracks.reserve(128);
if (activeLocalUsb) {
  g_usbScanActive = true;
  String vfsPath = (target == "/") ? String(USB_MOUNT_PATH) : (String(USB_MOUNT_PATH) + target);
  usbAudioIoLock();
  DIR* dir = opendir(vfsPath.c_str());
  if (!dir) { usbAudioIoUnlock(); g_usbScanActive = false; return false; }
  struct dirent* ent;
  uint16_t iter = 0;
  while ((ent = readdir(dir)) != nullptr) {
    if (newFolders.size() >= folderLimit && newTracks.size() >= trackLimit) break;
    const char* dname = ent->d_name;
    if (!dname || dname[0] == '\0' || dname[0] == '.') continue;
    String baseName(dname);
    bool isDir = (ent->d_type == DT_DIR);
    if (ent->d_type == DT_UNKNOWN) {
      struct stat st;
      String fullVfs = (vfsPath == "/") ? ("/" + baseName) : (vfsPath + "/" + baseName);
      if (stat(fullVfs.c_str(), &st) == 0) isDir = S_ISDIR(st.st_mode);
    }
    if (isDir) {
      if (!baseName.equalsIgnoreCase("System Volume Information") &&
          newFolders.size() < folderLimit) {
        String subPath = (target == "/") ? ("/" + baseName) : (target + "/" + baseName);
        newFolders.push_back({baseName, subPath});
      }
    } else if (isAudioFilename(baseName) &&
               !baseName.equalsIgnoreCase("xp_boot.mp3") &&
               !baseName.equalsIgnoreCase("xp_boot.wav") &&
               newTracks.size() < trackLimit) {
      String fullPath = (target == "/") ? ("/" + baseName) : (target + "/" + baseName);
      newTracks.push_back({fullPath, stripExtension(baseName)});
    }
    if ((++iter & 15) == 0) {
      usbAudioIoUnlock();
      if (activeMode == MODE_MP3 && activeLocalUsb && audio.isRunning()) audio.loop();
      yield();
      usbAudioIoLock();
    }
  }
  closedir(dir);
  usbAudioIoUnlock();
  g_usbScanActive = false;
} else {
  File root = localOpen(target.c_str());
  if (!root || !root.isDirectory()) {
    if (root) root.close();
    return false;
  }
  File entry = root.openNextFile();
  while (entry) {
    String name = String(entry.name());
    int lastSlash = name.lastIndexOf('/');
    String baseName = (lastSlash >= 0) ? name.substring(lastSlash + 1) : name;
    if (entry.isDirectory()) {
      if (!baseName.startsWith(".") &&
          !baseName.equalsIgnoreCase("System Volume Information") &&
          newFolders.size() < folderLimit) {
        String subPath = (target == "/") ? ("/" + baseName) : (target + "/" + baseName);
        newFolders.push_back({baseName, subPath});
      }
    } else if (isAudioFilename(baseName) &&
               !baseName.equalsIgnoreCase("xp_boot.mp3") &&
               !baseName.equalsIgnoreCase("xp_boot.wav") &&
               newTracks.size() < trackLimit) {
      String fullPath = (target == "/") ? ("/" + baseName) : (target + "/" + baseName);
      newTracks.push_back({fullPath, stripExtension(baseName)});
    }
    entry.close();
    entry = root.openNextFile();
    yield();
  }
  root.close();
}
std::sort(newFolders.begin(), newFolders.end(), [](const SdFolderItem& a, const SdFolderItem& b) {
return a.name < b.name;
});
std::sort(newTracks.begin(), newTracks.end(), [](const Mp3Track& a, const Mp3Track& b) {
return a.displayName < b.displayName;
});
sdBrowsePath    = target;
sdBrowseFolders = std::move(newFolders);
sdBrowseTracks  = std::move(newTracks);
sdBrowseVer++;
if (activeLocalUsb) {
  if (usbDirCache.size() >= 16) {
    size_t oldest = 0;
    for (size_t i = 1; i < usbDirCache.size(); i++) {
      if (usbDirCache[i].lastUseMs < usbDirCache[oldest].lastUseMs) oldest = i;
    }
    usbDirCache.erase(usbDirCache.begin() + oldest);
  }
  usbDirCache.push_back({target, sdBrowseFolders, sdBrowseTracks, millis()});
}
Serial.printf("[SD] Открыта \"%s\": папок=%u, треков=%u\n",
sdBrowsePath.c_str(), (unsigned)sdBrowseFolders.size(), (unsigned)sdBrowseTracks.size());
return true;
}
void collectSdRecursive(const String& dirPath, int depth, std::vector<Mp3Track>& outTracks, bool& hadSubfolders) {
if (depth > SD_MAX_SCAN_DEPTH || outTracks.size() >= SD_MAX_TRACKS) return;
std::vector<String> subDirs;
if (activeLocalUsb) {
  g_usbScanActive = true;
  String vfsPath = (dirPath == "/") ? String(USB_MOUNT_PATH) : (String(USB_MOUNT_PATH) + dirPath);
  usbAudioIoLock();
  DIR* dir = opendir(vfsPath.c_str());
  if (!dir) { usbAudioIoUnlock(); g_usbScanActive = false; return; }
  struct dirent* ent;
  uint16_t iter = 0;
  while ((ent = readdir(dir)) != nullptr && outTracks.size() < SD_MAX_TRACKS) {
    const char* dname = ent->d_name;
    if (!dname || dname[0] == '\0') continue;
    if (strcmp(dname, ".") == 0 || strcmp(dname, "..") == 0) continue;
    String baseName(dname);
    bool isDir = (ent->d_type == DT_DIR);
    if (ent->d_type == DT_UNKNOWN) {
      struct stat st;
      String fullVfs = (vfsPath == "/") ? ("/" + baseName) : (vfsPath + "/" + baseName);
      if (stat(fullVfs.c_str(), &st) == 0) isDir = S_ISDIR(st.st_mode);
    }
    if (isDir) {
      if (!baseName.startsWith(".") && !baseName.equalsIgnoreCase("System Volume Information")) {
        hadSubfolders = true;
        if (depth < SD_MAX_SCAN_DEPTH && subDirs.size() < SD_MAX_FOLDERS) {
          String subPath = (dirPath == "/") ? ("/" + baseName) : (dirPath + "/" + baseName);
          subDirs.push_back(subPath);
        }
      }
    } else if (isAudioFilename(baseName) &&
               !baseName.equalsIgnoreCase("xp_boot.mp3") &&
               !baseName.equalsIgnoreCase("xp_boot.wav")) {
      String fullPath = (dirPath == "/") ? ("/" + baseName) : (dirPath + "/" + baseName);
      outTracks.push_back({fullPath, stripExtension(baseName)});
    }
    if ((++iter & 15) == 0) {
      usbAudioIoUnlock();
      yield();
      usbAudioIoLock();
    }
  }
  closedir(dir);
  usbAudioIoUnlock();
  g_usbScanActive = false;
} else {
  File root = localOpen(dirPath.c_str());
  if (!root || !root.isDirectory()) {
    if (root) root.close();
    return;
  }
  File entry = root.openNextFile();
  while (entry && outTracks.size() < SD_MAX_TRACKS) {
    String name = String(entry.name());
    int lastSlash = name.lastIndexOf('/');
    String baseName = (lastSlash >= 0) ? name.substring(lastSlash + 1) : name;
    if (entry.isDirectory()) {
      if (!baseName.startsWith(".") && !baseName.equalsIgnoreCase("System Volume Information")) {
        hadSubfolders = true;
        if (depth < SD_MAX_SCAN_DEPTH && subDirs.size() < SD_MAX_FOLDERS) {
          String subPath = (dirPath == "/") ? ("/" + baseName) : (dirPath + "/" + baseName);
          subDirs.push_back(subPath);
        }
      }
    } else if (isAudioFilename(baseName) &&
               !baseName.equalsIgnoreCase("xp_boot.mp3") &&
               !baseName.equalsIgnoreCase("xp_boot.wav")) {
      String fullPath = (dirPath == "/") ? ("/" + baseName) : (dirPath + "/" + baseName);
      outTracks.push_back({fullPath, stripExtension(baseName)});
    }
    entry.close();
    entry = root.openNextFile();
    yield();
  }
  if (entry) entry.close(); // FIX: закрываем "хвост", если цикл прерван по лимиту треков (утечка дескриптора)
  root.close();
}
for (const String& sub : subDirs) {
if (outTracks.size() >= SD_MAX_TRACKS) break;
collectSdRecursive(sub, depth + 1, outTracks, hadSubfolders);
}
}
void shuffleMp3Tracks(std::vector<Mp3Track>& vec) {
if (vec.size() < 2) return;
for (size_t i = vec.size() - 1; i > 0; i--) {
size_t j = (size_t)(esp_random() % (uint32_t)(i + 1));
if (i != j) std::swap(vec[i], vec[j]);
}
}
bool mountAndScanSD() {
activeLocalUsb   = false; // FIX: сканирование SD всегда через SD-бэкенд (ранее мог читать USB-ФС)
browseIsUsb      = false;
mp3Tracks.clear();
sdBrowseFolders.clear();
sdBrowseTracks.clear();
sdBrowsePath     = "/";
sdPlayPath       = "";
sdPlayTitle      = "";
sdPlayIsMix      = false;
sdCurTrackFolder = "";
sdBrowseIsFavs   = false;
sdShuffle        = false;
currentMp3       = 0;
SD.end();
bool sdOk = false;
if (pinCfg.sdCs >= 0 && pinCfg.sdSck >= 0 && pinCfg.sdMosi >= 0 && pinCfg.sdMiso >= 0) {
  if (pinCfg.sdShared) {
    if (pinCfg.tftCs >= 0) { pinMode(pinCfg.tftCs, OUTPUT); digitalWrite(pinCfg.tftCs, HIGH); }
    pinMode(pinCfg.sdCs, OUTPUT); digitalWrite(pinCfg.sdCs, HIGH);
    SPI.begin(pinCfg.sdSck, pinCfg.sdMiso, pinCfg.sdMosi, pinCfg.sdCs);
    sdOk = SD.begin(pinCfg.sdCs, SPI, SD_SPI_FREQ);
  } else {
    sdSPI.end();
    sdSPI.begin(pinCfg.sdSck, pinCfg.sdMiso, pinCfg.sdMosi, pinCfg.sdCs);
    sdOk = SD.begin(pinCfg.sdCs, sdSPI, SD_SPI_FREQ);
  }
}
if (!sdOk) {
sdMounted = false;
sdBrowseVer++;
Serial.println("[SD] Карта не обнаружена");
return false;
}
sdMounted = true;
openSdDirectory("/");
if (!sdBrowseTracks.empty()) {
mp3Tracks   = sdBrowseTracks;
sdPlayPath  = "/";
sdPlayTitle = "microSD";
sdPlayIsMix = false;
currentMp3  = 0;
}
Serial.printf("[SD] Смонтировано! Корень: папок=%u, треков=%u\n",
(unsigned)sdBrowseFolders.size(), (unsigned)sdBrowseTracks.size());
return true;
}
bool ensureUSBFilesystemMounted() {
if (!USBHostMSC.mounted()) {
usbMounted=false;
usbMountAttempted=false;
usbMountLastAttemptMs=0;
return false;
}
if (usbMounted) return true;
const uint32_t now=millis();
if (usbMountAttempted && (uint32_t)(now-usbMountLastAttemptMs) < 1500UL) return false;
usbMountAttempted=true;
usbMountLastAttemptMs=now;
if (!USBMSCFS.begin(USB_MOUNT_PATH, 10, false)) {
usbMounted=false;
Serial.println("[USB] USBMSCFS.begin() failed");
return false;
}
usbMounted=true;
return true;
}
bool mountAndScanUSB() {
clearUsbDirCache();
activeLocalUsb=true;
browseIsUsb=true;
mp3Tracks.clear(); sdBrowseFolders.clear(); sdBrowseTracks.clear();
sdBrowsePath="/"; sdPlayPath=""; sdPlayTitle=""; sdPlayIsMix=false; sdCurTrackFolder="";
sdBrowseIsFavs=false; sdShuffle=false; currentMp3=0;
if (!ensureUSBFilesystemMounted()) { sdBrowseVer++; return false; }
openSdDirectory("/");
if (!sdBrowseTracks.empty()) {
mp3Tracks=sdBrowseTracks; sdPlayPath="/"; sdPlayTitle="USB"; sdPlayIsMix=false; currentMp3=0;
}
Serial.printf("[USB] Флешка смонтирована: папок=%u, треков=%u\n",(unsigned)sdBrowseFolders.size(),(unsigned)sdBrowseTracks.size());
return true;
}
void serviceUsbHost() {
if (!USBHost.tuhBackgroundActive()) {
  USBHost.task();
}
static uint32_t lastUsbServiceMs = 0;
const uint32_t now = millis();
if ((uint32_t)(now - lastUsbServiceMs) < 100UL) return;
lastUsbServiceMs = now;
if (USBHostMSC.mounted()) {
const bool wasMounted=usbMounted;
if (ensureUSBFilesystemMounted() && !wasMounted) {
// FIX: "тихое" монтирование ФС. Полное сканирование (с захватом общего
// файлового браузера и очереди) — только если пользователь уже в режиме USB.
// Ранее вставка флешки во время прослушивания SD ломала SD-очередь.
Serial.println("[USB] Флешка подключена");
if (activeMode == MODE_MP3 && activeLocalUsb) {
  mountAndScanUSB();
  if (startupLocalRestorePending) {
    if (!restoreLastLocalPlayback()) { startupLocalRestorePending = false; localModeStartPending = true; enterMp3Mode(); }
  } else if (localModeStartPending) { localModeStartPending = false; enterMp3Mode(); }
}
needFullRedraw = true;
}
} else {
if (usbMounted) {
clearUsbDirCache();
USBMSCFS.end();
usbMounted = false;
usbMountAttempted = false;
usbMountLastAttemptMs=0;
if (activeMode == MODE_MP3 && activeLocalUsb) {
audio.stopSong();
audioPaused      = false;
mp3EofPending    = false;
mp3Tracks.clear();
sdBrowseFolders.clear();
sdBrowseTracks.clear();
sdBrowsePath     = "/";
sdPlayPath       = "";
sdPlayTitle      = "";
sdPlayIsMix      = false;
sdCurTrackFolder = "";
currentMp3       = 0;
trackName        = "";
trackArtist      = "";
streamRawTitle   = "";
sdBrowseVer++;
needFullRedraw = true;
}
}
}
}
// --- Разбор "Исполнитель - Трек" ---
void splitArtistAndTrack(const String& raw, String& outArtist, String& outTrack) {
String cleanRaw = cleanSearchTerm(raw);
int dotExt = cleanRaw.lastIndexOf('.');
if (dotExt > 0) {
String ext = cleanRaw.substring(dotExt + 1);
ext.toLowerCase();
if (ext == "mp3" || ext == "flac" || ext == "wav" || ext == "aac" ||
    ext == "ogg" || ext == "m4a") cleanRaw = cleanRaw.substring(0, dotExt);
}
while (cleanRaw.length() >= 3) {
int pos = 0;
while (pos < (int)cleanRaw.length() && pos < 4 && isDigit(cleanRaw[pos])) pos++;
if (pos == 0) break;
if (pos < (int)cleanRaw.length() &&
    (cleanRaw[pos] == '.' || cleanRaw[pos] == '-' || cleanRaw[pos] == '_' || cleanRaw[pos] == ' ')) pos++;
if (pos > 0 && pos < (int)cleanRaw.length()) {
cleanRaw = cleanRaw.substring(pos);
cleanRaw.trim();
break;
}
break;
}
static const char* separators[] = { " - ", " \xE2\x80\x93 ", " \xE2\x80\x94 " };
for (const char* sepStr : separators) {
int sep = cleanRaw.indexOf(sepStr);
if (sep > 0) {
outArtist = cleanRaw.substring(0, sep);
outTrack  = cleanRaw.substring(sep + strlen(sepStr));
outArtist.trim();
outTrack.trim();
return;
}
}
outArtist = "";
outTrack  = cleanRaw;
}
void parseStreamTitle(const String& raw) {
streamRawTitle = raw;
marqueeOffset = 0;
marqueeDir = 1;
marqueePauseUntil = millis() + 1800;
splitArtistAndTrack(raw, trackArtist, trackName);
requestCoverArt(trackArtist, trackName);
}
String formatStreamInfoLine() {
String codec = streamCodec;
const char* cn = audio.getCodecname();
if (cn && cn[0] != '\0' && strcmp(cn, "unknown") != 0) codec = String(cn);
codec.toUpperCase();
uint32_t br = streamBitrateKbps;
uint32_t liveBr = audio.getBitRate();
if (liveBr >= 1000) br = liveBr / 1000;
else if (liveBr > 0 && br == 0) br = liveBr;
uint32_t sr = audio.getSampleRate();
if (sr == 0) sr = streamSampleRate;
String line = "";
if (codec.length() > 0 && codec != "UNKNOWN") line += codec;
if (br > 0) {
if (line.length() > 0) line += " | ";
line += String(br) + " kbps";
}
if (sr > 0) {
if (line.length() > 0) line += " | ";
line += String(sr);
}
if (line.length() == 0) {
if (activeMode == MODE_MP3) line = "SD MP3";
else if (activeMode == MODE_YANDEX) line = ymBusy ? "Загрузка..." : "Яндекс Музыка";
else if (activeMode == MODE_MAILRU) line = mrBusy ? "Загрузка..." : "Облако Mail.ru";
else line = "Подключение...";
}
return line;
}
void drawConfiguredPlayerSkin(const char* hmBuf) {
PlayerState state = {};
state.skinId = activeSourceSkin();
state.isPlaylistMode = false;
state.isPlaying = !audioPaused && uiState != STATE_STANDBY && audio.isRunning();
state.isFavorite = isCurrentItemFav();
state.title = trackName.length() > 0 ? trackName : streamStationName;
state.artist = trackArtist;
if ((activeMode == MODE_MP3) && !localMounted()) {
  state.title = activeLocalUsb ? "USB не подключён" : "microSD не найдена";
  state.artist = "";
  state.isPlaying = false;
}
state.stationName = streamStationName;
state.album = trackAlbum;
state.codecInfo = formatStreamInfoLine();
state.bitrateKbps = streamBitrateKbps;
state.sampleRateHz = streamSampleRate;
state.elapsedSec = (int)audio.getAudioCurrentTime();
state.durationSec = activeMode == MODE_RADIO
  ? 0
  : (int)audio.getAudioFileDuration();
state.volume = (volume * 100 + 10) / 21;
state.wifiRssi = (WiFi.status() == WL_CONNECTED) ? WiFi.RSSI() : 0;
state.timeStr = hmBuf ? hmBuf : "--:--";
state.tempC = weatherTempC;
state.weatherValid = weatherValid;
state.weatherCode = weatherCode;
for (int i = 0; i < 15; ++i) {
  float level = powf(constrain(screensaverSpectrumSmooth[i], 0.0f, 1.0f), 0.72f);
  float peak = powf(constrain(screensaverSpectrumPeak[i], 0.0f, 1.0f), 0.72f);
  state.spectrum[i] = (uint8_t)roundf(level * 100.0f);
  state.spectrumPeaks[i] = (uint8_t)roundf(peak * 100.0f);
}
state.spectrum[15] = state.spectrum[14];
state.spectrumPeaks[15] = state.spectrumPeaks[14];
const bool vuMeterFresh = volume > 0 && !audioPaused &&
  vuLastEventMs > 0 && (millis() - vuLastEventMs < 350UL);
state.vuLeft = vuMeterFresh
  ? (int)roundf(constrain(vuSmoothL, 0.0f, 1.0f) * 100.0f)
  : 0;
state.vuRight = vuMeterFresh
  ? (int)roundf(constrain(vuSmoothR, 0.0f, 1.0f) * 100.0f)
  : 0;
{
  LGFX_Sprite* covSpr = activeCoverSpritePtr();
  state.cover565 = covSpr ? static_cast<const uint16_t*>(covSpr->getBuffer()) : nullptr;
  state.coverW = covSpr ? covSpr->width() : 0;
  state.coverH = covSpr ? covSpr->height() : 0;
}
state.playlistItems = nullptr;
state.playlistDurations = nullptr;
state.playlistCount = 0;
state.playingIndex = -1;
state.selectedIndex = 0;
state.stationNames = nullptr;
state.stationCount = 0;
state.activeStationIndex = 0;

if (activeMode == MODE_RADIO) {
  state.trackIndex = currentStation + 1;
  state.totalTracks = (int)stations.size();
  // Передаём окно из 7 станций вокруг текущей в радио-скин (без лимита в 64 станции).
  // Кэшируем 7 строк: перезаполняем только если сменилось окно или имена станций.
  const int WINDOW = 7;
  const int totalSt = (int)stations.size();
  int activeIdx = constrain(currentStation, 0, max(0, totalSt - 1));
  int winStart = 0;
  if (totalSt > WINDOW) {
    winStart = (activeIdx / WINDOW) * WINDOW;
    if (winStart + WINDOW > totalSt) winStart = totalSt - WINDOW;
  }
  int winCount = (totalSt > 0) ? min(WINDOW, totalSt - winStart) : 0;
  bool namesChanged = (radioSkinStationCount != winCount);
  if (!namesChanged) {
    for (int i = 0; i < winCount; ++i) {
      if (radioSkinStationNames[i] != stations[winStart + i].name) { namesChanged = true; break; }
    }
  }
  if (namesChanged) {
    radioSkinStationCount = winCount;
    for (int i = 0; i < winCount; ++i) {
      radioSkinStationNames[i] = stations[winStart + i].name;
    }
  }
  state.stationNames = radioSkinStationNames;
  state.stationCount = radioSkinStationCount;
  state.activeStationIndex = (winCount > 0) ? (activeIdx - winStart) : 0;
} else if (activeMode == MODE_YANDEX) {
  if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
  state.trackIndex = ymTrackIdx + 1;
  state.totalTracks = (int)ym.queue.size();
  if (state.title.length() == 0 && ymTrackIdx >= 0 && ymTrackIdx < (int)ym.queue.size()) {
    state.title = ym.queue[ymTrackIdx].title;
    state.artist = ym.queue[ymTrackIdx].artist;
  }
  if (netMutex) xSemaphoreGive(netMutex);
} else if (activeMode == MODE_MAILRU) {
  if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
  state.trackIndex = mrTrackIdx + 1;
  state.totalTracks = (int)mr.playCount();
  if (netMutex) xSemaphoreGive(netMutex);
} else if (activeMode == MODE_MP3) {
  state.stationName = activeLocalUsb ? "Музыка (USB)" : "Музыка (SD)";
  state.trackIndex = currentMp3 + 1;
  state.totalTracks = (int)mp3Tracks.size();
} else if (activeMode == MODE_STAROE) {
  if (staroeSource.playingArchive) {
    const StaroeShelfItem* it = staroeSource.findById(staroeSource.activeArchId);
    state.stationName = "АРХИВ #" + String(staroeSource.activeArchId);
    state.title = it ? it->title : ("Запись #" + String(staroeSource.activeArchId));
    state.artist = "Старое Радио · Архив";
    state.trackIndex = max(1, staroeSource.findIndexById(staroeSource.activeArchId) + 1);
    state.totalTracks = max(1, (int)staroeSource.shelf.size());
  } else {
    state.stationName = StaroeRadioSource::liveName(staroeSource.liveIndex);
    if (state.title.length() == 0) state.title = state.stationName;
    if (state.artist.length() == 0) state.artist = "Старое Радио · Прямой эфир";
    state.stationCount = StaroeRadioSource::kLiveCount;
    state.activeStationIndex = staroeSource.liveIndex;
  }
} else if (activeMode == MODE_TORRENT) {
  state.stationName = torrSource.activeTitle.length() > 0 ? torrSource.activeTitle : "ТОРРЕНТ (TorrServer)";
  if (torrDlActive) {
    state.title = torrDlMsg;
    state.artist = String(torrDlPct) + "% · Загрузка на microSD";
  } else if (torrSource.activeTrackIdx >= 0 && torrSource.activeTrackIdx < (int)torrSource.tracks.size()) {
    state.title = torrSource.tracks[torrSource.activeTrackIdx].name;
    state.artist = torrSource.activeTitle.length() > 0 ? torrSource.activeTitle : "TorrServer";
    state.trackIndex = torrSource.activeTrackIdx + 1;
    state.totalTracks = (int)torrSource.tracks.size();
  } else {
    state.title = torrBusy ? "Загрузка с TorrServer..." : (torrSource.isConfigured() ? "Выберите раздачу в вебе" : "Укажите адрес TorrServer");
    state.artist = "Торрент · TorrServer";
  }
} else if (activeMode == MODE_LBOOK) {
  state.trackIndex = lbookSource.getCurrentIndex() + 1;
  state.totalTracks = (int)lbookSource.getChapterCount();
  const LocalBookChapter* lch = lbookSource.getCurrentChapter();
  if (lch && state.title.length() == 0) state.title = lch->title;
  if (state.artist.length() == 0) state.artist = lbookSource.getBookTitle();
} else if (activeMode == MODE_BOOK) {
  state.trackIndex = bookSource.getCurrentIndex() + 1;
  state.totalTracks = (int)bookSource.getChapterCount();
  if (state.title.length() == 0) {
    const BookChapter* ch = bookSource.getCurrentChapter();
    if (ch) state.title = ch->title;
  }
  if (state.artist.length() == 0) state.artist = bookSource.getBookTitle();
}

// Обновление бегущей строки скинов плеера (ping-pong).
if (playerMarqueeRange > 0 && millis() >= playerMarqueePauseUntil) {
  playerMarqueeOffset += playerMarqueeDir * 2;
  if (playerMarqueeOffset >= playerMarqueeRange) {
    playerMarqueeOffset = playerMarqueeRange;
    playerMarqueeDir = -1;
    playerMarqueePauseUntil = millis() + 1400;
  } else if (playerMarqueeOffset <= 0) {
    playerMarqueeOffset = 0;
    playerMarqueeDir = 1;
    playerMarqueePauseUntil = millis() + 1800;
  }
} else if (playerMarqueeRange <= 0) {
  playerMarqueeOffset = 0;
  playerMarqueeDir = 1;
}
playerMarqueeRange = 0;  // renderPlayerSkin пересчитает заново

canvas.startWrite();
if ((activeMode == MODE_BOOK || activeMode == MODE_LBOOK || activeMode == MODE_PODCAST) &&
    state.skinId != SOURCE_SKIN_CURRENT && activeSpokenSkinStyle(activeMode) < 0) {
  if (activeMode == MODE_BOOK) {
    state.stationName = "Книга в ухе";
    if (state.artist.length() == 0) state.artist = bookSource.getBookAuthor();
  } else if (activeMode == MODE_LBOOK) {
    state.stationName = lbookSource.isBookUsb() ? "Аудиокниги (USB)" : "Аудиокниги (SD)";
  } else {
    state.stationName = "Подкасты";
    const PodcastEpisode* pep = podcastSource.getCurrentEpisode();
    if (pep && state.title.length() == 0) state.title = pep->title;
    if (state.artist.length() == 0) state.artist = podcastSource.getTitle();
  }
  renderPlayerSkin(canvas, state);
} else if (activeMode == MODE_BOOK) {
  BookSkinState bs;
  bs.bookTitle = bookSource.getBookTitle();
  bs.bookAuthor = bookSource.getBookAuthor();
  bs.bookReader = bookSource.getBookReader();
  bs.description = bookSource.getBookDescription();
  const BookChapter* bch = bookSource.getCurrentChapter();
  bs.chapterTitle = bch ? bch->title : "";
  bs.currentChapter = bookSource.getCurrentIndex() + 1;
  bs.totalChapters = (int)bookSource.getChapterCount();
  bs.elapsedSec = (uint32_t)audio.getAudioCurrentTime();
  uint32_t fileDur = audio.getAudioFileDuration();
  bs.totalSec = fileDur > 0 ? fileDur : (bch ? bch->duration : 0);
  bs.volume = (volume * 100 + 10) / 21;
  bs.timeStr = state.timeStr;
  bs.wifiRssi = state.wifiRssi;
  bs.isBusy = bookBusy;
  bs.statusText = bookStatusText;
  bs.isPlaying = !audioPaused && audio.isRunning() && !bookBusy;
  bs.wifiConnected = (WiFi.status() == WL_CONNECTED);
  if (LGFX_Sprite* covSpr = activeCoverSpritePtr()) {
    bs.cover565 = static_cast<const uint16_t*>(covSpr->getBuffer());
    bs.coverW = covSpr->width();
    bs.coverH = covSpr->height();
  }
  int pStyle = activeSpokenSkinStyle(MODE_BOOK);
  if (pStyle >= 0) {
    PodcastSkinState ps;
    ps.style = (uint8_t)pStyle;
    ps.sourceLabel = "КНИГА В УХЕ";
    ps.itemUnit = "Глава";
    ps.title = bs.bookTitle;
    ps.author = bs.bookAuthor;
    if (bs.chapterTitle.length() > 0) {
      bool allDigits = true;
      for (size_t ci = 0; ci < bs.chapterTitle.length(); ++ci) {
        if (!isdigit((unsigned char)bs.chapterTitle[ci])) { allDigits = false; break; }
      }
      if (allDigits && bs.bookTitle.length() > 0) {
        ps.episodeTitle = bs.bookTitle + " — Глава " + bs.chapterTitle;
      } else if (bs.bookTitle.length() > 0 && !bs.chapterTitle.startsWith(bs.bookTitle)) {
        ps.episodeTitle = bs.bookTitle + " — " + bs.chapterTitle;
      } else {
        ps.episodeTitle = bs.chapterTitle;
      }
    } else {
      ps.episodeTitle = bs.bookTitle;
    }
    ps.currentItem = bs.currentChapter;
    ps.totalItems = bs.totalChapters;
    ps.elapsedSec = bs.elapsedSec;
    ps.totalSec = bs.totalSec;
    ps.volume = bs.volume;
    ps.timeStr = bs.timeStr;
    ps.wifiRssi = bs.wifiRssi;
    ps.wifiConnected = bs.wifiConnected;
    ps.isPlaying = bs.isPlaying;
    ps.isBusy = bs.isBusy;
    ps.vuLeft = state.vuLeft;
    ps.vuRight = state.vuRight;
    memcpy(ps.spectrum, state.spectrum, 16);
    ps.cover565 = bs.cover565; ps.coverW = bs.coverW; ps.coverH = bs.coverH;
    PodcastSkin::renderPodcastSkin(canvas, ps);
  } else {
    BookSkin::renderBookSkin(canvas, bs);
  }
} else if (activeMode == MODE_LBOOK) {
  BookSkinState bs;
  bs.sourceName = lbookSource.isBookUsb() ? "АУДИОКНИГИ (USB)" : "АУДИОКНИГИ (SD)";
  bs.bookTitle = lbookSource.hasBook() ? lbookSource.getBookTitle() : "Книга не выбрана";
  bs.bookAuthor = lbookSource.hasBook() ? (lbookSource.isBookUsb() ? "USB-накопитель" : "microSD карта") : "Веб: выберите папку";
  const LocalBookChapter* lch = lbookSource.getCurrentChapter();
  bs.chapterTitle = lch ? lch->title : "";
  bs.currentChapter = lbookSource.getCurrentIndex() + 1;
  bs.totalChapters = (int)lbookSource.getChapterCount();
  bs.elapsedSec = (uint32_t)audio.getAudioCurrentTime();
  bs.totalSec = audio.getAudioFileDuration();
  bs.volume = (volume * 100 + 10) / 21;
  bs.timeStr = state.timeStr;
  bs.wifiRssi = state.wifiRssi;
  bs.isBusy = false;
  bs.isPlaying = !audioPaused && audio.isRunning();
  bs.wifiConnected = (WiFi.status() == WL_CONNECTED);
  if (LGFX_Sprite* covSpr = activeCoverSpritePtr()) {
    bs.cover565 = static_cast<const uint16_t*>(covSpr->getBuffer());
    bs.coverW = covSpr->width();
    bs.coverH = covSpr->height();
  }
  int pStyle = activeSpokenSkinStyle(MODE_LBOOK);
  if (pStyle >= 0) {
    PodcastSkinState ps;
    ps.style = (uint8_t)pStyle;
    ps.sourceLabel = lbookSource.isBookUsb() ? "АУДИОКНИГИ (USB)" : "АУДИОКНИГИ (SD)";
    ps.itemUnit = "Глава";
    ps.title = bs.bookTitle;
    ps.author = bs.bookAuthor;
    if (lbookSource.hasBook() && bs.chapterTitle.length() > 0) {
      bool allDigits = true;
      for (size_t ci = 0; ci < bs.chapterTitle.length(); ++ci) {
        if (!isdigit((unsigned char)bs.chapterTitle[ci])) { allDigits = false; break; }
      }
      if (allDigits) {
        ps.episodeTitle = bs.bookTitle + " — Глава " + bs.chapterTitle;
      } else if (bs.chapterTitle.startsWith(bs.bookTitle)) {
        ps.episodeTitle = bs.chapterTitle;
      } else {
        ps.episodeTitle = bs.bookTitle + " — " + bs.chapterTitle;
      }
    } else {
      ps.episodeTitle = lbookSource.hasBook() ? bs.bookTitle : "";
    }
    ps.currentItem = bs.currentChapter;
    ps.totalItems = bs.totalChapters;
    ps.elapsedSec = bs.elapsedSec;
    ps.totalSec = bs.totalSec;
    ps.volume = bs.volume;
    ps.timeStr = bs.timeStr;
    ps.wifiRssi = bs.wifiRssi;
    ps.wifiConnected = bs.wifiConnected;
    ps.isPlaying = bs.isPlaying;
    ps.isBusy = bs.isBusy;
    ps.vuLeft = state.vuLeft;
    ps.vuRight = state.vuRight;
    memcpy(ps.spectrum, state.spectrum, 16);
    ps.cover565 = bs.cover565; ps.coverW = bs.coverW; ps.coverH = bs.coverH;
    PodcastSkin::renderPodcastSkin(canvas, ps);
  } else {
    BookSkin::renderBookSkin(canvas, bs);
  }
} else if (activeMode == MODE_PODCAST) {
  BookSkinState bs;
  bs.sourceName = "ПОДКАСТЫ";
  bs.bookTitle = podcastSource.hasEpisodes() ? podcastSource.getTitle() : (podBusy ? "Загрузка RSS..." : "Подкаст не выбран");
  bs.bookAuthor = podcastSource.hasEpisodes() ? podcastSource.getAuthor() : "Веб: выберите подкаст";
  const PodcastEpisode* pep = podcastSource.getCurrentEpisode();
  bs.chapterTitle = pep ? pep->title : "";
  bs.currentChapter = podcastSource.getCurrentIndex() + 1;
  bs.totalChapters = (int)podcastSource.getEpisodeCount();
  bs.elapsedSec = (uint32_t)audio.getAudioCurrentTime();
  uint32_t fileDur = audio.getAudioFileDuration();
  bs.totalSec = fileDur > 0 ? fileDur : (pep ? pep->durationSec : 0);
  bs.volume = (volume * 100 + 10) / 21;
  bs.timeStr = state.timeStr;
  bs.wifiRssi = state.wifiRssi;
  bs.isBusy = podBusy;
  bs.isPlaying = !audioPaused && audio.isRunning() && !podBusy;
  bs.wifiConnected = (WiFi.status() == WL_CONNECTED);
  if (LGFX_Sprite* covSpr = activeCoverSpritePtr()) {
    bs.cover565 = static_cast<const uint16_t*>(covSpr->getBuffer());
    bs.coverW = covSpr->width();
    bs.coverH = covSpr->height();
  }
  int pStyle = activeSpokenSkinStyle(MODE_PODCAST);
  if (pStyle >= 0) {
    PodcastSkinState ps;
    ps.style = (uint8_t)pStyle;
    ps.sourceLabel = "ПОДКАСТЫ";
    ps.itemUnit = "Выпуск";
    ps.title = bs.bookTitle;
    ps.author = bs.bookAuthor;
    ps.episodeTitle = bs.chapterTitle;
    ps.currentItem = bs.currentChapter;
    ps.totalItems = bs.totalChapters;
    ps.elapsedSec = bs.elapsedSec;
    ps.totalSec = bs.totalSec;
    ps.volume = bs.volume;
    ps.timeStr = bs.timeStr;
    ps.wifiRssi = bs.wifiRssi;
    ps.wifiConnected = bs.wifiConnected;
    ps.isPlaying = bs.isPlaying;
    ps.isBusy = bs.isBusy;
    ps.vuLeft = state.vuLeft;
    ps.vuRight = state.vuRight;
    memcpy(ps.spectrum, state.spectrum, 16);
    ps.cover565 = bs.cover565; ps.coverW = bs.coverW; ps.coverH = bs.coverH;
    PodcastSkin::renderPodcastSkin(canvas, ps);
  } else {
    BookSkin::renderBookSkin(canvas, bs);
  }
} else {
  if (state.skinId >= 100 && state.skinId < 100 + CustomSkin::MAX_SLOTS) {
    CustomSkin::render(canvas, state);
  } else {
    renderPlayerSkin(canvas, state);
  }
}
canvas.endWrite();
drawRecBadgeOverlay();
drawToastOverlay();
canvas.pushSprite(0, 0);
}

void drawRecBadgeOverlay() {
  if (!radioRec.isRecording() || tft.isHeadless) return;
  const uint32_t sec = radioRec.elapsedSec();
  char buf[20];
  if (sec >= 3600) snprintf(buf, sizeof(buf), "REC %u:%02u", (unsigned)(sec / 3600), (unsigned)((sec % 3600) / 60));
  else snprintf(buf, sizeof(buf), "REC %02u:%02u", (unsigned)(sec / 60), (unsigned)(sec % 60));

  const int bx = 224, by = 3, bw = 92, bh = 18;
  canvas.startWrite();
  canvas.fillRoundRect(bx, by, bw, bh, 9, 0x3800);
  canvas.drawRoundRect(bx, by, bw, bh, 9, 0xF800);
  bool blink = ((millis() / 500UL) & 1) == 0;
  canvas.fillCircle(bx + 9, by + 9, 4, blink ? 0xF800 : 0x7800);
  canvas.setFont(&fonts::Font0);
  canvas.setTextSize(1);
  canvas.setTextDatum(ML_DATUM);
  canvas.setTextColor(0xFFFF, 0x3800);
  canvas.drawString(buf, bx + 17, by + 9);
  canvas.endWrite();
}

void toggleRadioRecFromUi() {
  if (radioRec.isRecording()) {
    radioRec.stop();
    showToast("Запись остановлена", true);
    needFullRedraw = true;
    return;
  }
  if (!sdMounted) {
    showToast("Нет microSD карты!", false);
    return;
  }
  if (activeMode != MODE_RADIO || uiState == STATE_STANDBY) {
    showToast("Запись только в Радио", false);
    return;
  }
  String stName = stations.empty() ? String("Radio") : stations[currentStation].name;
  if (radioRec.start(stName, streamRawTitle, streamCodec, sdMounted)) {
    showToast("● Запись начата", true);
  } else {
    showToast(radioRec.lastError.length() ? radioRec.lastError : "Ошибка записи", false);
  }
  needFullRedraw = true;
}
// Быстрое частичное обновление живых элементов плеера книги/подкаста
// (для новых скинов 30/31/32: ~15 FPS индикатор голоса + прокрутка названия, 1 Гц полоса прогресса)
void updateBookLiveBar(bool updateDeck) {
  if (musicSaverActive || (uiState != STATE_BOOK && uiState != STATE_LBOOK && uiState != STATE_PODCAST)) return;
  if (toastUntilMs > 0 && millis() < toastUntilMs) return;
  AppMode curM = (uiState == STATE_LBOOK) ? MODE_LBOOK : ((uiState == STATE_PODCAST) ? MODE_PODCAST : MODE_BOOK);
  if (activeSourceSkin() != SOURCE_SKIN_CURRENT && activeSpokenSkinStyle(curM) < 0) return;
  int pStyle = activeSpokenSkinStyle(curM);
  if (pStyle < 0 && !updateDeck) return;

  BookSkinState bs;
  bs.elapsedSec = (uint32_t)audio.getAudioCurrentTime();
  uint32_t fileDur = audio.getAudioFileDuration();
  String spokenTitle;
  if (uiState == STATE_LBOOK) {
    bs.totalSec = fileDur;
    bs.isBusy = false;
    bs.isPlaying = !audioPaused && audio.isRunning();
    spokenTitle = lbookSource.hasBook() ? lbookSource.getBookTitle() : "Книга не выбрана";
  } else if (uiState == STATE_PODCAST) {
    const PodcastEpisode* pep = podcastSource.getCurrentEpisode();
    bs.totalSec = fileDur > 0 ? fileDur : (pep ? pep->durationSec : 0);
    bs.isBusy = podBusy;
    bs.isPlaying = !audioPaused && audio.isRunning() && !podBusy;
    spokenTitle = podcastSource.hasEpisodes() ? podcastSource.getTitle() : (podBusy ? "Загрузка RSS..." : "Подкаст не выбран");
  } else {
    const BookChapter* bch = bookSource.getCurrentChapter();
    bs.totalSec = fileDur > 0 ? fileDur : (bch ? bch->duration : 0);
    bs.isBusy = bookBusy;
    bs.isPlaying = !audioPaused && audio.isRunning() && !bookBusy;
    spokenTitle = bookSource.getBookTitle();
  }

  if (pStyle >= 0) {
    const bool spectrumFresh = screensaverSpectrumLastEventMs > 0 &&
      (millis() - screensaverSpectrumLastEventMs < 350UL);
    if (bs.isPlaying && volume > 0 && spectrumFresh) {
      for (int i = 0; i < 15; ++i) {
        if (screensaverSpectrumTarget[i] > screensaverSpectrumSmooth[i])
          screensaverSpectrumSmooth[i] += (screensaverSpectrumTarget[i] - screensaverSpectrumSmooth[i]) * 0.38f;
        else
          screensaverSpectrumSmooth[i] += (screensaverSpectrumTarget[i] - screensaverSpectrumSmooth[i]) * 0.18f;
        screensaverSpectrumPeak[i] = max(screensaverSpectrumPeak[i] - 0.012f, screensaverSpectrumSmooth[i]);
      }
    } else {
      for (int i = 0; i < 15; ++i) {
        screensaverSpectrumSmooth[i] = max(0.0f, screensaverSpectrumSmooth[i] - 0.035f);
        screensaverSpectrumPeak[i] = max(0.0f, screensaverSpectrumPeak[i] - 0.025f);
      }
    }
    const bool vuFresh = (vuLastEventMs > 0 && (millis() - vuLastEventMs < 350UL));
    if (bs.isPlaying && volume > 0 && vuFresh) {
      vuSmoothL = (vuTargetL > vuSmoothL) ? (vuSmoothL * 0.25f + vuTargetL * 0.75f) : max(vuTargetL, vuSmoothL - 0.08f);
      vuSmoothR = (vuTargetR > vuSmoothR) ? (vuSmoothR * 0.25f + vuTargetR * 0.75f) : max(vuTargetR, vuSmoothR - 0.08f);
    } else {
      vuSmoothL = max(0.0f, vuSmoothL - 0.08f);
      vuSmoothR = max(0.0f, vuSmoothR - 0.08f);
    }

    PodcastSkinState ps;
    ps.style = (uint8_t)pStyle;
    ps.title = spokenTitle;
    ps.elapsedSec = bs.elapsedSec;
    ps.totalSec = bs.totalSec;
    ps.isBusy = bs.isBusy;
    ps.isPlaying = bs.isPlaying;
    ps.vuLeft = (volume > 0 && !audioPaused && vuFresh)
      ? (int)roundf(constrain(vuSmoothL, 0.0f, 1.0f) * 100.0f) : 0;
    ps.vuRight = (volume > 0 && !audioPaused && vuFresh)
      ? (int)roundf(constrain(vuSmoothR, 0.0f, 1.0f) * 100.0f) : 0;
    for (int i = 0; i < 15; ++i) {
      float level = powf(constrain(screensaverSpectrumSmooth[i], 0.0f, 1.0f), 0.72f);
      ps.spectrum[i] = (uint8_t)roundf(level * 100.0f);
    }
    ps.spectrum[15] = ps.spectrum[14];

    canvas.startWrite();
    bool titleScrolled = PodcastSkin::drawTitleMarquee(canvas, ps);
    PodcastSkin::drawVoiceMeter(canvas, ps);
    if (updateDeck) PodcastSkin::drawBottomDeck(canvas, ps);
    canvas.endWrite();

    if (titleScrolled) {
      tft.setClipRect(116, 50, 194, 24);
      canvas.pushSprite(0, 0);
    }
    tft.setClipRect(116, 102, 194, 24);
    canvas.pushSprite(0, 0);
    if (updateDeck) {
      tft.setClipRect(0, 180, 320, 60);
      canvas.pushSprite(0, 0);
    }
    tft.clearClipRect();
    return;
  }

  canvas.startWrite();
  BookSkin::drawBookBottomDeck(canvas, bs);
  canvas.endWrite();
  tft.setClipRect(0, 180, 320, 60);
  canvas.pushSprite(0, 0);
  tft.clearClipRect();
}
void drawTorrentTrackListScreen() {
  canvas.startWrite();
  canvas.fillScreen(0x0842);
  canvas.fillRect(0, 0, 320, 26, 0x10A5);
  canvas.drawFastHLine(0, 26, 320, 0x3F9F);
  canvas.setTextDatum(ML_DATUM);
  setSkinFont(canvas, 14);
  canvas.setTextColor(0xF7BE);
  String hdr = torrSource.activeTitle.length() > 0 ? torrSource.activeTitle : "ТОРРЕНТ — ТРЕКИ";
  canvas.drawString(PodcastSkin::trimToWidth(canvas, hdr, 270), 10, 13);

  int cnt = (int)torrSource.tracks.size() + 1;
  torrTrackMenuCursor = constrain(torrTrackMenuCursor, 0, max(0, cnt - 1));
  const int vis = 7;
  int top = max(0, min(torrTrackMenuCursor - vis / 2, max(0, cnt - vis)));
  for (int row = 0; row < vis && (top + row) < cnt; ++row) {
    int idx = top + row;
    int y = 30 + row * 27;
    bool sel = (idx == torrTrackMenuCursor);
    bool playing = (idx > 0 && (idx - 1) == torrSource.activeTrackIdx);
    canvas.fillRoundRect(6, y, 308, 24, 5, sel ? 0x1A6B : (playing ? 0x1145 : 0x0C63));
    if (sel) canvas.drawRoundRect(6, y, 308, 24, 5, 0x3F9F);
    canvas.setTextDatum(ML_DATUM);
    setSkinFont(canvas, 14);
    canvas.setTextColor(sel ? TFT_WHITE : (playing ? 0x67F0 : 0xCE79));
    String lbl = (idx == 0) ? "◀ К плееру" : (String(idx) + ". " + torrSource.tracks[idx - 1].name);
    canvas.drawString(PodcastSkin::trimToWidth(canvas, lbl, 294), 14, y + 12);
  }
  canvas.setTextDatum(MC_DATUM);
  setSkinFont(canvas, 12);
  canvas.setTextColor(0x7BEF);
  canvas.drawString("OK: слушать   УДЕРЖ.: назад", 160, 229);
  canvas.endWrite();
  canvas.pushSprite(0, 0);
}
void drawPodcastListScreen() {
  canvas.startWrite();
  std::vector<String> items;
  String header, footer;
  if (uiState == STATE_PODCAST_SHELF) {
    header = "ПОДКАСТЫ — ПОДПИСКИ";
    items.push_back("◀ К плееру");
    const auto& subs = podcastSource.getSubs();
    for (const auto& s : subs) {
      String lbl = s.title;
      if (s.author.length() > 0) lbl += " — " + s.author;
      items.push_back(lbl);
    }
    footer = "OK: открыть   УДЕРЖ.: к плееру";
  } else {
    header = podcastSource.getTitle();
    items.push_back("◀ К подпискам");
    const auto& eps = podcastSource.getEpisodes();
    for (size_t i = 0; i < eps.size(); ++i) {
      items.push_back(String((int)i + 1) + ". " + eps[i].title);
    }
    items.push_back("✖ Отписаться от подкаста");
    footer = "OK: слушать   УДЕРЖ.: к подпискам";
  }
  int cnt = (int)items.size();
  if (podMenuCursor >= cnt) podMenuCursor = max(0, cnt - 1);
  int pStyle = activeSpokenSkinStyle(MODE_PODCAST);
  if (pStyle >= 0) PodcastSkin::renderPodcastList(canvas, header, items, podMenuCursor, footer, (uint8_t)pStyle);
  else BookSkin::renderBookList(canvas, header, items, podMenuCursor, footer);
  canvas.endWrite();
  drawToastOverlay();
  canvas.pushSprite(0, 0);
}
void drawMdsMenuScreen() {
  canvas.startWrite();
  std::vector<String> items;
  String header, footer;
  if (mdsMenuInCatalog) {
    String curP = mdsBrowsePath;
    while (curP.endsWith("/")) curP.remove(curP.length() - 1);
    int sl = curP.lastIndexOf('/');
    String shortP = (sl >= 0) ? curP.substring(sl + 1) : curP;
    shortP.replace("_", " ");
    header = shortP.length() ? ("МДС: " + shortP) : "МДС — КАТАЛОГ АРХИВА";
    items.push_back(mdsBrowsePath.length() ? "◀ Назад (вверх)" : "◀ К полке МДС");
    if (mdsBusy && mdsBrowseItems.empty()) {
      items.push_back("⏳ Загрузка каталога...");
    } else {
      if (netMutex && xSemaphoreTake(netMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        for (const auto& it : mdsBrowseItems) {
          items.push_back((it.isDir ? "[+] " : "♪ ") + it.title);
        }
        xSemaphoreGive(netMutex);
      }
    }
    footer = mdsBusy ? "Загрузка с x-c.su/mds/..." : "OK: открыть/слушать   УДЕРЖ.: к плееру";
  } else {
    header = "МДС — МОДЕЛЬ ДЛЯ СБОРКИ";
    items.push_back("◀ К плееру");
    items.push_back("Прямой эфир МДС");
    items.push_back("Случайный рассказ");
    items.push_back("Каталог архива МДС");
    for (size_t i = 0; i < mdsSource.shelf.size(); ++i) {
      items.push_back(String((int)i + 1) + ". " + mdsSource.shelf[i].title);
    }
    footer = "OK: выбрать   УДЕРЖ.: к плееру";
  }
  int cnt = (int)items.size();
  if (mdsMenuCursor >= cnt) mdsMenuCursor = max(0, cnt - 1);
  MdsSkin::renderMdsList(canvas, header, items, mdsMenuCursor, footer);
  canvas.endWrite();
  drawToastOverlay();
  canvas.pushSprite(0, 0);
}
int mdsActionCount() {
  if (mdsActionKind == 0) return 4; // файл каталога
  if (mdsActionKind == 1) return 3; // папка каталога
  return 5;                         // полка
}
void drawMdsActionScreen() {
  canvas.startWrite();
  std::vector<String> items;
  String header = mdsActionTitle.length() ? mdsActionTitle : "Действие МДС";
  if (mdsActionKind == 0) {
    items.push_back("Добавить на полку");
    items.push_back("Сохранить на microSD");
    items.push_back("Сохранить на USB");
    items.push_back("Отмена");
  } else if (mdsActionKind == 1) {
    items.push_back("Сохранить папку на microSD");
    items.push_back("Сохранить папку на USB");
    items.push_back("Отмена");
  } else {
    items.push_back("Сохранить на microSD");
    items.push_back("Сохранить на USB");
    items.push_back("Удалить с полки");
    items.push_back("Удалить файл с флешки");
    items.push_back("Отмена");
  }
  int cnt = (int)items.size();
  if (mdsActionCursor >= cnt) mdsActionCursor = max(0, cnt - 1);
  MdsSkin::renderMdsList(canvas, header, items, mdsActionCursor, "OK: выполнить   УДЕРЖ.: назад");
  canvas.endWrite();
  drawToastOverlay();
  canvas.pushSprite(0, 0);
}
void drawStaroeShelfScreen() {
  canvas.startWrite();
  std::vector<String> items;
  String header = "СТАРОЕ РАДИО";
  items.push_back("◀ К плееру");
  for (int ch = 0; ch < StaroeRadioSource::kLiveCount; ++ch) {
    String prefix = (!staroeSource.playingArchive && staroeSource.liveIndex == ch) ? "▶ " : "📡 ";
    items.push_back(prefix + String(StaroeRadioSource::liveName(ch)));
  }
  for (size_t i = 0; i < staroeSource.shelf.size(); ++i) {
    items.push_back(String((int)i + 1) + ". " + staroeSource.shelf[i].title);
  }
  String footer = "OK: слушать   УДЕРЖ.: к плееру";
  int cnt = (int)items.size();
  if (staroeMenuCursor >= cnt) staroeMenuCursor = max(0, cnt - 1);
  BookSkin::renderBookList(canvas, header, items, staroeMenuCursor, footer);
  canvas.endWrite();
  drawToastOverlay();
  canvas.pushSprite(0, 0);
}
// --- Отрисовка книжных экранов-списков (книжная полка, карточка книги) ---
void drawBookListScreen() {
canvas.startWrite();
std::vector<String> items;
String header, footer;

if (bookScreen == BOOK_SCR_SHELF) {
  header = "КНИЖНАЯ ПОЛКА";
  items.push_back("◀ К плееру");
  const auto& shelf = bookSource.getBookshelf();
  for (const auto& b : shelf) {
    String label = b.title;
    if (b.author.length() > 0) label += " — " + b.author;
    label += "  [" + String(b.chapterIndex + 1) + "/" + String(b.totalChapters) + "]";
    items.push_back(label);
  }
  footer = "OK: открыть книгу   УДЕРЖ.: к плееру";
} else if (bookScreen == BOOK_SCR_CARD) {
  // Карточка книги: список глав (с номерами) + кнопка «Удалить» внизу.
  header = bookSource.getBookTitle();
  if (bookSource.getBookAuthor().length() > 0) header += " — " + bookSource.getBookAuthor();
  size_t chCount = bookSource.getChapterCount();
  for (size_t i = 0; i < chCount; ++i) {
    const BookChapter* ch = bookSource.getChapter(i);
    String title = ch ? ch->title : "";
    if (title.length() == 0) title = "Глава";
    items.push_back(String(i + 1) + ". " + title);
  }
  items.push_back("✕ Удалить книгу");
  footer = "OK: играть / удалить   УДЕРЖ.: назад";
} else { // BOOK_SCR_PLAYER (не список) — рисуем плеер
  canvas.endWrite();
  return;
}

int pStyleB = activeSpokenSkinStyle(MODE_BOOK);
if (pStyleB >= 0) PodcastSkin::renderPodcastList(canvas, header, items, bookMenuCursor, footer, (uint8_t)pStyleB);
else BookSkin::renderBookList(canvas, header, items, bookMenuCursor, footer);
canvas.endWrite();
drawToastOverlay();
canvas.pushSprite(0, 0);
}
void drawLocalBookListScreen() {
canvas.startWrite();
std::vector<String> items;
String header, footer;
if (uiState == STATE_LBOOK_SHELF) {
  header = "АУДИОКНИГИ: ПОЛКА";
  items.push_back("◀ К плееру");
  const auto& shelf = lbookSource.getBookshelf();
  for (const auto& s : shelf) {
    String tag = s.isUsb ? "[USB] " : "[SD] " ;
    String row = tag + s.title;
    if (s.totalChapters > 0) row += " (" + String(s.chapterIndex + 1) + "/" + String(s.totalChapters) + ")";
    items.push_back(row);
  }
  footer = "OK: главы   Долгий OK: назад";
} else {
  header = LocalBookSource::baseName(lbookCardPath);
  items.push_back("◀ К полке");
  for (size_t i = 0; i < lbookCardChapters.size(); ++i) {
    items.push_back(String((int)i + 1) + ". " + lbookCardChapters[i].title);
  }
  items.push_back("✕ Удалить книгу с полки");
  footer = "OK: слушать главу   Долгий OK: полка";
}
int pStyleLb = activeSpokenSkinStyle(MODE_LBOOK);
if (pStyleLb >= 0) PodcastSkin::renderPodcastList(canvas, header, items, lbookMenuCursor, footer, (uint8_t)pStyleLb);
else BookSkin::renderBookList(canvas, header, items, lbookMenuCursor, footer);
canvas.endWrite();
drawToastOverlay();
canvas.pushSprite(0, 0);
}
// --- Единый колбэк событий ESP32-audioI2S (3.x API) ---
void handleAudioInfo(Audio::msg_t info) {
switch (info.e) {
case Audio::evt_streamtitle: {
if ((activeMode == MODE_RADIO || (activeMode == MODE_STAROE && !staroeSource.playingArchive)) && info.msg && info.msg[0] != '\0') {
String s = sanitizeForTft(ensureUtf8(String(info.msg)));
if (hasReadableChars(s)) {
if (activeMode == MODE_STAROE) {
  streamRawTitle = s;
  marqueeOffset = 0;
  marqueeDir = 1;
  marqueePauseUntil = millis() + 1800;
  splitArtistAndTrack(s, trackArtist, trackName);
  // Проверяем, не является ли заголовок просто числовым номером файла (бывает на r_music128)
  bool digitsOnly = true;
  for (size_t i = 0; i < s.length(); ++i) {
    char c = s[i];
    if (!(c >= '0' && c <= '9') && c != ' ') { digitsOnly = false; break; }
  }
  if (!digitsOnly) {
    if (staroeSource.liveIndex == 2) requestCoverArt(trackArtist, trackName);
    else requestBookCoverArt(s, "", false);
  }
} else {
  parseStreamTitle(s);
  if (radioRec.isRecording()) radioRec.onTrackTitle(s);
}
needFullRedraw = true;
}
}
break;
}
case Audio::evt_id3data: {
if ((activeMode == MODE_MP3 || activeMode == MODE_MAILRU) && info.msg && info.msg[0] != '\0') {
String rawMsg = String(info.msg);
rawMsg.trim();
bool updated = false;
if (rawMsg.startsWith("Title:")) {
String v = ensureUtf8(rawMsg.substring(6)); v.trim();
String clean = sanitizeForTft(v);
if (hasReadableChars(clean)) { trackName = clean; updated = true; }
} else if (rawMsg.startsWith("Artist:")) {
String v = ensureUtf8(rawMsg.substring(7)); v.trim();
String clean = sanitizeForTft(v);
if (hasReadableChars(clean)) { trackArtist = clean; updated = true; }
} else if (rawMsg.startsWith("Album:")) {
String v = ensureUtf8(rawMsg.substring(6)); v.trim();
String clean = sanitizeForTft(v);
if (hasReadableChars(clean)) { trackAlbum = clean; updated = true; }
}
if (updated) {
streamRawTitle = (trackArtist.length() > 0) ? (trackArtist + " - " + trackName) : trackName;
if (!hasCoverArt) requestCoverArt(trackArtist, trackName);
needFullRedraw = true;
}
}
break;
}
case Audio::evt_eof: {
if (activeMode == MODE_MP3 && !mp3Tracks.empty()) {
mp3EofPending = true;
} else if (activeMode == MODE_YANDEX && !ymBusy) {
ymEofPending = true;
} else if (activeMode == MODE_MAILRU && !mrBusy) {
mrEofPending = true;
} else if (activeMode == MODE_PODCAST) {
podEofPending = true;
} else if (activeMode == MODE_BOOK) {
bookEofPending = true;
} else if (activeMode == MODE_LBOOK) {
lbookEofPending = true;
} else if (activeMode == MODE_STAROE && staroeSource.playingArchive) {
staroeEofPending = true;
} else if (activeMode == MODE_TORRENT && !torrSource.tracks.empty()) {
torrEofPending = true;
} else if (activeMode == MODE_MDS && mdsSource.playingArchive) {
mdsEofPending = true;
}
if (uiState == STATE_TV || uiState == STATE_TV_MENU) {
  tvAudioForceReconnect = true;
}
break;
}
case Audio::evt_name: {
if (activeMode == MODE_RADIO && info.msg && info.msg[0] != '\0') {
String s = ensureUtf8(String(info.msg));
s.trim();
if (s.length() > 0) { streamStationName = s; needFullRedraw = true; }
}
break;
}
case Audio::evt_icydescription: {
if (activeMode == MODE_RADIO && info.msg && info.msg[0] != '\0') {
String s = ensureUtf8(String(info.msg));
s.trim();
if (s.length() > 0) streamIcyDesc = s;
}
break;
}
case Audio::evt_bitrate: {
uint32_t br = (info.arg1 > 0) ? (uint32_t)info.arg1 : 0;
if (br == 0 && info.msg) br = (uint32_t)String(info.msg).toInt();
if (br >= 1000) streamBitrateKbps = br / 1000;
else if (br > 0) streamBitrateKbps = br;
if (activeMode == MODE_RADIO && trackName == "Подключение...") {
trackName = "";
}
needFullRedraw = true;
break;
}
case Audio::evt_vu: {
if (activeMode == MODE_RADIO && trackName == "Подключение...") {
trackName = "";
needFullRedraw = true;
}
if (audioPaused || volume <= 0) {
vuTargetL = vuTargetR = vuPeakTargetL = vuPeakTargetR = 0.0f;
vuSmoothL = vuSmoothR = vuPeakL = vuPeakR = 0.0f;
vuLastEventMs = 0;
} else if (info.vec1.size() >= 4) {
vuTargetL     = constrain(info.vec1[0] / 210.0f, 0.0f, 1.0f);
vuTargetR     = constrain(info.vec1[1] / 210.0f, 0.0f, 1.0f);
vuPeakTargetL = constrain(info.vec1[2] / 210.0f, 0.0f, 1.0f);
vuPeakTargetR = constrain(info.vec1[3] / 210.0f, 0.0f, 1.0f);
vuLastEventMs = millis();
}
break;
}
case Audio::evt_spectrum: {
const size_t count = min((size_t)15, info.vec1.size());
const size_t peakCount = min((size_t)15, info.vec2.size());
for (size_t i = 0; i < count; ++i) {
screensaverSpectrumTarget[i] = constrain(info.vec1[i] / 255.0f, 0.0f, 1.0f);
}
for (size_t i = peakCount; i < 15; ++i) screensaverSpectrumPeak[i] = max(0.0f, screensaverSpectrumPeak[i] - 0.03f);
for (size_t i = 0; i < peakCount; ++i) {
const float peak = constrain(info.vec2[i] / 255.0f, 0.0f, 1.0f);
screensaverSpectrumPeak[i] = max(screensaverSpectrumPeak[i], peak);
}
for (size_t i = count; i < 15; ++i) screensaverSpectrumTarget[i] = 0.0f;
screensaverSpectrumLastEventMs = millis();
break;
}
case Audio::evt_info: {
if (info.msg) {
String s = String(info.msg);
if (activeMode == MODE_BOOK && (s.indexOf("slow") >= 0 || s.indexOf("lost") >= 0 || s.indexOf("timeout") >= 0 || s.indexOf("BitRate") >= 0 || s.indexOf("SampleRate") >= 0 || s.indexOf("stream ready") >= 0)) {
  Serial.printf("[Book Audio] %s (buf=%u/%u heap=%u)\n", info.msg, (unsigned)audio.inBufferFilled(), (unsigned)audio.getInBufferSize(), (unsigned)ESP.getFreeHeap());
}
if (s.indexOf("stream ready") >= 0) usbStreamReady = true;
if (s.indexOf("SampleRate:") >= 0) {
uint32_t sr = s.substring(s.indexOf("SampleRate:") + 11).toInt();
if (sr > 0) { streamSampleRate = sr; needFullRedraw = true; }
}
if (s.indexOf("BitRate:") >= 0) {
uint32_t br = s.substring(s.indexOf("BitRate:") + 8).toInt();
if (br >= 1000) streamBitrateKbps = br / 1000;
else if (br > 0) streamBitrateKbps = br;
needFullRedraw = true;
}
if (s.indexOf("MP3") >= 0) streamCodec = "MP3";
else if (s.indexOf("AAC") >= 0) streamCodec = "AAC";
else if (s.indexOf("FLAC") >= 0) streamCodec = "FLAC";
else if (s.indexOf("OGG") >= 0 || s.indexOf("Vorbis") >= 0) streamCodec = "OGG";
else if (s.indexOf("WAV") >= 0) streamCodec = "WAV";
}
break;
}
default:
break;
}
}
// --- Вспомогательные графические примитивы ---
uint16_t lerpColor565(uint16_t c1, uint16_t c2, float t) {
if (t <= 0.0f) return c1;
if (t >= 1.0f) return c2;
uint8_t r1 = (c1 >> 11) & 0x1F, g1 = (c1 >> 5) & 0x3F, b1 = c1 & 0x1F;
uint8_t r2 = (c2 >> 11) & 0x1F, g2 = (c2 >> 5) & 0x3F, b2 = c2 & 0x1F;
uint8_t r = r1 + (int)((r2 - r1) * t);
uint8_t g = g1 + (int)((g2 - g1) * t);
uint8_t b = b1 + (int)((b2 - b1) * t);
return (r << 11) | (g << 5) | b;
}
void drawGradientBg(uint16_t topCol, uint16_t botCol, int yStart = 0, int yEnd = 240) {
const int step = 4;
for (int y = yStart; y < yEnd; y += step) {
float t = (float)y / 240.0f;
uint16_t col = lerpColor565(topCol, botCol, t);
int h = min(step, yEnd - y);
canvas.fillRect(0, y, 320, h, col);
}
}
void drawThemeBg(ScreenTheme theme, int yStart = 0, int yEnd = 240) {
if (theme == THEME_YANDEX) drawGradientBg(YM_BG_TOP, YM_BG_BOT, yStart, yEnd);
else if (theme == THEME_MAILRU) drawGradientBg(MR_BG_TOP, MR_BG_BOT, yStart, yEnd);
else drawGradientBg(COL_BG_TOP, COL_BG_BOT, yStart, yEnd);
}
void drawBevelBox(int x, int y, int w, int h, uint16_t fill, bool sunken = false) {
canvas.fillRect(x, y, w, h, fill);
uint16_t tl = sunken ? WA_BEVEL_LO : WA_BEVEL_HI;
uint16_t br = sunken ? WA_BEVEL_HI : WA_BEVEL_LO;
canvas.drawFastHLine(x, y, w, tl);
canvas.drawFastVLine(x, y, h, tl);
canvas.drawFastHLine(x, y + h - 1, w, br);
canvas.drawFastVLine(x + w - 1, y, h, br);
}
void drawMiniWiFi(int x, int y, bool dimmed = false) {
bool connected = (WiFi.status() == WL_CONNECTED);
if (!connected) {
for (int i = 0; i < 4; i++) {
int h = 3 + i * 3;
canvas.fillRect(x + i * 4, y + (12 - h), 3, h, 0x39E7);
}
canvas.drawLine(x, y, x + 15, y + 12, TFT_RED);
canvas.drawLine(x + 15, y, x, y + 12, TFT_RED);
return;
}
int rssi = WiFi.RSSI();
int bars = (rssi > -58) ? 4 : (rssi > -68) ? 3 : (rssi > -78) ? 2 : 1;
uint16_t activeCol = dimmed ? 0x52AA : ((bars >= 3) ? 0x67F0 : (bars == 2 ? TFT_YELLOW : TFT_ORANGE));
for (int i = 0; i < 4; i++) {
int h = 3 + i * 3;
canvas.fillRect(x + i * 4, y + (12 - h), 3, h, (i < bars) ? activeCol : 0x29EC);
}
}
void drawTopBar(const char* dateShort, const char* hmBuf, ScreenTheme theme = THEME_RADIO) {
uint16_t barTop  = (theme == THEME_YANDEX) ? YM_BAR_TOP : ((theme == THEME_MAILRU) ? MR_BAR_TOP : COL_BAR_TOP);
uint16_t barMid  = (theme == THEME_YANDEX) ? YM_BAR_MID : ((theme == THEME_MAILRU) ? MR_BAR_MID : COL_BAR_MID);
uint16_t lineCol = (theme == THEME_YANDEX) ? YM_YELLOW  : ((theme == THEME_MAILRU) ? MR_BLUE    : 0x10C5);
canvas.fillRect(0, 0, 320, 12, barTop);
canvas.fillRect(0, 12, 320, 13, barMid);
canvas.drawFastHLine(0, 25, 320, lineCol);
canvas.setFont(&fonts::DejaVu12);
canvas.setTextDatum(ML_DATUM);
canvas.setTextColor(theme == THEME_YANDEX ? 0xDEFB : COL_ICE);
canvas.drawString(dateShort, 8, 13);
canvas.setFont(&fonts::DejaVu18);
canvas.setTextDatum(MC_DATUM);
canvas.setTextColor(TFT_WHITE);
canvas.drawString(hmBuf, 160, 13);
drawMiniWiFi(254, 7, false);
canvas.setFont(&fonts::DejaVu12);
canvas.setTextDatum(MR_DATUM);
if (WiFi.status() == WL_CONNECTED) {
canvas.setTextColor(theme == THEME_YANDEX ? YM_YELLOW : (theme == THEME_MAILRU ? MR_CYAN : 0xB7F8));
canvas.drawString(String(WiFi.RSSI()), 312, 13);
} else {
canvas.setTextColor(TFT_RED);
canvas.drawString("OFF", 312, 13);
}
}
void drawRetroCover(int x, int y, int sz, int styleMode = 0) {
// styleMode: 0 = Радио, 1 = Winamp, 2 = Яндекс Музыка, 3 = Облако Mail.ru
static const uint16_t framePalettes[][2] = {
{0xB246, 0xE488},
{0x2352, 0x4D7C},
{0x71EC, 0xC352},
{0x1B8C, 0x3E95},
{0x8323, 0xD526},
{0x51D1, 0x9B39}
};
uint16_t colOuter, colStripe;
if (styleMode == 3) {
colOuter  = 0x09D1;
colStripe = MR_CYAN;
} else if (styleMode == 2) {
colOuter  = 0x2104;
colStripe = YM_YELLOW;
} else if (styleMode == 1) {
colOuter  = WA_GOLD_LO;
colStripe = WA_GOLD_HI;
} else {
int pIdx  = currentStation % (sizeof(framePalettes) / sizeof(framePalettes[0]));
colOuter  = framePalettes[pIdx][0];
colStripe = framePalettes[pIdx][1];
}
canvas.fillRect(x, y, sz, sz, colOuter);
for (int sy = 2; sy < sz - 2; sy += 4) {
uint16_t sc = (styleMode == 2) ? 0x3186 : ((styleMode == 3) ? MR_BLUE : colStripe);
canvas.drawFastHLine(x + 2, y + sy, sz - 4, sc);
}
canvas.drawRect(x, y, sz, sz, colStripe);
int pad = 8;
int ix = x + pad, iy = y + pad, isz = sz - pad * 2;
canvas.fillRect(ix, iy, isz, isz, 0x0842);
canvas.drawRect(ix, iy, isz, isz, colStripe);
int cx = x + sz / 2;
int cy = y + sz / 2;
int rOuter = isz / 2 - 4;
canvas.fillCircle(cx, cy, rOuter, 0x1083);
canvas.drawCircle(cx, cy, rOuter, 0x4228);
canvas.drawCircle(cx, cy, rOuter - 5, 0x2125);
canvas.drawCircle(cx, cy, rOuter - 10, 0x2966);
canvas.drawCircle(cx, cy, rOuter - 15, 0x2125);
uint16_t lblCol = (styleMode == 2) ? YM_YELLOW : ((styleMode == 3) ? MR_BLUE : colOuter);
canvas.fillCircle(cx, cy, 13, lblCol);
canvas.drawCircle(cx, cy, 13, colStripe);
canvas.fillCircle(cx, cy, 3, 0x0842);
canvas.setFont(&fonts::DejaVu12);
canvas.setTextDatum(BR_DATUM);
canvas.setTextColor(colStripe);
if (styleMode == 2) canvas.drawString("YM", ix + isz - 3, iy + isz - 2);
else if (styleMode == 3) canvas.drawString("CLD", ix + isz - 3, iy + isz - 2);
else {
int num = (styleMode == 1) ? (currentMp3 + 1) : (currentStation + 1);
canvas.drawString("#" + String(num), ix + isz - 3, iy + isz - 2);
}
}
void drawThermometerIcon(int x, int y, uint16_t col) {
canvas.drawRoundRect(x + 6, y + 1, 5, 10, 2, col);
canvas.fillCircle(x + 8, y + 12, 3, col);
canvas.drawFastVLine(x + 8, y + 5, 6, col);
}
uint16_t tempColor() {
if (!weatherValid) return 0x7BEF;
if (weatherTempC <= 0.0f) return 0x7EBF;
if (weatherTempC < 18.0f) return 0xD7FF;
return 0xFDE8;
}
// Векторный значок погоды 18x16 по WMO weather_code от Open-Meteo
void drawWeatherIcon(int x, int y, int code) {
if (!weatherValid || code < 0) {
drawThermometerIcon(x, y, tempColor());
return;
}
auto drawCloud = [&](int cx, int cy, uint16_t col) {
canvas.fillCircle(cx + 4,  cy + 6, 3, col);
canvas.fillCircle(cx + 9,  cy + 4, 4, col);
canvas.fillCircle(cx + 13, cy + 6, 3, col);
canvas.fillRect(cx + 4, cy + 5, 10, 5, col);
};
if (code == 0) {
// Ясно: солнце днём или полумесяц ночью
struct tm tmNow;
bool isNight = false;
if (getLocalTime(&tmNow, 2)) {
isNight = (tmNow.tm_hour >= 21 || tmNow.tm_hour < 6);
}
if (isNight) {
canvas.fillCircle(x + 9, y + 8, 5, 0xFEE0);
canvas.fillCircle(x + 12, y + 6, 4, COL_BG_BOT);
canvas.drawPixel(x + 15, y + 3, 0xFFFF);
canvas.drawPixel(x + 3,  y + 4, 0xCE79);
} else {
int sx = x + 9, sy = y + 8;
canvas.fillCircle(sx, sy, 4, 0xFFE0);
canvas.drawFastVLine(sx, sy - 7, 2, 0xFD20);
canvas.drawFastVLine(sx, sy + 6, 2, 0xFD20);
canvas.drawFastHLine(sx - 7, sy, 2, 0xFD20);
canvas.drawFastHLine(sx + 6, sy, 2, 0xFD20);
canvas.drawPixel(sx - 5, sy - 5, 0xFFE0);
canvas.drawPixel(sx + 5, sy - 5, 0xFFE0);
canvas.drawPixel(sx - 5, sy + 5, 0xFFE0);
canvas.drawPixel(sx + 5, sy + 5, 0xFFE0);
}
} else if (code == 1 || code == 2) {
// Малооблачно / переменная облачность: солнце за облаком
canvas.fillCircle(x + 5, y + 5, 3, 0xFFE0);
canvas.drawPixel(x + 5, y + 1, 0xFD20);
canvas.drawPixel(x + 1, y + 5, 0xFD20);
canvas.drawPixel(x + 2, y + 2, 0xFD20);
drawCloud(x + 1, y + 4, 0xE73C);
} else if (code == 3) {
// Пасмурно: двойное облако
drawCloud(x + 2, y + 1, 0x8C71);
drawCloud(x,     y + 4, 0xD6BA);
} else if (code == 45 || code == 48) {
// Туман
drawCloud(x, y + 1, 0xB5B6);
canvas.drawFastHLine(x + 2, y + 12, 13, 0x9CF3);
canvas.drawFastHLine(x + 4, y + 14, 11, 0x7BEF);
} else if ((code >= 51 && code <= 67) || (code >= 80 && code <= 82)) {
// Дождь / морось
drawCloud(x, y, 0xBDD7);
canvas.drawLine(x + 5,  y + 11, x + 3,  y + 14, 0x5EBF);
canvas.drawLine(x + 9,  y + 11, x + 7,  y + 14, 0x5EBF);
canvas.drawLine(x + 13, y + 11, x + 11, y + 14, 0x5EBF);
} else if ((code >= 71 && code <= 77) || code == 85 || code == 86) {
// Снег
drawCloud(x, y, 0xD6BA);
int sx[3] = { x + 4, x + 9, x + 14 };
int sy[3] = { y + 13, y + 14, y + 13 };
for (int k = 0; k < 3; k++) {
canvas.drawFastHLine(sx[k] - 1, sy[k], 3, 0xDFFF);
canvas.drawFastVLine(sx[k], sy[k] - 1, 3, 0xDFFF);
}
} else if (code >= 95) {
// Гроза
drawCloud(x, y, 0x8410);
canvas.drawLine(x + 10, y + 9,  x + 7,  y + 12, 0xFFE0);
canvas.drawLine(x + 7,  y + 12, x + 10, y + 12, 0xFFE0);
canvas.drawLine(x + 10, y + 12, x + 7,  y + 15, 0xFD20);
} else {
drawCloud(x, y + 3, 0xCE79);
}
}
String formatTempNumber() {
if (!weatherValid) return "--";
int t = (int)roundf(weatherTempC);
if (t > 0) return "+" + String(t);
return String(t);
}
int measureTempGraphicWidth() {
setRussianFont(16);
return canvas.textWidth(formatTempNumber()) + 7 + canvas.textWidth("C");
}
// Рисует температуру с ровным векторным значком градуса ° (без □)
void drawTempGraphic(int x, int yCenter, uint16_t col) {
String num = formatTempNumber();
setRussianFont(16);
canvas.setTextDatum(ML_DATUM);
canvas.setTextColor(col);
canvas.drawString(num, x, yCenter);
int numW = canvas.textWidth(num);
canvas.drawCircle(x + numW + 3, yCenter - 4, 2, col);
canvas.drawString("C", x + numW + 7, yCenter);
}
void drawSpeakerIcon(int x, int y, bool muted) {
uint16_t col = muted ? 0x6B4D : TFT_WHITE;
canvas.fillRect(x, y + 4, 4, 6, col);
canvas.fillTriangle(x + 3, y + 4, x + 8, y, x + 8, y + 13, col);
if (muted) {
canvas.drawLine(x + 10, y + 3, x + 15, y + 10, TFT_RED);
canvas.drawLine(x + 15, y + 3, x + 10, y + 10, TFT_RED);
} else {
canvas.drawPixel(x + 11, y + 4, col);
canvas.drawPixel(x + 12, y + 5, col);
canvas.drawPixel(x + 12, y + 6, col);
canvas.drawPixel(x + 12, y + 7, col);
canvas.drawPixel(x + 11, y + 8, col);
canvas.drawPixel(x + 14, y + 2, col);
canvas.drawPixel(x + 15, y + 4, col);
canvas.drawPixel(x + 15, y + 6, col);
canvas.drawPixel(x + 15, y + 8, col);
canvas.drawPixel(x + 14, y + 10, col);
}
}
// --- Секция VU-метра ---
void drawVuSection(ScreenTheme theme = THEME_RADIO, int yTop = 140) {
drawThemeBg(theme, yTop - 2, 198);
uint16_t divCol = (theme == THEME_YANDEX) ? YM_DIVIDER : ((theme == THEME_MAILRU) ? MR_DIVIDER : COL_DIVIDER);
canvas.drawFastHLine(8, yTop, 304, divCol);
canvas.drawFastHLine(8, 194, 304, divCol);
int rowL = yTop + 9;
int rowR = yTop + 29;
if (rowR + 12 > 192) {
rowL = yTop + 7;
rowR = yTop + 25;
}
canvas.setFont(&fonts::DejaVu12);
canvas.setTextDatum(ML_DATUM);
canvas.setTextColor(theme == THEME_YANDEX ? YM_YELLOW : (theme == THEME_MAILRU ? MR_CYAN : 0x9EFD));
canvas.drawString("L", 9, rowL + 6);
canvas.drawString("R", 9, rowR + 6);
const int numSegs = 20, startX = 25, segW = 11, segH = 11, gap = 3;
int activeL  = (int)roundf(vuSmoothL * numSegs);
int activeR  = (int)roundf(vuSmoothR * numSegs);
int peakSegL = (int)roundf(vuPeakL * numSegs) - 1;
int peakSegR = (int)roundf(vuPeakR * numSegs) - 1;
for (int ch = 0; ch < 2; ch++) {
int y = (ch == 0) ? rowL : rowR;
int active = (ch == 0) ? activeL : activeR;
int peak   = (ch == 0) ? peakSegL : peakSegR;
for (int i = 0; i < numSegs; i++) {
int sx = startX + i * (segW + gap);
bool isLit  = (i < active);
bool isPeak = (!isLit && i == peak && peak >= 0);
if (isLit || isPeak) {
uint16_t fillCol, hiCol;
if (theme == THEME_YANDEX) {
if (i < 11) {
fillCol = lerpColor565(YM_YELLOW, YM_AMBER, (float)i / 10.0f);
hiCol   = 0xFF72;
} else {
fillCol = lerpColor565(YM_AMBER, YM_CORAL, (float)(i - 11) / 8.0f);
hiCol   = 0xFDCE;
}
} else if (theme == THEME_MAILRU) {
if (i < 12) {
fillCol = lerpColor565(MR_BLUE, MR_CYAN, (float)i / 11.0f);
hiCol   = 0xB7FF;
} else if (i < 17) {
fillCol = lerpColor565(MR_CYAN, 0xFFFF, (float)(i - 12) / 4.0f);
hiCol   = 0xFFFF;
} else {
fillCol = lerpColor565(0xFD20, 0xFA65, (float)(i - 17) / 2.0f);
hiCol   = 0xFDB2;
}
} else {
if (i < 9) {
fillCol = lerpColor565(0x2F50, 0x97FA, (float)i / 8.0f);
hiCol   = lerpColor565(0x6FF6, 0xDFFF, (float)i / 8.0f);
} else if (i < 16) {
fillCol = lerpColor565(0x97FA, 0x6D9F, (float)(i - 9) / 6.0f);
hiCol   = lerpColor565(0xDFFF, 0xB6DF, (float)(i - 9) / 6.0f);
} else {
fillCol = lerpColor565(0xFBE8, 0xF9A6, (float)(i - 16) / 3.0f);
hiCol   = 0xFDB2;
}
}
canvas.fillRect(sx, y, segW, segH, fillCol);
canvas.fillRect(sx, y, segW, 3, hiCol);
} else {
uint16_t offCol = (theme == THEME_YANDEX) ? YM_VU_OFF : ((theme == THEME_MAILRU) ? MR_VU_OFF : COL_VU_OFF);
canvas.fillRect(sx, y, segW, segH, offCol);
canvas.fillRect(sx, y, segW, 3, theme == THEME_YANDEX ? 0x39C7 : 0x3B0F);
}
}
}
}
void drawBottomBar(ScreenTheme theme = THEME_RADIO) {
drawThemeBg(theme, 196, 240);
const int bx = 10, by = 225, bars = 16;
int litBars = (bufPercent * bars + 50) / 100;
uint16_t accentCol = (theme == THEME_YANDEX) ? YM_YELLOW : ((theme == THEME_MAILRU) ? MR_CYAN : 0xEFFD);
uint16_t bgCol     = (theme == THEME_YANDEX) ? YM_VOL_BG : ((theme == THEME_MAILRU) ? MR_VOL_BG : COL_VOL_BG);
for (int i = 0; i < bars; i++) {
int bh = (i < litBars) ? 14 : 5;
canvas.fillRect(bx + i * 3, by - bh, 2, bh, (i < litBars) ? accentCol : bgCol);
}
uint16_t tCol = tempColor();
drawWeatherIcon(82, 209, weatherCode);
drawTempGraphic(104, 217, tCol);
drawSpeakerIcon(186, 210, volume == 0);
int barX = 208, barY = 214, barW = 66, barH = 7;
canvas.fillRoundRect(barX, barY, barW, barH, 3, bgCol);
int fillW = map(volume, 0, 21, 0, barW);
if (fillW > 0) {
canvas.fillRoundRect(barX, barY, max(fillW, 6), barH, 3, (theme == THEME_RADIO) ? TFT_WHITE : accentCol);
}
int volPct = (volume * 100 + 10) / 21;
canvas.setFont(&fonts::DejaVu18);
canvas.setTextDatum(MR_DATUM);
canvas.setTextColor(TFT_WHITE);
canvas.drawString(String(volPct), 312, 217);
}
void drawMiniStarIcon(int x, int y, uint16_t col) {
// Чёткая 5-лучевая звезда 11x11 (векторная, без зависимости от глифов шрифта)
canvas.fillTriangle(x + 5, y,      x + 3, y + 6,  x + 7, y + 6,  col);
canvas.fillTriangle(x,     y + 4,  x + 10, y + 4, x + 5, y + 8,  col);
canvas.fillTriangle(x + 5, y + 6,  x + 2, y + 10, x + 4, y + 5,  col);
canvas.fillTriangle(x + 5, y + 6,  x + 8, y + 10, x + 6, y + 5,  col);
}
static void drawClassicMarqueeLine(const String& txt, int fontSize, int x, int y, int maxW, int clipY, int clipH) {
setRussianFont(fontSize);
canvas.setClipRect(x, clipY, maxW, clipH);
int w = canvas.textWidth(txt);
if (w > maxW) {
classicPanelNeedsScroll = true;
int cycle = w + 36;
int x1 = x - (marqueeOffset % cycle);
canvas.drawString(txt, x1, y);
if (x1 + cycle < x + maxW) canvas.drawString(txt, x1 + cycle, y);
} else {
canvas.drawString(txt, x, y);
}
}
void drawTrackPanelRight(bool wifiOk) {
const int tx = 114, tw = 198;
classicPanelNeedsScroll = false;
canvas.setClipRect(tx - 2, 28, 320 - (tx - 2), 108);
drawThemeBg(THEME_RADIO, 28, 136);
canvas.setTextDatum(TL_DATUM);
canvas.setTextColor(COL_CREAM);
if (!stations.empty() && stations[currentStation].favorite) {
drawMiniStarIcon(tx, 34, 0xFE60);
drawClassicMarqueeLine(sanitizeForTft(stations[currentStation].name), 16, tx + 15, 32, tw - 15, 29, 22);
} else {
String stTitle = stations.empty() ? "Нет станций" : sanitizeForTft(stations[currentStation].name);
drawClassicMarqueeLine(stTitle, 16, tx, 32, tw, 29, 22);
}
if (!wifiOk) {
canvas.setClipRect(tx - 2, 28, 320 - (tx - 2), 108);
setRussianFont(16);
canvas.setTextColor(TFT_RED);
canvas.drawString("Нет связи Wi-Fi", tx, 64);
canvas.setTextColor(TFT_ORANGE);
canvas.drawString("Переподключение...", tx, 88);
canvas.clearClipRect();
return;
}
String mainLine = (trackName.length() > 0)
? sanitizeForTft(trackName)
: (streamStationName.length() > 0 ? sanitizeForTft(streamStationName) : "В эфире...");
canvas.setTextColor(TFT_WHITE);
drawClassicMarqueeLine(mainLine, 20, tx, 57, tw, 54, 26);
canvas.setTextColor(0xE73F);
String subLine = (trackArtist.length() > 0)
? sanitizeForTft(trackArtist)
: sanitizeForTft(streamIcyDesc.length() > 0 ? streamIcyDesc : streamStationName);
drawClassicMarqueeLine(subLine, 16, tx, 85, tw, 82, 22);
canvas.setClipRect(tx, 108, tw, 24);
setRussianFont(16);
canvas.setTextColor(COL_ICE);
canvas.drawString(formatStreamInfoLine(), tx, 111);
canvas.clearClipRect();
}
// =========================================================================
// СКИН ЯНДЕКС МУЗЫКИ И ОБЛАКА MAIL.RU (общий прогресс-бар + фирменные цвета)
// =========================================================================
void drawStreamProgressBar(ScreenTheme theme, uint32_t knownDurSec = 0) {
drawThemeBg(theme, 131, 146);
uint32_t curSec = audio.getAudioCurrentTime();
uint32_t durSec = (knownDurSec > 0) ? knownDurSec : audio.getAudioFileDuration();
if (durSec > 0 && curSec > durSec) curSec = durSec;
char cBuf[8], dBuf[8];
snprintf(cBuf, sizeof(cBuf), "%02u:%02u", (unsigned)(curSec / 60), (unsigned)(curSec % 60));
if (durSec > 0) snprintf(dBuf, sizeof(dBuf), "%02u:%02u", (unsigned)(durSec / 60), (unsigned)(durSec % 60));
else snprintf(dBuf, sizeof(dBuf), "--:--");
canvas.setFont(&fonts::DejaVu12);
canvas.setTextDatum(ML_DATUM);
canvas.setTextColor(0xCE79);
canvas.drawString(cBuf, 8, 138);
canvas.setTextDatum(MR_DATUM);
canvas.drawString(dBuf, 312, 138);
const int bx = 52, by = 135, bw = 216, bh = 6;
uint16_t offCol  = (theme == THEME_MAILRU) ? MR_VU_OFF : YM_VU_OFF;
uint16_t fillCol = (theme == THEME_MAILRU) ? MR_CYAN   : YM_YELLOW;
canvas.fillRoundRect(bx, by, bw, bh, 3, offCol);
if (durSec > 0) {
int fw = (int)((float)curSec / (float)durSec * bw);
if (fw > 0) canvas.fillRoundRect(bx, by, min(bw, max(fw, 4)), bh, 3, fillCol);
}
}
void drawYandexPanelRight(bool wifiOk) {
const int tx = 114, tw = 198;
classicPanelNeedsScroll = false;
canvas.setClipRect(tx - 2, 28, 320 - (tx - 2), 102);
drawThemeBg(THEME_YANDEX, 28, 130);
String srcTitle = "Яндекс Музыка";
String statusCopy;
bool busyCopy = false;
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
if (ymSourceIdx >= 0 && ymSourceIdx < (int)ym.sources.size()) {
srcTitle = ym.sources[ymSourceIdx].title;
}
statusCopy = ymStatusText;
busyCopy   = ymBusy;
if (netMutex) xSemaphoreGive(netMutex);
canvas.setTextDatum(TL_DATUM);
canvas.setTextColor(YM_YELLOW);
if (audioPaused) srcTitle = "ПАУЗА | " + srcTitle;
bool ymCurFav = isCurrentItemFav();
if (ymCurFav) {
drawMiniStarIcon(tx, 33, 0xFE60);
drawClassicMarqueeLine(sanitizeForTft(srcTitle), 16, tx + 15, 31, tw - 15, 29, 22);
} else {
drawClassicMarqueeLine(sanitizeForTft(srcTitle), 16, tx, 31, tw, 29, 22);
}
canvas.setClipRect(tx - 2, 28, 320 - (tx - 2), 102);
setRussianFont(16);
if (!wifiOk) {
canvas.setTextColor(TFT_RED);
canvas.drawString("Нет связи Wi-Fi", tx, 62);
canvas.clearClipRect();
return;
}
if (!ym.hasToken()) {
canvas.setTextColor(TFT_WHITE);
canvas.drawString("Нужен OAuth-токен", tx, 56);
canvas.setTextColor(0xCE79);
canvas.drawString("Откройте браузер:", tx, 80);
canvas.setFont(&fonts::DejaVu12);
canvas.setTextColor(YM_YELLOW);
canvas.drawString("http://" + WiFi.localIP().toString(), tx, 104);
canvas.clearClipRect();
return;
}
if (busyCopy) {
setRussianFont(16);
canvas.setTextColor(TFT_WHITE);
canvas.drawString(statusCopy.length() > 0 ? sanitizeForTft(statusCopy) : "Загрузка...", tx, 62);
canvas.clearClipRect();
return;
}
if (statusCopy.length() > 0 && trackName.length() == 0) {
setRussianFont(16);
canvas.setTextColor(TFT_ORANGE);
canvas.setTextWrap(true);
canvas.setCursor(tx, 58);
canvas.print(sanitizeForTft(statusCopy));
canvas.setTextWrap(false);
canvas.clearClipRect();
return;
}
String mainLine = (trackName.length() > 0) ? sanitizeForTft(trackName) : "Нажмите Ввод";
canvas.setTextColor(TFT_WHITE);
drawClassicMarqueeLine(mainLine, 20, tx, 56, tw, 53, 26);
canvas.setTextColor(0xDEDB);
drawClassicMarqueeLine(sanitizeForTft(trackArtist), 16, tx, 84, tw, 81, 22);
canvas.setClipRect(tx, 105, tw, 22);
setRussianFont(16);
canvas.setTextColor(0x94B2);
canvas.drawString(formatStreamInfoLine(), tx, 108);
canvas.clearClipRect();
}
void drawMiniFolderIcon(int x, int y, uint16_t col) {
canvas.fillRect(x, y, 5, 2, col);
canvas.fillRoundRect(x, y + 2, 13, 9, 2, col);
}
void drawMiniShuffleIcon(int x, int y, uint16_t col) {
canvas.drawLine(x, y + 2, x + 4, y + 2, col);
canvas.drawLine(x + 4, y + 2, x + 8, y + 9, col);
canvas.drawLine(x + 8, y + 9, x + 12, y + 9, col);
canvas.drawLine(x, y + 9, x + 4, y + 9, col);
canvas.drawLine(x + 4, y + 9, x + 8, y + 2, col);
canvas.drawLine(x + 8, y + 2, x + 12, y + 2, col);
canvas.fillTriangle(x + 10, y, x + 10, y + 4, x + 13, y + 2, col);
canvas.fillTriangle(x + 10, y + 7, x + 10, y + 11, x + 13, y + 9, col);
}
int mrMenuHasShuffle() {
if (mrBrowseIsFavs) {
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
int r = mrFavs.empty() ? 0 : 1;
if (netMutex) xSemaphoreGive(netMutex);
return r;
}
return (mr.browseLoaded && (mr.browseFolderCount() > 0 || mr.browseTrackCount() > 0)) ? 1 : 0;
}
int mrMenuHasFavFolder() {
return (mr.browseLoaded && mr.isAtRoot() && !mrBrowseIsFavs) ? 1 : 0;
}
bool mrIsViewingPlayDirNow() {
if (mrBrowseIsFavs) return (!mr.playIsMix && mr.playWeblink == "__favs__");
return mr.isViewingPlayDir();
}
int mrMenuTotalItems() {
if (mrBrowseIsFavs) {
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
int fCnt = (int)mrFavs.size();
if (netMutex) xSemaphoreGive(netMutex);
return 1 + (fCnt > 0 ? 1 : 0) + fCnt;
}
if (!mr.browseLoaded) return 0;
int hasUp   = mr.isAtRoot() ? 0 : 1;
int hasShuf = mrMenuHasShuffle();
int hasFav  = mrMenuHasFavFolder();
return hasUp + hasShuf + hasFav + (int)mr.browseFolderCount() + (int)mr.browseTrackCount();
}
int ymTracksTotalItems() {
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
int cnt = ymTracksViewingFavs ? (int)ymFavs.size() : (int)ym.queue.size();
if (netMutex) xSemaphoreGive(netMutex);
int hasShuf = (ymTracksViewingFavs && cnt > 0) ? 1 : 0;
return 1 + hasShuf + cnt; // 0 = ".. (Назад)"
}
void drawToastOverlay() {
if (toastUntilMs == 0 || millis() >= toastUntilMs || toastMsg.length() == 0) return;
String txt = sanitizeForTft(toastMsg);
setRussianFont(16);
int tw = canvas.textWidth(txt);
int iconW = toastStar ? 16 : 0;
int boxW = min(304, tw + iconW + 26);
int boxH = 30;
int bx = 160 - boxW / 2;
int by = 196;
canvas.fillRoundRect(bx + 2, by + 2, boxW, boxH, 7, 0x0000);
canvas.fillRoundRect(bx, by, boxW, boxH, 7, 0x10A4);
canvas.drawRoundRect(bx, by, boxW, boxH, 7, toastStar ? 0xFE60 : MR_CYAN);
int tx = bx + 13;
if (toastStar) {
drawMiniStarIcon(tx, by + 9, 0xFE60);
tx += 16;
}
canvas.setTextDatum(ML_DATUM);
canvas.setTextColor(TFT_WHITE);
canvas.drawString(txt, tx, by + 15);
}
// Универсальное всплывающее контекстное меню трека (Добавить/Удалить из избранного)
void drawTrackContextPopup(const String& title, bool isFav, int cursor, ScreenTheme theme, bool winampStyle = false) {
const int px = 22, py = 46, pw = 276, ph = 154;
uint16_t bgCol   = winampStyle ? WA_BG_DARK : ((theme == THEME_YANDEX) ? 0x18E3 : 0x0948);
uint16_t brdCol  = winampStyle ? WA_GOLD_HI : ((theme == THEME_YANDEX) ? YM_YELLOW : MR_CYAN);
uint16_t selFill = winampStyle ? 0x0015     : ((theme == THEME_YANDEX) ? 0x39C7 : 0x126F);
uint16_t divCol  = winampStyle ? WA_BEVEL_HI : ((theme == THEME_YANDEX) ? YM_DIVIDER : MR_DIVIDER);
canvas.fillRoundRect(px + 3, py + 3, pw, ph, 8, 0x0000);
canvas.fillRoundRect(px, py, pw, ph, 8, bgCol);
canvas.drawRoundRect(px, py, pw, ph, 8, brdCol);
canvas.drawRoundRect(px + 1, py + 1, pw - 2, ph - 2, 7, divCol);
canvas.setTextDatum(TL_DATUM);
setRussianFont(16);
canvas.setClipRect(px + 10, py + 6, pw - 20, 24);
int tx = px + 12;
if (isFav) {
drawMiniStarIcon(tx, py + 10, 0xFE60);
tx += 15;
}
canvas.setTextColor(winampStyle ? WA_GOLD_HI : COL_CREAM);
canvas.drawString(sanitizeForTft(title), tx, py + 8);
canvas.clearClipRect();
canvas.drawFastHLine(px + 8, py + 32, pw - 16, divCol);
static const char* labels[3] = {
"Добавить в избранное",
"Удалить из избранного",
"Отмена"
};
for (int i = 0; i < 3; i++) {
int ry = py + 41 + i * 35;
bool sel = (i == cursor);
if (sel) {
canvas.fillRoundRect(px + 10, ry - 2, pw - 20, 28, 6, selFill);
canvas.drawRoundRect(px + 10, ry - 2, pw - 20, 28, 6, brdCol);
}
uint16_t tc;
if (sel) tc = TFT_WHITE;
else if (i == 0) tc = isFav ? 0x528A : 0xFE60;
else if (i == 1) tc = isFav ? 0xFA65 : 0x528A;
else tc = COL_ICE;
canvas.setTextColor(tc);
canvas.drawString(labels[i], px + 20, ry + 4);
}
}
void drawMailruPanelRight(bool wifiOk) {
const int tx = 114, tw = 198;
classicPanelNeedsScroll = false;
canvas.setClipRect(tx - 2, 28, 320 - (tx - 2), 102);
drawThemeBg(THEME_MAILRU, 28, 130);
canvas.setTextDatum(TL_DATUM);
canvas.setTextColor(MR_CYAN);
String header;
if (mr.playIsMix && mrCurTrackFolder.length() > 0) {
header = mrCurTrackFolder;
} else if (mr.playTitle.length() > 0) {
header = mr.playTitle;
} else if (mr.browseTitle.length() > 0) {
header = mr.browseTitle;
} else {
header = "Облако Mail.ru";
}
if (mr.hasPlayTracks() && !mrScanning) {
header = String(mrTrackIdx + 1) + "/" + String(mr.playCount()) + " " + header;
}
if (audioPaused) header = "ПАУЗА | " + header;
else if (mrShuffle || mr.playIsMix) header = "[RND] " + header;
bool mrCurFav = isCurrentItemFav();
if (mrCurFav) {
drawMiniStarIcon(tx, 33, 0xFE60);
drawClassicMarqueeLine(sanitizeForTft(header), 16, tx + 15, 31, tw - 15, 29, 22);
} else {
drawClassicMarqueeLine(sanitizeForTft(header), 16, tx, 31, tw, 29, 22);
}
canvas.setClipRect(tx - 2, 28, 320 - (tx - 2), 102);
setRussianFont(16);
if (!wifiOk) {
canvas.setTextColor(TFT_RED);
canvas.drawString("Нет связи Wi-Fi", tx, 62);
canvas.clearClipRect();
return;
}
if (mrBusy && (!mr.hasPlayTracks() || mrScanning)) {
setRussianFont(16);
canvas.setTextColor(TFT_WHITE);
canvas.drawString(mrStatusText.length() > 0 ? mrStatusText : "Загрузка...", tx, 62);
canvas.clearClipRect();
return;
}
if (!mr.hasPlayTracks() && mr.browseFolderCount() > 0) {
setRussianFont(16);
canvas.setTextColor(TFT_WHITE);
canvas.drawString("Нажмите Ввод", tx, 58);
canvas.setTextColor(0xFE60);
canvas.drawString("Папок: " + String(mr.browseFolderCount()), tx, 84);
canvas.clearClipRect();
return;
}
if (mrStatusText.length() > 0 && trackName.length() == 0) {
setRussianFont(16);
canvas.setTextColor(TFT_ORANGE);
canvas.setTextWrap(true);
canvas.setCursor(tx, 58);
canvas.print(mrStatusText);
canvas.setTextWrap(false);
canvas.clearClipRect();
return;
}
String mainLine = (trackName.length() > 0) ? sanitizeForTft(trackName) : "Облако Mail.ru";
canvas.setTextColor(TFT_WHITE);
drawClassicMarqueeLine(mainLine, 20, tx, 56, tw, 53, 26);
canvas.setTextColor(0xDEDB);
String sub = (trackArtist.length() > 0) ? sanitizeForTft(trackArtist) : (trackAlbum.length() > 0 ? sanitizeForTft(trackAlbum) : "cloud.mail.ru");
drawClassicMarqueeLine(sub, 16, tx, 84, tw, 81, 22);
canvas.setClipRect(tx, 105, tw, 22);
setRussianFont(16);
canvas.setTextColor(COL_ICE);
canvas.drawString(formatStreamInfoLine(), tx, 108);
canvas.clearClipRect();
}
void renderYandexFullScreen(const char* dateFull, const char* hmBuf, bool wifiOk) {
if (activeSourceSkin() != SOURCE_SKIN_CURRENT) {
drawConfiguredPlayerSkin(hmBuf);
return;
}
drawThemeBg(THEME_YANDEX);
drawTopBar(dateFull, hmBuf, THEME_YANDEX);
if (LGFX_Sprite* covSpr = activeCoverSpritePtr()) {
covSpr->pushSprite(&canvas, RADIO_COVER_X, RADIO_COVER_Y);
canvas.drawRect(RADIO_COVER_X - 1, RADIO_COVER_Y - 1, COVER_SIZE + 2, COVER_SIZE + 2, YM_YELLOW);
} else {
drawRetroCover(RADIO_COVER_X, RADIO_COVER_Y, COVER_SIZE, 2);
}
drawYandexPanelRight(wifiOk);
drawStreamProgressBar(THEME_YANDEX, ymTrackDurationSec);
drawVuSection(THEME_YANDEX, 146);
drawBottomBar(THEME_YANDEX);
drawToastOverlay();
canvas.pushSprite(0, 0);
}
void renderMailruFullScreen(const char* dateFull, const char* hmBuf, bool wifiOk) {
if (activeSourceSkin() != SOURCE_SKIN_CURRENT) {
drawConfiguredPlayerSkin(hmBuf);
return;
}
drawThemeBg(THEME_MAILRU);
drawTopBar(dateFull, hmBuf, THEME_MAILRU);
if (LGFX_Sprite* covSpr = activeCoverSpritePtr()) {
covSpr->pushSprite(&canvas, RADIO_COVER_X, RADIO_COVER_Y);
canvas.drawRect(RADIO_COVER_X - 1, RADIO_COVER_Y - 1, COVER_SIZE + 2, COVER_SIZE + 2, MR_CYAN);
} else {
drawRetroCover(RADIO_COVER_X, RADIO_COVER_Y, COVER_SIZE, 3);
}
drawMailruPanelRight(wifiOk);
drawStreamProgressBar(THEME_MAILRU, 0);
drawVuSection(THEME_MAILRU, 146);
drawBottomBar(THEME_MAILRU);
drawToastOverlay();
canvas.pushSprite(0, 0);
}
// =========================================================================
// КЛАССИЧЕСКИЙ СКИН WINAMP 2.x (MP3 Плеер с microSD + Обложка вместо EQ)
// =========================================================================
void drawWinampTitlebar(int y, const char* title, const char* rightText = nullptr) {
canvas.fillRect(0, y, 320, 14, WA_BG_DARK);
canvas.drawFastHLine(0, y, 320, WA_BEVEL_HI);
canvas.drawFastHLine(0, y + 13, 320, WA_BEVEL_LO);
int textW = strlen(title) * 7 + 12;
int leftEnd = 160 - textW / 2;
int rightStart = 160 + textW / 2;
int rightEnd = rightText ? 268 : 286;
for (int sy = y + 3; sy <= y + 9; sy += 3) {
if (leftEnd > 10) {
canvas.drawFastHLine(6, sy, leftEnd - 10, WA_GOLD_HI);
canvas.drawFastHLine(6, sy + 1, leftEnd - 10, WA_GOLD_LO);
}
if (rightEnd > rightStart + 4) {
canvas.drawFastHLine(rightStart + 4, sy, rightEnd - rightStart - 4, WA_GOLD_HI);
canvas.drawFastHLine(rightStart + 4, sy + 1, rightEnd - rightStart - 4, WA_GOLD_LO);
}
}
canvas.setFont(&fonts::DejaVu12);
canvas.setTextDatum(MC_DATUM);
canvas.setTextColor(WA_GOLD_HI);
canvas.drawString(title, 160, y + 7);
if (rightText) {
canvas.setTextDatum(MR_DATUM);
canvas.setTextColor(WA_LCD_GRN);
canvas.drawString(rightText, 314, y + 7);
} else {
drawBevelBox(290, y + 3, 8, 8, WA_BTN_FACE, false);
drawBevelBox(300, y + 3, 8, 8, WA_BTN_FACE, false);
drawBevelBox(310, y + 3, 8, 8, WA_BTN_FACE, false);
}
}
void drawWinampLcdBox() {
drawBevelBox(7, 20, 96, 54, WA_LCD_BG, true);
uint32_t curSec = audio.getAudioCurrentTime();
char tbuf[10];
snprintf(tbuf, sizeof(tbuf), "%02u:%02u", (unsigned)(curSec / 60), (unsigned)(curSec % 60));
if (audioPaused) {
canvas.fillRect(12, 26, 3, 9, WA_GOLD_HI);
canvas.fillRect(17, 26, 3, 9, WA_GOLD_HI);
} else if (localMounted() && !mp3Tracks.empty()) {
canvas.fillTriangle(12, 25, 12, 35, 20, 30, WA_LCD_GRN);
} else {
canvas.fillRect(12, 26, 8, 8, TFT_RED);
}
canvas.setFont(&fonts::DejaVu24);
canvas.setTextDatum(MR_DATUM);
canvas.setTextColor(WA_LCD_GRN);
canvas.drawString(tbuf, 99, 34);
const int sx0 = 11, syBot = 70, maxH = 18;
for (int i = 0; i < 16; i++) {
float base = (i < 8) ? vuSmoothL : vuSmoothR;
float shape = 0.55f + 0.45f * sinf(i * 0.7f + millis() * 0.008f);
int h = audioPaused ? 1 : (int)roundf(constrain(base * shape, 0.0f, 1.0f) * maxH);
for (int py = 0; py < h; py += 2) {
uint16_t c = (py < 8) ? WA_LCD_GRN : (py < 14 ? TFT_YELLOW : TFT_RED);
canvas.fillRect(sx0 + i * 5 + 1, syBot - py - 2, 4, 2, c);
}
}
}
void drawWinampMarquee() {
drawBevelBox(108, 20, 205, 22, WA_LCD_BG, true);
String marq;
if (!localMounted()) marq = activeLocalUsb ? "USB флешка не найдена!" : "microSD карта не найдена!";
else if (mp3Tracks.empty()) marq = "Нет MP3 файлов на карте";
else {
String disp = (streamRawTitle.length() > 0) ? streamRawTitle : mp3Tracks[currentMp3].displayName;
marq = String(currentMp3 + 1) + ". " + disp;
}
setRussianFont(16);
canvas.setTextDatum(ML_DATUM);
canvas.setTextColor(WA_LCD_GRN);
canvas.setClipRect(111, 22, 199, 18);
String cleanMarq = sanitizeForTft(marq);
int tw = canvas.textWidth(cleanMarq);
if (tw > 199) {
  int cycle = tw + 36;
  int x1 = 111 - (marqueeOffset % cycle);
  canvas.drawString(cleanMarq, x1, 31);
  if (x1 + cycle < 111 + 199) canvas.drawString(cleanMarq, x1 + cycle, 31);
} else canvas.drawString(cleanMarq, 111, 31);
canvas.clearClipRect();
}
void drawWinampProgressBar() {
drawBevelBox(7, 88, 306, 11, WA_BG_DARK, true);
uint32_t curSec = audio.getAudioCurrentTime();
uint32_t durSec = audio.getAudioFileDuration();
int knobX = 9;
if (durSec > 0) {
float p = constrain((float)curSec / (float)durSec, 0.0f, 1.0f);
knobX = 9 + (int)(p * (302 - 22));
if (knobX > 10) canvas.fillRect(9, 91, knobX - 9, 5, 0x04A2);
}
drawBevelBox(knobX, 89, 22, 9, WA_GOLD_HI, false);
canvas.drawFastVLine(knobX + 10, 91, 5, WA_GOLD_LO);
canvas.drawFastVLine(knobX + 12, 91, 5, WA_GOLD_LO);
}
void drawWinampTransportButton(int x, int y, int w, int h, int kind, bool active = false) {
drawBevelBox(x, y, w, h, active ? 0x9EF3 : WA_BTN_FACE, active);
uint16_t ic = active ? 0x0260 : 0x1082;
int cx = x + w / 2, cy = y + h / 2;
switch (kind) {
case 0:
canvas.fillRect(cx - 5, cy - 3, 2, 7, ic);
canvas.fillTriangle(cx - 2, cy, cx + 4, cy - 3, cx + 4, cy + 3, ic);
break;
case 1:
canvas.fillTriangle(cx - 3, cy - 4, cx - 3, cy + 4, cx + 4, cy, ic);
break;
case 2:
canvas.fillRect(cx - 4, cy - 3, 3, 7, ic);
canvas.fillRect(cx + 1, cy - 3, 3, 7, ic);
break;
case 3:
canvas.fillRect(cx - 3, cy - 3, 7, 7, ic);
break;
case 4:
canvas.fillTriangle(cx - 4, cy - 3, cx - 4, cy + 3, cx + 2, cy, ic);
canvas.fillRect(cx + 3, cy - 3, 2, 7, ic);
break;
}
}
void renderWinampFullScreen(const char* hmBuf) {
if (activeSourceSkin() != SOURCE_SKIN_CURRENT) {
drawConfiguredPlayerSkin(hmBuf);
return;
}
canvas.fillScreen(WA_BG_DARK);
drawWinampTitlebar(0, "WINAMP", hmBuf);
drawBevelBox(0, 14, 320, 111, WA_BG_MID, false);
drawWinampLcdBox();
drawWinampMarquee();
uint32_t br = streamBitrateKbps;
uint32_t liveBr = audio.getBitRate();
if (liveBr >= 1000) br = liveBr / 1000;
uint32_t sr = audio.getSampleRate();
if (sr == 0) sr = streamSampleRate;
drawBevelBox(108, 46, 30, 14, WA_LCD_BG, true);
drawBevelBox(168, 46, 26, 14, WA_LCD_BG, true);
canvas.setFont(&fonts::DejaVu12);
canvas.setTextDatum(MC_DATUM);
canvas.setTextColor(WA_LCD_GRN);
canvas.drawString(br > 0 ? String(br) : "---", 123, 53);
canvas.drawString(sr > 0 ? String(sr / 1000) : "--", 181, 53);
canvas.setTextDatum(ML_DATUM);
canvas.setTextColor(0xCE79);
canvas.drawString("kbps", 141, 53);
canvas.drawString("kHz", 197, 53);
canvas.setTextDatum(MR_DATUM);
canvas.setTextColor(WA_LCD_DIM);
canvas.drawString("MONO", 264, 53);
canvas.setTextColor(WA_LCD_GRN);
canvas.drawString("STEREO", 312, 53);
drawBevelBox(108, 65, 134, 14, WA_BG_DARK, true);
int volFill = map(volume, 0, 21, 0, 130);
for (int x = 0; x < volFill; x += 2) {
float t = (float)x / 130.0f;
uint16_t c = (t < 0.55f) ? lerpColor565(WA_LCD_GRN, TFT_YELLOW, t / 0.55f)
: lerpColor565(TFT_YELLOW, TFT_RED, (t - 0.55f) / 0.45f);
canvas.fillRect(110 + x, 67, 2, 10, c);
}
int vKnobX = 110 + constrain(volFill - 6, 0, 118);
drawBevelBox(vKnobX, 66, 12, 12, WA_BTN_FACE, false);
canvas.setFont(&fonts::DejaVu12);
canvas.setTextDatum(MR_DATUM);
canvas.setTextColor(WA_GOLD_HI);
String cntStr = mp3Tracks.empty() ? "0/0" : (String(currentMp3 + 1) + "/" + String(mp3Tracks.size()));
canvas.drawString(cntStr, 312, 72);
if (isCurrentItemFav()) drawMiniStarIcon(248, 66, 0xFE60);
drawWinampProgressBar();
bool playingNow = (localMounted() && !mp3Tracks.empty() && !audioPaused);
drawWinampTransportButton(7,   103, 26, 17, 0, false);
drawWinampTransportButton(35,  103, 26, 17, 1, playingNow);
drawWinampTransportButton(63,  103, 26, 17, 2, audioPaused);
drawWinampTransportButton(91,  103, 26, 17, 3, mp3Tracks.empty());
drawWinampTransportButton(119, 103, 26, 17, 4, false);
uint32_t curSec = audio.getAudioCurrentTime();
uint32_t durSec = audio.getAudioFileDuration();
char durBuf[20];
if (durSec > 0) {
snprintf(durBuf, sizeof(durBuf), "%02u:%02u/%02u:%02u",
(unsigned)(curSec / 60), (unsigned)(curSec % 60),
(unsigned)(durSec / 60), (unsigned)(durSec % 60));
} else {
snprintf(durBuf, sizeof(durBuf), "VOL %d%%", (volume * 100 + 10) / 21);
}
canvas.setFont(&fonts::DejaVu12);
canvas.setTextDatum(ML_DATUM);
canvas.setTextColor(COL_ICE);
canvas.drawString(durBuf, 154, 112);
uint16_t waTempCol = tempColor();
int waTempW = measureTempGraphicWidth();
int waTempX = 312 - waTempW;
drawWeatherIcon(waTempX - 20, 104, weatherCode);
drawTempGraphic(waTempX, 112, waTempCol);
drawWinampTitlebar(125, "ALBUM ART");
drawBevelBox(0, 139, 320, 101, WA_BG_MID, false);
if (LGFX_Sprite* covSpr = activeCoverSpritePtr()) {
covSpr->pushSprite(&canvas, WA_COVER_X, WA_COVER_Y);
canvas.drawRect(WA_COVER_X - 1, WA_COVER_Y - 1, COVER_SIZE + 2, COVER_SIZE + 2, WA_BEVEL_HI);
} else {
drawRetroCover(WA_COVER_X, WA_COVER_Y, COVER_SIZE, 1);
}
drawBevelBox(110, 141, 203, 94, WA_LCD_BG, true);
canvas.setClipRect(114, 144, 195, 88);
canvas.setTextDatum(TL_DATUM);
if (!localMounted()) {
setRussianFont(16);
canvas.setTextColor(TFT_RED);
canvas.drawString(activeLocalUsb ? "Вставьте USB флешку" : "Вставьте microSD", 116, 154);
canvas.setTextColor(0xCE79);
if (activeLocalUsb) {
canvas.drawString("USB D-:19  D+:20", 116, 178);
canvas.drawString("FAT16/FAT32, OTG Host", 116, 198);
} else {
canvas.drawString("CS:39 SCK:40", 116, 178);
canvas.drawString("MOSI:41 MISO:42", 116, 198);
}
} else if (mp3Tracks.empty()) {
setRussianFont(16);
canvas.setTextColor(WA_GOLD_HI);
if (!sdBrowseFolders.empty()) {
canvas.drawString("Нажмите Ввод", 116, 154);
canvas.setTextColor(WA_LCD_GRN);
canvas.drawString("Папок: " + String(sdBrowseFolders.size()), 116, 180);
canvas.setTextColor(0xCE79);
canvas.drawString("Выбор папки / Mix", 116, 202);
} else {
canvas.drawString("MP3 не найдены", 116, 158);
canvas.setTextColor(0xCE79);
canvas.drawString("Запишите .mp3", 116, 184);
canvas.drawString("на microSD карту", 116, 204);
}
} else {
String tTitle = (trackName.length() > 0) ? sanitizeForTft(trackName) : sanitizeForTft(mp3Tracks[currentMp3].displayName);
setRussianFont(16);
canvas.setTextColor(TFT_WHITE);
canvas.setTextWrap(true);
canvas.setCursor(116, 146);
canvas.print(tTitle);
canvas.setTextWrap(false);
if (trackArtist.length() > 0) {
canvas.setTextColor(WA_GOLD_HI);
canvas.drawString(sanitizeForTft(trackArtist), 116, 182);
}
String subInfo = (trackAlbum.length() > 0)
? sanitizeForTft(trackAlbum)
: (sdCurTrackFolder.length() > 0 ? sanitizeForTft(sdCurTrackFolder) : sanitizeForTft(sdPlayTitle));
if (sdPlayIsMix || sdShuffle) subInfo = "[RND] " + subInfo;
if (subInfo.length() > 0) {
canvas.setTextColor(COL_ICE);
canvas.drawString(subInfo, 116, 200);
}
canvas.setFont(&fonts::DejaVu12);
canvas.setTextColor(0x4A69);
canvas.drawString("HOLD UP/DN:TRACK  OK:DIR", 116, 220);
}
canvas.clearClipRect();
drawToastOverlay();
canvas.pushSprite(0, 0);
}
// --- Экран загрузки Wi-Fi: фирменный значок «Радио Wiнегрет» (W + вилка + бегущие волны) ---
void drawWiFiBootIcon(int cx, int y, int activeBars, uint16_t color) {
  const int boxW = 92, boxH = 66;
  const int bx = cx - boxW / 2;
  const int by = max(4, y - 10);
  const uint16_t bgCol   = 0x0862;
  const uint16_t cream   = 0xF7BE;
  const uint16_t waveCol = (color == TFT_RED) ? TFT_RED : ((color == 0x2F50) ? 0x2F50 : 0xFCA4);
  const uint16_t dimCol  = (color == 0x2F50) ? 0x1225 : 0x41C2;
  canvas.fillRoundRect(bx, by, boxW, boxH, 11, bgCol);
  canvas.drawRoundRect(bx, by, boxW, boxH, 11, waveCol);
  canvas.drawRoundRect(bx + 1, by + 1, boxW - 2, boxH - 2, 10, waveCol);

  // activeBars: 1..4 -> 0..3 активных дуги (при подключении 4 = все 3 дуги)
  int waveLvl = (activeBars >= 4) ? 3 : (activeBars % 4);
  drawWinegretWaves(canvas, bx + 62, by + 27, 0.84f, waveLvl, waveCol, dimCol);
  drawWinegretFork(canvas, bx + 62, by + 25, 0.82f, cream);

  canvas.setFont(&fonts::DejaVu24);
  canvas.setTextDatum(MC_DATUM);
  canvas.setTextColor(cream);
  canvas.drawString("W", bx + 27, by + 38);
}
String wifiStatusText(wl_status_t st) {
switch (st) {
case WL_NO_SSID_AVAIL:   return "Сеть не найдена (нужен 2.4 ГГц)";
case WL_CONNECT_FAILED:  return "Ошибка пароля / доступа";
case WL_CONNECTION_LOST: return "Связь прервана";
case WL_DISCONNECTED:    return "Ожидание ответа роутера...";
default:                 return "Подключение к сети...";
}
}
// --- Хранение сохранённых Wi-Fi сетей в LittleFS (/wifi.txt) ---
void loadWifiCreds() {
wifiCreds.clear();
if (LittleFS.exists("/wifi.txt")) {
File f = LittleFS.open("/wifi.txt", "r");
if (f) {
while (f.available()) {
String line = f.readStringUntil('\n');
line.replace("\r", "");
if (line.length() == 0) continue;
int sep = line.indexOf('\t');
if (sep < 0) sep = line.indexOf('|');
if (sep > 0) {
String ss = line.substring(0, sep);
String pw = line.substring(sep + 1);
ss.trim();
if (ss.length() > 0) wifiCreds.push_back({ss, pw});
}
}
f.close();
}
}
String defSsid = String(WIFI_SSID);
defSsid.trim();
if (defSsid.length() > 0) {
bool found = false;
for (const auto& c : wifiCreds) {
if (c.ssid == defSsid) { found = true; break; }
}
if (!found) wifiCreds.push_back({defSsid, String(WIFI_PASS)});
}
}
void saveWifiCreds() {
File f = LittleFS.open("/wifi.txt", "w");
if (!f) return;
for (const auto& c : wifiCreds) {
f.print(c.ssid);
f.print('\t');
f.println(c.pass);
}
f.close();
}
void addOrUpdateWifiCred(const String& ssid, const String& pass) {
String s = ssid;
s.trim();
if (s.length() == 0) return;
for (size_t i = 0; i < wifiCreds.size(); i++) {
if (wifiCreds[i].ssid == s) {
wifiCreds.erase(wifiCreds.begin() + i);
break;
}
}
wifiCreds.insert(wifiCreds.begin(), {s, pass});
if (wifiCreds.size() > 10) wifiCreds.resize(10);
saveWifiCreds();
}
void drawApPortalScreen(const String& apIpStr, int clients) {
drawThemeBg(THEME_RADIO);
canvas.fillRect(0, 0, 320, 28, 0x1A6E);
canvas.drawFastHLine(0, 28, 320, MR_CYAN);
setRussianFont(16);
canvas.setTextDatum(MC_DATUM);
canvas.setTextColor(TFT_WHITE);
canvas.drawString("ТОЧКА ДОСТУПА WI-FI (AP)", 160, 14);
// Карточка с реквизитами подключения
canvas.fillRoundRect(12, 38, 296, 134, 8, 0x0948);
canvas.drawRoundRect(12, 38, 296, 134, 8, MR_CYAN);
canvas.setTextDatum(TL_DATUM);
setRussianFont(16);
canvas.setTextColor(COL_ICE);
canvas.drawString("Сеть (SSID):", 22, 48);
canvas.setTextColor(0xFE60);
canvas.drawString(String(AP_SSID), 124, 48);
canvas.setTextColor(COL_ICE);
canvas.drawString("Пароль:", 22, 76);
canvas.setTextColor(TFT_WHITE);
canvas.drawString(String(AP_PASS), 124, 76);
canvas.setTextColor(COL_ICE);
canvas.drawString("Веб-сервер:", 22, 104);
canvas.setTextColor(0x67F0);
canvas.drawString("http://" + apIpStr, 124, 104);
canvas.setTextColor(0x94B2);
String infoLine = "Клиентов: " + String(clients) + "  |  Сетей: " + String(wifiCreds.size());
canvas.drawString(infoLine, 22, 142);
canvas.setTextDatum(MC_DATUM);
canvas.setTextColor(TFT_WHITE);
if (!wifiCreds.empty()) {
canvas.drawString("Ввод: Подключиться к Wi-Fi", 160, 192);
} else {
canvas.drawString("Добавьте Wi-Fi в браузере", 160, 192);
}
canvas.setTextColor(0x7BEF);
canvas.drawString("Вниз: Пропустить (MP3 оффлайн)", 160, 218);
canvas.pushSprite(0, 0);
}
bool startWifiAp() {
if (apPortalActive) return true;
apConnectRequested = false;
WiFi.mode(WIFI_AP_STA);
if (!WiFi.softAP(AP_SSID, AP_PASS)) {
Serial.println("[WiFi AP] Не удалось запустить точку доступа");
WiFi.mode(WIFI_STA);
return false;
}
apPortalActive = true;
apNoClientsSinceMs = millis();
delay(150);
IPAddress apIP = WiFi.softAPIP();
dnsServer.start(53, "*", apIP);
setupWebServer();
Serial.printf("[WiFi AP] Поднята точка доступа: SSID=%s, PASS=%s, URL=http://%s\n",
AP_SSID, AP_PASS, apIP.toString().c_str());
return true;
}
void stopWifiAp() {
if (!apPortalActive) return;
dnsServer.stop();
WiFi.softAPdisconnect(true);
apPortalActive = false;
apConnectRequested = false;
apNoClientsSinceMs = 0;
WiFi.mode(WIFI_STA);
}
void serviceWifiAp() {
if (!apPortalActive) return;
dnsServer.processNextRequest();
unsigned long now = millis();
if (WiFi.softAPgetStationNum() > 0) {
apNoClientsSinceMs = now;
} else if (apNoClientsSinceMs == 0) {
apNoClientsSinceMs = now;
} else if (now - apNoClientsSinceMs >= AP_IDLE_TIMEOUT_MS) {
stopWifiAp();
showToast("Точка доступа выключена", false);
needFullRedraw = true;
return;
}
if (apConnectRequested && !wifiCreds.empty()) {
apConnectRequested = false;
activeWifiSsid = wifiCreds[0].ssid;
WiFi.disconnect(false);
WiFi.begin(wifiCreds[0].ssid.c_str(), wifiCreds[0].pass.c_str());
wasWifiConnected = false;
}
}
// Запуск точки доступа + веб-сервера настройки Wi-Fi (возвращает true, если нужно подключаться к STA)
bool runWifiApPortal() {
WiFi.disconnect(true);
delay(80);
if (!startWifiAp()) return false;
IPAddress apIP = WiFi.softAPIP();
String apIpStr = apIP.toString();
// Ждём отпускания кнопки Ввод, если вход был по её нажатию
unsigned long waitRel = millis();
while (btnOk.isPressedRaw() && millis() - waitRel < 1000) delay(15);
unsigned long lastDraw = 0;
bool wantConnect = false;
while (true) {
dnsServer.processNextRequest();
server.handleClient();
if (apConnectRequested && !wifiCreds.empty()) {
// Даём браузеру получить HTTP 200 OK, чисто гасим AP и перезагружаемся в свежий STA
unsigned long tFlush = millis();
while (millis() - tFlush < 350UL) {
  server.handleClient();
  delay(5);
}
stopWifiAp();
delay(150);
ESP.restart();
}
BtnEvent okEv = btnOk.pollEvent(LONG_PRESS_MS);
if ((okEv == BTN_SHORT || okEv == BTN_LONG) && !wifiCreds.empty()) {
wantConnect = true;
break;
}
BtnEvent dnEv = btnDown.pollEvent(LONG_PRESS_MS);
if (dnEv == BTN_SHORT || dnEv == BTN_LONG) {
wantConnect = false;
activeMode  = MODE_MP3;
uiState     = STATE_MP3;
break;
}
if (WiFi.softAPgetStationNum() > 0) {
apNoClientsSinceMs = millis();
} else if (millis() - apNoClientsSinceMs >= AP_IDLE_TIMEOUT_MS) {
break;
}
if (millis() - lastDraw >= 400) {
lastDraw = millis();
drawApPortalScreen(apIpStr, (int)WiFi.softAPgetStationNum());
}
delay(8);
}
stopWifiAp();
delay(120);
return wantConnect;
}
void pumpBootSound() {
if (!bootSoundActive) return;
audio.loop();
if (!audio.isRunning() || millis() >= bootSoundEndMs) {
audio.stopSong();
audio.setVolume(volume);
applyEqualizerSettings();
bootSoundActive = false;
}
}
void stopBootSound() {
if (!bootSoundActive) return;
audio.stopSong();
audio.setVolume(volume);
applyEqualizerSettings();
bootSoundActive = false;
}
void delayWithBootAudio(unsigned long ms) {
unsigned long t0 = millis();
while (millis() - t0 < ms) {
pumpBootSound();
delay(2);
}
}
void connectWiFi() {
while (true) {
// Если сетей нет (обезличенная прошивка) — сразу поднимаем точку доступа для настройки
if (wifiCreds.empty()) {
stopBootSound();
bool retry = runWifiApPortal();
if (!retry) return;
continue;
}
WiFi.mode(WIFI_STA);
WiFi.setSleep(false);
WiFi.setAutoReconnect(true);
int credIdx = 0;
activeWifiSsid = wifiCreds[credIdx].ssid;
WiFi.begin(wifiCreds[credIdx].ssid.c_str(), wifiCreds[credIdx].pass.c_str());
unsigned long startMs     = millis();
unsigned long credStartMs = startMs;
int animStep = 0;
bool openApNow = false;
bool prevOk = btnOk.isPressedRaw();
bool prevDn = btnDown.isPressedRaw();
while (WiFi.status() != WL_CONNECTED) {
unsigned long now = millis();
// Кнопка ВВОД (только новое нажатие HIGH->LOW, чтобы залипший/чужой пин не выкидывал в AP)
pumpBootSound();
bool curOk = btnOk.isPressedRaw();
bool curDn = btnDown.isPressedRaw();
if (!prevOk && curOk && (now - startMs > 450)) {
stopBootSound();
openApNow = true;
break;
}
// Кнопка ВНИЗ (только новое нажатие HIGH->LOW): пропустить Wi-Fi и перейти в оффлайн MP3
if (!prevDn && curDn && (now - startMs > 450)) {
stopBootSound();
activeMode = MODE_MP3;
uiState    = STATE_MP3;
return;
}
prevOk = curOk;
prevDn = curDn;
wl_status_t st = WiFi.status();
int elapsedSec = (int)((now - startMs) / 1000UL);
// Если текущая сеть не подключилась за 12 секунд — пробуем следующую сохранённую сеть
if (now - credStartMs >= 12000UL) {
credStartMs = now;
credIdx = (credIdx + 1) % (int)wifiCreds.size();
activeWifiSsid = wifiCreds[credIdx].ssid;
WiFi.disconnect(false);
WiFi.begin(wifiCreds[credIdx].ssid.c_str(), wifiCreds[credIdx].pass.c_str());
}
drawThemeBg(THEME_RADIO);
bool isError = (st == WL_NO_SSID_AVAIL || st == WL_CONNECT_FAILED);
drawWiFiBootIcon(160, 22, (animStep % 4), isError ? TFT_RED : 0xFCA4);
canvas.setTextDatum(MC_DATUM);
setRussianFont(16);
canvas.setTextColor(COL_ICE);
canvas.drawString("Wi-Fi: " + sanitizeForTft(activeWifiSsid), 160, 96);
String dots = "";
for (int i = 0; i <= (animStep % 3); i++) dots += ".";
canvas.setTextColor(isError ? TFT_ORANGE : TFT_WHITE);
canvas.drawString((elapsedSec < 3 ? ("Подключение" + dots) : wifiStatusText(st)), 160, 122);
canvas.setFont(&fonts::DejaVu18);
canvas.setTextColor(0x6C52);
canvas.drawString(String(elapsedSec) + " s  |  code: " + String((int)st), 160, 152);
setRussianFont(16);
canvas.setTextColor(0xFE60);
canvas.drawString("Ввод: Точка доступа (Web Wi-Fi)", 160, 190);
canvas.setTextColor(0x6C52);
canvas.drawString("Вниз: Пропустить (MP3 оффлайн)", 160, 216);
canvas.pushSprite(0, 0);
animStep++;
delayWithBootAudio(220);
}
if (openApNow) {
bool retry = runWifiApPortal();
if (!retry) return;
continue;
}
break; // Подключено!
}
wasWifiConnected = true;
drawThemeBg(THEME_RADIO);
drawWiFiBootIcon(160, 22, 4, 0x2F50);
canvas.setTextDatum(MC_DATUM);
setRussianFont(20);
canvas.setTextColor(0x67F0);
canvas.drawString("Wi-Fi подключен!", 160, 100);
canvas.setFont(&fonts::DejaVu18);
canvas.setTextColor(COL_ICE);
canvas.drawString("http://" + WiFi.localIP().toString(), 160, 132);
canvas.drawString("http://" + String(MDNS_NAME) + ".local", 160, 162);
setRussianFont(16);
canvas.setTextColor(TFT_WHITE);
canvas.drawString("Сигнал: " + String(WiFi.RSSI()) + " dBm", 160, 200);
canvas.pushSprite(0, 0);
delayWithBootAudio(1800);
stopBootSound();
}
void beginWifiConnectionBackground() {
  if (WiFi.status() == WL_CONNECTED) {
    wifiBackgroundConnect = false;
    // Let loop() run the one-time mDNS/NTP/web-server initialization.
    wasWifiConnected = false;
    return;
  }
  if (wifiCreds.empty()) {
    wifiBackgroundConnect = false; // без сохранённых сетей не открываем портал автоматически
    return;
  }
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.setAutoReconnect(true);
  wifiBackgroundCredIndex = 0;
  activeWifiSsid = wifiCreds[0].ssid;
  wifiBackgroundCredStartMs = millis();
  wifiBackgroundConnect = true;
  wasWifiConnected = false;
  WiFi.begin(wifiCreds[0].ssid.c_str(), wifiCreds[0].pass.c_str());
}

void saveStations() {
File file = LittleFS.open("/stations.txt", "w");
if (!file) return;
for (const auto& st : stations) {
String g = st.genre;
g.replace("|", " "); g.replace("\r", ""); g.replace("\n", ""); g.trim();
file.println(st.name + "|" + st.url + "|" + (st.favorite ? "1" : "0") + (g.length() ? ("|" + g) : ""));
}
file.close();
stationsVer++;
}
std::vector<int> getFilteredRadioIndices() {
  std::vector<int> out;
  out.reserve(stations.size());
  for (size_t i = 0; i < stations.size(); ++i) {
    if (radioGenreFilter.length() == 0) {
      out.push_back((int)i);
    } else if (radioGenreFilter == "__FAV__") {
      if (stations[i].favorite) out.push_back((int)i);
    } else {
      if (stations[i].genre.equalsIgnoreCase(radioGenreFilter)) out.push_back((int)i);
    }
  }
  return out;
}
String radioGenreFilterLabel() {
  if (radioGenreFilter.length() == 0) return "Все";
  if (radioGenreFilter == "__FAV__") return "★ Избр.";
  return radioGenreFilter;
}
void cycleRadioGenreFilter() {
  std::vector<String> opts;
  opts.push_back("");
  bool hasFav = false;
  for (const auto& s : stations) { if (s.favorite) { hasFav = true; break; } }
  if (hasFav) opts.push_back("__FAV__");
  for (const auto& s : stations) {
    if (s.genre.length() == 0) continue;
    bool dup = false;
    for (const auto& g : opts) { if (g.equalsIgnoreCase(s.genre)) { dup = true; break; } }
    if (!dup) opts.push_back(s.genre);
  }
  int cur = 0;
  for (size_t i = 0; i < opts.size(); ++i) {
    if (opts[i].equalsIgnoreCase(radioGenreFilter)) { cur = (int)i; break; }
  }
  radioGenreFilter = opts[(cur + 1) % opts.size()];
}
bool hasStationUrl(const String& url) {
for (const auto& st : stations) if (st.url == url) return true;
return false;
}
void loadStations() {
stations.clear();
if (LittleFS.exists("/stations.txt")) {
File file = LittleFS.open("/stations.txt", "r");
if (file) { // FIX: проверка валидности File перед чтением
while (file.available()) {
String line = file.readStringUntil('\n');
line.trim();
int sep1 = line.indexOf('|');
if (sep1 > 0) {
String name = line.substring(0, sep1);
String rest = line.substring(sep1 + 1);
int sep2 = rest.indexOf('|');
String url = (sep2 > 0) ? rest.substring(0, sep2) : rest;
bool fav   = false;
String genre = "";
if (sep2 > 0) {
  String tail = rest.substring(sep2 + 1);
  int sep3 = tail.indexOf('|');
  if (sep3 >= 0) {
    fav = (tail.substring(0, sep3).toInt() == 1);
    genre = tail.substring(sep3 + 1);
    genre.trim();
  } else {
    fav = (tail.toInt() == 1);
  }
}
stations.push_back({name, url, fav, genre});
}
}
file.close();
}
}
stationsVer++;
if (stations.empty() || !LittleFS.exists("/defaults_v3")) {
bool changed = false;
for (size_t i = 0; i < DEFAULT_STATIONS_COUNT; i++) {
if (!hasStationUrl(DEFAULT_STATIONS[i].url)) {
stations.push_back({DEFAULT_STATIONS[i].name, DEFAULT_STATIONS[i].url, false});
changed = true;
}
}
if (changed) saveStations();
File marker = LittleFS.open("/defaults_v3", "w");
if (marker) { marker.println("ok"); marker.close(); }
}
// Гарантируем, что избранные станции всегда находятся вверху списка
std::stable_partition(stations.begin(), stations.end(), [](const Station& st) {
return st.favorite;
});
}
// Добавить станцию в избранное и переместить в самый верх списка (индекс 0)
int addStationToFavorites(int idx) {
if (idx < 0 || idx >= (int)stations.size()) return -1;
String playingUrl = (!stations.empty() && currentStation >= 0 && currentStation < (int)stations.size())
? stations[currentStation].url : "";
Station st = stations[idx];
st.favorite = true;
stations.erase(stations.begin() + idx);
stations.insert(stations.begin(), st);
if (playingUrl.length() > 0) {
for (size_t i = 0; i < stations.size(); i++) {
if (stations[i].url == playingUrl) { currentStation = (int)i; break; }
}
}
saveStations();
needFullRedraw = true;
return 0;
}
// Убрать станцию из избранного и опустить сразу под блок избранных
int removeStationFromFavorites(int idx) {
if (idx < 0 || idx >= (int)stations.size()) return -1;
if (!stations[idx].favorite) return idx;
String playingUrl = (!stations.empty() && currentStation >= 0 && currentStation < (int)stations.size())
? stations[currentStation].url : "";
Station st = stations[idx];
st.favorite = false;
stations.erase(stations.begin() + idx);
size_t insertPos = 0;
while (insertPos < stations.size() && stations[insertPos].favorite) insertPos++;
stations.insert(stations.begin() + insertPos, st);
if (playingUrl.length() > 0) {
for (size_t i = 0; i < stations.size(); i++) {
if (stations[i].url == playingUrl) { currentStation = (int)i; break; }
}
}
saveStations();
needFullRedraw = true;
return (int)insertPos;
}
// Полностью удалить станцию из памяти (LittleFS)
void deleteStationAt(int idx, bool keepMenuOpen, bool deferPlay) {
if (idx < 0 || idx >= (int)stations.size()) return;
bool wasPlaying = (idx == currentStation);
stations.erase(stations.begin() + idx);
saveStations();
if (stations.empty()) {
currentStation = 0;
menuCursor = 0;
if (activeMode == MODE_RADIO) {
audio.stopSong();
cancelCoverArt();
trackName = "";
trackArtist = "";
streamRawTitle = "";
}
if (uiState == STATE_RADIO_MENU || uiState == STATE_RADIO_ACTION) uiState = STATE_RADIO;
} else {
if (idx < currentStation) {
currentStation--;
} else if (wasPlaying) {
if (currentStation >= (int)stations.size()) currentStation = 0;
if (activeMode == MODE_RADIO && uiState != STATE_STANDBY) {
if (deferPlay) {
  pendingRadioPlayIdx = currentStation;
  pendingRadioKeepMenu = keepMenuOpen;
} else {
  playStation(currentStation);
  if (keepMenuOpen) {
    uiState = STATE_RADIO_MENU;
    menuLastActivity = millis();
  }
}
}
}
menuCursor = constrain(idx, 0, (int)stations.size() - 1);
}
needFullRedraw = true;
}
// --- Переключение режимов и воспроизведение ---
void playStation(int index) {
if (radioRec.active) radioRec.stop();
activeMode    = MODE_RADIO;
uiState       = STATE_RADIO;
audioPaused   = false;
mp3EofPending = false;
ymEofPending  = false;
mrEofPending  = false;
isScreenDimmed = false;
tft.setBrightness(activeBrightness);
if (stations.empty()) {
audio.stopSong();
needFullRedraw = true;
return;
}
if (index < 0) index = stations.size() - 1;
if (index >= (int)stations.size()) index = 0;
cancelCoverArt();
currentStation    = index;
saveLastRadioPlayback();
if (stations[currentStation].url.length() > 0) {
  loadStationLogoToCover(stations[currentStation].url);
}
streamStationName = stations[currentStation].name;
radioCoverFallbackAtMs = millis() + 12000UL;
streamIcyDesc     = "";
streamRawTitle    = "";
trackArtist       = "";
trackName         = "Подключение...";
trackAlbum        = "";
streamCodec       = "";
streamBitrateKbps = 0;
streamSampleRate  = 0;
vuTargetL = vuTargetR = vuPeakTargetL = vuPeakTargetR = 0.0f;
vuSmoothL = vuSmoothR = vuPeakL = vuPeakR = 0.0f;
bufPercent = 0;
marqueeOffset = 0;
audio.stopSong();
resetRadioWatchdog(true);
if (WiFi.status() == WL_CONNECTED) {
  String stUrl = stations[currentStation].url;
  stUrl.trim();
  if (stUrl.startsWith("http://") || stUrl.startsWith("https://")) {
    audio.connecttohost(stUrl.c_str());
  } else {
    radioDeadStopped = true;
    trackName = "Неверный URL";
  }
}
needFullRedraw = true;
}

static void togglePlaybackPause() {
  if (uiState == STATE_STANDBY) return;
  if (activeMode == MODE_STAROE && staroeSource.playingArchive) saveCurrentStaroeProgressSafe();
  else if (activeMode == MODE_LBOOK) saveCurrentLbookProgressSafe();
  else if (activeMode == MODE_PODCAST) saveCurrentPodcastProgressSafe();
  audio.pauseResume();
  audioPaused = !audioPaused;
  radioNextRetryMs = 0;
  radioDeadStopped = false;
  radioLastAudioActiveMs = millis();
  radioConnectStartMs = millis();
  if (audioPaused) {
    vuTargetL = vuTargetR = vuPeakTargetL = vuPeakTargetR = 0.0f;
    vuSmoothL = vuSmoothR = vuPeakL = vuPeakR = 0.0f;
    vuLastEventMs = 0;
    showToast("Пауза", false);
  } else {
    showToast("Воспроизведение", true);
  }
  needFullRedraw = true;
}
void serviceRadioCoverFallback() {
if (activeMode != MODE_RADIO || uiState == STATE_STANDBY ||
    WiFi.status() != WL_CONNECTED || stations.empty() ||
    currentStation < 0 || currentStation >= (int)stations.size() ||
    isCoverDisabledForCurrentMode() ||
    radioCoverFallbackAtMs == 0 ||
    (long)(millis() - radioCoverFallbackAtMs) < 0) return;
if (hasCoverArt) {
  radioCoverFallbackAtMs = 0;
  return;
}
bool requestActive = false;
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
requestActive = coverReqPending || coverJpgReady || coverRequestInFlight;
if (netMutex) xSemaphoreGive(netMutex);
radioCoverFallbackAtMs = millis() + 300000UL;
if (!requestActive) {
  requestCoverArt("", stations[currentStation].name, true);
}
}
void enterYandexMode() {
activeMode    = MODE_YANDEX;
uiState       = STATE_YANDEX;
audioPaused   = false;
mp3EofPending = false;
ymEofPending  = false;
mrEofPending  = false;
ymConsecutiveFails = 0;
isScreenDimmed = false;
tft.setBrightness(activeBrightness);
audio.stopSong();
cancelCoverArt();
streamCodec       = "";
streamBitrateKbps = 0;
streamSampleRate  = 0;
vuTargetL = vuTargetR = vuPeakTargetL = vuPeakTargetR = 0.0f;
vuSmoothL = vuSmoothR = vuPeakL = vuPeakR = 0.0f;
bufPercent        = 0;
marqueeOffset     = 0;
if (!ym.hasToken()) {
trackName = "";
trackArtist = "";
trackAlbum = "";
streamRawTitle = "";
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
ymStatusText = "Укажите токен на radio.local";
if (netMutex) xSemaphoreGive(netMutex);
needFullRedraw = true;
return;
}
bool needSelect = true;
int  srcIdxCopy = 0;
int  trIdxCopy  = -1;
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
needSelect = (ym.queue.empty() || ymTrackIdx < 0 || ymTrackIdx >= (int)ym.queue.size());
srcIdxCopy = ymSourceIdx;
trIdxCopy  = ymTrackIdx;
if (netMutex) xSemaphoreGive(netMutex);
if (startupRestoreYandexPending) srcIdxCopy = lastYmSourceIndex;
if (needSelect) {
trackName = "";
trackArtist = "";
streamRawTitle = "";
queueYandexCmd(YM_CMD_SELECT_SOURCE, srcIdxCopy);
} else {
queueYandexCmd(YM_CMD_PLAY_INDEX, trIdxCopy);
}
needFullRedraw = true;
}
void enterMailruMode() {
activeMode    = MODE_MAILRU;
uiState       = STATE_MAILRU;
audioPaused   = false;
mp3EofPending = false;
ymEofPending  = false;
mrEofPending  = false;
mrConsecutiveFails = 0;
isScreenDimmed = false;
tft.setBrightness(activeBrightness);
audio.stopSong();
cancelCoverArt();
streamCodec       = "";
streamBitrateKbps = 0;
streamSampleRate  = 0;
trackAlbum        = "";
vuTargetL = vuTargetR = vuPeakTargetL = vuPeakTargetR = 0.0f;
vuSmoothL = vuSmoothR = vuPeakL = vuPeakR = 0.0f;
bufPercent        = 0;
marqueeOffset     = 0;
if (!mr.hasLink()) {
trackName = "";
trackArtist = "";
streamRawTitle = "";
mrStatusText = "Укажите ссылку на radio.local";
needFullRedraw = true;
return;
}
if (startupRestoreMailruPending) {
startupRestoreMailruPending = false;
queueMailruCmd(MR_CMD_RESTORE_PLAYBACK, 0);
} else if (mr.hasPlayTracks()) {
if (mrTrackIdx < 0 || mrTrackIdx >= (int)mr.playCount()) mrTrackIdx = 0;
queueMailruCmd(MR_CMD_RESUME_PLAY, mrTrackIdx);
} else if (!mr.browseLoaded) {
trackName = "";
trackArtist = "";
streamRawTitle = "";
queueMailruCmd(MR_CMD_LOAD_ROOT, 0);
} else if (mr.browseTrackCount() > 0) {
queueMailruCmd(MR_CMD_PLAY_BROWSE, 0);
} else {
// Корень уже загружен, в нём только папки — сразу показываем файловый менеджер
uiState = STATE_MAILRU_MENU;
menuCursor = 0;
menuLastActivity = millis();
}
needFullRedraw = true;
}
void enterBookMode() {
activeMode    = MODE_BOOK;
uiState       = STATE_BOOK;
audioPaused   = false;
mp3EofPending = false;
ymEofPending  = false;
mrEofPending  = false;
bookEofPending = false;
isScreenDimmed = false;
tft.setBrightness(activeBrightness);
audio.stopSong();
cancelCoverArt();
streamCodec       = "";
streamBitrateKbps = 0;
streamSampleRate  = 0;
trackAlbum        = "";
trackName         = "";
trackArtist       = "";
streamRawTitle    = "";
vuTargetL = vuTargetR = vuPeakTargetL = vuPeakTargetR = 0.0f;
vuSmoothL = vuSmoothR = vuPeakL = vuPeakR = 0.0f;
bufPercent = 0;
marqueeOffset = 0;

bookScreen = BOOK_SCR_PLAYER;
streamStationName = "Книга в ухе";
if (bookSource.hasChapters()) {
  bookPlayCurrentChapter(bookSource.getSavedBytePos());
} else if (!bookSource.getBookshelf().empty()) {
  // Автоматически подгружаем в фоне последнюю книгу с полки
  queueBookCmd(BOOK_CMD_OPEN_PLAY, bookSource.getBookshelf()[0].url);
} else {
  trackName = "";
  trackArtist = "";
  streamRawTitle = "";
}
needFullRedraw = true;
}
// Запуск текущей главы книги через аудиодвижок (прямой URL).
void bookPlayCurrentChapter(uint32_t resumeBytePos) {
const BookChapter* ch = bookSource.getCurrentChapter();
if (!ch) return;
audio.stopSong();
audioPaused = false;
bookEofPending = false;
trackName = ch->title;
trackArtist = bookSource.getBookTitle();
streamRawTitle = bookSource.getBookTitle();
streamStationName = "Книга в ухе";
Serial.printf("[Book] play ch#%d/%d: %s\n  url=%s\n",
  bookSource.getCurrentIndex() + 1,
  (int)bookSource.getChapterCount(),
  ch->title.c_str(), ch->url.c_str());
bool started = audio.connecttohost(ch->url.c_str(), "", "");
if (!started && bookSource.getBookUrl().length() > 10) {
  Serial.println("[Book] connecttohost failed -> refresh book in background");
  queueBookCmd(BOOK_CMD_OPEN_PLAY, bookSource.getBookUrl());
  return;
}
String coverUrl = bookSource.getBookCoverUrl();
if (coverUrl.length() > 10) {
  if (coverUrl != currentCoverUrl && coverUrl != pendingCoverUrl) {
    requestDirectCoverUrl(coverUrl, bookSource.getBookAuthor(), bookSource.getBookTitle());
  }
} else {
  requestCoverArt("", "");
}
bookResumePos = resumeBytePos; // применим setAudioFilePosition после старта потока
bookResumeWaitStartMs = (resumeBytePos > 0) ? millis() : 0;
// Новая глава — сброс «сторожа» позиции.
bookWatchPos = resumeBytePos;
bookWatchLastPos = resumeBytePos;
bookWatchLastMs = 0;
bookRestorePos = 0;
bookRestoreStartMs = 0;
needFullRedraw = true;
}
// Нормализация ссылки на книгу: мобильный домен m.knigavuhe.org и www.
// приводятся к основному https://knigavuhe.org/...
String normalizeBookUrl(String url) {
  url.trim();
  int hashPos = url.indexOf('#');
  if (hashPos >= 0) url = url.substring(0, hashPos);
  int qPos = url.indexOf('?');
  if (qPos >= 0) url = url.substring(0, qPos);
  url.replace("://m.knigavuhe.org", "://knigavuhe.org");
  url.replace("://www.knigavuhe.org", "://knigavuhe.org");
  if (url.length() > 0 && url.startsWith("knigavuhe.")) url = "https://" + url;
  if (url.length() > 0 && url.startsWith("/book/")) url = "https://knigavuhe.org" + url;
  if (url.length() > 10 && !url.endsWith("/")) url += "/";
  return url;
}
// Поставить фоновую загрузку книги в netBackgroundTask (без блокировки loop/WebServer)
void queueBookCmd(int cmdInt, const String& rawUrl, int chapterIdx) {
  BookCmdType cmd = (BookCmdType)cmdInt;
  if (cmd == BOOK_CMD_SEARCH) {
    String q = rawUrl;
    q.trim();
    if (q.length() < 2) return;
    if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
    bookSearchBusy     = true;
    bookSearchQuery    = "";
    bookSearchErr      = "";
    bookSearchResults.clear();
    bookPendingCmd     = BOOK_CMD_SEARCH;
    bookPendingUrl     = q;
    bookPendingChapter = -1;
    if (netMutex) xSemaphoreGive(netMutex);
    return;
  }
  String url = normalizeBookUrl(rawUrl);
  if (url.length() == 0) return;

  if (cmd == BOOK_CMD_FETCH_CHAPTERS) {
    if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
    bookChaptersBusy   = true;
    bookPendingCmd     = BOOK_CMD_FETCH_CHAPTERS;
    bookPendingUrl     = url;
    bookPendingChapter = -1;
    if (netMutex) xSemaphoreGive(netMutex);
    return;
  }

  audio.stopSong();
  cancelCoverArt();
  audioPaused = false;
  bookEofPending = false;
  if (cmd == BOOK_CMD_OPEN_PLAY || cmd == BOOK_CMD_PLAY_CHAPTER) {
    activeMode = MODE_BOOK;
    uiState    = STATE_BOOK;
    bookScreen = BOOK_SCR_PLAYER;
    saveLastPlaybackCommon(MODE_BOOK);
  }
  if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
  bookCmdGen++;
  bookBusy           = true;
  bookResultReady    = false;
  bookStatusText     = "Загрузка книги...";
  bookPendingCmd     = cmd;
  bookPendingUrl     = url;
  bookPendingChapter = chapterIdx;
  if (netMutex) xSemaphoreGive(netMutex);
  needFullRedraw = true;
}
void processBookReady() {
  bool ready = false, ok = false;
  BookCmdType act = BOOK_CMD_NONE;
  String url, err;
  if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
  if (bookResultReady) {
    ready           = true;
    ok              = bookResultOk;
    act             = bookResultAction;
    url             = bookResultUrl;
    err             = bookResultErr;
    bookResultReady = false;
  }
  if (netMutex) xSemaphoreGive(netMutex);
  if (!ready) return;

  if (!ok) {
    showToast(err.length() ? err : "Ошибка загрузки книги", false);
    needFullRedraw = true;
    return;
  }
  if (act == BOOK_CMD_OPEN_PLAY) {
    bookScreen = BOOK_SCR_PLAYER;
    uiState    = STATE_BOOK;
    bookPlayCurrentChapter(bookSource.getSavedBytePos());
  } else if (act == BOOK_CMD_PLAY_CHAPTER) {
    bookScreen = BOOK_SCR_PLAYER;
    uiState    = STATE_BOOK;
    bookPlayCurrentChapter(0);
  } else if (act == BOOK_CMD_OPEN_CARD) {
    bookCardUrl           = url;
    bookCardChapterCursor = max(0, bookSource.getCurrentIndex());
    bookScreen            = BOOK_SCR_CARD;
    bookMenuCursor        = bookCardChapterCursor;
    uiState               = STATE_BOOK_CHAPTERS;
    String coverUrl       = bookSource.getBookCoverUrl();
    if (coverUrl.length() > 10) {
      requestDirectCoverUrl(coverUrl, bookSource.getBookAuthor(), bookSource.getBookTitle());
    }
    needFullRedraw = true;
  }
}
void saveCurrentPodcastProgressSafe() {
  if (activeMode != MODE_PODCAST || !podcastSource.hasEpisodes()) return;
  if (podResumePos > 0) {
    podcastSource.saveProgress(podResumePos);
    return;
  }
  if (!audio.isRunning()) return;
  uint32_t pos = audio.getAudioFilePosition();
  if (pos > 0) podcastSource.saveProgress(pos);
}
void queuePodcastCmd(int cmd, const String& argStr, int epIdx) {
  if (!netMutex) return;
  xSemaphoreTake(netMutex, portMAX_DELAY);
  if (cmd == (int)POD_CMD_SEARCH) {
    podPendingCmd = POD_CMD_SEARCH;
    podPendingArg = argStr;
    podPendingEp  = -1;
    podSearchBusy = true;
    podSearchErr  = "";
  } else {
    podCmdGen++;
    podPendingCmd = (PodCmdType)cmd;
    podPendingArg = argStr;
    podPendingEp  = epIdx;
    podBusy       = true;
    podResultReady = false;
  }
  xSemaphoreGive(netMutex);
  needFullRedraw = true;
}
void podcastPlayCurrentEpisode(uint32_t resumeBytePos) {
  const PodcastEpisode* ep = podcastSource.getCurrentEpisode();
  if (!ep || ep->url.length() < 8) return;
  if (uiState == STATE_STANDBY) saveStandbySettings(false);
  isScreenDimmed = false;
  tft.setBrightness(activeBrightness);
  if (!ampIsOn && !ampManualMute) scheduleAmpOn(AMP_ON_DELAY_MS);
  audio.stopSong();
  audio.setVolume(volume);
  audioPaused = false;
  podEofPending = false;
  trackName = ep->title;
  trackArtist = podcastSource.getTitle();
  streamRawTitle = podcastSource.getTitle() + " — " + ep->title;
  streamStationName = "Подкасты";
  Serial.printf("[Podcast] play ep#%d/%d: %s (resume=%u)\n",
                podcastSource.getCurrentIndex() + 1, (int)podcastSource.getEpisodeCount(),
                ep->title.c_str(), (unsigned)resumeBytePos);
  audio.connecttohost(ep->url.c_str());
  podResumePos = resumeBytePos;
  podResumeWaitStartMs = (resumeBytePos > 0) ? millis() : 0;
  podResumeRetryAtMs = 0;
  podSaveSoonAtMs = 0;
  needFullRedraw = true;
}
void enterPodcastMode() {
  activeMode    = MODE_PODCAST;
  uiState       = STATE_PODCAST;
  audioPaused   = false;
  podEofPending = false;
  isScreenDimmed = false;
  tft.setBrightness(activeBrightness);
  saveLastPlaybackCommon(MODE_PODCAST);
  audio.stopSong();
  cancelCoverArt();
  if (podcastSource.hasEpisodes()) {
    podcastPlayCurrentEpisode(podcastSource.getSavedBytePos());
  } else if (!podcastSource.getSubs().empty()) {
    const auto& top = podcastSource.getSubs()[0];
    trackName = "Загрузка RSS...";
    trackArtist = top.title;
    streamRawTitle = top.title;
    queuePodcastCmd(POD_CMD_OPEN_PLAY, top.feedUrl, -1);
  } else {
    trackName = "";
    trackArtist = "";
    streamRawTitle = "";
  }
  needFullRedraw = true;
}
void servicePodcastResult() {
  if (!netMutex || !podResultReady) return;
  bool ok = false;
  PodCmdType act = POD_CMD_NONE;
  String err;
  xSemaphoreTake(netMutex, portMAX_DELAY);
  if (podResultReady) {
    ok = podResultOk;
    act = podResultAction;
    err = podResultErr;
    podResultReady = false;
  }
  xSemaphoreGive(netMutex);
  if (!ok) {
    showToast(err.length() ? err : "Ошибка загрузки подкаста", false);
    needFullRedraw = true;
    return;
  }
  if (activeMode == MODE_PODCAST && uiState != STATE_STANDBY) {
    if (act == POD_CMD_OPEN_PLAY) {
      uiState = STATE_PODCAST;
      podcastPlayCurrentEpisode(podcastSource.getSavedBytePos());
    } else if (act == POD_CMD_PLAY_EPISODE) {
      uiState = STATE_PODCAST;
      podcastPlayCurrentEpisode(0);
    }
  }
}
void saveCurrentLbookProgressSafe() {
  if (activeMode != MODE_LBOOK || !lbookSource.hasBook()) return;
  if (lbookResumePos > 0) {
    // Позиция восстановления ещё не успела примениться — не затираем её нулём.
    lbookSource.saveProgress(lbookResumePos);
    return;
  }
  if (!audio.isRunning()) return;
  uint32_t pos = audio.getAudioFilePosition();
  if (pos > 0) lbookSource.saveProgress(pos);
}
void enterLocalBookMode() {
  activeMode      = MODE_LBOOK;
  uiState         = STATE_LBOOK;
  audioPaused     = false;
  lbookEofPending = false;
  isScreenDimmed  = false;
  tft.setBrightness(activeBrightness);
  saveLastPlaybackCommon(MODE_LBOOK);
  audio.stopSong();
  cancelCoverArt();
  if (lbookSource.hasBook()) {
    lbookPlayCurrentChapter(lbookSource.getSavedBytePos());
  } else if (!lbookSource.getBookshelf().empty()) {
    const auto& top = lbookSource.getBookshelf()[0];
    if (top.isUsb) { if (!usbMounted) mountAndScanUSB(); } else { if (!sdMounted) mountAndScanSD(); }
    if ((top.isUsb ? usbMounted : sdMounted) && lbookSource.openBook(top.isUsb, top.path, true)) {
      lbookPlayCurrentChapter(lbookSource.getSavedBytePos());
    } else {
      trackName = top.isUsb ? "USB не подключён" : "microSD не подключена";
      trackArtist = top.title;
      streamRawTitle = top.title;
    }
  } else {
    trackName = "";
    trackArtist = "";
    streamRawTitle = "";
  }
  needFullRedraw = true;
}
void lbookPlayCurrentChapter(uint32_t resumeBytePos) {
  const LocalBookChapter* ch = lbookSource.getCurrentChapter();
  if (!ch) return;
  bool isUsb = lbookSource.isBookUsb();
  if (isUsb) { if (!usbMounted) mountAndScanUSB(); } else { if (!sdMounted) mountAndScanSD(); }
  if (!(isUsb ? usbMounted : sdMounted)) {
    showToast(isUsb ? "USB флешка не подключена" : "microSD карта не найдена", false);
    needFullRedraw = true;
    return;
  }
  if (uiState == STATE_STANDBY) saveStandbySettings(false);
  isScreenDimmed = false;
  tft.setBrightness(activeBrightness);
  if (!ampIsOn && !ampManualMute) scheduleAmpOn(AMP_ON_DELAY_MS);
  activeLocalUsb = isUsb;
  audio.stopSong();
  audio.setVolume(volume);
  usbStreamReady = false;
  audioPaused = false;
  lbookEofPending = false;
  cancelCoverArt();
  trackName = ch->title;
  trackArtist = lbookSource.getBookTitle();
  streamRawTitle = lbookSource.getBookTitle() + " — " + ch->title;
  streamStationName = isUsb ? "Аудиокниги (USB)" : "Аудиокниги (SD)";
  Serial.printf("[LBook] play %s ch#%d/%d: %s (resume=%u)\n", isUsb ? "USB" : "SD", lbookSource.getCurrentIndex() + 1, (int)lbookSource.getChapterCount(), ch->path.c_str(), (unsigned)resumeBytePos);
  bool localArt = false;
  if (isUsb) {
    audio.connecttoFS(usbAudioFS(), ch->path.c_str());
    localArt = loadLocalMp3Cover(ch->path);
    for (int step = 0; step < 48 && audio.isRunning() && !usbStreamReady; ++step) {
      uint32_t beforeFill = audio.inBufferFilled();
      audio.loop();
      if (usbStreamReady) break;
      if (usbAudioBufferedBytes() == 0 && audio.inBufferFilled() <= 4096 && audio.inBufferFilled() == beforeFill) break;
    }
  } else {
    localArt = loadLocalMp3Cover(ch->path);
    audio.connecttoFS(SD, ch->path.c_str());
  }
  if (!localArt && WiFi.status() == WL_CONNECTED) {
    requestBookCoverArt(lbookSource.getBookTitle(), lbookSource.getBookPath(), isUsb);
  }
  lbookResumePos = resumeBytePos;
  lbookResumeWaitStartMs = (resumeBytePos > 0) ? millis() : 0;
  lbookResumeRetryAtMs = 0;
  lbookSaveSoonAtMs = 0;
  needFullRedraw = true;
}
void playMp3Track(int index) {
if (radioRec.active) radioRec.stop();
activeMode    = MODE_MP3;
uiState       = STATE_MP3;
audioPaused   = false;
mp3EofPending = false;
ymEofPending  = false;
mrEofPending  = false;
isScreenDimmed = false;
tft.setBrightness(activeBrightness);
if (!localMounted()) { if(activeLocalUsb) mountAndScanUSB(); else mountAndScanSD(); }
audio.stopSong();
usbStreamReady = false;
cancelCoverArt();
vuTargetL = vuTargetR = vuPeakTargetL = vuPeakTargetR = 0.0f;
vuSmoothL = vuSmoothR = vuPeakL = vuPeakR = 0.0f;
streamCodec       = "";
streamBitrateKbps = 0;
streamSampleRate  = 0;
trackAlbum        = "";
marqueeOffset     = 0;
marqueeDir        = 1;
marqueePauseUntil = millis() + 1800;
// FIX: проверяем активный носитель (localMounted), а не только sdMounted —
// раньше USB-воспроизведение обрывалось, если microSD не вставлена
if (!localMounted() || mp3Tracks.empty()) {
trackName      = "";
trackArtist    = "";
streamRawTitle = "";
needFullRedraw = true;
return;
}
if (index < 0) index = (int)mp3Tracks.size() - 1;
if (index >= (int)mp3Tracks.size()) index = 0;
currentMp3 = index;
saveLastLocalPlayback();
const Mp3Track& tr = mp3Tracks[currentMp3];
sdCurTrackFolder = sdExtractTrackFolder(tr.path);
streamRawTitle = tr.displayName;
splitArtistAndTrack(tr.displayName, trackArtist, trackName);
bool localArt = false;
if (activeLocalUsb) {
  audio.connecttoFS(usbAudioFS(), tr.path.c_str());
  localArt = loadLocalMp3Cover(tr.path);
  // Быстро прогоняем конечный автомат заголовка/ID3 пока данные уже в буфере (read() не блокирует)
  for (int step = 0; step < 48 && audio.isRunning() && !usbStreamReady; ++step) {
    uint32_t beforeFill = audio.inBufferFilled();
    audio.loop();
    if (usbStreamReady) break;
    if (usbAudioBufferedBytes() == 0 && audio.inBufferFilled() <= 4096 && audio.inBufferFilled() == beforeFill) break;
  }
} else {
  File chk = localFS().open(tr.path.c_str(), FILE_READ);
  size_t fsz = chk ? chk.size() : 0;
  if (chk) chk.close();
  if (fsz < 128) {
    trackName = "Пустой файл (<128 Б)";
    needFullRedraw = true;
    return;
  }
  localArt = loadLocalMp3Cover(tr.path);
  audio.connecttoFS(localFS(), tr.path.c_str());
}
if (!localArt && WiFi.status() == WL_CONNECTED) requestCoverArt(trackArtist, trackName);
needFullRedraw = true;
}
// Переход к следующей сестринской папке (для режима "Автоматический переход к следующей папке").
// Открывает родительскую папку текущей, находит следующую и воспроизводит её.
// Возвращает true, если переход выполнен.
bool playNextFolder() {
  if (!localMounted() || sdPlayIsMix || sdPlayPath.length() == 0) return false;
  String parent = sdParentPath(sdPlayPath);
  if (parent.length() == 0) parent = "/";
  // Открываем родительскую папку, чтобы получить список сестринских папок
  openSdDirectory(parent);
  const int n = (int)sdBrowseFolders.size();
  if (n == 0) return false;
  // Находим текущую папку в списке
  int cur = -1;
  for (int i = 0; i < n; ++i) {
    if (sdBrowseFolders[i].fullPath == sdPlayPath) { cur = i; break; }
  }
  int next = (cur >= 0) ? (cur + 1) : 0;
  if (next >= n) return false; // это была последняя папка — зацикливаем на первую
  playSdDir(sdBrowseFolders[next].fullPath);
  return true;
}
void playNextMp3Track() {
if (!localMounted() || mp3Tracks.empty()) return;
int total = (int)mp3Tracks.size();
int nextIdx = currentMp3;
if (sdPlayIsMix) {
nextIdx = (currentMp3 + 1) % total;
if (nextIdx == 0 && total > 2) shuffleMp3Tracks(mp3Tracks);
} else if (sdShuffle && total > 1) {
int r = (int)(esp_random() % total);
if (r == currentMp3) r = (r + 1) % total;
nextIdx = r;
} else {
nextIdx = (currentMp3 + 1) % total;
// Если дошли до начала списка (трек последний) и включён режим перехода к следующей папке —
// пытаемся перейти к следующей сестринской папке вместо зацикливания текущей.
if (nextIdx == 0 && sdAutoAdvanceFolder && !sdPlayIsMix && sdPlayPath.length() > 0 && sdPlayPath != "/") {
  if (playNextFolder()) return;
}
}
playMp3Track(nextIdx);
}
void playPrevMp3Track() {
if (!localMounted() || mp3Tracks.empty()) return;
int total = (int)mp3Tracks.size();
playMp3Track((currentMp3 - 1 + total) % total);
}
void playSdFromBrowse(int trackIdx) {
if (!localMounted() || sdBrowseTracks.empty()) return;
if (!sdIsViewingPlayDir() || mp3Tracks.size() != sdBrowseTracks.size()) {
mp3Tracks   = sdBrowseTracks;
sdPlayPath  = sdBrowsePath;
sdPlayTitle = sdPathTitle(sdBrowsePath);
sdPlayIsMix = false;
}
playMp3Track(trackIdx);
}
void playSdFavs(int trackIdx, bool shuffleNow) {
if (!localMounted()) { if (activeLocalUsb) mountAndScanUSB(); else mountAndScanSD(); }
if (!localMounted() || localFavs().empty()) {
showToast("Избранное пусто", false);
needFullRedraw = true;
return;
}
mp3Tracks = localFavs();
sdPlayPath = "__favs__";
if (shuffleNow) {
sdShuffle = true;
shuffleMp3Tracks(mp3Tracks);
sdPlayIsMix = true;
sdPlayTitle = "Микс: Избранное";
playMp3Track(0);
} else {
sdPlayIsMix = false;
sdPlayTitle = "Избранное";
playMp3Track(trackIdx);
}
}
void playSdDir(const String& dirPath) {
if (!localMounted()) { if (activeLocalUsb) mountAndScanUSB(); else mountAndScanSD(); }
if (!localMounted()) { needFullRedraw = true; return; }
if (dirPath != sdBrowsePath) openSdDirectory(dirPath);
if (!sdBrowseTracks.empty()) {
playSdFromBrowse(0);
} else {
activeMode       = MODE_MP3;
uiState          = STATE_MP3_MENU;
menuCursor       = 0;
menuLastActivity = millis();
needFullRedraw   = true;
}
}
void playSdShuffle(const String& dirPath) {
if (!localMounted()) { if (activeLocalUsb) mountAndScanUSB(); else mountAndScanSD(); }
if (!localMounted()) { needFullRedraw = true; return; }
String target = (dirPath.length() > 0) ? dirPath : "/";
sdShuffle = true;
// Быстрый путь: открытая папка без подпапок -> сразу перемешиваем без рекурсии
if (target == sdBrowsePath && sdBrowseFolders.empty() && !sdBrowseTracks.empty()) {
mp3Tracks   = sdBrowseTracks;
sdPlayPath  = target;
sdPlayTitle = sdPathTitle(target);
sdPlayIsMix = false;
int r = (mp3Tracks.size() > 1) ? (int)(esp_random() % mp3Tracks.size()) : 0;
playMp3Track(r);
return;
}
// Рекурсивный сбор треков по всем подпапкам + перемешивание Фишера-Йетса
std::vector<Mp3Track> collected;
collected.reserve(256);
bool hadSubs = false;
collectSdRecursive(target, 0, collected, hadSubs);
if (collected.empty()) {
activeMode     = MODE_MP3;
uiState        = STATE_MP3;
needFullRedraw = true;
return;
}
mp3Tracks   = std::move(collected);
sdPlayPath  = target;
if (hadSubs) {
shuffleMp3Tracks(mp3Tracks);
sdPlayIsMix = true;
sdPlayTitle = "Микс: " + sdPathTitle(target);
playMp3Track(0);
} else {
std::sort(mp3Tracks.begin(), mp3Tracks.end(), [](const Mp3Track& a, const Mp3Track& b) {
return a.displayName < b.displayName;
});
sdPlayIsMix = false;
sdPlayTitle = sdPathTitle(target);
int r = (mp3Tracks.size() > 1) ? (int)(esp_random() % mp3Tracks.size()) : 0;
playMp3Track(r);
}
}
void enterMp3Mode() {
// Единый локальный плеер «SD / USB» (носитель задаётся флагом activeLocalUsb)
isScreenDimmed = false;
tft.setBrightness(activeBrightness);
if (!localMounted() || browseIsUsb != activeLocalUsb) {
audio.stopSong();
cancelCoverArt();
if (activeLocalUsb) mountAndScanUSB(); else mountAndScanSD();
}
// Если выбран USB, но флешки нет — аккуратно переключаемся на microSD, если она вставлена
if (activeLocalUsb && !usbMounted && sdMounted) {
  activeLocalUsb = false;
  mountAndScanSD();
}
if (localMounted() && !mp3Tracks.empty()) {
playMp3Track(currentMp3);
uiState = STATE_MP3;
} else if (localMounted() && !sdBrowseFolders.empty()) {
audio.stopSong();
cancelCoverArt();
uiState = STATE_MP3_MENU;
menuCursor = 0;
menuLastActivity = millis();
needFullRedraw = true;
} else {
uiState = STATE_MP3;
needFullRedraw = true;
}
}
void saveCurrentStaroeProgressSafe() {
  if (activeMode != MODE_STAROE || !staroeSource.playingArchive || staroeSource.activeArchId == 0) return;
  uint32_t pos = (staroeResumePos > 0) ? staroeResumePos : (audio.isRunning() ? audio.getAudioFilePosition() : 0);
  uint32_t dur = audio.isRunning() ? audio.getAudioFileDuration() : 0;
  if (pos > 0) staroeSource.saveProgress(staroeSource.activeArchId, pos, dur);
}
void staroeStepItem(int dir);
void staroePlayLive(int chIdx) {
  chIdx = ((chIdx % StaroeRadioSource::kLiveCount) + StaroeRadioSource::kLiveCount) % StaroeRadioSource::kLiveCount;
  saveCurrentStaroeProgressSafe();
  activeMode = MODE_STAROE;
  uiState = STATE_STAROE;
  saveLastPlaybackCommon(MODE_STAROE);
  staroeSource.playingArchive = false;
  staroeSource.liveIndex = chIdx;
  staroeResumePos = 0;
  audio.stopSong();
  cancelCoverArt();
  audioPaused = false;
  trackName = StaroeRadioSource::liveName(chIdx);
  trackArtist = "Старое Радио · Эфир";
  streamStationName = StaroeRadioSource::liveName(chIdx);
  streamRawTitle = "";
  String u = staroeSource.liveUrl(chIdx, staroeSource.useSuMirror);
  bool ok = audio.connecttohost(u.c_str());
  if (!ok) {
    staroeSource.useSuMirror = !staroeSource.useSuMirror;
    u = staroeSource.liveUrl(chIdx, staroeSource.useSuMirror);
    audio.connecttohost(u.c_str());
  }
  needFullRedraw = true;
}
void staroePlayArchive(uint32_t id, uint32_t resumePos = 0) {
  if (id == 0) return;
  saveCurrentStaroeProgressSafe();
  if (uiState == STATE_STANDBY) {
    saveStandbySettings(false);
    scheduleAmpOn(AMP_ON_DELAY_MS);
  }
  activeMode = MODE_STAROE;
  uiState = STATE_STAROE;
  staroeSource.playingArchive = true;
  staroeSource.activeArchId = id;
  saveLastPlaybackCommon(MODE_STAROE);
  StaroeShelfItem* it = staroeSource.findById(id);
  if (!it) {
    staroeSource.addOrUpdate(id, "Запись #" + String(id));
    it = staroeSource.findById(id);
  }
  if (resumePos == 0 && it) resumePos = it->bytePos;
  audio.stopSong();
  cancelCoverArt();
  audioPaused = false;
  trackName = it ? it->title : ("Запись #" + String(id));
  trackArtist = "Старое Радио · Архив #" + String(id);
  streamStationName = "АРХИВ #" + String(id);
  streamRawTitle = trackName;
  String u = staroeSource.archiveUrl(id, staroeSource.useSuMirror);
  bool ok = audio.connecttohost(u.c_str());
  if (!ok) {
    staroeSource.useSuMirror = !staroeSource.useSuMirror;
    u = staroeSource.archiveUrl(id, staroeSource.useSuMirror);
    audio.connecttohost(u.c_str());
  }
  staroeResumePos = resumePos;
  staroeResumeWaitStartMs = (resumePos > 0) ? millis() : 0;
  staroeLastSaveMs = millis();
  requestStaroeCoverArt(id, trackName, it ? it->coverUrl : "");
  needFullRedraw = true;
}
void saveCurrentMdsProgressSafe() {
  if (activeMode != MODE_MDS || !mdsSource.playingArchive || mdsSource.activeKey.length() < 8) return;
  uint32_t pos = (mdsResumePos > 0) ? mdsResumePos : (audio.isRunning() ? audio.getAudioFilePosition() : 0);
  uint32_t dur = audio.isRunning() ? audio.getAudioFileDuration() : 0;
  if (pos > 0) mdsSource.updatePosition(mdsSource.activeKey, pos, dur);
}
void mdsPlayLive() {
  saveCurrentMdsProgressSafe();
  if (uiState == STATE_STANDBY) {
    saveStandbySettings(false);
    scheduleAmpOn(AMP_ON_DELAY_MS);
  }
  activeMode = MODE_MDS;
  uiState = STATE_MDS;
  saveLastPlaybackCommon(MODE_MDS);
  mdsSource.playingArchive = false;
  mdsSource.activeKey = "";
  mdsResumePos = 0;
  mdsWatchPos = 0;
  mdsLastFileSize = 0;
  mdsRestorePos = 0;
  mdsProgressAtMs = millis();
  mdsLastReconnectMs = millis();
  mdsReconnectRetries = 0;
  audio.stopSong();
  cancelCoverArt();
  audioPaused = false;
  trackName = MdsSource::kLiveName;
  trackArtist = "Модель для сборки · Эфир";
  streamStationName = MdsSource::kLiveName;
  streamRawTitle = "";
  audio.connecttohost(MdsSource::kLiveUrl);
  requestCoverArt("", "MDS Live " + String(millis() / 30000UL));
  needFullRedraw = true;
}
void mdsStartResolvedTrack(const String& key, const String& title, const String& httpMp3Url, uint32_t resumePos = 0) {
  if (key.length() < 8 || httpMp3Url.length() < 12) return;
  saveCurrentMdsProgressSafe();
  if (uiState == STATE_STANDBY) {
    saveStandbySettings(false);
    scheduleAmpOn(AMP_ON_DELAY_MS);
  }
  activeMode = MODE_MDS;
  uiState = STATE_MDS;
  mdsSource.playingArchive = true;
  mdsSource.activeKey = key;
  saveLastPlaybackCommon(MODE_MDS);
  mdsSource.addOrUpdate(key, title, httpMp3Url);
  MdsShelfItem* it = mdsSource.findByKey(key);
  if (resumePos == 0 && it) resumePos = it->bytePos;
  audio.stopSong();
  cancelCoverArt();
  audioPaused = false;
  mdsEofPending = false;
  trackName = it ? it->title : title;
  trackArtist = "Модель для сборки · Архив";
  streamStationName = "МДС АРХИВ";
  streamRawTitle = trackName;
  audio.connecttohost(httpMp3Url.c_str());
  mdsResumePos = resumePos;
  mdsResumeWaitStartMs = (resumePos > 0) ? millis() : 0;
  mdsLastSaveMs = millis();
  mdsWatchPos = resumePos;
  mdsLastFileSize = 0;
  mdsRestorePos = 0;
  mdsRestoreStartMs = 0;
  mdsWatchLastMs = millis();
  mdsProgressAtMs = millis();
  mdsLastReconnectMs = millis();
  mdsReconnectRetries = 0;
  mdsLastRetryPos = 0;
  if (it && it->coverUrl.length() > 10) {
    requestDirectCoverUrl(it->coverUrl, trackArtist, trackName);
  } else {
    String covQ = trackName;
    while (covQ.length() > 3 && covQ[0] >= '0' && covQ[0] <= '9') covQ.remove(0, 1);
    covQ.trim();
    String covArt = "", covTit = covQ;
    int dsh = covQ.indexOf(" – ");
    if (dsh > 1) { covArt = covQ.substring(0, dsh); covTit = covQ.substring(dsh + 5); }
    else {
      dsh = covQ.indexOf(" - ");
      if (dsh > 1) { covArt = covQ.substring(0, dsh); covTit = covQ.substring(dsh + 3); }
    }
    covArt.trim(); covTit.trim();
    requestCoverArt(covArt, covTit);
  }
  needFullRedraw = true;
}
void mdsRequestPlayKey(const String& key, const String& title) {
  if (key.length() < 8) return;
  MdsShelfItem* it = mdsSource.findByKey(key);
  if (it && it->mp3Url.startsWith("http://")) {
    mdsStartResolvedTrack(key, title.length() ? title : it->title, it->mp3Url, it->bytePos);
    return;
  }
  if (netMutex && xSemaphoreTake(netMutex, pdMS_TO_TICKS(200)) == pdTRUE) {
    mdsCmdArg1    = key;
    mdsCmdArg2    = title;
    mdsPlayReady  = false;
    mdsPendingCmd = MDS_CMD_PLAY;
    xSemaphoreGive(netMutex);
  }
  activeMode = MODE_MDS;
  uiState = STATE_MDS;
  trackName = title.length() ? title : "Загрузка рассказа...";
  trackArtist = "Модель для сборки · Подключение";
  showToast("Загрузка МДС...", true);
  needFullRedraw = true;
}
void mdsRequestBrowse(const String& path) {
  if (netMutex && xSemaphoreTake(netMutex, pdMS_TO_TICKS(200)) == pdTRUE) {
    mdsCmdArg1    = path;
    mdsBrowseItems.clear();
    mdsBrowseDone = false;
    mdsBrowseErr  = "";
    mdsBusy       = true;
    mdsPendingCmd = MDS_CMD_BROWSE;
    xSemaphoreGive(netMutex);
  }
}
void mdsRequestRandom() {
  if (netMutex && xSemaphoreTake(netMutex, pdMS_TO_TICKS(200)) == pdTRUE) {
    mdsPlayReady  = false;
    mdsPendingCmd = MDS_CMD_RANDOM;
    xSemaphoreGive(netMutex);
  }
  activeMode = MODE_MDS;
  uiState = STATE_MDS;
  trackName = "Поиск случайного рассказа...";
  trackArtist = "Модель для сборки";
  showToast("Случайный МДС...", true);
  needFullRedraw = true;
}
void mdsRequestDownloadFile(const String& key, const String& title, bool toUsb) {
  if (key.length() < 8) return;
  if (toUsb && !usbMounted) { showToast("USB не подключена", false); return; }
  if (!toUsb && !sdMounted) { showToast("microSD не найдена", false); return; }
  if (mdsDlActive) { showToast("Уже идёт загрузка", false); return; }
  if (netMutex && xSemaphoreTake(netMutex, pdMS_TO_TICKS(200)) == pdTRUE) {
    mdsDlToUsb    = toUsb;
    mdsCmdArg1    = key;
    mdsCmdArg2    = title;
    mdsDlMsg      = "Подготовка...";
    mdsDlPct      = 0;
    mdsDlCancel   = false;
    mdsPendingCmd = MDS_CMD_DL_FILE;
    xSemaphoreGive(netMutex);
  }
  showToast(toUsb ? "Сохранение на USB..." : "Сохранение на SD...", true);
}
void mdsRequestDownloadFolder(const String& path, bool toUsb) {
  if (toUsb && !usbMounted) { showToast("USB не подключена", false); return; }
  if (!toUsb && !sdMounted) { showToast("microSD не найдена", false); return; }
  if (mdsDlActive) { showToast("Уже идёт загрузка", false); return; }
  if (netMutex && xSemaphoreTake(netMutex, pdMS_TO_TICKS(200)) == pdTRUE) {
    mdsDlToUsb    = toUsb;
    mdsCmdArg1    = path;
    mdsCmdArg2    = "";
    mdsDlMsg      = "Чтение папки...";
    mdsDlPct      = 0;
    mdsDlCancel   = false;
    mdsPendingCmd = MDS_CMD_DL_FOLDER;
    xSemaphoreGive(netMutex);
  }
  showToast(toUsb ? "Папка -> USB..." : "Папка -> SD...", true);
}
bool mdsDeleteFileFromDisk(const String& title, bool delSd, bool delUsb) {
  bool removed = false;
  if (delSd && sdMounted) {
    String p = MdsSource::savedFilePath(title, false);
    if (SD.exists(p.c_str()) && SD.remove(p.c_str())) removed = true;
  }
  if (delUsb && usbMounted) {
    String p = MdsSource::savedFilePath(title, true);
    if (unlink(p.c_str()) == 0) removed = true;
  }
  return removed;
}
void mdsCaptureFolderQueue(const String& activeKey) {
  mdsPlayQueue.clear();
  mdsPlayIdx = -1;
  if (netMutex && xSemaphoreTake(netMutex, pdMS_TO_TICKS(150)) == pdTRUE) {
    for (const auto& it : mdsBrowseItems) {
      if (!it.isDir) {
        if (it.pathOrKey == activeKey) mdsPlayIdx = (int)mdsPlayQueue.size();
        mdsPlayQueue.push_back(it);
      }
    }
    xSemaphoreGive(netMutex);
  }
}
void mdsStepTrack(int delta) {
  if (delta == 0) return;
  if (!mdsPlayQueue.empty()) {
    int n = (int)mdsPlayQueue.size();
    int cur = (mdsPlayIdx >= 0 && mdsPlayIdx < n) ? mdsPlayIdx : 0;
    mdsPlayIdx = ((cur + delta) % n + n) % n;
    mdsRequestPlayKey(mdsPlayQueue[mdsPlayIdx].pathOrKey, mdsPlayQueue[mdsPlayIdx].title);
    return;
  }
  if (!mdsSource.shelf.empty()) {
    int n = (int)mdsSource.shelf.size();
    int idx = mdsSource.findIndexByKey(mdsSource.activeKey);
    if (idx < 0) idx = (delta > 0) ? 0 : (n - 1);
    else idx = ((idx + delta) % n + n) % n;
    mdsRequestPlayKey(mdsSource.shelf[idx].key, mdsSource.shelf[idx].title);
    return;
  }
  mdsRequestRandom();
}
void enterMdsMode() {
  if (mdsSource.playingArchive && mdsSource.activeKey.length() >= 8) {
    mdsRequestPlayKey(mdsSource.activeKey, "");
    return;
  }
  activeMode = MODE_MDS;
  uiState = STATE_MDS;
  mdsSource.playingArchive = false;
  audio.stopSong();
  cancelCoverArt();
  audioPaused = false;
  streamStationName = "МОДЕЛЬ ДЛЯ СБОРКИ";
  trackName = "Нажмите OK: каталог / эфир / полка";
  trackArtist = "МДС — архив и прямой эфир";
  streamRawTitle = "";
  needFullRedraw = true;
}
void enterStaroeMode() {
  if (staroeSource.playingArchive && staroeSource.activeArchId > 0) {
    staroePlayArchive(staroeSource.activeArchId, 0);
  } else {
    // Не запускаем прямой эфир автоматически — пользователь сам выберет запись из поиска/полки или нажмёт эфир
    activeMode = MODE_STAROE;
    uiState = STATE_STAROE;
    staroeSource.playingArchive = false;
    audio.stopSong();
    cancelCoverArt();
    audioPaused = false;
    streamStationName = "СТАРОЕ РАДИО";
    trackName = "Выберите запись (OK: полка)";
    trackArtist = "Поиск записей — в веб-интерфейсе";
    streamRawTitle = "";
    needFullRedraw = true;
  }
}
void torrPlayTrack(int idx) {
  if (torrSource.tracks.empty()) return;
  idx = ((idx % (int)torrSource.tracks.size()) + (int)torrSource.tracks.size()) % (int)torrSource.tracks.size();
  if (uiState == STATE_STANDBY) {
    saveStandbySettings(false);
    scheduleAmpOn(AMP_ON_DELAY_MS);
  }
  activeMode = MODE_TORRENT;
  uiState = STATE_TORRENT;
  torrSource.activeTrackIdx = idx;
  torrSource.saveActiveState();
  saveLastPlaybackCommon(MODE_TORRENT);
  const auto& tr = torrSource.tracks[idx];
  audio.stopSong();
  cancelCoverArt();
  audioPaused = false;
  torrEofPending = false;
  trackName = tr.name;
  trackArtist = torrSource.activeTitle.length() > 0 ? torrSource.activeTitle : "TorrServer";
  streamStationName = trackArtist;
  streamRawTitle = tr.name;
  String u = torrSource.streamUrl(torrSource.activeHash, tr.id, tr.path);
  Serial.printf("[Torr] Play #%d: %s\n", idx, u.c_str());
  audio.connecttohost(u.c_str());
  if (torrSource.activeCoverUrl.length() > 10) {
    requestDirectCoverUrl(torrSource.activeCoverUrl, trackArtist, trackName);
  } else {
    requestCoverArt(trackArtist, trackName);
  }
  needFullRedraw = true;
}
void enterTorrentMode() {
  activeMode = MODE_TORRENT;
  uiState = STATE_TORRENT;
  if (!torrSource.tracks.empty()) {
    int idx = constrain(torrSource.activeTrackIdx, 0, (int)torrSource.tracks.size() - 1);
    torrPlayTrack(idx);
    return;
  }
  audio.stopSong();
  cancelCoverArt();
  audioPaused = false;
  streamStationName = torrSource.activeTitle.length() > 0 ? torrSource.activeTitle : "ТОРРЕНТ";
  trackName = torrSource.isConfigured() ? "Загрузка раздачи..." : "Укажите TorrServer в вебе";
  trackArtist = "Торрент · TorrServer";
  streamRawTitle = "";
  if (torrSource.isConfigured() && torrSource.activeHash.length() >= 8 && WiFi.status() == WL_CONNECTED && netMutex) {
    if (xSemaphoreTake(netMutex, pdMS_TO_TICKS(150)) == pdTRUE) {
      torrCmdArg1 = torrSource.activeHash;
      torrAutoPlayIdx = max(0, torrSource.activeTrackIdx);
      torrCmdDone = false;
      torrPendingCmd = TORR_CMD_OPEN;
      xSemaphoreGive(netMutex);
    }
  }
  needFullRedraw = true;
}
void switchMode(AppMode target) {
if (iptvSource.active) { audio.stopSong(); iptvSource.stop(); }
if (!coverJpgBuf) coverJpgBuf = (uint8_t*)ps_malloc(COVER_MAX_BYTES);
if (!tft.isHeadless && !brandLogoBigSprite.getBuffer()) {
  brandLogoBigSprite.setPsram(true);
  brandLogoBigSprite.setColorDepth(16);
  if (brandLogoBigSprite.createSprite(232, 232) != nullptr) {
    brandLogoBigSprite.fillScreen(TFT_BLACK);
    brandLogoBigSprite.drawJpg(kBrandLogoJpg, kBrandLogoJpgLen, 0, 0);
  }
}
if (radioRec.active && target != MODE_RADIO) radioRec.stop();
if (activeMode == MODE_LBOOK && target != MODE_LBOOK) {
  saveCurrentLbookProgressSafe();
} else if (activeMode == MODE_PODCAST && target != MODE_PODCAST) {
  saveCurrentPodcastProgressSafe();
} else if (activeMode == MODE_STAROE && target != MODE_STAROE) {
  saveCurrentStaroeProgressSafe();
} else if (activeMode == MODE_BOOK && target != MODE_BOOK && audio.isRunning() && bookSource.hasChapters() && bookResumePos == 0) {
  uint32_t bpos = audio.getAudioFilePosition();
  if (bpos > 0) bookSource.saveProgress(bpos);
}
if (uiState == STATE_STANDBY) {
  saveStandbySettings(false);
  scheduleAmpOn(AMP_ON_DELAY_MS);
}
if (target == MODE_YANDEX) {
enterYandexMode();
} else if (target == MODE_MAILRU) {
enterMailruMode();
} else if (target == MODE_MP3) {
activeMode = MODE_MP3;
streamStationName = activeLocalUsb ? "Музыка (USB)" : "Музыка (SD)";
enterMp3Mode();
if (activeLocalUsb && !usbMounted) localModeStartPending = true;
} else if (target == MODE_PODCAST) {
enterPodcastMode();
} else if (target == MODE_BOOK) {
enterBookMode();
} else if (target == MODE_LBOOK) {
enterLocalBookMode();
} else if (target == MODE_STAROE) {
enterStaroeMode();
} else if (target == MODE_TORRENT) {
enterTorrentMode();
} else if (target == MODE_MDS) {
enterMdsMode();
} else {
activeLocalUsb = false;
playStation(currentStation);
}
}
void cycleNextMode() {
int next=nextEnabledSource((int)activeMode,1);
if(next==(int)activeMode) return;
switchMode((AppMode)next);
}
void enterStandby() {
flushVolumeSave();
if (iptvSource.active) iptvSource.stop();
if (radioRec.active) radioRec.stop();
standbyWasPlaying = !audioPaused && (audio.isRunning() || activeMode == MODE_RADIO || (activeMode == MODE_BOOK && bookBusy) || (activeMode == MODE_YANDEX && ymBusy) || (activeMode == MODE_MAILRU && mrBusy));
if (activeMode == MODE_BOOK && audio.isRunning() && bookSource.hasChapters()) {
  uint32_t bpos = (bookResumePos > 0) ? bookResumePos : audio.getAudioFilePosition();
  if (bpos > 0) bookSource.saveProgress(bpos);
} else if (activeMode == MODE_STAROE) {
  saveCurrentStaroeProgressSafe();
} else if (activeMode == MODE_LBOOK) {
  saveCurrentLbookProgressSafe();
} else if (activeMode == MODE_PODCAST) {
  saveCurrentPodcastProgressSafe();
}
cancelCoverArt();
uiState = STATE_STANDBY;
standbyEnteredMs = millis();
saveStandbySettings(true);
// Сначала выключаем внешний усилитель, затем останавливаем I2S — без щелчка в колонках
ampPendingOn = false;
setAmpPower(false);
if (pinCfg.ampEn && pinCfg.ampPin >= 0) delay(AMP_OFF_SETTLE_MS);
audio.stopSong();
audioPaused = false;
vuTargetL = vuTargetR = vuPeakTargetL = vuPeakTargetR = 0.0f;
vuSmoothL = vuSmoothR = vuPeakL = vuPeakR = 0.0f;
isScreenDimmed = false;
tft.setBrightness(STANDBY_BRIGHT);
needFullRedraw = true;
}
void exitStandby() {
lastUserActivityMs = millis();
if (standbyWasPlaying) {
  switchMode(activeMode);
  scheduleAmpOn(AMP_ON_DELAY_MS);
} else {
  saveStandbySettings(false);
  audioPaused = true;
  isScreenDimmed = false;
  tft.setBrightness(activeBrightness);
  if (activeMode == MODE_YANDEX) uiState = STATE_YANDEX;
  else if (activeMode == MODE_MAILRU) uiState = STATE_MAILRU;
  else if (activeMode == MODE_MP3) uiState = STATE_MP3;
  else if (activeMode == MODE_PODCAST) uiState = STATE_PODCAST;
  else if (activeMode == MODE_BOOK) uiState = STATE_BOOK;
  else if (activeMode == MODE_LBOOK) uiState = STATE_LBOOK;
  else if (activeMode == MODE_STAROE) uiState = STATE_STAROE;
  else if (activeMode == MODE_TORRENT) uiState = STATE_TORRENT;
  else if (activeMode == MODE_MDS) uiState = STATE_MDS;
  else uiState = STATE_RADIO;
  scheduleAmpOn(AMP_ON_DELAY_MS);
  needFullRedraw = true;
}
}
// --- Применение готового потока Яндекс Музыки ---
void processYandexStreamReady() {
if (!netMutex || !ymStreamReady) return;
String url, title, artist, album, covUrl;
uint32_t br = 0, dur = 0;
xSemaphoreTake(netMutex, portMAX_DELAY);
if (ymStreamReady) {
url           = ymReadyUrl;
title         = ymReadyTitle;
artist        = ymReadyArtist;
album         = ymReadyAlbum;
covUrl        = ymReadyCoverUrl;
br            = ymReadyBitrate;
dur           = ymReadyDurationSec;
ymStreamReady = false;
}
xSemaphoreGive(netMutex);
if (url.length() == 0 || activeMode != MODE_YANDEX || uiState == STATE_STANDBY) return;
trackName          = title;
trackArtist        = artist;
String savedYmId;
int savedYmSource = ymSourceIdx;
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
if (ymTrackIdx >= 0 && ymTrackIdx < (int)ym.queue.size()) savedYmId = ym.queue[ymTrackIdx].id;
savedYmSource = ymSourceIdx;
if (netMutex) xSemaphoreGive(netMutex);
if (savedYmId.length() > 0) saveLastYandexPlayback(savedYmId, savedYmSource, lastYmShuffle);
trackAlbum         = album;
streamRawTitle     = (artist.length() > 0) ? (artist + " - " + title) : title;
streamCodec        = "MP3";
streamBitrateKbps  = br;
streamSampleRate   = 44100;
ymTrackDurationSec = dur;
ymTrackStartMs     = millis();
audioPaused        = false;
ymEofPending       = false;
marqueeOffset      = 0;
marqueeDir         = 1;
marqueePauseUntil  = millis() + 1800;
audio.stopSong();
Serial.printf("[YM] Старт потока (freeDRAM=%u, maxBlk=%u)\n",
(unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap());
bool started = audio.connecttohost(url.c_str());
if (started) {
ymConsecutiveFails = 0;
// Если обложка Яндекса не скачалась заранее (или coverUri отсутствует),
// ставим резервный поиск по исполнителю и названию трека.
bool coverAlreadyQueued = false;
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
coverAlreadyQueued = coverJpgReady || hasCoverArt;
if (netMutex) xSemaphoreGive(netMutex);
if (!coverAlreadyQueued && WiFi.status() == WL_CONNECTED) {
requestCoverArt(artist, title);
}
} else {
ymConsecutiveFails++;
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
ymStatusText = "Ошибка запуска потока";
if (netMutex) xSemaphoreGive(netMutex);
// FIX: автопереход к следующему треку при неудачном старте (как у Облака), до 3 попыток
if (ymConsecutiveFails < 3) queueYandexCmd(YM_CMD_NEXT, 0, true);
}
needFullRedraw = true;
}
// --- Применение готового потока Облака Mail.ru ---
void processMailruStreamReady() {
if (!netMutex || !mrStreamReady) return;
String url, rawName, trFolder;
xSemaphoreTake(netMutex, portMAX_DELAY);
if (mrStreamReady) {
url           = mrReadyUrl;
rawName       = mrReadyRawName;
trFolder      = mrReadyTrackFolder;
mrStreamReady = false;
}
xSemaphoreGive(netMutex);
if (url.length() == 0 || activeMode != MODE_MAILRU || uiState == STATE_STANDBY) return;
String savedMrTrackWl, savedMrPlayWl, savedMrPlayTitle;
bool savedMrShuffle = false, savedMrMix = false;
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
if (mrTrackIdx >= 0 && mrTrackIdx < (int)mr.playCount()) savedMrTrackWl = String(mr.playTracks.weblinkCStr(mrTrackIdx));
savedMrPlayWl = mr.playWeblink;
savedMrPlayTitle = mr.playTitle;
savedMrShuffle = mrShuffle;
savedMrMix = mr.playIsMix;
if (netMutex) xSemaphoreGive(netMutex);
if (savedMrTrackWl.length() > 0) saveLastMailruPlayback(savedMrTrackWl, savedMrPlayWl, savedMrPlayTitle, savedMrShuffle, savedMrMix);
mrCurTrackFolder  = trFolder;
streamRawTitle    = rawName;
splitArtistAndTrack(rawName, trackArtist, trackName);
trackAlbum        = "";
streamCodec       = "";
streamBitrateKbps = 0;
streamSampleRate  = 0;
audioPaused       = false;
mrEofPending      = false;
marqueeOffset     = 0;
marqueeDir        = 1;
marqueePauseUntil = millis() + 1800;
audio.stopSong();
Serial.printf("[MailRu] Старт (%d/%u): %s\n", mrTrackIdx + 1, (unsigned)mr.playCount(), rawName.c_str());
bool started = audio.connecttohost(url.c_str());
if (started) {
mrConsecutiveFails = 0;
} else {
mrConsecutiveFails++;
mrStatusText = "Ошибка потока Облака";
if (mrConsecutiveFails < 3 && mr.playCount() > 1) {
queueMailruCmd(MR_CMD_NEXT);
}
}
needFullRedraw = true;
}
// --- Декодирование скачанной обложки ---
void processReadyCover() {
if (!netMutex) return;
if (coverRestoreStationLogo) {
  coverRestoreStationLogo = false;
  if (activeMode == MODE_RADIO && currentStation >= 0 && currentStation < (int)stations.size() &&
      !currentCoverUrl.startsWith("/api/station/logo")) {
    if (!loadStationLogoToCover(stations[currentStation].url) && !hasCoverArt) {
      updateScreensaverCoverFromJpg(nullptr, 0);
      currentCoverUrl = "";
    }
  }
}
if (!coverJpgReady) return;
bool decoded = false;
bool decodeAttempted = false;
bool wasBookReq = false;
uint32_t saveStaroeId = 0;
String savedStaroeUrl = "";
xSemaphoreTake(netMutex, portMAX_DELAY);
if (coverJpgReady && coverJpgBuf && coverJpgLen > 0) {
decodeAttempted = true;
wasBookReq = pendingCoverIsBook;
String saveDir = pendingCoverSaveDir;
bool saveIsUsb = pendingCoverSaveIsUsb;
saveStaroeId = pendingCoverStaroeId;
decoded = decodeJpgToCoverSprite(coverJpgBuf, coverJpgLen);
coverJpgReady = false;
pendingCoverIsBook = false;
pendingCoverSaveDir = "";
pendingCoverSaveIsUsb = false;
pendingCoverStaroeId = 0;
if (decoded) {
hasCoverArt     = true;
currentCoverUrl = pendingCoverUrl;
savedStaroeUrl  = currentCoverUrl;
coverRequestInFlight = false;
// Автосохранение найденной обложки аудиокниги на microSD (на USB не пишем во время стриминга).
if (wasBookReq && !saveIsUsb && sdMounted && saveDir.length() > 0 && coverJpgLen <= COVER_MAX_BYTES) {
  String savePath = (saveDir == "/") ? "/cover.jpg" : (saveDir + "/cover.jpg");
  if (!SD.exists(savePath.c_str())) {
    File cf = SD.open(savePath.c_str(), FILE_WRITE);
    if (cf) {
      size_t wr = cf.write(coverJpgBuf, coverJpgLen);
      cf.close();
      if (wr == coverJpgLen) {
        Serial.printf("[LBook] Saved online cover: %s (%u B)\n", savePath.c_str(), (unsigned)wr);
      } else {
        SD.remove(savePath.c_str());
      }
    }
  }
}
} else {
hasCoverArt     = false;
coverRequestInFlight = false;
updateScreensaverCoverFromJpg(nullptr, 0);
currentCoverUrl = "";
}
}
xSemaphoreGive(netMutex);
if (decoded) {
if (saveStaroeId > 0 && savedStaroeUrl.length() > 10) {
  staroeSource.setCoverUrl(saveStaroeId, savedStaroeUrl);
}
needFullRedraw = true;
} else if (decodeAttempted && !wasBookReq && !isCoverDisabledForCurrentMode() && WiFi.status() == WL_CONNECTED) {
// Повреждённый/неподдерживаемый JPEG: пробуем резервную обложку по метаданным.
// Запрос не зацикливается: requestCoverArt запоминает уже использованный поисковый ключ.
requestCoverArt(trackArtist, trackName);
}
}
// --- Регистронезависимый поиск UTF-8 (ASCII + кириллица) ---
String utf8ToLower(const char* s) {
String out;
if (!s) return out;
size_t len = strlen(s);
out.reserve(len);
for (size_t i = 0; i < len; ) {
uint8_t c = (uint8_t)s[i];
if (c >= 'A' && c <= 'Z') {
out += (char)(c + 32);
i++;
} else if (c == 0xD0 && i + 1 < len) {
uint8_t c2 = (uint8_t)s[i + 1];
if (c2 == 0x81) { // Ё -> ё
out += (char)0xD1; out += (char)0x91;
} else if (c2 >= 0x90 && c2 <= 0x9F) { // А..П -> а..п
out += (char)0xD0; out += (char)(c2 + 0x20);
} else if (c2 >= 0xA0 && c2 <= 0xAF) { // Р..Я -> р..я
out += (char)0xD1; out += (char)(c2 - 0x20);
} else {
out += (char)c; out += (char)c2;
}
i += 2;
} else {
out += (char)c;
i++;
}
}
return out;
}
// --- Экранирование JSON ---
String jsonEscape(const String& s) {
String out;
for (size_t i = 0; i < s.length(); i++) {
char c = s[i];
if (c == '"') out += "\\\"";
else if (c == '\\') out += "\\\\";
else if ((uint8_t)c < 0x20) out += ' '; // FIX: управляющие символы (\n, \r, \t...) ломают JSON
else out += c;
}
return out;
}
// --- API Веб-сервера ---
bool webServerStarted = false;
void setupWebServer() {
if (webServerStarted) return;
webServerStarted = true;
server.on("/manifest.json", HTTP_GET, []() {
server.sendHeader("Cache-Control", "public, max-age=86400");
server.send(200, "application/manifest+json; charset=utf-8",
  "{\"name\":\"Радио Wинегрет\",\"short_name\":\"Wинегрет\",\"start_url\":\"/\",\"scope\":\"/\","
  "\"display\":\"standalone\",\"background_color\":\"#0c1729\",\"theme_color\":\"#0c1729\","
  "\"icons\":[{\"src\":\"/icon.png\",\"sizes\":\"192x192\",\"type\":\"image/png\",\"purpose\":\"any\"}]}");
});
server.on("/icon.png", HTTP_GET, []() {
server.sendHeader("Cache-Control", "public, max-age=604800");
server.send_P(200, "image/png", (const char*)kBrandIconPng, kBrandIconPngLen);
});
server.on("/icon.jpg", HTTP_GET, []() {
server.sendHeader("Cache-Control", "public, max-age=604800");
server.send_P(200, "image/jpeg", (const char*)kBrandLogoJpg, kBrandLogoJpgLen);
});
server.on("/", HTTP_GET, []() {
#if defined(WEB_UI_GZIP)
if (apPortalActive) {
  server.sendHeader("Content-Encoding", "gzip");
  server.sendHeader("Cache-Control", "no-cache");
  server.send_P(200, "text/html; charset=utf-8", (const char*)AP_PORTAL_HTML_GZ, AP_PORTAL_HTML_GZ_LEN);
  return;
}
// Отдаём сжатый Gzip INDEX_HTML чанками по 4 КБ с yield() и audio.loop() (~70 КБ вместо ~320 КБ!)
const size_t totalLen = INDEX_HTML_GZ_LEN;
server.sendHeader("Content-Encoding", "gzip");
server.sendHeader("Cache-Control", "no-cache");
server.setContentLength(totalLen);
server.send(200, "text/html; charset=utf-8", "");
size_t sent = 0;
while (sent < totalLen) {
  size_t chunk = min((size_t)4096, totalLen - sent);
  server.sendContent_P((const char*)(INDEX_HTML_GZ + sent), chunk);
  sent += chunk;
  if (audio.isRunning() && uiState != STATE_STANDBY) audio.loop();
  yield();
}
#else
if (apPortalActive) {
  server.send_P(200, "text/html; charset=utf-8", AP_PORTAL_HTML);
  return;
}
const size_t totalLen = strlen_P(INDEX_HTML);
server.sendHeader("Cache-Control", "no-cache");
server.setContentLength(totalLen);
server.send(200, "text/html; charset=utf-8", "");
size_t sent = 0;
while (sent < totalLen) {
  size_t chunk = min((size_t)4096, totalLen - sent);
  server.sendContent_P(INDEX_HTML + sent, chunk);
  sent += chunk;
  if (audio.isRunning() && uiState != STATE_STANDBY) audio.loop();
  yield();
}
#endif
});
// --- API настройки Wi-Fi (работает и в режиме AP 192.168.4.1, и в обычном режиме) ---
server.on("/api/wifi/scan", HTTP_GET, []() {
int n = WiFi.scanNetworks(false, false);
String json = "[";
std::vector<String> seen;
int added = 0;
for (int i = 0; i < n && added < 25; i++) {
String ss = WiFi.SSID(i);
ss.trim();
if (ss.length() == 0) continue;
bool dup = false;
for (const auto& prev : seen) { if (prev == ss) { dup = true; break; } }
if (dup) continue;
seen.push_back(ss);
if (added > 0) json += ",";
bool enc = (WiFi.encryptionType(i) != WIFI_AUTH_OPEN);
json += "{\"ssid\":\"" + jsonEscape(ss) + "\",\"rssi\":" + String(WiFi.RSSI(i)) + ",\"enc\":" + String(enc ? "true" : "false") + "}";
added++;
}
json += "]";
WiFi.scanDelete();
server.send(200, "application/json", json);
});
server.on("/api/wifi/list", HTTP_GET, []() {
String json = "[";
for (size_t i = 0; i < wifiCreds.size(); i++) {
if (i > 0) json += ",";
json += "{\"ssid\":\"" + jsonEscape(wifiCreds[i].ssid) + "\"}";
}
json += "]";
server.send(200, "application/json", json);
});
server.on("/api/wifi/save", HTTP_POST, []() {
String ssid = server.hasArg("ssid") ? server.arg("ssid") : "";
String pass = server.hasArg("pass") ? server.arg("pass") : "";
bool doConn = (server.hasArg("connect") && server.arg("connect") == "1");
ssid.trim();
if (ssid.length() > 0) {
addOrUpdateWifiCred(ssid, pass);
if (doConn) {
if (apPortalActive) apConnectRequested = true;
else staReconnectRequested = true;
}
}
server.send(200, "text/plain", "OK");
});
server.on("/api/wifi/del", HTTP_POST, []() {
if (server.hasArg("id")) {
int id = (int)server.arg("id").toInt();
if (id >= 0 && id < (int)wifiCreds.size()) {
wifiCreds.erase(wifiCreds.begin() + id);
saveWifiCreds();
}
}
server.send(200, "text/plain", "OK");
});
server.on("/api/wifi/connect", HTTP_POST, []() {
if (apPortalActive) apConnectRequested = true;
else staReconnectRequested = true;
server.send(200, "text/plain", "OK");
});
server.on("/api/state", HTTP_GET, []() {
bool isRadio   = (activeMode == MODE_RADIO);
bool isYandex  = (activeMode == MODE_YANDEX);
bool isMailru  = (activeMode == MODE_MAILRU);
bool isPodcast = (activeMode == MODE_PODCAST);
bool isMp3     = (activeMode == MODE_MP3);
bool isBook    = (activeMode == MODE_BOOK);
bool isLbook   = (activeMode == MODE_LBOOK);
bool isStaroe  = (activeMode == MODE_STAROE);
bool isTorrent = (activeMode == MODE_TORRENT);
bool isMds = (activeMode == MODE_MDS);
// Потокобезопасный снимок состояния Облака Mail.ru (изменяется в netBackgroundTask)
String mrLinkCopy, mrPlayTitleCopy, mrBrowseTitleCopy, mrCurFolderCopy, mrStatusCopy, mrErrCopy;
bool   mrPlayIsMixCopy = false, mrHasPlayCopy = false, mrBusyCopy = false;
size_t mrPlayCountCopy = 0;
uint32_t mrBrowseVerCopy = 0;
int    mrTrackIdxCopy = -1;
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
mrLinkCopy        = mr.fullPublicUrl();
mrPlayTitleCopy   = mr.playTitle;
mrBrowseTitleCopy = mr.browseTitle;
mrPlayIsMixCopy   = mr.playIsMix;
mrCurFolderCopy   = mrCurTrackFolder;
mrHasPlayCopy     = mr.hasPlayTracks();
mrPlayCountCopy   = mr.playCount();
mrBrowseVerCopy   = mr.browseVer;
mrTrackIdxCopy    = mrTrackIdx;
mrBusyCopy        = mrBusy;
mrStatusCopy      = mrStatusText;
mrErrCopy         = mr.lastError;
if (netMutex) xSemaphoreGive(netMutex);
String stName;
if (isPodcast) {
stName = podcastSource.hasEpisodes() ? podcastSource.getTitle() : "Подкасты";
if (podcastSource.getEpisodeCount() > 0) {
  stName += " (" + String(podcastSource.getCurrentIndex() + 1) + "/" + String(podcastSource.getEpisodeCount()) + ")";
}
} else if (isYandex) {
stName = "Яндекс Музыка";
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
if (ymSourceIdx >= 0 && ymSourceIdx < (int)ym.sources.size()) {
stName = ym.sources[ymSourceIdx].title;
}
if (netMutex) xSemaphoreGive(netMutex);
} else if (isMailru) {
String fn = (mrPlayIsMixCopy && mrCurFolderCopy.length() > 0)
? ("🔀 " + mrCurFolderCopy)
: (mrPlayTitleCopy.length() > 0 ? mrPlayTitleCopy
: (mrBrowseTitleCopy.length() > 0 ? mrBrowseTitleCopy : "Облако Mail.ru"));
stName = !mrHasPlayCopy ? fn : (fn + " (" + String(mrTrackIdxCopy + 1) + "/" + String(mrPlayCountCopy) + ")");
} else if (isBook) {
stName = bookSource.getBookTitle().length() ? bookSource.getBookTitle() : "Книга в ухе";
if (bookSource.getChapterCount() > 0) {
  stName += " (" + String(bookSource.getCurrentIndex() + 1) + "/" + String(bookSource.getChapterCount()) + ")";
}
} else if (isLbook) {
stName = lbookSource.hasBook() ? lbookSource.getBookTitle() : "Аудиокниги";
if (lbookSource.getChapterCount() > 0) {
  stName += " (" + String(lbookSource.getCurrentIndex() + 1) + "/" + String(lbookSource.getChapterCount()) + ")";
}
} else if (isMp3) {
String fn = (sdPlayIsMix && sdCurTrackFolder.length() > 0)
? ("🔀 " + sdCurTrackFolder)
: (sdPlayTitle.length() > 0 ? sdPlayTitle : localStorageName());
stName = mp3Tracks.empty() ? fn : (fn + " (" + String(currentMp3 + 1) + "/" + String(mp3Tracks.size()) + ")");
} else if (isStaroe) {
stName = staroeSource.playingArchive
  ? ("Старое Радио · Архив #" + String(staroeSource.activeArchId))
  : StaroeRadioSource::liveName(staroeSource.liveIndex);
} else if (isTorrent) {
stName = torrSource.activeTitle.length() > 0 ? torrSource.activeTitle : "Торрент (TorrServer)";
if (!torrSource.tracks.empty() && torrSource.activeTrackIdx >= 0) {
  stName += " (" + String(torrSource.activeTrackIdx + 1) + "/" + String((int)torrSource.tracks.size()) + ")";
}
} else if (isMds) {
stName = mdsSource.playingArchive ? "Модель для сборки · Архив" : MdsSource::kLiveName;
} else {
stName = stations.empty() ? "Нет станций" : stations[currentStation].name;
}
String modeStr = isMds ? "mds" : (isTorrent ? "torrent" : (isStaroe ? "staroe" : (isLbook ? "lbook" : (isBook ? "book" : (isPodcast ? "podcast" : (isYandex ? "yandex" : (isMailru ? "mailru" : (isMp3 ? "mp3" : "radio"))))))));
String json;
json.reserve(isRadio ? 16384 : 4096);
json += "{";
json += "\"fwVersion\":\"" + String(FW_VERSION) + "\",";
json += "\"ghLatestVer\":\"" + jsonEscape(ghLatestVer) + "\",";
json += "\"ghUpdateAvail\":" + String(ghUpdateAvail ? "true" : "false") + ",";
json += "\"ghCheckEn\":" + String(ghCheckEnabled ? "true" : "false") + ",\"ghAutoUpdate\":" + String(ghAutoUpdate ? "true" : "false") + ",";
json += "\"ghOtaRunning\":" + String(ghOtaRunning ? "true" : "false") + ",";
json += "\"ghOtaPct\":" + String((int)ghOtaPct) + ",";
json += "\"ghCheckMsg\":\"" + jsonEscape(ghCheckMsg) + "\",";
json += "\"chipTemp\":" + String(sysChipTempC, 1) + ",";
json += "\"cpu0\":" + String(sysCpuLoad0) + ",";
json += "\"cpu1\":" + String(sysCpuLoad1) + ",";
json += "\"freeDram\":" + String((unsigned long)ESP.getFreeHeap()) + ",";
json += "\"totalDram\":" + String((unsigned long)ESP.getHeapSize()) + ",";
json += "\"freePsram\":" + String((unsigned long)ESP.getFreePsram()) + ",";
json += "\"totalPsram\":" + String((unsigned long)ESP.getPsramSize()) + ",";
json += "\"uptimeSec\":" + String((unsigned long)(millis() / 1000UL)) + ",";
json += "\"rssi\":" + String(WiFi.status() == WL_CONNECTED ? WiFi.RSSI() : 0) + ",";
json += "\"audioBufFill\":" + String((unsigned long)audio.inBufferFilled()) + ",";
json += "\"audioBufFree\":" + String((unsigned long)audio.inBufferFree()) + ",";
json += "\"mode\":\"" + modeStr + "\",";
json += "\"localMedia\":\"" + String(activeLocalUsb ? "usb" : "sd") + "\",";
json += "\"sdMounted\":" + String(sdMounted ? "true" : "false") + ",";
json += "\"podBusy\":" + String(podBusy ? "true" : "false") + ",";
json += "\"podSearchBusy\":" + String(podSearchBusy ? "true" : "false") + ",";
json += "\"podTitle\":\"" + jsonEscape(podcastSource.getTitle()) + "\",";
json += "\"podEpisode\":\"" + jsonEscape(podcastSource.getCurrentEpisode() ? podcastSource.getCurrentEpisode()->title : "") + "\",";
json += "\"podIdx\":" + String(podcastSource.getCurrentIndex()) + ",";
json += "\"podTotal\":" + String((int)podcastSource.getEpisodeCount()) + ",";
{
  const PodcastEpisode* curPep = podcastSource.getCurrentEpisode();
  uint32_t pEl = (activeMode == MODE_PODCAST) ? (uint32_t)audio.getAudioCurrentTime() : 0;
  uint32_t pDur = (activeMode == MODE_PODCAST) ? audio.getAudioFileDuration() : 0;
  if (pDur == 0 && curPep) pDur = curPep->durationSec;
  json += "\"podElapsed\":" + String(pEl) + ",";
  json += "\"podDuration\":" + String(pDur) + ",";
}
json += "\"standby\":" + String(uiState == STATE_STANDBY ? "true" : "false") + ",";
json += "\"paused\":" + String(audioPaused ? "true" : "false") + ",";
json += "\"curFav\":" + String(isCurrentItemFav() ? "true" : "false") + ",";
json += "\"ampEnabled\":" + String((pinCfg.ampEn && pinCfg.ampPin >= 0) ? "true" : "false") + ",";
json += "\"ampOn\":" + String(ampIsOn ? "true" : "false") + ",";
json += "\"current\":" + String(currentStation) + ",";
json += "\"mp3Current\":" + String(currentMp3) + ",";
json += "\"mp3Count\":" + String(mp3Tracks.size()) + ",";
json += "\"sdOk\":" + String(localMounted() ? "true" : "false") + ",";
json += "\"usbOk\":" + String(usbMounted ? "true" : "false") + ",";
json += "\"sdBrowseVer\":" + String(sdBrowseVer) + ",";
json += "\"sdPlayFolder\":\"" + jsonEscape(sdPlayTitle) + "\",";
json += "\"sdPlayIsMix\":" + String(sdPlayIsMix ? "true" : "false") + ",";
json += "\"sdCurFolder\":\"" + jsonEscape(sdCurTrackFolder) + "\",";
json += "\"sdShuffle\":" + String(sdShuffle ? "true" : "false") + ",";
json += "\"advFolder\":" + String(sdAutoAdvanceFolder ? "true" : "false") + ",";
json += "\"volume\":" + String(volume) + ",";
json += "\"prebufPct\":" + String((int)radioPrebufPct) + ",";
json += "\"eqBass\":" + String(equalizerBassDb) + ",";
json += "\"eqTreble\":" + String(equalizerTrebleDb) + ",";
json += "\"eqLoud\":" + String(equalizerLoudness) + ",";
json += "\"eqBal\":" + String(equalizerBalance) + ",";
json += "\"eqNorm\":" + String(equalizerAutoNorm ? "true" : "false") + ",";
json += "\"srcRadio\":" + String(sourceEnabled[0] ? "true" : "false") + ",";
json += "\"srcYandex\":" + String(sourceEnabled[1] ? "true" : "false") + ",";
json += "\"srcMailru\":" + String(sourceEnabled[2] ? "true" : "false") + ",";
json += "\"srcSd\":" + String(sourceEnabled[3] ? "true" : "false") + ",";
json += "\"srcUsb\":" + String(sourceEnabled[4] ? "true" : "false") + ",";
json += "\"srcBook\":" + String(sourceEnabled[5] ? "true" : "false") + ",";
json += "\"srcLbook\":" + String(sourceEnabled[6] ? "true" : "false") + ",";
json += "\"srcStaroe\":" + String(sourceEnabled[7] ? "true" : "false") + ",";
json += "\"srcTorrent\":" + String(sourceEnabled[8] ? "true" : "false") + ",";
json += "\"srcMds\":" + String(sourceEnabled[9] ? "true" : "false") + ",";
json += "\"skinRadio\":" + String(sourceSkinId[0]) + ",";
json += "\"skinYandex\":" + String(sourceSkinId[1]) + ",";
json += "\"skinMailru\":" + String(sourceSkinId[2]) + ",";
json += "\"skinSd\":" + String(sourceSkinId[3]) + ",";
json += "\"skinUsb\":" + String(sourceSkinId[4]) + ",";
json += "\"skinBook\":" + String(sourceSkinId[5]) + ",";
json += "\"skinLbook\":" + String(sourceSkinId[6]) + ",";
json += "\"skinStaroe\":" + String(sourceSkinId[7]) + ",";
json += "\"skinTorrent\":" + String(sourceSkinId[8]) + ",";
json += "\"skinMds\":" + String(sourceSkinId[9]) + ",";
json += "\"mdsIsArch\":" + String(mdsSource.playingArchive ? "true" : "false") + ",";
json += "\"mdsElapsed\":" + String((isMds && mdsSource.playingArchive) ? (uint32_t)audio.getAudioCurrentTime() : 0UL) + ",";
json += "\"mdsDuration\":" + String((isMds && mdsSource.playingArchive) ? (uint32_t)audio.getAudioFileDuration() : 0UL) + ",";
json += "\"mdsDlActive\":" + String(mdsDlActive ? "true" : "false") + ",";
json += "\"mdsDlPct\":" + String((int)mdsDlPct) + ",";
json += "\"mdsDlMsg\":\"" + jsonEscape(mdsDlMsg) + "\",";
json += "\"torrUrl\":\"" + jsonEscape(torrSource.serverUrl) + "\",";
json += "\"torrUser\":\"" + jsonEscape(torrSource.authUser) + "\",";
json += "\"torrTitle\":\"" + jsonEscape(torrSource.activeTitle) + "\",";
json += "\"torrHash\":\"" + jsonEscape(torrSource.activeHash) + "\",";
json += "\"torrTrackIdx\":" + String(torrSource.activeTrackIdx) + ",";
json += "\"torrTrackCount\":" + String((int)torrSource.tracks.size()) + ",";
json += "\"torrBusy\":" + String(torrBusy ? "true" : "false") + ",";
json += "\"torrDlActive\":" + String(torrDlActive ? "true" : "false") + ",";
json += "\"torrDlPct\":" + String((int)torrDlPct) + ",";
json += "\"torrDlMsg\":\"" + jsonEscape(torrDlMsg) + "\",";
json += "\"staroeIsArch\":" + String(staroeSource.playingArchive ? "true" : "false") + ",";
json += "\"staroeLiveIdx\":" + String(staroeSource.liveIndex) + ",";
json += "\"staroeArchId\":" + String(staroeSource.activeArchId) + ",";
{
  uint32_t srEl = (isStaroe && staroeSource.playingArchive) ? (uint32_t)audio.getAudioCurrentTime() : 0;
  uint32_t srDur = (isStaroe && staroeSource.playingArchive) ? audio.getAudioFileDuration() : 0;
  if (isStaroe && staroeSource.playingArchive) {
    if (srDur == 0 && audio.getFileSize() > 4096) {
      uint32_t br = audio.getBitRate();
      if (br < 8000 && streamBitrateKbps >= 16) br = (uint32_t)streamBitrateKbps * 1000UL;
      if (br < 8000) br = 128000;
      srDur = (uint32_t)(((uint64_t)audio.getFileSize() * 8ULL) / br);
    }
    if (srDur == 0) {
      for (const auto& it : staroeSource.shelf) {
        if (it.id == staroeSource.activeArchId && it.durSec > 0) { srDur = it.durSec; break; }
      }
    } else {
      for (auto& it : staroeSource.shelf) {
        if (it.id == staroeSource.activeArchId && it.durSec == 0) { it.durSec = srDur; break; }
      }
    }
  }
  json += "\"staroeElapsed\":" + String(srEl) + ",";
  json += "\"staroeDuration\":" + String(srDur) + ",";
}
json += "\"menuStyle\":" + String(sourceMenuStyle) + ",";
json += "\"tftRotate180\":" + String(tftRotate180 ? "true" : "false") + ",";
json += "\"tftInvert\":" + String(tftInvert ? "true" : "false") + ",";
json += "\"tzInfo\":\"" + jsonEscape(tzInfo) + "\",";
json += "\"alarmRinging\":" + String(alarmRinging ? "true" : "false") + ",";
json += "\"alarmSnoozed\":" + String((alarmSnoozeUntilMs > 0) ? "true" : "false") + ",";
json += "\"nextAlarm\":\"" + jsonEscape(formatNextAlarmShort()) + "\",";
json += "\"mqttEnabled\":" + String(mqttHa.cfg.enabled ? "true" : "false") + ",";
json += "\"mqttConnected\":" + String(mqttHa.connected ? "true" : "false") + ",";
json += "\"mqttStatus\":\"" + jsonEscape(mqttHa.getStatusText()) + "\",";
json += "\"recActive\":" + String(radioRec.isRecording() ? "true" : "false") + ",";
json += "\"recSec\":" + String(radioRec.elapsedSec()) + ",";
json += "\"recKB\":" + String((unsigned long)(radioRec.bytesWritten / 1024UL)) + ",";
json += "\"recFile\":\"" + jsonEscape(radioRec.fileName) + "\",";
json += "\"brightPct\":" + String(constrain((int)lroundf(activeBrightness * 100.0f / 255.0f), 10, 100)) + ",";
json += "\"ssRadio\":" + String(sourceScreensaverMode[0]) + ",";
json += "\"ssYandex\":" + String(sourceScreensaverMode[1]) + ",";
json += "\"ssMailru\":" + String(sourceScreensaverMode[2]) + ",";
json += "\"ssSd\":" + String(sourceScreensaverMode[3]) + ",";
json += "\"ssUsb\":" + String(sourceScreensaverMode[4]) + ",";
json += "\"ssBook\":" + String(sourceScreensaverMode[5]) + ",";
json += "\"screenDimEnabled\":" + String(screenDimEnabled ? "true" : "false") + ",";
json += "\"screenDimSeconds\":" + String(screenDimSeconds) + ",";
json += "\"screensaverEnabled\":" + String(screensaverEnabled ? "true" : "false") + ",";
json += "\"screensaverSeconds\":" + String(screensaverSeconds) + ",";
json += "\"screenDimMode\":" + String(activeScreensaverMode()) + ",";
json += "\"autoOffEnabled\":" + String(autoOffEnabled ? "true" : "false") + ",";
json += "\"autoOffMinutes\":" + String(autoOffMinutes) + ",";
json += "\"station\":\"" + jsonEscape(stName) + "\",";
json += "\"title\":\"" + jsonEscape(streamRawTitle) + "\",";
json += "\"meta\":\"" + jsonEscape(formatStreamInfoLine()) + "\",";
const BookChapter* curBookCh = bookSource.getCurrentChapter();
uint32_t bookElSec  = isBook ? (uint32_t)audio.getAudioCurrentTime() : 0;
uint32_t bookDurSec = isBook ? (audio.getAudioFileDuration() > 0 ? audio.getAudioFileDuration() : (curBookCh ? curBookCh->duration : 0)) : 0;
bool bookBusyCopy = false;
String bookStatusCopy;
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
bookBusyCopy   = bookBusy;
bookStatusCopy = bookStatusText;
if (netMutex) xSemaphoreGive(netMutex);
json += "\"bookTitle\":\"" + jsonEscape(bookSource.getBookTitle()) + "\",";
json += "\"bookAuthor\":\"" + jsonEscape(bookSource.getBookAuthor()) + "\",";
json += "\"bookUrl\":\"" + jsonEscape(bookSource.getBookUrl()) + "\",";
json += "\"bookCover\":\"" + jsonEscape(bookSource.getBookCoverUrl()) + "\",";
json += "\"bookChapterTitle\":\"" + jsonEscape(curBookCh ? curBookCh->title : String("")) + "\",";
json += "\"bookChapter\":" + String(bookSource.getCurrentIndex() + 1) + ",";
json += "\"bookChapterCount\":" + String(bookSource.getChapterCount()) + ",";
json += "\"bookElapsed\":" + String(bookElSec) + ",";
json += "\"bookDuration\":" + String(bookDurSec) + ",";
json += "\"bookBusy\":" + String(bookBusyCopy ? "true" : "false") + ",";
json += "\"bookStatus\":\"" + jsonEscape(bookStatusCopy) + "\",";
const LocalBookChapter* curLbCh = lbookSource.getCurrentChapter();
uint32_t lbElSec = isLbook ? (uint32_t)audio.getAudioCurrentTime() : 0;
uint32_t lbDurSec = isLbook ? audio.getAudioFileDuration() : 0;
json += "\"lbookTitle\":\"" + jsonEscape(lbookSource.getBookTitle()) + "\",";
json += "\"lbookPath\":\"" + jsonEscape(lbookSource.getBookPath()) + "\",";
json += "\"lbookUsb\":" + String(lbookSource.isBookUsb() ? "true" : "false") + ",";
json += "\"lbookChapterTitle\":\"" + jsonEscape(curLbCh ? curLbCh->title : String("")) + "\",";
json += "\"lbookChapter\":" + String(lbookSource.getChapterCount() > 0 ? lbookSource.getCurrentIndex() + 1 : 0) + ",";
json += "\"lbookChapterCount\":" + String((int)lbookSource.getChapterCount()) + ",";
json += "\"lbookElapsed\":" + String(lbElSec) + ",";
json += "\"lbookDuration\":" + String(lbDurSec) + ",";
json += "\"sdCardOk\":" + String(sdMounted ? "true" : "false") + ",";
json += "\"cover\":\"" + jsonEscape(currentCoverUrl) + "\",";
json += "\"city\":\"" + jsonEscape(weatherCity) + "\",";
json += "\"weatherOk\":" + String(weatherValid ? "true" : "false") + ",";
json += "\"temp\":\"" + jsonEscape(formatTempString()) + "\",";
json += "\"weatherCode\":" + String(weatherCode) + ",";
json += "\"weatherHum\":" + String(weatherHumidity) + ",";
json += "\"weatherPres\":" + String(weatherPressureMm) + ",";
json += "\"weatherWind\":" + String(weatherWindMs, 1) + ",";
json += "\"weatherProv\":" + String((int)weatherProvider) + ",";
json += "\"weatherLat\":" + String(weatherLat, 4) + ",";
json += "\"weatherLon\":" + String(weatherLon, 4) + ",";
json += "\"weatherSensor\":" + String((unsigned long)weatherSensorId) + ",";
json += "\"weatherHasKey\":" + String(weatherApiKey.length() > 0 ? "true" : "false") + ",";
json += "\"weatherMqttTopic\":\"" + jsonEscape(weatherMqttTopic) + "\",";
// Статус Яндекс Музыки (потокобезопасный снимок)
bool ymAccOkCopy = false, ymPlusCopy = false, ymBusyCopy = false;
String ymLoginCopy, ymErrCopy;
int ymSrcCopy = 0, ymTrCopy = -1;
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
ymAccOkCopy = ym.accountOk;
ymPlusCopy  = ym.hasPlus;
ymLoginCopy = ym.login;
ymBusyCopy  = ymBusy;
ymErrCopy   = ym.lastError;
ymSrcCopy   = ymSourceIdx;
ymTrCopy    = ymTrackIdx;
if (netMutex) xSemaphoreGive(netMutex);
json += "\"ymHasToken\":" + String(ym.hasToken() ? "true" : "false") + ",";
json += "\"ymAccountOk\":" + String(ymAccOkCopy ? "true" : "false") + ",";
json += "\"ymPlus\":" + String(ymPlusCopy ? "true" : "false") + ",";
json += "\"ymLogin\":\"" + jsonEscape(ymLoginCopy) + "\",";
json += "\"ymBusy\":" + String(ymBusyCopy ? "true" : "false") + ",";
json += "\"ymError\":\"" + jsonEscape(ymErrCopy) + "\",";
json += "\"ymSourceIdx\":" + String(ymSrcCopy) + ",";
json += "\"ymTrackIdx\":" + String(ymTrCopy) + ",";
// Статус Облака Mail.ru (файловый менеджер + случайный микс — из снимка под netMutex)
json += "\"mrLink\":\"" + jsonEscape(mrLinkCopy) + "\",";
json += "\"mrPlayFolder\":\"" + jsonEscape(mrPlayTitleCopy) + "\",";
json += "\"mrPlayIsMix\":" + String(mrPlayIsMixCopy ? "true" : "false") + ",";
json += "\"mrCurFolder\":\"" + jsonEscape(mrCurFolderCopy) + "\",";
json += "\"mrPlayCount\":" + String(mrPlayCountCopy) + ",";
json += "\"mrBrowseTitle\":\"" + jsonEscape(mrBrowseTitleCopy) + "\",";
json += "\"mrBrowseVer\":" + String(mrBrowseVerCopy) + ",";
json += "\"mrCurrent\":" + String(mrTrackIdxCopy) + ",";
json += "\"mrBusy\":" + String(mrBusyCopy ? "true" : "false") + ",";
json += "\"mrStatus\":\"" + jsonEscape(mrStatusCopy) + "\",";
json += "\"mrShuffle\":" + String(mrShuffle ? "true" : "false") + ",";
json += "\"mrError\":\"" + jsonEscape(mrErrCopy) + "\"";
if (isRadio) {
json += ",\"stationsVer\":" + String(stationsVer) + ",\"stationsCount\":" + String((int)stations.size());
} else if (isYandex) {
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
json += ",\"ymSources\":[";
for (size_t i = 0; i < ym.sources.size(); i++) {
if (i > 0) json += ",";
bool isF = (ym.sources[i].type == YM_SRC_FAVS);
json += "{\"title\":\"" + jsonEscape(ym.sources[i].title) + "\",\"count\":" + String(ym.sources[i].trackCount) + ",\"isFav\":" + String(isF ? "true" : "false") + "}";
}
json += "],\"ymQueue\":[";
size_t qLim = min(ym.queue.size(), (size_t)40);
for (size_t i = 0; i < qLim; i++) {
if (i > 0) json += ",";
String label = ym.queue[i].artist.length() > 0
? (ym.queue[i].artist + " - " + ym.queue[i].title)
: ym.queue[i].title;
bool tfav = isYmFavIdUnlocked(ym.queue[i].id);
json += "{\"name\":\"" + jsonEscape(label) + "\",\"fav\":" + String(tfav ? "true" : "false") + "}";
}
json += "]";
if (netMutex) xSemaphoreGive(netMutex);
}
json += "}";
server.send(200, "application/json", json);
});
server.on("/api/mode", HTTP_POST, []() {
if (server.hasArg("m")) {
String m = server.arg("m");
if (m == "yandex") switchMode(MODE_YANDEX);
else if (m == "mailru") switchMode(MODE_MAILRU);
else if (m == "mp3") switchMode(MODE_MP3);
else if (m == "usb") { activeLocalUsb = true; switchMode(MODE_MP3); }
else if (m == "podcast") switchMode(MODE_PODCAST);
else if (m == "book") switchMode(MODE_BOOK);
else if (m == "lbook") switchMode(MODE_LBOOK);
else if (m == "staroe") switchMode(MODE_STAROE);
else if (m == "torrent") switchMode(MODE_TORRENT);
else if (m == "mds") switchMode(MODE_MDS);
else switchMode(MODE_RADIO);
}
server.send(200, "text/plain", "OK");
});
// --- API Облака Mail.ru (Файловый менеджер + Избранное) ---
server.on("/api/mr/dir", HTTP_GET, []() {
if (mrBusy) {
server.send(200, "application/json", "{\"busy\":true}");
return;
}
int reqOffset = server.hasArg("offset") ? max(0, (int)server.arg("offset").toInt()) : 0;
int reqLimit  = server.hasArg("limit")  ? constrain((int)server.arg("limit").toInt(), 1, 150) : 100;
String qRaw   = server.hasArg("q") ? server.arg("q") : "";
qRaw.trim();
String qLow   = (qRaw.length() > 0) ? utf8ToLower(qRaw.c_str()) : "";
size_t favCnt = 0;
std::vector<MailruTrack> favSnap;
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
favCnt = mrFavs.size();
if (mrBrowseIsFavs) favSnap = mrFavs;
if (netMutex) xSemaphoreGive(netMutex);
String foldersJson;
String tracksJson;
size_t totalFolders = 0;
size_t totalTracks  = 0;
size_t matchedTracks = 0;
if (mrBrowseIsFavs) {
totalTracks = favSnap.size();
tracksJson.reserve(reqLimit * 72);
if (qLow.length() == 0) {
matchedTracks = totalTracks;
size_t endIdx = min(totalTracks, (size_t)reqOffset + (size_t)reqLimit);
for (size_t i = (size_t)reqOffset; i < endIdx; i++) {
if (tracksJson.length() > 0) tracksJson += ",";
tracksJson += "{\"idx\":" + String(i) + ",\"name\":\"" + jsonEscape(favSnap[i].name) + "\",\"fav\":true}";
}
} else {
size_t added = 0;
for (size_t i = 0; i < totalTracks; i++) {
if (utf8ToLower(favSnap[i].name.c_str()).indexOf(qLow) >= 0) {
if ((int)matchedTracks >= reqOffset && (int)added < reqLimit) {
if (tracksJson.length() > 0) tracksJson += ",";
tracksJson += "{\"idx\":" + String(i) + ",\"name\":\"" + jsonEscape(favSnap[i].name) + "\",\"fav\":true}";
added++;
}
matchedTracks++;
}
}
}
} else {
totalFolders = mr.browseFolderCount();
totalTracks  = mr.browseTrackCount();
foldersJson.reserve(min(totalFolders, (size_t)100) * 48);
for (size_t i = 0; i < totalFolders; i++) {
if (qLow.length() > 0 && utf8ToLower(mr.browseFolders[i].name.c_str()).indexOf(qLow) < 0) continue;
if (foldersJson.length() > 0) foldersJson += ",";
foldersJson += "{\"idx\":" + String(i) + ",\"name\":\"" + jsonEscape(mr.browseFolders[i].name) + "\"}";
}
tracksJson.reserve(reqLimit * 72);
if (qLow.length() == 0) {
matchedTracks = totalTracks;
size_t endIdx = min(totalTracks, (size_t)reqOffset + (size_t)reqLimit);
for (size_t i = (size_t)reqOffset; i < endIdx; i++) {
if (tracksJson.length() > 0) tracksJson += ",";
bool fav = isMrFavWeblink(String(mr.browseTracks.weblinkCStr(i)));
tracksJson += "{\"idx\":" + String(i) + ",\"name\":\"" + jsonEscape(mr.browseTracks.nameAt(i)) + "\",\"fav\":" + String(fav ? "true" : "false") + "}";
}
} else {
size_t added = 0;
for (size_t i = 0; i < totalTracks; i++) {
if (utf8ToLower(mr.browseTracks.nameCStr(i)).indexOf(qLow) >= 0) {
if ((int)matchedTracks >= reqOffset && (int)added < reqLimit) {
if (tracksJson.length() > 0) tracksJson += ",";
bool fav = isMrFavWeblink(String(mr.browseTracks.weblinkCStr(i)));
tracksJson += "{\"idx\":" + String(i) + ",\"name\":\"" + jsonEscape(mr.browseTracks.nameAt(i)) + "\",\"fav\":" + String(fav ? "true" : "false") + "}";
added++;
}
matchedTracks++;
}
}
}
}
String json;
json.reserve(foldersJson.length() + tracksJson.length() + 420);
json += "{";
json += "\"busy\":false,";
json += "\"inFavs\":" + String(mrBrowseIsFavs ? "true" : "false") + ",";
json += "\"favCount\":" + String(favCnt) + ",";
json += "\"atRoot\":" + String((!mrBrowseIsFavs && mr.isAtRoot()) ? "true" : "false") + ",";
json += "\"isPlayingDir\":" + String(mrIsViewingPlayDirNow() ? "true" : "false") + ",";
json += "\"rootTitle\":\"" + jsonEscape(mr.rootTitle.length() > 0 ? mr.rootTitle : "Корень") + "\",";
json += "\"title\":\"" + jsonEscape(mrBrowseIsFavs ? "Избранное" : mr.browseTitle) + "\",";
json += "\"relPath\":\"" + jsonEscape(mrBrowseIsFavs ? "★ Избранное" : mr.browseRelPath()) + "\",";
json += "\"totalFolders\":" + String(totalFolders) + ",";
json += "\"totalTracks\":" + String(totalTracks) + ",";
json += "\"matchedTracks\":" + String(matchedTracks) + ",";
json += "\"offset\":" + String(reqOffset) + ",";
json += "\"folders\":[" + foldersJson + "],";
json += "\"tracks\":[" + tracksJson + "]";
json += "}";
server.send(200, "application/json", json);
});
server.on("/api/mr/cd", HTTP_POST, []() {
if (!mrBusy) {
if (server.hasArg("favs")) {
mrBrowseIsFavs = true;
mr.browseVer++;
if (uiState == STATE_MAILRU_MENU) { menuCursor = 0; needFullRedraw = true; }
} else if (server.hasArg("up")) {
if (mrBrowseIsFavs) {
mrBrowseIsFavs = false;
mr.browseVer++;
if (uiState == STATE_MAILRU_MENU) { menuCursor = 0; needFullRedraw = true; }
} else {
queueMailruCmd(MR_CMD_UP_DIR, 0);
}
} else if (server.hasArg("depth")) {
int d = (int)server.arg("depth").toInt();
if (mrBrowseIsFavs && d == 0) {
mrBrowseIsFavs = false;
mr.browseVer++;
if (uiState == STATE_MAILRU_MENU) { menuCursor = 0; needFullRedraw = true; }
} else {
mrBrowseIsFavs = false;
queueMailruCmd(MR_CMD_GOTO_DEPTH, d);
}
} else if (server.hasArg("idx")) {
mrBrowseIsFavs = false;
queueMailruCmd(MR_CMD_OPEN_SUBDIR, (int)server.arg("idx").toInt());
} else {
mrBrowseIsFavs = false;
queueMailruCmd(MR_CMD_GOTO_DEPTH, 0);
}
}
server.send(200, "text/plain", "OK");
});
server.on("/api/mr/playdir", HTTP_POST, []() {
activeMode = MODE_MAILRU;
uiState = STATE_MAILRU;
audioPaused = false;
audio.stopSong();
cancelCoverArt();
if (server.hasArg("idx")) {
mrBrowseIsFavs = false;
queueMailruCmd(MR_CMD_PLAY_SUBDIR, (int)server.arg("idx").toInt());
} else if (mrBrowseIsFavs) {
queueMailruCmd(MR_CMD_PLAY_FAVS, 0);
} else {
queueMailruCmd(MR_CMD_PLAY_BROWSE, 0);
}
server.send(200, "text/plain", "OK");
});
server.on("/api/mr/playshuffle", HTTP_POST, []() {
activeMode = MODE_MAILRU;
uiState = STATE_MAILRU;
audioPaused = false;
audio.stopSong();
cancelCoverArt();
if (server.hasArg("idx")) {
mrBrowseIsFavs = false;
queueMailruCmd(MR_CMD_PLAY_SHUFFLE_SUB, (int)server.arg("idx").toInt());
} else if (mrBrowseIsFavs) {
queueMailruCmd(MR_CMD_PLAY_FAVS_SHUFFLE, 0);
} else {
queueMailruCmd(MR_CMD_PLAY_SHUFFLE_CUR, 0);
}
server.send(200, "text/plain", "OK");
});
server.on("/api/mr/playfav", HTTP_POST, []() {
bool shuf = (server.hasArg("shuf") && server.arg("shuf").toInt() != 0);
activeMode = MODE_MAILRU;
uiState = STATE_MAILRU;
audioPaused = false;
audio.stopSong();
cancelCoverArt();
queueMailruCmd(shuf ? MR_CMD_PLAY_FAVS_SHUFFLE : MR_CMD_PLAY_FAVS, 0);
server.send(200, "text/plain", "OK");
});
server.on("/api/mr/fav", HTTP_POST, []() {
if (server.hasArg("id") && !mrBusy) {
int id = (int)server.arg("id").toInt();
bool setFav = (!server.hasArg("v") || server.arg("v").toInt() != 0);
if (mrBrowseIsFavs) {
String wl;
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
if (id >= 0 && id < (int)mrFavs.size()) wl = mrFavs[id].weblink;
if (netMutex) xSemaphoreGive(netMutex);
if (!setFav && wl.length() > 0) removeMrFav(wl);
} else if (id >= 0 && id < (int)mr.browseTrackCount()) {
MailruTrack tr = mr.browseTracks.get(id);
if (setFav) addMrFav(tr);
else removeMrFav(tr.weblink);
}
needFullRedraw = true;
}
server.send(200, "text/plain", "OK");
});
server.on("/api/mr/link", HTTP_POST, []() {
String link = server.hasArg("link") ? server.arg("link") : "";
// FIX: вызов клиента вынесен из-под netMutex (защита от дедлока,
// если внутри клиента есть блокировка тем же нерекурсивным мьютексом)
mr.saveLink(link);
bool hasLnk = mr.hasLink();
mrBrowseIsFavs = false;
xSemaphoreTake(netMutex, portMAX_DELAY);
mrTrackIdx = 0;
mrConsecutiveFails = 0;
xSemaphoreGive(netMutex);
if (hasLnk) {
activeMode = MODE_MAILRU;
uiState = STATE_MAILRU;
audioPaused = false;
audio.stopSong();
cancelCoverArt();
queueMailruCmd(MR_CMD_LOAD_ROOT, 0);
} else if (activeMode == MODE_MAILRU) {
audio.stopSong();
trackName = "";
trackArtist = "";
streamRawTitle = "";
needFullRedraw = true;
}
server.send(200, "text/plain", "OK");
});
server.on("/api/mr/play", HTTP_POST, []() {
if (server.hasArg("id")) {
int id = (int)server.arg("id").toInt();
activeMode = MODE_MAILRU;
uiState = STATE_MAILRU;
audioPaused = false;
audio.stopSong();
cancelCoverArt();
queueMailruCmd(mrBrowseIsFavs ? MR_CMD_PLAY_FAVS : MR_CMD_PLAY_BROWSE, id);
}
server.send(200, "text/plain", "OK");
});
server.on("/api/mr/cmd", HTTP_POST, []() {
if (server.hasArg("c")) {
String c = server.arg("c");
if (c == "next") {
audio.stopSong();
cancelCoverArt();
queueMailruCmd(MR_CMD_NEXT);
} else if (c == "prev") {
audio.stopSong();
cancelCoverArt();
queueMailruCmd(MR_CMD_PREV);
} else if (c == "pause") {
if (activeMode == MODE_MAILRU && !mrBusy && mr.hasPlayTracks()) {
audio.pauseResume();
audioPaused = !audioPaused;
if (audioPaused) {
vuTargetL = vuTargetR = vuPeakTargetL = vuPeakTargetR = 0.0f;
vuSmoothL = vuSmoothR = vuPeakL = vuPeakR = 0.0f;
vuLastEventMs = 0;
}
needFullRedraw = true;
}
} else if (c == "shuffle") {
mrShuffle = !mrShuffle;
persistCurrentMailruPlayback();
needFullRedraw = true;
} else if (c == "refresh") {
mrBrowseIsFavs = false;
queueMailruCmd(MR_CMD_REFRESH_DIR, 0);
}
}
server.send(200, "text/plain", "OK");
});
// --- API аудиокниг «Книга в ухе» (неблокирующая загрузка через netBackgroundTask) ---
server.on("/api/book/open", HTTP_POST, []() {
if (!server.hasArg("url")) { server.send(400, "text/plain", "No url"); return; }
String url = normalizeBookUrl(server.arg("url"));
if (url.length() < 12) { server.send(400, "text/plain", "Bad url"); return; }
queueBookCmd(BOOK_CMD_OPEN_PLAY, url);
server.send(200, "application/json", "{\"ok\":true,\"busy\":true}");
});
server.on("/api/book/play", HTTP_POST, []() {
if (!server.hasArg("idx")) { server.send(400, "text/plain", "No idx"); return; }
int idx = server.arg("idx").toInt();
String url = server.hasArg("url") ? normalizeBookUrl(server.arg("url")) : bookSource.getBookUrl();
if (url.length() > 0 && url != bookSource.getBookUrl()) {
  queueBookCmd(BOOK_CMD_PLAY_CHAPTER, url, idx);
  server.send(200, "application/json", "{\"ok\":true,\"busy\":true}");
  return;
}
if (bookSource.setChapter((size_t)idx)) {
  activeMode = MODE_BOOK;
  uiState    = STATE_BOOK;
  bookScreen = BOOK_SCR_PLAYER;
  bookPlayCurrentChapter(0);
  server.send(200, "application/json", "{\"ok\":true,\"busy\":false}");
} else if (url.length() > 0) {
  queueBookCmd(BOOK_CMD_PLAY_CHAPTER, url, idx);
  server.send(200, "application/json", "{\"ok\":true,\"busy\":true}");
} else {
  server.send(400, "text/plain", "Bad idx");
}
});
server.on("/api/book/cmd", HTTP_POST, []() {
String c = server.hasArg("c") ? server.arg("c") : "";
if (c == "next") {
  if (bookSource.nextChapter()) bookPlayCurrentChapter(0);
} else if (c == "prev") {
  if (bookSource.prevChapter()) bookPlayCurrentChapter(0);
} else if (c == "pause") {
  audio.pauseResume();
  audioPaused = !audioPaused;
  if (audioPaused) bookSource.saveProgress(audio.getAudioFilePosition());
} else if (c == "ff") {
  if (audio.isRunning() && !audioPaused && audio.getBitRate() > 0 && audio.getFileSize() > 4096 && audio.getAudioFileDuration() > 0) {
    audio.setTimeOffset(30);
    bookRestorePos = 0;
    bookSaveSoonAtMs = millis() + 1500UL;
  }
} else if (c == "rw") {
  if (audio.isRunning() && !audioPaused && audio.getBitRate() > 0 && audio.getFileSize() > 4096 && audio.getAudioFileDuration() > 0) {
    audio.setTimeOffset(-30);
    bookRestorePos = 0;
    bookSaveSoonAtMs = millis() + 1500UL;
  }
}
needFullRedraw = true;
server.send(200, "text/plain", "OK");
});
server.on("/api/book/add", HTTP_POST, []() {
bookSource.addCurrentToShelf();
server.send(200, "text/plain", "OK");
});
server.on("/api/book/del", HTTP_POST, []() {
String url = server.hasArg("url") ? server.arg("url") : "";
if (url.length() == 0) { server.send(400, "text/plain", "No url"); return; }
bool ok = bookSource.removeFromShelf(url);
server.send(200, "text/plain", ok ? "OK" : "NOT_FOUND");
});
server.on("/api/book/shelf", HTTP_GET, []() {
const auto& shelf = bookSource.getBookshelf();
String json = "{\"books\":[";
for (size_t i = 0; i < shelf.size(); ++i) {
  if (i) json += ",";
  json += "{\"title\":\"" + jsonEscape(shelf[i].title) + "\",\"author\":\"" + jsonEscape(shelf[i].author) + "\",\"url\":\"" + jsonEscape(shelf[i].url) + "\",\"cover\":\"" + jsonEscape(shelf[i].coverUrl) + "\",\"ch\":" + String(shelf[i].chapterIndex + 1) + ",\"total\":" + String(shelf[i].totalChapters) + "}";
}
json += "]}";
server.send(200, "application/json", json);
});
server.on("/api/book/search", HTTP_GET, []() {
  String q = server.hasArg("q") ? server.arg("q") : "";
  q.trim();
  if (q.length() < 2) {
    server.send(400, "application/json", "{\"ok\":false,\"err\":\"Слишком короткий запрос\"}");
    return;
  }
  bool busyNow = false;
  bool readyNow = false;
  String err;
  std::vector<BookSearchItem> items;
  if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
  if (bookSearchBusy) {
    busyNow = true;
  } else if (bookSearchQuery == q) {
    readyNow = true;
    err = bookSearchErr;
    items = bookSearchResults;
  }
  if (netMutex) xSemaphoreGive(netMutex);
  if (busyNow) {
    server.send(200, "application/json", "{\"ok\":true,\"busy\":true}");
    return;
  }
  if (!readyNow) {
    queueBookCmd(BOOK_CMD_SEARCH, q, -1);
    server.send(200, "application/json", "{\"ok\":true,\"busy\":true}");
    return;
  }
  if (err.length() > 0) {
    server.send(200, "application/json", "{\"ok\":false,\"busy\":false,\"err\":\"" + jsonEscape(err) + "\"}");
    return;
  }
  String json = "{\"ok\":true,\"busy\":false,\"items\":[";
  for (size_t i = 0; i < items.size(); ++i) {
    if (i) json += ",";
    json += "{\"title\":\"" + jsonEscape(items[i].title) +
            "\",\"author\":\"" + jsonEscape(items[i].author) +
            "\",\"reader\":\"" + jsonEscape(items[i].reader) +
            "\",\"dur\":\"" + jsonEscape(items[i].duration) +
            "\",\"url\":\"" + jsonEscape(items[i].url) +
            "\",\"cover\":\"" + jsonEscape(items[i].coverUrl) + "\"}";
  }
  json += "]}";
  server.send(200, "application/json", json);
});
server.on("/api/book/chapters", HTTP_GET, []() {
String url = server.hasArg("url") ? server.arg("url") : "";
if (url.length() == 0) { server.send(400, "text/plain", "No url"); return; }
url = normalizeBookUrl(url);
std::vector<BookChapter> chapters;
String title;
// 1) Мгновенно из RAM / дискового кэша (0 мс, без сети)
bool found = bookSource.getCachedChaptersList(url, chapters, title);
// 2) Или из результата фоновой загрузки
bool busyNow = false;
if (!found) {
  if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
  if (bookFetchedChaptersUrl == url && !bookFetchedChapters.empty()) {
    chapters = bookFetchedChapters;
    title    = bookFetchedChaptersTitle;
    found    = true;
  } else {
    busyNow = bookChaptersBusy;
  }
  if (netMutex) xSemaphoreGive(netMutex);
}
if (found) {
  String json = "{\"ok\":true,\"busy\":false,\"title\":\"" + jsonEscape(title) + "\",\"chapters\":[";
  for (size_t i = 0; i < chapters.size(); ++i) {
    if (i) json += ",";
    json += "{\"title\":\"" + jsonEscape(chapters[i].title) + "\",\"idx\":" + String(i) + ",\"dur\":" + String(chapters[i].duration) + "}";
  }
  json += "]}";
  server.send(200, "application/json", json);
  return;
}
if (!busyNow) queueBookCmd(BOOK_CMD_FETCH_CHAPTERS, url);
server.send(200, "application/json", "{\"ok\":true,\"busy\":true,\"title\":\"\",\"chapters\":[]}");
});
// --- API локальных аудиокниг (microSD / USB) ---
server.on("/api/lbook/browse", HTTP_GET, []() {
  bool isUsb = (server.hasArg("media") && server.arg("media") == "usb");
  String path = server.hasArg("path") ? LocalBookSource::normalizePath(server.arg("path")) : "/";
  if (isUsb) { if (!usbMounted) mountAndScanUSB(); } else { if (!sdMounted) mountAndScanSD(); }
  if (!(isUsb ? usbMounted : sdMounted)) {
    server.send(200, "application/json", String("{\"ok\":false,\"mounted\":false,\"media\":\"") + (isUsb ? "usb" : "sd") + "\",\"path\":\"/\",\"audioHere\":0,\"dirs\":[]}");
    return;
  }
  fs::FS& fs = isUsb ? (fs::FS&)USBMSCFS : (fs::FS&)SD;
  std::vector<LocalBookDirEntry> dirs;
  int audioHere = 0;
  LocalBookSource::browseDirectory(fs, path, dirs, audioHere);
  String json = "{\"ok\":true,\"mounted\":true,\"media\":\"";
  json += isUsb ? "usb" : "sd";
  json += "\",\"path\":\"" + jsonEscape(path) + "\",\"audioHere\":" + String(audioHere) + ",\"dirs\":[";
  for (size_t i = 0; i < dirs.size(); ++i) {
    if (i) json += ",";
    json += "{\"name\":\"" + jsonEscape(dirs[i].name) + "\",\"path\":\"" + jsonEscape(dirs[i].path) + "\",\"cnt\":" + String(dirs[i].audioCount) + "}";
  }
  json += "]}";
  server.send(200, "application/json", json);
});
server.on("/api/lbook/open", HTTP_POST, []() {
  bool isUsb = (server.hasArg("media") && server.arg("media") == "usb");
  if (!server.hasArg("path")) { server.send(400, "text/plain", "No path"); return; }
  String path = LocalBookSource::normalizePath(server.arg("path"));
  if (isUsb) { if (!usbMounted) mountAndScanUSB(); } else { if (!sdMounted) mountAndScanSD(); }
  if (!(isUsb ? usbMounted : sdMounted)) {
    server.send(200, "application/json", "{\"ok\":false,\"err\":\"Носитель не подключён\"}");
    return;
  }
  if (activeMode == MODE_LBOOK && lbookSource.hasBook() &&
      (isUsb != lbookSource.isBookUsb() || path != lbookSource.getBookPath())) {
    saveCurrentLbookProgressSafe();
  }
  if (!lbookSource.openBook(isUsb, path, true)) {
    server.send(200, "application/json", "{\"ok\":false,\"err\":\"" + jsonEscape(lbookSource.getLastError()) + "\"}");
    return;
  }
  activeMode = MODE_LBOOK;
  uiState    = STATE_LBOOK;
  saveLastPlaybackCommon(MODE_LBOOK);
  lbookPlayCurrentChapter(lbookSource.getSavedBytePos());
  server.send(200, "application/json", "{\"ok\":true,\"title\":\"" + jsonEscape(lbookSource.getBookTitle()) + "\",\"chapters\":" + String((int)lbookSource.getChapterCount()) + "}");
});
server.on("/api/lbook/play", HTTP_POST, []() {
  if (!server.hasArg("idx")) { server.send(400, "text/plain", "No idx"); return; }
  int idx = server.arg("idx").toInt();
  bool hasPath = server.hasArg("path");
  bool isUsb = hasPath ? (server.hasArg("media") && server.arg("media") == "usb") : lbookSource.isBookUsb();
  String path = hasPath ? LocalBookSource::normalizePath(server.arg("path")) : lbookSource.getBookPath();
  if (path.length() == 0) { server.send(400, "text/plain", "No book"); return; }
  if (isUsb != lbookSource.isBookUsb() || path != lbookSource.getBookPath() || !lbookSource.hasBook()) {
    if (isUsb) { if (!usbMounted) mountAndScanUSB(); } else { if (!sdMounted) mountAndScanSD(); }
    if (!(isUsb ? usbMounted : sdMounted) || !lbookSource.openBook(isUsb, path, false)) {
      server.send(200, "application/json", "{\"ok\":false,\"err\":\"Не удалось открыть книгу\"}");
      return;
    }
  }
  if (!lbookSource.setChapter((size_t)idx)) {
    server.send(400, "text/plain", "Bad idx");
    return;
  }
  activeMode = MODE_LBOOK;
  uiState    = STATE_LBOOK;
  saveLastPlaybackCommon(MODE_LBOOK);
  lbookPlayCurrentChapter(0);
  server.send(200, "application/json", "{\"ok\":true}");
});
server.on("/api/lbook/cmd", HTTP_POST, []() {
  String c = server.hasArg("c") ? server.arg("c") : "";
  if (c == "next") {
    if (lbookSource.nextChapter()) lbookPlayCurrentChapter(0);
  } else if (c == "prev") {
    if (lbookSource.prevChapter()) lbookPlayCurrentChapter(0);
  } else if (c == "pause") {
    audio.pauseResume();
    audioPaused = !audioPaused;
    if (audioPaused) saveCurrentLbookProgressSafe();
  } else if (c == "ff") {
    audio.setTimeOffset(30);
    lbookSaveSoonAtMs = millis() + 1500UL;
  } else if (c == "rw") {
    audio.setTimeOffset(-30);
    lbookSaveSoonAtMs = millis() + 1500UL;
  }
  needFullRedraw = true;
  server.send(200, "text/plain", "OK");
});
server.on("/api/lbook/del", HTTP_POST, []() {
  bool isUsb = (server.hasArg("media") && server.arg("media") == "usb");
  String path = server.hasArg("path") ? server.arg("path") : "";
  if (path.length() == 0) { server.send(400, "text/plain", "No path"); return; }
  bool ok = lbookSource.removeFromShelf(isUsb, path);
  server.send(200, "text/plain", ok ? "OK" : "NOT_FOUND");
});
server.on("/api/lbook/shelf", HTTP_GET, []() {
  const auto& shelf = lbookSource.getBookshelf();
  String json = "{\"books\":[";
  for (size_t i = 0; i < shelf.size(); ++i) {
    if (i) json += ",";
    json += "{\"media\":\"" + String(shelf[i].isUsb ? "usb" : "sd") + "\",\"path\":\"" + jsonEscape(shelf[i].path) + "\",\"title\":\"" + jsonEscape(shelf[i].title) + "\",\"ch\":" + String(shelf[i].chapterIndex + 1) + ",\"total\":" + String(shelf[i].totalChapters) + "}";
  }
  json += "]}";
  server.send(200, "application/json", json);
});
server.on("/api/lbook/chapters", HTTP_GET, []() {
  bool isUsb = (server.hasArg("media") && server.arg("media") == "usb");
  String path = server.hasArg("path") ? LocalBookSource::normalizePath(server.arg("path")) : "";
  if (path.length() == 0) { server.send(400, "text/plain", "No path"); return; }
  std::vector<LocalBookChapter> chs;
  if (lbookSource.hasBook() && lbookSource.isBookUsb() == isUsb && lbookSource.getBookPath() == path) {
    chs = lbookSource.getChapters();
  } else {
    if (isUsb) { if (!usbMounted) mountAndScanUSB(); } else { if (!sdMounted) mountAndScanSD(); }
    if (isUsb ? usbMounted : sdMounted) {
      fs::FS& fs = isUsb ? (fs::FS&)USBMSCFS : (fs::FS&)SD;
      LocalBookSource::scanChapters(fs, path, chs);
    }
  }
  String json = "{\"ok\":true,\"chapters\":[";
  for (size_t i = 0; i < chs.size(); ++i) {
    if (i) json += ",";
    json += "{\"title\":\"" + jsonEscape(chs[i].title) + "\",\"idx\":" + String((int)i) + "}";
  }
  json += "]}";
  server.send(200, "application/json", json);
});
// --- API Яндекс Музыки ---
server.on("/api/ym/token", HTTP_POST, []() {
String tok = server.hasArg("token") ? server.arg("token") : "";
queueYandexTokenUpdate(tok);
server.send(200, "text/plain", "OK");
});
server.on("/api/ym/source", HTTP_POST, []() {
if (server.hasArg("id")) {
int id = server.arg("id").toInt();
activeMode = MODE_YANDEX;
uiState = STATE_YANDEX;
audioPaused = false;
audio.stopSong();
cancelCoverArt();
queueYandexCmd(YM_CMD_SELECT_SOURCE, id);
}
server.send(200, "text/plain", "OK");
});
server.on("/api/ym/play", HTTP_POST, []() {
if (server.hasArg("id")) {
int id = server.arg("id").toInt();
activeMode = MODE_YANDEX;
uiState = STATE_YANDEX;
audioPaused = false;
audio.stopSong();
cancelCoverArt();
queueYandexCmd(YM_CMD_PLAY_INDEX, id);
}
server.send(200, "text/plain", "OK");
});
server.on("/api/ym/fav", HTTP_POST, []() {
if (server.hasArg("id")) {
int id = (int)server.arg("id").toInt();
bool setFav = (!server.hasArg("v") || server.arg("v").toInt() != 0);
YmTrack tr;
bool valid = false;
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
if (id >= 0 && id < (int)ym.queue.size()) { tr = ym.queue[id]; valid = true; }
if (netMutex) xSemaphoreGive(netMutex);
if (valid) {
if (setFav) addYmFav(tr);
else removeYmFav(tr.id);
needFullRedraw = true;
}
}
server.send(200, "text/plain", "OK");
});
server.on("/api/fav/current", HTTP_POST, []() {
toggleCurrentFavorite();
server.send(200, "text/plain", "OK");
});
server.on("/api/ym/cmd", HTTP_POST, []() {
if (server.hasArg("c")) {
String c = server.arg("c");
if (c == "next") {
audio.stopSong();
cancelCoverArt();
queueYandexCmd(YM_CMD_NEXT, 0, true);
} else if (c == "prev") {
audio.stopSong();
cancelCoverArt();
queueYandexCmd(YM_CMD_PREV);
} else if (c == "pause") {
if (activeMode == MODE_YANDEX && !ymBusy) {
audio.pauseResume();
audioPaused = !audioPaused;
if (audioPaused) {
vuTargetL = vuTargetR = vuPeakTargetL = vuPeakTargetR = 0.0f;
vuSmoothL = vuSmoothR = vuPeakL = vuPeakR = 0.0f;
vuLastEventMs = 0;
}
needFullRedraw = true;
}
} else if (c == "refresh") {
if (activeMode == MODE_YANDEX) {
audio.stopSong();
cancelCoverArt();
}
queueYandexCmd(YM_CMD_INIT_ACCOUNT);
}
}
server.send(200, "text/plain", "OK");
});
server.on("/api/city", HTTP_POST, []() {
if (server.hasArg("name")) setWeatherCity(server.arg("name"));
server.send(200, "text/plain", "OK");
});
server.on("/api/weather", HTTP_POST, []() {
  xSemaphoreTake(netMutex, portMAX_DELAY);
  if (server.hasArg("city")) {
    String c = server.arg("city"); c.trim();
    if (c.length() > 0) weatherCity = c;
  }
  if (server.hasArg("lat") && server.hasArg("lon") &&
      server.arg("lat").length() > 0 && server.arg("lon").length() > 0) {
    weatherLat = server.arg("lat").toFloat();
    weatherLon = server.arg("lon").toFloat();
    weatherCoordsOk = true;
  } else if (server.hasArg("city")) {
    weatherCoordsOk = false;
  }
  if (server.hasArg("prov")) weatherProvider = (uint8_t)constrain(server.arg("prov").toInt(), 0, 3);
  if (server.hasArg("sensor")) weatherSensorId = (uint32_t)server.arg("sensor").toInt();
  if (server.hasArg("key")) {
    String k = server.arg("key"); k.trim();
    if (k.length() > 0) weatherApiKey = k;
  }
  if (server.hasArg("clearKey") && server.arg("clearKey") == "1") weatherApiKey = "";
  if (server.hasArg("mqttTopic")) {
    String mt = server.arg("mqttTopic"); mt.trim();
    weatherMqttTopic = mt;
  }
  weatherReqNow = true;
  xSemaphoreGive(netMutex);
  saveWeatherConfig();
  needFullRedraw = true;
  server.send(200, "text/plain", "OK");
});
server.on("/api/stations", HTTP_GET, []() {
server.setContentLength(CONTENT_LENGTH_UNKNOWN);
server.send(200, "application/json", "");
String chunk = "{\"ver\":" + String(stationsVer) + ",\"stations\":[";
for (size_t i = 0; i < stations.size(); i++) {
  if (i > 0) chunk += ",";
  String logoH = LittleFS.exists(stationLogoPath(stations[i].url).c_str()) ? stationLogoHash(stations[i].url) : "";
  chunk += "{\"name\":\"" + jsonEscape(stations[i].name) +
           "\",\"url\":\"" + jsonEscape(stations[i].url) +
           "\",\"fav\":" + String(stations[i].favorite ? "true" : "false") +
           ",\"genre\":\"" + jsonEscape(stations[i].genre) +
           "\",\"logo\":\"" + logoH + "\"}";
  if (chunk.length() >= 2048) {
    server.sendContent(chunk);
    chunk = "";
    if (audio.isRunning() && uiState != STATE_STANDBY) audio.loop();
  }
}
chunk += "]}";
server.sendContent(chunk);
server.sendContent("");
});
server.on("/api/add", HTTP_POST, []() {
if (server.hasArg("name") && server.hasArg("url")) {
String name = server.arg("name");
String url = server.arg("url");
String genre = server.hasArg("genre") ? server.arg("genre") : "";
name.replace("|", " "); name.trim();
url.trim();
genre.replace("|", " "); genre.trim();
if (genre.length() > 24) genre = genre.substring(0, 24);
if (name.length() > 0 && url.length() > 0) {
stations.push_back({name, url, false, genre});
saveStations();
if (stations.size() == 1 && activeMode == MODE_RADIO && uiState != STATE_STANDBY) playStation(0);
}
}
server.send(200, "text/plain", "OK");
});
server.on("/api/del", HTTP_POST, []() {
if (server.hasArg("id")) {
deleteStationAt((int)server.arg("id").toInt(), (uiState == STATE_RADIO_MENU), true);
}
server.send(200, "text/plain", "OK");
});
server.on("/api/station/move", HTTP_POST, []() {
int idx = server.hasArg("id") ? server.arg("id").toInt() : -1;
int dir = server.hasArg("dir") ? server.arg("dir").toInt() : 0;
int dst = idx + (dir < 0 ? -1 : (dir > 0 ? 1 : 0));
if (idx >= 0 && idx < (int)stations.size() && dst >= 0 && dst < (int)stations.size() && idx != dst) {
  std::swap(stations[idx], stations[dst]);
  if (currentStation == idx) currentStation = dst;
  else if (currentStation == dst) currentStation = idx;
  saveStations();
  needFullRedraw = true;
}
server.send(200, "text/plain", "OK");
});
server.on("/api/station/genre", HTTP_POST, []() {
int idx = server.hasArg("id") ? server.arg("id").toInt() : -1;
if (idx >= 0 && idx < (int)stations.size()) {
  String g = server.hasArg("genre") ? server.arg("genre") : "";
  g.replace("|", " "); g.replace("\r", ""); g.replace("\n", ""); g.trim();
  if (g.length() > 24) g = g.substring(0, 24);
  stations[idx].genre = g;
  saveStations();
  needFullRedraw = true;
}
server.send(200, "text/plain", "OK");
});
server.on("/api/stations/reset", HTTP_POST, []() {
  stations.clear();
  for (size_t i = 0; i < DEFAULT_STATIONS_COUNT; i++) {
    stations.push_back({DEFAULT_STATIONS[i].name, DEFAULT_STATIONS[i].url, false, ""});
  }
  currentStation = 0;
  saveStations();
  stationsVer++;
  if (activeMode == MODE_RADIO && uiState != STATE_STANDBY) {
    pendingRadioPlayIdx = 0;
    pendingRadioKeepMenu = false;
  }
  needFullRedraw = true;
  server.send(200, "text/plain", "OK");
});
server.on("/api/stations/clear", HTTP_POST, []() {
stations.clear();
currentStation = 0;
saveStations();
if (activeMode == MODE_RADIO) {
  audio.stopSong();
  cancelCoverArt();
  streamStationName = "Список пуст";
  trackName = ""; trackArtist = ""; streamRawTitle = "";
}
needFullRedraw = true;
server.send(200, "text/plain", "OK");
});
server.on("/api/stations/import", HTTP_POST, []() {
bool replaceAll = (server.hasArg("replace") && server.arg("replace") == "1");
String body = server.arg("plain");
if (body.length() == 0) {
  server.send(400, "text/plain", "Empty body");
  return;
}
if (replaceAll) {
  stations.clear();
  currentStation = 0;
}
int added = 0;
int pos = 0;
const int blen = (int)body.length();
while (pos < blen && stations.size() < 500) {
  int nl = body.indexOf('\n', pos);
  if (nl < 0) nl = blen;
  String line = body.substring(pos, nl);
  pos = nl + 1;
  line.trim();
  if (line.length() == 0) continue;
  int sep1 = line.indexOf('|');
  if (sep1 <= 0) continue;
  String name = line.substring(0, sep1);
  String rest = line.substring(sep1 + 1);
  int sep2 = rest.indexOf('|');
  String url = (sep2 > 0) ? rest.substring(0, sep2) : rest;
  bool fav = false;
  String genre = "";
  if (sep2 > 0) {
    String tail = rest.substring(sep2 + 1);
    int sep3 = tail.indexOf('|');
    if (sep3 >= 0) {
      fav = (tail.substring(0, sep3).toInt() == 1);
      genre = tail.substring(sep3 + 1);
    } else {
      fav = (tail.toInt() == 1);
    }
  }
  name.replace("|", " "); name.trim();
  url.trim();
  genre.replace("|", " "); genre.trim();
  if (genre.length() > 24) genre = genre.substring(0, 24);
  if (name.length() == 0) name = "Radio";
  if (name.length() > 64) name = name.substring(0, 64);
  if (!url.startsWith("http://") && !url.startsWith("https://")) continue;
  if (hasStationUrl(url)) continue;
  stations.push_back({name, url, fav, genre});
  added++;
}
saveStations();
if (activeMode == MODE_RADIO && uiState != STATE_STANDBY && !stations.empty() && (replaceAll || !audio.isRunning())) {
  playStation(0);
}
needFullRedraw = true;
server.send(200, "application/json", "{\"added\":" + String(added) + ",\"total\":" + String((int)stations.size()) + "}");
});
server.on("/api/fav", HTTP_POST, []() {
if (server.hasArg("id")) {
int id = (int)server.arg("id").toInt();
bool setFav = (!server.hasArg("v") || server.arg("v").toInt() != 0);
if (setFav) addStationToFavorites(id);
else removeStationFromFavorites(id);
}
server.send(200, "text/plain", "OK");
});
server.on("/api/play", HTTP_POST, []() {
if (server.hasArg("id")) {
  pendingRadioPlayIdx = server.arg("id").toInt();
  pendingRadioKeepMenu = false;
}
server.send(200, "text/plain", "OK");
});
server.on("/api/radio/preview", HTTP_POST, []() {
String url = server.arg("url"); url.trim();
String name = server.arg("name"); name.trim();
if (!url.startsWith("http://") && !url.startsWith("https://")) {
  server.send(400, "text/plain", "Bad URL");
  return;
}
if (uiState == STATE_STANDBY) saveStandbySettings(false);
activeMode = MODE_RADIO;
uiState = STATE_RADIO;
audioPaused = false;
isScreenDimmed = false;
tft.setBrightness(activeBrightness);
if (!ampIsOn && !ampManualMute) scheduleAmpOn(AMP_ON_DELAY_MS);
audio.stopSong();
audio.setVolume(volume);
cancelCoverArt();
streamStationName = name.length() ? name : "Radio Preview";
trackName = ""; trackArtist = ""; streamRawTitle = "";
audio.connecttohost(url.c_str());
needFullRedraw = true;
server.send(200, "text/plain", "OK");
});
server.on("/api/seekto", HTTP_POST, []() {
if (activeMode != MODE_BOOK && activeMode != MODE_LBOOK && activeMode != MODE_PODCAST &&
    !(activeMode == MODE_STAROE && staroeSource.playingArchive)) {
  server.send(400, "text/plain", "Not seekable");
  return;
}
if (!audio.isRunning() || audioPaused || audio.getFileSize() <= 4096) {
  server.send(409, "text/plain", "Stream not ready");
  return;
}
int pct = constrain(server.arg("pct").toInt(), 0, 995);
uint32_t fsize = audio.getFileSize();
if (fsize > 4096) {
  uint32_t targetPos = (uint32_t)(((uint64_t)fsize * (uint64_t)pct) / 1000ULL);
  audio.setAudioFilePosition(targetPos);
  if (activeMode == MODE_LBOOK) lbookSaveSoonAtMs = millis() + 1500UL;
  else if (activeMode == MODE_PODCAST) podSaveSoonAtMs = millis() + 1500UL;
  else if (activeMode == MODE_STAROE) staroeLastSaveMs = millis();
  else if (activeMode == MODE_BOOK) {
    bookWatchPos = targetPos;
    bookRestorePos = 0;
    bookSaveSoonAtMs = millis() + 1500UL;
  }
  needFullRedraw = true;
  server.send(200, "text/plain", "OK");
} else {
  server.send(400, "text/plain", "No file size");
}
});
// --- API Файлового менеджера microSD (Winamp + Избранное) ---
server.on("/api/mp3/media", HTTP_POST, []() {
bool wantUsb = (server.hasArg("m") && server.arg("m") == "usb");
if (wantUsb != activeLocalUsb || browseIsUsb != wantUsb || !localMounted()) {
  if (activeMode == MODE_MP3) {
    audio.stopSong();
    cancelCoverArt();
  }
  activeLocalUsb = wantUsb;
  if (wantUsb) mountAndScanUSB(); else mountAndScanSD();
  if (activeMode == MODE_MP3 && uiState == STATE_MP3_MENU) { menuCursor = 0; needFullRedraw = true; }
}
server.send(200, "application/json",
            "{\"ok\":" + String(localMounted() ? "true" : "false") +
            ",\"media\":\"" + String(activeLocalUsb ? "usb" : "sd") + "\"}");
});
// --- API Подкастов (RSS + поиск iTunes) ---
server.on("/api/podcast/search", HTTP_POST, []() {
  String q = server.hasArg("q") ? server.arg("q") : "";
  q.trim();
  if (q.length() < 2) { server.send(400, "text/plain", "Query too short"); return; }
  queuePodcastCmd(POD_CMD_SEARCH, q, -1);
  server.send(200, "application/json", "{\"ok\":true,\"busy\":true}");
});
server.on("/api/podcast/open", HTTP_POST, []() {
  String url = server.hasArg("url") ? server.arg("url") : "";
  url.trim();
  if (!url.startsWith("http")) { server.send(400, "text/plain", "Bad URL"); return; }
  if (activeMode == MODE_PODCAST) saveCurrentPodcastProgressSafe();
  activeMode = MODE_PODCAST;
  uiState = STATE_PODCAST;
  saveLastPlaybackCommon(MODE_PODCAST);
  audio.stopSong();
  cancelCoverArt();
  queuePodcastCmd(POD_CMD_OPEN_PLAY, url, -1);
  server.send(200, "application/json", "{\"ok\":true,\"busy\":true}");
});
server.on("/api/podcast/play", HTTP_POST, []() {
  if (!server.hasArg("idx")) { server.send(400, "text/plain", "No idx"); return; }
  int idx = server.arg("idx").toInt();
  String url = server.hasArg("url") ? server.arg("url") : podcastSource.getFeedUrl();
  if (url.length() < 8) { server.send(400, "text/plain", "No feed"); return; }
  if (activeMode == MODE_PODCAST && url == podcastSource.getFeedUrl() && podcastSource.hasEpisodes()) {
    if (podcastSource.setEpisode((size_t)idx)) {
      uiState = STATE_PODCAST;
      podcastPlayCurrentEpisode(0);
      server.send(200, "application/json", "{\"ok\":true}");
      return;
    }
  }
  activeMode = MODE_PODCAST;
  uiState = STATE_PODCAST;
  saveLastPlaybackCommon(MODE_PODCAST);
  audio.stopSong();
  cancelCoverArt();
  queuePodcastCmd(POD_CMD_PLAY_EPISODE, url, idx);
  server.send(200, "application/json", "{\"ok\":true,\"busy\":true}");
});
server.on("/api/podcast/cmd", HTTP_POST, []() {
  String c = server.hasArg("c") ? server.arg("c") : "";
  if (c == "next") {
    if (podcastSource.nextEpisode()) podcastPlayCurrentEpisode(0);
  } else if (c == "prev") {
    if (podcastSource.prevEpisode()) podcastPlayCurrentEpisode(0);
  } else if (c == "pause") {
    audio.pauseResume();
    audioPaused = !audioPaused;
    if (audioPaused) saveCurrentPodcastProgressSafe();
  } else if (c == "ff") {
    audio.setTimeOffset(30);
    podSaveSoonAtMs = millis() + 1500UL;
  } else if (c == "rw") {
    audio.setTimeOffset(-30);
    podSaveSoonAtMs = millis() + 1500UL;
  }
  needFullRedraw = true;
  server.send(200, "text/plain", "OK");
});
server.on("/api/podcast/del", HTTP_POST, []() {
  String url = server.hasArg("url") ? server.arg("url") : "";
  if (url.length() < 8) { server.send(400, "text/plain", "No url"); return; }
  bool ok = podcastSource.removeSub(url);
  server.send(200, "application/json", ok ? "{\"ok\":true}" : "{\"ok\":false}");
});
server.on("/api/podcast/shelf", HTTP_GET, []() {
  String j;
  j.reserve(6144);
  j += "{\"busy\":" + String(podBusy ? "true" : "false") + ",";
  j += "\"searchBusy\":" + String(podSearchBusy ? "true" : "false") + ",";
  j += "\"searchErr\":\"" + jsonEscape(podSearchErr) + "\",";
  j += "\"activeUrl\":\"" + jsonEscape(podcastSource.getFeedUrl()) + "\",";
  j += "\"activeTitle\":\"" + jsonEscape(podcastSource.getTitle()) + "\",";
  j += "\"activeIdx\":" + String(podcastSource.getCurrentIndex()) + ",\"subs\":[";
  const auto& subs = podcastSource.getSubs();
  for (size_t i = 0; i < subs.size(); ++i) {
    if (i) j += ",";
    j += "{\"url\":\"" + jsonEscape(subs[i].feedUrl) + "\",";
    j += "\"title\":\"" + jsonEscape(subs[i].title) + "\",";
    j += "\"author\":\"" + jsonEscape(subs[i].author) + "\",";
    j += "\"cover\":\"" + jsonEscape(subs[i].coverUrl) + "\",";
    j += "\"ep\":\"" + jsonEscape(subs[i].episodeTitle) + "\",";
    j += "\"idx\":" + String(subs[i].episodeIndex) + "}";
  }
  j += "],\"search\":[";
  if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
  for (size_t i = 0; i < podSearchResults.size(); ++i) {
    if (i) j += ",";
    j += "{\"url\":\"" + jsonEscape(podSearchResults[i].feedUrl) + "\",";
    j += "\"title\":\"" + jsonEscape(podSearchResults[i].title) + "\",";
    j += "\"author\":\"" + jsonEscape(podSearchResults[i].author) + "\",";
    j += "\"cover\":\"" + jsonEscape(podSearchResults[i].coverUrl) + "\"}";
  }
  if (netMutex) xSemaphoreGive(netMutex);
  j += "]}";
  server.send(200, "application/json", j);
});
server.on("/api/podcast/episodes", HTTP_GET, []() {
  String j;
  j.reserve(4096);
  j += "{\"busy\":" + String(podBusy ? "true" : "false") + ",";
  j += "\"url\":\"" + jsonEscape(podcastSource.getFeedUrl()) + "\",";
  j += "\"title\":\"" + jsonEscape(podcastSource.getTitle()) + "\",";
  j += "\"author\":\"" + jsonEscape(podcastSource.getAuthor()) + "\",";
  j += "\"cover\":\"" + jsonEscape(podcastSource.getCoverUrl()) + "\",";
  j += "\"cur\":" + String(podcastSource.getCurrentIndex()) + ",\"episodes\":[";
  const auto& eps = podcastSource.getEpisodes();
  for (size_t i = 0; i < eps.size(); ++i) {
    if (i) j += ",";
    j += "{\"i\":" + String((int)i) + ",\"t\":\"" + jsonEscape(eps[i].title) + "\",\"d\":" + String((unsigned long)eps[i].durationSec) + "}";
  }
  j += "]}";
  server.send(200, "application/json", j);
});
server.on("/api/mp3/dir", HTTP_GET, []() {
if (!localMounted()) {
server.send(200, "application/json", "{\"sdOk\":false}");
return;
}
int reqOffset = server.hasArg("offset") ? max(0, (int)server.arg("offset").toInt()) : 0;
int reqLimit  = server.hasArg("limit")  ? constrain((int)server.arg("limit").toInt(), 1, 150) : 100;
String qRaw   = server.hasArg("q") ? server.arg("q") : "";
qRaw.trim();
String qLow   = (qRaw.length() > 0) ? utf8ToLower(qRaw.c_str()) : "";
String foldersJson;
String tracksJson;
size_t totalFolders  = 0;
size_t totalTracks   = 0;
size_t matchedTracks = 0;
if (sdBrowseIsFavs) {
totalTracks = localFavs().size();
tracksJson.reserve(reqLimit * 72);
if (qLow.length() == 0) {
matchedTracks = totalTracks;
size_t endIdx = min(totalTracks, (size_t)reqOffset + (size_t)reqLimit);
for (size_t i = (size_t)reqOffset; i < endIdx; i++) {
if (tracksJson.length() > 0) tracksJson += ",";
tracksJson += "{\"idx\":" + String(i) + ",\"name\":\"" + jsonEscape(localFavs()[i].displayName) + "\",\"fav\":true}";
}
} else {
size_t added = 0;
for (size_t i = 0; i < totalTracks; i++) {
if (utf8ToLower(localFavs()[i].displayName.c_str()).indexOf(qLow) >= 0) {
if ((int)matchedTracks >= reqOffset && (int)added < reqLimit) {
if (tracksJson.length() > 0) tracksJson += ",";
tracksJson += "{\"idx\":" + String(i) + ",\"name\":\"" + jsonEscape(localFavs()[i].displayName) + "\",\"fav\":true}";
added++;
}
matchedTracks++;
}
}
}
} else {
totalFolders = sdBrowseFolders.size();
totalTracks  = sdBrowseTracks.size();
foldersJson.reserve(min(totalFolders, (size_t)100) * 48);
for (size_t i = 0; i < totalFolders; i++) {
if (qLow.length() > 0 && utf8ToLower(sdBrowseFolders[i].name.c_str()).indexOf(qLow) < 0) continue;
if (foldersJson.length() > 0) foldersJson += ",";
foldersJson += "{\"idx\":" + String(i) + ",\"name\":\"" + jsonEscape(sdBrowseFolders[i].name) + "\"}";
}
tracksJson.reserve(reqLimit * 72);
if (qLow.length() == 0) {
matchedTracks = totalTracks;
size_t endIdx = min(totalTracks, (size_t)reqOffset + (size_t)reqLimit);
for (size_t i = (size_t)reqOffset; i < endIdx; i++) {
if (tracksJson.length() > 0) tracksJson += ",";
bool fav = isLocalFavPath(sdBrowseTracks[i].path);
tracksJson += "{\"idx\":" + String(i) + ",\"name\":\"" + jsonEscape(sdBrowseTracks[i].displayName) + "\",\"fav\":" + String(fav ? "true" : "false") + "}";
}
} else {
size_t added = 0;
for (size_t i = 0; i < totalTracks; i++) {
if (utf8ToLower(sdBrowseTracks[i].displayName.c_str()).indexOf(qLow) >= 0) {
if ((int)matchedTracks >= reqOffset && (int)added < reqLimit) {
if (tracksJson.length() > 0) tracksJson += ",";
bool fav = isLocalFavPath(sdBrowseTracks[i].path);
tracksJson += "{\"idx\":" + String(i) + ",\"name\":\"" + jsonEscape(sdBrowseTracks[i].displayName) + "\",\"fav\":" + String(fav ? "true" : "false") + "}";
added++;
}
matchedTracks++;
}
}
}
}
String relPath = sdBrowseIsFavs
? "★ Избранное"
: (sdIsAtRoot() ? "" : (sdBrowsePath.startsWith("/") ? sdBrowsePath.substring(1) : sdBrowsePath));
String json;
json.reserve(foldersJson.length() + tracksJson.length() + 380);
json += "{\"sdOk\":true,";
json += "\"inFavs\":" + String(sdBrowseIsFavs ? "true" : "false") + ",";
json += "\"favCount\":" + String(localFavs().size()) + ",";
json += "\"atRoot\":" + String((!sdBrowseIsFavs && sdIsAtRoot()) ? "true" : "false") + ",";
json += "\"isPlayingDir\":" + String(sdIsViewingPlayDir() ? "true" : "false") + ",";
json += "\"relPath\":\"" + jsonEscape(relPath) + "\",";
json += "\"totalFolders\":" + String(totalFolders) + ",";
json += "\"totalTracks\":" + String(totalTracks) + ",";
json += "\"matchedTracks\":" + String(matchedTracks) + ",";
json += "\"offset\":" + String(reqOffset) + ",";
json += "\"folders\":[" + foldersJson + "],";
json += "\"tracks\":[" + tracksJson + "]}";
server.send(200, "application/json", json);
});
server.on("/api/mp3/cd", HTTP_POST, []() {
if (localMounted()) {
if (server.hasArg("favs")) {
sdBrowseIsFavs = true;
sdBrowseVer++;
} else if (server.hasArg("up")) {
if (sdBrowseIsFavs) {
sdBrowseIsFavs = false;
sdBrowseVer++;
} else {
String p = sdParentPath(sdBrowsePath);
if (p.length() > 0) openSdDirectory(p);
}
} else if (server.hasArg("depth")) {
int d = (int)server.arg("depth").toInt();
if (sdBrowseIsFavs && d == 0) {
sdBrowseIsFavs = false;
sdBrowseVer++;
} else {
sdBrowseIsFavs = false;
openSdDirectory(sdPathAtDepth(d));
}
} else if (server.hasArg("idx")) {
sdBrowseIsFavs = false;
int idx = (int)server.arg("idx").toInt();
if (idx >= 0 && idx < (int)sdBrowseFolders.size()) {
String targetPath = sdBrowseFolders[idx].fullPath;
openSdDirectory(targetPath);
}
} else {
sdBrowseIsFavs = false;
openSdDirectory("/");
}
if (uiState == STATE_MP3_MENU) { menuCursor = 0; needFullRedraw = true; }
}
server.send(200, "text/plain", "OK");
});
server.on("/api/mp3/playdir", HTTP_POST, []() {
if (server.hasArg("idx")) {
sdBrowseIsFavs = false;
int idx = (int)server.arg("idx").toInt();
if (idx >= 0 && idx < (int)sdBrowseFolders.size()) {
String targetPath = sdBrowseFolders[idx].fullPath;
playSdDir(targetPath);
}
} else if (sdBrowseIsFavs) {
playSdFavs(0, false);
} else {
playSdDir(sdBrowsePath);
}
server.send(200, "text/plain", "OK");
});
server.on("/api/mp3/playshuffle", HTTP_POST, []() {
if (server.hasArg("idx")) {
sdBrowseIsFavs = false;
int idx = (int)server.arg("idx").toInt();
if (idx >= 0 && idx < (int)sdBrowseFolders.size()) {
String targetPath = sdBrowseFolders[idx].fullPath;
playSdShuffle(targetPath);
}
} else if (sdBrowseIsFavs) {
playSdFavs(0, true);
} else {
playSdShuffle(sdBrowsePath);
}
server.send(200, "text/plain", "OK");
});
server.on("/api/mp3/playfav", HTTP_POST, []() {
bool shuf = (server.hasArg("shuf") && server.arg("shuf").toInt() != 0);
playSdFavs(0, shuf);
server.send(200, "text/plain", "OK");
});
server.on("/api/mp3/fav", HTTP_POST, []() {
if (server.hasArg("id") && localMounted()) {
int id = (int)server.arg("id").toInt();
bool setFav = (!server.hasArg("v") || server.arg("v").toInt() != 0);
if (sdBrowseIsFavs) {
if (!setFav && id >= 0 && id < (int)localFavs().size()) removeLocalFav(localFavs()[id].path);
} else if (id >= 0 && id < (int)sdBrowseTracks.size()) {
if (setFav) addLocalFav(sdBrowseTracks[id]);
else removeLocalFav(sdBrowseTracks[id].path);
}
needFullRedraw = true;
}
server.send(200, "text/plain", "OK");
});
server.on("/api/mp3/play", HTTP_POST, []() {
if (server.hasArg("id")) {
int id = (int)server.arg("id").toInt();
if (sdBrowseIsFavs) playSdFavs(id, false);
else playSdFromBrowse(id);
}
server.send(200, "text/plain", "OK");
});
server.on("/api/mp3/cmd", HTTP_POST, []() {
if (server.hasArg("c")) {
String c = server.arg("c");
if (c == "next") playNextMp3Track();
else if (c == "prev") playPrevMp3Track();
else if (c == "pause") {
if ((activeMode == MODE_MP3) && !mp3Tracks.empty()) {
audio.pauseResume();
audioPaused = !audioPaused;
if (audioPaused) {
vuTargetL = vuTargetR = vuPeakTargetL = vuPeakTargetR = 0.0f;
vuSmoothL = vuSmoothR = vuPeakL = vuPeakR = 0.0f;
vuLastEventMs = 0;
}
needFullRedraw = true;
}
} else if (c == "shuffle") {
sdShuffle = !sdShuffle;
saveLastLocalPlayback();
needFullRedraw = true;
} else if (c == "rescan") {
sdBrowseIsFavs = false;
audio.stopSong();
// FIX: пересканируем активный носитель (ранее всегда SD, даже в USB-режиме)
if (activeLocalUsb) mountAndScanUSB(); else mountAndScanSD();
if ((activeMode == MODE_MP3) && !mp3Tracks.empty()) playMp3Track(0);
else needFullRedraw = true;
}
}
server.send(200, "text/plain", "OK");
});
server.on("/api/vol", HTTP_POST, []() {
if (server.hasArg("v")) {
volume = constrain((int)server.arg("v").toInt(), 0, 21);
audio.setVolume(volume);
applyEqualizerSettings();
needFullRedraw = true;
}
server.send(200, "text/plain", "OK");
});
// --- API источника «Старое Радио» (staroeradio.ru / staroeradio.com) ---
server.on("/api/staroe/list", HTTP_GET, []() {
  String j = "{\"playingArchive\":" + String(staroeSource.playingArchive ? "true" : "false") +
             ",\"liveIndex\":" + String(staroeSource.liveIndex) +
             ",\"activeArchId\":" + String(staroeSource.activeArchId) +
             ",\"shelf\":[";
  for (size_t i = 0; i < staroeSource.shelf.size(); ++i) {
    if (i > 0) j += ",";
    const auto& it = staroeSource.shelf[i];
    j += "{\"id\":" + String(it.id) +
         ",\"title\":\"" + jsonEscape(it.title) + "\"" +
         ",\"cover\":\"" + jsonEscape(it.coverUrl) + "\"" +
         ",\"bytePos\":" + String(it.bytePos) +
         ",\"durSec\":" + String(it.durSec) + "}";
  }
  j += "]}";
  server.send(200, "application/json", j);
});
server.on("/api/staroe/live", HTTP_POST, []() {
  int ch = server.hasArg("ch") ? server.arg("ch").toInt() : 0;
  staroePlayLive(ch);
  server.send(200, "text/plain", "OK");
});
server.on("/api/staroe/play", HTTP_POST, []() {
  uint32_t id = server.hasArg("id") ? (uint32_t)server.arg("id").toInt() : 0;
  if (id == 0) { server.send(400, "text/plain", "Bad id"); return; }
  staroePlayArchive(id, 0);
  server.send(200, "text/plain", "OK");
});
server.on("/api/staroe/add", HTTP_POST, []() {
  String raw = server.hasArg("url") ? server.arg("url") : (server.hasArg("id") ? server.arg("id") : "");
  uint32_t id = StaroeRadioSource::extractAudioId(raw);
  if (id == 0) { server.send(400, "text/plain", "Укажите ссылку staroeradio.ru/audio/ID, staroeradio.com/audio/ID или номер ID"); return; }
  String customTitle = server.hasArg("title") ? server.arg("title") : "";
  bool noPlay = server.hasArg("noplay") && (server.arg("noplay") == "1" || server.arg("noplay") == "true");
  staroeSource.addOrUpdate(id, customTitle);
  if (customTitle.length() == 0) staroePendingTitleId = id;
  if (!noPlay) staroePlayArchive(id, 0);
  server.send(200, "application/json", String("{\"id\":") + String(id) + "}");
});
server.on("/api/staroe/search", HTTP_GET, []() {
  String q = server.hasArg("q") ? server.arg("q") : "";
  q.trim();
  if (q.length() < 2) {
    server.send(400, "application/json", "{\"err\":\"Введите минимум 2 символа\"}");
    return;
  }
  if (netMutex && xSemaphoreTake(netMutex, pdMS_TO_TICKS(200)) == pdTRUE) {
    staroeSearchQuery   = q;
    staroeSearchJson    = "[]";
    staroeSearchErr     = "";
    staroeSearchDone    = false;
    staroeSearchPending = true;
    xSemaphoreGive(netMutex);
  } else {
    server.send(503, "application/json", "{\"err\":\"Занято, повторите\"}");
    return;
  }
  server.send(200, "application/json", "{\"status\":\"searching\"}");
});
server.on("/api/staroe/search/res", HTTP_GET, []() {
  bool done = false;
  String items = "[]";
  String err = "";
  if (netMutex && xSemaphoreTake(netMutex, pdMS_TO_TICKS(200)) == pdTRUE) {
    done  = staroeSearchDone;
    items = staroeSearchJson;
    err   = staroeSearchErr;
    xSemaphoreGive(netMutex);
  }
  String j = "{\"done\":" + String(done ? "true" : "false") +
             ",\"err\":\"" + jsonEscape(err) + "\"" +
             ",\"items\":" + items + "}";
  server.send(200, "application/json", j);
});
server.on("/api/staroe/del", HTTP_POST, []() {
  uint32_t id = server.hasArg("id") ? (uint32_t)server.arg("id").toInt() : 0;
  staroeSource.removeById(id);
  server.send(200, "text/plain", "OK");
});
// --- API источника «МДС — Модель для сборки» (MODE_MDS) ---
server.on("/api/mds/state", HTTP_GET, []() {
  String curPath;
  bool busyNow = mdsBusy;
  if (netMutex && xSemaphoreTake(netMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
    curPath = mdsBrowsePath;
    xSemaphoreGive(netMutex);
  }
  String j = "{\"playingArchive\":" + String(mdsSource.playingArchive ? "true" : "false") +
             ",\"activeKey\":\"" + jsonEscape(mdsSource.activeKey) + "\"" +
             ",\"busy\":" + String(busyNow ? "true" : "false") +
             ",\"browsePath\":\"" + jsonEscape(curPath) + "\"" +
             ",\"shelf\":[";
  for (size_t i = 0; i < mdsSource.shelf.size(); ++i) {
    if (i) j += ",";
    const auto& it = mdsSource.shelf[i];
    j += "{\"key\":\"" + jsonEscape(it.key) + "\"" +
         ",\"title\":\"" + jsonEscape(it.title) + "\"" +
         ",\"cover\":\"" + jsonEscape(it.coverUrl) + "\"" +
         ",\"bytePos\":" + String(it.bytePos) +
         ",\"durSec\":" + String(it.durSec) + "}";
  }
  j += "]}";
  server.send(200, "application/json", j);
});
server.on("/api/mds/live", HTTP_POST, []() {
  mdsPlayLive();
  server.send(200, "text/plain", "OK");
});
server.on("/api/mds/random", HTTP_POST, []() {
  mdsRequestRandom();
  server.send(200, "text/plain", "OK");
});
server.on("/api/mds/play", HTTP_POST, []() {
  String key = server.hasArg("key") ? server.arg("key") : "";
  String title = server.hasArg("title") ? server.arg("title") : "";
  String from = server.hasArg("from") ? server.arg("from") : "";
  if (key.length() < 8) { server.send(400, "text/plain", "Bad key"); return; }
  if (from == "catalog") mdsCaptureFolderQueue(key);
  else if (from == "shelf") { mdsPlayQueue.clear(); mdsPlayIdx = -1; }
  mdsRequestPlayKey(key, title);
  server.send(200, "text/plain", "OK");
});
server.on("/api/mds/step", HTTP_POST, []() {
  int dir = server.hasArg("dir") ? server.arg("dir").toInt() : 1;
  mdsStepTrack(dir >= 0 ? 1 : -1);
  server.send(200, "text/plain", "OK");
});
server.on("/api/mds/del", HTTP_POST, []() {
  String key = server.hasArg("key") ? server.arg("key") : "";
  mdsSource.removeByKey(key);
  server.send(200, "text/plain", "OK");
});
server.on("/api/mds/add_shelf", HTTP_POST, []() {
  String key = server.hasArg("key") ? server.arg("key") : "";
  String title = server.hasArg("title") ? server.arg("title") : "";
  if (key.length() < 8) { server.send(400, "text/plain", "Bad key"); return; }
  mdsSource.addOrUpdate(key, title);
  server.send(200, "text/plain", "OK");
});
server.on("/api/mds/dl", HTTP_POST, []() {
  String key = server.hasArg("key") ? server.arg("key") : "";
  String title = server.hasArg("title") ? server.arg("title") : "";
  bool toUsb = (server.hasArg("storage") && server.arg("storage") == "usb");
  if (key.length() < 8) { server.send(400, "text/plain", "Bad key"); return; }
  if (toUsb && !usbMounted) { server.send(400, "text/plain", "USB-флешка не подключена"); return; }
  if (!toUsb && !sdMounted) { server.send(400, "text/plain", "microSD не подключена"); return; }
  mdsRequestDownloadFile(key, title, toUsb);
  server.send(200, "text/plain", "OK");
});
server.on("/api/mds/dl_folder", HTTP_POST, []() {
  String path = server.hasArg("path") ? server.arg("path") : "";
  bool toUsb = (server.hasArg("storage") && server.arg("storage") == "usb");
  if (toUsb && !usbMounted) { server.send(400, "text/plain", "USB-флешка не подключена"); return; }
  if (!toUsb && !sdMounted) { server.send(400, "text/plain", "microSD не подключена"); return; }
  mdsRequestDownloadFolder(path, toUsb);
  server.send(200, "text/plain", "OK");
});
server.on("/api/mds/dl_cancel", HTTP_POST, []() {
  mdsDlCancel = true;
  server.send(200, "text/plain", "OK");
});
server.on("/api/mds/del_disk", HTTP_POST, []() {
  String title = server.hasArg("title") ? server.arg("title") : "";
  String st = server.hasArg("storage") ? server.arg("storage") : "both";
  bool ok = mdsDeleteFileFromDisk(title, st != "usb", st != "sd");
  server.send(200, "application/json", String("{\"ok\":") + (ok ? "true" : "false") + "}");
});
server.on("/api/mds/browse", HTTP_GET, []() {
  String path = server.hasArg("path") ? server.arg("path") : "";
  mdsRequestBrowse(path);
  server.send(200, "application/json", "{\"status\":\"loading\"}");
});
server.on("/api/mds/browse/res", HTTP_GET, []() {
  bool done = false;
  String items = "[]", err = "", path = "";
  if (netMutex && xSemaphoreTake(netMutex, pdMS_TO_TICKS(150)) == pdTRUE) {
    done = mdsBrowseDone;
    items = mdsBrowseJson;
    err = mdsBrowseErr;
    path = mdsBrowsePath;
    xSemaphoreGive(netMutex);
  }
  String j = "{\"done\":" + String(done ? "true" : "false") +
             ",\"path\":\"" + jsonEscape(path) + "\"" +
             ",\"err\":\"" + jsonEscape(err) + "\"" +
             ",\"items\":" + items + "}";
  server.send(200, "application/json", j);
});
server.on("/api/mds/search", HTTP_GET, []() {
  String q = server.hasArg("q") ? server.arg("q") : "";
  q.trim();
  if (q.length() < 2) { server.send(400, "application/json", "{\"err\":\"Введите минимум 2 символа\"}"); return; }
  if (netMutex && xSemaphoreTake(netMutex, pdMS_TO_TICKS(200)) == pdTRUE) {
    mdsCmdArg1    = q;
    mdsSearchJson = "[]";
    mdsSearchErr  = "";
    mdsSearchDone = false;
    mdsPendingCmd = MDS_CMD_SEARCH;
    xSemaphoreGive(netMutex);
  } else {
    server.send(503, "application/json", "{\"err\":\"Занято, повторите\"}");
    return;
  }
  server.send(200, "application/json", "{\"status\":\"searching\"}");
});
server.on("/api/mds/search/res", HTTP_GET, []() {
  bool done = false;
  String items = "[]", err = "";
  if (netMutex && xSemaphoreTake(netMutex, pdMS_TO_TICKS(150)) == pdTRUE) {
    done = mdsSearchDone;
    items = mdsSearchJson;
    err = mdsSearchErr;
    xSemaphoreGive(netMutex);
  }
  String j = "{\"done\":" + String(done ? "true" : "false") +
             ",\"err\":\"" + jsonEscape(err) + "\"" +
             ",\"items\":" + items + "}";
  server.send(200, "application/json", j);
});
// --- Интернет-ТВ и локальное видео .ts (IPTV + SD/USB + LibAvc H.264) ---
server.on("/api/tv/list", HTTP_GET, []() {
  String j = "{\"active\":" + String(((uiState == STATE_TV || uiState == STATE_TV_MENU) && iptvSource.active) ? "true" : "false") +
             ",\"localMode\":" + String(iptvSource.localFileMode ? "true" : "false") +
             ",\"localIdx\":" + String(localVideoIndex) +
             ",\"localName\":\"" + jsonEscape(iptvSource.localFileName) + "\"" +
             ",\"cur\":" + String(iptvSource.currentIndex) +
             ",\"w\":" + String((int)iptvSource.videoW) +
             ",\"h\":" + String((int)iptvSource.videoH) +
             ",\"fps\":" + String(iptvSource.currentFps, 1) +
             ",\"srvReady\":" + String(iptvSource.audioSrvReady ? "true" : "false") +
             ",\"srvRestarts\":" + String((unsigned long)iptvSource.audioSrvRestarts) +
             ",\"decMs\":" + String(iptvSource.lastDecodeMs, 1) +
             ",\"renMs\":" + String(iptvSource.lastRenderMs, 1) +
             ",\"dlMs\":" + String(iptvSource.lastDownloadMs, 1) +
             ",\"status\":\"" + jsonEscape(iptvSource.statusText) + "\",\"channels\":[";
  for (size_t i = 0; i < iptvSource.channels.size(); ++i) {
    if (i) j += ",";
    j += "{\"name\":\"" + jsonEscape(iptvSource.channels[i].name) +
         "\",\"url\":\"" + jsonEscape(iptvSource.channels[i].url) + "\"}";
  }
  j += "]}";
  server.send(200, "application/json", j);
});
server.on("/api/tv/videos", HTTP_GET, []() {
  if (localVideos.empty() || server.hasArg("rescan")) scanLocalVideos();
  String j = "{\"cur\":" + String(localVideoIndex) +
             ",\"playing\":" + String((iptvSource.active && iptvSource.localFileMode) ? "true" : "false") +
             ",\"files\":[";
  for (size_t i = 0; i < localVideos.size(); ++i) {
    if (i) j += ",";
    j += "{\"idx\":" + String((int)i) +
         ",\"isUsb\":" + String(localVideos[i].isUsb ? "true" : "false") +
         ",\"name\":\"" + jsonEscape(localVideos[i].name) +
         "\",\"path\":\"" + jsonEscape(localVideos[i].path) +
         "\",\"mb\":" + String((unsigned long)localVideos[i].sizeMb) + "}";
  }
  j += "]}";
  server.send(200, "application/json", j);
});
server.on("/api/tv/playfile", HTTP_POST, []() {
  int idx = server.hasArg("idx") ? server.arg("idx").toInt() : 0;
  server.send(200, "application/json", "{\"ok\":true}");
  enterLocalVideoMode(idx);
});
server.on("/api/tv/play", HTTP_POST, []() {
  int idx = server.hasArg("idx") ? server.arg("idx").toInt() : iptvSource.currentIndex;
  server.send(200, "application/json", "{\"ok\":true}");
  enterTvMode(idx);
});
server.on("/api/tv/stop", HTTP_POST, []() {
  exitTvMode();
  server.send(200, "application/json", "{\"ok\":true}");
});
server.on("/api/tv/add", HTTP_POST, []() {
  String nm = server.hasArg("name") ? server.arg("name") : "";
  String ur = server.hasArg("url") ? server.arg("url") : "";
  nm.trim(); ur.trim();
  if (!nm.length() || !ur.length()) {
    server.send(400, "application/json", "{\"err\":\"Укажите название и URL канала\"}");
    return;
  }
  iptvSource.channels.push_back({nm, ur});
  iptvSource.saveChannels();
  server.send(200, "application/json", "{\"ok\":true}");
});
server.on("/api/tv/del", HTTP_POST, []() {
  int idx = server.hasArg("idx") ? server.arg("idx").toInt() : -1;
  if (idx >= 0 && idx < (int)iptvSource.channels.size()) {
    iptvSource.channels.erase(iptvSource.channels.begin() + idx);
    if (iptvSource.currentIndex >= (int)iptvSource.channels.size())
      iptvSource.currentIndex = max(0, (int)iptvSource.channels.size() - 1);
    iptvSource.saveChannels();
  }
  server.send(200, "application/json", "{\"ok\":true}");
});
server.on("/api/tv/reset", HTTP_POST, []() {
  iptvSource.loadDefaultChannels();
  iptvSource.saveChannels();
  server.send(200, "application/json", "{\"ok\":true}");
});
server.on("/api/tv/import", HTTP_POST, []() {
  String data = server.hasArg("data") ? server.arg("data") : "";
  bool replace = server.hasArg("replace") && server.arg("replace") == "1";
  if (replace) iptvSource.channels.clear();
  int added = 0;
  int pos = 0;
  while (pos < (int)data.length() && iptvSource.channels.size() < 200) {
    int nl = data.indexOf('\n', pos);
    if (nl < 0) nl = data.length();
    String line = data.substring(pos, nl);
    pos = nl + 1;
    line.trim();
    int sep = line.indexOf('|');
    if (sep > 0) {
      String nm = line.substring(0, sep);
      String ur = line.substring(sep + 1);
      nm.trim(); ur.trim();
      if (nm.length() && (ur.startsWith("http://") || ur.startsWith("https://"))) {
        iptvSource.channels.push_back({nm, ur});
        added++;
      }
    }
  }
  if (iptvSource.channels.empty()) iptvSource.loadDefaultChannels();
  if (iptvSource.currentIndex >= (int)iptvSource.channels.size())
    iptvSource.currentIndex = max(0, (int)iptvSource.channels.size() - 1);
  iptvSource.saveChannels();
  server.send(200, "application/json", "{\"ok\":true,\"added\":" + String(added) + "}");
});
server.on("/api/mds/seek", HTTP_POST, []() {
  if (activeMode != MODE_MDS || !mdsSource.playingArchive || !audio.isRunning()) {
    server.send(400, "text/plain", "Not playing MDS archive");
    return;
  }
  if (server.hasArg("delta")) {
    int delta = server.arg("delta").toInt();
    if (delta != 0) {
      audio.setTimeOffset(delta);
      mdsWatchPos = 0;
      mdsRestorePos = 0;
      mdsProgressAtMs = millis();
      mdsLastSaveMs = millis();
    }
    server.send(200, "text/plain", "OK");
    return;
  }
  uint32_t fsize = audio.getFileSize();
  if (fsize == 0) { server.send(400, "text/plain", "Unknown size"); return; }
  float pct = server.hasArg("pct") ? server.arg("pct").toFloat() : -1.0f;
  if (pct < 0.0f || pct > 100.0f) { server.send(400, "text/plain", "Bad pct"); return; }
  uint32_t target = (uint32_t)((double)fsize * (double)pct / 100.0);
  if (target >= fsize) target = fsize > 4096 ? fsize - 4096 : 0;
  audio.setAudioFilePosition(target);
  mdsWatchPos = target;
  mdsRestorePos = 0;
  mdsProgressAtMs = millis();
  mdsSource.updatePosition(mdsSource.activeKey, target, audio.getAudioFileDuration());
  server.send(200, "text/plain", "OK");
});
// --- API источника «Торрент» (TorrServer) ---
server.on("/api/torr/config", HTTP_POST, []() {
  String url  = server.hasArg("url")  ? server.arg("url")  : "";
  String user = server.hasArg("user") ? server.arg("user") : "";
  String pass = server.hasArg("pass") ? server.arg("pass") : "";
  torrSource.saveConfig(url, user, pass);
  server.send(200, "application/json", String("{\"ok\":true,\"url\":\"") + jsonEscape(torrSource.serverUrl) + "\"}");
});
server.on("/api/torr/ping", HTTP_GET, []() {
  if (!torrSource.isConfigured()) { server.send(400, "application/json", "{\"err\":\"Укажите адрес TorrServer\"}"); return; }
  if (netMutex && xSemaphoreTake(netMutex, pdMS_TO_TICKS(200)) == pdTRUE) {
    torrCmdArg1 = "";
    torrAutoPlayIdx = -1;
    torrCmdDone = false;
    torrPendingCmd = TORR_CMD_PING;
    xSemaphoreGive(netMutex);
    server.send(200, "application/json", "{\"status\":\"pending\"}");
  } else server.send(503, "application/json", "{\"err\":\"Занято\"}");
});
server.on("/api/torr/list", HTTP_GET, []() {
  if (!torrSource.isConfigured()) { server.send(400, "application/json", "{\"err\":\"Укажите адрес TorrServer\"}"); return; }
  if (netMutex && xSemaphoreTake(netMutex, pdMS_TO_TICKS(200)) == pdTRUE) {
    torrCmdArg1 = "";
    torrAutoPlayIdx = -1;
    torrCmdDone = false;
    torrPendingCmd = TORR_CMD_LIST;
    xSemaphoreGive(netMutex);
    server.send(200, "application/json", "{\"status\":\"pending\"}");
  } else server.send(503, "application/json", "{\"err\":\"Занято\"}");
});
server.on("/api/torr/add", HTTP_POST, []() {
  String link = server.hasArg("link") ? server.arg("link") : "";
  link.trim();
  if (link.length() < 10) { server.send(400, "application/json", "{\"err\":\"Вставьте magnet-ссылку\"}"); return; }
  bool autoPlay = server.hasArg("play") && (server.arg("play") == "1" || server.arg("play") == "true");
  if (netMutex && xSemaphoreTake(netMutex, pdMS_TO_TICKS(200)) == pdTRUE) {
    torrCmdArg1 = link;
    torrAutoPlayIdx = autoPlay ? 0 : -1;
    torrCmdDone = false;
    torrPendingCmd = TORR_CMD_ADD;
    xSemaphoreGive(netMutex);
    server.send(200, "application/json", "{\"status\":\"pending\"}");
  } else server.send(503, "application/json", "{\"err\":\"Занято\"}");
});
server.on("/api/torr/upload", HTTP_POST, []() {
  if (!torrSource.isConfigured()) {
    if (torrUploadBuf) { free(torrUploadBuf); torrUploadBuf = nullptr; torrUploadLen = 0; }
    server.send(400, "application/json", "{\"err\":\"Укажите адрес TorrServer\"}");
    return;
  }
  if (torrUploadOverflow || !torrUploadBuf || torrUploadLen < 16) {
    if (torrUploadBuf) { free(torrUploadBuf); torrUploadBuf = nullptr; torrUploadLen = 0; }
    server.send(400, "application/json", torrUploadOverflow ? "{\"err\":\"Файл .torrent больше 256 КБ\"}" : "{\"err\":\"Пустой .torrent-файл\"}");
    return;
  }
  if (netMutex && xSemaphoreTake(netMutex, pdMS_TO_TICKS(200)) == pdTRUE) {
    torrCmdArg1 = "";
    torrAutoPlayIdx = 0;
    torrCmdDone = false;
    torrPendingCmd = TORR_CMD_UPLOAD;
    xSemaphoreGive(netMutex);
    server.send(200, "application/json", "{\"status\":\"pending\"}");
  } else {
    free(torrUploadBuf); torrUploadBuf = nullptr; torrUploadLen = 0;
    server.send(503, "application/json", "{\"err\":\"Занято\"}");
  }
}, []() {
  HTTPUpload& up = server.upload();
  if (up.status == UPLOAD_FILE_START) {
    if (torrUploadBuf) { free(torrUploadBuf); torrUploadBuf = nullptr; }
    torrUploadLen = 0;
    torrUploadOverflow = false;
    torrUploadName = up.filename;
    torrUploadBuf = (uint8_t*)ps_malloc(TORR_UPLOAD_MAX_BYTES);
  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (torrUploadBuf && !torrUploadOverflow) {
      if (torrUploadLen + up.currentSize <= TORR_UPLOAD_MAX_BYTES) {
        memcpy(torrUploadBuf + torrUploadLen, up.buf, up.currentSize);
        torrUploadLen += up.currentSize;
      } else {
        torrUploadOverflow = true;
      }
    }
  } else if (up.status == UPLOAD_FILE_ABORTED) {
    if (torrUploadBuf) { free(torrUploadBuf); torrUploadBuf = nullptr; }
    torrUploadLen = 0;
  }
});
server.on("/api/torr/open", HTTP_POST, []() {
  String hash = server.hasArg("hash") ? server.arg("hash") : "";
  hash.trim();
  if (hash.length() < 8) { server.send(400, "application/json", "{\"err\":\"Неверный хэш\"}"); return; }
  int playIdx = server.hasArg("playIdx") ? server.arg("playIdx").toInt() : -1;
  if (netMutex && xSemaphoreTake(netMutex, pdMS_TO_TICKS(200)) == pdTRUE) {
    torrCmdArg1 = hash;
    torrAutoPlayIdx = playIdx;
    torrCmdDone = false;
    torrPendingCmd = TORR_CMD_OPEN;
    xSemaphoreGive(netMutex);
    server.send(200, "application/json", "{\"status\":\"pending\"}");
  } else server.send(503, "application/json", "{\"err\":\"Занято\"}");
});
server.on("/api/torr/play", HTTP_POST, []() {
  int idx = server.hasArg("idx") ? server.arg("idx").toInt() : 0;
  if (torrSource.tracks.empty()) { server.send(400, "text/plain", "Список треков пуст"); return; }
  torrPlayTrack(idx);
  server.send(200, "text/plain", "OK");
});
server.on("/api/torr/del", HTTP_POST, []() {
  String hash = server.hasArg("hash") ? server.arg("hash") : "";
  if (hash.length() < 8) { server.send(400, "application/json", "{\"err\":\"Неверный хэш\"}"); return; }
  if (netMutex && xSemaphoreTake(netMutex, pdMS_TO_TICKS(200)) == pdTRUE) {
    torrCmdArg1 = hash;
    torrAutoPlayIdx = -1;
    torrCmdDone = false;
    torrPendingCmd = TORR_CMD_DEL;
    xSemaphoreGive(netMutex);
    server.send(200, "application/json", "{\"status\":\"pending\"}");
  } else server.send(503, "application/json", "{\"err\":\"Занято\"}");
});
server.on("/api/torr/dl", HTTP_POST, []() {
  if (!sdMounted) { server.send(400, "application/json", "{\"err\":\"microSD не подключена\"}"); return; }
  if (torrDlActive) { server.send(409, "application/json", "{\"err\":\"Загрузка уже идёт\"}"); return; }
  String hash = server.hasArg("hash") ? server.arg("hash") : torrSource.activeHash;
  audio.stopSong();
  audioPaused = true;
  if (netMutex && xSemaphoreTake(netMutex, pdMS_TO_TICKS(200)) == pdTRUE) {
    torrCmdArg1 = hash;
    torrAutoPlayIdx = -1;
    torrCmdDone = false;
    torrPendingCmd = TORR_CMD_DL_SD;
    xSemaphoreGive(netMutex);
    server.send(200, "application/json", "{\"status\":\"downloading\"}");
  } else server.send(503, "application/json", "{\"err\":\"Занято\"}");
});
server.on("/api/torr/dl/cancel", HTTP_POST, []() {
  torrDlCancel = true;
  server.send(200, "text/plain", "OK");
});
server.on("/api/torr/res", HTTP_GET, []() {
  bool done = torrCmdDone;
  bool busy = torrBusy;
  String res = "{}";
  String err = "";
  if (netMutex && xSemaphoreTake(netMutex, pdMS_TO_TICKS(200)) == pdTRUE) {
    res = torrResultJson;
    err = torrLastErr;
    xSemaphoreGive(netMutex);
  }
  String j = "{\"done\":" + String(done ? "true" : "false") +
             ",\"busy\":" + String(busy ? "true" : "false") +
             ",\"err\":\"" + jsonEscape(err) + "\"" +
             ",\"res\":" + res +
             ",\"activeHash\":\"" + jsonEscape(torrSource.activeHash) + "\"" +
             ",\"activeTitle\":\"" + jsonEscape(torrSource.activeTitle) + "\"" +
             ",\"activeTrackIdx\":" + String(torrSource.activeTrackIdx) +
             ",\"dlActive\":" + String(torrDlActive ? "true" : "false") +
             ",\"dlPct\":" + String((int)torrDlPct) +
             ",\"dlMsg\":\"" + jsonEscape(torrDlMsg) + "\"" +
             ",\"torrents\":[";
  if (!busy) {
    for (size_t i = 0; i < torrSource.torrents.size(); ++i) {
      if (i > 0) j += ",";
      j += "{\"hash\":\"" + jsonEscape(torrSource.torrents[i].hash) +
           "\",\"title\":\"" + jsonEscape(torrSource.torrents[i].title) + "\"}";
    }
  }
  j += "],\"tracks\":[";
  if (!busy) {
    for (size_t i = 0; i < torrSource.tracks.size(); ++i) {
      if (i > 0) j += ",";
      j += "{\"idx\":" + String((int)i) +
           ",\"name\":\"" + jsonEscape(torrSource.tracks[i].name) +
           "\",\"sizeMB\":" + String((float)torrSource.tracks[i].size / 1048576.0f, 1) + "}";
    }
  }
  j += "]}";
  server.send(200, "application/json", j);
});
server.on("/api/station/logo", HTTP_GET, []() {
  String path;
  if (server.hasArg("h") && server.arg("h").length() == 8) {
    path = "/logos/" + server.arg("h") + ".jpg";
  } else if (server.hasArg("id")) {
    int id = server.arg("id").toInt();
    if (id >= 0 && id < (int)stations.size()) path = stationLogoPath(stations[id].url);
  }
  if (path.isEmpty() || !LittleFS.exists(path.c_str())) {
    server.send(404, "text/plain", "No logo");
    return;
  }
  File f = LittleFS.open(path.c_str(), "r");
  if (!f) { server.send(500, "text/plain", "Open failed"); return; }
  server.sendHeader("Cache-Control", "public, max-age=604800");
  server.sendHeader("Connection", "close");
  server.streamFile(f, "image/jpeg");
  f.close();
});
static uint8_t* logoUpBuf = nullptr;
static size_t   logoUpLen = 0;
static bool     logoUpOv  = false;
server.on("/api/station/logo", HTTP_POST, []() {
  String targetUrl;
  int id = -1;
  if (server.hasArg("id")) {
    id = server.arg("id").toInt();
    if (id >= 0 && id < (int)stations.size()) targetUrl = stations[id].url;
  } else if (server.hasArg("url")) {
    targetUrl = server.arg("url");
    targetUrl.trim();
  }
  if (targetUrl.isEmpty() || logoUpOv || !logoUpBuf || logoUpLen < 16) {
    if (logoUpBuf) { free(logoUpBuf); logoUpBuf = nullptr; logoUpLen = 0; }
    server.send(400, "application/json", "{\"err\":\"Неверный файл логотипа (макс 32 КБ JPEG)\"}");
    return;
  }
  if (!LittleFS.exists("/logos")) LittleFS.mkdir("/logos");
  String path = stationLogoPath(targetUrl);
  File f = LittleFS.open(path.c_str(), "w");
  bool ok = false;
  if (f) {
    ok = (f.write(logoUpBuf, logoUpLen) == logoUpLen);
    f.close();
  }
  free(logoUpBuf); logoUpBuf = nullptr; logoUpLen = 0;
  if (ok) {
    stationsVer++;
    if (activeMode == MODE_RADIO && currentStation >= 0 && currentStation < (int)stations.size() &&
        stations[currentStation].url == targetUrl && !hasCoverArt) {
      loadStationLogoToCover(targetUrl);
    }
  }
  server.send(ok ? 200 : 500, "application/json", ok ? "{\"ok\":true}" : "{\"err\":\"Ошибка записи LittleFS\"}");
}, []() {
  HTTPUpload& up = server.upload();
  if (up.status == UPLOAD_FILE_START) {
    if (logoUpBuf) { free(logoUpBuf); logoUpBuf = nullptr; }
    logoUpLen = 0; logoUpOv = false;
    logoUpBuf = (uint8_t*)ps_malloc(32768);
  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (logoUpBuf && !logoUpOv) {
      if (logoUpLen + up.currentSize <= 32768) {
        memcpy(logoUpBuf + logoUpLen, up.buf, up.currentSize);
        logoUpLen += up.currentSize;
      } else logoUpOv = true;
    }
  } else if (up.status == UPLOAD_FILE_ABORTED) {
    if (logoUpBuf) { free(logoUpBuf); logoUpBuf = nullptr; }
    logoUpLen = 0;
  }
});
server.on("/api/station/logo/del", HTTP_POST, []() {
  int id = server.hasArg("id") ? server.arg("id").toInt() : -1;
  if (id >= 0 && id < (int)stations.size()) {
    String path = stationLogoPath(stations[id].url);
    if (LittleFS.exists(path.c_str())) {
      LittleFS.remove(path.c_str());
      stationsVer++;
    }
  }
  server.send(200, "application/json", "{\"ok\":true}");
});
// --- Кастомные скины (.wskin: /skins/s0..s4.json + .jpg) ---
server.on("/api/skins/list", HTTP_OPTIONS, []() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
  server.send(204);
});
server.on("/api/skins/list", HTTP_GET, []() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  String j = "[";
  for (int i = 0; i < CustomSkin::MAX_SLOTS; ++i) {
    if (i) j += ",";
    bool ex = CustomSkin::slotExists(i);
    String nm = ex ? CustomSkin::getSlotName(i) : "";
    bool bg = LittleFS.exists(CustomSkin::bgPath(i));
    j += "{\"slot\":" + String(i) + ",\"id\":" + String(100 + i) +
         ",\"exists\":" + String(ex ? "true" : "false") +
         ",\"hasBg\":" + String(bg ? "true" : "false") +
         ",\"name\":\"" + jsonEscape(nm) + "\"}";
  }
  j += "]";
  server.send(200, "application/json", j);
});
server.on("/api/skins/upload", HTTP_OPTIONS, []() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Access-Control-Allow-Methods", "POST, OPTIONS");
  server.sendHeader("Access-Control-Allow-Headers", "Content-Type");
  server.send(204);
});
static File skinUpFile;
static int  skinUpSlot = -1;
static bool skinUpGotJson = false;
static bool skinUpGotBg   = false;
static bool skinUpErr     = false;
server.on("/api/skins/upload", HTTP_POST, []() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  if (skinUpFile) skinUpFile.close();
  if (skinUpSlot < 0 || skinUpSlot >= CustomSkin::MAX_SLOTS || !skinUpGotJson || skinUpErr) {
    server.send(400, "text/plain; charset=utf-8", "Ошибка загрузки скина (проверьте JSON / размер)");
    return;
  }
  if (!skinUpGotBg) {
    String bp = CustomSkin::bgPath(skinUpSlot);
    if (LittleFS.exists(bp)) LittleFS.remove(bp);
  }
  CustomSkin::invalidate(skinUpSlot);
  needFullRedraw = true;
  server.send(200, "application/json", "{\"ok\":true,\"slot\":" + String(skinUpSlot) + "}");
}, []() {
  HTTPUpload& up = server.upload();
  if (up.status == UPLOAD_FILE_START) {
    if (skinUpFile) skinUpFile.close();
    if (up.name == "json" || up.filename.endsWith(".json")) {
      skinUpSlot = server.hasArg("slot") ? server.arg("slot").toInt() : 0;
      skinUpGotJson = false; skinUpGotBg = false; skinUpErr = false;
      if (skinUpSlot >= 0 && skinUpSlot < CustomSkin::MAX_SLOTS) {
        if (!LittleFS.exists("/skins")) LittleFS.mkdir("/skins");
        skinUpFile = LittleFS.open(CustomSkin::jsonPath(skinUpSlot), "w");
        if (!skinUpFile) skinUpErr = true;
      } else {
        skinUpErr = true;
      }
    } else if (up.name == "bg" || up.filename.endsWith(".jpg")) {
      if (skinUpSlot >= 0 && skinUpSlot < CustomSkin::MAX_SLOTS) {
        if (!LittleFS.exists("/skins")) LittleFS.mkdir("/skins");
        skinUpFile = LittleFS.open(CustomSkin::bgPath(skinUpSlot), "w");
        if (!skinUpFile) skinUpErr = true;
      }
    }
  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (skinUpFile && !skinUpErr) {
      if (up.totalSize > 98304) { skinUpErr = true; }
      else if (skinUpFile.write(up.buf, up.currentSize) != up.currentSize) { skinUpErr = true; }
    }
  } else if (up.status == UPLOAD_FILE_END) {
    if (skinUpFile) {
      skinUpFile.close();
      if (up.name == "json" || up.filename.endsWith(".json")) skinUpGotJson = true;
      else if (up.name == "bg" || up.filename.endsWith(".jpg")) skinUpGotBg = true;
    }
  } else if (up.status == UPLOAD_FILE_ABORTED) {
    if (skinUpFile) skinUpFile.close();
    skinUpErr = true;
  }
});
server.on("/api/skins/del", HTTP_POST, []() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  int slot = server.hasArg("slot") ? server.arg("slot").toInt() : -1;
  if (slot >= 0 && slot < CustomSkin::MAX_SLOTS) {
    LittleFS.remove(CustomSkin::jsonPath(slot));
    LittleFS.remove(CustomSkin::bgPath(slot));
    CustomSkin::invalidate(slot);
    needFullRedraw = true;
  }
  server.send(200, "application/json", "{\"ok\":true}");
});
server.on("/api/logo/proxy", HTTP_GET, []() {
  String u = server.hasArg("url") ? server.arg("url") : "";
  u.trim();
  if (!u.startsWith("http://") && !u.startsWith("https://")) {
    server.send(400, "text/plain", "Bad URL");
    return;
  }
  HTTPClient http;
  http.setConnectTimeout(4000);
  http.setTimeout(6000);
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  bool started = false;
  WiFiClient plainCli;
  WiFiClientSecure secCli;
  if (u.startsWith("https://")) {
    if (ESP.getFreeHeap() < 48000) { server.send(503, "text/plain", "Low DRAM"); return; }
    secCli.setInsecure();
    started = http.begin(secCli, u);
  } else {
    started = http.begin(plainCli, u);
  }
  if (!started) { server.send(502, "text/plain", "Begin failed"); return; }
  http.addHeader("User-Agent", "Mozilla/5.0");
  int code = http.GET();
  if (code != 200) { http.end(); server.send(502, "text/plain", "Upstream " + String(code)); return; }
  int len = http.getSize();
  if (len > 163840) { http.end(); server.send(413, "text/plain", "Too large"); return; }
  uint8_t* pbuf = (uint8_t*)ps_malloc(163840);
  if (!pbuf) { http.end(); server.send(500, "text/plain", "No PSRAM"); return; }
  WiFiClient* st = http.getStreamPtr();
  size_t got = 0;
  unsigned long t0 = millis();
  while (st && got < 163840 && (millis() - t0) < 6000UL) {
    size_t av = st->available();
    if (av > 0) {
      int n = st->readBytes(pbuf + got, min(av, (size_t)(163840 - got)));
      if (n > 0) { got += (size_t)n; t0 = millis(); }
    } else if (!http.connected()) break;
    else delay(2);
    if (len > 0 && (int)got >= len) break;
  }
  String ctype = http.header("Content-Type");
  if (ctype.isEmpty()) ctype = "image/png";
  http.end();
  if (got < 16) { free(pbuf); server.send(502, "text/plain", "Empty"); return; }
  server.sendHeader("Cache-Control", "no-store");
  server.send_P(200, ctype.c_str(), (const char*)pbuf, got);
  free(pbuf);
});
server.on("/api/pause", HTTP_POST, []() {
  if (uiState != STATE_STANDBY) togglePlaybackPause();
  server.send(200, "text/plain", "OK");
});
#if ENABLE_IR_REMOTE
server.on("/api/ir/state", HTTP_GET, []() {
  String j = "{";
  j += "\"enabled\":" + String((pinCfg.irEn && pinCfg.irPin >= 0) ? "true" : "false") + ",";
  j += "\"pin\":" + String((int)pinCfg.irPin) + ",";
  j += "\"learning\":" + String(irLearning ? "true" : "false") + ",";
  j += "\"learnIdx\":" + String(irLearnCursor) + ",";
  unsigned long rem = (irLearning && millis() - irLearnStartMs < 15000UL) ? (15000UL - (millis() - irLearnStartMs)) : 0UL;
  j += "\"remainMs\":" + String((unsigned long)rem) + ",";
  j += "\"lastSeen\":\"" + jsonEscape(irLastSeenText) + "\",";
  j += "\"keys\":[";
  for (int i = 0; i < IR_ACTION_COUNT; ++i) {
    if (i) j += ",";
    String pName = irKeys[i].valid ? typeToString((decode_type_t)irKeys[i].protocol) : String("");
    String cHex  = irKeys[i].valid ? uint64ToString(irKeys[i].code, 16) : String("");
    j += "{\"idx\":" + String(i) + ",\"name\":\"" + jsonEscape(irActionNames[i]) + "\",";
    j += "\"valid\":" + String(irKeys[i].valid ? "true" : "false") + ",";
    j += "\"proto\":" + String((unsigned)irKeys[i].protocol) + ",";
    j += "\"protoName\":\"" + jsonEscape(pName) + "\",";
    j += "\"code\":\"" + cHex + "\"}";
  }
  j += "]}";
  server.send(200, "application/json", j);
});
server.on("/api/ir/import", HTTP_POST, []() {
  String data = server.hasArg("data") ? server.arg("data") : "";
  if (data.length() == 0) { server.send(400, "application/json", "{\"ok\":false}"); return; }
  // Сначала очищаем старые привязки, затем восстанавливаем из строк idx|proto|hexCode
  for (int i = 0; i < IR_ACTION_COUNT; ++i) clearIrBinding(i);
  int start = 0;
  int restored = 0;
  while (start < (int)data.length()) {
    int nl = data.indexOf('\n', start);
    if (nl < 0) nl = data.length();
    String line = data.substring(start, nl);
    line.trim();
    start = nl + 1;
    int p1 = line.indexOf('|');
    int p2 = (p1 > 0) ? line.indexOf('|', p1 + 1) : -1;
    if (p1 > 0 && p2 > p1) {
      int idx = line.substring(0, p1).toInt();
      uint16_t pr = (uint16_t)line.substring(p1 + 1, p2).toInt();
      String hexS = line.substring(p2 + 1); hexS.trim();
      if (hexS.startsWith("0x") || hexS.startsWith("0X")) hexS = hexS.substring(2);
      uint64_t code = strtoull(hexS.c_str(), nullptr, 16);
      if (idx >= 0 && idx < IR_ACTION_COUNT && code != 0) {
        saveIrBindingRaw(idx, pr, code, true);
        restored++;
      }
    }
  }
  needFullRedraw = true;
  server.send(200, "application/json", "{\"ok\":true,\"count\":" + String(restored) + "}");
});
server.on("/api/ir/learn", HTTP_POST, []() {
  if (!pinCfg.irEn || pinCfg.irPin < 0) {
    server.send(400, "application/json", "{\"ok\":false,\"err\":\"IR disabled\"}");
    return;
  }
  int idx = server.hasArg("idx") ? server.arg("idx").toInt() : -1;
  if (idx < 0 || idx >= IR_ACTION_COUNT) {
    server.send(400, "application/json", "{\"ok\":false,\"err\":\"Bad idx\"}");
    return;
  }
  irLearnCursor = idx;
  irLearning = true;
  irLearnStartMs = millis();
  needFullRedraw = true;
  server.send(200, "application/json", "{\"ok\":true}");
});
server.on("/api/ir/cancel", HTTP_POST, []() {
  irLearning = false;
  needFullRedraw = true;
  server.send(200, "application/json", "{\"ok\":true}");
});
server.on("/api/ir/clear", HTTP_POST, []() {
  int idx = server.hasArg("idx") ? server.arg("idx").toInt() : -2;
  if (idx == -1) {
    irLearning = false;
    for (int i = 0; i < IR_ACTION_COUNT; ++i) clearIrBinding(i);
    needFullRedraw = true;
    server.send(200, "application/json", "{\"ok\":true}");
  } else if (idx >= 0 && idx < IR_ACTION_COUNT) {
    clearIrBinding(idx);
    needFullRedraw = true;
    server.send(200, "application/json", "{\"ok\":true}");
  } else {
    server.send(400, "application/json", "{\"ok\":false}");
  }
});
#endif
server.on("/api/mqtt", HTTP_GET, []() {
  String j = "{";
  j += "\"enabled\":" + String(mqttHa.cfg.enabled ? "true" : "false") + ",";
  j += "\"host\":\"" + jsonEscape(mqttHa.cfg.host) + "\",";
  j += "\"port\":" + String(mqttHa.cfg.port) + ",";
  j += "\"user\":\"" + jsonEscape(mqttHa.cfg.user) + "\",";
  j += "\"hasPass\":" + String(mqttHa.cfg.pass.length() > 0 ? "true" : "false") + ",";
  j += "\"topic\":\"" + jsonEscape(mqttHa.cfg.baseTopic) + "\",";
  j += "\"haDiscovery\":" + String(mqttHa.cfg.haDiscovery ? "true" : "false") + ",";
  j += "\"connected\":" + String(mqttHa.connected ? "true" : "false") + ",";
  j += "\"status\":\"" + jsonEscape(mqttHa.getStatusText()) + "\"";
  j += "}";
  server.send(200, "application/json", j);
});
server.on("/api/mqtt", HTTP_POST, []() {
  MqttConfig c = mqttHa.cfg;
  if (server.hasArg("enabled"))     c.enabled     = (server.arg("enabled") == "1" || server.arg("enabled") == "true");
  if (server.hasArg("host"))        c.host        = server.arg("host");
  if (server.hasArg("port"))        c.port        = (uint16_t)constrain(server.arg("port").toInt(), 1, 65535);
  if (server.hasArg("user"))        c.user        = server.arg("user");
  if (server.hasArg("pass")) {
    String p = server.arg("pass");
    if (p != "__keep__") c.pass = p;
  }
  if (server.hasArg("topic"))       c.baseTopic   = server.arg("topic");
  if (server.hasArg("haDiscovery")) c.haDiscovery = (server.arg("haDiscovery") == "1" || server.arg("haDiscovery") == "true");
  mqttHa.setConfig(c);
  saveMqttSettings();
  syncMqttState(true);
  server.send(200, "application/json", "{\"ok\":true}");
});
dlnaMgr.attachWebRoutes(
  server,
  []() -> int { return constrain((int)lroundf(volume * 100.0f / 21.0f), 0, 100); },
  []() -> bool { return uiState != STATE_STANDBY && audio.isRunning(); },
  []() -> bool { return audioPaused; }
);
server.on("/api/dlna/cfg", HTTP_GET, []() {
  String j = "{\"dmrEnabled\":" + String(dlnaMgr.dmrEnabled ? "true" : "false") +
             ",\"ip\":\"" + (WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString() : "") + "\"}";
  server.send(200, "application/json", j);
});
server.on("/api/dlna/cfg", HTTP_POST, []() {
  bool en = server.hasArg("dmrEnabled") && (server.arg("dmrEnabled") == "1" || server.arg("dmrEnabled") == "true");
  dlnaMgr.setDmrEnabled(en);
  saveDlnaSettings();
  server.send(200, "application/json", "{\"ok\":true}");
});
server.on("/api/dlna/discover", HTTP_POST, []() {
  dlnaCmdDone = false;
  dlnaPendingCmd = 1;
  server.send(200, "application/json", "{\"status\":\"pending\"}");
});
server.on("/api/dlna/browse", HTTP_POST, []() {
  dlnaBrowseSrv = server.hasArg("srv") ? server.arg("srv").toInt() : 0;
  dlnaBrowseObj = server.hasArg("id") ? server.arg("id") : "0";
  dlnaCmdDone = false;
  dlnaPendingCmd = 2;
  server.send(200, "application/json", "{\"status\":\"pending\"}");
});
server.on("/api/dlna/res", HTTP_GET, []() {
  String j = "{\"done\":" + String(dlnaCmdDone ? "true" : "false") +
             ",\"busy\":" + String(dlnaBusy ? "true" : "false") +
             ",\"err\":\"" + jsonEscape(dlnaMgr.lastError) + "\",\"servers\":[";
  for (size_t i = 0; i < dlnaMgr.servers.size(); ++i) {
    if (i) j += ",";
    j += "{\"idx\":" + String((int)i) + ",\"name\":\"" + jsonEscape(dlnaMgr.servers[i].name) + "\"}";
  }
  j += "],\"entries\":[";
  for (size_t i = 0; i < dlnaMgr.entries.size(); ++i) {
    if (i) j += ",";
    const auto& e = dlnaMgr.entries[i];
    j += "{\"folder\":" + String(e.isFolder ? "true" : "false") +
         ",\"id\":\"" + jsonEscape(e.id) +
         "\",\"title\":\"" + jsonEscape(e.title) +
         "\",\"url\":\"" + jsonEscape(e.url) +
         "\",\"cover\":\"" + jsonEscape(e.coverUrl) + "\"}";
  }
  j += "]}";
  server.send(200, "application/json", j);
});
server.on("/api/dlna/play", HTTP_POST, []() {
  String url = server.hasArg("url") ? server.arg("url") : "";
  String title = server.hasArg("title") ? server.arg("title") : "DLNA";
  String cov = server.hasArg("cover") ? server.arg("cover") : "";
  if (!url.startsWith("http://") && !url.startsWith("https://")) {
    server.send(400, "application/json", "{\"err\":\"Неверный URL\"}");
    return;
  }
  DlnaDmrCmd c; c.act = DLNA_ACT_PLAY_URL; c.url = url; c.title = title; c.coverUrl = cov;
  dlnaMgr.pushDmrCmd(c);
  server.send(200, "application/json", "{\"ok\":true}");
});
server.on("/api/alarms", HTTP_GET, []() {
  String j = "{\"ringing\":";
  j += (alarmRinging ? "true" : "false");
  j += ",\"snoozed\":";
  j += ((alarmSnoozeUntilMs > 0) ? "true" : "false");
  j += ",\"slots\":[";
  for (int i = 0; i < 2; ++i) {
    if (i > 0) j += ",";
    j += "{\"id\":" + String(i) +
         ",\"enabled\":" + String(alarms[i].enabled ? "true" : "false") +
         ",\"hour\":" + String(alarms[i].hour) +
         ",\"minute\":" + String(alarms[i].minute) +
         ",\"daysMask\":" + String(alarms[i].daysMask) +
         ",\"volume\":" + String(alarms[i].volume) +
         ",\"source\":" + String(alarms[i].source) +
         ",\"stationIdx\":" + String(alarms[i].stationIdx) +
         ",\"fadeSec\":" + String(alarms[i].fadeSec) +
         ",\"snoozeMin\":" + String(alarms[i].snoozeMin) +
         ",\"autoStopMin\":" + String(alarms[i].autoStopMin) +
         ",\"schedMode\":" + String(alarms[i].schedMode) +
         ",\"workDays\":" + String(alarms[i].workDays) +
         ",\"offDays\":" + String(alarms[i].offDays) +
         ",\"shift2Days\":" + String(alarms[i].shift2Days) +
         ",\"off2Days\":" + String(alarms[i].off2Days) +
         ",\"hour2\":" + String(alarms[i].hour2) +
         ",\"minute2\":" + String(alarms[i].minute2) +
         ",\"startDay\":" + String((unsigned long)alarms[i].startDay) + "}";
  }
  j += "]}";
  server.send(200, "application/json", j);
});
server.on("/api/alarms", HTTP_POST, []() {
  int id = server.hasArg("id") ? constrain(server.arg("id").toInt(), 0, 1) : 0;
  AlarmSlot& a = alarms[id];
  if (server.hasArg("enabled"))     a.enabled     = (server.arg("enabled") == "1" || server.arg("enabled") == "true");
  if (server.hasArg("hour"))        a.hour        = (uint8_t)constrain(server.arg("hour").toInt(), 0, 23);
  if (server.hasArg("minute"))      a.minute      = (uint8_t)constrain(server.arg("minute").toInt(), 0, 59);
  if (server.hasArg("daysMask"))    a.daysMask    = (uint8_t)(server.arg("daysMask").toInt() & 0x7F);
  if (server.hasArg("volume"))      a.volume      = (uint8_t)constrain(server.arg("volume").toInt(), 1, 21);
  if (server.hasArg("source"))      a.source      = (uint8_t)constrain(server.arg("source").toInt(), 0, 2);
  if (server.hasArg("stationIdx"))  a.stationIdx  = (uint16_t)max(0, (int)server.arg("stationIdx").toInt());
  if (server.hasArg("fadeSec"))     a.fadeSec     = (uint8_t)constrain(server.arg("fadeSec").toInt(), 0, 60);
  if (server.hasArg("snoozeMin"))   a.snoozeMin   = (uint8_t)constrain(server.arg("snoozeMin").toInt(), 1, 30);
  if (server.hasArg("autoStopMin")) a.autoStopMin = (uint8_t)constrain(server.arg("autoStopMin").toInt(), 5, 120);
  if (server.hasArg("schedMode"))   a.schedMode   = (uint8_t)constrain(server.arg("schedMode").toInt(), 0, 1);
  if (server.hasArg("workDays"))    a.workDays    = (uint8_t)constrain(server.arg("workDays").toInt(), 1, 14);
  if (server.hasArg("offDays"))     a.offDays     = (uint8_t)constrain(server.arg("offDays").toInt(), 0, 14);
  if (server.hasArg("shift2Days"))  a.shift2Days  = (uint8_t)constrain(server.arg("shift2Days").toInt(), 0, 14);
  if (server.hasArg("off2Days"))    a.off2Days    = (uint8_t)constrain(server.arg("off2Days").toInt(), 0, 14);
  if (server.hasArg("hour2"))       a.hour2       = (uint8_t)constrain(server.arg("hour2").toInt(), 0, 23);
  if (server.hasArg("minute2"))     a.minute2     = (uint8_t)constrain(server.arg("minute2").toInt(), 0, 59);
  if (server.hasArg("startDay"))    a.startDay    = (uint32_t)strtoul(server.arg("startDay").c_str(), nullptr, 10);
  saveAlarmSettings();
  needFullRedraw = true;
  server.send(200, "text/plain", "OK");
});
server.on("/api/alarm/snooze", HTTP_POST, []() {
  snoozeActiveAlarm();
  server.send(200, "text/plain", "OK");
});
server.on("/api/alarm/dismiss", HTTP_POST, []() {
  dismissActiveAlarm();
  server.send(200, "text/plain", "OK");
});
server.on("/api/staroe/seek", HTTP_POST, []() {
  int delta = server.hasArg("delta") ? server.arg("delta").toInt() : 0;
  if (activeMode == MODE_STAROE && staroeSource.playingArchive && audio.isRunning() && delta != 0) {
    audio.setTimeOffset(delta);
    staroeLastSaveMs = millis();
  }
  server.send(200, "text/plain", "OK");
});
// --- API выборочного резервного копирования (Экспорт / Импорт LittleFS-файлов) ---
server.on("/api/backup/export", HTTP_GET, []() {
  auto readLfs = [](const char* path) -> String {
    if (!LittleFS.exists(path)) return "";
    File f = LittleFS.open(path, "r");
    if (!f) return "";
    String s;
    size_t sz = f.size();
    if (sz > 65536) sz = 65536;
    s.reserve(sz + 4);
    while (f.available() && s.length() < sz) s += (char)f.read();
    f.close();
    return s;
  };
  bool incStations = !server.hasArg("stations") || server.arg("stations") == "1";
  bool incShelves  = !server.hasArg("shelves")  || server.arg("shelves")  == "1";
  bool incAccounts = server.hasArg("accounts")  && server.arg("accounts") == "1";
  String j = "{";
  bool first = true;
  if (incStations) {
    j += "\"stationsTxt\":\"" + jsonEscape(readLfs("/stations.txt")) + "\"";
    first = false;
  }
  if (incShelves) {
    if (!first) j += ",";
    j += "\"staroeTxt\":\"" + jsonEscape(readLfs("/staroe_shelf.txt")) + "\"";
    j += ",\"booksTxt\":\"" + jsonEscape(readLfs("/bookshelf.txt")) + "\"";
    j += ",\"podcastsTxt\":\"" + jsonEscape(readLfs("/podcasts.txt")) + "\"";
    first = false;
  }
  if (incAccounts) {
    if (!first) j += ",";
    String ymTok = ym.hasToken() ? ym.token : "";
    String mrUrl = mr.fullPublicUrl();
    j += "\"ymToken\":\"" + jsonEscape(ymTok) + "\",\"mrLink\":\"" + jsonEscape(mrUrl) + "\"";
  }
  j += "}";
  server.send(200, "application/json", j);
});
server.on("/api/backup/import", HTTP_POST, []() {
  auto writeLfs = [](const char* path, const String& data) {
    File f = LittleFS.open(path, "w");
    if (!f) return;
    f.print(data);
    f.close();
  };
  if (server.hasArg("stationsTxt")) {
    writeLfs("/stations.txt", server.arg("stationsTxt"));
    loadStations();
    if (!stations.empty()) currentStation = constrain(currentStation, 0, (int)stations.size() - 1);
    else currentStation = 0;
  }
  if (server.hasArg("staroeTxt")) {
    writeLfs("/staroe_shelf.txt", server.arg("staroeTxt"));
    staroeSource.loadShelf();
  }
  if (server.hasArg("booksTxt")) {
    writeLfs("/bookshelf.txt", server.arg("booksTxt"));
    bookSource.begin();
  }
  if (server.hasArg("podcastsTxt")) {
    writeLfs("/podcasts.txt", server.arg("podcastsTxt"));
    podcastSource.begin();
  }
  needFullRedraw = true;
  server.send(200, "text/plain", "OK");
});
server.on("/api/settings", HTTP_POST, []() {
const char* keys[10] = {"srcRadio", "srcYandex", "srcMailru", "srcSd", "srcUsb", "srcBook", "srcLbook", "srcStaroe", "srcTorrent", "srcMds"};
for (int i = 0; i < 10; ++i) if (server.hasArg(keys[i])) sourceEnabled[i] = (server.arg(keys[i]) == "1");
const char* skinKeys[10] = {"skinRadio", "skinYandex", "skinMailru", "skinSd", "skinUsb", "skinBook", "skinLbook", "skinStaroe", "skinTorrent", "skinMds"};
const char* screensaverKeys[10] = {"ssRadio", "ssYandex", "ssMailru", "ssSd", "ssUsb", "ssBook", "ssLbook", "ssStaroe", "ssTorrent", "ssMds"};
for (int i = 0; i < 10; ++i) {
  if (server.hasArg(screensaverKeys[i]) &&
      !isScreensaverModeSupported(server.arg(screensaverKeys[i]).toInt())) {
    server.send(400, "text/plain", "Invalid source screensaver");
    return;
  }
}
for (int i = 0; i < 10; ++i) {
  if (server.hasArg(skinKeys[i])) {
    const int skinId = server.arg(skinKeys[i]).toInt();
    if (!isSourceSkinAllowed(skinId, i)) {
      server.send(400, "text/plain", "Invalid source skin");
      return;
    }
    sourceSkinId[i] = (uint8_t)skinId;
    if (i == (int)MODE_RADIO && activeMode == MODE_RADIO && isCoverDisabledForCurrentMode()) {
      cancelCoverArt();
    }
  }
  if (server.hasArg(screensaverKeys[i])) {
    sourceScreensaverMode[i] = (uint8_t)server.arg(screensaverKeys[i]).toInt();
  }
}
if (server.hasArg("menuStyle")) {
  int ms = server.arg("menuStyle").toInt();
  if (ms >= 0 && ms <= 3) sourceMenuStyle = (uint8_t)ms;
}
if (server.hasArg("tftRotate180")) {
  bool rot = (server.arg("tftRotate180") == "1");
  if (rot != tftRotate180) {
    tftRotate180 = rot;
    applyTftRotation();
    needFullRedraw = true;
  }
}
if (server.hasArg("tftInvert")) {
  bool inv = (server.arg("tftInvert") == "1");
  if (inv != tftInvert) {
    tftInvert = inv;
    pinCfg.tftInvert = inv;
    if (pinCustomLoaded) {
      Preferences p;
      p.begin("pins", false);
      p.putBool("tftInv", inv);
      p.end();
    }
    tft.invertDisplay(tftInvert);
    needFullRedraw = true;
  }
}
if (server.hasArg("tzInfo")) {
  String tz = server.arg("tzInfo");
  tz.trim();
  if (tz.length() >= 3 && tz.length() <= 48 && tz != tzInfo) {
    tzInfo = tz;
    configTzTime(tzInfo.c_str(), NTP_SERVER_1, NTP_SERVER_2);
    needFullRedraw = true;
  }
}
if (server.hasArg("brightPct")) {
  int pct = constrain(server.arg("brightPct").toInt(), 10, 100);
  activeBrightness = (uint8_t)constrain((int)lroundf(pct * 255.0f / 100.0f), 25, 255);
  if (uiState != STATE_STANDBY && !isScreenDimmed) tft.setBrightness(activeBrightness);
}
bool anySource = false; for (int i = 0; i < 10; ++i) anySource |= sourceEnabled[i];
if (!anySource) sourceEnabled[(int)activeMode] = true;
saveSourceSettings();
if (!sourceEnabled[(int)activeMode]) switchMode((AppMode)nextEnabledSource((int)activeMode, 1));
if (server.hasArg("dimScreensaver")) {
  const bool hasSourceScreensaver =
      server.hasArg("ssRadio") || server.hasArg("ssYandex") ||
      server.hasArg("ssMailru") || server.hasArg("ssSd") || server.hasArg("ssUsb") ||
      server.hasArg("ssBook") || server.hasArg("ssLbook") || server.hasArg("ssStaroe") || server.hasArg("ssTorrent") || server.hasArg("ssMds");
  const int mode = server.arg("dimScreensaver").toInt();
  if (!hasSourceScreensaver && isScreensaverModeSupported(mode)) {
    for (int i = 0; i < 10; ++i) sourceScreensaverMode[i] = (uint8_t)mode;
    saveSourceSettings();
  }
}
if (server.hasArg("dimSeconds")) screenDimSeconds = normalizeScreenDimSeconds(server.arg("dimSeconds").toInt());
if (server.hasArg("dimEnabled")) screenDimEnabled = (server.arg("dimEnabled") == "1");
if (server.hasArg("saverEnabled")) screensaverEnabled = (server.arg("saverEnabled") == "1");
if (server.hasArg("saverSeconds")) screensaverSeconds = normalizeScreensaverSeconds(server.arg("saverSeconds").toInt());
if (server.hasArg("autoEnabled")) autoOffEnabled = (server.arg("autoEnabled") == "1");
if (server.hasArg("autoMinutes")) autoOffMinutes = constrain(server.arg("autoMinutes").toInt(), 10, 180);
if (server.hasArg("advFolder")) { sdAutoAdvanceFolder = (server.arg("advFolder") == "1"); saveSourceSettings(); }
if (server.hasArg("ghChk")) { ghCheckEnabled = (server.arg("ghChk") == "1"); if (!ghCheckEnabled) { ghUpdateAvail = false; ghCheckMsg = "Проверка обновлений отключена"; } saveSourceSettings(); }
  if (server.hasArg("autoOta")) { ghAutoUpdate = (server.arg("autoOta") == "1"); saveSourceSettings(); }
if (server.hasArg("prebufPct")) {
  int pb = server.arg("prebufPct").toInt();
  if (pb != 0 && pb != 30 && pb != 50 && pb != 70) pb = 0;
  radioPrebufPct = (uint8_t)pb;
  saveRadioPrebufPct();
}
saveScreenDimSettings(); saveAutoOffSettings();
noteUserActivity(); needFullRedraw = true;
server.send(200, "text/plain", "OK");
});
server.on("/api/eq", HTTP_POST, []() {
if (server.hasArg("bass")) equalizerBassDb = constrain(server.arg("bass").toInt(), -12, 12);
if (server.hasArg("treble")) equalizerTrebleDb = constrain(server.arg("treble").toInt(), -12, 12);
if (server.hasArg("loud")) equalizerLoudness = constrain(server.arg("loud").toInt(), 0, 10);
if (server.hasArg("bal")) equalizerBalance = constrain(server.arg("bal").toInt(), -10, 10);
if (server.hasArg("norm")) {
  bool nv = (server.arg("norm") == "1" || server.arg("norm") == "true");
  if (nv != equalizerAutoNorm) autoNormResetPending = true;
  equalizerAutoNorm = nv;
}
applyEqualizerSettings();
saveEqualizerSettings();
needFullRedraw = true;
server.send(200, "text/plain", "OK");
});
server.on("/api/amp/toggle", HTTP_POST, []() {
if (pinCfg.ampEn && pinCfg.ampPin >= 0 && uiState != STATE_STANDBY) {
ampManualMute = !ampManualMute;
ampPendingOn  = false;
setAmpPower(!ampManualMute);
showToast(ampManualMute ? "Усилитель ВЫКЛ" : "Усилитель ВКЛ", !ampManualMute);
}
server.send(200, "text/plain", "OK");
});
server.on("/api/standby", HTTP_POST, []() {
if (uiState == STATE_STANDBY) exitStandby();
else enterStandby();
server.send(200, "text/plain", "OK");
});
server.on("/api/pins", HTTP_GET, []() {
  String j = "{";
  j += "\"custom\":" + String(pinCustomLoaded ? "true" : "false") + ",";
  j += "\"safeMode\":" + String(pinSafeModeActive ? "true" : "false") + ",";
  j += "\"tftType\":" + String(pinCfg.tftType) + ",";
  j += "\"tftFreqMhz\":" + String(pinCfg.tftFreqMhz) + ",";
  j += "\"tftCs\":" + String(pinCfg.tftCs) + ",";
  j += "\"tftDc\":" + String(pinCfg.tftDc) + ",";
  j += "\"tftRst\":" + String(pinCfg.tftRst) + ",";
  j += "\"tftBlk\":" + String(pinCfg.tftBlk) + ",";
  j += "\"tftSclk\":" + String(pinCfg.tftSclk) + ",";
  j += "\"tftMosi\":" + String(pinCfg.tftMosi) + ",";
  j += "\"tftInvert\":" + String(pinCfg.tftInvert ? "true" : "false") + ",";
  j += "\"tftRgb\":" + String(pinCfg.tftRgb ? "true" : "false") + ",";
  j += "\"i2sBclk\":" + String(pinCfg.i2sBclk) + ",";
  j += "\"i2sLrc\":" + String(pinCfg.i2sLrc) + ",";
  j += "\"i2sDout\":" + String(pinCfg.i2sDout) + ",";
  j += "\"ampEn\":" + String(pinCfg.ampEn ? "true" : "false") + ",";
  j += "\"ampPin\":" + String(pinCfg.ampPin) + ",";
  j += "\"ampHigh\":" + String(pinCfg.ampHigh ? "true" : "false") + ",";
  j += "\"sdShared\":" + String(pinCfg.sdShared ? "true" : "false") + ",";
  j += "\"sdCs\":" + String(pinCfg.sdCs) + ",";
  j += "\"sdSck\":" + String(pinCfg.sdSck) + ",";
  j += "\"sdMosi\":" + String(pinCfg.sdMosi) + ",";
  j += "\"sdMiso\":" + String(pinCfg.sdMiso) + ",";
  j += "\"enc1En\":" + String(pinCfg.enc1En ? "true" : "false") + ",";
  j += "\"enc1Clk\":" + String(pinCfg.enc1Clk) + ",";
  j += "\"enc1Dt\":" + String(pinCfg.enc1Dt) + ",";
  j += "\"enc1Sw\":" + String(pinCfg.enc1Sw) + ",";
  j += "\"enc1Steps\":" + String(pinCfg.enc1Steps) + ",";
  j += "\"enc1Rev\":" + String(pinCfg.enc1Rev ? "true" : "false") + ",";
  j += "\"enc2En\":" + String(pinCfg.enc2En ? "true" : "false") + ",";
  j += "\"enc2Clk\":" + String(pinCfg.enc2Clk) + ",";
  j += "\"enc2Dt\":" + String(pinCfg.enc2Dt) + ",";
  j += "\"enc2Sw\":" + String(pinCfg.enc2Sw) + ",";
  j += "\"enc2Rev\":" + String(pinCfg.enc2Rev ? "true" : "false") + ",";
  j += "\"btnUp\":" + String(pinCfg.btnUp) + ",";
  j += "\"btnDown\":" + String(pinCfg.btnDown) + ",";
  j += "\"btnOk\":" + String(pinCfg.btnOk) + ",";
  j += "\"btnPwr\":" + String(pinCfg.btnPwr) + ",";
  j += "\"irEn\":" + String(pinCfg.irEn ? "true" : "false") + ",";
  j += "\"irPin\":" + String(pinCfg.irPin) + ",";
  j += "\"ledPin\":" + String(pinCfg.ledPin) + ",";
  j += "\"touchType\":" + String(pinCfg.touchType) + ",";
  j += "\"touchCs\":" + String(pinCfg.touchCs) + ",";
  j += "\"touchMiso\":" + String(pinCfg.touchMiso) + ",";
  j += "\"touchIrq\":" + String(pinCfg.touchIrq) + ",";
  j += "\"touchSda\":" + String(pinCfg.touchSda) + ",";
  j += "\"touchScl\":" + String(pinCfg.touchScl) + ",";
  j += "\"touchRst\":" + String(pinCfg.touchRst);
  j += "}";
  server.send(200, "application/json", j);
});
server.on("/api/pins", HTTP_POST, []() {
  PinConfig nc = pinCfg;
  auto argInt = [&](const char* k, int defVal) -> int {
    return server.hasArg(k) ? server.arg(k).toInt() : defVal;
  };
  auto argBool = [&](const char* k, bool defVal) -> bool {
    if (!server.hasArg(k)) return defVal;
    String v = server.arg(k);
    return (v == "1" || v == "true");
  };
  nc.tftType    = (uint8_t)constrain(argInt("tftType", nc.tftType), 0, (int)TFT_TYPE_NONE);
  nc.tftFreqMhz = (uint8_t)constrain(argInt("tftFreqMhz", nc.tftFreqMhz), 10, 80);
  nc.tftCs      = (int8_t)argInt("tftCs", nc.tftCs);
  nc.tftDc      = (int8_t)argInt("tftDc", nc.tftDc);
  nc.tftRst     = (int8_t)argInt("tftRst", nc.tftRst);
  nc.tftBlk     = (int8_t)argInt("tftBlk", nc.tftBlk);
  nc.tftSclk    = (int8_t)argInt("tftSclk", nc.tftSclk);
  nc.tftMosi    = (int8_t)argInt("tftMosi", nc.tftMosi);
  nc.tftInvert  = argBool("tftInvert", nc.tftInvert);
  nc.tftRgb     = argBool("tftRgb", nc.tftRgb);
  nc.i2sBclk    = (int8_t)argInt("i2sBclk", nc.i2sBclk);
  nc.i2sLrc     = (int8_t)argInt("i2sLrc", nc.i2sLrc);
  nc.i2sDout    = (int8_t)argInt("i2sDout", nc.i2sDout);
  nc.ampEn      = argBool("ampEn", nc.ampEn);
  nc.ampPin     = (int8_t)argInt("ampPin", nc.ampPin);
  nc.ampHigh    = argBool("ampHigh", nc.ampHigh);
  nc.sdShared   = argBool("sdShared", nc.sdShared);
  nc.sdCs       = (int8_t)argInt("sdCs", nc.sdCs);
  nc.sdSck      = (int8_t)argInt("sdSck", nc.sdSck);
  nc.sdMosi     = (int8_t)argInt("sdMosi", nc.sdMosi);
  nc.sdMiso     = (int8_t)argInt("sdMiso", nc.sdMiso);
  nc.enc1En     = argBool("enc1En", nc.enc1En);
  nc.enc1Clk    = (int8_t)argInt("enc1Clk", nc.enc1Clk);
  nc.enc1Dt     = (int8_t)argInt("enc1Dt", nc.enc1Dt);
  nc.enc1Sw     = (int8_t)argInt("enc1Sw", nc.enc1Sw);
  nc.enc1Steps  = (argInt("enc1Steps", nc.enc1Steps) == 2) ? 2 : 4;
  nc.enc1Rev    = argBool("enc1Rev", nc.enc1Rev);
  nc.enc2En     = argBool("enc2En", nc.enc2En);
  nc.enc2Clk    = (int8_t)argInt("enc2Clk", nc.enc2Clk);
  nc.enc2Dt     = (int8_t)argInt("enc2Dt", nc.enc2Dt);
  nc.enc2Sw     = (int8_t)argInt("enc2Sw", nc.enc2Sw);
  nc.enc2Rev    = argBool("enc2Rev", nc.enc2Rev);
  nc.btnUp      = (int8_t)argInt("btnUp", nc.btnUp);
  nc.btnDown    = (int8_t)argInt("btnDown", nc.btnDown);
  nc.btnOk      = (int8_t)argInt("btnOk", nc.btnOk);
  nc.btnPwr     = (int8_t)argInt("btnPwr", nc.btnPwr);
  nc.irEn       = argBool("irEn", nc.irEn);
  nc.irPin      = (int8_t)argInt("irPin", nc.irPin);
  nc.ledPin     = (int8_t)argInt("ledPin", nc.ledPin);
  nc.touchType  = (uint8_t)constrain(argInt("touchType", nc.touchType), 0, (int)TOUCH_TYPE_CST3530);
  nc.touchCs    = (int8_t)argInt("touchCs", nc.touchCs);
  nc.touchMiso  = (int8_t)argInt("touchMiso", nc.touchMiso);
  nc.touchIrq   = (int8_t)argInt("touchIrq", nc.touchIrq);
  nc.touchSda   = (int8_t)argInt("touchSda", nc.touchSda);
  nc.touchScl   = (int8_t)argInt("touchScl", nc.touchScl);
  nc.touchRst   = (int8_t)argInt("touchRst", nc.touchRst);

  struct PinEntry { const char* name; int8_t pin; bool allowOff; bool sharedSpiLine; };
  PinEntry list[] = {
    {"TFT_CS", nc.tftCs, true, false}, {"TFT_DC", nc.tftDc, false, false},
    {"TFT_RST", nc.tftRst, true, false}, {"TFT_BLK", nc.tftBlk, true, false},
    {"TFT_SCLK", nc.tftSclk, false, false}, {"TFT_MOSI", nc.tftMosi, false, false},
    {"I2S_BCLK", nc.i2sBclk, false, false}, {"I2S_LRC", nc.i2sLrc, false, false},
    {"I2S_DOUT", nc.i2sDout, false, false},
    {"AMP_PIN", nc.ampEn ? nc.ampPin : (int8_t)-1, true, false},
    {"SD_CS", nc.sdCs, true, false},
    {"SD_SCK", nc.sdSck, true, nc.sdShared},
    {"SD_MOSI", nc.sdMosi, true, nc.sdShared},
    {"SD_MISO", nc.sdMiso, true, false},
    {"ENC1_CLK", nc.enc1En ? nc.enc1Clk : (int8_t)-1, true, false},
    {"ENC1_DT", nc.enc1En ? nc.enc1Dt : (int8_t)-1, true, false},
    {"ENC1_SW", nc.enc1En ? nc.enc1Sw : (int8_t)-1, true, false},
    {"ENC2_CLK", nc.enc2En ? nc.enc2Clk : (int8_t)-1, true, false},
    {"ENC2_DT", nc.enc2En ? nc.enc2Dt : (int8_t)-1, true, false},
    {"ENC2_SW", nc.enc2En ? nc.enc2Sw : (int8_t)-1, true, false},
    {"BTN_UP", nc.btnUp, true, false}, {"BTN_DOWN", nc.btnDown, true, false},
    {"BTN_OK", nc.btnOk, true, false}, {"BTN_PWR", nc.btnPwr, true, false},
    {"IR_PIN", nc.irEn ? nc.irPin : (int8_t)-1, true, false},
    {"LED_PIN", nc.ledPin, true, false}
  };
  const int nList = (int)(sizeof(list) / sizeof(list[0]));
  for (int i = 0; i < nList; ++i) {
    if (!isValidEsp32S3Gpio(list[i].pin, list[i].allowOff)) {
      server.send(400, "text/plain; charset=utf-8",
        String("Недопустимый GPIO для ") + list[i].name + " (" + String(list[i].pin) + "). Запрещены 22..37 (Flash/PSRAM) и >48.");
      return;
    }
  }
  for (int i = 0; i < nList; ++i) {
    if (list[i].pin < 0) continue;
    for (int j = i + 1; j < nList; ++j) {
      if (list[j].pin < 0 || list[i].pin != list[j].pin) continue;
      if (list[j].sharedSpiLine &&
          ((strcmp(list[j].name, "SD_SCK") == 0 && strcmp(list[i].name, "TFT_SCLK") == 0) ||
           (strcmp(list[j].name, "SD_MOSI") == 0 && strcmp(list[i].name, "TFT_MOSI") == 0))) {
        continue;
      }
      server.send(400, "text/plain; charset=utf-8",
        String("Конфликт пинов: GPIO ") + String(list[i].pin) + " назначен сразу на " + list[i].name + " и " + list[j].name);
      return;
    }
  }
  savePinConfig(nc);
  // Синхронизируем инверсию дисплея в настройках
  tftInvert = nc.tftInvert;
  saveSourceSettings();
  rtcPinBootStrikes = 0;
  server.send(200, "text/plain; charset=utf-8", "OK");
  ampPendingOn = false;
  setAmpPower(false);
  audio.stopSong();
  delay(450);
  ESP.restart();
});
server.on("/api/rec/toggle", HTTP_POST, []() {
  if (radioRec.isRecording()) {
    radioRec.requestStop();
    showToast("Запись остановлена", true);
    needFullRedraw = true;
    server.send(200, "application/json", "{\"ok\":true,\"active\":false}");
    return;
  }
  if (!sdMounted) {
    server.send(400, "application/json", "{\"err\":\"microSD не подключена\"}");
    return;
  }
  if (activeMode != MODE_RADIO || uiState == STATE_STANDBY) {
    server.send(400, "application/json", "{\"err\":\"Запись доступна только в режиме Радио\"}");
    return;
  }
  String stName = stations.empty() ? String("Radio") : stations[currentStation].name;
  bool ok = radioRec.start(stName, streamRawTitle, streamCodec, sdMounted);
  if (ok) {
    showToast("● Запись начата", true);
    needFullRedraw = true;
    server.send(200, "application/json", "{\"ok\":true,\"active\":true,\"file\":\"" + jsonEscape(radioRec.fileName) + "\"}");
  } else {
    server.send(500, "application/json", "{\"err\":\"" + jsonEscape(radioRec.lastError) + "\"}");
  }
});
server.on("/api/touch/cal", HTTP_POST, []() {
  if (tft.isHeadless || pinCfg.touchType != TOUCH_TYPE_XPT2046) {
    server.send(400, "text/plain", "XPT2046 not active");
    return;
  }
  touchCalPending = true;
  server.send(200, "text/plain", "OK");
});
server.on("/api/pins/reset", HTTP_POST, []() {
  resetPinConfigNvs();
  rtcPinBootStrikes = 0;
  server.send(200, "text/plain; charset=utf-8", "OK");
  ampPendingOn = false;
  setAmpPower(false);
  audio.stopSong();
  delay(450);
  ESP.restart();
});
server.on("/api/reboot", HTTP_POST, []() {
flushVolumeSave();
if (activeMode == MODE_LBOOK) {
  saveCurrentLbookProgressSafe();
} else if (activeMode == MODE_PODCAST) {
  saveCurrentPodcastProgressSafe();
} else if (activeMode == MODE_BOOK && audio.isRunning() && bookSource.hasChapters()) {
  uint32_t bpos = (bookResumePos > 0) ? bookResumePos : audio.getAudioFilePosition();
  if (bpos > 0) bookSource.saveProgress(bpos);
}
server.send(200, "text/plain", "OK");
ampPendingOn = false;
setAmpPower(false);
audio.stopSong();
delay(250);
ESP.restart();
});
server.onNotFound([]() {
if (apPortalActive) {
server.sendHeader("Location", "http://" + WiFi.softAPIP().toString() + "/", true);
server.send(302, "text/plain", "");
} else {
server.send(404, "text/plain", "Not Found");
}
});
server.on("/api/ota/check", HTTP_POST, []() {
  if (ghOtaRunning) { server.send(409, "text/plain", "OTA уже выполняется"); return; }
  if (server.hasArg("ver")) {
    String ver = server.arg("ver"); ver.trim();
    String url = server.arg("url"); url.trim();
    bool avail = (server.arg("avail") == "1");
    if (avail && url.startsWith("https://github.com/greenmine2002-svg/wifi_radio_esp32s3/")) {
      ghLatestVer = ver;
      ghLatestUrl = url;
      ghUpdateAvail = true;
      ghCheckMsg = "Доступна новая версия: " + ver;
    } else {
      ghLatestVer = ver.length() ? ver : String(FW_VERSION);
      ghLatestUrl = "";
      ghUpdateAvail = false;
      ghCheckMsg = "Установлена актуальная версия (" + String(FW_VERSION) + ")";
    }
    ghLastCheckMs = millis();
    server.send(200, "text/plain", "OK");
    return;
  }
  ghCheckPending = true;
  server.send(200, "text/plain", "OK");
});
server.on("/api/ota/cloud", HTTP_POST, []() {
  if (ghOtaRunning) { server.send(409, "text/plain", "OTA уже выполняется"); return; }
  if (ghLatestUrl.length() < 10) { server.send(400, "text/plain", "Сначала нажмите «Проверить обновления»"); return; }
  ghOtaStartPending = true;
  server.send(200, "text/plain", "OK");
});
server.on("/api/ota", HTTP_POST,
  []() {
    bool ok = !Update.hasError();
    server.sendHeader("Connection", "close");
    if (ok) {
      server.send(200, "application/json", "{\"ok\":true}");
      canvas.fillScreen(0x0842);
      setSkinFont(canvas, 16);
      canvas.setTextDatum(MC_DATUM);
      canvas.setTextColor(0x67F0);
      canvas.drawString("Прошивка обновлена!", 160, 108);
      setSkinFont(canvas, 12);
      canvas.setTextColor(0xF7BE);
      canvas.drawString("Перезагрузка устройства...", 160, 134);
      canvas.pushSprite(0, 0);
      delay(500);
      ESP.restart();
    } else {
      String err = Update.errorString();
      server.send(500, "application/json", "{\"ok\":false,\"err\":\"" + jsonEscape(err) + "\"}");
      needFullRedraw = true;
    }
  },
  []() {
    HTTPUpload& upload = server.upload();
    static size_t otaWritten = 0;
    static size_t otaLastDraw = 0;
    if (upload.status == UPLOAD_FILE_START) {
      otaWritten = 0;
      otaLastDraw = 0;
      setAmpPower(false);
      audio.stopSong();
      cancelCoverArt();
      isScreenDimmed = false;
      tft.setBrightness(activeBrightness);
      Serial.printf("[OTA] Start: %s\n", upload.filename.c_str());
      canvas.fillScreen(0x0842);
      setSkinFont(canvas, 16);
      canvas.setTextDatum(MC_DATUM);
      canvas.setTextColor(0xFE60);
      canvas.drawString("Обновление (OTA)", 160, 96);
      setSkinFont(canvas, 12);
      canvas.setTextColor(0xF7BE);
      canvas.drawString("Не выключайте питание...", 160, 124);
      canvas.pushSprite(0, 0);
      if (!Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH)) {
        Serial.printf("[OTA] begin failed: %s\n", Update.errorString());
      }
    } else if (upload.status == UPLOAD_FILE_WRITE) {
      if (Update.write(upload.buf, upload.currentSize) != upload.currentSize) {
        Serial.printf("[OTA] write failed: %s\n", Update.errorString());
      } else {
        otaWritten += upload.currentSize;
        if (otaWritten - otaLastDraw >= 131072) {
          otaLastDraw = otaWritten;
          canvas.fillRect(40, 144, 240, 28, 0x0842);
          setSkinFont(canvas, 12);
          canvas.setTextDatum(MC_DATUM);
          canvas.setTextColor(0x77FF);
          canvas.drawString("Загружено: " + String((unsigned)(otaWritten / 1024)) + " КБ", 160, 158);
          canvas.pushSprite(0, 0);
        }
      }
    } else if (upload.status == UPLOAD_FILE_END) {
      if (Update.end(true)) {
        Serial.printf("[OTA] Success: %u bytes\n", (unsigned)otaWritten);
      } else {
        Serial.printf("[OTA] end failed: %s\n", Update.errorString());
      }
    } else if (upload.status == UPLOAD_FILE_ABORTED) {
      Update.abort();
      Serial.println("[OTA] Aborted");
      needFullRedraw = true;
    }
  }
);
server.begin();
}
// --- Единственная музыкальная заставка: полноэкранный Spectrum. ---
static uint16_t screensaverGradientColor(int index, int count) {
  // Плавный переход cyan -> blue -> violet -> magenta без отдельного красного блока.
  static const uint16_t palette[] = {
    0x07FF, 0x17FF, 0x27DF, 0x37BF, 0x479F, 0x577F, 0x675F, 0x773F,
    0x873F, 0x975F, 0xA77F, 0xB79F, 0xC7BF, 0xD7DF, 0xC7FF, 0xA7FF
  };
  const int paletteSize = (int)(sizeof(palette) / sizeof(palette[0]));
  int ix = (count <= 1) ? 0 : (index * (paletteSize - 1) / (count - 1));
  return palette[constrain(ix, 0, paletteSize - 1)];
}

static void drawScreensaverSpectrum(float phase) {
  const int bars = 44;
  const int x0 = 5;
  const int step = 7;
  const int barW = 5;
  const int baseY = 190;
  const int segmentsMax = 26;
  const int segmentH = 6;

  // Мягкие фоновые лучи по всей площади экрана.
  for (int i = 0; i < 22; ++i) {
    float a = phase * 0.12f + i * 0.285f;
    int x = 160 + (int)(cosf(a) * (38 + (i % 7) * 22));
    int y = 82 + (int)(sinf(a * 1.17f) * (22 + (i % 5) * 10));
    if (x > 2 && x < 318 && y > 4 && y < 186) {
      uint16_t c = (i % 2) ? 0x211F : 0x301F;
      canvas.drawPixel(x, y, c);
    }
  }

  // Столбики построены по реальным 15 полосам FFT с плавной интерполяцией.
  for (int i = 0; i < bars; ++i) {
    const float bandPos = (float)i * 14.0f / (float)(bars - 1);
    const int bandA = (int)floorf(bandPos);
    const int bandB = constrain(bandA + 1, 0, 14);
    const float mix = bandPos - (float)bandA;
    float level = screensaverSpectrumSmooth[bandA] * (1.0f - mix) + screensaverSpectrumSmooth[bandB] * mix;
    float peak = screensaverSpectrumPeak[bandA] * (1.0f - mix) + screensaverSpectrumPeak[bandB] * mix;
    level = constrain(level * 1.12f + 0.025f, 0.0f, 1.0f);
    int segments = constrain((int)(level * (float)segmentsMax), 1, segmentsMax);
    uint16_t baseColor = screensaverGradientColor(i, bars);

    for (int j = 0; j < segments; ++j) {
      int y = baseY - (j + 1) * segmentH;
      uint16_t segColor = baseColor;
      if (j >= segments - 2) segColor = 0xEFFF; // светлая вершина столбика
      else if (j < 2) segColor = (i < bars / 2) ? 0x07FF : 0x5DFF;
      canvas.fillRoundRect(x0 + i * step, y, barW, 4, 1, segColor);
    }
    int topY = baseY - segments * segmentH - 2;
    int peakY = baseY - constrain((int)(peak * (float)segmentsMax), 1, segmentsMax) * segmentH - 2;
    canvas.drawFastHLine(x0 + i * step, topY, barW, 0x7DFF);
    if (peakY < topY - 2) canvas.fillRect(x0 + i * step, peakY, barW, 2, 0xF800);
    if ((i % 2) == 0) canvas.drawFastHLine(x0 + i * step, baseY + 2, barW, 0x212F);
  }

  // Светящийся горизонт под спектром.
  canvas.drawFastHLine(3, baseY + 1, 314, 0x3D7F);
}

static void drawOpenReel(int cx, int cy, int outerR, int hubR, int tapeR, float angle) {
  canvas.fillCircle(cx + 1, cy + 2, outerR + 1, 0x0000);
  canvas.drawCircle(cx, cy, outerR, 0x9CF3);
  canvas.drawCircle(cx, cy, outerR - 1, 0x5AEB);

  canvas.fillCircle(cx, cy, outerR - 3, 0x0841);
  if (tapeR > hubR + 2) {
    canvas.fillCircle(cx, cy, tapeR, canvas.color565(92, 54, 34));
    for (int r = hubR + 4; r < tapeR - 1; r += 3) {
      const uint16_t ringCol = (r % 6 == 0) ? canvas.color565(122, 74, 46) : canvas.color565(66, 36, 20);
      canvas.drawCircle(cx, cy, r, ringCol);
    }
    canvas.drawCircle(cx, cy, tapeR, canvas.color565(145, 92, 58));
  }

  canvas.drawCircle(cx, cy, outerR - 2, 0xCE79);
  canvas.drawCircle(cx, cy, outerR - 3, 0x7BEF);
  canvas.drawCircle(cx, cy, outerR - 4, 0x39E7);

  const float step = 1.25663706f;
  const float rIn = (float)(hubR + 2);
  const float rOut = (float)(outerR - 4);
  for (int i = 0; i < 5; ++i) {
    const float a = angle + (float)i * step;
    const float wIn = 0.28f;
    const float wOut = 0.21f;
    const int x1 = cx + (int)(cosf(a - wIn) * rIn);
    const int y1 = cy + (int)(sinf(a - wIn) * rIn);
    const int x2 = cx + (int)(cosf(a + wIn) * rIn);
    const int y2 = cy + (int)(sinf(a + wIn) * rIn);
    const int x3 = cx + (int)(cosf(a + wOut) * rOut);
    const int y3 = cy + (int)(sinf(a + wOut) * rOut);
    const int x4 = cx + (int)(cosf(a - wOut) * rOut);
    const int y4 = cy + (int)(sinf(a - wOut) * rOut);
    canvas.fillTriangle(x1, y1, x2, y2, x3, y3, 0x7BEF);
    canvas.fillTriangle(x1, y1, x3, y3, x4, y4, 0x8C51);
    canvas.drawLine(x1, y1, x4, y4, 0xDEFB);
    canvas.drawLine(x2, y2, x3, y3, 0x39E7);
  }

  canvas.fillCircle(cx, cy, hubR + 2, 0x10A2);
  canvas.drawCircle(cx, cy, hubR + 2, 0x07FF);
  canvas.drawCircle(cx, cy, hubR + 1, 0x3D7F);
  canvas.fillCircle(cx, cy, hubR - 2, 0x2124);
  for (int i = 0; i < 3; ++i) {
    const float a = angle + (float)i * 2.0943951f;
    const int x1 = cx + (int)(cosf(a) * 5.0f);
    const int y1 = cy + (int)(sinf(a) * 5.0f);
    const int x2 = cx + (int)(cosf(a) * (float)(hubR + 1));
    const int y2 = cy + (int)(sinf(a) * (float)(hubR + 1));
    canvas.drawLine(x1, y1, x2, y2, 0x07FF);
  }
  canvas.fillCircle(cx, cy, 5, 0x9CF3);
  canvas.drawCircle(cx, cy, 5, 0xFFFF);
  canvas.fillCircle(cx, cy, 2, 0x18E3);
}

static void drawAnalogVuMeter(int x, int y, int w, int h, float level) {
  canvas.fillRoundRect(x, y, w, h, 3, 0x1082);
  canvas.drawRoundRect(x, y, w, h, 3, 0x6B4D);
  canvas.fillRect(x + 2, y + 2, w - 4, h - 4, 0x3140);
  canvas.fillRoundRect(x + 5, y + 4, w - 10, h - 7, 3, 0x6240);
  canvas.fillRoundRect(x + 9, y + 7, w - 18, h - 10, 2, 0x9380);

  const int pivotX = x + w / 2;
  const int pivotY = y + h + 4;
  const float arcR = (float)(h - 2);
  for (int i = 0; i <= 10; ++i) {
    const float t = (float)i / 10.0f;
    const float a = -2.28f + t * 1.42f;
    const uint16_t tickCol = (i >= 8) ? 0xF800 : 0xFFDE;
    const int r1 = (int)arcR - ((i % 2 == 0) ? 4 : 2);
    const int r2 = (int)arcR;
    canvas.drawLine(pivotX + (int)(cosf(a) * r1), pivotY + (int)(sinf(a) * r1),
                    pivotX + (int)(cosf(a) * r2), pivotY + (int)(sinf(a) * r2), tickCol);
  }

  const float clamped = constrain(level, 0.0f, 1.0f);
  const float needleA = -2.28f + clamped * 1.42f;
  const int tipX = pivotX + (int)(cosf(needleA) * (arcR + 1.0f));
  const int tipY = pivotY + (int)(sinf(needleA) * (arcR + 1.0f));
  const int baseX = pivotX + (int)(cosf(needleA) * 7.0f);
  const int baseY = pivotY + (int)(sinf(needleA) * 7.0f);
  canvas.drawLine(baseX + 1, baseY, tipX + 1, tipY, 0x18C0);
  canvas.drawLine(baseX, baseY, tipX, tipY, (clamped > 0.85f) ? 0xF980 : 0x07FF);
  canvas.fillCircle(pivotX, y + h - 2, 3, 0x18E3);
  canvas.drawCircle(pivotX, y + h - 2, 3, 0x9CF3);
}

static void drawScreensaverReelDeck(float phase, float levelL, float levelR) {
  static float reelAngle = 0.0f;
  static float lastPhase = 0.0f;
  static float smoothL = 0.0f;
  static float smoothR = 0.0f;

  float dt = phase - lastPhase;
  if (dt < 0.0f || dt > 1.0f) dt = 0.03f;
  lastPhase = phase;

  const float targetL = constrain(levelL, 0.0f, 1.0f);
  const float targetR = constrain(levelR, 0.0f, 1.0f);
  smoothL += (targetL - smoothL) * ((targetL > smoothL) ? 0.55f : 0.18f);
  smoothR += (targetR - smoothR) * ((targetR > smoothR) ? 0.55f : 0.18f);

  const float energy = (smoothL + smoothR) * 0.5f;
  reelAngle += dt * (0.95f + energy * 1.65f);
  const float reelBalance = 0.5f + 0.45f * sinf(phase * 0.05f);
  const int leftTapeR = 17 + (int)((1.0f - reelBalance) * 19.0f);
  const int rightTapeR = 17 + (int)(reelBalance * 19.0f);

  canvas.fillScreen(0x0842);
  canvas.drawRect(2, 2, 316, 236, 0x1947);
  canvas.drawFastHLine(10, 188, 300, 0x059F);
  canvas.drawFastHLine(40, 189, 240, 0x07FF);
  canvas.drawRoundRect(8, 192, 304, 42, 4, 0x1947);

  canvas.fillRoundRect(12, 8, 296, 176, 8, 0x18E4);
  canvas.drawRoundRect(12, 8, 296, 176, 8, 0x5B6E);
  canvas.drawRoundRect(15, 11, 290, 170, 6, 0x2966);
  canvas.fillRect(14, 52, 2, 44, 0xFD20);
  canvas.fillRect(304, 52, 2, 44, 0xFD20);
  canvas.drawFastHLine(85, 12, 150, 0x07FF);

  const int screwX[4] = {21, 299, 21, 299};
  const int screwY[4] = {17, 17, 174, 174};
  for (int i = 0; i < 4; ++i) {
    canvas.fillCircle(screwX[i], screwY[i], 3, 0x528A);
    canvas.drawCircle(screwX[i], screwY[i], 3, 0x9CF3);
    canvas.drawLine(screwX[i] - 1, screwY[i] - 1,
                    screwX[i] + 1, screwY[i] + 1, 0x1082);
  }

  canvas.fillRoundRect(26, 26, 268, 108, 6, 0x1083);
  canvas.drawRoundRect(26, 26, 268, 108, 6, 0x39E8);
  const int barHeights[5] = {
    4 + (int)(smoothL * 14.0f),
    7 + (int)(energy * 22.0f),
    10 + (int)(energy * 28.0f),
    7 + (int)(energy * 22.0f),
    4 + (int)(smoothR * 14.0f)
  };
  for (int i = 0; i < 5; ++i) {
    const int bx = 152 + i * 4;
    const int bh = barHeights[i];
    canvas.drawFastVLine(bx, 76 - bh / 2, bh, (i == 2) ? 0x07FF : 0x3D7F);
  }

  const float speedRatio = (float)leftTapeR / (float)rightTapeR;
  drawOpenReel(94, 76, 44, 13, leftTapeR, reelAngle);
  drawOpenReel(226, 76, 44, 13, rightTapeR, reelAngle * speedRatio);

  const int rollerLX = 38, rollerLY = 123;
  const int rollerRX = 282, rollerRY = 123;
  canvas.drawLine(94 - leftTapeR + 2, 82, rollerLX - 2, rollerLY, 0x8C51);
  canvas.drawLine(226 + rightTapeR - 2, 82, rollerRX + 2, rollerRY, 0x8C51);
  canvas.drawLine(rollerLX, rollerLY + 4, 134, 136, 0x8C51);
  canvas.drawLine(134, 136, 186, 136, 0xBDF7);
  canvas.drawLine(186, 136, rollerRX, rollerRY + 4, 0x8C51);

  const int tapeOffset = (int)fmodf(reelAngle * 14.0f, 16.0f);
  for (int x = 136 + tapeOffset; x < 184; x += 16)
    canvas.drawPixel(x, 136, 0x07FF);

  canvas.fillCircle(rollerLX, rollerLY, 4, 0x7BEF);
  canvas.drawCircle(rollerLX, rollerLY, 4, 0xDEFB);
  canvas.fillCircle(rollerRX, rollerRY, 4, 0x7BEF);
  canvas.drawCircle(rollerRX, rollerRY, 4, 0xDEFB);

  canvas.fillRoundRect(76, 138, 168, 40, 4, 0x2125);
  canvas.drawRoundRect(76, 138, 168, 40, 4, 0x5B6E);
  canvas.fillRoundRect(136, 152, 48, 24, 3, 0x18E4);
  canvas.drawRoundRect(136, 152, 48, 24, 3, 0x059F);
  canvas.drawFastHLine(144, 164, 8, 0x07FF);
  canvas.drawFastHLine(168, 164, 8, 0x07FF);

  drawAnalogVuMeter(28, 140, 44, 28, smoothL);
  drawAnalogVuMeter(248, 140, 44, 28, smoothR);
  const uint16_t ledCols[4] = {0x07FF, 0x07E0, 0xFD20, 0xF800};
  for (int i = 0; i < 4; ++i) {
    const float thresh = (float)(i + 1) * 0.22f;
    canvas.fillCircle(34 + i * 10, 173, 1, (smoothL >= thresh) ? ledCols[i] : 0x2945);
    canvas.fillCircle(254 + i * 10, 173, 1, (smoothR >= thresh) ? ledCols[i] : 0x2945);
  }
}

static void drawScreensaverCaption() {
  static String cachedCaption;
  static String cachedArtist, cachedTrack, cachedStation, cachedSdTitle;
  static int cachedStationIndex = -1;
  static AppMode cachedMode = (AppMode)-1;
  if (cachedArtist != trackArtist || cachedTrack != trackName || cachedStation != streamStationName ||
      cachedSdTitle != sdPlayTitle || cachedStationIndex != currentStation || cachedMode != activeMode) {
    String rawCaption;
    if (trackArtist.length() > 0 && trackName.length() > 0) rawCaption = trackArtist + " - " + trackName;
    else if (trackName.length() > 0) rawCaption = trackName;
    else if (streamStationName.length() > 0) rawCaption = streamStationName;
    else if (activeMode == MODE_RADIO && currentStation >= 0 && currentStation < (int)stations.size()) rawCaption = stations[currentStation].name;
    else if (activeMode == MODE_YANDEX) rawCaption = "Яндекс Музыка";
    else if (activeMode == MODE_MAILRU) rawCaption = "Облако Mail.ru";
    else rawCaption = (sdPlayTitle.length() > 0 ? sdPlayTitle : "Музыка");
    cachedCaption = sanitizeForTft(rawCaption);
    cachedArtist = trackArtist; cachedTrack = trackName; cachedStation = streamStationName;
    cachedSdTitle = sdPlayTitle; cachedStationIndex = currentStation; cachedMode = activeMode;
  }
  // Красивый сглаженный шрифт (20 px) с прокруткой, если текст шире экрана.
  setRussianFont(20);
  const int textW = canvas.textWidth(cachedCaption);
  const int maxW = 284;
  int offset = 0;
  if (textW > maxW) {
    if (textW - maxW > screensaverMarqueeRange) screensaverMarqueeRange = textW - maxW;
    offset = screensaverMarqueeOffset;
  }
  canvas.setTextDatum(MC_DATUM);
  canvas.setTextColor(TFT_BLACK);
  canvas.drawString(cachedCaption, 161 - offset, 215);
  canvas.setTextColor(TFT_WHITE);
  canvas.drawString(cachedCaption, 160 - offset, 214);
  canvas.setTextDatum(TL_DATUM);
}

#include "src/ui/screensavers.h"
#include "src/ui/screensaver_cover.h"

// Рендер выбранного стиля музыкальной заставки.
bool drawMusicScreensaver(bool allowIncremental) {
  const unsigned long now = millis();
  const float phase = (float)now * 0.00125f;
  const bool vuPlaybackActive = !audioPaused && volume > 0 &&
    vuLastEventMs > 0 && (now - vuLastEventMs < 350UL);
  const float levelL = vuPlaybackActive ? constrain(vuSmoothL, 0.0f, 1.0f) : 0.0f;
  const float levelR = vuPlaybackActive ? constrain(vuSmoothR, 0.0f, 1.0f) : 0.0f;
  uint8_t skin = 0;
  const uint8_t screensaverMode = activeScreensaverMode();
  bool showCoverArt = (screensaverMode == SCREEN_DIM_COVER_ART);
  if (screensaverMode == SCREEN_DIM_RANDOM) {
    if (now - randomScreensaverChangedMs >= 120000UL) {
      uint8_t nextSkin = (uint8_t)(esp_random() % (SKIN_COUNT + 1));
      while (nextSkin == randomScreensaverSkin) {
        nextSkin = (uint8_t)(esp_random() % (SKIN_COUNT + 1));
      }
      randomScreensaverSkin = nextSkin;
      randomScreensaverChangedMs = now;
    }
    if (randomScreensaverSkin == SKIN_COUNT) {
      showCoverArt = true;
    } else {
      skin = randomScreensaverSkin;
    }
  } else {
    skin = screensaverMode;
  }
  String fullTitle;
  if (trackArtist.length() > 0 && trackName.length() > 0) fullTitle = trackArtist + " - " + trackName;
  else if (trackName.length() > 0) fullTitle = trackName;
  else if (streamStationName.length() > 0) fullTitle = streamStationName;
  else if (activeMode == MODE_RADIO && currentStation >= 0 && currentStation < (int)stations.size()) {
    fullTitle = stations[currentStation].name;
  } else if (activeMode == MODE_YANDEX) fullTitle = "Яндекс Музыка";
  else if (activeMode == MODE_MAILRU) fullTitle = "Облако Mail.ru";
  else fullTitle = sdPlayTitle.length() > 0 ? sdPlayTitle : "Музыка";

  String stationName = streamStationName;
  if (stationName.length() == 0 && activeMode == MODE_RADIO &&
      currentStation >= 0 && currentStation < (int)stations.size()) {
    stationName = stations[currentStation].name;
  }
  if (stationName.length() == 0) stationName = "INTERNET RADIO";

  if (screensaverMode == SCREEN_DIM_FLOAT_CLOCK) {
    drawScreensaverFloatClockCover(fullTitle.c_str());
    return false;
  } else if (showCoverArt) {
    drawScreensaverCoverArt(phase, levelL, levelR, fullTitle.c_str(), allowIncremental);
    return allowIncremental;
  } else if (skin < SKIN_COUNT) {
    drawMusicScreensaverSkin(skin, phase, levelL, levelR, fullTitle.c_str(), stationName.c_str());
    return false;
  }
  return false;
}

void serviceMusicScreensaver() {
if (!musicSaverActive) return;
const unsigned long now = millis();
const unsigned long frameIntervalMs = (activeMode == MODE_MP3 && activeLocalUsb) ? 95UL : (tft.isLarge480 ? 105UL : 85UL);
if (now - lastScreensaverFrameMs < frameIntervalMs) return;
lastScreensaverFrameMs = millis();
const bool vuFresh = (vuLastEventMs > 0 && (millis() - vuLastEventMs < 350UL));
const bool spectrumFresh = (screensaverSpectrumLastEventMs > 0 && (millis() - screensaverSpectrumLastEventMs < 350UL));
if (spectrumFresh) {
for (int i = 0; i < 15; ++i) {
if (screensaverSpectrumTarget[i] > screensaverSpectrumSmooth[i])
screensaverSpectrumSmooth[i] += (screensaverSpectrumTarget[i] - screensaverSpectrumSmooth[i]) * 0.62f;
else
screensaverSpectrumSmooth[i] += (screensaverSpectrumTarget[i] - screensaverSpectrumSmooth[i]) * 0.28f;
screensaverSpectrumPeak[i] = max(screensaverSpectrumPeak[i] - 0.012f, screensaverSpectrumSmooth[i]);
}
} else {
for (int i = 0; i < 15; ++i) {
screensaverSpectrumSmooth[i] = max(0.0f, screensaverSpectrumSmooth[i] - 0.035f);
screensaverSpectrumPeak[i] = max(0.0f, screensaverSpectrumPeak[i] - 0.025f);
}
}
if (!audioPaused && volume > 0 && vuFresh) {
vuSmoothL = (vuTargetL > vuSmoothL) ? (vuSmoothL * 0.25f + vuTargetL * 0.75f) : max(vuTargetL, vuSmoothL - 0.08f);
vuSmoothR = (vuTargetR > vuSmoothR) ? (vuSmoothR * 0.25f + vuTargetR * 0.75f) : max(vuTargetR, vuSmoothR - 0.08f);
} else {
vuSmoothL = 0.0f;
vuSmoothR = 0.0f;
vuPeakL = 0.0f;
vuPeakR = 0.0f;
}
// Обновление прокрутки названий треков в скринсейверах (ping-pong).
if (screensaverMarqueeRange > 0 && millis() >= screensaverMarqueePauseUntil) {
  screensaverMarqueeOffset += screensaverMarqueeDir * 2;
  if (screensaverMarqueeOffset >= screensaverMarqueeRange) {
    screensaverMarqueeOffset = screensaverMarqueeRange;
    screensaverMarqueeDir = -1;
    screensaverMarqueePauseUntil = millis() + 1400;
  } else if (screensaverMarqueeOffset <= 0) {
    screensaverMarqueeOffset = 0;
    screensaverMarqueeDir = 1;
    screensaverMarqueePauseUntil = millis() + 1800;
  }
} else if (screensaverMarqueeRange <= 0) {
  // Короткий текст — сброс прокрутки в начало.
  screensaverMarqueeOffset = 0;
  screensaverMarqueeDir = 1;
}
screensaverMarqueeRange = 0;  // drawMusicScreensaver пересчитает заново
if (!drawMusicScreensaver(true)) {
  canvas.pushSprite(0, 0);
}
}

// =========================================================================
// Интернет-ТВ (IPTV: HLS + MPEG-TS + LibAvc H.264, без автостарта)
// =========================================================================
IptvSource iptvSource;
extern "C" void tv_audio_clock(uint32_t consumed, uint32_t pending, uint32_t rate) {
  if (iptvSource.active) iptvSource.updateAudioClock(consumed, pending, rate);
}
static TvTime::FramePacer tvPacer;
static uint32_t tvLastRenderedSeq = 0;
static unsigned long tvOsdUntilMs = 0;
static unsigned long tvVolOsdUntilMs = 0;
static int tvMenuCursor = 0;
static bool tvMenuShowFiles = false;
std::vector<LocalVideoItem> localVideos;
int localVideoIndex = 0;
static String tvAudioUrlPending = "";
static bool tvAudioConnected = false;
static unsigned long tvAudioConnectAtMs = 0;
static unsigned long tvAudioLastConnectMs = 0;
static uint32_t tvAudioPrevRestarts = 0;
static unsigned long tvAudioLastBytesMs = 0;
static uint32_t tvAudioLastFilled = 0;
volatile bool tvAudioForceReconnect = false;

static void scanLocalVideosDir(fs::FS& fs, bool isUsb, const String& dirPath, int depth) {
  if (depth > 2 || localVideos.size() >= 100) return;
  File dir = fs.open(dirPath);
  if (!dir || !dir.isDirectory()) { if (dir) dir.close(); return; }
  File f = dir.openNextFile();
  int guard = 0;
  while (f && localVideos.size() < 100 && ++guard < 250) {
    String rawName = String(f.name());
    String base = rawName;
    int sl = base.lastIndexOf('/');
    if (sl >= 0) base = base.substring(sl + 1);
    String fullPath = rawName.startsWith("/") ? rawName : (dirPath == "/" ? ("/" + base) : (dirPath + "/" + base));
    if (base.length() > 0 && !base.startsWith(".") && !base.startsWith("._") && base != "System Volume Information") {
      if (f.isDirectory()) {
        scanLocalVideosDir(fs, isUsb, fullPath, depth + 1);
      } else {
        String low = base;
        low.toLowerCase();
        if (low.endsWith(".ts")) {
          LocalVideoItem it;
          it.isUsb = isUsb;
          it.path = fullPath;
          it.name = LocalBookSource::stripExt(base);
          it.sizeMb = (uint32_t)((f.size() + 524287UL) / 1048576UL);
          localVideos.push_back(it);
        }
      }
    }
    f.close();
    f = dir.openNextFile();
  }
  dir.close();
}

void scanLocalVideos() {
  localVideos.clear();
  if (!sdMounted) mountAndScanSD();
  if (sdMounted) scanLocalVideosDir(SD, false, "/", 0);
  if (usbMounted) scanLocalVideosDir(USBMSCFS, true, "/", 0);
  std::sort(localVideos.begin(), localVideos.end(), [](const LocalVideoItem& a, const LocalVideoItem& b) {
    if (a.isUsb != b.isUsb) return !a.isUsb;
    return LocalBookSource::naturalLess(a.name, b.name);
  });
  if (localVideoIndex < 0 || localVideoIndex >= (int)localVideos.size()) localVideoIndex = 0;
  Serial.printf("[VIDEO] Found %u .ts files (sd=%d usb=%d)\n",
                (unsigned)localVideos.size(), (int)sdMounted, (int)usbMounted);
}

int tvMenuTotalItems() {
  if (tvMenuShowFiles) return (int)localVideos.size() + 3; // 0:Назад 1:Обновить 2..N+1:файлы N+2:Выход
  return (int)iptvSource.channels.size() + 2;              // 0:Назад 1..N:каналы N+1:Выход
}

static void prepareTvPsram() {
  autoNormResetPending = true;
  if (radioRec.active) radioRec.stop();
  if (uiState == STATE_STANDBY) {
    saveStandbySettings(false);
    scheduleAmpOn(AMP_ON_DELAY_MS);
  }
  cancelCoverArt();
  audio.stopSong();
  audioPaused = false;
  // Освобождаем неиспользуемые в режиме ТВ/Видео буферы PSRAM (~743 КБ), чтобы libfaad SBR + LibAvcS3 не упирались в OOM
  ym.releaseApiBuf();
  mr.releaseApiBuf();
  if (brandLogoBigSprite.getBuffer()) brandLogoBigSprite.deleteSprite();
  if (coverJpgBuf) { free(coverJpgBuf); coverJpgBuf = nullptr; coverJpgLen = 0; }
  Serial.printf("[TV] Pre-start PSRAM=%uK DRAM=%uK\n",
                (unsigned)(ESP.getFreePsram() / 1024), (unsigned)(ESP.getFreeHeap() / 1024));
  musicSaverActive = false;
  isScreenDimmed = false;
  tft.setBrightness(activeBrightness);
}

void enterTvMode(int chIdx) {
  prepareTvPsram();
  if (iptvSource.channels.empty()) iptvSource.loadChannels();
  int cnt = (int)iptvSource.channels.size();
  int target = (chIdx >= 0) ? chIdx : iptvSource.currentIndex;
  if (cnt > 0) {
    target = ((target % cnt) + cnt) % cnt;
  } else {
    target = 0;
  }

  tvMenuShowFiles = false;
  uiState = STATE_TV;
  tvLastRenderedSeq = 0;
  tvPacer = {};
  tvOsdUntilMs = millis() + 4500UL;
  drawTvScreen();

  String tvAudioUrl;
  if (iptvSource.startChannel(target, tvAudioUrl)) {
    tvAudioUrlPending = tvAudioUrl;
    tvAudioConnected = false;
    tvAudioForceReconnect = false;
    tvAudioConnectAtMs = millis() + 250UL;
    scheduleAmpOn(AMP_ON_DELAY_MS);
  }
  tvOsdUntilMs = millis() + 4500UL;
  needFullRedraw = true;
}

void enterLocalVideoMode(int fileIdx) {
  if (localVideos.empty()) scanLocalVideos();
  if (localVideos.empty()) {
    showToast("Нет .ts файлов на SD/USB", false);
    tvMenuShowFiles = true;
    tvMenuCursor = 1;
    uiState = STATE_TV_MENU;
    needFullRedraw = true;
    return;
  }
  prepareTvPsram();
  int cnt = (int)localVideos.size();
  localVideoIndex = ((fileIdx % cnt) + cnt) % cnt;
  const LocalVideoItem& item = localVideos[localVideoIndex];

  tvMenuShowFiles = true;
  uiState = STATE_TV;
  tvLastRenderedSeq = 0;
  tvPacer = {};
  tvOsdUntilMs = millis() + 4500UL;
  drawTvScreen();

  String tvAudioUrl;
  if (iptvSource.startLocalFile(item.isUsb, item.path, item.name, tvAudioUrl)) {
    tvAudioUrlPending = tvAudioUrl;
    tvAudioConnected = false;
    tvAudioForceReconnect = false;
    tvAudioConnectAtMs = millis() + 180UL;
    scheduleAmpOn(AMP_ON_DELAY_MS);
  }
  tvOsdUntilMs = millis() + 4500UL;
  needFullRedraw = true;
}

void tvStepItem(int dir) {
  if (iptvSource.localFileMode) {
    if (!localVideos.empty()) enterLocalVideoMode(localVideoIndex + dir);
  } else {
    enterTvMode(iptvSource.currentIndex + dir);
  }
}

void exitTvMode(bool resumePrev) {
  autoNormResetPending = true;
  tvAudioUrlPending = "";
  tvAudioConnected = false;
  tvAudioForceReconnect = false;
  audio.stopSong();
  iptvSource.stop();
  // Восстанавливаем освобождённые PSRAM-буферы обложек и заставки
  if (!coverJpgBuf) coverJpgBuf = (uint8_t*)ps_malloc(COVER_MAX_BYTES);
  if (!tft.isHeadless && !brandLogoBigSprite.getBuffer()) {
    brandLogoBigSprite.setPsram(true);
    brandLogoBigSprite.setColorDepth(16);
    if (brandLogoBigSprite.createSprite(232, 232) != nullptr) {
      brandLogoBigSprite.fillScreen(TFT_BLACK);
      brandLogoBigSprite.drawJpg(kBrandLogoJpg, kBrandLogoJpgLen, 0, 0);
    }
  }
  if (resumePrev) switchMode(activeMode);
}

void serviceTvAudio() {
  if (iptvSource.cleanupPending && !iptvSource.workers.load()) iptvSource.stop();
  if ((uiState != STATE_TV && uiState != STATE_TV_MENU) || !iptvSource.active) return;
  if (iptvSource.localFileMode && iptvSource.localFinished) {
    if (localVideos.size() > 1) {
      enterLocalVideoMode(localVideoIndex + 1);
    } else {
      iptvSource.stop();
      audio.stopSong();
      tvMenuShowFiles = true;
      tvMenuCursor = 2;
      uiState = STATE_TV_MENU;
      needFullRedraw = true;
    }
    return;
  }
  const unsigned long now = millis();
  if (audioPaused) { tvAudioForceReconnect = false; return; }

  if (!tvAudioConnected) {
    if (!iptvSource.audioSrvReady) {
      if (now - tvAudioConnectAtMs > 3000UL) tvAudioConnectAtMs = now - 200UL;
      return;
    }
    if ((long)(now - tvAudioConnectAtMs) < 0) return;
    if ((long)(now - tvAudioLastConnectMs) < 1500UL) return;
    tvAudioLastConnectMs = now;
    audio.stopSong();
    tvAudioConnected = true;
    tvAudioPrevRestarts = iptvSource.audioSrvRestarts;
    tvAudioLastBytesMs = now;
    tvAudioLastFilled = audio.inBufferFilled();
    Serial.printf("[TV] audio -> %s (srv ready, restarts=%lu)\n",
                  tvAudioUrlPending.c_str(), (unsigned long)iptvSource.audioSrvRestarts);
    audio.connecttohost(tvAudioUrlPending.c_str());
    return;
  }

  if (iptvSource.audioSrvRestarts != tvAudioPrevRestarts) {
    tvAudioPrevRestarts = iptvSource.audioSrvRestarts;
    if ((long)(now - tvAudioLastConnectMs) >= 1500UL) {
      tvAudioLastConnectMs = now;
      audio.stopSong();
      audio.connecttohost(tvAudioUrlPending.c_str());
      tvAudioLastBytesMs = now;
      tvAudioLastFilled = audio.inBufferFilled();
      Serial.println("[TV] audio reconnect (bridge restarted)");
    }
    return;
  }

  if (tvAudioForceReconnect) {
    tvAudioForceReconnect = false;
    if ((long)(now - tvAudioLastConnectMs) >= 800UL) {
      tvAudioLastConnectMs = now;
      tvAudioLastBytesMs = now;
      audio.stopSong();
      audio.connecttohost(tvAudioUrlPending.c_str());
      tvAudioLastFilled = audio.inBufferFilled();
      Serial.println("[TV] audio reconnect (eof)");
    }
    return;
  }

  uint32_t filled = audio.inBufferFilled();
  if (filled != tvAudioLastFilled) {
    tvAudioLastFilled = filled;
    tvAudioLastBytesMs = now;
  } else if (!audioPaused && (now - tvAudioLastBytesMs) > 10000UL &&
             (long)(now - tvAudioLastConnectMs) >= 8000UL) {
    tvAudioLastConnectMs = now;
    tvAudioLastBytesMs = now;
    audio.stopSong();
    audio.connecttohost(tvAudioUrlPending.c_str());
    Serial.printf("[TV] audio stall -> reconnect (buf=%u, running=%d)\n",
                  (unsigned)filled, (int)audio.isRunning());
  }
}

void drawTvOsd(bool toCanvas, bool volOnly) {
  int vPct = constrain((volume * 100 + 10) / 21, 0, 100);
  auto drawInto = [&](LovyanGFX& g) {
    g.fillRect(0, 210, 320, 30, 0x0842);
    g.drawFastHLine(0, 210, 320, 0x3F9F);
    if (volOnly) {
      setSkinFont(g, 14);
      g.setTextDatum(ML_DATUM);
      g.setTextColor(0xAD55);
      g.drawString("Громкость", 14, 225);
      int barW = constrain((volume * 136) / 21, 0, 136);
      g.fillRoundRect(104, 221, 136, 8, 4, 0x2149);
      if (barW > 0) g.fillRoundRect(104, 221, barW, 8, 4, 0x3F9F);
      setSkinFont(g, 16);
      g.setTextDatum(MR_DATUM);
      g.setTextColor(0xFFFF);
      g.drawString(String(vPct) + "%", 306, 225);
    } else {
      String left;
      if (iptvSource.localFileMode) {
        String tag = iptvSource.localIsUsb ? "USB " : "SD ";
        int pct = (iptvSource.localFileSize > 0) ? (int)min(100UL, (unsigned long)((uint64_t)iptvSource.localBytesRead * 100ULL / iptvSource.localFileSize)) : 0;
        left = tag + String(localVideoIndex + 1) + "/" + String((int)localVideos.size()) + "  " + iptvSource.currentName() + " (" + String(pct) + "%)";
      } else {
        left = String(iptvSource.currentIndex + 1) + "/" + String((int)iptvSource.channels.size()) + "  " + iptvSource.currentName();
      }
      String right = (iptvSource.videoW > 0 ? (String((int)iptvSource.currentFps) + " fps · ") : "") + String(vPct) + "%";
      setSkinFont(g, 14);
      g.setTextDatum(ML_DATUM);
      g.setTextColor(0xFFFF);
      g.drawString(PodcastSkin::trimToWidth(canvas, left, 226), 10, 225);
      setSkinFont(g, 12);
      g.setTextDatum(MR_DATUM);
      g.setTextColor(0x7FE0);
      g.drawString(right, 310, 225);
    }
    g.setTextDatum(TL_DATUM);
  };
  if (toCanvas) {
    drawInto(canvas);
    return;
  }
  tft.startWrite();
  drawInto(tft);
  tft.endWrite();
}

void drawTvScreen() {
  if (tft.isHeadless) return;
  static uint32_t shown = 0, windowStart = 0, synced = 0;
  static uint32_t lastPush = 0, minGap = UINT32_MAX, maxGap = 0, onTime = 0;
  static uint32_t prevPts = 0, steps = 0, regular = 0, jumps = 0;
  static int32_t maxStep = 0;
  static bool havePts = false;
  static int32_t sumLag = 0, minLag = INT32_MAX, maxLag = INT32_MIN;
  if (!tvLastRenderedSeq) {
    shown = synced = onTime = maxGap = 0;
    havePts = false;
    steps = regular = jumps = maxStep = 0;
    minGap = UINT32_MAX;
    windowStart = millis();
    sumLag = 0; minLag = INT32_MAX; maxLag = INT32_MIN;
  }
  const unsigned long nowOsd = millis();
  const bool fullOsdNow = ((long)(nowOsd - tvOsdUntilMs) < 0);
  const bool volOsdNow  = !fullOsdNow && ((long)(nowOsd - tvVolOsdUntilMs) < 0);
  const bool osdNow     = fullOsdNow || volOsdNow;
  static bool tvPrevOsdActive = false;
  static int  tvLastOsdKey = -1;
  if (!tvLastRenderedSeq) tvLastOsdKey = -1;
  bool hasFrame = false;
  if (iptvSource.frontBuf && iptvSource.frameSeq > 0 && iptvSource.bufMutex) {
    const bool osdJustEnded = (tvPrevOsdActive && !osdNow);
    const bool fullClear = (tvLastRenderedSeq == 0 || osdJustEnded);
    tvPrevOsdActive = osdNow;
    if (xSemaphoreTake(iptvSource.bufMutex, pdMS_TO_TICKS(40)) == pdTRUE) {
      const uint32_t pushStart = millis();
      if (!iptvSource.localFileMode && tvLastRenderedSeq != iptvSource.frameSeq && tvPacer.waitMs(pushStart)) {
        xSemaphoreGive(iptvSource.bufMutex);
        return;
      }
      int yOff = fullClear ? 0 : (int)iptvSource.videoOffY;
      int dstH = fullClear ? 240 : (int)iptvSource.videoDstH;
      // Не затираем нижнюю полосу OSD (y=210..239) видеокадром -> нулевое мерцание!
      if (osdNow && !tft.isLarge480 && yOff + dstH > 210) {
        dstH = max(0, 210 - yOff);
      }
      if (canvas.pushFrameDirect(iptvSource.frontBuf, yOff, dstH)) {
        hasFrame = true;
      } else if (tft.isLarge480) {
        // На 480x320 рисуем кадр + OSD в canvas 320x240 и масштабируем целиком в 480x320
        memcpy(canvas.getBuffer(), iptvSource.frontBuf, 320 * 240 * 2);
        if (osdNow) drawTvOsd(true, volOsdNow);
        canvas.pushSprite(0, 0);
        hasFrame = true;
      }
      if (hasFrame && tvLastRenderedSeq != iptvSource.frameSeq) {
        if (tvPacer.started) {
          const uint32_t gap = pushStart - lastPush;
          minGap = min(minGap, gap);
          maxGap = max(maxGap, gap);
          if (gap <= 180) ++onTime;
        }
        ++shown;
        lastPush = pushStart;
        tvPacer.presented(pushStart);
        tvLastRenderedSeq = iptvSource.frameSeq;
        iptvSource.displayedSeq.store(tvLastRenderedSeq);
        if (havePts && iptvSource.frontTimed) {
          const int32_t step = TvTime::deltaMs(iptvSource.frontPts, prevPts);
          ++steps;
          if (step >= 120 && step <= 160) ++regular;
          if (step > 200 || step <= 0) ++jumps;
          maxStep = max(maxStep, step);
        }
        havePts = iptvSource.frontTimed;
        prevPts = iptvSource.frontPts;
        uint32_t played;
        if (iptvSource.frontTimed && iptvSource.audioPosition(played)) {
          int32_t lag = TvTime::deltaMs(played, iptvSource.frontPts);
          sumLag += lag;
          minLag = min(minLag, lag);
          maxLag = max(maxLag, lag);
          ++synced;
        }
      }
      xSemaphoreGive(iptvSource.bufMutex);
      const uint32_t now = millis();
      if (now - windowStart >= 6000UL) {
        if (!iptvSource.localFileMode && synced && synced * 4 >= shown * 3 && minLag > -600 && maxLag < 600) {
          iptvSource.advanceMs.store(TvTime::adjustAdvance(iptvSource.advanceMs.load(),
              sumLag / (int32_t)synced, now - windowStart, shown));
        }
        shown = synced = onTime = maxGap = 0;
        steps = regular = jumps = maxStep = 0;
        minGap = UINT32_MAX;
        windowStart = now;
        sumLag = 0; minLag = INT32_MAX; maxLag = INT32_MIN;
      }
    }
  }
  if (hasFrame) {
    if (osdNow && !tft.isLarge480) {
      int fpsVal = volOsdNow ? 0 : (int)iptvSource.currentFps;
      int pctVal = (!volOsdNow && iptvSource.localFileMode && iptvSource.localFileSize > 0)
                   ? (int)((uint64_t)iptvSource.localBytesRead * 100ULL / iptvSource.localFileSize) : 0;
      int key = (volOsdNow ? 1 : 2) * 1000000 + volume * 10000 + fpsVal * 100 + (pctVal % 100) + iptvSource.currentIndex * 7 + localVideoIndex * 13;
      if (key != tvLastOsdKey) {
        tvLastOsdKey = key;
        drawTvOsd(false, volOsdNow);
      }
    } else {
      tvLastOsdKey = -1;
    }
    return;
  }
  canvas.fillScreen(0x0000);
  setSkinFont(canvas, 18);
  canvas.setTextDatum(MC_DATUM);
  canvas.setTextColor(0x3F9F);
  canvas.drawString(iptvSource.currentName(), 160, 92);
  setSkinFont(canvas, 14);
  canvas.setTextColor(0xAD55);
  canvas.drawString(iptvSource.statusText.length() ? iptvSource.statusText : "Подключение к ТВ...", 160, 128);
  setSkinFont(canvas, 12);
  canvas.setTextColor(0x6B6D);
  canvas.drawString("OK: список каналов  •  Долго OK: выход", 160, 162);
  drawTvOsd(true);
  canvas.pushSprite(0, 0);
}

void drawTvMenuScreen() {
  if (tft.isHeadless) return;
  canvas.fillScreen(0x0842);
  canvas.fillRect(0, 0, 320, 28, 0x10A5);
  canvas.drawFastHLine(0, 28, 320, 0x3F9F);
  canvas.fillRect(8, 7, 4, 14, 0x3F9F);
  canvas.setTextDatum(ML_DATUM);
  setSkinFont(canvas, 16);
  canvas.setTextColor(0xF7BE);
  canvas.drawString(tvMenuShowFiles ? "Видео с SD / USB (.ts)" : "ТВ каналы (IPTV)", 18, 14);
  drawMiniWiFi(254, 7, false);
  const int total = tvMenuTotalItems();
  if (tvMenuCursor < 0) tvMenuCursor = 0;
  if (tvMenuCursor >= total) tvMenuCursor = total - 1;
  canvas.setTextDatum(MR_DATUM);
  canvas.setFont(&fonts::DejaVu12);
  canvas.setTextColor(0x9DFB);
  canvas.drawString(String(tvMenuCursor + 1) + "/" + String(total), 312, 14);
  canvas.setTextDatum(TL_DATUM);

  const int rowH = 28;
  const int maxVis = 7;
  int startIdx = max(0, min(tvMenuCursor - maxVis / 2, max(0, total - maxVis)));
  for (int v = 0; v < maxVis && (startIdx + v) < total; ++v) {
    int idx = startIdx + v;
    int y = 32 + v * rowH;
    bool sel = (idx == tvMenuCursor);
    uint16_t bg = sel ? 0x2230 : ((v & 1) ? 0x0883 : 0x0842);
    canvas.fillRoundRect(6, y, 308, rowH - 2, 6, bg);
    if (sel) canvas.drawRoundRect(6, y, 308, rowH - 2, 6, 0x3F9F);
    setSkinFont(canvas, 14);
    canvas.setTextDatum(ML_DATUM);
    if (idx == 0) {
      canvas.setTextColor(sel ? TFT_WHITE : 0x7FE0);
      canvas.drawString("← Вернуться к просмотру", 14, y + rowH / 2 - 1);
    } else if (idx == total - 1) {
      canvas.setTextColor(sel ? 0xFBE0 : 0xF9A6);
      canvas.drawString(tvMenuShowFiles ? "✕ Выйти из Видео" : "✕ Выйти из ТВ", 14, y + rowH / 2 - 1);
    } else if (!tvMenuShowFiles) {
      int ch = idx - 1;
      bool isPlaying = (!iptvSource.localFileMode && ch == iptvSource.currentIndex && iptvSource.active);
      canvas.setTextColor(isPlaying ? 0x7FE0 : (sel ? TFT_WHITE : 0xD6BA));
      String label = (isPlaying ? "▶ " : (String(ch + 1) + ". ")) + iptvSource.channels[ch].name;
      canvas.drawString(PodcastSkin::trimToWidth(canvas, label, 290), 14, y + rowH / 2 - 1);
    } else {
      if (idx == 1) {
        canvas.setTextColor(sel ? TFT_WHITE : 0xFFE0);
        canvas.drawString("Обновить список SD / USB", 14, y + rowH / 2 - 1);
      } else {
        int fi = idx - 2;
        bool isPlaying = (iptvSource.localFileMode && fi == localVideoIndex && iptvSource.active);
        canvas.setTextColor(isPlaying ? 0x7FE0 : (sel ? TFT_WHITE : 0xD6BA));
        String tag = localVideos[fi].isUsb ? "[USB] " : "[SD] ";
        String label = (isPlaying ? "▶ " : tag) + localVideos[fi].name;
        if (localVideos[fi].sizeMb > 0) label += " (" + String((unsigned long)localVideos[fi].sizeMb) + "М)";
        canvas.drawString(PodcastSkin::trimToWidth(canvas, label, 290), 14, y + rowH / 2 - 1);
      }
    }
  }
  canvas.setTextDatum(TL_DATUM);
  canvas.pushSprite(0, 0);
}

// --- Полная перерисовка экрана ---
void renderFullScreen() {
if (tft.isHeadless) { needFullRedraw = false; return; }
if (ghOtaRunning) {
  canvas.fillScreen(0x0842);
  setSkinFont(canvas, 16);
  canvas.setTextDatum(MC_DATUM);
  canvas.setTextColor(0xFE60);
  canvas.drawString("Обновление по Wi-Fi", 160, 74);
  setSkinFont(canvas, 14);
  canvas.setTextColor(0xF7BE);
  canvas.drawString(ghCheckMsg.length() ? ghCheckMsg : ("Версия " + ghLatestVer), 160, 108);
  canvas.drawRoundRect(30, 134, 260, 18, 6, 0x3F9F);
  int fw = (int)((256UL * (unsigned long)constrain((int)ghOtaPct, 0, 100)) / 100UL);
  if (fw > 0) canvas.fillRoundRect(32, 136, fw, 14, 5, 0x67F0);
  setSkinFont(canvas, 12);
  canvas.setTextColor(0x7BEF);
  canvas.drawString("Не выключайте питание!", 160, 174);
  canvas.pushSprite(0, 0);
  return;
}
if (musicSaverActive) { invalidateScreensaverCover(); drawMusicScreensaver(false); drawRecBadgeOverlay(); canvas.pushSprite(0,0); return; }
if (uiState == STATE_SOURCE_MENU) { drawSourceMenuScreen(); canvas.pushSprite(0,0); return; }
if (uiState == STATE_SETTINGS) { drawSettingsScreen(); canvas.pushSprite(0,0); return; }
if (uiState == STATE_EQUALIZER) { drawEqualizerScreen(); canvas.pushSprite(0,0); return; }
if (uiState == STATE_WIFI_AP) { drawWifiApSettingsScreen(); canvas.pushSprite(0,0); return; }
if (uiState == STATE_AUTO_OFF) { drawAutoOffScreen(); canvas.pushSprite(0,0); return; }
if (uiState == STATE_SCREEN_DIM) { drawScreenDimScreen(); canvas.pushSprite(0,0); return; }
if (uiState == STATE_STARTUP_MODE) { drawStartupModeScreen(); canvas.pushSprite(0,0); return; }
if (uiState == STATE_SOURCE_TOGGLE) { drawSourceToggleScreen(); canvas.pushSprite(0,0); return; }
#if ENABLE_IR_REMOTE
if (uiState == STATE_IR_LEARN) { drawIrLearnScreen(); canvas.pushSprite(0,0); return; }
#endif
if (uiState == STATE_ALARM) { drawAlarmScreen(); canvas.pushSprite(0,0); return; }
struct tm timeinfo;
bool hasTime = getFastLocalTime(&timeinfo);
char dateFull[16] = "--.--.----";
char hmBuf[10]    = "--:--";
if (hasTime) {
strftime(dateFull, sizeof(dateFull), "%d.%m.%Y", &timeinfo);
strftime(hmBuf,    sizeof(hmBuf),    "%H:%M",    &timeinfo);
}
bool wifiOk = (WiFi.status() == WL_CONNECTED);
// 1. ЖДУЩИЙ РЕЖИМ
if (uiState == STATE_STAROE) {
  drawConfiguredPlayerSkin(hmBuf);
  return;
}
if (uiState == STATE_STAROE_SHELF) {
  drawStaroeShelfScreen();
  return;
}
if (uiState == STATE_TORRENT) {
  drawConfiguredPlayerSkin(hmBuf);
  return;
}
if (uiState == STATE_TORRENT_LIST) {
  drawTorrentTrackListScreen();
  return;
}
if (uiState == STATE_MDS) {
  drawConfiguredPlayerSkin(hmBuf);
  return;
}
if (uiState == STATE_MDS_MENU) {
  drawMdsMenuScreen();
  return;
}
if (uiState == STATE_MDS_ACTION) {
  drawMdsActionScreen();
  return;
}
if (uiState == STATE_TV) {
  drawTvScreen();
  return;
}
if (uiState == STATE_TV_MENU) {
  drawTvMenuScreen();
  return;
}
if (uiState == STATE_STANDBY) {
drawThemeBg(THEME_RADIO);
drawMiniWiFi(288, 10, true);
String nextAl = formatNextAlarmShort();
if (nextAl.length() > 0) {
  canvas.setTextDatum(TL_DATUM);
  setRussianFont(12);
  canvas.setTextColor(alarmSnoozeUntilMs > 0 ? 0x67F0 : 0xFCA4);
  canvas.drawString(nextAl, 10, 10);
}
canvas.setTextDatum(MC_DATUM);
canvas.setFont(&fonts::DejaVu56);
canvas.setTextColor(0x9DFB);
canvas.drawString(hmBuf, 160, 86);
canvas.setFont(&fonts::DejaVu24);
canvas.setTextColor(0x5B51);
canvas.drawString(dateFull, 160, 142);
uint16_t sbTempCol = tempColor();
String cityLbl = sanitizeForTft(weatherCity) + ": ";
setRussianFont(16);
int lblW  = canvas.textWidth(cityLbl);
int tmpW  = measureTempGraphicWidth();
int totW  = 18 + 5 + lblW + tmpW;
int x0    = max(8, 160 - totW / 2);
drawWeatherIcon(x0, 174, weatherCode);
canvas.setTextDatum(ML_DATUM);
canvas.setTextColor(sbTempCol);
canvas.drawString(cityLbl, x0 + 23, 180);
drawTempGraphic(x0 + 23 + lblW, 180, sbTempCol);
String wxExtra;
if (weatherValid) {
  if (weatherPressureMm > 0) wxExtra += String(weatherPressureMm) + " мм";
  if (weatherHumidity >= 0) { if (wxExtra.length()) wxExtra += " · "; wxExtra += String(weatherHumidity) + "%"; }
  if (weatherWindMs >= 0.0f) { if (wxExtra.length()) wxExtra += " · "; wxExtra += String((int)roundf(weatherWindMs)) + " м/с"; }
}
if (wxExtra.length() > 0) {
  setSkinFont(canvas, 12);
  canvas.setTextDatum(MC_DATUM);
  canvas.setTextColor(0x6B7D);
  canvas.drawString(wxExtra, 160, 202);
}
canvas.setTextDatum(MC_DATUM);
canvas.setFont(&fonts::DejaVu12);
canvas.setTextColor(wifiOk ? 0x4A8E : TFT_RED);
canvas.drawString(wifiOk ? WiFi.localIP().toString() : "OFFLINE", 160, 224);
canvas.pushSprite(0, 0);
return;
}
// 2. МЕНЮ ВЫБОРА РАДИОСТАНЦИИ (+ КОНТЕКСТНОЕ МЕНЮ ПО ДОЛГОМУ ВВОДУ)
if (uiState == STATE_RADIO_MENU || uiState == STATE_RADIO_ACTION) {
drawThemeBg(THEME_RADIO);
drawTopBar(dateFull, hmBuf, THEME_RADIO);
std::vector<int> vis = getFilteredRadioIndices();
if (vis.empty() && radioGenreFilter.length() > 0) {
  radioGenreFilter = "";
  vis = getFilteredRadioIndices();
}
canvas.setTextDatum(TL_DATUM);
setRussianFont(16);
canvas.setTextColor(COL_CREAM);
String stHdr = vis.empty()
? "Список станций (пусто)"
: ("[" + radioGenreFilterLabel() + "] " + String(menuCursor + 1) + "/" + String(vis.size()));
canvas.drawString(stHdr, 10, 34);
canvas.setFont(&fonts::DejaVu12);
canvas.setTextDatum(MR_DATUM);
canvas.setTextColor(0x7BEF);
canvas.drawString("HOLD OK: MENU", 310, 42);
canvas.setTextDatum(TL_DATUM);
setRussianFont(16);
canvas.drawFastHLine(8, 56, 304, COL_DIVIDER);
int visibleRows = 5;
if (!vis.empty()) {
menuCursor = constrain(menuCursor, 0, (int)vis.size() - 1);
int startIdx = max(0, min(menuCursor - visibleRows / 2, (int)vis.size() - visibleRows));
for (int i = 0; i < visibleRows && (startIdx + i) < (int)vis.size(); i++) {
int vIdx = startIdx + i;
int idx = vis[vIdx];
int y = 64 + i * 33;
bool sel = (vIdx == menuCursor);
bool fav = stations[idx].favorite;
bool cur = (idx == currentStation);
if (sel) {
canvas.fillRoundRect(8, y - 2, 300, 28, 6, 0x2C77);
canvas.drawRoundRect(8, y - 2, 300, 28, 6, 0x67F0);
}
canvas.setClipRect(10, y, 294, 26);
int textX = 14;
if (cur) {
canvas.fillTriangle(14, y + 7, 14, y + 17, 21, y + 12, sel ? TFT_WHITE : 0x67F0);
textX = 25;
}
if (fav) {
drawMiniStarIcon(textX, y + 6, sel ? 0xFFE0 : 0xFE60);
textX += 15;
}
canvas.setTextColor(sel ? TFT_WHITE : (fav ? 0xFE60 : COL_ICE));
String rowLbl = sanitizeForTft(stations[idx].name);
if (stations[idx].genre.length() > 0 && radioGenreFilter.length() == 0) {
  rowLbl += " [" + sanitizeForTft(stations[idx].genre) + "]";
}
canvas.drawString(rowLbl, textX, y + 4);
canvas.clearClipRect();
}
// Полоса прокрутки справа (удобно при быстром скролле 91+ станций)
if ((int)vis.size() > visibleRows) {
int sbX = 313, sbY = 62, sbH = 166;
canvas.fillRect(sbX, sbY, 3, sbH, COL_VU_OFF);
int thumbH = max(14, (sbH * visibleRows) / (int)vis.size());
int thumbY = sbY + ((sbH - thumbH) * menuCursor) / max(1, (int)vis.size() - 1);
canvas.fillRect(sbX, thumbY, 3, thumbH, 0x67F0);
}
}
// Всплывающее меню действий со станцией
if (uiState == STATE_RADIO_ACTION && !stations.empty()) {
radioActionTarget = constrain(radioActionTarget, 0, (int)stations.size() - 1);
bool isFav = stations[radioActionTarget].favorite;
const int px = 20, py = 26, pw = 280, ph = 204;
canvas.fillRoundRect(px + 3, py + 3, pw, ph, 8, 0x0000);
canvas.fillRoundRect(px, py, pw, ph, 8, 0x0948);
canvas.drawRoundRect(px, py, pw, ph, 8, 0x67F0);
canvas.drawRoundRect(px + 1, py + 1, pw - 2, ph - 2, 7, 0x2C77);
// Заголовок — название выбранной станции
canvas.setClipRect(px + 10, py + 6, pw - 20, 24);
int titleX = px + 12;
if (isFav) {
drawMiniStarIcon(titleX, py + 10, 0xFE60);
titleX += 15;
}
canvas.setTextColor(COL_CREAM);
canvas.drawString(sanitizeForTft(stations[radioActionTarget].name), titleX, py + 8);
canvas.clearClipRect();
canvas.drawFastHLine(px + 8, py + 32, pw - 16, COL_DIVIDER);
String genreItem = "Жанр: " + radioGenreFilterLabel();
String actionLabels[5] = {
"В избранное (вверх)",
"Удалить из избранного",
"Удалить из памяти",
genreItem,
"Отмена"
};
for (int i = 0; i < 5; i++) {
int ry = py + 38 + i * 32;
bool sel = (i == radioActionCursor);
if (sel) {
uint16_t fillC = (i == 2) ? 0x6000 : 0x2C77;
uint16_t brdC  = (i == 2) ? 0xFA65 : 0x67F0;
canvas.fillRoundRect(px + 10, ry - 2, pw - 20, 26, 6, fillC);
canvas.drawRoundRect(px + 10, ry - 2, pw - 20, 26, 6, brdC);
}
uint16_t txtCol;
if (sel) {
txtCol = TFT_WHITE;
} else if (i == 0) {
txtCol = 0xFE60;
} else if (i == 1) {
txtCol = isFav ? MR_CYAN : 0x528A;
} else if (i == 2) {
txtCol = 0xFA65;
} else if (i == 3) {
txtCol = 0x7E9F;
} else {
txtCol = COL_ICE;
}
canvas.setTextColor(txtCol);
canvas.drawString(actionLabels[i], px + 20, ry + 3);
}
}
canvas.pushSprite(0, 0);
return;
}
// 3. МЕНЮ ИСТОЧНИКОВ ЯНДЕКС МУЗЫКИ (+ ОЧЕРЕДЬ ТРЕКОВ / ИЗБРАННОЕ / КОНТЕКСТНОЕ МЕНЮ)
if (uiState == STATE_YANDEX_MENU) {
drawThemeBg(THEME_YANDEX);
drawTopBar(dateFull, hmBuf, THEME_YANDEX);
std::vector<YmSource> srcCopy;
int curSrcCopy = 0;
int qCnt = 0;
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
srcCopy = ym.sources;
curSrcCopy = ymSourceIdx;
qCnt = (int)ym.queue.size();
if (netMutex) xSemaphoreGive(netMutex);
int hasQueueRow = (qCnt > 0) ? 1 : 0;
int totalRows = hasQueueRow + (int)srcCopy.size();
if (totalRows > 0) menuCursor = constrain(menuCursor, 0, totalRows - 1);
canvas.setTextDatum(TL_DATUM);
setRussianFont(16);
canvas.setTextColor(YM_YELLOW);
canvas.drawString("Яндекс (" + String(totalRows > 0 ? menuCursor + 1 : 0) + "/" + String(totalRows) + ")", 10, 34);
canvas.drawFastHLine(8, 56, 304, YM_DIVIDER);
int visibleRows = 5;
int startIdx = max(0, min(menuCursor - visibleRows / 2, totalRows - visibleRows));
for (int i = 0; i < visibleRows && (startIdx + i) < totalRows; i++) {
int idx = startIdx + i;
int y = 64 + i * 33;
bool sel = (idx == menuCursor);
if (sel) {
canvas.fillRoundRect(8, y - 2, 304, 28, 6, 0x39C7);
canvas.drawRoundRect(8, y - 2, 304, 28, 6, YM_YELLOW);
}
canvas.setClipRect(10, y, 294, 26);
if (hasQueueRow && idx == 0) {
drawMiniFolderIcon(14, y + 6, sel ? TFT_WHITE : MR_CYAN);
canvas.setTextColor(sel ? TFT_WHITE : MR_CYAN);
canvas.drawString("Очередь треков (" + String(qCnt) + ")", 33, y + 4);
} else {
int sIdx = idx - hasQueueRow;
bool isFavSrc = (srcCopy[sIdx].type == YM_SRC_FAVS);
bool isCur = (sIdx == curSrcCopy);
int textX = 14;
if (isCur) {
canvas.fillTriangle(14, y + 7, 14, y + 17, 21, y + 12, sel ? YM_YELLOW : TFT_WHITE);
textX = 25;
}
if (isFavSrc) {
drawMiniStarIcon(textX, y + 6, sel ? 0xFFE0 : YM_YELLOW);
textX += 15;
}
canvas.setTextColor(sel ? YM_YELLOW : (isFavSrc ? 0xFE60 : TFT_WHITE));
String label = sanitizeForTft(srcCopy[sIdx].title);
if (srcCopy[sIdx].trackCount > 0 || isFavSrc) {
label += " (" + String(srcCopy[sIdx].trackCount) + ")";
}
canvas.drawString(label, textX, y + 4);
}
canvas.clearClipRect();
}
canvas.pushSprite(0, 0);
return;
}
// 3б. СПИСОК ТРЕКОВ ЯНДЕКС МУЗЫКИ (Очередь или Избранное) + КОНТЕКСТНОЕ МЕНЮ
if (uiState == STATE_YANDEX_TRACKS || uiState == STATE_YANDEX_ACTION) {
drawThemeBg(THEME_YANDEX);
drawTopBar(dateFull, hmBuf, THEME_YANDEX);
std::vector<YmTrack> trCopy;
int curTrIdx = -1;
bool viewingCurFavQueue = false;
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
trCopy = ymTracksViewingFavs ? ymFavs : ym.queue;
curTrIdx = ymTrackIdx;
viewingCurFavQueue = (ymSourceIdx >= 0 && ymSourceIdx < (int)ym.sources.size() && ym.sources[ymSourceIdx].type == YM_SRC_FAVS);
if (netMutex) xSemaphoreGive(netMutex);
int hasShuf = (ymTracksViewingFavs && !trCopy.empty()) ? 1 : 0;
int totalItems = 1 + hasShuf + (int)trCopy.size();
menuCursor = constrain(menuCursor, 0, max(0, totalItems - 1));
canvas.setTextDatum(TL_DATUM);
setRussianFont(16);
canvas.setTextColor(YM_YELLOW);
String hdr = (ymTracksViewingFavs ? "Избранное (" : "Очередь (") + String(menuCursor + 1) + "/" + String(totalItems) + ")";
canvas.drawString(hdr, 10, 34);
canvas.setFont(&fonts::DejaVu12);
canvas.setTextDatum(MR_DATUM);
canvas.setTextColor(0x94B2);
canvas.drawString("HOLD OK: MENU", 310, 42);
canvas.setTextDatum(TL_DATUM);
setRussianFont(16);
canvas.drawFastHLine(8, 56, 304, YM_DIVIDER);
int visibleRows = 5;
int startIdx = max(0, min(menuCursor - visibleRows / 2, totalItems - visibleRows));
canvas.setClipRect(8, 60, 300, 174);
for (int i = 0; i < visibleRows && (startIdx + i) < totalItems; i++) {
int idx = startIdx + i;
int y = 64 + i * 33;
bool sel = (idx == menuCursor);
if (sel) {
canvas.fillRoundRect(8, y - 2, 300, 28, 6, 0x39C7);
canvas.drawRoundRect(8, y - 2, 300, 28, 6, YM_YELLOW);
}
if (idx == 0) {
canvas.setTextColor(sel ? TFT_WHITE : 0xFDE8);
canvas.drawString("..  (Назад)", 14, y + 4);
} else if (hasShuf && idx == 1) {
drawMiniShuffleIcon(14, y + 6, sel ? TFT_WHITE : 0x4FE8);
canvas.setTextColor(sel ? TFT_WHITE : 0x4FE8);
canvas.drawString("Играть случайно", 33, y + 4);
} else {
int tIdx = idx - 1 - hasShuf;
bool isFav = ymTracksViewingFavs || isYmFavId(trCopy[tIdx].id);
bool isCur = ((!ymTracksViewingFavs && tIdx == curTrIdx) ||
(ymTracksViewingFavs && viewingCurFavQueue && tIdx == curTrIdx));
int textX = 14;
if (isFav) {
drawMiniStarIcon(textX, y + 6, sel ? 0xFFE0 : YM_YELLOW);
textX += 15;
}
canvas.setTextColor(sel ? TFT_WHITE : (isCur ? YM_YELLOW : COL_ICE));
String lbl = String(tIdx + 1) + ". " + sanitizeForTft(trCopy[tIdx].artist.length() > 0
? (trCopy[tIdx].artist + " - " + trCopy[tIdx].title)
: trCopy[tIdx].title);
canvas.drawString(lbl, textX, y + 4);
}
}
canvas.clearClipRect();
if (totalItems > visibleRows) {
int sbX = 313, sbY = 62, sbH = 166;
canvas.fillRect(sbX, sbY, 3, sbH, YM_VU_OFF);
int thumbH = max(14, (sbH * visibleRows) / totalItems);
int thumbY = sbY + ((sbH - thumbH) * menuCursor) / max(1, totalItems - 1);
canvas.fillRect(sbX, thumbY, 3, thumbH, YM_YELLOW);
}
if (uiState == STATE_YANDEX_ACTION && ctxActionTarget >= 0 && ctxActionTarget < (int)trCopy.size()) {
const YmTrack& ct = trCopy[ctxActionTarget];
bool isF = isYmFavId(ct.id);
drawTrackContextPopup(ct.title, isF, ctxActionCursor, THEME_YANDEX, false);
}
canvas.pushSprite(0, 0);
return;
}
// 4. ФАЙЛОВЫЙ МЕНЕДЖЕР ОБЛАКА MAIL.RU (+ ПАПКА ИЗБРАННОЕ + КОНТЕКСТНОЕ МЕНЮ)
if (uiState == STATE_MAILRU_MENU || uiState == STATE_MAILRU_ACTION) {
drawThemeBg(THEME_MAILRU);
drawTopBar(dateFull, hmBuf, THEME_MAILRU);
std::vector<MailruTrack> favSnap;
size_t favCount = 0;
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
favCount = mrFavs.size();
if (mrBrowseIsFavs) favSnap = mrFavs;
if (netMutex) xSemaphoreGive(netMutex);
canvas.setTextDatum(TL_DATUM);
setRussianFont(16);
canvas.setTextColor(MR_CYAN);
int totalItems = mrBusy ? 0 : mrMenuTotalItems();
String dirName = mrBrowseIsFavs ? "Избранное" : (mr.browseTitle.length() > 0 ? mr.browseTitle : "Облако");
String hdr = (totalItems > 0)
? (sanitizeForTft(dirName) + " (" + String(menuCursor + 1) + "/" + String(totalItems) + ")")
: sanitizeForTft(dirName);
canvas.setClipRect(8, 30, 210, 24);
canvas.drawString(hdr, 10, 34);
canvas.clearClipRect();
canvas.setFont(&fonts::DejaVu12);
canvas.setTextDatum(MR_DATUM);
canvas.setTextColor(0x7BEF);
canvas.drawString("HOLD OK: MENU", 310, 42);
canvas.setTextDatum(TL_DATUM);
setRussianFont(16);
canvas.drawFastHLine(8, 56, 304, MR_DIVIDER);
if (mrBusy || totalItems == 0) {
canvas.setTextColor(TFT_ORANGE);
canvas.drawString(mrBusy ? "Открытие папки..." : "Папка пуста", 14, 72);
} else {
menuCursor = constrain(menuCursor, 0, totalItems - 1);
int hasUp     = (mrBrowseIsFavs || !mr.isAtRoot()) ? 1 : 0;
int hasShuf   = mrMenuHasShuffle();
int hasFavDir = mrMenuHasFavFolder();
int folderCnt = mrBrowseIsFavs ? 0 : (int)mr.browseFolderCount();
bool viewingPlay = mrIsViewingPlayDirNow();
int visibleRows = 5;
int startIdx = max(0, min(menuCursor - visibleRows / 2, totalItems - visibleRows));
canvas.setClipRect(8, 60, 300, 174);
for (int i = 0; i < visibleRows && (startIdx + i) < totalItems; i++) {
int idx = startIdx + i;
int y = 64 + i * 33;
bool sel = (idx == menuCursor);
if (sel) {
canvas.fillRoundRect(8, y - 2, 300, 28, 6, 0x126F);
canvas.drawRoundRect(8, y - 2, 300, 28, 6, MR_CYAN);
}
if (hasUp && idx == 0) {
canvas.setTextColor(sel ? TFT_WHITE : 0xFDE8);
canvas.drawString("..  (Назад)", 14, y + 4);
} else if (hasShuf && idx == hasUp) {
drawMiniShuffleIcon(14, y + 6, sel ? TFT_WHITE : 0x4FE8);
canvas.setTextColor(sel ? TFT_WHITE : 0x4FE8);
String shufLabel = (folderCnt > 0) ? "Случайно (все папки)" : "Играть случайно";
canvas.drawString(shufLabel, 33, y + 4);
} else if (hasFavDir && idx == hasUp + hasShuf) {
drawMiniStarIcon(14, y + 6, sel ? 0xFFE0 : 0xFE60);
canvas.setTextColor(sel ? TFT_WHITE : 0xFE60);
canvas.drawString("Избранное (" + String(favCount) + ")", 33, y + 4);
} else if (idx < hasUp + hasShuf + hasFavDir + folderCnt) {
int fIdx = idx - hasUp - hasShuf - hasFavDir;
drawMiniFolderIcon(14, y + 6, sel ? TFT_WHITE : 0xFE60);
canvas.setTextColor(sel ? TFT_WHITE : 0xFE60);
canvas.drawString(sanitizeForTft(mr.browseFolders[fIdx].name), 33, y + 4);
} else {
int tIdx = idx - hasUp - hasShuf - hasFavDir - folderCnt;
bool isCur = (viewingPlay && tIdx == mrTrackIdx);
String tName = mrBrowseIsFavs
? ((tIdx < (int)favSnap.size()) ? favSnap[tIdx].name : "")
: mr.browseTracks.nameAt(tIdx);
bool isFav = mrBrowseIsFavs || isMrFavWeblink(String(mr.browseTracks.weblinkCStr(tIdx)));
int textX = 14;
if (isFav) {
drawMiniStarIcon(textX, y + 6, sel ? 0xFFE0 : 0xFE60);
textX += 15;
}
canvas.setTextColor(sel ? TFT_WHITE : (isCur ? MR_CYAN : COL_ICE));
canvas.drawString(String(tIdx + 1) + ". " + sanitizeForTft(tName), textX, y + 4);
}
}
canvas.clearClipRect();
if (totalItems > visibleRows) {
int sbX = 313, sbY = 62, sbH = 166;
canvas.fillRect(sbX, sbY, 3, sbH, MR_VU_OFF);
int thumbH = max(14, (sbH * visibleRows) / totalItems);
int thumbY = sbY + ((sbH - thumbH) * menuCursor) / max(1, totalItems - 1);
canvas.fillRect(sbX, thumbY, 3, thumbH, MR_CYAN);
}
}
if (uiState == STATE_MAILRU_ACTION && !mrBusy) {
String cTitle;
bool cFav = false;
if (mrBrowseIsFavs) {
if (ctxActionTarget >= 0 && ctxActionTarget < (int)favSnap.size()) {
cTitle = favSnap[ctxActionTarget].name;
cFav   = true;
}
} else if (ctxActionTarget >= 0 && ctxActionTarget < (int)mr.browseTrackCount()) {
cTitle = mr.browseTracks.nameAt(ctxActionTarget);
cFav   = isMrFavWeblink(String(mr.browseTracks.weblinkCStr(ctxActionTarget)));
}
if (cTitle.length() > 0) {
drawTrackContextPopup(cTitle, cFav, ctxActionCursor, THEME_MAILRU, false);
}
}
canvas.pushSprite(0, 0);
return;
}
// 5. ФАЙЛОВЫЙ МЕНЕДЖЕР WINAMP PLAYLIST (+ ПАПКА ИЗБРАННОЕ + КОНТЕКСТНОЕ МЕНЮ)
if (uiState == STATE_MP3_MENU || uiState == STATE_MP3_ACTION) {
canvas.fillScreen(WA_BG_DARK);
drawWinampTitlebar(0, activeLocalUsb ? "USB PLAYLIST" : "WINAMP PLAYLIST", hmBuf);
int totalItems = sdMenuTotalItems();
// Полоска текущего пути в стиле Winamp
drawBevelBox(4, 16, 312, 20, WA_BG_MID, false);
setRussianFont(16);
canvas.setTextDatum(ML_DATUM);
canvas.setTextColor(WA_GOLD_HI);
String pathHdr = sdBrowseIsFavs ? "Избранное" : sanitizeForTft(sdBrowsePath);
if (totalItems > 0) {
pathHdr += " (" + String(menuCursor + 1) + "/" + String(totalItems) + ")";
}
canvas.setClipRect(8, 17, 215, 18);
canvas.drawString(pathHdr, 10, 26);
canvas.clearClipRect();
canvas.setFont(&fonts::DejaVu12);
canvas.setTextDatum(MR_DATUM);
canvas.setTextColor(0x94B2);
canvas.drawString("HOLD OK:MENU", 312, 26);
// Тёмный LCD-список Winamp
drawBevelBox(4, 38, 312, 198, WA_LCD_BG, true);
canvas.setTextDatum(TL_DATUM);
setRussianFont(16);
if (totalItems == 0) {
canvas.setTextColor(WA_GOLD_HI);
canvas.drawString(!localMounted() ? activeLocalUsb ? "USB флешка не найдена" : "microSD не найдена" : "Папка пуста", 14, 52);
} else {
menuCursor = constrain(menuCursor, 0, totalItems - 1);
int hasSw      = sdMenuHasMediaSwitch();
int hasUp      = (sdBrowseIsFavs || !sdIsAtRoot()) ? 1 : 0;
int hasShuf    = sdMenuHasShuffle();
int hasFavDir  = sdMenuHasFavFolder();
int folderCnt  = (localMounted() && !sdBrowseIsFavs) ? (int)sdBrowseFolders.size() : 0;
bool viewPlay  = sdIsViewingPlayDir();
int visibleRows = 7;
int startIdx = max(0, min(menuCursor - visibleRows / 2, totalItems - visibleRows));
canvas.setClipRect(8, 42, 298, 190);
for (int i = 0; i < visibleRows && (startIdx + i) < totalItems; i++) {
int idx = startIdx + i;
int y   = 44 + i * 26;
bool sel = (idx == menuCursor);
if (sel) {
canvas.fillRect(8, y - 1, 298, 24, 0x0015);
}
if (hasSw && idx == 0) {
canvas.setTextColor(sel ? TFT_WHITE : 0x5FBF);
bool otherOk = activeLocalUsb ? sdMounted : usbMounted;
String swLbl = activeLocalUsb
  ? (String("⇄ Носитель: microSD") + (otherOk ? " (OK)" : ""))
  : (String("⇄ Носитель: USB") + (otherOk ? " (OK)" : ""));
canvas.drawString(swLbl, 12, y + 3);
} else if (hasUp && idx == hasSw) {
canvas.setTextColor(sel ? TFT_WHITE : 0xFDE8);
canvas.drawString("..  (Назад)", 12, y + 3);
} else if (hasShuf && idx == hasSw + hasUp) {
drawMiniShuffleIcon(12, y + 5, sel ? TFT_WHITE : 0x4FE8);
canvas.setTextColor(sel ? TFT_WHITE : 0x4FE8);
String shufLabel = (folderCnt > 0) ? "Случайно (все папки)" : "Играть случайно";
canvas.drawString(shufLabel, 31, y + 3);
} else if (hasFavDir && idx == hasSw + hasUp + hasShuf) {
drawMiniStarIcon(12, y + 5, sel ? 0xFFE0 : WA_GOLD_HI);
canvas.setTextColor(sel ? TFT_WHITE : WA_GOLD_HI);
canvas.drawString("Избранное (" + String(localFavs().size()) + ")", 31, y + 3);
} else if (idx < hasSw + hasUp + hasShuf + hasFavDir + folderCnt) {
int fIdx = idx - hasSw - hasUp - hasShuf - hasFavDir;
drawMiniFolderIcon(12, y + 5, sel ? TFT_WHITE : WA_GOLD_HI);
canvas.setTextColor(sel ? TFT_WHITE : WA_GOLD_HI);
canvas.drawString(sanitizeForTft(sdBrowseFolders[fIdx].name), 31, y + 3);
} else {
int tIdx = idx - hasSw - hasUp - hasShuf - hasFavDir - folderCnt;
bool isCur = (viewPlay && !mp3Tracks.empty() && tIdx == currentMp3);
const Mp3Track& tr = sdBrowseIsFavs ? localFavs()[tIdx] : sdBrowseTracks[tIdx];
bool isFav = sdBrowseIsFavs || isLocalFavPath(tr.path);
int textX = 12;
if (isFav) {
drawMiniStarIcon(textX, y + 5, sel ? 0xFFE0 : WA_GOLD_HI);
textX += 15;
}
canvas.setTextColor(sel ? TFT_WHITE : (isCur ? WA_GOLD_HI : WA_LCD_GRN));
canvas.drawString(String(tIdx + 1) + ". " + sanitizeForTft(tr.displayName), textX, y + 3);
}
}
canvas.clearClipRect();
if (totalItems > visibleRows) {
int sbX = 310, sbY = 42, sbH = 190;
canvas.fillRect(sbX, sbY, 3, sbH, WA_BG_DARK);
int thumbH = max(14, (sbH * visibleRows) / totalItems);
int thumbY = sbY + ((sbH - thumbH) * menuCursor) / max(1, totalItems - 1);
canvas.fillRect(sbX, thumbY, 3, thumbH, WA_GOLD_HI);
}
}
if (uiState == STATE_MP3_ACTION) {
String cTitle;
bool cFav = false;
if (sdBrowseIsFavs) {
if (ctxActionTarget >= 0 && ctxActionTarget < (int)localFavs().size()) {
cTitle = localFavs()[ctxActionTarget].displayName;
cFav   = true;
}
} else if (ctxActionTarget >= 0 && ctxActionTarget < (int)sdBrowseTracks.size()) {
cTitle = sdBrowseTracks[ctxActionTarget].displayName;
cFav   = isLocalFavPath(sdBrowseTracks[ctxActionTarget].path);
}
if (cTitle.length() > 0) {
drawTrackContextPopup(cTitle, cFav, ctxActionCursor, THEME_RADIO, true);
}
}
canvas.pushSprite(0, 0);
return;
}
// 6. ЭКРАН ЯНДЕКС МУЗЫКИ
if (uiState == STATE_YANDEX) {
renderYandexFullScreen(dateFull, hmBuf, wifiOk);
return;
}
// 7. ЭКРАН ОБЛАКА MAIL.RU
if (uiState == STATE_MAILRU) {
renderMailruFullScreen(dateFull, hmBuf, wifiOk);
return;
}
// 8. MP3 ПЛЕЕР (СКИН WINAMP)
if (uiState == STATE_MP3) {
renderWinampFullScreen(hmBuf);
return;
}
// 8.5 ЭКРАНЫ АУДИОКНИГ (списки: разделы/жанры/книги/полка)
if (uiState == STATE_BOOK_MENU || uiState == STATE_BOOK_CHAPTERS) {
drawBookListScreen();
return;
}
if (uiState == STATE_LBOOK_SHELF || uiState == STATE_LBOOK_CHAPTERS) {
drawLocalBookListScreen();
return;
}
if (uiState == STATE_PODCAST_SHELF || uiState == STATE_PODCAST_EPISODES) {
drawPodcastListScreen();
return;
}
// 9. ОСНОВНОЙ ЭКРАН WI-FI РАДИО (и книжный/подкаст-скин)
if (activeSourceSkin() != SOURCE_SKIN_CURRENT || uiState == STATE_BOOK || uiState == STATE_LBOOK || uiState == STATE_PODCAST) {
drawConfiguredPlayerSkin(hmBuf);
return;
}
drawThemeBg(THEME_RADIO);
drawTopBar(dateFull, hmBuf, THEME_RADIO);
if (LGFX_Sprite* covSpr = activeCoverSpritePtr()) {
covSpr->pushSprite(&canvas, RADIO_COVER_X, RADIO_COVER_Y);
canvas.drawRect(RADIO_COVER_X - 1, RADIO_COVER_Y - 1, COVER_SIZE + 2, COVER_SIZE + 2, 0x6C52);
} else {
drawRetroCover(RADIO_COVER_X, RADIO_COVER_Y, COVER_SIZE, 0);
}
drawTrackPanelRight(wifiOk);
drawVuSection(THEME_RADIO, 140);
drawBottomBar(THEME_RADIO);
drawToastOverlay();
canvas.pushSprite(0, 0);
}
// --- Быстрое частичное обновление живых элементов (~15 FPS) ---
void updateLiveElements() {
if (tft.isHeadless) return;
if (musicSaverActive) return;
if (uiState != STATE_RADIO && uiState != STATE_YANDEX &&
uiState != STATE_MAILRU && uiState != STATE_MP3 && uiState != STATE_STAROE && uiState != STATE_TORRENT && uiState != STATE_MDS &&
uiState != STATE_BOOK && uiState != STATE_LBOOK && uiState != STATE_PODCAST && uiState != STATE_SOURCE_MENU &&
uiState != STATE_SETTINGS && uiState != STATE_EQUALIZER && uiState != STATE_AUTO_OFF && uiState != STATE_SOURCE_TOGGLE && uiState != STATE_IR_LEARN) return;
if (toastUntilMs > 0 && millis() < toastUntilMs) return; // Не затираем всплывающее уведомление
bool activeAudio = false;
if (uiState == STATE_MP3) activeAudio = (localMounted() && !mp3Tracks.empty() && !audioPaused);
else if (uiState == STATE_YANDEX) activeAudio = (WiFi.status() == WL_CONNECTED && !audioPaused && !ymBusy);
else if (uiState == STATE_MAILRU) activeAudio = (WiFi.status() == WL_CONNECTED && !audioPaused && !mrBusy);
else if (uiState == STATE_BOOK || uiState == STATE_LBOOK || uiState == STATE_PODCAST) activeAudio = (!audioPaused && audio.isRunning());
else activeAudio = (WiFi.status() == WL_CONNECTED);
const bool spectrumFresh = screensaverSpectrumLastEventMs > 0 &&
  (millis() - screensaverSpectrumLastEventMs < 350UL);
if (!audioPaused && volume > 0 && spectrumFresh) {
  for (int i = 0; i < 15; ++i) {
    if (screensaverSpectrumTarget[i] > screensaverSpectrumSmooth[i])
      screensaverSpectrumSmooth[i] += (screensaverSpectrumTarget[i] - screensaverSpectrumSmooth[i]) * 0.38f;
    else
      screensaverSpectrumSmooth[i] += (screensaverSpectrumTarget[i] - screensaverSpectrumSmooth[i]) * 0.18f;
    screensaverSpectrumPeak[i] = max(screensaverSpectrumPeak[i] - 0.012f, screensaverSpectrumSmooth[i]);
  }
} else {
  for (int i = 0; i < 15; ++i) {
    screensaverSpectrumSmooth[i] = max(0.0f, screensaverSpectrumSmooth[i] - 0.035f);
    screensaverSpectrumPeak[i] = max(0.0f, screensaverSpectrumPeak[i] - 0.025f);
  }
}
if (activeAudio) {
uint32_t filled = audio.inBufferFilled();
uint32_t total  = audio.getInBufferSize();
if (total == 0) total = filled + audio.inBufferFree();
bufPercent = (total > 0) ? (int)((filled * 100UL) / total) : 0;
bool vuFresh = (vuLastEventMs > 0 && (millis() - vuLastEventMs < 350));
if (volume > 0 && vuFresh) {
vuSmoothL = (vuTargetL > vuSmoothL) ? (vuSmoothL * 0.25f + vuTargetL * 0.75f) : max(vuTargetL, vuSmoothL - 0.08f);
vuSmoothR = (vuTargetR > vuSmoothR) ? (vuSmoothR * 0.25f + vuTargetR * 0.75f) : max(vuTargetR, vuSmoothR - 0.08f);
vuPeakL   = max(vuSmoothL, max(vuPeakTargetL, max(0.0f, vuPeakL - 0.025f)));
vuPeakR   = max(vuSmoothR, max(vuPeakTargetR, max(0.0f, vuPeakR - 0.025f)));
} else {
vuSmoothL = max(0.0f, vuSmoothL - 0.08f);
vuSmoothR = max(0.0f, vuSmoothR - 0.08f);
vuPeakL   = max(0.0f, vuPeakL - 0.04f);
vuPeakR   = max(0.0f, vuPeakR - 0.04f);
}
} else {
vuSmoothL = max(0.0f, vuSmoothL - 0.08f);
vuSmoothR = max(0.0f, vuSmoothR - 0.08f);
vuPeakL   = max(0.0f, vuPeakL - 0.04f);
vuPeakR   = max(0.0f, vuPeakR - 0.04f);
bufPercent = 0;
}
if ((activeSourceSkin() != SOURCE_SKIN_CURRENT &&
    (uiState == STATE_RADIO || uiState == STATE_YANDEX ||
     uiState == STATE_MAILRU || uiState == STATE_MP3)) ||
    ((uiState == STATE_BOOK || uiState == STATE_LBOOK || uiState == STATE_PODCAST) && activeSourceSkin() != SOURCE_SKIN_CURRENT && activeSpokenSkinStyle(activeMode) < 0) ||
    uiState == STATE_STAROE || uiState == STATE_TORRENT || uiState == STATE_MDS) {
struct tm timeinfo;
char hmBuf[10] = "--:--";
if (getFastLocalTime(&timeinfo)) strftime(hmBuf, sizeof(hmBuf), "%H:%M", &timeinfo);
drawConfiguredPlayerSkin(hmBuf);
return;
}
if (uiState == STATE_RADIO || uiState == STATE_YANDEX || uiState == STATE_MAILRU) {
ScreenTheme th = (uiState == STATE_YANDEX) ? THEME_YANDEX : ((uiState == STATE_MAILRU) ? THEME_MAILRU : THEME_RADIO);
bool hasProg = (uiState == STATE_YANDEX || uiState == STATE_MAILRU);
if (hasProg) drawStreamProgressBar(th, (uiState == STATE_YANDEX) ? ymTrackDurationSec : 0);
drawVuSection(th, hasProg ? 146 : 140);
drawBottomBar(th);
tft.setClipRect(0, hasProg ? 131 : 140, 320, hasProg ? 109 : 100);
canvas.pushSprite(0, 0);
tft.clearClipRect();
if (classicPanelNeedsScroll && millis() >= marqueePauseUntil) {
marqueeOffset += 2;
if (marqueeOffset >= 1000000) marqueeOffset = 0;
if (uiState == STATE_YANDEX) drawYandexPanelRight(true);
else if (uiState == STATE_MAILRU) drawMailruPanelRight(true);
else drawTrackPanelRight(true);
tft.setClipRect(112, 28, 202, 78);
canvas.pushSprite(0, 0);
tft.clearClipRect();
}
} else if (uiState == STATE_MP3) {
drawWinampLcdBox();
drawWinampProgressBar();
String marq = mp3Tracks.empty()
? ""
: (String(currentMp3 + 1) + ". " + (streamRawTitle.length() > 0 ? streamRawTitle : mp3Tracks[currentMp3].displayName));
setRussianFont(16);
int textW = canvas.textWidth(marq);
if (textW > 199 && millis() >= marqueePauseUntil) {
int cycle = textW + 36;
marqueeOffset = (marqueeOffset + 2) % cycle;
}
drawWinampMarquee();
tft.setClipRect(6, 19, 308, 82);
canvas.pushSprite(0, 0);
tft.clearClipRect();
}
}
// --- Настройки источников и обучение ИК-пульта ---
static const char* sourceNames[10] = {"Радио", "Яндекс Музыка", "Облако Mail.ru", "Музыка (SD/USB)", "Подкасты", "Книга в ухе", "Аудиокниги", "Старое Радио", "Торрент", "МДС (Модель для сборки)"};
int nextEnabledSource(int from, int direction) {
for (int step = 1; step <= 10; ++step) {
int idx = (from + direction * step) % 10;
if (idx < 0) idx += 10;
if (sourceEnabled[idx]) return idx;
}
return from;
}
void loadEqualizerSettings() {
prefs.begin("equalizer", true);
equalizerBassDb = prefs.getChar("bass", 0);
equalizerTrebleDb = prefs.getChar("treble", 0);
equalizerLoudness = prefs.getUChar("loud", 0);
equalizerBalance = prefs.getChar("bal", 0);
equalizerAutoNorm = prefs.getBool("norm", false);
prefs.end();
equalizerBassDb = constrain(equalizerBassDb, -12, 12);
equalizerTrebleDb = constrain(equalizerTrebleDb, -12, 12);
equalizerLoudness = constrain(equalizerLoudness, 0, 10);
equalizerBalance = constrain(equalizerBalance, -10, 10);
autoNormResetPending = true;
}
void saveEqualizerSettings() {
prefs.begin("equalizer", false);
prefs.putChar("bass", (int8_t)equalizerBassDb);
prefs.putChar("treble", (int8_t)equalizerTrebleDb);
prefs.putUChar("loud", (uint8_t)equalizerLoudness);
prefs.putChar("bal", (int8_t)equalizerBalance);
prefs.putBool("norm", equalizerAutoNorm);
prefs.end();
}
// Сохранение громкости в NVS (debounce 3с для бережного ресурса Flash) и предбуферизация радио
uint8_t radioPrebufPct = 0;
static int savedVolumeNvs = DEFAULT_VOLUME;
static int lastTrackedVolume = DEFAULT_VOLUME;
static bool volumeSavePending = false;
static unsigned long volumeSaveDueMs = 0;

static volatile uint32_t g_audioNetRxBytes = 0;
extern "C" void audio_on_net_rx_bytes(uint32_t n) {
  g_audioNetRxBytes += n;
}

extern "C" uint8_t audio_get_radio_prebuf_pct() {
  return (activeMode == MODE_RADIO) ? radioPrebufPct : 0;
}

void loadAudioPrefs() {
  prefs.begin("audio", true);
  int v = prefs.getUChar("vol", (uint8_t)DEFAULT_VOLUME);
  uint8_t pb = prefs.getUChar("prebuf", 0);
  prefs.end();
  volume = constrain(v, 0, 21);
  savedVolumeNvs = volume;
  lastTrackedVolume = volume;
  volumeSavePending = false;
  if (pb != 0 && pb != 30 && pb != 50 && pb != 70) pb = 0;
  radioPrebufPct = pb;
}

void saveRadioPrebufPct() {
  prefs.begin("audio", false);
  prefs.putUChar("prebuf", radioPrebufPct);
  prefs.end();
}

void flushVolumeSave() {
  if (!volumeSavePending) return;
  volumeSavePending = false;
  if (volume == savedVolumeNvs) return;
  if (volume == 0 && irMuteSavedVol > 0) return;
  prefs.begin("audio", false);
  prefs.putUChar("vol", (uint8_t)constrain(volume, 0, 21));
  prefs.end();
  savedVolumeNvs = volume;
}

void serviceVolumeSave() {
  if (!alarmRinging && !bootSoundActive) {
    if (volume != lastTrackedVolume) {
      lastTrackedVolume = volume;
      if (!(volume == 0 && irMuteSavedVol > 0)) {
        volumeSavePending = true;
        volumeSaveDueMs = millis() + 3000UL;
      }
    }
  } else {
    lastTrackedVolume = volume;
  }
  if (volumeSavePending && (long)(millis() - volumeSaveDueMs) >= 0) {
    flushVolumeSave();
  }
}
// Мягкая автонормализация громкости (Core 0, до IIR и регулятора громкости).
// При переключении потока стартует с -6 дБ (защита от резкого скачка громкости),
// замеряет реальный уровень (игнорируя паузы тишины) и плавно выравнивает к норме.
void audio_process_raw_samples(int32_t* outBuff, int16_t validSamples) {
  if (!outBuff || validSamples <= 0) return;
  const bool inTvOrVideo = (uiState == STATE_TV || uiState == STATE_TV_MENU || iptvSource.active);
  if (!equalizerAutoNorm && !inTvOrVideo) return;

  int32_t qGain = 1024;
  if (equalizerAutoNorm) {
    static float agcRms  = 0.0f;
    static float agcGain = 0.55f;
    if (autoNormResetPending) {
      autoNormResetPending = false;
      agcRms  = 0.0f;
      agcGain = inTvOrVideo ? 1.40f : 0.55f; // мягкий старт на радио (-5 дБ), сразу подтяжка на ТВ (+3 дБ)
    }
    uint32_t acc = 0;
    int cnt = 0;
    for (int i = 0; i < validSamples; i += 4) {
      int32_t s = outBuff[i] >> 16;
      acc += (uint32_t)(s < 0 ? -s : s);
      ++cnt;
    }
    if (cnt > 0) {
      float avg = (float)acc / (float)cnt;
      // Игнорируем тишину/паузы ниже ~-40 dBFS, чтобы не задирать фоновый шум
      if (avg > 300.0f) {
        if (agcRms < 100.0f) agcRms = avg;
        else agcRms += (avg - agcRms) * 0.025f;
        constexpr float kTarget = 5400.0f; // комфортный целевой уровень (~-15.5 dBFS)
        float wantGain = constrain(kTarget / max(agcRms, 550.0f), 0.35f, 2.8f); // -9 .. +9 дБ
        float alpha = (wantGain < agcGain) ? 0.06f : 0.020f;
        agcGain += (wantGain - agcGain) * alpha;
      }
    }
    qGain = (int32_t)(agcGain * 1024.0f);
  } else if (inTvOrVideo) {
    // ТВ/Видео (стандарт -23 LUFS) тише радио (-12 LUFS) на 6..9 дБ -> компенсируем +5.5 дБ
    qGain = 1920; // ~1.875x (+5.5 дБ)
  }

  if (qGain == 1024) return;
  constexpr int64_t kKnee = 1610612736LL; // 0.75 * INT32_MAX (мягкий лимитер)
  for (int i = 0; i < validSamples; ++i) {
    int64_t v = ((int64_t)outBuff[i] * (int64_t)qGain) >> 10;
    if (v > kKnee) {
      v = kKnee + ((v - kKnee) >> 2);
      if (v > INT32_MAX) v = INT32_MAX;
    } else if (v < -kKnee) {
      v = -kKnee + ((v + kKnee) >> 2);
      if (v < INT32_MIN) v = INT32_MIN;
    }
    outBuff[i] = (int32_t)v;
  }
}
void applyEqualizerSettings() {
// Баланс L/R (-1.0 .. +1.0)
audio.setBalance((float)equalizerBalance / 10.0f);
// Loudness компенсирует НЧ/ВЧ тем сильнее, чем ниже громкость.
// setTone() пересчитывает IIR-фильтры на лету и не останавливает аудиопоток.
float volumeFactor = (21.0f - (float)constrain(volume, 0, 21)) / 21.0f;
float compensation = (float)equalizerLoudness * 0.6f * volumeFactor;
float low = constrain((float)equalizerBassDb + compensation, -12.0f, 12.0f);
float high = constrain((float)equalizerTrebleDb + compensation, -12.0f, 12.0f);
// Отключаем 3 float-биквада на Core 0 (~144 000 вызовов/с), если эквалайзер в нулях
const bool needIir = (fabsf(low) > 0.05f || fabsf(high) > 0.05f);
audio.settings.IIR_FILTER = needIir;
if (needIir) {
  audio.setTone(low, 0.0f, high);
}
}

// Динамически включаем 512-точечный FFT спектра на Core 0 ТОЛЬКО когда активный скин/заставка его рисует
static void syncAudioDspSettings() {
  bool needSpectrum = false;
  if (uiState != STATE_STANDBY && !audioPaused && audio.isRunning()) {
    if (musicSaverActive) {
      const uint8_t ss = activeScreensaverMode();
      needSpectrum = (ss == SCREEN_DIM_SPECTRUM) ||
                     (ss == SCREEN_DIM_RANDOM && randomScreensaverSkin == SKIN_SPECTRUM);
    } else if (uiState == STATE_BOOK || uiState == STATE_LBOOK || uiState == STATE_PODCAST) {
      AppMode curM = (uiState == STATE_LBOOK) ? MODE_LBOOK : ((uiState == STATE_PODCAST) ? MODE_PODCAST : MODE_BOOK);
      const uint8_t sk = activeSourceSkin();
      needSpectrum = (activeSpokenSkinStyle(curM) >= 0) || (sk == 1 || sk == 11 || sk == 12 || sk == 27) ||
                     (sk >= 100 && sk < 100 + CustomSkin::MAX_SLOTS && CustomSkin::needsSpectrum());
    } else if (uiState == STATE_RADIO || uiState == STATE_YANDEX ||
               uiState == STATE_MAILRU || uiState == STATE_MP3 || uiState == STATE_STAROE || uiState == STATE_TORRENT || uiState == STATE_MDS) {
      const uint8_t sk = activeSourceSkin();
      needSpectrum = (sk == 1 || sk == 11 || sk == 12 || sk == 26 || sk == 27) ||
                     (sk >= 100 && sk < 100 + CustomSkin::MAX_SLOTS && CustomSkin::needsSpectrum());
    }
  }
  if (audio.settings.SPECTRUM != needSpectrum) {
    audio.settings.SPECTRUM = needSpectrum;
  }
}

void loadAutoOffSettings() {
prefs.begin("autooff", true);
autoOffEnabled = prefs.getBool("enabled", false);
autoOffMinutes = prefs.getUShort("mins", 30);
prefs.end();
autoOffMinutes = constrain(autoOffMinutes, 10, 180);
if ((autoOffMinutes % 10) != 0) autoOffMinutes = ((autoOffMinutes + 5) / 10) * 10;
}
void saveAutoOffSettings() {
prefs.begin("autooff", false);
prefs.putBool("enabled", autoOffEnabled);
prefs.putUShort("mins", (uint16_t)autoOffMinutes);
prefs.end();
}
// =========================================================================
// БУДИЛЬНИК (2 слота, дни недели, Fade-in, Snooze, офлайн-фоллбек I2S WAV)
// =========================================================================
AlarmSlot alarms[2];
bool          alarmRinging            = false;
int           alarmActiveSlot         = -1;
unsigned long alarmStartedMs          = 0;
unsigned long alarmSnoozeUntilMs      = 0;
int           alarmSnoozeSlot         = -1;
uint8_t       alarmTargetVol          = 12;
uint8_t       alarmFadeSec            = 20;
uint8_t       alarmAutoStopMin        = 30;
bool          alarmFallbackActive     = false;
unsigned long alarmLastChimeReplayMs  = 0;
uint32_t      alarmLastTriggerKey[2]  = {0, 0};
int           alarmMenuCursor         = 0;
uint8_t       alarmEditField          = 0; // 0=нет, 1=часы, 2=минуты

static bool ensureAlarmChimeWav() {
  const char* path = "/alarm_chime.wav";
  if (LittleFS.exists(path)) {
    File f = LittleFS.open(path, "r");
    if (f && f.size() > 1000) { f.close(); return true; }
    if (f) f.close();
  }
  File f = LittleFS.open(path, "w");
  if (!f) return false;
  const uint32_t sampleRate = 8000;
  const uint32_t totalSamples = sampleRate * 2; // 2 сек мягкого перезвона (32 КБ)
  const uint32_t dataBytes = totalSamples * 2;
  uint8_t hdr[44] = {
    'R','I','F','F', 0,0,0,0, 'W','A','V','E',
    'f','m','t',' ', 16,0,0,0, 1,0, 1,0,
    0,0,0,0, 0,0,0,0, 2,0, 16,0,
    'd','a','t','a', 0,0,0,0
  };
  uint32_t riffSz = 36 + dataBytes;
  uint32_t byteRate = sampleRate * 2;
  memcpy(hdr + 4, &riffSz, 4);
  memcpy(hdr + 24, &sampleRate, 4);
  memcpy(hdr + 28, &byteRate, 4);
  memcpy(hdr + 40, &dataBytes, 4);
  f.write(hdr, 44);
  int16_t chunk[256];
  // 4 ноты C5-E5-G5-C6 с плавным затуханием
  const float freqs[4] = { 523.25f, 659.25f, 783.99f, 1046.50f };
  uint32_t pos = 0;
  while (pos < totalSamples) {
    uint32_t n = min((uint32_t)256, totalSamples - pos);
    for (uint32_t i = 0; i < n; ++i) {
      uint32_t idx = pos + i;
      int note = min(3, (int)(idx / (sampleRate / 2)));
      float localT = (float)(idx % (sampleRate / 2)) / (float)sampleRate;
      float env = expf(-localT * 6.5f) * min(1.0f, localT * 60.0f);
      float s = sinf(6.2831853f * freqs[note] * localT) * 0.72f +
                sinf(6.2831853f * freqs[note] * 2.0f * localT) * 0.22f;
      chunk[i] = (int16_t)(s * env * 22000.0f);
    }
    f.write((const uint8_t*)chunk, n * 2);
    pos += n;
  }
  f.close();
  return true;
}

static void startAlarmFallbackAudio() {
  alarmFallbackActive = true;
  alarmLastChimeReplayMs = millis();
  audio.stopSong();
  if (sdMounted && SD.exists("/alarm.mp3")) {
    audio.connecttoFS(SD, "/alarm.mp3");
  } else if (LittleFS.exists("/alarm.mp3")) {
    audio.connecttoFS(LittleFS, "/alarm.mp3");
  } else if (ensureAlarmChimeWav()) {
    audio.connecttoFS(LittleFS, "/alarm_chime.wav");
  }
}

void loadAlarmSettings() {
  alarms[0] = AlarmSlot(); alarms[0].hour = 7; alarms[0].minute = 30; alarms[0].daysMask = 0x1F;
  alarms[1] = AlarmSlot(); alarms[1].hour = 9; alarms[1].minute = 0;  alarms[1].daysMask = 0x60;
  prefs.begin("alarms", true);
  for (int i = 0; i < 2; ++i) {
    String p = "a" + String(i) + "_";
    alarms[i].enabled     = prefs.getBool((p + "en").c_str(), false);
    alarms[i].hour        = constrain(prefs.getUChar((p + "h").c_str(), alarms[i].hour), 0, 23);
    alarms[i].minute      = constrain(prefs.getUChar((p + "m").c_str(), alarms[i].minute), 0, 59);
    alarms[i].daysMask    = prefs.getUChar((p + "d").c_str(), alarms[i].daysMask) & 0x7F;
    alarms[i].volume      = constrain(prefs.getUChar((p + "v").c_str(), 12), 1, 21);
    alarms[i].source      = constrain(prefs.getUChar((p + "s").c_str(), 0), 0, 2);
    alarms[i].stationIdx  = prefs.getUShort((p + "st").c_str(), 0);
    alarms[i].fadeSec     = constrain(prefs.getUChar((p + "fd").c_str(), 20), 0, 60);
    alarms[i].snoozeMin   = constrain(prefs.getUChar((p + "sn").c_str(), 5), 1, 30);
    alarms[i].autoStopMin = constrain(prefs.getUChar((p + "as").c_str(), 30), 5, 120);
    alarms[i].schedMode   = constrain(prefs.getUChar((p + "sm").c_str(), 0), 0, 1);
    alarms[i].workDays    = constrain(prefs.getUChar((p + "w1").c_str(), 2), 1, 14);
    alarms[i].offDays     = constrain(prefs.getUChar((p + "o1").c_str(), 2), 0, 14);
    alarms[i].shift2Days  = constrain(prefs.getUChar((p + "w2").c_str(), 0), 0, 14);
    alarms[i].off2Days    = constrain(prefs.getUChar((p + "o2").c_str(), 2), 0, 14);
    alarms[i].hour2       = constrain(prefs.getUChar((p + "h2").c_str(), 18), 0, 23);
    alarms[i].minute2     = constrain(prefs.getUChar((p + "m2").c_str(), 0), 0, 59);
    alarms[i].startDay    = prefs.getUInt((p + "sd").c_str(), 0);
  }
  prefs.end();
}

void saveAlarmSettings() {
  prefs.begin("alarms", false);
  for (int i = 0; i < 2; ++i) {
    String p = "a" + String(i) + "_";
    prefs.putBool((p + "en").c_str(), alarms[i].enabled);
    prefs.putUChar((p + "h").c_str(), alarms[i].hour);
    prefs.putUChar((p + "m").c_str(), alarms[i].minute);
    prefs.putUChar((p + "d").c_str(), alarms[i].daysMask);
    prefs.putUChar((p + "v").c_str(), alarms[i].volume);
    prefs.putUChar((p + "s").c_str(), alarms[i].source);
    prefs.putUShort((p + "st").c_str(), alarms[i].stationIdx);
    prefs.putUChar((p + "fd").c_str(), alarms[i].fadeSec);
    prefs.putUChar((p + "sn").c_str(), alarms[i].snoozeMin);
    prefs.putUChar((p + "as").c_str(), alarms[i].autoStopMin);
    prefs.putUChar((p + "sm").c_str(), alarms[i].schedMode);
    prefs.putUChar((p + "w1").c_str(), alarms[i].workDays);
    prefs.putUChar((p + "o1").c_str(), alarms[i].offDays);
    prefs.putUChar((p + "w2").c_str(), alarms[i].shift2Days);
    prefs.putUChar((p + "o2").c_str(), alarms[i].off2Days);
    prefs.putUChar((p + "h2").c_str(), alarms[i].hour2);
    prefs.putUChar((p + "m2").c_str(), alarms[i].minute2);
    prefs.putUInt((p + "sd").c_str(), alarms[i].startDay);
  }
  prefs.end();
}

// =========================================================================
// ЛОГОТИПЫ РАДИОСТАНЦИЙ (LittleFS /logos/<fnv1a>.jpg, 128x128 JPEG)
// =========================================================================
String stationLogoHash(const String& url) {
  uint32_t h = 2166136261UL;
  for (size_t i = 0; i < url.length(); ++i) {
    h ^= (uint8_t)url[i];
    h *= 16777619UL;
  }
  char b[12];
  snprintf(b, sizeof(b), "%08x", (unsigned int)h);
  return String(b);
}

String stationLogoPath(const String& url) {
  return "/logos/" + stationLogoHash(url) + ".jpg";
}

bool loadStationLogoToCover(const String& url) {
  if (tft.isHeadless || !coverJpgBuf || url.isEmpty()) return false;
  String path = stationLogoPath(url);
  if (!LittleFS.exists(path.c_str())) return false;
  File f = LittleFS.open(path.c_str(), "r");
  if (!f) return false;
  size_t sz = f.size();
  if (sz < 16 || sz > 32768 || sz > COVER_MAX_BYTES) { f.close(); return false; }
  if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
  size_t got = f.read(coverJpgBuf, sz);
  if (got == sz) {
    coverJpgLen = got;
    pendingCoverUrl = "/api/station/logo?h=" + stationLogoHash(url);
    pendingCoverIsBook = false;
    pendingCoverSaveDir = "";
    pendingCoverStaroeId = 0;
    coverJpgReady = true;
  }
  if (netMutex) xSemaphoreGive(netMutex);
  f.close();
  return (got == sz);
}

// =========================================================================
// УМНЫЙ ДОМ — MQTT + Home Assistant Auto-Discovery
// =========================================================================
void loadMqttSettings() {
  MqttConfig c;
  prefs.begin("mqtt", true);
  c.enabled     = prefs.getBool("en", false);
  c.host        = prefs.getString("host", "");
  c.port        = prefs.getUShort("port", 1883);
  c.user        = prefs.getString("user", "");
  c.pass        = prefs.getString("pass", "");
  c.baseTopic   = prefs.getString("topic", "winegret");
  c.haDiscovery = prefs.getBool("ha", true);
  prefs.end();
  mqttHa.setConfig(c);
}

void saveMqttSettings() {
  prefs.begin("mqtt", false);
  prefs.putBool("en", mqttHa.cfg.enabled);
  prefs.putString("host", mqttHa.cfg.host);
  prefs.putUShort("port", mqttHa.cfg.port);
  prefs.putString("user", mqttHa.cfg.user);
  prefs.putString("pass", mqttHa.cfg.pass);
  prefs.putString("topic", mqttHa.cfg.baseTopic);
  prefs.putBool("ha", mqttHa.cfg.haDiscovery);
  prefs.end();
}

void syncMqttState(bool force) {
  if (!mqttHa.cfg.enabled) return;
  static unsigned long lastSyncMs = 0;
  const unsigned long now = millis();
  if (!force && (now - lastSyncMs < 400UL)) return;
  lastSyncMs = now;

  MqttStateSnap s;
  s.powerOn    = (uiState != STATE_STANDBY);
  s.paused     = audioPaused;
  s.ampEnabled = (pinCfg.ampEn && pinCfg.ampPin >= 0);
  s.ampOn      = ampIsOn;
  s.volume     = volume;
  s.brightPct  = constrain((int)lroundf(activeBrightness * 100.0f / 255.0f), 10, 100);
  s.rssi       = (WiFi.status() == WL_CONNECTED) ? WiFi.RSSI() : 0;
  s.chipTemp   = sysChipTempC;
  s.fwVersion  = FW_VERSION;
  s.ipAddr     = (WiFi.status() == WL_CONNECTED) ? WiFi.localIP().toString() : "";

  uint64_t mac = ESP.getEfuseMac();
  char idBuf[32];
  snprintf(idBuf, sizeof(idBuf), "winegret_%06x", (unsigned int)((mac >> 24) & 0xFFFFFF));
  s.deviceId = idBuf;

  switch (activeMode) {
    case MODE_YANDEX:  s.mode = "yandex";  s.modeRu = "Яндекс";       s.station = "Яндекс Музыка"; break;
    case MODE_MAILRU:  s.mode = "mailru";  s.modeRu = "Облако";       s.station = "Облако Mail.ru"; break;
    case MODE_MP3:     s.mode = "mp3";     s.modeRu = "SD / USB";     s.station = sdPlayTitle.length() ? sdPlayTitle : (activeLocalUsb ? "USB" : "microSD"); break;
    case MODE_PODCAST: s.mode = "podcast"; s.modeRu = "Подкасты";     s.station = podcastSource.hasEpisodes() ? podcastSource.getTitle() : "Подкасты"; break;
    case MODE_BOOK:    s.mode = "book";    s.modeRu = "Книга в ухе";  s.station = bookSource.getBookTitle().length() ? bookSource.getBookTitle() : "Книга в ухе"; break;
    case MODE_LBOOK:   s.mode = "lbook";   s.modeRu = "Аудиокниги";   s.station = lbookSource.hasBook() ? lbookSource.getBookTitle() : "Аудиокниги"; break;
    case MODE_STAROE:  s.mode = "staroe";  s.modeRu = "Старое радио"; s.station = StaroeRadioSource::liveName(staroeSource.liveIndex); break;
    case MODE_TORRENT: s.mode = "torrent"; s.modeRu = "Торрент";      s.station = torrSource.activeTitle.length() ? torrSource.activeTitle : "Торрент"; break;
    case MODE_MDS:     s.mode = "mds";     s.modeRu = "МДС";          s.station = mdsSource.playingArchive ? "МДС Архив" : MdsSource::kLiveName; break;
    default:           s.mode = "radio";   s.modeRu = "Радио";        s.station = stations.empty() ? "Нет станций" : stations[currentStation].name; break;
  }
  s.track = streamRawTitle;
  mqttHa.updateState(s, force);
}

void serviceMqttCommands() {
  MqttCmdItem cmd;
  while (mqttHa.popCommand(cmd)) {
    String sub = cmd.subtopic; sub.trim(); sub.toLowerCase();
    String pl  = cmd.payload;  pl.trim();
    String plLo = pl; plLo.toLowerCase();
    if (sub == "__weather") {
      float mv = 0.0f;
      bool parsed = false;
      if (pl.startsWith("{")) {
        parsed = extractJsonFloat(pl, "temperature", mv) || extractJsonFloat(pl, "temp", mv) || extractJsonFloat(pl, "value", mv);
      } else if (pl.length() > 0 && (isdigit((unsigned char)pl[0]) || pl[0] == '-' || pl[0] == '+')) {
        mv = pl.toFloat();
        parsed = (mv > -80.0f && mv < 80.0f);
      }
      if (parsed) {
        xSemaphoreTake(netMutex, portMAX_DELAY);
        weatherTempC = mv;
        weatherValid = true;
        weatherMqttLastMs = millis();
        xSemaphoreGive(netMutex);
        needFullRedraw = true;
      }
      continue;
    }
    noteUserActivity();

    if (sub == "power") {
      if (plLo == "on" || plLo == "1" || plLo == "true") {
        if (uiState == STATE_STANDBY) exitStandby();
      } else if (plLo == "off" || plLo == "0" || plLo == "false") {
        if (uiState != STATE_STANDBY) enterStandby();
      } else if (plLo == "toggle") {
        if (uiState == STATE_STANDBY) exitStandby(); else enterStandby();
      }
    } else if (sub == "amp") {
      if (plLo == "on" || plLo == "1" || plLo == "true") setAmpPower(true);
      else if (plLo == "off" || plLo == "0" || plLo == "false") setAmpPower(false);
      else if (plLo == "toggle") setAmpPower(!ampIsOn);
    } else if (sub == "volume") {
      int v = volume;
      if (pl == "+" || plLo == "up") v = volume + 1;
      else if (pl == "-" || plLo == "down") v = volume - 1;
      else {
        int parsed = pl.toInt();
        v = (parsed > 21 && parsed <= 100) ? (int)lroundf(parsed * 21.0f / 100.0f) : parsed;
      }
      volume = constrain(v, 0, 21);
      audio.setVolume(volume);
      applyEqualizerSettings();
      needFullRedraw = true;
    } else if (sub == "brightness") {
      int pct = constrain(pl.toInt(), 10, 100);
      activeBrightness = (uint8_t)constrain((int)lroundf(pct * 255.0f / 100.0f), 25, 255);
      if (uiState != STATE_STANDBY && !isScreenDimmed) tft.setBrightness(activeBrightness);
    } else if (sub == "play_pause" || sub == "toggle") {
      if (uiState == STATE_STANDBY) exitStandby();
      else togglePlaybackPause();
    } else if (sub == "play") {
      if (uiState == STATE_STANDBY) exitStandby();
      else if (audioPaused) togglePlaybackPause();
    } else if (sub == "pause" || sub == "stop") {
      if (uiState != STATE_STANDBY && !audioPaused) togglePlaybackPause();
    } else if (sub == "next" || sub == "prev") {
      int dir = (sub == "next") ? 1 : -1;
      if (activeMode == MODE_PODCAST) {
        if (podcastSource.getEpisodeCount() > 0) {
          int n = (podcastSource.getCurrentIndex() + dir + (int)podcastSource.getEpisodeCount()) % (int)podcastSource.getEpisodeCount();
          if (podcastSource.setEpisode((size_t)n)) podcastPlayCurrentEpisode(0);
        }
      } else if (activeMode == MODE_BOOK) {
        if (bookSource.getChapterCount() > 0) {
          int n = constrain(bookSource.getCurrentIndex() + dir, 0, (int)bookSource.getChapterCount() - 1);
          if (bookSource.setChapter((size_t)n)) bookPlayCurrentChapter(0);
        }
      } else if (activeMode == MODE_LBOOK) {
        if (lbookSource.getChapterCount() > 0) {
          int n = constrain(lbookSource.getCurrentIndex() + dir, 0, (int)lbookSource.getChapterCount() - 1);
          if (lbookSource.setChapter((size_t)n)) lbookPlayCurrentChapter(0);
        }
      } else if (activeMode == MODE_TORRENT) {
        if (!torrSource.tracks.empty()) {
          int n = (torrSource.activeTrackIdx + dir + (int)torrSource.tracks.size()) % (int)torrSource.tracks.size();
          torrPlayTrack(n);
        }
      } else {
        irDoSkip(dir);
      }
    } else if (sub == "mode") {
      AppMode target = activeMode;
      bool matched = true;
      if (plLo == "radio" || pl == "Радио") target = MODE_RADIO;
      else if (plLo == "yandex" || pl == "Яндекс") target = MODE_YANDEX;
      else if (plLo == "mailru" || pl == "Облако") target = MODE_MAILRU;
      else if (plLo == "mp3" || plLo == "sd" || plLo == "usb" || pl == "SD / USB") target = MODE_MP3;
      else if (plLo == "podcast" || pl == "Подкасты") target = MODE_PODCAST;
      else if (plLo == "book" || pl == "Книга в ухе") target = MODE_BOOK;
      else if (plLo == "lbook" || pl == "Аудиокниги") target = MODE_LBOOK;
      else if (plLo == "staroe" || pl == "Старое радио") target = MODE_STAROE;
      else if (plLo == "torrent" || pl == "Торрент") target = MODE_TORRENT;
      else if (plLo == "mds" || pl == "МДС") target = MODE_MDS;
      else matched = false;
      if (matched) {
        if (uiState == STATE_STANDBY) exitStandby();
        switchMode(target);
        scheduleAmpOn(AMP_ON_DELAY_MS);
        needFullRedraw = true;
      }
    } else if (sub == "station") {
      if (!stations.empty()) {
        int idx = -1;
        bool isNum = pl.length() > 0;
        for (size_t i = 0; i < pl.length(); ++i) if (!isDigit(pl[i])) { isNum = false; break; }
        if (isNum) {
          idx = constrain(pl.toInt(), 0, (int)stations.size() - 1);
        } else {
          for (int i = 0; i < (int)stations.size(); ++i) {
            String nm = stations[i].name; nm.toLowerCase();
            if (nm.indexOf(plLo) >= 0) { idx = i; break; }
          }
        }
        if (idx >= 0) {
          if (uiState == STATE_STANDBY) exitStandby();
          if (activeMode != MODE_RADIO) switchMode(MODE_RADIO);
          playStation(idx);
          scheduleAmpOn(AMP_ON_DELAY_MS);
        }
      }
    }
    syncMqttState(true);
  }
}

void loadDlnaSettings() {
  prefs.begin("dlna", true);
  bool en = prefs.getBool("dmrEn", false);
  prefs.end();
  uint64_t mac = ESP.getEfuseMac();
  char uBuf[48];
  snprintf(uBuf, sizeof(uBuf), "winegret-esp32s3-%06x", (unsigned int)((mac >> 24) & 0xFFFFFF));
  dlnaMgr.begin(uBuf);
  dlnaMgr.setDmrEnabled(en);
}

void saveDlnaSettings() {
  prefs.begin("dlna", false);
  prefs.putBool("dmrEn", dlnaMgr.dmrEnabled);
  prefs.end();
}

void serviceDlnaCommands() {
  DlnaDmrCmd c;
  while (dlnaMgr.popDmrCmd(c)) {
    noteUserActivity();
    if (c.act == DLNA_ACT_PLAY_URL) {
      if (uiState == STATE_STANDBY) exitStandby();
      activeMode = MODE_RADIO;
      uiState = STATE_RADIO;
      audioPaused = false;
      cancelCoverArt();
      streamStationName = "DLNA";
      streamRawTitle = c.title.length() ? c.title : "DLNA поток";
      trackArtist = "DLNA";
      trackName = streamRawTitle;
      audio.stopSong();
      audio.connecttohost(c.url.c_str());
      if (c.coverUrl.startsWith("http://") || c.coverUrl.startsWith("https://")) {
        requestCoverArt("DLNA", streamRawTitle, c.coverUrl);
      }
      scheduleAmpOn(AMP_ON_DELAY_MS);
      needFullRedraw = true;
    } else if (c.act == DLNA_ACT_PLAY) {
      if (uiState == STATE_STANDBY) exitStandby();
      if (audioPaused) togglePlaybackPause();
    } else if (c.act == DLNA_ACT_PAUSE) {
      if (uiState != STATE_STANDBY && !audioPaused) togglePlaybackPause();
    } else if (c.act == DLNA_ACT_STOP) {
      audio.stopSong();
      audioPaused = true;
      needFullRedraw = true;
    } else if (c.act == DLNA_ACT_VOLUME && c.volPct >= 0) {
      volume = constrain((int)lroundf(c.volPct * 21.0f / 100.0f), 0, 21);
      audio.setVolume(volume);
      applyEqualizerSettings();
      needFullRedraw = true;
    }
  }
}

void serviceTouchInput() {
  if (tft.isHeadless || pinCfg.touchType == TOUCH_TYPE_NONE) return;
  if (touchCalPending) {
    touchCalPending = false;
    bool ok = touchInput.runCalibration4Pt(canvas);
    showToast(ok ? "Тач откалиброван!" : "Калибровка отменена", ok);
    needFullRedraw = true;
    return;
  }
  TouchEvent ev = touchInput.poll(tftRotate180);
  if (ev.type == TOUCH_EV_NONE) return;

  // Пробуждение из Standby или заставки/затемнения
  if (uiState == STATE_STANDBY) { exitStandby(); return; }
  if (isScreenDimmed) { noteUserActivity(); needFullRedraw = true; return; }
  noteUserActivity();

  // Прямой тап по плитке выбора источников 3x3
  if (uiState == STATE_SOURCE_MENU && ev.type == TOUCH_EV_TAP) {
    int col = constrain(ev.x / 107, 0, 2);
    int row = constrain((ev.y - 24) / 72, 0, 2);
    int idx = row * 3 + col;
    if (idx >= 0 && idx < 10 && sourceEnabled[idx]) {
      switchMode((AppMode)idx);
      scheduleAmpOn(AMP_ON_DELAY_MS);
      needFullRedraw = true;
    }
    return;
  }

  if (uiState == STATE_TV) {
    if (ev.type == TOUCH_EV_SWIPE_LEFT) {
      tvStepItem(+1);
    } else if (ev.type == TOUCH_EV_SWIPE_RIGHT) {
      tvStepItem(-1);
    } else if (ev.type == TOUCH_EV_SWIPE_UP) {
      volume = constrain(volume + 2, 0, 21);
      audio.setVolume(volume); applyEqualizerSettings();
      tvOsdUntilMs = millis() + 3500UL;
      needFullRedraw = true;
    } else if (ev.type == TOUCH_EV_SWIPE_DOWN) {
      volume = constrain(volume - 2, 0, 21);
      audio.setVolume(volume); applyEqualizerSettings();
      tvOsdUntilMs = millis() + 3500UL;
      needFullRedraw = true;
    } else if (ev.type == TOUCH_EV_TAP) {
      if ((long)(millis() - tvOsdUntilMs) < 0) tvOsdUntilMs = 0;
      else tvOsdUntilMs = millis() + 4000UL;
      needFullRedraw = true;
    } else if (ev.type == TOUCH_EV_DOUBLE_TAP) {
      tvMenuShowFiles = iptvSource.localFileMode;
      tvMenuCursor = tvMenuShowFiles ? (2 + max(0, localVideoIndex)) : (1 + max(0, iptvSource.currentIndex));
      uiState = STATE_TV_MENU;
      menuLastActivity = millis();
      needFullRedraw = true;
    } else if (ev.type == TOUCH_EV_LONG_PRESS) {
      exitTvMode();
    }
    return;
  }
  if (uiState == STATE_TV_MENU) {
    if (ev.type == TOUCH_EV_SWIPE_UP) irInjectDownSteps += 1;
    else if (ev.type == TOUCH_EV_SWIPE_DOWN) irInjectUpSteps += 1;
    else if (ev.type == TOUCH_EV_TAP) irInjectOkEv = BTN_SHORT;
    else if (ev.type == TOUCH_EV_LONG_PRESS) irInjectOkEv = BTN_LONG;
    return;
  }

  bool isPlayback = (uiState == STATE_RADIO || uiState == STATE_MP3 || uiState == STATE_YANDEX ||
                     uiState == STATE_MAILRU || uiState == STATE_PODCAST || uiState == STATE_BOOK ||
                     uiState == STATE_LBOOK || uiState == STATE_STAROE || uiState == STATE_TORRENT || uiState == STATE_MDS);
  if (isPlayback) {
    if (ev.type == TOUCH_EV_SWIPE_LEFT) {
      if (activeMode == MODE_PODCAST && podcastSource.getEpisodeCount() > 0) {
        int n = (podcastSource.getCurrentIndex() + 1) % (int)podcastSource.getEpisodeCount();
        if (podcastSource.setEpisode((size_t)n)) podcastPlayCurrentEpisode(0);
      } else if (activeMode == MODE_BOOK && bookSource.getChapterCount() > 0) {
        int n = constrain(bookSource.getCurrentIndex() + 1, 0, (int)bookSource.getChapterCount() - 1);
        if (bookSource.setChapter((size_t)n)) bookPlayCurrentChapter(0);
      } else if (activeMode == MODE_LBOOK && lbookSource.getChapterCount() > 0) {
        int n = constrain(lbookSource.getCurrentIndex() + 1, 0, (int)lbookSource.getChapterCount() - 1);
        if (lbookSource.setChapter((size_t)n)) lbookPlayCurrentChapter(0);
      } else if (activeMode == MODE_TORRENT && !torrSource.tracks.empty()) {
        torrPlayTrack((torrSource.activeTrackIdx + 1) % (int)torrSource.tracks.size());
      } else if (activeMode == MODE_MDS) {
        mdsStepTrack(+1);
      } else {
        irDoSkip(1);
      }
    } else if (ev.type == TOUCH_EV_SWIPE_RIGHT) {
      if (activeMode == MODE_PODCAST && podcastSource.getEpisodeCount() > 0) {
        int n = (podcastSource.getCurrentIndex() - 1 + (int)podcastSource.getEpisodeCount()) % (int)podcastSource.getEpisodeCount();
        if (podcastSource.setEpisode((size_t)n)) podcastPlayCurrentEpisode(0);
      } else if (activeMode == MODE_BOOK && bookSource.getChapterCount() > 0) {
        int n = constrain(bookSource.getCurrentIndex() - 1, 0, (int)bookSource.getChapterCount() - 1);
        if (bookSource.setChapter((size_t)n)) bookPlayCurrentChapter(0);
      } else if (activeMode == MODE_LBOOK && lbookSource.getChapterCount() > 0) {
        int n = constrain(lbookSource.getCurrentIndex() - 1, 0, (int)lbookSource.getChapterCount() - 1);
        if (lbookSource.setChapter((size_t)n)) lbookPlayCurrentChapter(0);
      } else if (activeMode == MODE_TORRENT && !torrSource.tracks.empty()) {
        torrPlayTrack((torrSource.activeTrackIdx - 1 + (int)torrSource.tracks.size()) % (int)torrSource.tracks.size());
      } else if (activeMode == MODE_MDS) {
        mdsStepTrack(-1);
      } else {
        irDoSkip(-1);
      }
    } else if (ev.type == TOUCH_EV_SWIPE_UP) {
      volume = constrain(volume + 2, 0, 21);
      audio.setVolume(volume); applyEqualizerSettings(); needFullRedraw = true;
    } else if (ev.type == TOUCH_EV_SWIPE_DOWN) {
      volume = constrain(volume - 2, 0, 21);
      audio.setVolume(volume); applyEqualizerSettings(); needFullRedraw = true;
    } else if (ev.type == TOUCH_EV_TAP) {
      togglePlaybackPause();
    } else if (ev.type == TOUCH_EV_DOUBLE_TAP) {
      irInjectOkEv = BTN_SHORT;
    } else if (ev.type == TOUCH_EV_LONG_PRESS) {
      uiState = STATE_SOURCE_MENU;
      sourceMenuCursor = (int)activeMode;
      menuLastActivity = millis();
      needFullRedraw = true;
    }
  } else {
    // Списки и меню
    if (ev.type == TOUCH_EV_SWIPE_UP) irInjectDownSteps += 2;
    else if (ev.type == TOUCH_EV_SWIPE_DOWN) irInjectUpSteps += 2;
    else if (ev.type == TOUCH_EV_SWIPE_RIGHT) irDoBack();
    else if (ev.type == TOUCH_EV_TAP) irInjectOkEv = BTN_SHORT;
    else if (ev.type == TOUCH_EV_LONG_PRESS) irDoBack();
  }
}

static int32_t civilDaysFromYmd(int y, int m, int d) {
  y -= (m <= 2);
  const int era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = (unsigned)(y - era * 400);
  const unsigned doy = (153U * (unsigned)(m + (m > 2 ? -3 : 9)) + 2U) / 5U + (unsigned)d - 1U;
  const unsigned doe = yoe * 365U + yoe / 4U - yoe / 100U + doy;
  return (int32_t)(era * 146097 + (int)doe - 719468);
}

// Возвращает true и время (outH:outM), если будильник должен сработать в календарный день curDay (dow: 0=Пн..6=Вс)
static bool alarmTimeForDay(const AlarmSlot& a, int32_t curDay, uint8_t dow, uint8_t& outH, uint8_t& outM) {
  if (a.schedMode == 1) {
    int w1 = max(1, (int)a.workDays);
    int o1 = max(0, (int)a.offDays);
    int w2 = (int)a.shift2Days;
    int o2 = (w2 > 0) ? max(0, (int)a.off2Days) : 0;
    int cycle = w1 + o1 + w2 + o2;
    if (cycle <= 0) return false;
    int32_t diff = curDay - (int32_t)a.startDay;
    int pos = (int)(((diff % cycle) + cycle) % cycle);
    if (pos < w1) { outH = a.hour; outM = a.minute; return true; }
    if (pos < w1 + o1) return false;
    if (w2 > 0 && pos < w1 + o1 + w2) { outH = a.hour2; outM = a.minute2; return true; }
    return false;
  }
  if (a.daysMask != 0 && !(a.daysMask & (1U << dow))) return false;
  outH = a.hour;
  outM = a.minute;
  return true;
}

String formatNextAlarmShort() {
  if (alarmSnoozeUntilMs > 0) return "БУД: ОТЛОЖЕН";
  struct tm t;
  bool hasT = getFastLocalTime(&t);
  if (!hasT) {
    for (int i = 0; i < 2; ++i) {
      if (!alarms[i].enabled) continue;
      char buf[20];
      snprintf(buf, sizeof(buf), "БУД %02u:%02u", alarms[i].hour, alarms[i].minute);
      return String(buf);
    }
    return "";
  }
  const int32_t today = civilDaysFromYmd(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
  const uint8_t todayDow = (t.tm_wday == 0) ? 6 : (uint8_t)(t.tm_wday - 1);
  const int nowMin = t.tm_hour * 60 + t.tm_min;
  int bestDelta = 999999;
  uint8_t bestH = 0, bestM = 0;
  for (int i = 0; i < 2; ++i) {
    if (!alarms[i].enabled) continue;
    for (int dayOff = 0; dayOff < 15; ++dayOff) {
      uint8_t h = 0, m = 0;
      uint8_t dow = (uint8_t)((todayDow + dayOff) % 7);
      if (!alarmTimeForDay(alarms[i], today + dayOff, dow, h, m)) continue;
      int delta = dayOff * 1440 + (h * 60 + m) - nowMin;
      if (delta <= 0) continue;
      if (delta < bestDelta) { bestDelta = delta; bestH = h; bestM = m; }
      break;
    }
  }
  if (bestDelta >= 999999) return "";
  char buf[20];
  snprintf(buf, sizeof(buf), "БУД %02u:%02u", bestH, bestM);
  return String(buf);
}

static void triggerAlarm(int slotIdx) {
  if (slotIdx < 0 || slotIdx > 1) return;
  const AlarmSlot& a = alarms[slotIdx];
  alarmRinging        = true;
  alarmActiveSlot     = slotIdx;
  alarmStartedMs      = millis();
  alarmSnoozeUntilMs  = 0;
  alarmSnoozeSlot     = -1;
  alarmTargetVol      = constrain((int)a.volume, 1, 21);
  alarmFadeSec        = a.fadeSec;
  alarmAutoStopMin    = a.autoStopMin;
  alarmFallbackActive = false;

  // Разовый будильник выключаем после срабатывания (только в режиме дней недели)
  if (a.schedMode == 0 && a.daysMask == 0) {
    alarms[slotIdx].enabled = false;
    saveAlarmSettings();
  }

  noteUserActivity();
  if (uiState == STATE_STANDBY) {
    saveStandbySettings(false);
    isScreenDimmed = false;
    tft.setBrightness(activeBrightness);
  }
  volume = (alarmFadeSec > 0) ? 1 : (int)alarmTargetVol;
  audio.setVolume(volume);
  applyEqualizerSettings();
  scheduleAmpOn(AMP_ON_DELAY_MS);

  bool started = false;
  if (a.source == 2) {
    if (!localMounted()) { if (activeLocalUsb) mountAndScanUSB(); else mountAndScanSD(); }
    if (localMounted()) { enterMp3Mode(); started = !mp3Tracks.empty(); }
  } else if (WiFi.status() == WL_CONNECTED && !stations.empty()) {
    int stIdx = (a.source == 1 && a.stationIdx < stations.size()) ? (int)a.stationIdx : currentStation;
    playStation(stIdx);
    started = true;
  }
  if (!started) {
    uiState = STATE_RADIO;
    startAlarmFallbackAudio();
  }
  showToast("БУДИЛЬНИК! OK:отложить", true);
  needFullRedraw = true;
}

void snoozeActiveAlarm() {
  if (!alarmRinging) return;
  int slot = (alarmActiveSlot >= 0 && alarmActiveSlot <= 1) ? alarmActiveSlot : 0;
  uint8_t sn = constrain(alarms[slot].snoozeMin, (uint8_t)1, (uint8_t)30);
  alarmRinging        = false;
  alarmFallbackActive = false;
  alarmSnoozeSlot     = slot;
  alarmSnoozeUntilMs  = millis() + (unsigned long)sn * 60000UL;
  enterStandby();
  showToast("Отложено на " + String(sn) + " мин", true);
}

void dismissActiveAlarm() {
  bool wasFallback = alarmFallbackActive;
  alarmRinging        = false;
  alarmActiveSlot     = -1;
  alarmSnoozeUntilMs  = 0;
  alarmSnoozeSlot     = -1;
  alarmFallbackActive = false;
  if (wasFallback) {
    audio.stopSong();
    enterStandby();
  }
  showToast("Будильник выключен", true);
  needFullRedraw = true;
}

void serviceAlarms() {
  const unsigned long nowMs = millis();
  if (alarmSnoozeUntilMs > 0 && (long)(nowMs - alarmSnoozeUntilMs) >= 0) {
    int slot = (alarmSnoozeSlot >= 0 && alarmSnoozeSlot <= 1) ? alarmSnoozeSlot : 0;
    alarmSnoozeUntilMs = 0;
    triggerAlarm(slot);
    return;
  }
  struct tm t;
  if (getFastLocalTime(&t)) {
    const uint8_t dow = (t.tm_wday == 0) ? 6 : (uint8_t)(t.tm_wday - 1); // 0=Пн..6=Вс
    const int32_t curDay = civilDaysFromYmd(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
    const uint32_t key = (uint32_t)t.tm_yday * 1440UL + (uint32_t)t.tm_hour * 60UL + (uint32_t)t.tm_min;
    for (int i = 0; i < 2; ++i) {
      if (!alarms[i].enabled) continue;
      uint8_t trgH = 0, trgM = 0;
      if (!alarmTimeForDay(alarms[i], curDay, dow, trgH, trgM)) continue;
      if (trgH != t.tm_hour || trgM != t.tm_min) continue;
      if (alarmLastTriggerKey[i] == key) continue;
      alarmLastTriggerKey[i] = key;
      triggerAlarm(i);
      break;
    }
  }
  if (!alarmRinging) return;
  const unsigned long elMs = nowMs - alarmStartedMs;
  // Плавное нарастание громкости (Fade-in)
  if (alarmFadeSec > 0 && volume < (int)alarmTargetVol) {
    static unsigned long lastFadeStepMs = 0;
    if (nowMs - lastFadeStepMs >= 500UL) {
      lastFadeStepMs = nowMs;
      float frac = constrain((float)elMs / ((float)alarmFadeSec * 1000.0f), 0.0f, 1.0f);
      int wantVol = max(1, (int)lroundf(1.0f + frac * (float)(alarmTargetVol - 1)));
      if (wantVol != volume) {
        volume = wantVol;
        audio.setVolume(volume);
        applyEqualizerSettings();
      }
    }
  }
  // Офлайн-фоллбек: если поток не пошёл за 10 секунд — включаем локальный сигнал I2S
  if (!alarmFallbackActive && elMs >= 10000UL && (!audio.isRunning() || audio.inBufferFilled() == 0)) {
    startAlarmFallbackAudio();
  }
  if (alarmFallbackActive && !audio.isRunning() && (nowMs - alarmLastChimeReplayMs >= 1200UL)) {
    startAlarmFallbackAudio();
  }
  // Автостоп будильника, если никто не выключил
  if (alarmAutoStopMin > 0 && elMs >= (unsigned long)alarmAutoStopMin * 60000UL) {
    alarmRinging = false;
    alarmFallbackActive = false;
    enterStandby();
  }
}

void drawAlarmScreen() {
  drawThemeBg(THEME_RADIO);
  canvas.setTextDatum(MC_DATUM);
  setRussianFont(16);
  canvas.setTextColor(COL_CREAM);
  canvas.drawString("Будильник", 160, 17);
  canvas.setTextDatum(TL_DATUM);
  canvas.drawFastHLine(8, 34, 304, COL_DIVIDER);
  alarmMenuCursor = constrain(alarmMenuCursor, 0, 5);
  char t0[16], t1[16];
  snprintf(t0, sizeof(t0), "%02u:%02u", alarms[0].hour, alarms[0].minute);
  snprintf(t1, sizeof(t1), "%02u:%02u", alarms[1].hour, alarms[1].minute);
  const char* labels[6] = {
    "Будильник 1", "Время 1", "Будильник 2", "Время 2", "Громкость 1", "Назад"
  };
  for (int i = 0; i < 6; ++i) {
    int y = 38 + i * 28;
    bool sel = (i == alarmMenuCursor);
    bool editing = sel && (alarmEditField > 0);
    if (sel) {
      canvas.fillRoundRect(8, y, 304, 26, 5, editing ? 0x2343 : 0x2C77);
      canvas.drawRoundRect(8, y, 304, 26, 5, editing ? 0xFE60 : 0x67F0);
    }
    canvas.setTextDatum(ML_DATUM);
    setRussianFont(16);
    canvas.setTextColor(sel ? TFT_WHITE : COL_ICE);
    canvas.drawString(labels[i], 18, y + 13);
    if (i == 0 || i == 2) {
      drawToggleSwitch(263, y + 3, alarms[i == 0 ? 0 : 1].enabled, sel);
    } else if (i == 1 || i == 3) {
      canvas.setTextDatum(MR_DATUM);
      canvas.setTextColor(editing ? 0xFE60 : (sel ? TFT_WHITE : 0x9DFB));
      String val = (i == 1) ? String(t0) : String(t1);
      if (editing) val += (alarmEditField == 1) ? " [Ч]" : " [М]";
      canvas.drawString(val, 302, y + 13);
    } else if (i == 4) {
      canvas.setTextDatum(MR_DATUM);
      canvas.setTextColor(editing ? 0xFE60 : (sel ? TFT_WHITE : 0x9DFB));
      canvas.drawString(String((alarms[0].volume * 100 + 10) / 21) + "%", 302, y + 13);
    }
  }
  canvas.setTextDatum(TL_DATUM);
  setRussianFont(12);
  canvas.setTextColor(0x7BEF);
  canvas.drawString(alarmEditField ? "Вращение: изменить  Нажатие: далее" : "Дни/источник — в веб-настройках", 10, 216);
}
void loadStandbySettings() {
prefs.begin("power", true);
standbyOnBoot = prefs.getBool("standby", false);
prefs.end();
}
void saveStandbySettings(bool standby) {
prefs.begin("power", false);
prefs.putBool("standby", standby);
prefs.end();
standbyOnBoot = standby;
}
void serviceStandbyLed() {
if (!standbyLedPwmReady || pinCfg.ledPin < 0) return;
static int lastLedDuty = -1;
static unsigned long lastLedMs = 0;
uint8_t duty = 0;
if (uiState == STATE_STANDBY) {
  const unsigned long now = millis();
  if (now - lastLedMs < 20UL && lastLedDuty >= 0) return;
  lastLedMs = now;
  float phase = (float)(now % STANDBY_LED_BREATH_PERIOD_MS) /
                (float)STANDBY_LED_BREATH_PERIOD_MS;
  duty = (uint8_t)(127.5f - 127.5f * cosf(phase * 6.2831853f));
}
#if !STANDBY_LED_ACTIVE_HIGH
duty = 255 - duty;
#endif
if ((int)duty != lastLedDuty) {
  lastLedDuty = (int)duty;
  ledcWrite(pinCfg.ledPin, duty);
}
}
void loadStartupSettings() {
  prefs.begin("startup", true);
  startupMode = prefs.getUChar("mode", 0);
  prefs.end();
  startupMode = constrain(startupMode, 0, 1);
}
void saveStartupSettings() {
  prefs.begin("startup", false);
  prefs.putUChar("mode", (uint8_t)constrain(startupMode, 0, 1));
  prefs.end();
}
void loadLastPlaybackState() {
  prefs.begin("lastplay", true);
  lastPlaybackValid = prefs.getBool("valid", false);
  lastPlayedMode = (AppMode)constrain((int)prefs.getUChar("mode", (uint8_t)MODE_RADIO), 0, (int)MODE_MDS);
  uint32_t lastStaroeId = prefs.getUInt("srId", 0);
  if (lastStaroeId > 0) {
    staroeSource.playingArchive = true;
    staroeSource.activeArchId   = lastStaroeId;
  }
  lastRadioUrl = prefs.getString("rUrl", "");
  lastLocalTrackPath = prefs.getString("locTrk", "");
  lastLocalQueuePath = prefs.getString("locPath", "/");
  lastLocalQueueTitle = prefs.getString("locTitle", "");
  lastLocalIndex = prefs.getInt("locIdx", 0);
  lastLocalUsb = prefs.getBool("locUsb", false);
  lastLocalShuffle = prefs.getBool("locRnd", false);
  lastLocalMix = prefs.getBool("locMix", false);
  lastYmTrackId = prefs.getString("ymId", "");
  lastYmSourceIndex = prefs.getInt("ymSrc", 0);
  lastYmShuffle = prefs.getBool("ymRnd", false);
  lastMrTrackWeblink = prefs.getString("mrTrk", "");
  lastMrPlayWeblink = prefs.getString("mrPath", "");
  lastMrPlayTitle = prefs.getString("mrTitle", "");
  lastMrShuffle = prefs.getBool("mrRnd", false);
  lastMrMix = prefs.getBool("mrMix", false);
  prefs.end();
  lastLocalIndex = max(0, lastLocalIndex);
  lastYmSourceIndex = max(0, lastYmSourceIndex);
  if (lastLocalQueuePath.length() == 0) lastLocalQueuePath = "/";
}
static void saveLastPlaybackCommon(AppMode mode) {
  lastPlaybackValid = true;
  lastPlayedMode = mode;
  prefs.begin("lastplay", false);
  prefs.putBool("valid", true);
  prefs.putUChar("mode", (uint8_t)mode);
  if (mode == MODE_STAROE) prefs.putUInt("srId", staroeSource.playingArchive ? staroeSource.activeArchId : 0);
  prefs.end();
}
void saveLastRadioPlayback() {
  if (currentStation < 0 || currentStation >= (int)stations.size()) return;
  lastRadioUrl = stations[currentStation].url;
  saveLastPlaybackCommon(MODE_RADIO);
  prefs.begin("lastplay", false);
  prefs.putString("rUrl", lastRadioUrl);
  prefs.end();
}
void saveLastLocalPlayback() {
  if (currentMp3 < 0 || currentMp3 >= (int)mp3Tracks.size()) return;
  lastLocalTrackPath = mp3Tracks[currentMp3].path;
  lastLocalQueuePath = sdPlayPath.length() ? sdPlayPath : "/";
  lastLocalQueueTitle = sdPlayTitle;
  lastLocalIndex = currentMp3;
  lastLocalUsb = activeLocalUsb;
  lastLocalShuffle = sdShuffle;
  lastLocalMix = sdPlayIsMix;
  saveLastPlaybackCommon(MODE_MP3);
  prefs.begin("lastplay", false);
  prefs.putString("locTrk", lastLocalTrackPath);
  prefs.putString("locPath", lastLocalQueuePath);
  prefs.putString("locTitle", lastLocalQueueTitle);
  prefs.putInt("locIdx", lastLocalIndex);
  prefs.putBool("locUsb", lastLocalUsb);
  prefs.putBool("locRnd", lastLocalShuffle);
  prefs.putBool("locMix", lastLocalMix);
  prefs.end();
}
void saveLastYandexPlayback(const String& trackId, int sourceIdx, bool shuffle) {
  if (trackId.length() == 0) return;
  lastYmTrackId = trackId;
  lastYmSourceIndex = max(0, sourceIdx);
  lastYmShuffle = shuffle;
  saveLastPlaybackCommon(MODE_YANDEX);
  prefs.begin("lastplay", false);
  prefs.putString("ymId", lastYmTrackId);
  prefs.putInt("ymSrc", lastYmSourceIndex);
  prefs.putBool("ymRnd", lastYmShuffle);
  prefs.end();
}
void saveLastMailruPlayback(const String& trackWl, const String& playWl, const String& playTitle, bool shuffle, bool mix) {
  if (trackWl.length() == 0) return;
  lastMrTrackWeblink = trackWl;
  lastMrPlayWeblink = playWl;
  lastMrPlayTitle = playTitle;
  lastMrShuffle = shuffle;
  lastMrMix = mix;
  saveLastPlaybackCommon(MODE_MAILRU);
  prefs.begin("lastplay", false);
  prefs.putString("mrTrk", lastMrTrackWeblink);
  prefs.putString("mrPath", lastMrPlayWeblink);
  prefs.putString("mrTitle", lastMrPlayTitle);
  prefs.putBool("mrRnd", lastMrShuffle);
  prefs.putBool("mrMix", lastMrMix);
  prefs.end();
}
bool restoreLastLocalPlayback() {
  activeLocalUsb = lastLocalUsb;
  activeMode = MODE_MP3;
  if (!localMounted()) {
    if (activeLocalUsb) startupLocalRestorePending = true;
    return false;
  }
  mp3Tracks.clear();
  sdBrowseIsFavs = (lastLocalQueuePath == "__favs__");
  if (sdBrowseIsFavs) {
    mp3Tracks = localFavs();
    if (lastLocalShuffle && mp3Tracks.size() > 1) shuffleMp3Tracks(mp3Tracks);
  } else if (lastLocalMix) {
    std::vector<Mp3Track> collected;
    collected.reserve(256);
    bool hadSubfolders = false;
    String rootPath = lastLocalQueuePath.length() ? lastLocalQueuePath : "/";
    collectSdRecursive(rootPath, 0, collected, hadSubfolders);
    mp3Tracks = std::move(collected);
    if (lastLocalShuffle || lastLocalMix) shuffleMp3Tracks(mp3Tracks);
    openSdDirectory(rootPath);
  } else {
    String rootPath = lastLocalQueuePath.length() ? lastLocalQueuePath : "/";
    openSdDirectory(rootPath);
    mp3Tracks = sdBrowseTracks;
  }
  if (mp3Tracks.empty()) {
    openSdDirectory("/");
    mp3Tracks = sdBrowseTracks;
    sdPlayPath = "/";
    sdPlayTitle = localStorageName();
    sdPlayIsMix = false;
    sdShuffle = false;
  } else {
    sdPlayPath = lastLocalQueuePath;
    sdPlayTitle = lastLocalQueueTitle.length() ? lastLocalQueueTitle : localStorageName();
    sdPlayIsMix = lastLocalMix;
    sdShuffle = lastLocalShuffle;
  }
  if (mp3Tracks.empty()) {
    startupLocalRestorePending = false;
    return false;
  }
  int idx = constrain(lastLocalIndex, 0, (int)mp3Tracks.size() - 1);
  if (lastLocalTrackPath.length() > 0) {
    for (int i = 0; i < (int)mp3Tracks.size(); ++i) {
      if (mp3Tracks[i].path == lastLocalTrackPath) { idx = i; break; }
    }
  }
  startupLocalRestorePending = false;
  localModeStartPending = false;
  playMp3Track(idx);
  return true;
}

void persistCurrentMailruPlayback() {
  String trackWl, playWl, playTitle;
  bool shuffle = false, mix = false;
  if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
  if (mrTrackIdx >= 0 && mrTrackIdx < (int)mr.playCount()) {
    trackWl = String(mr.playTracks.weblinkCStr(mrTrackIdx));
  }
  playWl = mr.playWeblink;
  playTitle = mr.playTitle;
  shuffle = mrShuffle;
  mix = mr.playIsMix;
  if (netMutex) xSemaphoreGive(netMutex);
  if (trackWl.length() > 0) saveLastMailruPlayback(trackWl, playWl, playTitle, shuffle, mix);
}

int normalizeScreenDimSeconds(int seconds) {
static const int options[] = {30, 60, 120, 180, 240, 300, 360, 420, 480, 540, 600};
int closest = options[0];
int closestDistance = abs(seconds - closest);
for (size_t i = 1; i < sizeof(options) / sizeof(options[0]); ++i) {
  const int distance = abs(seconds - options[i]);
  if (distance < closestDistance) {
    closest = options[i];
    closestDistance = distance;
  }
}
return closest;
}
int normalizeScreensaverSeconds(int seconds) {
static const int options[] = {10, 30, 60, 300};
int closest = options[0];
int closestDistance = abs(seconds - closest);
for (size_t i = 1; i < sizeof(options) / sizeof(options[0]); ++i) {
  const int distance = abs(seconds - options[i]);
  if (distance < closestDistance) {
    closest = options[i];
    closestDistance = distance;
  }
}
return closest;
}
const char* screenDimModeName(int mode) {
static const char* const names[] = {
  "Катушка", "Spectrum", "Винил", "Dual VU", "Outrun",
  "Outrun Drive", "Outrun: Smoke", "Outrun Natural",
  "Rainy Balcony", "Boombox Room", "Pixel Campfire",
  "Обложка + VU", "Случайно (2 мин)", "Затемнение", "Выкл.",
  "Часы + обложка"
};
return names[constrain(mode, SCREEN_DIM_REEL, SCREEN_DIM_FLOAT_CLOCK)];
}
int screenDimTimeoutIndex(int seconds) {
seconds = normalizeScreenDimSeconds(seconds);
return (seconds / 60) == 0 ? 0 : (seconds / 60);
}
int screenDimTimeoutValue(int option) {
static const int options[] = {30, 60, 120, 180, 240, 300, 360, 420, 480, 540, 600};
return options[constrain(option, 0, (int)(sizeof(options) / sizeof(options[0])) - 1)];
}
String screenDimTimeoutName(int seconds) {
seconds = normalizeScreenDimSeconds(seconds);
if (seconds == 30) return "30 секунд";
if (seconds == 60) return "1 минута";
return String(seconds / 60) + " мин";
}
int screensaverTimeoutIndex(int seconds) {
seconds = normalizeScreensaverSeconds(seconds);
if (seconds == 30) return 1;
if (seconds == 60) return 2;
if (seconds == 300) return 3;
return 0;
}
int screensaverTimeoutValue(int option) {
static const int options[] = {10, 30, 60, 300};
return options[constrain(option, 0, 3)];
}
String screensaverTimeoutName(int seconds) {
seconds = normalizeScreensaverSeconds(seconds);
if (seconds == 10) return "10 секунд";
if (seconds == 30) return "30 секунд";
if (seconds == 60) return "1 минута";
return "5 минут";
}
bool isScreensaverModeSupported(int mode) {
return (mode >= SCREEN_DIM_REEL && mode <= SCREEN_DIM_RANDOM) || mode == SCREEN_DIM_FLOAT_CLOCK;
}
uint8_t activeScreensaverMode() {
const int source = constrain((int)activeMode, (int)MODE_RADIO, (int)MODE_MDS);
return sourceScreensaverMode[source];
}
int screenDimDropdownOptionCount() {
switch (screenDimDropdownKind) {
  case SCREEN_DIM_DROPDOWN_DIM_TIMER: return 11;
  case SCREEN_DIM_DROPDOWN_SAVER_TIMER: return 4;
  case SCREEN_DIM_DROPDOWN_SOURCE: return 5;
  case SCREEN_DIM_DROPDOWN_STYLE: return SCREEN_DIM_RANDOM + 2;
  default: return 1;
}
}
String screenDimDropdownOptionName(int option) {
switch (screenDimDropdownKind) {
  case SCREEN_DIM_DROPDOWN_DIM_TIMER:
    return screenDimTimeoutName(screenDimTimeoutValue(option));
  case SCREEN_DIM_DROPDOWN_SAVER_TIMER:
    return screensaverTimeoutName(screensaverTimeoutValue(option));
  case SCREEN_DIM_DROPDOWN_SOURCE: {
    static const char* const names[] = {"Радио", "Яндекс", "Mail.ru", "microSD", "USB"};
    return names[constrain(option, 0, 4)];
  }
  case SCREEN_DIM_DROPDOWN_STYLE:
    return screenDimModeName(option == (SCREEN_DIM_RANDOM + 1) ? SCREEN_DIM_FLOAT_CLOCK : option);
  default:
    return "";
}
}
void loadScreenDimSettings() {
prefs.begin("screendim", true);
const bool legacyEnabled = prefs.getBool("enabled", false);
const uint8_t storedMode = prefs.getUChar("mode", 0);
const uint8_t modeVersion = prefs.getUChar("modever", 0);
const uint8_t configVersion = prefs.getUChar("cfgver", 0);
const int legacySeconds = prefs.getUShort("secs", 10);
screenDimSettingsNeedsMigration = (configVersion < 1);
int oldMode = SCREEN_DIM_OFF;
if (modeVersion >= 2) {
  if (modeVersion >= 3) {
    oldMode = constrain((int)storedMode, SCREEN_DIM_REEL, SCREEN_DIM_OFF);
  } else if (storedMode == 0) {
    oldMode = SCREEN_DIM_REEL;
  } else if (storedMode == 1) {
    oldMode = SCREEN_DIM_SPECTRUM;
  } else if (storedMode == 2) {
    oldMode = SCREEN_DIM_TURNTABLE;
  } else if (storedMode == 3) {
    oldMode = SCREEN_DIM_TURNTABLE;
  } else if (storedMode == 4) {
    oldMode = SCREEN_DIM_DUAL_VU;
  } else if (storedMode == 5) {
    oldMode = SCREEN_DIM_OUTRUN;
  } else if (storedMode == 6) {
    oldMode = SCREEN_DIM_COVER_ART;
  } else if (storedMode == 7) {
    oldMode = SCREEN_DIM_RANDOM;
  } else if (storedMode == 8) {
    oldMode = SCREEN_DIM_ONLY;
  } else if (storedMode == 9) {
    oldMode = SCREEN_DIM_OFF;
  } else {
    oldMode = SCREEN_DIM_OFF;
  }
} else if (!legacyEnabled) {
  oldMode = SCREEN_DIM_OFF;
} else if (storedMode == 1) {
  oldMode = SCREEN_DIM_SPECTRUM;
} else if (storedMode == 2) {
  oldMode = SCREEN_DIM_REEL;
} else {
  oldMode = SCREEN_DIM_ONLY;
}
legacyScreensaverMode = isScreensaverModeSupported(oldMode) ? oldMode : SCREEN_DIM_COVER_ART;
if (configVersion >= 1) {
  screenDimEnabled = prefs.getBool("dimOn", false);
  screenDimSeconds = normalizeScreenDimSeconds(prefs.getUShort("dimSec", 30));
  screensaverEnabled = prefs.getBool("savOn", false);
  screensaverSeconds = normalizeScreensaverSeconds(prefs.getUShort("savSec", 10));
} else {
  screenDimEnabled = legacyEnabled && oldMode == SCREEN_DIM_ONLY;
  screensaverEnabled = legacyEnabled && isScreensaverModeSupported(oldMode);
  screenDimSeconds = normalizeScreenDimSeconds(legacySeconds);
  screensaverSeconds = normalizeScreensaverSeconds(legacySeconds);
}
prefs.end();
}
void saveScreenDimSettings() {
screenDimSeconds = normalizeScreenDimSeconds(screenDimSeconds);
screensaverSeconds = normalizeScreensaverSeconds(screensaverSeconds);
prefs.begin("screendim", false);
prefs.putBool("dimOn", screenDimEnabled);
prefs.putUShort("dimSec", (uint16_t)screenDimSeconds);
prefs.putBool("savOn", screensaverEnabled);
prefs.putUShort("savSec", (uint16_t)screensaverSeconds);
prefs.putBool("enabled", screenDimEnabled || screensaverEnabled);
prefs.putUShort("secs", (uint16_t)(screensaverEnabled ? screensaverSeconds : screenDimSeconds));
prefs.putUChar("mode", (uint8_t)(screensaverEnabled ? activeScreensaverMode() :
  (screenDimEnabled ? SCREEN_DIM_ONLY : SCREEN_DIM_OFF)));
prefs.putUChar("modever", 3);
prefs.putUChar("cfgver", 1);
prefs.end();
}
void noteUserActivity() {
lastUserActivityMs = millis();
if (musicSaverActive) {
musicSaverActive = false;
screensaverWakeGuardUntilMs = millis() + 220UL; // первое действие только будит экран
needFullRedraw = true;
}
if (isScreenDimmed || screenDimFadeActive) {
isScreenDimmed = false;
screenDimFadeActive = false;
screenDimFadeStartMs = 0;
tft.setBrightness(activeBrightness);
}
}
void serviceScreenDim() {
if (uiState == STATE_STANDBY) return;
const unsigned long idleMs = millis() - lastUserActivityMs;
if (screensaverEnabled && !musicSaverActive &&
    idleMs >= (unsigned long)screensaverSeconds * 1000UL) {
  musicSaverActive = true;
  lastScreensaverFrameMs = 0;
  if (activeScreensaverMode() == SCREEN_DIM_RANDOM) {
    randomScreensaverSkin = (uint8_t)(esp_random() % (SKIN_COUNT + 1));
    randomScreensaverChangedMs = millis();
  }
  needFullRedraw = true;
}
if (!screensaverEnabled && musicSaverActive) {
  musicSaverActive = false;
  needFullRedraw = true;
}
if (!screenDimEnabled) return;
if (isScreenDimmed || idleMs < (unsigned long)screenDimSeconds * 1000UL) return;
if (!screenDimFadeActive) {
screenDimFadeActive = true;
screenDimFadeStartMs = millis();
}
const unsigned long fadeDurationMs = 1800UL;
const float progress = constrain((float)(millis() - screenDimFadeStartMs) / (float)fadeDurationMs, 0.0f, 1.0f);
const int brightness = (int)lroundf((float)activeBrightness - ((float)activeBrightness - (float)min((int)activeBrightness, (int)DIM_BRIGHT)) * progress);
static int lastAppliedBrightness = -1;
if (brightness != lastAppliedBrightness) {
tft.setBrightness((uint8_t)brightness);
lastAppliedBrightness = brightness;
}
if (progress >= 1.0f) {
isScreenDimmed = true;
screenDimFadeActive = false;
lastAppliedBrightness = -1;
}
}
static bool screensaverWakeGuardActive() {
return screensaverWakeGuardUntilMs != 0 && (long)(screensaverWakeGuardUntilMs - millis()) > 0;
}
void serviceAutoOff() {
if (!autoOffEnabled || uiState == STATE_STANDBY) return;
unsigned long timeoutMs = (unsigned long)autoOffMinutes * 60000UL;
if (millis() - lastUserActivityMs >= timeoutMs) {
isScreenDimmed = false;
enterStandby();
showToast("Автоотключение", false);
needFullRedraw = true;
}
}
void loadSourceSettings() {
prefs.begin("sources", true);
sourceEnabled[0] = prefs.getBool("radio", SOURCE_RADIO_DEFAULT);
sourceEnabled[1] = prefs.getBool("yandex", SOURCE_YANDEX_DEFAULT);
sourceEnabled[2] = prefs.getBool("mailru", SOURCE_MAILRU_DEFAULT);
sourceEnabled[3] = prefs.getBool("sd", SOURCE_SD_DEFAULT);
sourceEnabled[4] = prefs.getBool("usb", SOURCE_USB_DEFAULT);
sourceEnabled[5] = prefs.getBool("book", SOURCE_BOOK_DEFAULT);
sourceEnabled[6] = prefs.getBool("lbook", SOURCE_LBOOK_DEFAULT);
sourceEnabled[7] = prefs.getBool("staroe", true);
sourceEnabled[8] = prefs.getBool("torrent", true);
sourceEnabled[9] = prefs.getBool("mds", true);
sourceSkinId[0] = prefs.getUChar("skinRadio", 0);
sourceSkinId[1] = prefs.getUChar("skinYandex", 0);
sourceSkinId[2] = prefs.getUChar("skinMailru", 0);
sourceSkinId[3] = prefs.getUChar("skinSd", 0);
sourceSkinId[4] = prefs.getUChar("skinUsb", 0);
sourceSkinId[5] = prefs.getUChar("skinBook", 0);
sourceSkinId[6] = prefs.getUChar("skinLbook", 0);
sourceSkinId[7] = prefs.getUChar("skinStaroe", 23);
sourceSkinId[8] = prefs.getUChar("skinTorrent", 0);
sourceSkinId[9] = prefs.getUChar("skinMds", 26);
sourceScreensaverMode[0] = prefs.getUChar("ssRadio", legacyScreensaverMode);
sourceScreensaverMode[1] = prefs.getUChar("ssYandex", legacyScreensaverMode);
sourceScreensaverMode[2] = prefs.getUChar("ssMailru", legacyScreensaverMode);
sourceScreensaverMode[3] = prefs.getUChar("ssSd", legacyScreensaverMode);
sourceScreensaverMode[4] = prefs.getUChar("ssUsb", legacyScreensaverMode);
sourceScreensaverMode[5] = prefs.getUChar("ssBook", legacyScreensaverMode);
sourceScreensaverMode[6] = prefs.getUChar("ssLbook", legacyScreensaverMode);
sourceScreensaverMode[7] = prefs.getUChar("ssStaroe", legacyScreensaverMode);
sourceScreensaverMode[8] = prefs.getUChar("ssTorrent", legacyScreensaverMode);
sourceScreensaverMode[9] = prefs.getUChar("ssMds", legacyScreensaverMode);
sdAutoAdvanceFolder = prefs.getBool("advFolder", false);
ghCheckEnabled = prefs.getBool("ghChk", true);
ghAutoUpdate = prefs.getBool("autoOta", false);
sourceMenuStyle = prefs.getUChar("menuStyle", 0);
if (sourceMenuStyle > 3) sourceMenuStyle = 0;
tftRotate180 = prefs.getBool("tftRot180", false);
tftInvert    = prefs.getBool("tftInvert", pinCfg.tftInvert);
tzInfo       = prefs.getString("tzInfo", TZ_INFO);
if (tzInfo.length() < 3 || tzInfo.length() > 48) tzInfo = TZ_INFO;
activeBrightness = prefs.getUChar("bright", ACTIVE_BRIGHT);
if (activeBrightness < 25) activeBrightness = 25;
applyTftRotation();
tft.invertDisplay(tftInvert);
tft.setBrightness(activeBrightness);
for (int i = 0; i < 10; ++i) {
  if (!isSourceSkinAllowed(sourceSkinId[i], i)) sourceSkinId[i] = (i == 7) ? 23 : ((i == 9) ? 26 : 0);
  if (!isScreensaverModeSupported(sourceScreensaverMode[i])) {
    sourceScreensaverMode[i] = legacyScreensaverMode;
  }
}
prefs.end();
bool any = false;
for (int i = 0; i < 10; ++i) any |= sourceEnabled[i];
if (!any) sourceEnabled[0] = true;
}
void saveSourceSettings() {
prefs.begin("sources", false);
prefs.putBool("radio", sourceEnabled[0]);
prefs.putBool("yandex", sourceEnabled[1]);
prefs.putBool("mailru", sourceEnabled[2]);
prefs.putBool("sd", sourceEnabled[3]);
prefs.putBool("usb", sourceEnabled[4]);
prefs.putBool("book", sourceEnabled[5]);
prefs.putBool("lbook", sourceEnabled[6]);
prefs.putBool("staroe", sourceEnabled[7]);
prefs.putBool("torrent", sourceEnabled[8]);
prefs.putBool("mds", sourceEnabled[9]);
prefs.putUChar("skinRadio", sourceSkinId[0]);
prefs.putUChar("skinYandex", sourceSkinId[1]);
prefs.putUChar("skinMailru", sourceSkinId[2]);
prefs.putUChar("skinSd", sourceSkinId[3]);
prefs.putUChar("skinUsb", sourceSkinId[4]);
prefs.putUChar("skinBook", sourceSkinId[5]);
prefs.putUChar("skinLbook", sourceSkinId[6]);
prefs.putUChar("skinStaroe", sourceSkinId[7]);
prefs.putUChar("skinTorrent", sourceSkinId[8]);
prefs.putUChar("skinMds", sourceSkinId[9]);
prefs.putUChar("ssRadio", sourceScreensaverMode[0]);
prefs.putUChar("ssYandex", sourceScreensaverMode[1]);
prefs.putUChar("ssMailru", sourceScreensaverMode[2]);
prefs.putUChar("ssSd", sourceScreensaverMode[3]);
prefs.putUChar("ssUsb", sourceScreensaverMode[4]);
prefs.putUChar("ssBook", sourceScreensaverMode[5]);
prefs.putUChar("ssLbook", sourceScreensaverMode[6]);
prefs.putUChar("ssStaroe", sourceScreensaverMode[7]);
prefs.putUChar("ssTorrent", sourceScreensaverMode[8]);
prefs.putUChar("ssMds", sourceScreensaverMode[9]);
prefs.putBool("advFolder", sdAutoAdvanceFolder);
prefs.putBool("ghChk", ghCheckEnabled);
prefs.putBool("autoOta", ghAutoUpdate);
prefs.putUChar("menuStyle", sourceMenuStyle);
prefs.putBool("tftRot180", tftRotate180);
prefs.putBool("tftInvert", tftInvert);
prefs.putString("tzInfo", tzInfo);
prefs.putUChar("bright", activeBrightness);
prefs.end();
}
bool isSourceSkinSupported(int skinId) {
return skinId == 0 || skinId == 1 || skinId == 11 ||
       skinId == 12 || skinId == 20 || skinId == 21 ||
       skinId == 22 || skinId == 23 || skinId == 24 ||
       skinId == 25 || skinId == 26 || skinId == 27 || skinId == 30 || skinId == 31 ||
       skinId == 32 || skinId == SOURCE_SKIN_CURRENT ||
       (skinId >= 100 && skinId < 100 + CustomSkin::MAX_SLOTS);
}
// Скины 21/22 (ретро-радио) — только для Радио; 23/24/25 (Балтика/ВЭФ/Звезда) — для всех;
// 30/31/32 (Подкаст/Студия) — для Подкастов и Аудиокниг.
bool isSourceSkinAllowed(int skinId, int mode) {
if (!isSourceSkinSupported(skinId)) return false;
if ((skinId == 21 || skinId == 22) && mode != (int)MODE_RADIO) return false;
if ((skinId == 30 || skinId == 31 || skinId == 32) &&
    mode != (int)MODE_PODCAST && mode != (int)MODE_BOOK && mode != (int)MODE_LBOOK) return false;
return true;
}
uint8_t activeSourceSkin() {
const int mode = constrain((int)activeMode, (int)MODE_RADIO, (int)MODE_MDS);
return sourceSkinId[mode];
}
int activeSpokenSkinStyle(AppMode mode) {
uint8_t sid = sourceSkinId[constrain((int)mode, 0, 9)];
if (sid == 30) return 0;
if (sid == 31) return 1;
if (sid == 32) return 2;
if (sid == 23 || sid == 24 || sid == 25 || sid == 27) return -1;
// Для Подкастов по умолчанию (включая старый 0 из NVS) — On-Air Studio (0)
if (mode == MODE_PODCAST && sid != SOURCE_SKIN_CURRENT) return 0;
return -1;
}
#if ENABLE_IR_REMOTE
void loadIrBindings() {
prefs.begin("irkeys", false);
uint16_t ver = prefs.getUShort("ver", 0);
if (ver != IR_BINDINGS_VER) {
// Раскладка действий изменилась — старые привязки по индексам недействительны
for (int i = 0; i < IR_ACTION_COUNT; ++i) {
irKeys[i] = IrKeyBinding();
String k = "k" + String(i) + "_";
prefs.putBool((k + "v").c_str(), false);
}
prefs.putUShort("ver", IR_BINDINGS_VER);
Serial.println("[IR] Раскладка обновлена — обучите пульт заново");
} else {
for (int i = 0; i < IR_ACTION_COUNT; ++i) {
String k = "k" + String(i) + "_";
irKeys[i].code     = prefs.getULong64((k + "q").c_str(), 0ULL);
irKeys[i].protocol = prefs.getUShort((k + "p").c_str(), 0);
irKeys[i].valid    = prefs.getBool((k + "v").c_str(), false) && (irKeys[i].code != 0ULL);
}
}
prefs.end();
}
void saveIrBindingRaw(int action, uint16_t proto, uint64_t code, bool valid) {
if (action < 0 || action >= IR_ACTION_COUNT) return;
irKeys[action].code     = code;
irKeys[action].protocol = proto;
irKeys[action].valid    = valid && (code != 0ULL);
prefs.begin("irkeys", false);
String k = "k" + String(action) + "_";
prefs.putULong64((k + "q").c_str(), irKeys[action].code);
prefs.putUShort((k + "p").c_str(), irKeys[action].protocol);
prefs.putBool((k + "v").c_str(), irKeys[action].valid);
prefs.putUShort("ver", IR_BINDINGS_VER);
prefs.end();
}
void saveIrBinding(int action, const decode_results& r) {
saveIrBindingRaw(action, (uint16_t)r.decode_type, r.value, true);
}
void clearIrBinding(int action) {
if (action < 0 || action >= IR_ACTION_COUNT) return;
irKeys[action] = IrKeyBinding();
prefs.begin("irkeys", false);
String k = "k" + String(action) + "_";
prefs.putBool((k + "v").c_str(), false);
prefs.end();
}
#endif
static const uint8_t yandexBurstMask[48 * 6] PROGMEM = {
0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x20, 0x10, 0x00, 0x00,
0x00, 0x00, 0x10, 0x18, 0x00, 0x00, 0x00, 0x00, 0x18, 0x18, 0x00, 0x00,
0x00, 0x00, 0x0E, 0x18, 0x20, 0x00, 0x00, 0x00, 0x07, 0x0C, 0x60, 0x00,
0x00, 0x38, 0x03, 0x8C, 0x60, 0x00, 0x00, 0x0F, 0x01, 0xEE, 0xE0, 0x00,
0x00, 0x03, 0xE1, 0xFF, 0xE1, 0x00, 0x00, 0x01, 0xFC, 0xFF, 0xE7, 0x00,
0x00, 0x00, 0x7F, 0xFF, 0xFE, 0x00, 0x00, 0x00, 0x1F, 0xFF, 0xFC, 0x00,
0x00, 0x00, 0x07, 0xFF, 0xFC, 0x00, 0x00, 0x00, 0x03, 0xFF, 0xF8, 0x00,
0x00, 0x0F, 0xFF, 0xFF, 0xFF, 0xE0, 0x0F, 0xFF, 0xFF, 0xFF, 0xFF, 0xC0,
0x01, 0xFF, 0xFF, 0xFF, 0xFC, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFC, 0x00,
0x00, 0x00, 0x01, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x03, 0xFF, 0xFF, 0x80,
0x00, 0x00, 0x0F, 0xFF, 0xF9, 0xC0, 0x00, 0x00, 0x1F, 0xFF, 0xFC, 0x30,
0x00, 0x00, 0x3F, 0xFF, 0xFC, 0x00, 0x00, 0x00, 0x7F, 0x3F, 0xEE, 0x00,
0x00, 0x00, 0xFC, 0x3E, 0xE6, 0x00, 0x00, 0x03, 0xF0, 0x3C, 0xE3, 0x00,
0x00, 0x07, 0xC0, 0x3C, 0xE3, 0x00, 0x00, 0x0F, 0x00, 0x38, 0x61, 0x80,
0x00, 0x1E, 0x00, 0x78, 0x60, 0x80, 0x00, 0x38, 0x00, 0x70, 0x60, 0x00,
0x00, 0xE0, 0x00, 0x70, 0x30, 0x00, 0x00, 0x80, 0x00, 0x70, 0x30, 0x00,
0x00, 0x00, 0x00, 0x60, 0x30, 0x00, 0x00, 0x00, 0x00, 0xE0, 0x10, 0x00,
0x00, 0x00, 0x00, 0xC0, 0x10, 0x00, 0x00, 0x00, 0x00, 0xC0, 0x10, 0x00,
0x00, 0x00, 0x00, 0xC0, 0x00, 0x00, 0x00, 0x00, 0x01, 0x80, 0x00, 0x00,
0x00, 0x00, 0x01, 0x80, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
};
static void drawYandexLogo(int x, int y, int size) {
const uint16_t burstColor = 0xFE85;
canvas.fillRoundRect(x, y, size, size, size / 4, TFT_BLACK);
for (int dy = 0; dy < size; ++dy) {
int sourceY = dy * 48 / size;
int runStart = -1;
for (int dx = 0; dx <= size; ++dx) {
bool lit = false;
if (dx < size) {
int sourceX = dx * 48 / size;
uint8_t rowBits = pgm_read_byte(&yandexBurstMask[sourceY * 6 + sourceX / 8]);
lit = (rowBits & (0x80 >> (sourceX & 7))) != 0;
}
if (lit && runStart < 0) runStart = dx;
else if (!lit && runStart >= 0) {
canvas.drawFastHLine(x + runStart, y + dy, dx - runStart, burstColor);
runStart = -1;
}
}
}
}
static void drawSourceIcon(int idx, int x, int y, uint16_t col) {
// Небольшие пиктограммы без зависимости от шрифтов/Unicode.
switch (idx) {
case 0: // радио — антенна
canvas.drawLine(x + 10, y + 18, x + 10, y + 7, col);
canvas.fillCircle(x + 10, y + 19, 2, col);
canvas.drawLine(x + 4, y + 9, x + 7, y + 6, col);
canvas.drawLine(x + 16, y + 9, x + 13, y + 6, col);
canvas.drawLine(x + 1, y + 5, x + 6, y + 1, col);
canvas.drawLine(x + 19, y + 5, x + 14, y + 1, col);
break;
case 1: { // Яндекс Музыка
drawYandexLogo(x - 1, y - 1, 24);
break;
}
case 2: // облако
canvas.drawCircle(x + 8, y + 13, 6, col);
canvas.drawCircle(x + 14, y + 10, 7, col);
canvas.drawCircle(x + 20, y + 14, 5, col);
canvas.fillRoundRect(x + 5, y + 12, 18, 8, 4, col);
break;
case 3: // SD
canvas.drawRoundRect(x + 3, y + 2, 18, 20, 2, col);
canvas.drawLine(x + 8, y + 5, x + 8, y + 10, col);
canvas.drawLine(x + 12, y + 5, x + 12, y + 10, col);
canvas.drawLine(x + 16, y + 5, x + 16, y + 10, col);
break;
case 4: // USB
canvas.drawLine(x + 12, y + 18, x + 12, y + 7, col);
canvas.drawLine(x + 12, y + 11, x + 6, y + 6, col);
canvas.drawLine(x + 12, y + 11, x + 18, y + 6, col);
canvas.drawLine(x + 12, y + 15, x + 18, y + 19, col);
canvas.fillCircle(x + 6, y + 6, 2, col);
canvas.fillCircle(x + 18, y + 6, 2, col);
canvas.fillTriangle(x + 9, y + 4, x + 15, y + 4, x + 12, y + 1, col);
break;
}
}
static void drawSourceTileIcon(int idx, int cx, int cy, bool sel, uint16_t bgOverride) {
  uint16_t tileBg = (bgOverride != 0xFFFF) ? bgOverride : (sel ? 0x2230 : 0x10A6);
  switch (idx) {
    case 0: { // Радио
      uint16_t mastCol = sel ? TFT_WHITE : 0x5FBF;
      uint16_t waveCol = sel ? 0xFFE0 : 0x2E7B;
      canvas.fillRect(cx - 1, cy - 5, 3, 17, mastCol);
      canvas.fillCircle(cx, cy - 6, 3, mastCol);
      canvas.fillTriangle(cx - 6, cy + 12, cx + 6, cy + 12, cx, cy + 5, mastCol);
      canvas.drawArc(cx, cy - 6, 7, 8, 135, 225, waveCol);
      canvas.drawArc(cx, cy - 6, 7, 8, 315, 45, waveCol);
      canvas.drawArc(cx, cy - 6, 12, 13, 135, 225, waveCol);
      canvas.drawArc(cx, cy - 6, 12, 13, 315, 45, waveCol);
      break;
    }
    case 1: { // Яндекс Музыка
      drawYandexLogo(cx - 15, cy - 15, 30);
      break;
    }
    case 2: { // Облако Mail.ru
      uint16_t c = sel ? TFT_WHITE : 0x4E7F;
      canvas.fillCircle(cx - 8, cy + 2, 6, c);
      canvas.fillCircle(cx - 1, cy - 3, 8, c);
      canvas.fillCircle(cx + 8, cy + 1, 6, c);
      canvas.fillRoundRect(cx - 14, cy, 29, 10, 5, c);
      canvas.drawArc(cx - 1, cy - 3, 5, 6, 195, 320, tileBg);
      break;
    }
    case 3: { // microSD
      uint16_t bodyCol = sel ? 0x97F6 : 0x4E92;
      uint16_t pinCol  = sel ? 0xFFE0 : 0xFE60;
      canvas.fillRoundRect(cx - 10, cy - 12, 20, 24, 3, bodyCol);
      canvas.fillTriangle(cx + 5, cy - 12, cx + 10, cy - 12, cx + 10, cy - 7, tileBg);
      canvas.drawRoundRect(cx - 10, cy - 12, 20, 24, 3, sel ? TFT_WHITE : 0x2C70);
      for (int p = 0; p < 4; ++p) canvas.fillRect(cx - 7 + p * 4, cy - 9, 2, 5, pinCol);
      break;
    }
    case 4: { // Подкасты (микрофон + радиоволны)
      uint16_t micCol = sel ? TFT_WHITE : 0xD5BF;
      uint16_t wavCol = sel ? 0xFFE0 : 0xB39F;
      canvas.fillRoundRect(cx - 4, cy - 11, 9, 14, 4, micCol);
      canvas.drawArc(cx, cy - 1, 7, 8, 10, 170, micCol);
      canvas.drawFastVLine(cx, cy + 7, 5, micCol);
      canvas.drawFastHLine(cx - 5, cy + 12, 11, micCol);
      canvas.drawArc(cx, cy - 4, 11, 12, 150, 210, wavCol);
      canvas.drawArc(cx, cy - 4, 11, 12, 330, 30, wavCol);
      break;
    }
    case 5: { // Книга в ухе
      uint16_t c = sel ? TFT_WHITE : 0xDE27;
      canvas.fillRoundRect(cx - 12, cy - 11, 22, 22, 3, c);
      canvas.fillRect(cx - 12, cy - 11, 5, 22, sel ? 0xDE27 : 0x8B84);
      canvas.fillRect(cx - 4, cy - 6, 11, 2, tileBg);
      canvas.fillRect(cx - 4, cy - 1, 11, 2, tileBg);
      canvas.fillRect(cx - 4, cy + 4, 8, 2, tileBg);
      canvas.fillRect(cx + 5, cy - 11, 3, 8, 0xD248);
      break;
    }
    case 6: { // Аудиокниги SD/USB (раскрытая книга + наушники)
      uint16_t pg = sel ? TFT_WHITE : 0xF75B;
      uint16_t cv = sel ? 0xFE60 : 0xE546;
      canvas.fillRoundRect(cx - 14, cy - 8, 13, 18, 2, pg);
      canvas.fillRoundRect(cx + 1, cy - 8, 13, 18, 2, pg);
      canvas.drawFastVLine(cx, cy - 8, 18, cv);
      canvas.drawRoundRect(cx - 15, cy - 9, 30, 20, 3, cv);
      canvas.drawArc(cx, cy - 4, 13, 14, 195, 345, sel ? 0x7FE0 : 0x4F7F);
      canvas.fillRoundRect(cx - 16, cy - 4, 3, 7, 1, sel ? 0x7FE0 : 0x4F7F);
      canvas.fillRoundRect(cx + 13, cy - 4, 3, 7, 1, sel ? 0x7FE0 : 0x4F7F);
      break;
    }
    case 7: { // Старое Радио (ламповый радиоприёмник)
      uint16_t body = sel ? 0xF691 : 0xC4EA;
      uint16_t dial = sel ? 0xFFE0 : 0xFCA0;
      canvas.fillRoundRect(cx - 14, cy - 10, 28, 20, 3, body);
      canvas.fillRect(cx - 11, cy - 7, 22, 6, 0x1861);
      canvas.drawFastHLine(cx - 9, cy - 4, 18, dial);
      canvas.fillRect(cx - 1, cy - 7, 2, 6, 0xE104);
      canvas.fillCircle(cx - 7, cy + 4, 4, 0x1684);
      canvas.fillRect(cx, cy + 2, 10, 2, 0x3943);
      canvas.fillRect(cx, cy + 6, 10, 2, 0x3943);
      break;
    }
    case 8: { // Торрент (магнит)
      uint16_t c = sel ? TFT_WHITE : 0x3F9F;
      uint16_t tip = sel ? 0xFE60 : 0xF81F;
      canvas.drawArc(cx, cy - 1, 7, 11, 180, 360, c);
      canvas.fillRect(cx - 11, cy - 1, 4, 8, c);
      canvas.fillRect(cx + 7, cy - 1, 4, 8, c);
      canvas.fillRect(cx - 11, cy + 7, 4, 4, tip);
      canvas.fillRect(cx + 7, cy + 7, 4, 4, tip);
      break;
    }
    case 9: { // МДС (наушники / космос)
      uint16_t c = sel ? TFT_WHITE : 0x92DF;
      canvas.drawArc(cx, cy + 2, 8, 11, 180, 360, c);
      canvas.fillRoundRect(cx - 12, cy + 1, 5, 9, 2, c);
      canvas.fillRoundRect(cx + 7, cy + 1, 5, 9, 2, c);
      canvas.fillCircle(cx, cy + 2, 3, sel ? 0xFE60 : 0x3F9F);
      break;
    }
    case 10: { // Настройки
      uint16_t c = sel ? TFT_WHITE : 0x9CF3;
      for (int a = 0; a < 8; ++a) {
        float rad = a * 0.785398f;
        canvas.fillCircle(cx + (int)roundf(cosf(rad) * 10.0f),
                          cy + (int)roundf(sinf(rad) * 10.0f), 2, c);
      }
      canvas.fillCircle(cx, cy, 8, c);
      canvas.fillCircle(cx, cy, 4, tileBg);
      break;
    }
    case 11: { // ТВ (IPTV)
      uint16_t c = sel ? TFT_WHITE : 0x3F9F;
      canvas.drawLine(cx - 5, cy - 11, cx, cy - 5, c);
      canvas.drawLine(cx + 5, cy - 11, cx, cy - 5, c);
      canvas.drawRoundRect(cx - 12, cy - 5, 24, 16, 3, c);
      canvas.fillRect(cx - 9, cy - 2, 14, 10, sel ? 0x3F9F : 0x09CE);
      canvas.fillCircle(cx + 8, cy + 1, 2, sel ? 0xFE60 : 0x7FE0);
      canvas.fillCircle(cx + 8, cy + 6, 1, c);
      break;
    }
    case 12: { // Видео с SD / USB
      uint16_t c = sel ? TFT_WHITE : 0xFFE0;
      canvas.drawRoundRect(cx - 12, cy - 9, 24, 18, 3, c);
      canvas.fillRect(cx - 11, cy - 7, 3, 3, c);
      canvas.fillRect(cx - 11, cy - 1, 3, 3, c);
      canvas.fillRect(cx - 11, cy + 5, 3, 3, c);
      canvas.fillRect(cx + 8, cy - 7, 3, 3, c);
      canvas.fillRect(cx + 8, cy - 1, 3, 3, c);
      canvas.fillRect(cx + 8, cy + 5, 3, 3, c);
      canvas.fillTriangle(cx - 4, cy - 5, cx - 4, cy + 5, cx + 5, cy, sel ? 0xFFE0 : 0x7FE0);
      break;
    }
  }
}
void drawSourceMenuScreen() {
  canvas.fillScreen(0x0842);
  canvas.fillRect(0, 0, 320, 28, 0x10A5);
  canvas.drawFastHLine(0, 28, 320, 0x3292);
  canvas.fillRect(8, 7, 4, 14, 0x3F9F);
  canvas.setTextDatum(ML_DATUM);
  setSkinFont(canvas, 16);
  canvas.setTextColor(0xF7BE);
  canvas.drawString("Выбор источника", 18, 14);

  int visible[13], n = 0;
  for (int i = 0; i < 10; ++i) if (sourceEnabled[i]) visible[n++] = i;
  visible[n++] = 11; // пункт «ТВ (IPTV)»
  visible[n++] = 12; // пункт «Видео (SD/USB)»
  visible[n++] = 10; // пункт «Настройки»
  if (sourceMenuCursor >= n) sourceMenuCursor = max(0, n - 1);

  drawMiniWiFi(254, 7, false);
  canvas.setTextDatum(MR_DATUM);
  canvas.setFont(&fonts::DejaVu12);
  canvas.setTextColor(0x9DFB);
  canvas.drawString(String(sourceMenuCursor + 1) + "/" + String(n), 312, 14);
  canvas.setTextDatum(TL_DATUM);

  static const uint16_t tileAccent[13] = {
    0x2E7B, // 0 Радио
    0xFE60, // 1 Яндекс
    0x3C9F, // 2 Mail.ru
    0x3E6E, // 3 SD / USB
    0xB39F, // 4 Подкасты
    0xDE27, // 5 Книга в ухе
    0xE546, // 6 Аудиокниги SD/USB
    0xFCA0, // 7 Старое Радио
    0x3F9F, // 8 Торрент (TorrServer)
    0x92DF, // 9 МДС (Модель для сборки)
    0x7BEF, // 10 Настройки
    0x07FF, // 11 ТВ (IPTV)
    0xFFE0  // 12 Видео (SD/USB)
  };
  static const uint16_t tileDark[13] = {
    0x09AD, // 0 Радио
    0x39E2, // 1 Яндекс
    0x09AE, // 2 Mail.ru
    0x09C5, // 3 SD / USB
    0x20CD, // 4 Подкасты
    0x3142, // 5 Книга в ухе
    0x3102, // 6 Аудиокниги SD/USB
    0x3922, // 7 Старое Радио
    0x09CE, // 8 Торрент (TorrServer)
    0x1865, // 9 МДС (Модель для сборки)
    0x18E4, // 10 Настройки
    0x02B1, // 11 ТВ (IPTV)
    0x3180  // 12 Видео (SD/USB)
  };
  static const char* shortLabels[13] = {
    "Радио", "Яндекс", "Облако", "SD / USB", "Подкасты", "Кн. в ухе", "Аудиокниги", "Старое рад.", "Торрент", "МДС", "Настройки", "ТВ", "Видео"
  };

  auto getSub = [&](int mode) -> String {
    switch (mode) {
      case 0: return String((int)stations.size()) + " станций";
      case 1: return ym.hasToken() ? "Токен активен" : "Нужен токен";
      case 2: return mr.fullPublicUrl().length() ? "Облако подключено" : "Укажите ссылку";
      case 3: return (sdMounted && usbMounted) ? "SD + USB готовы" : (sdMounted ? "microSD готова" : (usbMounted ? "USB готов" : "Нет носителя"));
      case 4: return String((int)podcastSource.getSubs().size()) + " подписок RSS";
      case 5: return bookSource.getBookTitle().length() ? bookSource.getBookTitle() : (String((int)bookSource.getBookshelf().size()) + " книг на полке");
      case 6: return lbookSource.hasBook() ? lbookSource.getBookTitle() : (String((int)lbookSource.getBookshelf().size()) + " книг на полке");
      case 7: return String((int)staroeSource.shelf.size()) + " в архиве · 3 эфира";
      case 8: return torrSource.isConfigured() ? (torrSource.activeTitle.length() ? torrSource.activeTitle : "TorrServer готов") : "Укажите TorrServer";
      case 9: return String((int)mdsSource.shelf.size()) + " на полке · каталог + эфир";
      case 11: return String((int)iptvSource.channels.size()) + " каналов · H.264 IPTV";
      case 12: return localVideos.empty() ? "microSD / USB · .ts видео" : (String((int)localVideos.size()) + " видео · SD / USB");
      default: return "Wi-Fi, звук, ИК, пины";
    }
  };

  auto drawSlimTopBar = [&](uint16_t accCol) {
    canvas.fillRect(0, 0, 320, 24, 0x08A4);
    canvas.drawFastHLine(0, 24, 320, accCol);
    canvas.setTextDatum(ML_DATUM);
    setSkinFont(canvas, 12);
    canvas.setTextColor(0xE73C);
    canvas.drawString("ИСТОЧНИКИ", 10, 12);
    drawMiniWiFi(254, 5, false);
    canvas.setTextDatum(MR_DATUM);
    canvas.setFont(&fonts::Font0);
    canvas.setTextColor(0x9CF3);
    char cbuf[16];
    snprintf(cbuf, sizeof(cbuf), "%d/%d", sourceMenuCursor + 1, n);
    canvas.drawString(cbuf, 312, 12);
    canvas.setTextDatum(TL_DATUM);
  };

  int selectedMode = visible[sourceMenuCursor];
  const char* selectedName = (selectedMode == 10) ? "Настройки устройства" : (selectedMode == 11 ? "ТВ (IPTV)" : (selectedMode == 12 ? "Видео (SD / USB)" : sourceNames[selectedMode]));
  uint16_t selAcc = tileAccent[selectedMode];
  uint16_t selDark = tileDark[selectedMode];

  // --- СТИЛЬ 1: Hi-Fi Карусель ---
  if (sourceMenuStyle == 1) {
    canvas.fillScreen(0x0842);
    // Мягкое свечение в центре
    canvas.fillCircle(160, 118, 92, selDark);
    canvas.fillCircle(160, 118, 64, 0x10A5);
    drawSlimTopBar(selAcc);

    int prevIdx = (sourceMenuCursor - 1 + n) % n;
    int nextIdx = (sourceMenuCursor + 1) % n;
    int sideModes[2] = { visible[prevIdx], visible[nextIdx] };
    int sideX[2] = { -16, 242 };
    for (int s = 0; s < 2; ++s) {
      int m = sideModes[s];
      int sx = sideX[s], sy = 66, sw = 94, sh = 106;
      canvas.fillRoundRect(sx, sy, sw, sh, 12, 0x10A5);
      canvas.drawRoundRect(sx, sy, sw, sh, 12, 0x296A);
      drawSourceTileIcon(m, sx + sw / 2, sy + 40, false, 0x10A5);
      canvas.setTextDatum(MC_DATUM);
      setSkinFont(canvas, 12);
      canvas.setTextColor(0x9CF3);
      canvas.drawString(shortLabels[m], sx + sw / 2, sy + 82);
    }

    // Центральная крупная карточка
    const int cx = 86, cy = 40, cw = 148, ch = 148;
    canvas.fillRoundRect(cx + 2, cy + 3, cw, ch, 14, 0x0000);
    canvas.fillRoundRect(cx, cy, cw, ch, 14, selDark);
    canvas.fillRect(cx + 2, cy + 88, cw - 4, ch - 94, 0x08A4);
    canvas.fillRoundRect(cx + 32, cy + 2, cw - 64, 3, 1, selAcc);
    canvas.drawRoundRect(cx, cy, cw, ch, 14, selAcc);
    canvas.drawRoundRect(cx + 1, cy + 1, cw - 2, ch - 2, 13, selAcc);

    // Круглая подложка под иконку
    canvas.fillCircle(160, cy + 52, 28, 0x10A6);
    canvas.drawCircle(160, cy + 52, 28, selAcc);
    drawSourceTileIcon(selectedMode, 160, cy + 52, true, 0x10A6);

    bool isCur = (!startupSourceMenuActive && selectedMode < 7 && selectedMode == (int)activeMode);
    if (isCur) {
      canvas.fillRoundRect(cx + 8, cy + 8, 48, 13, 6, 0x0A42);
      canvas.fillCircle(cx + 15, cy + 14, 2, 0x37E6);
      canvas.setFont(&fonts::Font0);
      canvas.setTextDatum(ML_DATUM);
      canvas.setTextColor(0x67F0);
      canvas.drawString("PLAY", cx + 21, cy + 14);
    }

    canvas.setTextDatum(MC_DATUM);
    setSkinFont(canvas, 16);
    canvas.setTextColor(TFT_WHITE);
    canvas.drawString(PodcastSkin::trimToWidth(canvas, String(selectedName), cw - 12), 160, cy + 104);

    setSkinFont(canvas, 12);
    canvas.setTextColor(selAcc);
    canvas.drawString(PodcastSkin::trimToWidth(canvas, getSub(selectedMode), cw - 12), 160, cy + 126);

    // Стрелочки и точки-индикаторы
    canvas.setFont(&fonts::Font0);
    canvas.setTextColor(0x7BEF);
    canvas.drawString("<", 76, 114);
    canvas.drawString(">", 244, 114);

    int dotGap = 13;
    int dotStartX = 160 - ((n - 1) * dotGap) / 2;
    for (int i = 0; i < n; ++i) {
      canvas.fillCircle(dotStartX + i * dotGap, 204, (i == sourceMenuCursor) ? 3 : 2,
                        (i == sourceMenuCursor) ? selAcc : 0x31A8);
    }
    setSkinFont(canvas, 12);
    canvas.setTextColor(0x6B6D);
    canvas.drawString("OK: открыть   Удерж.: назад", 160, 226);
    canvas.setTextDatum(TL_DATUM);
    return;
  }

  // --- СТИЛЬ 2: Glass Neon 3x3 ---
  if (sourceMenuStyle == 2) {
    canvas.fillRect(0, 0, 320, 120, 0x0863);
    canvas.fillRect(0, 120, 320, 120, 0x10A4);
    drawSlimTopBar(selAcc);

    const int cols = 3, tileW = 96, tileH = 52, gapX = 7, gapY = 6, startX = 9, startY = 31;
    const int pageStart = (sourceMenuCursor / 9) * 9;
    for (int slot = 0; slot < 9 && (pageStart + slot) < n; ++slot) {
      int idx = pageStart + slot;
      int x = startX + (slot % cols) * (tileW + gapX);
      int y = startY + (slot / cols) * (tileH + gapY);
      int mode = visible[idx];
      bool sel = (idx == sourceMenuCursor);
      bool isCur = (!startupSourceMenuActive && mode < 9 && mode == (int)activeMode);
      uint16_t acc = tileAccent[mode];
      uint16_t bg = sel ? tileDark[mode] : 0x18E6;

      if (sel) {
        canvas.drawRoundRect(x - 2, y - 2, tileW + 4, tileH + 4, 10, acc);
        canvas.fillRoundRect(x - 1, y - 1, tileW + 2, tileH + 2, 9, bg);
        canvas.drawRoundRect(x - 1, y - 1, tileW + 2, tileH + 2, 9, TFT_WHITE);
      } else {
        canvas.fillRoundRect(x, y, tileW, tileH, 9, bg);
        canvas.drawRoundRect(x, y, tileW, tileH, 9, 0x298B);
        canvas.fillRoundRect(x + 18, y + 1, tileW - 36, 2, 1, acc);
      }

      drawSourceTileIcon(mode, x + tileW / 2, y + 20, sel, bg);
      if (isCur) canvas.fillCircle(x + 9, y + 10, 3, 0x37E6);

      setSkinFont(canvas, 12);
      canvas.setTextDatum(MC_DATUM);
      canvas.setTextColor(sel ? TFT_WHITE : 0x9CF3);
      canvas.drawString(shortLabels[mode], x + tileW / 2, y + tileH - 9);

      if (mode == MODE_MP3) {
        bool mounted = sdMounted || usbMounted;
        canvas.fillRoundRect(x + tileW - 24, y + 5, 20, 11, 3, mounted ? 0x1B86 : 0x48E3);
        canvas.setTextColor(mounted ? 0x67F0 : 0xFBC0);
        canvas.drawString(mounted ? "OK" : "нет", x + tileW - 14, y + 10);
      }
    }

    canvas.fillRect(0, 204, 320, 36, 0x08A4);
    canvas.drawFastHLine(0, 204, 320, selAcc);
    canvas.drawFastHLine(0, 205, 320, selAcc);
    canvas.setTextDatum(ML_DATUM);
    setSkinFont(canvas, 16);
    canvas.setTextColor(TFT_WHITE);
    canvas.drawString(PodcastSkin::trimToWidth(canvas, String(selectedName), 296), 12, 216);
    setSkinFont(canvas, 12);
    canvas.setTextColor(selAcc);
    canvas.drawString(PodcastSkin::trimToWidth(canvas, getSub(selectedMode), 296), 12, 232);
    canvas.setTextDatum(TL_DATUM);
    return;
  }

  // --- СТИЛЬ 3: Banner + Dock ---
  if (sourceMenuStyle == 3) {
    canvas.fillScreen(0x0842);
    drawSlimTopBar(selAcc);

    // Верхний баннер
    const int bx = 10, by = 32, bw = 300, bh = 128;
    canvas.fillRoundRect(bx, by, bw, bh, 14, selDark);
    canvas.fillRoundRect(bx + 104, by + 2, bw - 106, bh - 4, 12, 0x10A5);
    canvas.drawRoundRect(bx, by, bw, bh, 14, selAcc);

    // Круглая иконка строго по центру левой панели (10..114 -> cx=62)
    canvas.fillCircle(62, by + bh / 2, 34, 0x10A6);
    canvas.drawCircle(62, by + bh / 2, 34, selAcc);
    drawSourceTileIcon(selectedMode, 62, by + bh / 2, true, 0x10A6);

    // Бейдж N / M и текст с отступом 14px от границы панелей (x = 128)
    const int tx = 128;
    const int tw = 172;
    canvas.fillRoundRect(tx, by + 16, 66, 15, 7, selDark);
    canvas.drawRoundRect(tx, by + 16, 66, 15, 7, selAcc);
    canvas.setFont(&fonts::Font0);
    canvas.setTextDatum(MC_DATUM);
    canvas.setTextColor(selAcc);
    char bbuf[16];
    snprintf(bbuf, sizeof(bbuf), "%d / %d", sourceMenuCursor + 1, n);
    canvas.drawString(bbuf, tx + 33, by + 23);

    bool isCur = (!startupSourceMenuActive && selectedMode < 7 && selectedMode == (int)activeMode);
    if (isCur) {
      canvas.fillRoundRect(tx + 72, by + 16, 52, 15, 7, 0x0A42);
      canvas.setTextColor(0x67F0);
      canvas.drawString("PLAY", tx + 98, by + 23);
    }

    canvas.setTextDatum(ML_DATUM);
    setSkinFont(canvas, 16);
    canvas.setTextColor(TFT_WHITE);
    canvas.drawString(PodcastSkin::trimToWidth(canvas, String(selectedName), tw), tx, by + 56);

    setSkinFont(canvas, 12);
    canvas.setTextColor(0xCE79);
    canvas.drawString(PodcastSkin::trimToWidth(canvas, getSub(selectedMode), tw), tx, by + 78);

    // Кнопка OK — ОТКРЫТЬ
    canvas.fillRoundRect(tx, by + 96, 116, 20, 9, selAcc);
    canvas.setTextDatum(MC_DATUM);
    setSkinFont(canvas, 12);
    canvas.setTextColor(0x0842);
    canvas.drawString("OK — ОТКРЫТЬ", tx + 58, by + 106);

    // Нижняя док-панель
    canvas.fillRoundRect(8, 170, 304, 62, 12, 0x10A5);
    canvas.drawRoundRect(8, 170, 304, 62, 12, 0x296A);
    int slotW = (n > 0) ? (300 / n) : 34;
    int startDockX = 10 + (300 - slotW * n) / 2;
    for (int i = 0; i < n; ++i) {
      int m = visible[i];
      int dcx = startDockX + i * slotW + slotW / 2;
      bool sel = (i == sourceMenuCursor);
      uint16_t dbg = sel ? tileDark[m] : 0x10A5;
      if (sel) {
        canvas.fillRoundRect(dcx - 16, 175, 32, 38, 8, dbg);
        canvas.drawRoundRect(dcx - 16, 175, 32, 38, 8, tileAccent[m]);
      }
      drawSourceTileIcon(m, dcx, 194, sel, dbg);
      if (sel) canvas.fillRoundRect(dcx - 8, 220, 16, 3, 1, tileAccent[m]);
      else canvas.fillCircle(dcx, 221, 1, 0x4A69);
    }
    canvas.setTextDatum(TL_DATUM);
    return;
  }

  // --- СТИЛЬ 0: Классический (старый) ---
  const int cols = 3, tileW = 96, tileH = 52, gapX = 7, gapY = 6, startX = 9, startY = 34;
  const int pageStart0 = (sourceMenuCursor / 9) * 9;
  for (int slot = 0; slot < 9 && (pageStart0 + slot) < n; ++slot) {
    int idx = pageStart0 + slot;
    int x = startX + (slot % cols) * (tileW + gapX);
    int y = startY + (slot / cols) * (tileH + gapY);
    int mode = visible[idx];
    bool sel = (idx == sourceMenuCursor);
    bool isCur = (!startupSourceMenuActive && mode < 7 && mode == (int)activeMode);
    uint16_t acc = tileAccent[mode];

    canvas.fillRoundRect(x + 1, y + 2, tileW, tileH, 8, 0x0000);
    canvas.fillRoundRect(x, y, tileW, tileH, 8, sel ? 0x2230 : 0x10A6);
    canvas.fillRoundRect(x + 10, y + 1, tileW - 20, 3, 1, sel ? acc : 0x2149);
    canvas.drawRoundRect(x, y, tileW, tileH, 8, sel ? acc : 0x216A);
    if (sel) canvas.drawRoundRect(x + 1, y + 1, tileW - 2, tileH - 2, 7, TFT_WHITE);

    drawSourceTileIcon(mode, x + tileW / 2, y + 21, sel);

    if (isCur) {
      canvas.fillCircle(x + 9, y + 10, 3, 0x37E6);
    }
  }

  setSkinFont(canvas, 12);
  canvas.setTextDatum(MC_DATUM);
  for (int slot = 0; slot < 9 && (pageStart0 + slot) < n; ++slot) {
    int idx = pageStart0 + slot;
    int mode = visible[idx];
    int x = startX + (slot % cols) * (tileW + gapX);
    int y = startY + (slot / cols) * (tileH + gapY);
    bool sel = (idx == sourceMenuCursor);

    canvas.setTextColor(sel ? TFT_WHITE : 0xCE79);
    canvas.drawString(shortLabels[mode], x + tileW / 2, y + tileH - 9);

    if (mode == MODE_MP3) {
      bool mounted = sdMounted || usbMounted;
      canvas.fillRoundRect(x + tileW - 24, y + 5, 20, 11, 3, mounted ? 0x1B86 : 0x48E3);
      canvas.setTextColor(mounted ? 0x67F0 : 0xFBC0);
      canvas.drawString(mounted ? "OK" : "нет", x + tileW - 14, y + 10);
    }
  }
  canvas.setTextDatum(TL_DATUM);

  canvas.fillRect(0, 210, 320, 30, 0x10A5);
  canvas.drawFastHLine(0, 210, 320, tileAccent[selectedMode]);
  canvas.setTextDatum(MC_DATUM);
  setSkinFont(canvas, 16);
  canvas.setTextColor(TFT_WHITE);
  canvas.drawString(selectedName, 160, 225);
  canvas.setTextDatum(TL_DATUM);
}
void drawToggleSwitch(int x, int y, bool enabled, bool selected) {
uint16_t track = enabled ? 0x2E8A : 0x632C;
uint16_t edge = selected ? 0xFFFF : 0x7BEF;
canvas.fillRoundRect(x, y, 42, 20, 10, track);
canvas.drawRoundRect(x, y, 42, 20, 10, edge);
canvas.fillCircle(enabled ? x + 31 : x + 11, y + 10, 7, TFT_WHITE);
}
void drawSettingsScreen() {
drawThemeBg(THEME_RADIO);
canvas.setTextDatum(MC_DATUM);
setRussianFont(16);
canvas.setTextColor(COL_CREAM);
canvas.drawString("Настройки", 160, 17);
canvas.setTextDatum(TL_DATUM);
canvas.drawFastHLine(8, 34, 304, COL_DIVIDER);
settingsCursor = constrain(settingsCursor, 0, 9);
const char* labels[10] = {
"Эквалайзер", "Источники", "Экран и скринсейвер", "Режим запуска",
"Автоотключение", "Обучение ИК-пульта", "Точка доступа Wi-Fi", "Яркость экрана", "Будильник", "Назад"
};
const int visibleRows = 6;
const int rowHeight = 28;
if (settingsCursor < settingsScrollOffset) settingsScrollOffset = settingsCursor;
if (settingsCursor >= settingsScrollOffset + visibleRows) settingsScrollOffset = settingsCursor - visibleRows + 1;
settingsScrollOffset = constrain(settingsScrollOffset, 0, 10 - visibleRows);
for (int row = 0; row < visibleRows; ++row) {
int i = settingsScrollOffset + row;
int y = 38 + row * rowHeight;
bool sel = i == settingsCursor;
if (sel) {
canvas.fillRoundRect(8, y, 304, 26, 5, (i == 7 && brightnessEditing) ? 0x2343 : 0x2C77);
canvas.drawRoundRect(8, y, 304, 26, 5, (i == 7 && brightnessEditing) ? 0xFE60 : 0x67F0);
}
canvas.setTextDatum(ML_DATUM);
setRussianFont(16);
canvas.setTextColor(sel ? TFT_WHITE : COL_ICE);
canvas.drawString(labels[i], 18, y + 13);
if (i == 2 || i == 4 || i == 6 || i == 8) {
bool enabled = (i == 2) ? (screenDimEnabled || screensaverEnabled) : (i == 4 ? autoOffEnabled : (i == 6 ? apPortalActive : (alarms[0].enabled || alarms[1].enabled)));
drawToggleSwitch(263, y + 3, enabled, sel);
} else if (i == 7) {
int pct = constrain((int)lroundf(activeBrightness * 100.0f / 255.0f), 10, 100);
canvas.setTextDatum(MR_DATUM);
canvas.setTextColor((sel && brightnessEditing) ? 0xFE60 : (sel ? TFT_WHITE : 0x9DFB));
canvas.drawString(String(pct) + "%", 302, y + 13);
canvas.setTextDatum(ML_DATUM);
}
}
canvas.setTextDatum(TL_DATUM);
setRussianFont(12);
canvas.setTextColor(0x7BEF);
canvas.drawString(brightnessEditing ? "Вращение: яркость   Нажатие: сохранить" : "Вращение: выбор   Нажатие: открыть", 10, 216);
}
void drawEqualizerScreen() {
  drawThemeBg(THEME_RADIO);

  // Заголовок по центру; остальная геометрия экрана не затрагивается.
  canvas.setTextDatum(MC_DATUM);
  setRussianFont(16);
  canvas.setTextColor(COL_CREAM);
  canvas.drawString("Эквалайзер", 160, 17);
  canvas.drawFastHLine(8, 36, 304, COL_DIVIDER);

  const char* names[3] = {"НЧ", "ВЧ", "Тонк."};
  int values[3] = {equalizerBassDb, equalizerTrebleDb, equalizerLoudness};
  const int minV[3] = {-12, -12, 0};
  const int maxV[3] = { 12,  12, 10};

  // Три одинаковых по геометрии шкалы. Нижний сектор (90 градусов) оставлен
  // свободным под текущее значение; все риски находятся СНАРУЖИ ручки.
  const int centersX[3] = {53, 160, 267};
  const int cy = 116;
  const float degToRad = 0.0174532925f;

  for (int i = 0; i < 3; ++i) {
    const int cx = centersX[i];
    const bool sel = (i == equalizerCursor);
    const float norm = constrain(
      (float)(values[i] - minV[i]) / (float)(maxV[i] - minV[i]),
      0.0f, 1.0f
    );

    // Название регулятора.
    setRussianFont(12);
    canvas.setTextDatum(MC_DATUM);
    canvas.setTextColor(sel ? TFT_WHITE : COL_ICE);
    canvas.drawString(names[i], cx, 52);

    // Компактная ручка: диаметр 50 px вместо прежних 68 px.
    canvas.fillCircle(cx + 1, cy + 2, 26, 0x0000);
    canvas.fillCircle(cx, cy, 25, 0x7BEF);
    canvas.fillCircle(cx, cy, 23, sel ? 0x2C77 : 0x2945);
    canvas.drawCircle(cx, cy, 22, sel ? 0xFFE0 : 0xBDF7);
    canvas.fillCircle(cx, cy, 19, 0x1082);
    canvas.drawCircle(cx, cy, 18, 0x39E7);

    // Внешняя шкала: одинаковая дуга 270°, разрыв снизу по центру.
    // НЧ/ВЧ: 13 рисок (-12..+12 с шагом 2), подписи через 6 дБ.
    // Тонкомпенсация: 11 рисок (0..10), подписи через 2 пункта.
    const int tickCount = (i == 2) ? 10 : 12;
    const float angleStep = 270.0f / (float)tickCount;
    for (int tick = 0; tick <= tickCount; ++tick) {
      const float angle = (135.0f + angleStep * tick) * degToRad;
      const bool major = (i == 2) ? ((tick % 2) == 0) : ((tick % 3) == 0);
      const float r1 = 29.0f;
      const float r2 = major ? 36.0f : 33.0f;
      const int x1 = cx + (int)lroundf(cosf(angle) * r1);
      const int y1 = cy + (int)lroundf(sinf(angle) * r1);
      const int x2 = cx + (int)lroundf(cosf(angle) * r2);
      const int y2 = cy + (int)lroundf(sinf(angle) * r2);

      const float tickNorm = (float)tick / (float)tickCount;
      const uint16_t tickColor =
        (tickNorm <= norm + 0.0001f) ? (sel ? 0xFFE0 : 0x57E7) : 0x7BEF;
      canvas.drawLine(x1, y1, x2, y2, tickColor);

      if (major) {
        String label;
        if (i == 2) {
          label = String(tick);
        } else {
          const int db = -12 + tick * 2;
          label = (db > 0 ? "+" : "") + String(db);
        }

        // Цифры компактные и стоят рядом с рисками, не заходя на ручку.
        const float labelR = 47.0f;
        const int lx = cx + (int)lroundf(cosf(angle) * labelR);
        const int ly = cy + (int)lroundf(sinf(angle) * labelR);
        setRussianFont(12);
        canvas.setTextDatum(MC_DATUM);
        canvas.setTextColor(COL_ICE);
        canvas.drawString(label, lx, ly);
      }
    }

    // Указатель повторяет ту же угловую геометрию, что и шкала.
    const float pointerAngle = (135.0f + norm * 270.0f) * degToRad;
    const int px = cx + (int)lroundf(cosf(pointerAngle) * 16.0f);
    const int py = cy + (int)lroundf(sinf(pointerAngle) * 16.0f);
    canvas.drawLine(cx + 1, cy + 1, px + 1, py + 1, 0x0000);
    canvas.drawLine(cx, cy, px, py, sel ? 0xFFE0 : 0xBDF7);
    canvas.fillCircle(cx, cy, 7, 0x7BEF);
    canvas.fillCircle(cx, cy, 4, sel ? 0xFFE0 : 0xE71C);
    canvas.drawPixel(cx - 1, cy - 1, TFT_WHITE);

    // Текущее значение — в нижнем разрыве шкалы.
    String val;
    if (i == 2) {
      val = String(values[i]) + "/10";
    } else {
      if (values[i] > 0) val = "+";
      val += String(values[i]);
      val += " дБ";
    }
    setRussianFont(12);
    canvas.setTextDatum(MC_DATUM);
    canvas.setTextColor(sel ? 0xFFE0 : COL_CREAM);
    canvas.drawString(val, cx, 166);
  }

  const bool exitSel = (equalizerCursor == 3);
  const bool resetSel = (equalizerCursor == 4);
  canvas.fillRoundRect(52, 187, 103, 26, 6, resetSel ? 0x7B20 : 0x2945);
  canvas.drawRoundRect(52, 187, 103, 26, 6, resetSel ? 0xFFE0 : 0x7BEF);
  canvas.fillRoundRect(165, 187, 103, 26, 6, exitSel ? 0x7B20 : 0x2945);
  canvas.drawRoundRect(165, 187, 103, 26, 6, exitSel ? 0xFFE0 : 0x7BEF);
  canvas.setTextDatum(MC_DATUM);
  setRussianFont(12);
  canvas.setTextColor(resetSel ? TFT_WHITE : COL_ICE);
  canvas.drawString("Сброс", 103, 200);
  canvas.setTextColor(exitSel ? TFT_WHITE : COL_ICE);
  canvas.drawString("Выход", 216, 200);

  canvas.setTextDatum(TL_DATUM);
  setRussianFont(12);
  canvas.setTextColor(0x7BEF);
  canvas.drawString("Нажатие: далее / выполнить", 8, 220);
}
void drawWifiApSettingsScreen() {
drawThemeBg(THEME_RADIO);
canvas.setTextDatum(MC_DATUM);
setRussianFont(16);
canvas.setTextColor(COL_CREAM);
canvas.drawString("Точка доступа Wi-Fi", 160, 17);
canvas.setTextDatum(TL_DATUM);
canvas.drawFastHLine(8, 40, 304, COL_DIVIDER);
for (int i = 0; i < 2; ++i) {
int y = 54 + i * 42;
bool sel = i == wifiApCursor;
if (sel) {
canvas.fillRoundRect(8, y, 304, 34, 6, 0x2C77);
canvas.drawRoundRect(8, y, 304, 34, 6, 0x67F0);
}
canvas.setTextColor(sel ? TFT_WHITE : COL_ICE);
canvas.drawString(i == 0 ? "Режим" : "Назад", 20, y + 7);
if (i == 0) {
drawToggleSwitch(258, y + 7, apPortalActive, sel);
}
}
setRussianFont(12);
canvas.setTextColor(COL_ICE);
canvas.drawString("Имя сети: " + String(AP_SSID), 12, 150);
canvas.drawString("Пароль: " + String(AP_PASS), 12, 170);
if (apPortalActive) {
canvas.drawString("Адрес: http://" + WiFi.softAPIP().toString(), 12, 190);
canvas.drawString("Клиентов: " + String(WiFi.softAPgetStationNum()), 12, 207);
} else {
canvas.drawString("Включите AP для настройки Wi-Fi", 12, 198);
}
canvas.setTextColor(0x7BEF);
canvas.drawString("Автоотключение: 5 мин без клиентов", 12, 226);
}
void drawScreenDimScreen() {
drawThemeBg(THEME_RADIO);
canvas.setTextDatum(MC_DATUM);
setRussianFont(16);
canvas.setTextColor(COL_CREAM);
canvas.drawString("Экран: затемнение и заставка", 160, 17);
canvas.setTextDatum(TL_DATUM);
canvas.drawFastHLine(8, 34, 304, COL_DIVIDER);
screenDimCursor = constrain(screenDimCursor, 0, 6);
const char* labels[7] = {
  "Затемнение", "Таймер затемнения", "Скринсейвер",
  "Таймер заставки", "Источник", "Стиль заставки", "Назад"
};
static const char* const sourceNames[] = {"Радио", "Яндекс", "Mail.ru", "microSD", "USB"};
for (int i = 0; i < 7; ++i) {
  const int y = 38 + i * 26;
  bool sel = i == screenDimCursor;
  if (sel) {
    canvas.fillRoundRect(8, y, 304, 24, 5, 0x2C77);
    canvas.drawRoundRect(8, y, 304, 24, 5, 0x67F0);
  }
  setRussianFont(12);
  canvas.setTextDatum(ML_DATUM);
  canvas.setTextColor(sel ? TFT_WHITE : COL_ICE);
  canvas.drawString(labels[i], 16, y + 12);
  if (i == 0 || i == 2) {
    const bool enabled = (i == 0) ? screenDimEnabled : screensaverEnabled;
    drawToggleSwitch(258, y + 2, enabled, sel);
  } else if (i == 1 || i == 3) {
    canvas.setTextDatum(MR_DATUM);
    canvas.setTextColor(sel ? 0xFFE0 : COL_ICE);
    canvas.drawString(i == 1 ? screenDimTimeoutName(screenDimSeconds) :
      screensaverTimeoutName(screensaverSeconds), 296, y + 12);
  } else if (i == 4 || i == 5) {
    canvas.setTextDatum(MR_DATUM);
    canvas.setTextColor(sel ? 0xFFE0 : COL_ICE);
    const String value = (i == 4) ? String(sourceNames[screenDimSettingsSource]) :
      String(screenDimModeName(sourceScreensaverMode[screenDimSettingsSource]));
    canvas.drawString(value, 296, y + 12);
  }
}
if (screenDimModeDropdownOpen) {
  const int optionCount = screenDimDropdownOptionCount();
  const int visibleOptionCount = min(optionCount, 6);
  const int rowHeight = 27;
  const int popupHeight = visibleOptionCount * rowHeight + 8;
  const int popupX = 88;
  const int popupY = 40;
  const int firstOption = constrain(
    screenDimDropdownCursor - visibleOptionCount / 2, 0, max(0, optionCount - visibleOptionCount));
  canvas.fillRoundRect(popupX, popupY, 224, popupHeight, 6, 0x1084);
  canvas.drawRoundRect(popupX, popupY, 224, popupHeight, 6, 0x7DFF);
  setRussianFont(12);
  for (int row = 0; row < visibleOptionCount; ++row) {
    const int optionIndex = firstOption + row;
    const int y = popupY + 4 + row * rowHeight;
    if (optionIndex == screenDimDropdownCursor) {
      canvas.fillRoundRect(popupX + 5, y, 214, rowHeight, 3, 0x2C77);
      canvas.drawRoundRect(popupX + 5, y, 214, rowHeight, 3, 0x67F0);
    }
    canvas.setTextDatum(ML_DATUM);
    canvas.setTextColor(optionIndex == screenDimDropdownCursor ? TFT_WHITE : COL_ICE);
    const String option = screenDimDropdownOptionName(optionIndex);
    canvas.drawString(option, popupX + 12, y + rowHeight / 2);
  }
}
setRussianFont(12);
canvas.setTextDatum(TL_DATUM);
if (screenDimModeDropdownOpen) {
  canvas.setTextColor(0xFFE0);
  canvas.drawString("Вращение: выбор   Ввод: применить", 10, 225);
} else {
  canvas.setTextColor(0x7BEF);
  canvas.drawString("Вращение: выбор   Ввод: изменить", 10, 225);
}
}

void drawStartupModeScreen() {
drawThemeBg(THEME_RADIO);
canvas.setTextDatum(MC_DATUM);
setRussianFont(16);
canvas.setTextColor(COL_CREAM);
canvas.drawString("Режим запуска", 160, 17);
canvas.setTextDatum(TL_DATUM);
canvas.drawFastHLine(8, 40, 304, COL_DIVIDER);
const char* rows[2] = {"Последнее воспроизведение", "Выбор источника"};
for (int i = 0; i < 2; ++i) {
  int y = 65 + i * 48;
  bool sel = (startupModeCursor == i);
  bool active = (startupMode == i);
  if (sel) {
    canvas.fillRoundRect(8, y, 304, 38, 7, 0x2C77);
    canvas.drawRoundRect(8, y, 304, 38, 7, 0x67F0);
  }
  setRussianFont(12);
  canvas.setTextDatum(TL_DATUM);
  canvas.setTextColor(sel ? TFT_WHITE : COL_ICE);
  canvas.drawString(rows[i], 18, y + 12);
  canvas.setTextDatum(MR_DATUM);
  canvas.setTextColor(active ? 0x67F0 : 0x7BEF);
  canvas.drawString(active ? "ВКЛ" : "", 300, y + 19);
}
setRussianFont(12);
canvas.setTextDatum(TL_DATUM);
canvas.setTextColor(0x7BEF);
canvas.drawString(startupMode == 0 ? "Запомнить трек, станцию и случайный режим" : "При включении открыть меню источников", 10, 190);
canvas.drawString("Нажатие: выбрать   Назад: сохранить", 10, 224);
}


void drawAutoOffScreen() {
drawThemeBg(THEME_RADIO);
canvas.setTextDatum(MC_DATUM);
setRussianFont(16);
canvas.setTextColor(COL_CREAM);
canvas.drawString("Автоотключение", 160, 17);
canvas.setTextDatum(TL_DATUM);
canvas.drawFastHLine(8, 40, 304, COL_DIVIDER);
autoOffCursor = constrain(autoOffCursor, 0, 2);
const char* labels[3] = {"Режим", "Время", "Назад"};
for (int i = 0; i < 3; ++i) {
int y = 55 + i * 42;
bool sel = i == autoOffCursor;
if (sel) {
canvas.fillRoundRect(8, y, 304, 34, 6, 0x2C77);
canvas.drawRoundRect(8, y, 304, 34, 6, 0x67F0);
}
canvas.setTextColor(sel ? TFT_WHITE : COL_ICE);
canvas.drawString(labels[i], 20, y + 7);
if (i == 0) {
drawToggleSwitch(258, y + 7, autoOffEnabled, sel);
} else if (i == 1) {
canvas.setTextDatum(MR_DATUM);
canvas.setTextColor((autoOffCursor == 1 && autoOffEditing) ? 0xFFE0 : COL_ICE);
canvas.drawString(String(autoOffMinutes) + " мин", 300, y + 17);
canvas.setTextDatum(TL_DATUM);
}
}
// FIX: кириллица мелким U8g2-шрифтом + строка укорочена, чтобы влезала в 320 px
setRussianFont(12);
canvas.setTextColor(autoOffEditing ? 0xFFE0 : 0x7BEF);
canvas.drawString(autoOffEditing ? "Вращение: 10..180 мин   Ввод: сохранить"
: "Вращение: выбор   Нажатие: изменить", 10, 224);
}
void drawSourceToggleScreen() {
drawThemeBg(THEME_RADIO);
canvas.setTextDatum(MC_DATUM);
setRussianFont(16);
canvas.setTextColor(COL_CREAM);
canvas.drawString("Источники", 160, 17);
canvas.setTextDatum(TL_DATUM);

canvas.drawFastHLine(8, 40, 304, COL_DIVIDER);
sourceToggleCursor = constrain(sourceToggleCursor, 0, 6);
for (int i = 0; i < 7; ++i) {
int y = 42 + i * 25;
bool sel = i == sourceToggleCursor;
if (sel) {
canvas.fillRoundRect(7, y, 306, 23, 5, 0x2C77);
canvas.drawRoundRect(7, y, 306, 23, 5, 0x67F0);
}
drawSourceIcon(i == 6 ? 5 : i, 13, y, sel ? TFT_WHITE : COL_ICE);
canvas.setTextColor(sel ? TFT_WHITE : COL_ICE);
canvas.drawString(sourceNames[i], 42, y + 3);
drawToggleSwitch(263, y + 1, sourceEnabled[i], sel);
}
// FIX: кириллица мелким U8g2-шрифтом
setRussianFont(12);
canvas.setTextColor(0x7BEF);
canvas.drawString("Нажатие: переключить   Долгое: назад", 10, 224);
}
#if ENABLE_IR_REMOTE
const char* irActionNames[IR_ACTION_COUNT] = {
"Вверх",
"Вниз",
"Ввод (OK)",
"Назад",
"Источники",
"Плейлист",
"Пауза",
"Следующий",
"Предыдущий",
"Стоп",
"Громкость +",
"Громкость -",
"Mute (без звука)",
"Избранное",
"Случайный порядок",
"Standby",
"Источник: Радио",
"Источник: Яндекс",
"Источник: Облако",
"Источник: microSD",
"Источник: USB",
"Следующий источник"
};
// Список обучения прокручивается: 22 действия + строка "Назад"
void drawIrLearnScreen() {
drawThemeBg(THEME_RADIO);
canvas.setTextDatum(MC_DATUM);
setRussianFont(16);
canvas.setTextColor(COL_CREAM);
canvas.drawString("Обучение ИК-пульта", 160, 17);
const int total = IR_ACTION_COUNT + 1;
irLearnCursor = constrain(irLearnCursor, 0, total - 1);
canvas.setFont(&fonts::DejaVu12);
canvas.setTextDatum(MR_DATUM);
canvas.setTextColor(0x7BEF);
canvas.drawString(String(irLearnCursor + 1) + "/" + String(total), 310, 22);
canvas.setTextDatum(TL_DATUM);
canvas.drawFastHLine(8, 40, 304, COL_DIVIDER);
const int visibleRows = 7;
int startIdx = max(0, min(irLearnCursor - visibleRows / 2, total - visibleRows));
for (int i = 0; i < visibleRows && (startIdx + i) < total; ++i) {
int idx = startIdx + i;
int y = 46 + i * 23;
bool sel = (idx == irLearnCursor);
if (sel) {
canvas.fillRoundRect(7, y, 302, 21, 4, 0x2C77);
canvas.drawRoundRect(7, y, 302, 21, 4, 0x67F0);
}
setRussianFont(16);
if (idx < IR_ACTION_COUNT) {
canvas.setTextColor(sel ? TFT_WHITE : COL_ICE);
canvas.drawString(irActionNames[idx], 14, y + 2);
setRussianFont(12);
canvas.setTextDatum(MR_DATUM);
canvas.setTextColor(irKeys[idx].valid ? 0x57E7 : 0x7BEF);
canvas.drawString(irKeys[idx].valid ? "OK" : "---", 302, y + 11);
canvas.setTextDatum(TL_DATUM);
} else {
canvas.setTextColor(sel ? TFT_WHITE : 0xFDE8);
canvas.drawString("..  (Назад)", 14, y + 2);
}
}
if (total > visibleRows) {
int sbX = 313, sbY = 46, sbH = visibleRows * 23 - 2;
canvas.fillRect(sbX, sbY, 3, sbH, COL_VU_OFF);
int thumbH = max(12, (sbH * visibleRows) / total);
int thumbY = sbY + ((sbH - thumbH) * irLearnCursor) / max(1, total - 1);
canvas.fillRect(sbX, thumbY, 3, thumbH, 0x67F0);
}
setRussianFont(12);
canvas.setTextColor(irLearning ? 0xFFE0 : 0x7BEF);
canvas.drawString(irLearning ? "Нажмите кнопку пульта...   Назад: отмена"
: "Ввод: обучить   Долгое: сбросить", 10, 224);
}
#endif
#if ENABLE_IR_REMOTE
// --- Какие действия поддерживают автоповтор при удержании ---
bool irActionRepeatable(int a) {
return (a == IR_UP || a == IR_DOWN || a == IR_VOL_UP || a == IR_VOL_DOWN);
}
// Один шаг повторяемого действия
void irApplyStep(int action, int step) {
if (step <= 0) return;
noteUserActivity();
switch (action) {
case IR_UP:   irInjectUpSteps   += step; break;
case IR_DOWN: irInjectDownSteps += step; break;
case IR_VOL_UP:
volume = constrain(volume + step, 0, 21);
audio.setVolume(volume);
applyEqualizerSettings();
if (volume > 0) irMuteSavedVol = volume;
if (uiState == STATE_TV) { tvOsdUntilMs = 0; tvVolOsdUntilMs = millis() + 2500UL; }
needFullRedraw = true;
break;
case IR_VOL_DOWN:
volume = constrain(volume - step, 0, 21);
audio.setVolume(volume);
applyEqualizerSettings();
if (volume > 0) irMuteSavedVol = volume;
if (uiState == STATE_TV) { tvOsdUntilMs = 0; tvVolOsdUntilMs = millis() + 2500UL; }
needFullRedraw = true;
break;
default: break;
}
}
// Ускорение при удержании: списки — быстрая перемотка, воспроизведение — деликатно
void irApplyHold(int action, unsigned long now) {
unsigned long held = now - irHoldStartMs;
if (held < 400UL) return; // первое короткое нажатие уже дало один шаг
unsigned long rate;
int step;
if (action == IR_UP || action == IR_DOWN) {
bool playback = (uiState == STATE_RADIO || uiState == STATE_MP3 ||
uiState == STATE_YANDEX || uiState == STATE_MAILRU);
if (playback) {
// На экранах воспроизведения каждый шаг = переключение трека/станции.
// Не частим, чтобы не забивать очередь подключений к потокам.
rate = 320UL; step = 1;
} else if (held >= 2500UL) { rate = 70UL;  step = 5; }
else if (held >= 1200UL)   { rate = 90UL;  step = 2; }
else                       { rate = 120UL; step = 1; }
} else {
if (held >= 1500UL) { rate = 110UL; step = 2; }
else                { rate = 140UL; step = 1; }
}
if (now - irHoldLastMs < rate) return;
irHoldLastMs = now;
irApplyStep(action, step);
}
// --- "Назад": контекстный выход на уровень выше ---
void exitEqualizerToPlayer() {
saveEqualizerSettings();
if (activeMode == MODE_YANDEX) uiState = STATE_YANDEX;
else if (activeMode == MODE_MAILRU) uiState = STATE_MAILRU;
else if (activeMode == MODE_MP3) uiState = STATE_MP3;
else uiState = STATE_RADIO;
needFullRedraw = true;
}
void irDoBack() {
switch (uiState) {
case STATE_RADIO_MENU:
case STATE_YANDEX_MENU:
case STATE_MAILRU_MENU:
case STATE_MP3_MENU:
if (activeMode == MODE_YANDEX) uiState = STATE_YANDEX;
else if (activeMode == MODE_MAILRU) uiState = STATE_MAILRU;
else if (activeMode == MODE_MP3) uiState = STATE_MP3;
else uiState = STATE_RADIO;
break;
case STATE_RADIO_ACTION:  uiState = STATE_RADIO_MENU;   break;
case STATE_YANDEX_ACTION: uiState = STATE_YANDEX_TRACKS; break;
case STATE_MAILRU_ACTION: uiState = STATE_MAILRU_MENU;  break;
case STATE_MP3_ACTION:    uiState = STATE_MP3_MENU;     break;
case STATE_YANDEX_TRACKS: uiState = STATE_YANDEX_MENU;  break;
case STATE_SOURCE_MENU:
if (activeMode == MODE_YANDEX) uiState = STATE_YANDEX;
else if (activeMode == MODE_MAILRU) uiState = STATE_MAILRU;
else if (activeMode == MODE_MP3) uiState = STATE_MP3;
else uiState = STATE_RADIO;
break;
case STATE_SETTINGS:      uiState = STATE_SOURCE_MENU; break;
case STATE_EQUALIZER:     exitEqualizerToPlayer(); break;
case STATE_WIFI_AP:       uiState = STATE_SETTINGS;    break;
case STATE_AUTO_OFF:      autoOffEditing = false; uiState = STATE_SETTINGS; break;
case STATE_SCREEN_DIM:
if (screenDimModeDropdownOpen) screenDimModeDropdownOpen = false;
else { uiState = STATE_SETTINGS; }
break;
case STATE_STARTUP_MODE: uiState = STATE_SETTINGS; break;
case STATE_SOURCE_TOGGLE: uiState = STATE_SETTINGS;    break;
case STATE_IR_LEARN:
if (irLearning) { irLearning = false; showToast("Обучение отменено", false); }
else uiState = STATE_SETTINGS;
break;
case STATE_TV_MENU: uiState = STATE_TV; tvLastRenderedSeq = 0; tvOsdUntilMs = millis() + 3500UL; break;
case STATE_TV: exitTvMode(); return;
case STATE_STANDBY: exitStandby(); return;
default: uiState = STATE_SOURCE_MENU; sourceMenuCursor = 0; break;
}
menuLastActivity = millis();
needFullRedraw = true;
}
void irDoPause() {
if (uiState == STATE_STANDBY) { exitStandby(); return; }
if (activeMode == MODE_RADIO) {
// Для живого потока пауза = остановка/переподключение (надёжнее, чем pauseResume)
if (audioPaused) { playStation(currentStation); }
else { audio.stopSong(); audioPaused = true; }
} else if ((activeMode == MODE_MP3) && !mp3Tracks.empty()) {
audio.pauseResume(); audioPaused = !audioPaused;
} else if (activeMode == MODE_YANDEX && !ymBusy) {
audio.pauseResume(); audioPaused = !audioPaused;
} else if (activeMode == MODE_MAILRU && !mrBusy && mr.hasPlayTracks()) {
audio.pauseResume(); audioPaused = !audioPaused;
}
if (audioPaused) {
vuTargetL = vuTargetR = vuPeakTargetL = vuPeakTargetR = 0.0f;
vuSmoothL = vuSmoothR = vuPeakL = vuPeakR = 0.0f;
vuLastEventMs = 0;
}
needFullRedraw = true;
}
void irDoStop() {
audio.stopSong();
audioPaused   = false;
mp3EofPending = false;
ymEofPending  = false;
mrEofPending  = false;
cancelCoverArt();
vuTargetL = vuTargetR = vuPeakTargetL = vuPeakTargetR = 0.0f;
vuSmoothL = vuSmoothR = vuPeakL = vuPeakR = 0.0f;
vuLastEventMs = 0;
showToast("Стоп", false);
needFullRedraw = true;
}
void irDoMute() {
if (volume > 0) {
irMuteSavedVol = volume;
volume = 0;
vuTargetL = vuTargetR = vuPeakTargetL = vuPeakTargetR = 0.0f;
vuSmoothL = vuSmoothR = vuPeakL = vuPeakR = 0.0f;
vuLastEventMs = 0;
showToast("Звук выключен", false);
} else {
volume = (irMuteSavedVol > 0) ? irMuteSavedVol : DEFAULT_VOLUME;
showToast("Звук включён", true);
}
audio.setVolume(volume);
applyEqualizerSettings();
needFullRedraw = true;
}
void irDoShuffle() {
if (activeMode == MODE_MP3) {
sdShuffle = !sdShuffle;
saveLastLocalPlayback();
showToast(sdShuffle ? "Случайный порядок ВКЛ" : "Случайный порядок ВЫКЛ", sdShuffle);
} else if (activeMode == MODE_MAILRU) {
mrShuffle = !mrShuffle;
persistCurrentMailruPlayback();
showToast(mrShuffle ? "Случайный порядок ВКЛ" : "Случайный порядок ВЫКЛ", mrShuffle);
} else if (activeMode == MODE_YANDEX) {
if (!ymBusy) {
audio.stopSong();
cancelCoverArt();
queueYandexCmd(YM_CMD_PLAY_FAVS, 0, true); // микс избранного
}
} else {
showToast("Недоступно для радио", false);
}
needFullRedraw = true;
}
void staroeStepItem(int dir) {
  int total = StaroeRadioSource::kLiveCount + (int)staroeSource.shelf.size();
  if (total <= 0) return;
  int cur = 0;
  if (!staroeSource.playingArchive) {
    cur = constrain(staroeSource.liveIndex, 0, StaroeRadioSource::kLiveCount - 1);
  } else {
    int idx = staroeSource.findIndexById(staroeSource.activeArchId);
    cur = (idx >= 0) ? (StaroeRadioSource::kLiveCount + idx) : 0;
  }
  int next = ((cur + dir) % total + total) % total;
  if (next < StaroeRadioSource::kLiveCount) {
    staroePlayLive(next);
  } else {
    staroePlayArchive(staroeSource.shelf[next - StaroeRadioSource::kLiveCount].id, 0);
  }
}
void irDoSkip(int dir) {
if (uiState == STATE_STANDBY) { exitStandby(); return; }
if (uiState == STATE_TV) { tvStepItem(dir); return; }
if (activeMode == MODE_STAROE) { staroeStepItem(dir); needFullRedraw = true; return; }
if (activeMode == MODE_RADIO) {
playStation(currentStation + dir);
} else if ((activeMode == MODE_MP3) && !mp3Tracks.empty()) {
if (dir > 0) playNextMp3Track(); else playPrevMp3Track();
} else if (activeMode == MODE_YANDEX && !ymBusy) {
audio.stopSong(); cancelCoverArt();
queueYandexCmd(dir > 0 ? YM_CMD_NEXT : YM_CMD_PREV, 0, dir > 0);
} else if (activeMode == MODE_MAILRU && !mrBusy) {
audio.stopSong(); cancelCoverArt();
queueMailruCmd(dir > 0 ? MR_CMD_NEXT : MR_CMD_PREV);
}
needFullRedraw = true;
}
// "Плейлист": с экрана воспроизведения открывает список (через штатный Ввод),
// из списка — возвращает к воспроизведению
void irOpenPlaylist() {
if (uiState == STATE_STANDBY) { exitStandby(); return; }
bool playback = (uiState == STATE_RADIO || uiState == STATE_MP3 ||
uiState == STATE_YANDEX || uiState == STATE_MAILRU || uiState == STATE_TV);
if (playback) irInjectOkEv = BTN_SHORT;
else irDoBack();
}
void irSelectSource(AppMode m) {
if (!sourceEnabled[(int)m]) { showToast("Источник выключен", false); return; }
switchMode(m);
scheduleAmpOn(AMP_ON_DELAY_MS);
needFullRedraw = true;
}
void handleIrAction(int a) {
noteUserActivity();
switch (a) {
case IR_UP:
case IR_DOWN:
case IR_VOL_UP:
case IR_VOL_DOWN:      irApplyStep(a, 1); break;
case IR_OK:            irInjectOkEv = BTN_SHORT; break;
case IR_BACK:          irDoBack(); break;
case IR_SOURCE_MENU:
if (uiState == STATE_STANDBY) exitStandby();
uiState = STATE_SOURCE_MENU; sourceMenuCursor = 0; needFullRedraw = true; break;
case IR_PLAYLIST:      irOpenPlaylist(); break;
case IR_PAUSE:         irDoPause(); break;
case IR_NEXT:          irDoSkip(+1); break;
case IR_PREV:          irDoSkip(-1); break;
case IR_STOP:          irDoStop(); break;
case IR_MUTE:          irDoMute(); break;
case IR_FAVORITE:      toggleCurrentFavorite(); break;
case IR_SHUFFLE:       irDoShuffle(); break;
case IR_STANDBY:       if (uiState == STATE_STANDBY) exitStandby(); else enterStandby(); break;
case IR_SRC_RADIO:     irSelectSource(MODE_RADIO);  break;
case IR_SRC_YANDEX:    irSelectSource(MODE_YANDEX); break;
case IR_SRC_MAILRU:    irSelectSource(MODE_MAILRU); break;
case IR_SRC_SD:        irSelectSource(MODE_MP3);    break;
case IR_SRC_USB:       irSelectSource(MODE_PODCAST); break;
case IR_SRC_NEXT:
if (uiState == STATE_STANDBY) exitStandby(); else cycleNextMode();
break;
default: break;
}
}
void serviceIrRemote() {
unsigned long now = millis();
// В ИК нет события "отпускание" — считаем кнопку отпущенной по тишине в эфире
if (irHoldAction >= 0 && (now - irLastFrameMs > 260UL)) irHoldAction = -1;
// Таймаут обучения, чтобы экран не залипал навсегда
if (irLearning && (now - irLearnStartMs > 15000UL)) {
irLearning = false;
showToast("Обучение отменено", false);
needFullRedraw = true;
}
if (!pinCfg.irEn || pinCfg.irPin < 0 || !irRecv) return;
if (!irRecv->decode(&irResults)) return;
decode_results r = irResults;
irRecv->resume();
bool isRepeat = r.repeat || (r.value == kRepeat);
if (!isRepeat && r.value == 0ULL) return;
if (!isRepeat) {
  irLastSeenText = typeToString(r.decode_type) + " · 0x" + uint64ToString(r.value, 16);
  irLastSeenMs   = now;
}
if (irLearning) {
  if (isRepeat || r.value == 0ULL) return;
  saveIrBinding(irLearnCursor, r);
  irLearning = false;
  showToast("Кнопка сохранена", true);
  needFullRedraw = true;
  return;
}
int action = -1;
if (isRepeat) {
  if (irHoldAction >= 0 && irActionRepeatable(irHoldAction) && (now - irLastFrameMs) < 480UL) {
    action = irHoldAction;
  }
} else {
  for (int i = 0; i < IR_ACTION_COUNT; ++i) {
    if (irKeys[i].valid && irKeys[i].code == r.value &&
        (irKeys[i].protocol == (uint16_t)r.decode_type || r.decode_type == UNKNOWN)) {
      action = i;
      break;
    }
  }
}
if (action < 0) return;
// Повторяемые действия: и NEC-повторы, и пульты, шлющие полные кадры подряд
if (irActionRepeatable(action)) {
if (irHoldAction == action && (now - irLastFrameMs) < 400UL) {
irLastFrameMs = now;
irApplyHold(action, now);
} else {
irHoldAction  = action;
irHoldStartMs = now;
irHoldLastMs  = now;
irLastFrameMs = now;
irApplyStep(action, 1);
}
irLastAction = action;
return;
}
if (isRepeat) return; // остальные кнопки автоповтор не используют
// Антидребезг для протоколов без флага REPEAT
if (action == irLastAction && (now - irLastFrameMs) < 180UL) {
irLastFrameMs = now;
return;
}
irHoldAction  = -1;
irLastAction  = action;
irLastFrameMs = now;
handleIrAction(action);
}
#endif
void setup() {
Serial.begin(115200);
loadPinConfig(); // Загружаем пины из NVS (или по умолчанию + защита от boot-loop / BOOT-сброс)
initAmpPower();  // Сразу держим внешний усилитель выключенным до старта I2S (без щелчка)
delay(300);
if (psramFound()) {
int tlsAllocatorResult = mbedtls_platform_set_calloc_free(tlsMbedtlsCalloc, tlsMbedtlsFree);
if (tlsAllocatorResult != 0) {
Serial.printf("[TLS] Failed to install mbedTLS allocator: %d\n", tlsAllocatorResult);
}
}
if (pinCfg.ledPin >= 0) {
standbyLedPwmReady = ledcAttach(pinCfg.ledPin, 5000, 8);
if (standbyLedPwmReady) {
ledcWrite(pinCfg.ledPin, STANDBY_LED_ACTIVE_HIGH ? 0 : 255);
} else {
Serial.println("[LED] Не удалось включить PWM светодиода ожидания");
}
}
applyButtonPins();
initEncoder();
tft.initPanel(pinCfg);
if (!tft.isHeadless) {
tft.init();
applyTftRotation();
tft.invertDisplay(pinCfg.tftInvert);
tft.setBrightness(activeBrightness);
canvas.setPsram(true);
canvas.setColorDepth(16);
if (canvas.createSprite(320, 240) == nullptr) {
  Serial.printf("[MEM] canvas sprite 320x240 allocation failed (freePSRAM=%u)\n",
                (unsigned)ESP.getFreePsram());
}
coverSprite.setPsram(true);
coverSprite.setColorDepth(16);
if (coverSprite.createSprite(COVER_SIZE, COVER_SIZE) == nullptr) {
  Serial.printf("[MEM] coverSprite %dx%d allocation failed (freePSRAM=%u)\n",
                COVER_SIZE, COVER_SIZE, (unsigned)ESP.getFreePsram());
}
brandLogoBigSprite.setPsram(true);
brandLogoBigSprite.setColorDepth(16);
if (brandLogoBigSprite.createSprite(232, 232) != nullptr) {
  brandLogoBigSprite.fillScreen(TFT_BLACK);
  brandLogoBigSprite.drawJpg(kBrandLogoJpg, kBrandLogoJpgLen, 0, 0);
}
brandLogoSprite.setPsram(true);
brandLogoSprite.setColorDepth(16);
if (brandLogoSprite.createSprite(COVER_SIZE, COVER_SIZE) != nullptr) {
  brandLogoSprite.fillScreen(TFT_BLACK);
  brandLogoSprite.drawJpg(kBrandLogoJpg, kBrandLogoJpgLen, 0, 0, COVER_SIZE, COVER_SIZE, 0, 0,
                          (float)COVER_SIZE / 232.0f);
}
touchInput.begin(
  pinCfg.touchType, pinCfg.touchCs, pinCfg.tftSclk, pinCfg.tftMosi, pinCfg.touchMiso,
  pinCfg.touchIrq, pinCfg.touchSda, pinCfg.touchScl, pinCfg.touchRst, tft.isLarge480,
  [](int16_t& rx, int16_t& ry) -> bool {
    lgfx::touch_point_t tp;
    if (tft.getTouchRaw(&tp, 1) > 0) { rx = tp.x; ry = tp.y; return true; }
    return false;
  }
);
} else {
  Serial.println("[TFT] Headless mode enabled (display disabled, PSRAM/CPU saved)");
}
if (!LittleFS.begin(true)) {
Serial.println("[FS] LittleFS mount failed");
}
loadStations();
loadStartupSettings();
loadLastPlaybackState();
loadScreenDimSettings();
loadSourceSettings();
if (screenDimSettingsNeedsMigration) {
  saveSourceSettings();
  saveScreenDimSettings();
  screenDimSettingsNeedsMigration = false;
}
loadAutoOffSettings();
loadAlarmSettings();
mqttHa.begin();
iptvSource.begin();
loadMqttSettings();
loadDlnaSettings();
loadEqualizerSettings();
loadAudioPrefs();
loadStandbySettings();
noteUserActivity();
if (startupMode == 0 && lastPlaybackValid) {
  activeMode = lastPlayedMode;
  if (activeMode == MODE_RADIO && lastRadioUrl.length() > 0) {
    for (int i = 0; i < (int)stations.size(); ++i) {
      if (stations[i].url == lastRadioUrl) { currentStation = i; break; }
    }
  }
  if (activeMode == MODE_MP3) activeLocalUsb = lastLocalUsb;
}
if (!sourceEnabled[(int)activeMode]) { for(int i=0;i<6;i++) if(sourceEnabled[i]) { activeMode=(AppMode)i; break; } }
#if ENABLE_IR_REMOTE
loadIrBindings();
if (pinCfg.irEn && pinCfg.irPin >= 0) {
  pinMode(pinCfg.irPin, INPUT_PULLUP);
  irRecv = new IRrecv((uint16_t)pinCfg.irPin, 1024, 15, true);
  irRecv->setTolerance(30);
  irRecv->enableIRIn();
}
#endif
#if ENABLE_USB_HOST
USBHost.setCore(0);
if (!USBHost.begin()) {
Serial.println("[USB] USBHost.begin() failed. Проверь USB Mode = USB-OTG (TinyUSB) и отключённый USB CDC On Boot.");
}
#endif
loadWeatherConfig();
loadWifiCreds();
ym.init();
mr.init();
bookSource.begin();
lbookSource.begin();
podcastSource.begin();
staroeSource.begin();
mdsSource.begin();
torrSource.begin();
mountAndScanSD();
loadAllFavorites();
#if ENABLE_USB_HOST
// Дать USB Host успеть обнаружить флешку до старта заставки/звука XP.
{
  uint32_t usbBootDeadline = millis() + 1500UL;
  while (millis() < usbBootDeadline) {
    USBHost.task();
    if (USBHostMSC.mounted()) break;
    delay(10);
  }
  if (USBHostMSC.mounted() && !usbMounted) {
    usbMountAttempted = true;
    usbMountLastAttemptMs = millis();
    if (USBMSCFS.begin(USB_MOUNT_PATH, 10, false)) {
      usbMounted = true;
      Serial.println("[USB] Флешка смонтирована для загрузочного звука XP");
    } else {
      usbMounted = false;
      Serial.println("[USB] USBMSCFS.begin() failed при загрузке XP");
    }
  }
}
#endif
// Инициализируем I2S ЦАП заранее, чтобы стартовый звук Windows XP играл через PCM5100A
Audio::audio_info_callback = handleAudioInfo;
audio.settings.VU_LEVEL = true;
audio.settings.SPECTRUM = true;
audio.settings.SP_BARS_ATTACK_STEP = 160;
audio.settings.SP_BARS_RELEASE_STEP = 24;
audio.settings.SP_PEAK_ATTACK_STEP = 220;
audio.settings.SP_PEAK_RELEASE_STEP = 12;
audio.settings.SP_PEAK_HOLD_CYCLES = 3;
audio.setConnectionTimeout(2500, 6000);
// Аудио-декодер на ядре 0: loop() (ядро 1, ARDUINO_RUNNING_CORE=1) не конкурирует
// с декодированием. Раньше оба были на ядре 1 — станции с битрейтом >120 кбит/с
// заикались из-за нехватки CPU на одном ядре.
audio.setAudioTaskCore(0);
audio.setPinout(pinCfg.i2sBclk, pinCfg.i2sLrc, pinCfg.i2sDout);
audio.setVolume(volume);
applyEqualizerSettings();
// Старый ЭЛТ-монитор -> BIOS POST -> Windows XP (~3 с, мелодия на последней секунде)
bootSoundActive = standbyOnBoot ? false : runXpBootSequence(canvas, audio, sdMounted, usbMounted, volume, enableAmpBeforeBootSound);
if (bootSoundActive) bootSoundEndMs = millis() + 2600UL;
Serial.printf("[SYS] FW=%s, ResetReason=%d, freeDRAM=%u, freePSRAM=%u\n", FW_VERSION,
(int)esp_reset_reason(), (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getFreePsram());
netMutex    = xSemaphoreCreateMutex();
ym.setMutex(netMutex);
coverJpgBuf = (uint8_t*)ps_malloc(COVER_MAX_BYTES);
if (!coverJpgBuf) {
  Serial.printf("[COVER] ps_malloc(%u) failed, freePSRAM=%u\n",
                (unsigned)COVER_MAX_BYTES, (unsigned)ESP.getFreePsram());
}
if (netMutex) {
xTaskCreatePinnedToCore(netBackgroundTask, "netBgTask", 16384, nullptr, 1, nullptr, 1);
}
esp_register_freertos_idle_hook_for_cpu(sysIdleHook0, 0);
esp_register_freertos_idle_hook_for_cpu(sysIdleHook1, 1);
esp_register_freertos_tick_hook_for_cpu(sysTickHook0, 0);
esp_register_freertos_tick_hook_for_cpu(sysTickHook1, 1);
sysChipTempC = temperatureRead();
if (standbyOnBoot) {
  // Спящий режим имеет приоритет над любым выбранным режимом запуска,
  // но Wi-Fi обязательно поднимаем в фоне (для NTP-часов, веб-интерфейса и выхода из сна).
  beginWifiConnectionBackground();
  enterStandby();
} else if (startupMode == 1) {
  startupSourceMenuActive = true;
  startupNetworkModePending = false;
  uiState = STATE_SOURCE_MENU;
  sourceMenuCursor = 0;
  beginWifiConnectionBackground(); // выбор источника доступен сразу, сеть поднимается в фоне
  needFullRedraw = true;
} else if (activeMode == MODE_LBOOK) {
  beginWifiConnectionBackground();
  enterLocalBookMode();
} else if (activeMode == MODE_MP3) {
  beginWifiConnectionBackground(); // локальное воспроизведение не ждёт Wi-Fi
  activeLocalUsb = lastLocalUsb;
  if (!activeLocalUsb) {
    if (!restoreLastLocalPlayback()) enterMp3Mode();
  } else {
    startupLocalRestorePending = lastPlaybackValid && lastPlayedMode == MODE_MP3 && lastLocalUsb;
    localModeStartPending = !startupLocalRestorePending;
    if (usbMounted) {
      mountAndScanUSB();
      if (startupLocalRestorePending) {
        if (!restoreLastLocalPlayback()) { startupLocalRestorePending = false; enterMp3Mode(); }
      } else enterMp3Mode();
    } else {
      startupLocalRestorePending = lastPlaybackValid && lastPlayedMode == MODE_MP3 && lastLocalUsb;
      enterMp3Mode();
    }
  }
} else {
  // Для сетевых источников оставляем экран подключения Wi-Fi и ждём сеть.
  connectWiFi();
  if (WiFi.status() == WL_CONNECTED) {
    MDNS.end(); // защита от двойной инициализации mDNS
    MDNS.begin(MDNS_NAME);
    configTzTime(tzInfo.c_str(), NTP_SERVER_1, NTP_SERVER_2);
    setupWebServer();
  }
  if (activeMode == MODE_YANDEX) {
    startupRestoreYandexPending = lastPlaybackValid && lastPlayedMode == MODE_YANDEX && lastYmTrackId.length() > 0;
    if (startupRestoreYandexPending) { ymSourceIdx = lastYmSourceIndex; }
    enterYandexMode();
  } else if (activeMode == MODE_MAILRU) {
    startupRestoreMailruPending = lastPlaybackValid && lastPlayedMode == MODE_MAILRU && lastMrTrackWeblink.length() > 0;
    enterMailruMode();
  } else if (activeMode == MODE_PODCAST) {
    enterPodcastMode();
  } else if (activeMode == MODE_BOOK) {
    enterBookMode();
  } else if (activeMode == MODE_STAROE) {
    enterStaroeMode();
  } else {
    playStation(currentStation);
  }
}
if (!ampIsOn && !standbyOnBoot) scheduleAmpOn(AMP_ON_DELAY_MS);
}
// Прогрессивная перемотка для книг и подкастов: 30с -> 1м -> 2м -> 5м -> 10м (сброс через 2.5с или при смене направления)
static int spokenProgressiveSeek(int dir) {
  if (!audio.isRunning() || audioPaused || audio.getBitRate() == 0 || audio.getFileSize() <= 4096 || audio.getAudioFileDuration() == 0) {
    showToast("Поток загружается...", false);
    return 0;
  }
  static unsigned long lastTapMs = 0;
  static int lastDir = 0;
  static int combo = 0;
  const unsigned long now = millis();
  if (dir == lastDir && (now - lastTapMs) <= 2500UL) {
    combo = min(combo + 1, 4);
  } else {
    combo = 0;
  }
  lastDir = dir;
  lastTapMs = now;
  static const int stepsSec[5] = { 30, 60, 120, 300, 600 };
  int delta = dir * stepsSec[combo];
  audio.setTimeOffset(delta);
  char msg[24];
  if (stepsSec[combo] < 60) snprintf(msg, sizeof(msg), "%s%d сек", dir > 0 ? "+" : "-", stepsSec[combo]);
  else snprintf(msg, sizeof(msg), "%s%d мин", dir > 0 ? "+" : "-", stepsSec[combo] / 60);
  showToast(msg, true);
  return delta;
}
void loop() {
serviceSystemMonitor();
serviceTvAudio();
#if ENABLE_USB_HOST
serviceUsbHost();
#endif
#if ENABLE_IR_REMOTE
serviceIrRemote();
#endif
serviceScreenDim();
serviceAutoOff();
serviceAlarms();
serviceMqttCommands();
serviceDlnaCommands();
serviceTouchInput();
radioRec.serviceFlush();
{
  static uint32_t lastRecRedrawSec = 0xFFFFFFFFUL;
  if (radioRec.isRecording()) {
    uint32_t rs = radioRec.elapsedSec();
    if (rs != lastRecRedrawSec) { lastRecRedrawSec = rs; needFullRedraw = true; }
  } else if (lastRecRedrawSec != 0xFFFFFFFFUL) {
    lastRecRedrawSec = 0xFFFFFFFFUL;
    needFullRedraw = true;
  }
}
syncMqttState(false);
serviceStandbyLed();
serviceWifiAp();
if (pendingRadioPlayIdx >= 0) {
  int idxToPlay = pendingRadioPlayIdx;
  bool keepM = pendingRadioKeepMenu;
  pendingRadioPlayIdx = -1;
  pendingRadioKeepMenu = false;
  playStation(idxToPlay);
  if (keepM) {
    uiState = STATE_RADIO_MENU;
    menuLastActivity = millis();
  }
}
if (staReconnectRequested && !wifiCreds.empty()) {
staReconnectRequested = false;
activeWifiSsid = wifiCreds[0].ssid;
WiFi.disconnect(false);
WiFi.begin(wifiCreds[0].ssid.c_str(), wifiCreds[0].pass.c_str());
wasWifiConnected = false;
needFullRedraw = true;
}
bool wifiNow = (WiFi.status() == WL_CONNECTED);
static unsigned long lastReconnectMs = 0;
if (!wifiNow) {
if (wasWifiConnected) {
wasWifiConnected = false;
if (activeMode != MODE_MP3 && activeMode != MODE_LBOOK) audio.stopSong();
needFullRedraw = true;
}
if (wifiBackgroundConnect && !wifiCreds.empty()) {
  if (millis() - wifiBackgroundCredStartMs >= 12000UL) {
    wifiBackgroundCredStartMs = millis();
    wifiBackgroundCredIndex = (uint8_t)((wifiBackgroundCredIndex + 1) % wifiCreds.size());
    activeWifiSsid = wifiCreds[wifiBackgroundCredIndex].ssid;
    WiFi.disconnect(false);
    WiFi.begin(wifiCreds[wifiBackgroundCredIndex].ssid.c_str(), wifiCreds[wifiBackgroundCredIndex].pass.c_str());
  }
} else if (millis() - lastReconnectMs >= 10000) {
lastReconnectMs = millis();
WiFi.reconnect();
}
} else if (!wasWifiConnected) {
wasWifiConnected = true;
wifiBackgroundConnect = false;
MDNS.end(); // FIX: освобождаем прежнюю mDNS-задачу перед повторной инициализацией (иначе утечка стека и abort)
MDNS.begin(MDNS_NAME);
configTzTime(tzInfo.c_str(), NTP_SERVER_1, NTP_SERVER_2);
setupWebServer();
if (uiState != STATE_STANDBY && startupNetworkModePending) {
  startupNetworkModePending = false;
  if (activeMode == MODE_RADIO) playStation(currentStation);
  else if (activeMode == MODE_YANDEX) enterYandexMode();
  else if (activeMode == MODE_MAILRU) enterMailruMode();
  else if (activeMode == MODE_PODCAST) enterPodcastMode();
  else if (activeMode == MODE_BOOK) enterBookMode();
} else if (uiState != STATE_STANDBY && !startupSourceMenuActive) {
  if (activeMode == MODE_RADIO) playStation(currentStation);
  else if (activeMode == MODE_YANDEX) enterYandexMode();
  else if (activeMode == MODE_MAILRU) enterMailruMode();
  else if (activeMode == MODE_PODCAST) enterPodcastMode();
  else if (activeMode == MODE_BOOK) enterBookMode();
}
needFullRedraw = true;
}
if (wifiNow || apPortalActive) {
  static unsigned long lastWebPollMs = 0;
  const unsigned long nowWeb = millis();
  if (nowWeb - lastWebPollMs >= 5UL) {
    lastWebPollMs = nowWeb;
    server.handleClient();
  }
}
syncAudioDspSettings();
serviceRadioStreamWatchdog();
bool clearYandexPlayer = false;
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
clearYandexPlayer = ymTokenClearPending;
ymTokenClearPending = false;
if (netMutex) xSemaphoreGive(netMutex);
if (clearYandexPlayer && activeMode == MODE_YANDEX) {
audio.stopSong();
trackName = "";
trackArtist = "";
streamRawTitle = "";
needFullRedraw = true;
}
bool gotNewAudioBytes = false;
if (uiState != STATE_STANDBY) {
if ((activeMode == MODE_MP3 && activeLocalUsb) || (activeMode == MODE_LBOOK && lbookSource.isBookUsb())) {
  if (audio.isRunning() && !usbStreamReady) {
    for (int step = 0; step < 16 && audio.isRunning() && !usbStreamReady; ++step) {
      uint32_t beforeFill = audio.inBufferFilled();
      audio.loop();
      if (audio.inBufferFilled() > beforeFill) gotNewAudioBytes = true;
      if (usbStreamReady) break;
      if (usbAudioBufferedBytes() == 0 && audio.inBufferFilled() == beforeFill) break;
    }
  } else {
    uint32_t b0 = audio.inBufferFilled();
    audio.loop();
    if (audio.inBufferFilled() > b0) gotNewAudioBytes = true;
    if (audio.isRunning() && usbAudioBufferedBytes() > 0 && audio.inBufferFree() > 16384) {
      uint32_t b1 = audio.inBufferFilled();
      audio.loop();
      if (audio.inBufferFilled() > b1) gotNewAudioBytes = true;
    }
  }
} else if (activeMode == MODE_MP3 || activeMode == MODE_LBOOK || wifiNow) {
  uint32_t rxBefore0 = g_audioNetRxBytes;
  uint32_t before0 = audio.inBufferFilled();
  audio.loop();
  if (g_audioNetRxBytes != rxBefore0 || audio.inBufferFilled() > before0) gotNewAudioBytes = true;
  if (gotNewAudioBytes && (activeMode == MODE_BOOK || activeMode == MODE_PODCAST || activeMode == MODE_RADIO || activeMode == MODE_YANDEX || activeMode == MODE_MAILRU || activeMode == MODE_STAROE || activeMode == MODE_TORRENT || activeMode == MODE_MDS) && audio.isRunning() && audio.inBufferFree() > 16384) {
    const uint32_t t0 = millis();
    for (int step = 0; step < 8 && audio.isRunning() && audio.inBufferFree() > 16384 && (millis() - t0) < 15; ++step) {
      uint32_t rxB = g_audioNetRxBytes;
      uint32_t before = audio.inBufferFilled();
      audio.loop();
      if (g_audioNetRxBytes == rxB && audio.inBufferFilled() <= before) break;
    }
  }
}
}
// Возобновление позиции внутри главы аудиокниги после старта потока.
// ПРИМЕНЯЕМ только когда файл полностью распознан (есть размер файла, длительность
// и битрейт). Если применить слишком рано (пока m_audioDataSize == 0), библиотека
// считает m_samples_since_start с делением на 0 → время прыгает/сбрасывается.
if (bookResumePos > 0 && activeMode == MODE_BOOK) {
  if (audio.isRunning() && audio.getBitRate() > 0 &&
      audio.getFileSize() > 0 && audio.getAudioFileDuration() > 0) {
    uint32_t fsize = audio.getFileSize();
    uint32_t pos = bookResumePos;
    if (pos >= fsize) {
      // Сохранённая позиция вне файла → начинаем с начала
      Serial.printf("[Book] resume pos %u >= fileSize %u -> start from 0\n", pos, fsize);
      bookResumePos = 0;
    } else {
      if (audio.setAudioFilePosition(pos)) {
        Serial.printf("[Book] resumed at %u bytes\n", pos);
      }
      bookResumePos = 0;
    }
  } else if (bookResumeWaitStartMs > 0 && millis() - bookResumeWaitStartMs > 8000) {
    // Долго не готово (нет размера/длительности) — начинаем с начала, чтобы не залипнуть
    Serial.printf("[Book] resume timeout -> start from 0\n");
    bookResumePos = 0;
  }
}
// «Сторож» позиции аудиокниги. Аудиобиблиотека при «потере потока» или серии
// повреждённых MP3-кадров сама переподключается к URL (connecttohost) — и
// воспроизведение главы начинается с нуля. Ловим сброс позиции и возвращаем её
// через setAudioFilePosition (knigavuhe.org поддерживает Accept-Ranges: bytes).
if (activeMode == MODE_BOOK && uiState != STATE_STANDBY && !audioPaused) {
  const unsigned long nowW = millis();
  if (audio.isRunning()) {
    const uint32_t curPos = audio.getAudioFilePosition();
    if (bookWatchLastMs == 0 || nowW - bookWatchLastMs >= 200) {
      // Детект сброса: раньше была приличная позиция, а теперь она почти нулевая.
      const bool dropped = (bookWatchPos > 300000UL) && (curPos < 60000UL) &&
                           (curPos + 200000UL < bookWatchPos);
      if (dropped && bookRestorePos == 0) {
        bookRestorePos = bookWatchPos;
        bookRestoreStartMs = nowW;
        Serial.printf("[Book] position dropped %u -> %u, will restore\n", bookWatchPos, curPos);
      } else if (curPos > bookWatchPos && bookRestorePos == 0) {
        bookWatchPos = curPos;
      }
      bookWatchLastPos = curPos;
      bookWatchLastMs = nowW;
    }
  }
  // Применяем восстановление, когда поток снова полностью готов.
  if (bookRestorePos > 0) {
    if (audio.isRunning() && audio.getBitRate() > 0 &&
        audio.getFileSize() > 0 && audio.getAudioFileDuration() > 0) {
      uint32_t fsize = audio.getFileSize();
      if (bookRestorePos >= fsize) { bookRestorePos = 0; }
      else if (audio.setAudioFilePosition(bookRestorePos)) {
        Serial.printf("[Book] restored position at %u bytes\n", bookRestorePos);
        bookRestorePos = 0;
        bookWatchPos = audio.getAudioFilePosition();
      }
    } else if (nowW - bookRestoreStartMs > 15000UL) {
      // Не дождались готовности — сдаёмся (не залипаем).
      Serial.printf("[Book] restore timeout (%u bytes)\n", bookRestorePos);
      bookRestorePos = 0;
      bookWatchPos = 0;
    }
  }
}
// Периодическое сохранение позиции внутри главы аудиокниги (раз в 60 с и через 1.5 с после перемотки)
if (activeMode == MODE_BOOK && uiState != STATE_STANDBY && !audioPaused && audio.isRunning()) {
static unsigned long lastBookSaveMs = 0;
const unsigned long nowB = millis();
const bool bSoon = (bookSaveSoonAtMs > 0 && (long)(nowB - bookSaveSoonAtMs) >= 0);
if (bSoon || (nowB - lastBookSaveMs > 60000UL)) {
  lastBookSaveMs = nowB;
  if (bSoon) bookSaveSoonAtMs = 0;
  uint32_t curP = audio.getAudioFilePosition();
  if (curP > 0) {
    bookWatchPos = curP;
    bookSource.saveProgress(curP);
  }
}
}
// Возобновление позиции внутри главы локальной аудиокниги (SD/USB)
if (lbookResumePos > 0 && activeMode == MODE_LBOOK) {
  const unsigned long nowR = millis();
  if (audio.isRunning() && audio.getBitRate() > 0 && audio.getFileSize() > 0 && audio.getAudioFileDuration() > 0) {
    uint32_t fsize = audio.getFileSize();
    if (lbookResumePos >= fsize) {
      lbookResumePos = 0;
    } else if (lbookResumeRetryAtMs == 0 || (long)(nowR - lbookResumeRetryAtMs) >= 0) {
      if (audio.setAudioFilePosition(lbookResumePos)) {
        Serial.printf("[LBook] resumed at %u bytes\n", (unsigned)lbookResumePos);
        lbookResumePos = 0;
      } else if (lbookResumeWaitStartMs > 0 && (nowR - lbookResumeWaitStartMs) > 8000UL) {
        Serial.printf("[LBook] resume timeout at %u bytes\n", (unsigned)lbookResumePos);
        lbookResumePos = 0;
      } else {
        // Повторяем через 60 мс, пока m_f_stream внутри ESP32-audioI2S не станет готов
        lbookResumeRetryAtMs = nowR + 60UL;
      }
    }
  } else if (lbookResumeWaitStartMs > 0 && (nowR - lbookResumeWaitStartMs) > 8000UL) {
    lbookResumePos = 0;
  }
}
// Автосохранение позиции локальной аудиокниги раз в 15 с (и через 1.5 с после перемотки ±30 с)
if (activeMode == MODE_LBOOK && uiState != STATE_STANDBY && !audioPaused && audio.isRunning() && lbookResumePos == 0) {
  static unsigned long lastLbookSaveMs = 0;
  const unsigned long nowS = millis();
  const bool soonDue = (lbookSaveSoonAtMs > 0 && (long)(nowS - lbookSaveSoonAtMs) >= 0);
  if (soonDue || (nowS - lastLbookSaveMs > 15000UL)) {
    lastLbookSaveMs = nowS;
    if (soonDue) lbookSaveSoonAtMs = 0;
    saveCurrentLbookProgressSafe();
  }
}
// Автопереход к следующей главе локальной аудиокниги
if (lbookEofPending) {
  lbookEofPending = false;
  if (activeMode == MODE_LBOOK && uiState != STATE_STANDBY) {
    audio.stopSong();
    cancelCoverArt();
    lbookResumePos = 0;
    if (lbookSource.nextChapter()) {
      lbookPlayCurrentChapter(0);
    } else {
      lbookSource.saveProgress(0);
      audioPaused = true;
      needFullRedraw = true;
    }
  }
}
// --- Обработка Подкастов (RSS-результат, восстановление позиции, автосохранение, EOF) ---
servicePodcastResult();
if (podResumePos > 0 && activeMode == MODE_PODCAST) {
  const unsigned long nowR = millis();
  if (audio.isRunning() && audio.getBitRate() > 0 && audio.getFileSize() > 0 && audio.getAudioFileDuration() > 0) {
    uint32_t fsize = audio.getFileSize();
    if (podResumePos >= fsize) {
      podResumePos = 0;
    } else if (podResumeRetryAtMs == 0 || (long)(nowR - podResumeRetryAtMs) >= 0) {
      if (audio.setAudioFilePosition(podResumePos)) {
        Serial.printf("[Podcast] resumed at %u bytes\n", (unsigned)podResumePos);
        podResumePos = 0;
      } else if (podResumeWaitStartMs > 0 && (nowR - podResumeWaitStartMs) > 8000UL) {
        podResumePos = 0;
      } else {
        podResumeRetryAtMs = nowR + 60UL;
      }
    }
  } else if (podResumeWaitStartMs > 0 && (nowR - podResumeWaitStartMs) > 8000UL) {
    podResumePos = 0;
  }
}
if (staroeResumePos > 0 && activeMode == MODE_STAROE && staroeSource.playingArchive) {
  uint32_t fsize = audio.getFileSize();
  if (fsize > 4096) {
    if (staroeResumePos >= fsize) {
      staroeResumePos = 0;
    } else if (audio.setAudioFilePosition(staroeResumePos)) {
      staroeResumePos = 0;
    } else if (millis() - staroeResumeWaitStartMs > 6000UL) {
      staroeResumePos = 0;
    }
  } else if (millis() - staroeResumeWaitStartMs > 6000UL) {
    staroeResumePos = 0;
  }
}
if (activeMode == MODE_STAROE && staroeSource.playingArchive && uiState != STATE_STANDBY && !audioPaused && audio.isRunning() && staroeResumePos == 0) {
  if (millis() - staroeLastSaveMs >= 15000UL) {
    staroeLastSaveMs = millis();
    saveCurrentStaroeProgressSafe();
  }
}
if (activeMode == MODE_PODCAST && uiState != STATE_STANDBY && !audioPaused && audio.isRunning() && podResumePos == 0) {
  static unsigned long lastPodSaveMs = 0;
  const unsigned long nowS = millis();
  const bool soonDue = (podSaveSoonAtMs > 0 && (long)(nowS - podSaveSoonAtMs) >= 0);
  if (soonDue || (nowS - lastPodSaveMs > 15000UL)) {
    lastPodSaveMs = nowS;
    if (soonDue) podSaveSoonAtMs = 0;
    saveCurrentPodcastProgressSafe();
  }
}
if (ghOtaRestartPending) {
  ghOtaRestartPending = false;
  renderFullScreen();
  delay(800);
  ESP.restart();
}
if (ghCheckEnabled && ghAutoUpdate && ghUpdateAvail && !ghOtaRunning && !ghOtaStartPending &&
    uiState == STATE_STANDBY && WiFi.status() == WL_CONNECTED &&
    ghLatestUrl.length() > 10 && standbyEnteredMs > 0 && (millis() - standbyEnteredMs) >= 30000UL) {
  ghOtaStartPending = true;
}
if (torrAutoPlayReady) {
  torrAutoPlayReady = false;
  if (!torrSource.tracks.empty()) {
    torrPlayTrack(torrAutoPlayIdx);
  }
}
if (mdsPlayReady) {
  String rk, rt, ru;
  if (netMutex && xSemaphoreTake(netMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
    rk = mdsReadyKey; rt = mdsReadyTitle; ru = mdsReadyUrl;
    mdsPlayReady = false;
    xSemaphoreGive(netMutex);
  } else {
    mdsPlayReady = false;
  }
  if (rk.length() >= 8 && ru.length() > 12) {
    mdsStartResolvedTrack(rk, rt, ru, 0);
  }
}
if (activeMode == MODE_MDS && uiState != STATE_STANDBY) {
  const unsigned long nowM = millis();
  if (mdsSource.playingArchive) {
    // 1) Надёжное возобновление позиции (ждём готовности заголовка MP3 и подтверждения seek)
    if (mdsResumePos > 0) {
      if (audio.isRunning() && audio.getFileSize() > 0 && audio.getBitRate() > 0) {
        uint32_t fsz = audio.getFileSize();
        mdsLastFileSize = fsz;
        if (mdsResumePos >= fsz) {
          mdsResumePos = 0;
          mdsResumeWaitStartMs = 0;
        } else if (audio.setAudioFilePosition(mdsResumePos)) {
          Serial.printf("[MDS] resumed at %u / %u bytes\n", (unsigned)mdsResumePos, (unsigned)fsz);
          mdsWatchPos = mdsResumePos;
          mdsProgressAtMs = nowM;
          mdsResumePos = 0;
          mdsResumeWaitStartMs = 0;
        }
      } else if (mdsResumeWaitStartMs > 0 && (nowM - mdsResumeWaitStartMs) > 12000UL) {
        mdsResumePos = 0;
        mdsResumeWaitStartMs = 0;
      }
    }
    // 2) Сторож сброса позиции на 0:00 (при внутреннем переподключении ESP32-audioI2S)
    if (!audioPaused && mdsResumePos == 0 && audio.isRunning()) {
      if (mdsWatchLastMs == 0 || (nowM - mdsWatchLastMs) >= 250UL) {
        mdsWatchLastMs = nowM;
        uint32_t fsz = audio.getFileSize();
        if (fsz > 0) mdsLastFileSize = fsz;
        uint32_t curPos = audio.getAudioFilePosition();
        const bool dropped = (mdsWatchPos > 150000UL) && (curPos < 60000UL) &&
                             (curPos + 150000UL < mdsWatchPos);
        if (dropped && mdsRestorePos == 0) {
          mdsRestorePos = mdsWatchPos;
          mdsRestoreStartMs = nowM;
          Serial.printf("[MDS] position dropped %u -> %u, restoring\n", (unsigned)mdsWatchPos, (unsigned)curPos);
        } else if (curPos > 0 && mdsRestorePos == 0) {
          if (curPos != mdsWatchPos) {
            mdsProgressAtMs = nowM;
            if (mdsReconnectRetries > 0 && curPos > mdsLastRetryPos + 65536UL) {
              mdsReconnectRetries = 0;
            }
          }
          mdsWatchPos = curPos;
        }
      }
    }
    if (mdsRestorePos > 0) {
      if (audio.isRunning() && audio.getBitRate() > 0 && audio.getFileSize() > 0) {
        uint32_t fsz = audio.getFileSize();
        if (mdsRestorePos >= fsz) {
          mdsRestorePos = 0;
        } else if (audio.setAudioFilePosition(mdsRestorePos)) {
          Serial.printf("[MDS] restored position at %u bytes\n", (unsigned)mdsRestorePos);
          mdsWatchPos = mdsRestorePos;
          mdsProgressAtMs = nowM;
          mdsRestorePos = 0;
        }
      } else if (nowM - mdsRestoreStartMs > 15000UL) {
        mdsRestorePos = 0;
        mdsWatchPos = 0;
      }
    }
    // 3) Периодическое сохранение позиции на полке
    if (audio.isRunning() && !audioPaused && mdsResumePos == 0 && mdsRestorePos == 0 && (nowM - mdsLastSaveMs) >= 15000UL) {
      mdsLastSaveMs = nowM;
      saveCurrentMdsProgressSafe();
    }
    // 4) Автопереподключение при обрыве / зависании соединения x-c.su (~10 мин)
    if (!audioPaused && mdsResumePos == 0 && mdsRestorePos == 0 && !mdsEofPending && WiFi.status() == WL_CONNECTED) {
      const bool stopped = !audio.isRunning() && (nowM - mdsProgressAtMs >= 3500UL);
      const bool stalled = audio.isRunning() && (mdsWatchPos > 0) && (nowM - mdsProgressAtMs >= 14000UL);
      if ((stopped || stalled) && (nowM - mdsLastReconnectMs >= 12000UL) && mdsReconnectRetries < 4) {
        MdsShelfItem* curIt = mdsSource.findByKey(mdsSource.activeKey);
        if (curIt && curIt->mp3Url.startsWith("http://")) {
          mdsLastReconnectMs = nowM;
          mdsReconnectRetries++;
          mdsLastRetryPos = mdsWatchPos;
          mdsProgressAtMs = nowM;
          Serial.printf("[MDS] %s at %u bytes -> reconnect #%u\n",
                        stopped ? "stopped" : "stalled", (unsigned)mdsWatchPos, (unsigned)mdsReconnectRetries);
          audio.stopSong();
          audio.connecttohost(curIt->mp3Url.c_str());
          if (mdsWatchPos > 0) {
            mdsResumePos = mdsWatchPos;
            mdsResumeWaitStartMs = nowM;
          }
        }
      }
    }
    // 5) Защита от ложного раннего EOF (если сервер разорвал TCP в середине файла)
    if (mdsEofPending) {
      mdsEofPending = false;
      const bool prematureEof = (mdsLastFileSize > 500000UL) && (mdsWatchPos > 65536UL) &&
                                (mdsWatchPos + 250000UL < mdsLastFileSize) &&
                                (mdsReconnectRetries < 3) && (WiFi.status() == WL_CONNECTED);
      MdsShelfItem* curIt = prematureEof ? mdsSource.findByKey(mdsSource.activeKey) : nullptr;
      if (prematureEof && curIt && curIt->mp3Url.startsWith("http://")) {
        mdsLastReconnectMs = nowM;
        mdsReconnectRetries++;
        mdsLastRetryPos = mdsWatchPos;
        mdsProgressAtMs = nowM;
        Serial.printf("[MDS] premature EOF at %u / %u -> resume #%u\n",
                      (unsigned)mdsWatchPos, (unsigned)mdsLastFileSize, (unsigned)mdsReconnectRetries);
        audio.stopSong();
        audio.connecttohost(curIt->mp3Url.c_str());
        mdsResumePos = mdsWatchPos;
        mdsResumeWaitStartMs = nowM;
      } else {
        MdsShelfItem* doneIt = mdsSource.findByKey(mdsSource.activeKey);
        if (doneIt) mdsSource.updatePosition(doneIt->key, 0, doneIt->durSec);
        mdsStepTrack(+1);
      }
    }
  } else {
    // Прямой эфир МДС: автопереподключение при обрыве потока
    if (!audioPaused && !audio.isRunning() && WiFi.status() == WL_CONNECTED && (nowM - mdsLastReconnectMs >= 12000UL)) {
      mdsLastReconnectMs = nowM;
      Serial.println("[MDS] live stream dropped -> reconnecting");
      audio.connecttohost(MdsSource::kLiveUrl);
    }
  }
}
if (torrEofPending) {
  torrEofPending = false;
  if (activeMode == MODE_TORRENT && !torrSource.tracks.empty() && uiState != STATE_STANDBY) {
    if (torrSource.activeTrackIdx + 1 < (int)torrSource.tracks.size()) {
      torrPlayTrack(torrSource.activeTrackIdx + 1);
    } else {
      audio.stopSong();
      audioPaused = true;
      showToast("Раздача завершена", true);
      needFullRedraw = true;
    }
  }
}
if (staroeEofPending) {
  staroeEofPending = false;
  if (activeMode == MODE_STAROE && staroeSource.playingArchive && uiState != STATE_STANDBY) {
    int curIdx = staroeSource.findIndexById(staroeSource.activeArchId);
    if (curIdx >= 0) staroeSource.saveProgress(staroeSource.activeArchId, 0, staroeSource.shelf[curIdx].durSec);
    if (curIdx >= 0 && curIdx + 1 < (int)staroeSource.shelf.size()) {
      staroePlayArchive(staroeSource.shelf[curIdx + 1].id, 0);
    } else {
      audio.stopSong();
      audioPaused = true;
      showToast("Запись завершена", true);
      needFullRedraw = true;
    }
  }
}
if (podEofPending) {
  podEofPending = false;
  if (activeMode == MODE_PODCAST && uiState != STATE_STANDBY) {
    audio.stopSong();
    podResumePos = 0;
    if (podcastSource.nextEpisode()) {
      podcastPlayCurrentEpisode(0);
    } else {
      podcastSource.saveProgress(0);
      audioPaused = true;
      needFullRedraw = true;
    }
  }
}
// Автопереход к следующему треку по окончании MP3
if (mp3EofPending) {
mp3EofPending = false;
if ((activeMode == MODE_MP3) && uiState != STATE_STANDBY && !mp3Tracks.empty()) {
playNextMp3Track();
}
}
// Автопереход по окончании трека Яндекс Музыки (сначала закрываем TLS-поток!)
if (ymEofPending) {
ymEofPending = false;
if (activeMode == MODE_YANDEX && uiState != STATE_STANDBY && !ymBusy && ymConsecutiveFails < 3) {
audio.stopSong();
cancelCoverArt();
queueYandexCmd(YM_CMD_NEXT, 0, false);
}
}
// Автопереход по окончании трека Облака Mail.ru (сначала закрываем TLS-поток!)
if (mrEofPending) {
mrEofPending = false;
if (activeMode == MODE_MAILRU && uiState != STATE_STANDBY && !mrBusy && mrConsecutiveFails < 3) {
audio.stopSong();
cancelCoverArt();
queueMailruCmd(MR_CMD_NEXT);
}
}
// Автопереход к следующей главе аудиокниги
if (bookEofPending) {
bookEofPending = false;
if (activeMode == MODE_BOOK && uiState != STATE_STANDBY) {
int curCh = bookSource.getCurrentIndex();
int totCh = (int)bookSource.getChapterCount();
audio.stopSong();
cancelCoverArt();
bookResumePos = 0; // сброс отложенной позиции, чтобы не применить её к новой главе
bookResumeWaitStartMs = 0;
bookWatchPos = 0;        // сброс «сторожа» позиции: глава закончилась
bookWatchLastPos = 0;
bookWatchLastMs = 0;
bookRestorePos = 0;
bookRestoreStartMs = 0;
if (bookSource.nextChapter()) {
  bookSource.saveProgress(0);
  Serial.printf("[Book] EOF ch#%d/%d -> next ch#%d\n", curCh + 1, totCh, bookSource.getCurrentIndex() + 1);
  bookPlayCurrentChapter(0);
} else {
  // Книга закончена
  Serial.printf("[Book] EOF ch#%d/%d -> end of book\n", curCh + 1, totCh);
  bookSource.saveProgress(0); // сбросить позицию, чтобы следующее открытие началось с начала
  audioPaused = true;
  needFullRedraw = true;
}
}
}
processYandexStreamReady();
processMailruStreamReady();
processBookReady();
processReadyCover();
serviceRadioCoverFallback();
if (mrMenuResetPending || mrOpenMenuPending) {
bool openNow = false, resetNow = false;
xSemaphoreTake(netMutex, portMAX_DELAY);
openNow            = mrOpenMenuPending;
resetNow           = mrMenuResetPending;
mrOpenMenuPending  = false;
mrMenuResetPending = false;
xSemaphoreGive(netMutex);
if (openNow && activeMode == MODE_MAILRU && uiState == STATE_MAILRU) {
uiState = STATE_MAILRU_MENU;
menuCursor = 0;
menuLastActivity = millis();
needFullRedraw = true;
} else if (resetNow && uiState == STATE_MAILRU_MENU) {
menuCursor = 0;
menuLastActivity = millis();
needFullRedraw = true;
if (mrStatusText.length() > 0) showToast(mrStatusText, false);
}
}
// --- 1. ОТДЕЛЬНАЯ КНОПКА ЖДУЩЕГО РЕЖИМА (GPIO 4) + КНОПКА ПАУЗЫ BTN_OK (GPIO 8) ---
BtnEvent pwrEv = btnPwr.pollEvent(LONG_PRESS_MS);
if (pwrEv == BTN_SHORT || pwrEv == BTN_LONG) {
bool wasMusicSaver = musicSaverActive;
noteUserActivity();
if (alarmRinging || alarmSnoozeUntilMs > 0) {
  dismissActiveAlarm();
} else if (!wasMusicSaver) {
if (uiState == STATE_STANDBY) exitStandby();
else enterStandby();
}
}
BtnEvent pauseEv = btnPause.pollEvent(LONG_PRESS_MS);
if (pauseEv == BTN_SHORT || pauseEv == BTN_LONG) {
  bool wasMusicSaver = musicSaverActive;
  noteUserActivity();
  if (alarmRinging) {
    if (pauseEv == BTN_LONG) dismissActiveAlarm();
    else snoozeActiveAlarm();
  } else if (uiState != STATE_STANDBY && !wasMusicSaver) {
    togglePlaybackPause();
  }
}
// Отложенное включение внешнего усилителя после выхода из сна (анти-щелчок)
if (ampPendingOn && millis() >= ampTurnOnAtMs) {
ampPendingOn = false;
if (uiState != STATE_STANDBY && !ampManualMute) {
setAmpPower(true);
}
}
// Автоматическое скрытие всплывающего уведомления (Toast)
if (toastUntilMs > 0 && millis() >= toastUntilMs) {
toastUntilMs = 0;
needFullRedraw = true;
}
// --- 2. РОТАЦИОННЫЙ ЭНКОДЕР + КНОПКИ ВВЕРХ (Prev) / ВНИЗ (Next) / ВВОД ---
int encDelta = readEncoderDetents();
// --- Инъекция команд ИК-пульта и 2-го энкодера в общий тракт управления ---
int irUpSteps   = irInjectUpSteps;
int irDownSteps = irInjectDownSteps;
int enc2Delta = readEncoder2Detents();
if (enc2Delta != 0) {
  noteUserActivity();
  if (enc2Delta > 0) irUpSteps += enc2Delta;
  else irDownSteps += -enc2Delta;
}
if (!pinBootStrikesCleared && millis() > 15000UL) {
  pinBootStrikesCleared = true;
  rtcPinBootStrikes = 0;
}
BtnEvent irOkEv = irInjectOkEv;
irInjectUpSteps   = 0;
irInjectDownSteps = 0;
irInjectOkEv      = BTN_NONE;
if (irUpSteps || irDownSteps) {
noteUserActivity();
// Экраны, где курсором управляет энкодер — подаём шаги туда же
if (uiState == STATE_SOURCE_MENU || uiState == STATE_SETTINGS || uiState == STATE_ALARM || uiState == STATE_EQUALIZER || uiState == STATE_WIFI_AP || uiState == STATE_AUTO_OFF || uiState == STATE_SCREEN_DIM || uiState == STATE_STARTUP_MODE ||
uiState == STATE_SOURCE_TOGGLE || uiState == STATE_IR_LEARN ||
uiState == STATE_RADIO_ACTION  || uiState == STATE_YANDEX_ACTION ||
uiState == STATE_MAILRU_ACTION || uiState == STATE_MP3_ACTION) {
encDelta += (irDownSteps - irUpSteps);
irUpSteps = irDownSteps = 0;
}
}
if (uiState != STATE_STANDBY && encDelta != 0) {
noteUserActivity();
if (screensaverWakeGuardActive()) encDelta = 0;
}
if (uiState != STATE_STANDBY && encDelta != 0) {
static unsigned long lastEncMenuMs = 0;
unsigned long nowEnc = millis();
if (uiState == STATE_SOURCE_MENU) {
int total=3; for(int i=0;i<10;i++) if(sourceEnabled[i]) total++;
sourceMenuCursor=((sourceMenuCursor+encDelta)%total+total)%total;
needFullRedraw=true;
} else if (uiState == STATE_SETTINGS) {
if (brightnessEditing) {
  int pct = constrain((int)lroundf(activeBrightness * 100.0f / 255.0f) + encDelta * 5, 10, 100);
  activeBrightness = (uint8_t)constrain((int)lroundf(pct * 255.0f / 100.0f), 25, 255);
  tft.setBrightness(activeBrightness);
} else {
  settingsCursor=((settingsCursor+encDelta)%10+10)%10;
}
needFullRedraw=true;
} else if (uiState == STATE_ALARM) {
if (alarmEditField > 0) {
  if (alarmMenuCursor == 1 || alarmMenuCursor == 3) {
    AlarmSlot& a = alarms[alarmMenuCursor == 1 ? 0 : 1];
    if (alarmEditField == 1) a.hour = (uint8_t)(((int)a.hour + encDelta + 24) % 24);
    else a.minute = (uint8_t)(((int)a.minute + encDelta * 5 + 60) % 60);
  } else if (alarmMenuCursor == 4) {
    alarms[0].volume = (uint8_t)constrain((int)alarms[0].volume + encDelta, 1, 21);
  }
} else {
  alarmMenuCursor = ((alarmMenuCursor + encDelta) % 6 + 6) % 6;
}
needFullRedraw = true;
} else if (uiState == STATE_EQUALIZER) {
if (equalizerCursor == 0) equalizerBassDb = constrain(equalizerBassDb + encDelta, -12, 12);
else if (equalizerCursor == 1) equalizerTrebleDb = constrain(equalizerTrebleDb + encDelta, -12, 12);
else if (equalizerCursor == 2) equalizerLoudness = constrain(equalizerLoudness + encDelta, 0, 10);
else equalizerCursor = ((equalizerCursor + encDelta) % 5 + 5) % 5;
if (equalizerCursor < 3) applyEqualizerSettings();
needFullRedraw = true;
} else if (uiState == STATE_WIFI_AP) {
wifiApCursor=((wifiApCursor+encDelta)%2+2)%2; needFullRedraw=true;
} else if (uiState == STATE_SCREEN_DIM) {
if (screenDimModeDropdownOpen) {
const int optionCount = screenDimDropdownOptionCount();
int nextOption = (screenDimDropdownCursor + encDelta) % optionCount;
if (nextOption < 0) nextOption += optionCount;
screenDimDropdownCursor = nextOption;
} else {
int nextCursor = (screenDimCursor + encDelta) % 7;
if (nextCursor < 0) nextCursor += 7;
screenDimCursor = nextCursor;
}
needFullRedraw=true;
} else if (uiState == STATE_STARTUP_MODE) {
startupModeCursor = ((startupModeCursor + encDelta) % 2 + 2) % 2;
needFullRedraw = true;
} else if (uiState == STATE_AUTO_OFF) {
if (autoOffEditing) {
autoOffMinutes = constrain(autoOffMinutes + encDelta * 10, 10, 180);
if ((autoOffMinutes % 10) != 0) autoOffMinutes = ((autoOffMinutes + 5) / 10) * 10;
saveAutoOffSettings();
} else {
autoOffCursor=((autoOffCursor+encDelta)%3+3)%3;
}
needFullRedraw=true;
} else if (uiState == STATE_SOURCE_TOGGLE) {
sourceToggleCursor=((sourceToggleCursor+encDelta)%8+8)%8; needFullRedraw=true;
} else if (uiState == STATE_IR_LEARN) {
#if ENABLE_IR_REMOTE
if(!irLearning) { int n = IR_ACTION_COUNT + 1; irLearnCursor=((irLearnCursor+encDelta)%n+n)%n; }
#endif
needFullRedraw=true;
} else if (uiState == STATE_BOOK_MENU || uiState == STATE_BOOK_CHAPTERS) {
// Навигация курсора в книжных списках (полка / карточка с главами)
int bCount = 0;
if (bookScreen == BOOK_SCR_SHELF) bCount = (int)bookSource.getBookshelf().size() + 1; // +1 пункт «К плееру»
else if (bookScreen == BOOK_SCR_CARD) bCount = (int)bookSource.getChapterCount() + 1; // +1 кнопка «Удалить»
if (bCount > 0) {
  bookMenuCursor = ((bookMenuCursor + encDelta) % bCount + bCount) % bCount;
  menuLastActivity = nowEnc;
  needFullRedraw = true;
}
} else if (uiState == STATE_LBOOK_SHELF || uiState == STATE_LBOOK_CHAPTERS) {
  int lbCount = (uiState == STATE_LBOOK_SHELF) ? ((int)lbookSource.getBookshelf().size() + 1) : ((int)lbookCardChapters.size() + 2);
  if (lbCount > 0) {
    lbookMenuCursor = ((lbookMenuCursor + encDelta) % lbCount + lbCount) % lbCount;
    menuLastActivity = nowEnc;
    needFullRedraw = true;
  }
} else if (uiState == STATE_PODCAST_SHELF || uiState == STATE_PODCAST_EPISODES) {
  int pCount = (uiState == STATE_PODCAST_SHELF) ? ((int)podcastSource.getSubs().size() + 1) : ((int)podcastSource.getEpisodeCount() + 2);
  if (pCount > 0) {
    podMenuCursor = ((podMenuCursor + encDelta) % pCount + pCount) % pCount;
    menuLastActivity = nowEnc;
    needFullRedraw = true;
  }
} else if (uiState == STATE_STAROE_SHELF) {
  int srCount = 1 + StaroeRadioSource::kLiveCount + (int)staroeSource.shelf.size();
  if (srCount > 0) {
    staroeMenuCursor = ((staroeMenuCursor + encDelta) % srCount + srCount) % srCount;
    menuLastActivity = nowEnc;
    needFullRedraw = true;
  }
} else if (uiState == STATE_TORRENT_LIST) {
  int trCount = (int)torrSource.tracks.size() + 1;
  if (trCount > 0) {
    torrTrackMenuCursor = ((torrTrackMenuCursor + encDelta) % trCount + trCount) % trCount;
    menuLastActivity = nowEnc;
    needFullRedraw = true;
  }
} else if (uiState == STATE_MDS_MENU) {
  int mCount = mdsMenuInCatalog ? (1 + max(1, (int)mdsBrowseItems.size())) : (4 + (int)mdsSource.shelf.size());
  if (mCount > 0) {
    mdsMenuCursor = ((mdsMenuCursor + encDelta) % mCount + mCount) % mCount;
    menuLastActivity = nowEnc;
    needFullRedraw = true;
  }
} else if (uiState == STATE_MDS_ACTION) {
  int aCnt = mdsActionCount();
  mdsActionCursor = ((mdsActionCursor + encDelta) % aCnt + aCnt) % aCnt;
  menuLastActivity = nowEnc;
  needFullRedraw = true;
} else if (uiState == STATE_TV_MENU) {
  int tCnt = tvMenuTotalItems();
  if (tCnt > 0) {
    tvMenuCursor = ((tvMenuCursor + encDelta) % tCnt + tCnt) % tCnt;
    menuLastActivity = nowEnc;
    needFullRedraw = true;
  }
} else if (uiState == STATE_TV) {
  int newVol = constrain(volume + encDelta, 0, 21);
  if (newVol != volume) {
    volume = newVol;
    audio.setVolume(volume);
    applyEqualizerSettings();
  }
  tvOsdUntilMs = 0;
  tvVolOsdUntilMs = millis() + 2500UL;
  needFullRedraw = true;
} else if (uiState == STATE_RADIO || uiState == STATE_MP3 ||
uiState == STATE_YANDEX || uiState == STATE_MAILRU || uiState == STATE_BOOK || uiState == STATE_LBOOK || uiState == STATE_PODCAST || uiState == STATE_STAROE || uiState == STATE_TORRENT || uiState == STATE_MDS) {
// На экранах воспроизведения вращение энкодера плавно регулирует громкость (1 щелчок = 1 шаг)
int newVol = constrain(volume + encDelta, 0, 21);
if (newVol != volume) {
volume = newVol;
audio.setVolume(volume);
applyEqualizerSettings();
needFullRedraw = true;
}
} else if (uiState == STATE_RADIO_ACTION) {
radioActionCursor = ((radioActionCursor + encDelta) % 5 + 5) % 5;
menuLastActivity = nowEnc;
needFullRedraw = true;
} else if (uiState == STATE_YANDEX_ACTION || uiState == STATE_MAILRU_ACTION || uiState == STATE_MP3_ACTION) {
ctxActionCursor = ((ctxActionCursor + encDelta) % 3 + 3) % 3;
menuLastActivity = nowEnc;
needFullRedraw = true;
} else {
// В списках и файловых менеджерах: точный шаг 1 на медленном вращении, x2 при быстром прокручивании длинных списков
int n = 0;
if (uiState == STATE_RADIO_MENU) n = (int)getFilteredRadioIndices().size();
else if (uiState == STATE_YANDEX_MENU) {
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
n = (int)ym.sources.size() + (ym.queue.empty() ? 0 : 1);
if (netMutex) xSemaphoreGive(netMutex);
} else if (uiState == STATE_YANDEX_TRACKS) n = ymTracksTotalItems();
else if (uiState == STATE_MAILRU_MENU && !mrBusy) n = mrMenuTotalItems();
else if (uiState == STATE_MP3_MENU) n = sdMenuTotalItems();
if (n > 0) {
int mult = (n > 25 && (nowEnc - lastEncMenuMs < 40UL)) ? 2 : 1;
int move = encDelta * mult;
menuCursor = ((menuCursor + move) % n + n) % n;
menuLastActivity = nowEnc;
needFullRedraw = true;
}
}
lastEncMenuMs = nowEnc;
}
if (uiState != STATE_STANDBY) {
bool isPlaybackScreen = (uiState == STATE_RADIO || uiState == STATE_MP3 ||
uiState == STATE_YANDEX || uiState == STATE_MAILRU || uiState == STATE_BOOK || uiState == STATE_LBOOK || uiState == STATE_PODCAST || uiState == STATE_STAROE || uiState == STATE_TORRENT || uiState == STATE_MDS || uiState == STATE_TV);
bool isTrackCtxPopup  = (uiState == STATE_YANDEX_ACTION || uiState == STATE_MAILRU_ACTION || uiState == STATE_MP3_ACTION);
if (isPlaybackScreen) {
if (uiState == STATE_PODCAST) {
  if (irUpSteps > 0 && !screensaverWakeGuardActive()) {
    spokenProgressiveSeek(+1);
    podSaveSoonAtMs = millis() + 1500UL;
    irUpSteps = 0;
    needFullRedraw = true;
  }
  if (irDownSteps > 0 && !screensaverWakeGuardActive()) {
    spokenProgressiveSeek(-1);
    podSaveSoonAtMs = millis() + 1500UL;
    irDownSteps = 0;
    needFullRedraw = true;
  }
  BtnEvent upEvP = btnUp.pollEventDouble(TRACK_LONG_PRESS_MS, DOUBLE_TAP_MS);
  if (upEvP != BTN_NONE) noteUserActivity();
  if (!screensaverWakeGuardActive()) {
    if (upEvP == BTN_SHORT || upEvP == BTN_DOUBLE) {
      spokenProgressiveSeek(+1);
      podSaveSoonAtMs = millis() + 1500UL;
      needFullRedraw = true;
    } else if (upEvP == BTN_LONG) {
      if (podcastSource.nextEpisode()) podcastPlayCurrentEpisode(0);
      needFullRedraw = true;
    }
  }
  BtnEvent dnEvP = btnDown.pollEventDouble(TRACK_LONG_PRESS_MS, DOUBLE_TAP_MS);
  if (dnEvP != BTN_NONE) noteUserActivity();
  if (!screensaverWakeGuardActive()) {
    if (dnEvP == BTN_SHORT || dnEvP == BTN_DOUBLE) {
      spokenProgressiveSeek(-1);
      podSaveSoonAtMs = millis() + 1500UL;
      needFullRedraw = true;
    } else if (dnEvP == BTN_LONG) {
      if (podcastSource.prevEpisode()) podcastPlayCurrentEpisode(0);
      needFullRedraw = true;
    }
  }
} else if (uiState == STATE_LBOOK) {
  if (irUpSteps > 0 && !screensaverWakeGuardActive()) {
    spokenProgressiveSeek(+1);
    lbookSaveSoonAtMs = millis() + 1500UL;
    irUpSteps = 0;
    needFullRedraw = true;
  }
  if (irDownSteps > 0 && !screensaverWakeGuardActive()) {
    spokenProgressiveSeek(-1);
    lbookSaveSoonAtMs = millis() + 1500UL;
    irDownSteps = 0;
    needFullRedraw = true;
  }
  BtnEvent upEvLb = btnUp.pollEventDouble(TRACK_LONG_PRESS_MS, DOUBLE_TAP_MS);
  if (upEvLb != BTN_NONE) noteUserActivity();
  if (!screensaverWakeGuardActive()) {
    if (upEvLb == BTN_SHORT || upEvLb == BTN_DOUBLE) {
      spokenProgressiveSeek(+1);
      lbookSaveSoonAtMs = millis() + 1500UL;
      needFullRedraw = true;
    } else if (upEvLb == BTN_LONG) {
      if (lbookSource.nextChapter()) lbookPlayCurrentChapter(0);
      needFullRedraw = true;
    }
  }
  BtnEvent dnEvLb = btnDown.pollEventDouble(TRACK_LONG_PRESS_MS, DOUBLE_TAP_MS);
  if (dnEvLb != BTN_NONE) noteUserActivity();
  if (!screensaverWakeGuardActive()) {
    if (dnEvLb == BTN_SHORT || dnEvLb == BTN_DOUBLE) {
      spokenProgressiveSeek(-1);
      lbookSaveSoonAtMs = millis() + 1500UL;
      needFullRedraw = true;
    } else if (dnEvLb == BTN_LONG) {
      if (lbookSource.prevChapter()) lbookPlayCurrentChapter(0);
      needFullRedraw = true;
    }
  }
} else if (uiState == STATE_BOOK) {
  // Книга: короткий тап Prev/Next (и шаги ИК) — прогрессивная перемотка внутри главы.
  // Долгое удержание — переход к предыдущей/следующей главе.
  if (irUpSteps > 0 && !screensaverWakeGuardActive()) {
    if (spokenProgressiveSeek(+1) != 0) { bookRestorePos = 0; bookSaveSoonAtMs = millis() + 1500UL; }
    irUpSteps = 0;
    needFullRedraw = true;
  }
  if (irDownSteps > 0 && !screensaverWakeGuardActive()) {
    if (spokenProgressiveSeek(-1) != 0) { bookRestorePos = 0; bookSaveSoonAtMs = millis() + 1500UL; }
    irDownSteps = 0;
    needFullRedraw = true;
  }
  BtnEvent upEvBook = btnUp.pollEventDouble(TRACK_LONG_PRESS_MS, DOUBLE_TAP_MS);
  if (upEvBook != BTN_NONE) noteUserActivity();
  if (!screensaverWakeGuardActive()) {
    if (upEvBook == BTN_SHORT || upEvBook == BTN_DOUBLE) {
      if (spokenProgressiveSeek(+1) != 0) { bookRestorePos = 0; bookSaveSoonAtMs = millis() + 1500UL; }
      needFullRedraw = true;
    } else if (upEvBook == BTN_LONG) {
      if (bookSource.nextChapter()) bookPlayCurrentChapter(0);
      needFullRedraw = true;
    }
  }
  BtnEvent dnEvBook = btnDown.pollEventDouble(TRACK_LONG_PRESS_MS, DOUBLE_TAP_MS);
  if (dnEvBook != BTN_NONE) noteUserActivity();
  if (!screensaverWakeGuardActive()) {
    if (dnEvBook == BTN_SHORT || dnEvBook == BTN_DOUBLE) {
      if (spokenProgressiveSeek(-1) != 0) { bookRestorePos = 0; bookSaveSoonAtMs = millis() + 1500UL; }
      needFullRedraw = true;
    } else if (dnEvBook == BTN_LONG) {
      if (bookSource.prevChapter()) bookPlayCurrentChapter(0);
      needFullRedraw = true;
    }
  }
} else {
BtnEvent upEv = btnUp.pollEvent(TRACK_LONG_PRESS_MS);
if (upEv != BTN_NONE || irUpSteps > 0) noteUserActivity();
if ((upEv == BTN_SHORT || upEv == BTN_LONG || irUpSteps > 0) && !screensaverWakeGuardActive()) {
if (uiState == STATE_RADIO) playStation(currentStation + 1);
else if (uiState == STATE_STAROE) {
  if (staroeSource.playingArchive && upEv == BTN_SHORT) spokenProgressiveSeek(+1);
  else staroeStepItem(+1);
}
else if (uiState == STATE_TORRENT && !torrSource.tracks.empty()) {
  torrPlayTrack(torrSource.activeTrackIdx + 1);
}
else if (uiState == STATE_MDS) {
  if (mdsSource.playingArchive && upEv == BTN_SHORT) { mdsWatchPos = 0; mdsRestorePos = 0; mdsProgressAtMs = millis(); spokenProgressiveSeek(+1); }
  else mdsStepTrack(+1);
}
else if (uiState == STATE_TV) {
  tvStepItem(+1);
}
else if ((uiState == STATE_MP3) && !mp3Tracks.empty()) playNextMp3Track();
else if (uiState == STATE_YANDEX && ym.hasToken() && !ymBusy) { audio.stopSong(); cancelCoverArt(); queueYandexCmd(YM_CMD_NEXT,0,true); }
else if (uiState == STATE_MAILRU && mr.hasPlayTracks() && !mrBusy) { audio.stopSong(); cancelCoverArt(); queueMailruCmd(MR_CMD_NEXT); }
needFullRedraw=true;
}
BtnEvent dnEv = btnDown.pollEvent(TRACK_LONG_PRESS_MS);
if (dnEv != BTN_NONE || irDownSteps > 0) noteUserActivity();
if ((dnEv == BTN_SHORT || dnEv == BTN_LONG || irDownSteps > 0) && !screensaverWakeGuardActive()) {
if (uiState == STATE_RADIO) playStation(currentStation - 1);
else if (uiState == STATE_STAROE) {
  if (staroeSource.playingArchive && dnEv == BTN_SHORT) spokenProgressiveSeek(-1);
  else staroeStepItem(-1);
}
else if (uiState == STATE_TORRENT && !torrSource.tracks.empty()) {
  torrPlayTrack(torrSource.activeTrackIdx - 1);
}
else if (uiState == STATE_MDS) {
  if (mdsSource.playingArchive && dnEv == BTN_SHORT) { mdsWatchPos = 0; mdsRestorePos = 0; mdsProgressAtMs = millis(); spokenProgressiveSeek(-1); }
  else mdsStepTrack(-1);
}
else if (uiState == STATE_TV) {
  tvStepItem(-1);
}
else if ((uiState == STATE_MP3) && !mp3Tracks.empty()) playPrevMp3Track();
else if (uiState == STATE_YANDEX && ym.hasToken() && !ymBusy) { audio.stopSong(); cancelCoverArt(); queueYandexCmd(YM_CMD_PREV); }
else if (uiState == STATE_MAILRU && mr.hasPlayTracks() && !mrBusy) { audio.stopSong(); cancelCoverArt(); queueMailruCmd(MR_CMD_PREV); }
needFullRedraw=true;
}
}
} else if (uiState == STATE_RADIO_ACTION) {
if (btnUp.pollStep()) {
bool wakingSaver = musicSaverActive; noteUserActivity();
if (!wakingSaver) { radioActionCursor = (radioActionCursor - 1 + 5) % 5; menuLastActivity = millis(); needFullRedraw = true; }
}
if (btnDown.pollStep()) {
bool wakingSaver = musicSaverActive; noteUserActivity();
if (!wakingSaver) { radioActionCursor = (radioActionCursor + 1) % 5; menuLastActivity = millis(); needFullRedraw = true; }
}
} else if (isTrackCtxPopup) {
if (btnUp.pollStep()) {
bool wakingSaver = musicSaverActive; noteUserActivity();
if (!wakingSaver) { ctxActionCursor = (ctxActionCursor - 1 + 3) % 3; menuLastActivity = millis(); needFullRedraw = true; }
}
if (btnDown.pollStep()) {
bool wakingSaver = musicSaverActive; noteUserActivity();
if (!wakingSaver) { ctxActionCursor = (ctxActionCursor + 1) % 3; menuLastActivity = millis(); needFullRedraw = true; }
}
} else {
// Быстрый ускоряющийся скролл во всех списках и файловых менеджерах
// (+ шаги от ИК-пульта, включая ускорение при удержании Вверх/Вниз)
int upStep = btnUp.pollStepFast() + irUpSteps;
if (upStep > 0) noteUserActivity();
if (screensaverWakeGuardActive()) upStep = 0;
if (upStep > 0) {
if (uiState == STATE_RADIO_MENU && !stations.empty()) {
int n = (int)getFilteredRadioIndices().size();
if (n > 0) {
menuCursor = (menuCursor - (upStep % n) + n) % n;
menuLastActivity = millis();
needFullRedraw = true;
}
} else if (uiState == STATE_YANDEX_MENU) {
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
int n = (int)ym.sources.size() + (ym.queue.empty() ? 0 : 1);
if (netMutex) xSemaphoreGive(netMutex);
if (n > 0) {
menuCursor = (menuCursor - (upStep % n) + n) % n;
menuLastActivity = millis();
needFullRedraw = true;
}
} else if (uiState == STATE_YANDEX_TRACKS && ymTracksTotalItems() > 0) {
int n = ymTracksTotalItems();
menuCursor = (menuCursor - (upStep % n) + n) % n;
menuLastActivity = millis();
needFullRedraw = true;
} else if (uiState == STATE_MAILRU_MENU && !mrBusy && mrMenuTotalItems() > 0) {
int n = mrMenuTotalItems();
menuCursor = (menuCursor - (upStep % n) + n) % n;
menuLastActivity = millis();
needFullRedraw = true;
} else if (uiState == STATE_MP3_MENU && sdMenuTotalItems() > 0) {
int n = sdMenuTotalItems();
menuCursor = (menuCursor - (upStep % n) + n) % n;
menuLastActivity = millis();
needFullRedraw = true;
} else if (uiState == STATE_STAROE_SHELF) {
int n = 1 + StaroeRadioSource::kLiveCount + (int)staroeSource.shelf.size();
staroeMenuCursor = (staroeMenuCursor - (upStep % n) + n) % n;
menuLastActivity = millis();
needFullRedraw = true;
} else if (uiState == STATE_TORRENT_LIST) {
int n = (int)torrSource.tracks.size() + 1;
torrTrackMenuCursor = (torrTrackMenuCursor - (upStep % n) + n) % n;
menuLastActivity = millis();
needFullRedraw = true;
} else if (uiState == STATE_MDS_MENU) {
int n = mdsMenuInCatalog ? (1 + max(1, (int)mdsBrowseItems.size())) : (4 + (int)mdsSource.shelf.size());
mdsMenuCursor = (mdsMenuCursor - (upStep % n) + n) % n;
menuLastActivity = millis();
needFullRedraw = true;
} else if (uiState == STATE_MDS_ACTION) {
int n = mdsActionCount();
mdsActionCursor = (mdsActionCursor - (upStep % n) + n) % n;
menuLastActivity = millis();
needFullRedraw = true;
} else if (uiState == STATE_TV_MENU) {
int n = tvMenuTotalItems();
tvMenuCursor = (tvMenuCursor - (upStep % n) + n) % n;
menuLastActivity = millis();
needFullRedraw = true;
}
}
int dnStep = btnDown.pollStepFast() + irDownSteps;
if (dnStep > 0) noteUserActivity();
if (screensaverWakeGuardActive()) dnStep = 0;
if (dnStep > 0) {
if (uiState == STATE_RADIO_MENU && !stations.empty()) {
int n = (int)getFilteredRadioIndices().size();
if (n > 0) {
menuCursor = (menuCursor + dnStep) % n;
menuLastActivity = millis();
needFullRedraw = true;
}
} else if (uiState == STATE_YANDEX_MENU) {
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
int n = (int)ym.sources.size() + (ym.queue.empty() ? 0 : 1);
if (netMutex) xSemaphoreGive(netMutex);
if (n > 0) {
menuCursor = (menuCursor + dnStep) % n;
menuLastActivity = millis();
needFullRedraw = true;
}
} else if (uiState == STATE_YANDEX_TRACKS && ymTracksTotalItems() > 0) {
int n = ymTracksTotalItems();
menuCursor = (menuCursor + dnStep) % n;
menuLastActivity = millis();
needFullRedraw = true;
} else if (uiState == STATE_MAILRU_MENU && !mrBusy && mrMenuTotalItems() > 0) {
int n = mrMenuTotalItems();
menuCursor = (menuCursor + dnStep) % n;
menuLastActivity = millis();
needFullRedraw = true;
} else if (uiState == STATE_MP3_MENU && sdMenuTotalItems() > 0) {
int n = sdMenuTotalItems();
menuCursor = (menuCursor + dnStep) % n;
menuLastActivity = millis();
needFullRedraw = true;
} else if (uiState == STATE_STAROE_SHELF) {
int n = 1 + StaroeRadioSource::kLiveCount + (int)staroeSource.shelf.size();
staroeMenuCursor = (staroeMenuCursor + dnStep) % n;
menuLastActivity = millis();
needFullRedraw = true;
} else if (uiState == STATE_TORRENT_LIST) {
int n = (int)torrSource.tracks.size() + 1;
torrTrackMenuCursor = (torrTrackMenuCursor + dnStep) % n;
menuLastActivity = millis();
needFullRedraw = true;
} else if (uiState == STATE_MDS_MENU) {
int n = mdsMenuInCatalog ? (1 + max(1, (int)mdsBrowseItems.size())) : (4 + (int)mdsSource.shelf.size());
mdsMenuCursor = (mdsMenuCursor + dnStep) % n;
menuLastActivity = millis();
needFullRedraw = true;
} else if (uiState == STATE_MDS_ACTION) {
int n = mdsActionCount();
mdsActionCursor = (mdsActionCursor + dnStep) % n;
menuLastActivity = millis();
needFullRedraw = true;
} else if (uiState == STATE_TV_MENU) {
int n = tvMenuTotalItems();
tvMenuCursor = (tvMenuCursor + dnStep) % n;
menuLastActivity = millis();
needFullRedraw = true;
}
}
}
// Кнопка ВВОД (Меню):
// - На экранах воспроизведения: 1x тап = плейлист/меню, 2x тап = в/из Избранного, долгое (>1 с) = смена режима
// - В плейлистах (Радио, Яндекс треки, Облако, Winamp): 1x тап = выбрать/играть, долгое (>0.65 с) на треке/станции = контекстное меню
// - В контекстных меню: 1x тап = выполнить, долгое = назад
bool isContextEnabledMenu = (uiState == STATE_RADIO_MENU  || uiState == STATE_RADIO_ACTION ||
uiState == STATE_YANDEX_TRACKS || uiState == STATE_YANDEX_ACTION ||
uiState == STATE_MAILRU_MENU || uiState == STATE_MAILRU_ACTION ||
uiState == STATE_MP3_MENU    || uiState == STATE_MP3_ACTION);
unsigned long okLongMs = isContextEnabledMenu ? CONTEXT_LONG_PRESS_MS : LONG_PRESS_MS;
BtnEvent okEv = isPlaybackScreen
? btnOk.pollEventDouble(LONG_PRESS_MS, DOUBLE_TAP_MS)
: btnOk.pollEvent(okLongMs);
if (irOkEv != BTN_NONE) okEv = irOkEv; // команда "Ввод" от ИК-пульта
if (okEv != BTN_NONE) noteUserActivity();
if (screensaverWakeGuardActive()) okEv = BTN_NONE;
if (alarmRinging && okEv != BTN_NONE) {
  if (okEv == BTN_LONG) dismissActiveAlarm();
  else snoozeActiveAlarm();
  okEv = BTN_NONE;
}
if (okEv == BTN_DOUBLE) {
  if (activeMode == MODE_RADIO && isPlaybackScreen) {
    toggleRadioRecFromUi();
  } else {
    toggleCurrentFavorite();
  }
} else if (okEv == BTN_LONG) {
if (uiState == STATE_TV) {
exitTvMode(false);
uiState=STATE_SOURCE_MENU;
sourceMenuCursor=0;
needFullRedraw=true;
} else if (uiState == STATE_TV_MENU) {
if (!iptvSource.active) { exitTvMode(false); uiState = STATE_SOURCE_MENU; sourceMenuCursor = 0; }
else { uiState = STATE_TV; tvLastRenderedSeq = 0; tvOsdUntilMs = millis() + 3500UL; }
needFullRedraw = true;
} else if (isPlaybackScreen) {
uiState=STATE_SOURCE_MENU;
sourceMenuCursor=0;
needFullRedraw=true;
} else if (uiState == STATE_SOURCE_MENU) {
if (startupSourceMenuActive) { needFullRedraw = true; }
else if(activeMode==MODE_RADIO) uiState=STATE_RADIO;
else if(activeMode==MODE_YANDEX) uiState=STATE_YANDEX;
else if(activeMode==MODE_MAILRU) uiState=STATE_MAILRU;
else if(activeMode==MODE_BOOK) uiState=STATE_BOOK;
else if(activeMode==MODE_LBOOK) uiState=STATE_LBOOK;
else if(activeMode==MODE_PODCAST) uiState=STATE_PODCAST;
else if(activeMode==MODE_STAROE) uiState=STATE_STAROE;
else if(activeMode==MODE_TORRENT) uiState=STATE_TORRENT;
else if(activeMode==MODE_MDS) uiState=STATE_MDS;
else uiState=STATE_MP3;
needFullRedraw=true;
} else if (uiState == STATE_EQUALIZER) {
exitEqualizerToPlayer();
needFullRedraw = true;
} else if (uiState == STATE_SETTINGS) {
if (brightnessEditing) { brightnessEditing = false; saveScreenDimSettings(); }
uiState = STATE_SOURCE_MENU;
needFullRedraw=true;
} else if (uiState == STATE_ALARM) {
alarmEditField = 0;
saveAlarmSettings();
uiState = STATE_SETTINGS;
needFullRedraw = true;
} else if (uiState == STATE_WIFI_AP) {
uiState = STATE_SETTINGS;
needFullRedraw=true;
} else if (uiState == STATE_AUTO_OFF) {
autoOffEditing = false;
uiState = STATE_SETTINGS;
needFullRedraw=true;
} else if (uiState == STATE_SCREEN_DIM) {
if (screenDimModeDropdownOpen) {
screenDimModeDropdownOpen = false;
} else {
uiState = STATE_SETTINGS;
}
needFullRedraw=true;
} else if (uiState == STATE_STARTUP_MODE) {
uiState = STATE_SETTINGS;
needFullRedraw = true;
} else if (uiState == STATE_SOURCE_TOGGLE) {
uiState = STATE_SETTINGS;
needFullRedraw=true;
} else if (uiState == STATE_IR_LEARN) {
#if ENABLE_IR_REMOTE
if (irLearning) { irLearning = false; showToast("Обучение отменено", false); }
else if (irLearnCursor < IR_ACTION_COUNT) { clearIrBinding(irLearnCursor); showToast("Кнопка сброшена", false); }
else { uiState = STATE_SETTINGS; }
#endif
needFullRedraw=true;
} else if (uiState == STATE_RADIO_MENU) {
std::vector<int> vis = getFilteredRadioIndices();
if (!vis.empty() && menuCursor >= 0 && menuCursor < (int)vis.size()) {
radioActionTarget = vis[menuCursor];
radioActionCursor = stations[radioActionTarget].favorite ? 1 : 0;
uiState = STATE_RADIO_ACTION;
menuLastActivity = millis();
needFullRedraw = true;
}
} else if (uiState == STATE_YANDEX_TRACKS) {
int trCnt = 0;
String tId;
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
trCnt = ymTracksViewingFavs ? (int)ymFavs.size() : (int)ym.queue.size();
int hasShuf = (ymTracksViewingFavs && trCnt > 0) ? 1 : 0;
int tIdx = menuCursor - 1 - hasShuf;
if (tIdx >= 0 && tIdx < trCnt) {
tId = ymTracksViewingFavs ? ymFavs[tIdx].id : ym.queue[tIdx].id;
}
if (netMutex) xSemaphoreGive(netMutex);
if (tId.length() > 0) {
ctxActionTarget = tIdx;
ctxActionCursor = isYmFavId(tId) ? 1 : 0;
uiState = STATE_YANDEX_ACTION;
menuLastActivity = millis();
needFullRedraw = true;
}
} else if (uiState == STATE_YANDEX_ACTION) {
uiState = STATE_YANDEX_TRACKS;
menuLastActivity = millis();
needFullRedraw = true;
} else if (uiState == STATE_MAILRU_MENU) {
if (!mrBusy) {
int hasUp     = (mrBrowseIsFavs || !mr.isAtRoot()) ? 1 : 0;
if (hasUp && menuCursor == 0) {
if (mrBrowseIsFavs) {
mrBrowseIsFavs = false;
menuCursor = 0;
needFullRedraw = true;
} else {
queueMailruCmd(MR_CMD_UP_DIR, 0);
}
menuLastActivity = millis();
} else {
int hasShuf   = mrMenuHasShuffle();
int hasFavDir = mrMenuHasFavFolder();
int fCnt      = mrBrowseIsFavs ? 0 : (int)mr.browseFolderCount();
int tIdx      = menuCursor - hasUp - hasShuf - hasFavDir - fCnt;
int tCnt      = 0;
bool isFav    = false;
if (mrBrowseIsFavs) {
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
tCnt = (int)mrFavs.size();
if (netMutex) xSemaphoreGive(netMutex);
isFav = true;
} else {
tCnt = (int)mr.browseTrackCount();
if (tIdx >= 0 && tIdx < tCnt) isFav = isMrFavWeblink(String(mr.browseTracks.weblinkCStr(tIdx)));
}
if (tIdx >= 0 && tIdx < tCnt) {
ctxActionTarget = tIdx;
ctxActionCursor = isFav ? 1 : 0;
uiState = STATE_MAILRU_ACTION;
menuLastActivity = millis();
needFullRedraw = true;
}
}
}
} else if (uiState == STATE_MAILRU_ACTION) {
uiState = STATE_MAILRU_MENU;
menuLastActivity = millis();
needFullRedraw = true;
} else if (uiState == STATE_MP3_MENU) {
if (localMounted()) {
int hasUp     = (sdBrowseIsFavs || !sdIsAtRoot()) ? 1 : 0;
int hasShuf   = sdMenuHasShuffle();
int hasFavDir = sdMenuHasFavFolder();
int fCnt      = sdBrowseIsFavs ? 0 : (int)sdBrowseFolders.size();
int tIdx      = menuCursor - hasUp - hasShuf - hasFavDir - fCnt;
int tCnt      = sdBrowseIsFavs ? (int)localFavs().size() : (int)sdBrowseTracks.size();
if (tIdx >= 0 && tIdx < tCnt) {
bool isFav = sdBrowseIsFavs || isLocalFavPath(sdBrowseTracks[tIdx].path);
ctxActionTarget = tIdx;
ctxActionCursor = isFav ? 1 : 0;
uiState = STATE_MP3_ACTION;
menuLastActivity = millis();
needFullRedraw = true;
}
}
} else if (uiState == STATE_MP3_ACTION) {
uiState = STATE_MP3_MENU;
menuLastActivity = millis();
needFullRedraw = true;
} else if (uiState == STATE_LBOOK_SHELF || uiState == STATE_LBOOK_CHAPTERS) {
  if (uiState == STATE_LBOOK_CHAPTERS) { uiState = STATE_LBOOK_SHELF; lbookMenuCursor = 0; }
  else { uiState = STATE_LBOOK; }
  needFullRedraw = true;
} else if (uiState == STATE_STAROE_SHELF) {
  uiState = STATE_STAROE;
} else if (uiState == STATE_TORRENT_LIST) {
  uiState = STATE_TORRENT;
} else if (uiState == STATE_MDS_ACTION) {
  uiState = STATE_MDS_MENU;
  menuLastActivity = millis();
  needFullRedraw = true;
} else if (uiState == STATE_MDS_MENU) {
  bool openedCtx = false;
  if (mdsMenuInCatalog && mdsMenuCursor >= 1) {
    int idx = mdsMenuCursor - 1;
    if (netMutex && xSemaphoreTake(netMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
      if (idx >= 0 && idx < (int)mdsBrowseItems.size()) {
        const auto& it = mdsBrowseItems[idx];
        mdsActionKind  = it.isDir ? 1 : 0;
        mdsActionKey   = it.isDir ? "" : it.pathOrKey;
        mdsActionPath  = it.isDir ? it.pathOrKey : "";
        mdsActionTitle = it.title;
        mdsActionCursor = 0;
        openedCtx = true;
      }
      xSemaphoreGive(netMutex);
    }
  } else if (!mdsMenuInCatalog && mdsMenuCursor >= 4) {
    int sIdx = mdsMenuCursor - 4;
    if (sIdx >= 0 && sIdx < (int)mdsSource.shelf.size()) {
      mdsActionKind   = 2;
      mdsActionKey    = mdsSource.shelf[sIdx].key;
      mdsActionPath   = "";
      mdsActionTitle  = mdsSource.shelf[sIdx].title;
      mdsActionCursor = 0;
      openedCtx = true;
    }
  }
  if (openedCtx) {
    uiState = STATE_MDS_ACTION;
    menuLastActivity = millis();
  } else {
    mdsMenuInCatalog = false;
    uiState = STATE_MDS;
  }
  needFullRedraw = true;
} else if (uiState == STATE_PODCAST_SHELF || uiState == STATE_PODCAST_EPISODES) {
  if (uiState == STATE_PODCAST_EPISODES) { uiState = STATE_PODCAST_SHELF; podMenuCursor = 0; }
  else { uiState = STATE_PODCAST; }
  needFullRedraw = true;
} else if (uiState == STATE_BOOK_MENU || uiState == STATE_BOOK_CHAPTERS) {
// Долгое нажатие в книжном списке = назад
if (bookScreen == BOOK_SCR_CARD) {
  bookScreen = BOOK_SCR_SHELF;
  bookMenuCursor = 1;
  needFullRedraw = true;
} else { // BOOK_SCR_SHELF → к плееру
  bookScreen = BOOK_SCR_PLAYER;
  uiState = STATE_BOOK;
  bookMenuCursor = 0;
  needFullRedraw = true;
}
menuLastActivity = millis();
} else {
cycleNextMode();
}
} else if (okEv == BTN_SHORT) {
if (uiState == STATE_SOURCE_MENU) {
int visible[13], n=0; for(int i=0;i<10;i++) if(sourceEnabled[i]) visible[n++]=i;
visible[n++]=11; // ТВ (IPTV)
visible[n++]=12; // Видео (SD/USB)
if(sourceMenuCursor==n) { uiState=STATE_SETTINGS; settingsCursor=0; settingsScrollOffset=0; brightnessEditing=false; }
else if(sourceMenuCursor < n && visible[sourceMenuCursor] == 11) {
  startupSourceMenuActive = false;
  enterTvMode(-1);
}
else if(sourceMenuCursor < n && visible[sourceMenuCursor] == 12) {
  startupSourceMenuActive = false;
  scanLocalVideos();
  tvMenuShowFiles = true;
  tvMenuCursor = localVideos.empty() ? 0 : 2;
  uiState = STATE_TV_MENU;
  menuLastActivity = millis();
  needFullRedraw = true;
}
else if(n>0) {
  AppMode target = (AppMode)visible[sourceMenuCursor];
  if (startupSourceMenuActive) {
    startupSourceMenuActive = false;
    if (target == MODE_MP3 || target == MODE_LBOOK) {
      switchMode(target);
      if (target == MODE_MP3 && activeLocalUsb && !usbMounted) localModeStartPending = true;
    } else if (WiFi.status() == WL_CONNECTED) {
      switchMode(target);
    } else {
      activeMode = target;
      startupNetworkModePending = true;
      uiState = (target == MODE_RADIO) ? STATE_RADIO : (target == MODE_YANDEX ? STATE_YANDEX : (target == MODE_STAROE ? STATE_STAROE : (target == MODE_TORRENT ? STATE_TORRENT : (target == MODE_MDS ? STATE_MDS : STATE_MAILRU))));
      trackName = "Ожидание Wi-Fi...";
      needFullRedraw = true;
    }
  } else switchMode(target);
}
needFullRedraw=true;
} else if (uiState == STATE_SETTINGS) {
if(settingsCursor==0) { uiState=STATE_EQUALIZER; equalizerCursor=0; }
else if(settingsCursor==1) { uiState=STATE_SOURCE_TOGGLE; sourceToggleCursor=0; }
else if(settingsCursor==2) { uiState=STATE_SCREEN_DIM; screenDimCursor=0; screenDimModeDropdownOpen=false; }
else if(settingsCursor==3) { uiState=STATE_STARTUP_MODE; startupModeCursor=startupMode; }
else if(settingsCursor==4) { uiState=STATE_AUTO_OFF; autoOffCursor=0; autoOffEditing=false; }
else if(settingsCursor==5) {
#if ENABLE_IR_REMOTE
uiState=STATE_IR_LEARN; irLearnCursor=0; irLearning=false;
#endif
}
else if(settingsCursor==6) { uiState=STATE_WIFI_AP; wifiApCursor=0; }
else if(settingsCursor==7) {
  brightnessEditing = !brightnessEditing;
  if (!brightnessEditing) {
    saveScreenDimSettings();
    int pct = constrain((int)lroundf(activeBrightness * 100.0f / 255.0f), 10, 100);
    showToast("Яркость: " + String(pct) + "%", true);
  }
}
else if(settingsCursor==8) { uiState=STATE_ALARM; alarmMenuCursor=0; alarmEditField=0; }
else if(settingsCursor==9) { brightnessEditing=false; uiState=STATE_SOURCE_MENU; }
needFullRedraw=true;
} else if (uiState == STATE_ALARM) {
if (alarmMenuCursor == 0 || alarmMenuCursor == 2) {
  int slot = (alarmMenuCursor == 0) ? 0 : 1;
  alarms[slot].enabled = !alarms[slot].enabled;
  saveAlarmSettings();
} else if (alarmMenuCursor == 1 || alarmMenuCursor == 3) {
  alarmEditField = (alarmEditField + 1) % 3;
  if (alarmEditField == 0) saveAlarmSettings();
} else if (alarmMenuCursor == 4) {
  alarmEditField = alarmEditField ? 0 : 1;
  if (alarmEditField == 0) saveAlarmSettings();
} else {
  alarmEditField = 0;
  saveAlarmSettings();
  uiState = STATE_SETTINGS;
}
needFullRedraw = true;
} else if (uiState == STATE_EQUALIZER) {
if (equalizerCursor == 3) {
exitEqualizerToPlayer();
} else if (equalizerCursor == 4) {
equalizerBassDb = 0; equalizerTrebleDb = 0; equalizerLoudness = 0;
applyEqualizerSettings(); saveEqualizerSettings(); equalizerCursor = 0;
showToast("Эквалайзер сброшен", true);
} else equalizerCursor = (equalizerCursor + 1) % 5;
needFullRedraw = true;
} else if (uiState == STATE_WIFI_AP) {
if (wifiApCursor == 0) {
if (apPortalActive) {
stopWifiAp();
showToast("Точка доступа выключена", false);
} else if (startWifiAp()) {
showToast("Точка доступа включена", true);
} else {
showToast("Не удалось включить AP", false);
}
} else {
uiState = STATE_SETTINGS;
}
needFullRedraw = true;
} else if (uiState == STATE_SCREEN_DIM) {
if (screenDimModeDropdownOpen) {
  if (screenDimDropdownKind == SCREEN_DIM_DROPDOWN_DIM_TIMER) {
    screenDimSeconds = screenDimTimeoutValue(screenDimDropdownCursor);
  } else if (screenDimDropdownKind == SCREEN_DIM_DROPDOWN_SAVER_TIMER) {
    screensaverSeconds = screensaverTimeoutValue(screenDimDropdownCursor);
  } else if (screenDimDropdownKind == SCREEN_DIM_DROPDOWN_SOURCE) {
    screenDimSettingsSource = screenDimDropdownCursor;
  } else if (screenDimDropdownKind == SCREEN_DIM_DROPDOWN_STYLE) {
    sourceScreensaverMode[screenDimSettingsSource] =
      (uint8_t)(screenDimDropdownCursor == (SCREEN_DIM_RANDOM + 1) ? SCREEN_DIM_FLOAT_CLOCK : screenDimDropdownCursor);
    saveSourceSettings();
  }
  screenDimModeDropdownOpen = false;
  saveScreenDimSettings();
  noteUserActivity();
} else if (screenDimCursor == 0) {
  screenDimEnabled = !screenDimEnabled;
  saveScreenDimSettings();
  noteUserActivity();
} else if (screenDimCursor == 1) {
  screenDimDropdownKind = SCREEN_DIM_DROPDOWN_DIM_TIMER;
  screenDimDropdownCursor = screenDimTimeoutIndex(screenDimSeconds);
  screenDimModeDropdownOpen = true;
} else if (screenDimCursor == 2) {
  screensaverEnabled = !screensaverEnabled;
  saveScreenDimSettings();
  noteUserActivity();
} else if (screenDimCursor == 3) {
  screenDimDropdownKind = SCREEN_DIM_DROPDOWN_SAVER_TIMER;
  screenDimDropdownCursor = screensaverTimeoutIndex(screensaverSeconds);
  screenDimModeDropdownOpen = true;
} else if (screenDimCursor == 4) {
  screenDimDropdownKind = SCREEN_DIM_DROPDOWN_SOURCE;
  screenDimDropdownCursor = screenDimSettingsSource;
  screenDimModeDropdownOpen = true;
} else if (screenDimCursor == 5) {
  screenDimDropdownKind = SCREEN_DIM_DROPDOWN_STYLE;
  uint8_t curStyle = sourceScreensaverMode[screenDimSettingsSource];
  screenDimDropdownCursor = (curStyle == SCREEN_DIM_FLOAT_CLOCK) ? (SCREEN_DIM_RANDOM + 1) : curStyle;
  screenDimModeDropdownOpen = true;
} else {
  screenDimModeDropdownOpen = false;
  uiState = STATE_SETTINGS;
}
needFullRedraw=true;
} else if (uiState == STATE_STARTUP_MODE) {
startupMode = startupModeCursor;
saveStartupSettings();
showToast(startupMode == 0 ? "Запуск: последнее воспроизведение" : "Запуск: выбор источника", true);
uiState = STATE_SETTINGS;
needFullRedraw = true;
} else if (uiState == STATE_AUTO_OFF) {
if (autoOffCursor == 0) {
autoOffEnabled = !autoOffEnabled;
saveAutoOffSettings();
noteUserActivity();
} else if (autoOffCursor == 1) {
if (autoOffEditing) {
autoOffEditing = false;
saveAutoOffSettings();
} else {
autoOffEditing = true;
}
} else {
autoOffEditing = false;
uiState = STATE_SETTINGS;
}
needFullRedraw=true;
} else if (uiState == STATE_SOURCE_TOGGLE) {
bool was=sourceEnabled[sourceToggleCursor];
sourceEnabled[sourceToggleCursor]=!was;
bool any=false; for(int i=0;i<8;i++) any|=sourceEnabled[i];
if(!any) sourceEnabled[sourceToggleCursor]=true;
saveSourceSettings();
if(was && !sourceEnabled[sourceToggleCursor] && (int)activeMode==sourceToggleCursor) {
int nx=nextEnabledSource((int)activeMode,1);
switchMode((AppMode)nx);
}
needFullRedraw=true;
} else if (uiState == STATE_IR_LEARN) {
#if ENABLE_IR_REMOTE
if (irLearnCursor >= IR_ACTION_COUNT) { uiState = STATE_SETTINGS; }
else if (!irLearning) { irLearning = true; irLearnStartMs = millis(); }
#endif
needFullRedraw=true;
} else if (uiState == STATE_RADIO && !stations.empty()) {
uiState = STATE_RADIO_MENU;
menuCursor = currentStation;
menuLastActivity = millis();
needFullRedraw = true;
} else if (uiState == STATE_RADIO_MENU) {
std::vector<int> vis = getFilteredRadioIndices();
if (!vis.empty()) {
  menuCursor = constrain(menuCursor, 0, (int)vis.size() - 1);
  playStation(vis[menuCursor]);
} else { uiState = STATE_RADIO; needFullRedraw = true; }
} else if (uiState == STATE_RADIO_ACTION) {
if (radioActionCursor == 0) {
addStationToFavorites(radioActionTarget);
uiState = STATE_RADIO_MENU;
menuLastActivity = millis();
needFullRedraw = true;
} else if (radioActionCursor == 1) {
removeStationFromFavorites(radioActionTarget);
uiState = STATE_RADIO_MENU;
menuLastActivity = millis();
needFullRedraw = true;
} else if (radioActionCursor == 2) {
uiState = STATE_RADIO_MENU;
deleteStationAt(radioActionTarget, true);
menuLastActivity = millis();
} else if (radioActionCursor == 3) {
cycleRadioGenreFilter();
menuCursor = 0;
menuLastActivity = millis();
needFullRedraw = true;
} else {
uiState = STATE_RADIO_MENU;
menuLastActivity = millis();
needFullRedraw = true;
}
} else if (uiState == STATE_PODCAST) {
  podMenuCursor = 0;
  uiState = STATE_PODCAST_SHELF;
  menuLastActivity = millis();
  needFullRedraw = true;
} else if (uiState == STATE_PODCAST_SHELF) {
  const auto& subs = podcastSource.getSubs();
  if (podMenuCursor == 0) {
    uiState = STATE_PODCAST;
  } else {
    int sIdx = podMenuCursor - 1;
    if (sIdx >= 0 && sIdx < (int)subs.size()) {
      if (subs[sIdx].feedUrl == podcastSource.getFeedUrl() && podcastSource.hasEpisodes()) {
        podMenuCursor = 1 + constrain(podcastSource.getCurrentIndex(), 0, max(0, (int)podcastSource.getEpisodeCount() - 1));
        uiState = STATE_PODCAST_EPISODES;
      } else {
        saveCurrentPodcastProgressSafe();
        uiState = STATE_PODCAST;
        audio.stopSong();
        cancelCoverArt();
        queuePodcastCmd(POD_CMD_OPEN_PLAY, subs[sIdx].feedUrl, -1);
      }
    }
  }
  menuLastActivity = millis();
  needFullRedraw = true;
} else if (uiState == STATE_PODCAST_EPISODES) {
  int epCount = (int)podcastSource.getEpisodeCount();
  if (podMenuCursor == 0) {
    uiState = STATE_PODCAST_SHELF;
    podMenuCursor = 0;
  } else if (podMenuCursor > epCount) {
    podcastSource.removeSub(podcastSource.getFeedUrl());
    showToast("Подписка удалена", true);
    uiState = STATE_PODCAST_SHELF;
    podMenuCursor = 0;
  } else {
    int epIdx = podMenuCursor - 1;
    if (podcastSource.setEpisode((size_t)epIdx)) {
      uiState = STATE_PODCAST;
      podcastPlayCurrentEpisode(0);
    }
  }
  menuLastActivity = millis();
  needFullRedraw = true;
} else if (uiState == STATE_LBOOK) {
  lbookMenuCursor = 0;
  uiState = STATE_LBOOK_SHELF;
  menuLastActivity = millis();
  needFullRedraw = true;
} else if (uiState == STATE_LBOOK_SHELF) {
  const auto& shelf = lbookSource.getBookshelf();
  if (lbookMenuCursor == 0) {
    uiState = STATE_LBOOK;
  } else {
    int sIdx = lbookMenuCursor - 1;
    if (sIdx >= 0 && sIdx < (int)shelf.size()) {
      lbookCardIsUsb = shelf[sIdx].isUsb;
      lbookCardPath  = shelf[sIdx].path;
      if (lbookCardIsUsb) { if (!usbMounted) mountAndScanUSB(); } else { if (!sdMounted) mountAndScanSD(); }
      lbookCardChapters.clear();
      if (lbookCardIsUsb ? usbMounted : sdMounted) {
        fs::FS& fs = lbookCardIsUsb ? (fs::FS&)USBMSCFS : (fs::FS&)SD;
        LocalBookSource::scanChapters(fs, lbookCardPath, lbookCardChapters);
        lbookMenuCursor = 1 + constrain(shelf[sIdx].chapterIndex, 0, max(0, (int)lbookCardChapters.size() - 1));
        uiState = STATE_LBOOK_CHAPTERS;
      } else {
        showToast(lbookCardIsUsb ? "USB не подключён" : "microSD не подключена", false);
      }
    }
  }
  menuLastActivity = millis();
  needFullRedraw = true;
} else if (uiState == STATE_LBOOK_CHAPTERS) {
  int chCount = (int)lbookCardChapters.size();
  if (lbookMenuCursor == 0) {
    uiState = STATE_LBOOK_SHELF;
    lbookMenuCursor = 0;
  } else if (lbookMenuCursor > chCount) {
    lbookSource.removeFromShelf(lbookCardIsUsb, lbookCardPath);
    showToast("Книга удалена с полки", true);
    uiState = STATE_LBOOK_SHELF;
    lbookMenuCursor = 0;
  } else {
    int chIdx = lbookMenuCursor - 1;
    if (lbookSource.openBook(lbookCardIsUsb, lbookCardPath, true)) {
      uint32_t resumePos = 0;
      if (lbookSource.getCurrentIndex() == chIdx && lbookSource.getSavedBytePos() > 0) {
        resumePos = lbookSource.getSavedBytePos();
      } else {
        lbookSource.setChapter((size_t)chIdx);
      }
      uiState = STATE_LBOOK;
      lbookPlayCurrentChapter(resumePos);
    }
  }
  menuLastActivity = millis();
  needFullRedraw = true;
} else if (uiState == STATE_STAROE) {
  if (!staroeSource.playingArchive) {
    staroeMenuCursor = 1 + constrain(staroeSource.liveIndex, 0, StaroeRadioSource::kLiveCount - 1);
  } else {
    int curIdx = staroeSource.findIndexById(staroeSource.activeArchId);
    staroeMenuCursor = (curIdx >= 0) ? (1 + StaroeRadioSource::kLiveCount + curIdx) : 1;
  }
  uiState = STATE_STAROE_SHELF;
  menuLastActivity = millis();
  needFullRedraw = true;
} else if (uiState == STATE_STAROE_SHELF) {
  if (staroeMenuCursor == 0) {
    uiState = STATE_STAROE;
  } else if (staroeMenuCursor >= 1 && staroeMenuCursor <= StaroeRadioSource::kLiveCount) {
    staroePlayLive(staroeMenuCursor - 1);
    uiState = STATE_STAROE;
  } else {
    int sIdx = staroeMenuCursor - 1 - StaroeRadioSource::kLiveCount;
    if (sIdx >= 0 && sIdx < (int)staroeSource.shelf.size()) {
      staroePlayArchive(staroeSource.shelf[sIdx].id, 0);
    } else {
      uiState = STATE_STAROE;
    }
  }
  menuLastActivity = millis();
  needFullRedraw = true;
} else if (uiState == STATE_TORRENT) {
  torrTrackMenuCursor = (torrSource.activeTrackIdx >= 0) ? (torrSource.activeTrackIdx + 1) : 0;
  uiState = STATE_TORRENT_LIST;
  menuLastActivity = millis();
  needFullRedraw = true;
} else if (uiState == STATE_TORRENT_LIST) {
  if (torrTrackMenuCursor == 0) {
    uiState = STATE_TORRENT;
  } else {
    int tIdx = torrTrackMenuCursor - 1;
    if (tIdx >= 0 && tIdx < (int)torrSource.tracks.size()) {
      torrPlayTrack(tIdx);
    } else {
      uiState = STATE_TORRENT;
    }
  }
  menuLastActivity = millis();
  needFullRedraw = true;
} else if (uiState == STATE_TV) {
  tvMenuShowFiles = iptvSource.localFileMode;
  tvMenuCursor = tvMenuShowFiles ? (2 + max(0, localVideoIndex)) : (1 + max(0, iptvSource.currentIndex));
  uiState = STATE_TV_MENU;
  menuLastActivity = millis();
  needFullRedraw = true;
} else if (uiState == STATE_TV_MENU) {
  int total = tvMenuTotalItems();
  if (tvMenuCursor == 0) {
    if (!iptvSource.active) {
      exitTvMode();
    } else {
      uiState = STATE_TV;
      tvLastRenderedSeq = 0;
      tvOsdUntilMs = millis() + 3500UL;
      needFullRedraw = true;
    }
  } else if (tvMenuCursor == total - 1) {
    exitTvMode();
  } else if (!tvMenuShowFiles) {
    if (tvMenuCursor >= 1 && tvMenuCursor < total - 1) {
      enterTvMode(tvMenuCursor - 1);
    }
  } else {
    if (tvMenuCursor == 1) {
      scanLocalVideos();
      tvMenuCursor = localVideos.empty() ? 1 : 2;
      menuLastActivity = millis();
      needFullRedraw = true;
    } else if (tvMenuCursor >= 2 && tvMenuCursor < total - 1) {
      enterLocalVideoMode(tvMenuCursor - 2);
    }
  }
} else if (uiState == STATE_MDS) {
  mdsMenuInCatalog = false;
  mdsMenuCursor = 3; // сразу на «Каталог архива МДС»
  uiState = STATE_MDS_MENU;
  menuLastActivity = millis();
  needFullRedraw = true;
} else if (uiState == STATE_MDS_ACTION) {
  if (mdsActionKind == 0) {
    // Файл в каталоге: 0=на полку, 1=на SD, 2=на USB, 3=отмена
    if (mdsActionCursor == 0) { mdsSource.addOrUpdate(mdsActionKey, mdsActionTitle); showToast("Добавлено на полку", true); }
    else if (mdsActionCursor == 1) { mdsRequestDownloadFile(mdsActionKey, mdsActionTitle, false); }
    else if (mdsActionCursor == 2) { mdsRequestDownloadFile(mdsActionKey, mdsActionTitle, true); }
  } else if (mdsActionKind == 1) {
    // Папка в каталоге: 0=на SD, 1=на USB, 2=отмена
    if (mdsActionCursor == 0) { mdsRequestDownloadFolder(mdsActionPath, false); }
    else if (mdsActionCursor == 1) { mdsRequestDownloadFolder(mdsActionPath, true); }
  } else {
    // Полка: 0=на SD, 1=на USB, 2=удалить с полки, 3=удалить с флешки, 4=отмена
    if (mdsActionCursor == 0) { mdsRequestDownloadFile(mdsActionKey, mdsActionTitle, false); }
    else if (mdsActionCursor == 1) { mdsRequestDownloadFile(mdsActionKey, mdsActionTitle, true); }
    else if (mdsActionCursor == 2) { mdsSource.removeByKey(mdsActionKey); showToast("Удалено с полки", true); }
    else if (mdsActionCursor == 3) {
      bool ok = mdsDeleteFileFromDisk(mdsActionTitle, true, true);
      showToast(ok ? "Файл удалён с флешки" : "Файл на флешке не найден", ok);
    }
  }
  uiState = STATE_MDS_MENU;
  menuLastActivity = millis();
  needFullRedraw = true;
} else if (uiState == STATE_MDS_MENU) {
  if (mdsMenuInCatalog) {
    if (mdsMenuCursor == 0) {
      if (mdsBrowsePath.length() > 0) {
        String parent = MdsSource::parentPath(mdsBrowsePath);
        mdsMenuCursor = 0;
        mdsRequestBrowse(parent);
      } else {
        mdsMenuInCatalog = false;
        mdsMenuCursor = 3;
      }
    } else {
      int idx = mdsMenuCursor - 1;
      bool isDir = false;
      String p, t;
      if (netMutex && xSemaphoreTake(netMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        if (idx >= 0 && idx < (int)mdsBrowseItems.size()) {
          isDir = mdsBrowseItems[idx].isDir;
          p = mdsBrowseItems[idx].pathOrKey;
          t = mdsBrowseItems[idx].title;
        }
        xSemaphoreGive(netMutex);
      }
      if (p.length() > 0) {
        if (isDir) {
          mdsMenuCursor = 0;
          mdsRequestBrowse(p);
        } else {
          mdsMenuInCatalog = false;
          mdsCaptureFolderQueue(p);
          mdsRequestPlayKey(p, t);
        }
      }
    }
  } else {
    if (mdsMenuCursor == 0) {
      uiState = STATE_MDS;
    } else if (mdsMenuCursor == 1) {
      mdsPlayLive();
    } else if (mdsMenuCursor == 2) {
      mdsRequestRandom();
    } else if (mdsMenuCursor == 3) {
      mdsMenuInCatalog = true;
      mdsMenuCursor = 0;
      mdsRequestBrowse("");
    } else {
      int sIdx = mdsMenuCursor - 4;
      if (sIdx >= 0 && sIdx < (int)mdsSource.shelf.size()) {
        mdsPlayQueue.clear();
        mdsPlayIdx = -1;
        mdsRequestPlayKey(mdsSource.shelf[sIdx].key, mdsSource.shelf[sIdx].title);
      } else {
        uiState = STATE_MDS;
      }
    }
  }
  menuLastActivity = millis();
  needFullRedraw = true;
} else if (uiState == STATE_BOOK) {
// На экране плеера книги: короткое нажатие = сразу книжная полка
bookScreen = BOOK_SCR_SHELF;
bookMenuCursor = 0;
uiState = STATE_BOOK_MENU;
menuLastActivity = millis();
needFullRedraw = true;
} else if (uiState == STATE_BOOK_MENU || uiState == STATE_BOOK_CHAPTERS) {
// Выбор пункта в книжном списке
if (bookScreen == BOOK_SCR_SHELF) {
  const auto& shelf = bookSource.getBookshelf();
  if (bookMenuCursor == 0) {
    // Пункт «К плееру» — вернуться к плееру
    bookScreen = BOOK_SCR_PLAYER;
    uiState = STATE_BOOK;
    needFullRedraw = true;
  } else {
    int sIdx = bookMenuCursor - 1;
    if (sIdx >= 0 && sIdx < (int)shelf.size()) {
      String url = shelf[sIdx].url;
      // Открываем карточку книги асинхронно (без зависания UI)
      queueBookCmd(BOOK_CMD_OPEN_CARD, url);
      showToast("Загрузка глав...", false);
    }
    needFullRedraw = true;
  }
} else if (bookScreen == BOOK_SCR_CARD) {
  int chCount = (int)bookSource.getChapterCount();
  if (bookMenuCursor >= chCount) {
    // Кнопка «Удалить книгу» внизу списка глав
    String url = bookCardUrl.length() > 0 ? bookCardUrl : bookSource.getBookUrl();
    if (url.length() > 0 && bookSource.removeFromShelf(url)) {
      showToast("Книга удалена с полки", true);
    }
    bookScreen = BOOK_SCR_SHELF;
    bookMenuCursor = 0;
    uiState = STATE_BOOK_MENU;
  } else if (bookSource.setChapter((size_t)bookMenuCursor)) {
    // Выбор главы = запустить воспроизведение и перейти в плеер
    bookPlayCurrentChapter(0);
    bookScreen = BOOK_SCR_PLAYER;
    uiState = STATE_BOOK;
  }
  needFullRedraw = true;
}
menuLastActivity = millis();
} else if (uiState == STATE_YANDEX) {
if (ym.hasToken()) {
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
int hasQ = ym.queue.empty() ? 0 : 1;
int curS = ymSourceIdx;
if (netMutex) xSemaphoreGive(netMutex);
uiState = STATE_YANDEX_MENU;
menuCursor = hasQ + curS;
menuLastActivity = millis();
}
needFullRedraw = true;
} else if (uiState == STATE_YANDEX_MENU) {
bool hasQ = false;
YmSource chosenSrc;
bool validSrc = false;
int curS = 0;
int curT = -1;
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
hasQ = !ym.queue.empty();
curS = ymSourceIdx;
curT = ymTrackIdx;
int sIdx = menuCursor - (hasQ ? 1 : 0);
if (sIdx >= 0 && sIdx < (int)ym.sources.size()) {
chosenSrc = ym.sources[sIdx];
validSrc = true;
}
if (netMutex) xSemaphoreGive(netMutex);
if (hasQ && menuCursor == 0) {
ymTracksViewingFavs = false;
uiState = STATE_YANDEX_TRACKS;
menuCursor = (curT >= 0) ? (1 + curT) : 0;
menuLastActivity = millis();
needFullRedraw = true;
} else if (validSrc && chosenSrc.type == YM_SRC_FAVS) {
ymTracksViewingFavs = true;
uiState = STATE_YANDEX_TRACKS;
menuCursor = 0;
menuLastActivity = millis();
needFullRedraw = true;
} else if (validSrc) {
int sIdx = menuCursor - (hasQ ? 1 : 0);
if (sIdx == curS && hasQ && !ymBusy) {
audio.pauseResume();
audioPaused = !audioPaused;
if (audioPaused) {
vuTargetL = vuTargetR = vuPeakTargetL = vuPeakTargetR = 0.0f;
vuSmoothL = vuSmoothR = vuPeakL = vuPeakR = 0.0f;
vuLastEventMs = 0;
}
uiState = STATE_YANDEX;
needFullRedraw = true;
} else {
uiState = STATE_YANDEX;
audioPaused = false;
audio.stopSong();
cancelCoverArt();
queueYandexCmd(YM_CMD_SELECT_SOURCE, sIdx);
}
}
} else if (uiState == STATE_YANDEX_TRACKS) {
int trCnt = 0;
int curT = -1;
bool curIsFavSrc = false;
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
trCnt = ymTracksViewingFavs ? (int)ymFavs.size() : (int)ym.queue.size();
curT  = ymTrackIdx;
curIsFavSrc = (ymSourceIdx >= 0 && ymSourceIdx < (int)ym.sources.size() && ym.sources[ymSourceIdx].type == YM_SRC_FAVS);
if (netMutex) xSemaphoreGive(netMutex);
int hasShuf = (ymTracksViewingFavs && trCnt > 0) ? 1 : 0;
if (menuCursor == 0) {
uiState = STATE_YANDEX_MENU;
menuCursor = 0;
menuLastActivity = millis();
needFullRedraw = true;
} else if (hasShuf && menuCursor == 1) {
uiState = STATE_YANDEX;
audioPaused = false;
audio.stopSong();
cancelCoverArt();
queueYandexCmd(YM_CMD_PLAY_FAVS, 0, true);
} else {
int tIdx = menuCursor - 1 - hasShuf;
if (tIdx >= 0 && tIdx < trCnt) {
if (!ymTracksViewingFavs && tIdx == curT && !ymBusy) {
audio.pauseResume();
audioPaused = !audioPaused;
if (audioPaused) {
vuTargetL = vuTargetR = vuPeakTargetL = vuPeakTargetR = 0.0f;
vuSmoothL = vuSmoothR = vuPeakL = vuPeakR = 0.0f;
vuLastEventMs = 0;
}
uiState = STATE_YANDEX;
needFullRedraw = true;
} else if (ymTracksViewingFavs && curIsFavSrc && tIdx == curT && !ymBusy) {
audio.pauseResume();
audioPaused = !audioPaused;
if (audioPaused) {
vuTargetL = vuTargetR = vuPeakTargetL = vuPeakTargetR = 0.0f;
vuSmoothL = vuSmoothR = vuPeakL = vuPeakR = 0.0f;
vuLastEventMs = 0;
}
uiState = STATE_YANDEX;
needFullRedraw = true;
} else {
uiState = STATE_YANDEX;
audioPaused = false;
audio.stopSong();
cancelCoverArt();
if (ymTracksViewingFavs) queueYandexCmd(YM_CMD_PLAY_FAVS, tIdx, false);
else queueYandexCmd(YM_CMD_PLAY_INDEX, tIdx);
}
}
}
} else if (uiState == STATE_YANDEX_ACTION) {
YmTrack tr;
bool valid = false;
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
if (ymTracksViewingFavs) {
if (ctxActionTarget >= 0 && ctxActionTarget < (int)ymFavs.size()) { tr = ymFavs[ctxActionTarget]; valid = true; }
} else {
if (ctxActionTarget >= 0 && ctxActionTarget < (int)ym.queue.size()) { tr = ym.queue[ctxActionTarget]; valid = true; }
}
if (netMutex) xSemaphoreGive(netMutex);
if (valid && ctxActionCursor == 0) addYmFav(tr);
else if (valid && ctxActionCursor == 1) removeYmFav(tr.id);
uiState = STATE_YANDEX_TRACKS;
menuLastActivity = millis();
needFullRedraw = true;
} else if (uiState == STATE_MAILRU) {
if (!mr.browseLoaded && !mrBusy) {
mrBrowseIsFavs = false;
queueMailruCmd(MR_CMD_LOAD_ROOT, 0);
} else if ((mr.browseLoaded || mrBrowseIsFavs) && !mrBusy) {
uiState = STATE_MAILRU_MENU;
int hasUp     = (mrBrowseIsFavs || !mr.isAtRoot()) ? 1 : 0;
int hasShuf   = mrMenuHasShuffle();
int hasFavDir = mrMenuHasFavFolder();
int fCnt      = mrBrowseIsFavs ? 0 : (int)mr.browseFolderCount();
int tCnt      = mrBrowseIsFavs ? (int)mrFavs.size() : (int)mr.browseTrackCount();
if (mrIsViewingPlayDirNow() && mr.hasPlayTracks() && mrTrackIdx >= 0 && mrTrackIdx < tCnt) {
menuCursor = hasUp + hasShuf + hasFavDir + fCnt + mrTrackIdx;
} else {
menuCursor = 0;
}
menuLastActivity = millis();
needFullRedraw = true;
}
} else if (uiState == STATE_MAILRU_MENU) {
if (mrBusy) {
// Ждём завершения загрузки папки
} else if (mrMenuTotalItems() == 0) {
uiState = STATE_MAILRU;
needFullRedraw = true;
} else {
int hasUp     = (mrBrowseIsFavs || !mr.isAtRoot()) ? 1 : 0;
int hasShuf   = mrMenuHasShuffle();
int hasFavDir = mrMenuHasFavFolder();
int fCnt      = mrBrowseIsFavs ? 0 : (int)mr.browseFolderCount();
if (hasUp && menuCursor == 0) {
if (mrBrowseIsFavs) {
mrBrowseIsFavs = false;
menuCursor = 0;
menuLastActivity = millis();
needFullRedraw = true;
} else {
menuLastActivity = millis();
queueMailruCmd(MR_CMD_UP_DIR, 0);
}
} else if (hasShuf && menuCursor == hasUp) {
uiState = STATE_MAILRU;
audioPaused = false;
audio.stopSong();
cancelCoverArt();
queueMailruCmd(mrBrowseIsFavs ? MR_CMD_PLAY_FAVS_SHUFFLE : MR_CMD_PLAY_SHUFFLE_CUR, 0);
} else if (hasFavDir && menuCursor == hasUp + hasShuf) {
mrBrowseIsFavs = true;
menuCursor = 0;
menuLastActivity = millis();
needFullRedraw = true;
} else if (menuCursor < hasUp + hasShuf + hasFavDir + fCnt) {
int fIdx = menuCursor - hasUp - hasShuf - hasFavDir;
mrBrowseIsFavs = false;
menuLastActivity = millis();
queueMailruCmd(MR_CMD_OPEN_SUBDIR, fIdx);
} else {
int tIdx = menuCursor - hasUp - hasShuf - hasFavDir - fCnt;
if (mrIsViewingPlayDirNow() && mr.hasPlayTracks() && tIdx == mrTrackIdx) {
audio.pauseResume();
audioPaused = !audioPaused;
uiState = STATE_MAILRU;
needFullRedraw = true;
} else {
uiState = STATE_MAILRU;
audioPaused = false;
audio.stopSong();
cancelCoverArt();
queueMailruCmd(mrBrowseIsFavs ? MR_CMD_PLAY_FAVS : MR_CMD_PLAY_BROWSE, tIdx);
}
}
}
} else if (uiState == STATE_MAILRU_ACTION) {
if (!mrBusy) {
if (mrBrowseIsFavs) {
String wl;
if (netMutex) xSemaphoreTake(netMutex, portMAX_DELAY);
if (ctxActionTarget >= 0 && ctxActionTarget < (int)mrFavs.size()) wl = mrFavs[ctxActionTarget].weblink;
if (netMutex) xSemaphoreGive(netMutex);
if (ctxActionCursor == 1 && wl.length() > 0) removeMrFav(wl);
} else if (ctxActionTarget >= 0 && ctxActionTarget < (int)mr.browseTrackCount()) {
MailruTrack tr = mr.browseTracks.get(ctxActionTarget);
if (ctxActionCursor == 0) addMrFav(tr);
else if (ctxActionCursor == 1) removeMrFav(tr.weblink);
}
}
uiState = STATE_MAILRU_MENU;
menuLastActivity = millis();
needFullRedraw = true;
} else if (uiState == STATE_MP3) {
if (!localMounted()) { if(activeLocalUsb) mountAndScanUSB(); else mountAndScanSD(); }
uiState = STATE_MP3_MENU;
int hasSw     = sdMenuHasMediaSwitch();
int hasUp     = (sdBrowseIsFavs || !sdIsAtRoot()) ? 1 : 0;
int hasShuf   = sdMenuHasShuffle();
int hasFavDir = sdMenuHasFavFolder();
int fCnt      = (localMounted() && !sdBrowseIsFavs) ? (int)sdBrowseFolders.size() : 0;
int tCnt      = localMounted() ? (sdBrowseIsFavs ? (int)localFavs().size() : (int)sdBrowseTracks.size()) : 0;
if (localMounted() && sdIsViewingPlayDir() && !mp3Tracks.empty() && currentMp3 >= 0 && currentMp3 < tCnt) {
menuCursor = hasSw + hasUp + hasShuf + hasFavDir + fCnt + currentMp3;
} else {
menuCursor = 0;
}
menuLastActivity = millis();
needFullRedraw = true;
} else if (uiState == STATE_MP3_MENU) {
int totalItems = sdMenuTotalItems();
if (totalItems == 0) {
uiState = STATE_MP3;
needFullRedraw = true;
} else {
int hasSw     = sdMenuHasMediaSwitch();
int hasUp     = (sdBrowseIsFavs || !sdIsAtRoot()) ? 1 : 0;
int hasShuf   = sdMenuHasShuffle();
int hasFavDir = sdMenuHasFavFolder();
int fCnt      = (localMounted() && !sdBrowseIsFavs) ? (int)sdBrowseFolders.size() : 0;
if (hasSw && menuCursor == 0) {
audio.stopSong();
cancelCoverArt();
activeLocalUsb = !activeLocalUsb;
if (activeLocalUsb) mountAndScanUSB(); else mountAndScanSD();
showToast(activeLocalUsb ? "Носитель: USB" : "Носитель: microSD", localMounted());
menuCursor = 0;
menuLastActivity = millis();
needFullRedraw = true;
} else if (hasUp && menuCursor == hasSw) {
if (sdBrowseIsFavs) {
sdBrowseIsFavs = false;
} else {
String parent = sdParentPath(sdBrowsePath);
if (parent.length() > 0) openSdDirectory(parent);
}
menuCursor = 0;
menuLastActivity = millis();
needFullRedraw = true;
} else if (hasShuf && menuCursor == hasSw + hasUp) {
if (sdBrowseIsFavs) playSdFavs(0, true);
else playSdShuffle(sdBrowsePath);
} else if (hasFavDir && menuCursor == hasSw + hasUp + hasShuf) {
sdBrowseIsFavs = true;
menuCursor = 0;
menuLastActivity = millis();
needFullRedraw = true;
} else if (menuCursor < hasSw + hasUp + hasShuf + hasFavDir + fCnt) {
int fIdx = menuCursor - hasSw - hasUp - hasShuf - hasFavDir;
String targetPath = sdBrowseFolders[fIdx].fullPath;
openSdDirectory(targetPath);
menuCursor = 0;
menuLastActivity = millis();
needFullRedraw = true;
} else {
int tIdx = menuCursor - hasSw - hasUp - hasShuf - hasFavDir - fCnt;
if (sdIsViewingPlayDir() && !mp3Tracks.empty() && tIdx == currentMp3) {
audio.pauseResume();
audioPaused = !audioPaused;
if (audioPaused) {
vuTargetL = vuTargetR = vuPeakTargetL = vuPeakTargetR = 0.0f;
vuSmoothL = vuSmoothR = vuPeakL = vuPeakR = 0.0f;
vuLastEventMs = 0;
}
uiState = STATE_MP3;
needFullRedraw = true;
} else {
if (sdBrowseIsFavs) playSdFavs(tIdx, false);
else playSdFromBrowse(tIdx);
}
}
}
} else if (uiState == STATE_MP3_ACTION) {
// FIX: работаем с избранным АКТИВНОГО носителя (addLocalFav/removeLocalFav),
// а не жёстко SD (addSdFav/removeSdFav) — в USB-режиме правился не тот файл
if (sdBrowseIsFavs) {
if (ctxActionCursor == 1 && ctxActionTarget >= 0 && ctxActionTarget < (int)localFavs().size()) {
removeLocalFav(localFavs()[ctxActionTarget].path);
}
} else if (ctxActionTarget >= 0 && ctxActionTarget < (int)sdBrowseTracks.size()) {
if (ctxActionCursor == 0) addLocalFav(sdBrowseTracks[ctxActionTarget]);
else if (ctxActionCursor == 1) removeLocalFav(sdBrowseTracks[ctxActionTarget].path);
}
uiState = STATE_MP3_MENU;
menuLastActivity = millis();
needFullRedraw = true;
}
}
}
// --- 3. Таймаут меню и контекстных окон ---
bool isLongMenu = (uiState == STATE_MAILRU_MENU || uiState == STATE_MAILRU_ACTION ||
uiState == STATE_MP3_MENU    || uiState == STATE_MP3_ACTION ||
uiState == STATE_YANDEX_TRACKS || uiState == STATE_YANDEX_ACTION ||
uiState == STATE_RADIO_ACTION);
unsigned long menuLimitMs = isLongMenu ? max((unsigned long)MENU_TIMEOUT_MS, 12000UL) : MENU_TIMEOUT_MS;
bool isAnyMenu = (uiState == STATE_RADIO_MENU  || uiState == STATE_RADIO_ACTION ||
uiState == STATE_YANDEX_MENU || uiState == STATE_YANDEX_TRACKS || uiState == STATE_YANDEX_ACTION ||
(uiState == STATE_MAILRU_MENU && !mrBusy) || uiState == STATE_MAILRU_ACTION ||
uiState == STATE_MP3_MENU    || uiState == STATE_MP3_ACTION);
if (isAnyMenu && (millis() - menuLastActivity > menuLimitMs)) {
if (activeMode == MODE_YANDEX) uiState = STATE_YANDEX;
else if (activeMode == MODE_MAILRU) uiState = STATE_MAILRU;
else if (activeMode == MODE_MP3) uiState = STATE_MP3;
else uiState = STATE_RADIO;
needFullRedraw = true;
}
// --- 4. Обновление часов / RSSI (на экранах плеера часы обновляются в updateLiveElements) ---
static unsigned long lastSecTick = 0;
if (millis() - lastSecTick >= 15000) {
lastSecTick = millis();
if (uiState != STATE_RADIO && uiState != STATE_YANDEX && uiState != STATE_MAILRU && uiState != STATE_MP3) {
  needFullRedraw = true;
}
}
// --- 5. Отрисовка экрана ---
static unsigned long lastVuMs = 0;
if (needFullRedraw) {
needFullRedraw = false;
renderFullScreen();
lastVuMs = millis();
if (audio.isRunning() && uiState != STATE_STANDBY) audio.loop();
} else if (musicSaverActive) {
serviceMusicScreensaver();
if (audio.isRunning() && uiState != STATE_STANDBY) audio.loop();
} else if ((uiState == STATE_BOOK || uiState == STATE_LBOOK || uiState == STATE_PODCAST) && activeSourceSkin() != 27) {
AppMode curM = (uiState == STATE_LBOOK) ? MODE_LBOOK : ((uiState == STATE_PODCAST) ? MODE_PODCAST : MODE_BOOK);
const bool liveSpoken = (activeSpokenSkinStyle(curM) >= 0);
const unsigned long intervalMs = liveSpoken ? (unsigned long)VU_REFRESH_MS : 1000UL;
if (millis() - lastVuMs >= intervalMs) {
lastVuMs = millis();
static unsigned long lastBookDeckMs = 0;
bool deckDue = !liveSpoken || (millis() - lastBookDeckMs >= 1000UL);
if (deckDue) lastBookDeckMs = millis();
updateBookLiveBar(deckDue);
if (audio.isRunning() && uiState != STATE_STANDBY) audio.loop();
}
} else if ((uiState == STATE_RADIO || uiState == STATE_YANDEX ||
uiState == STATE_MAILRU || uiState == STATE_MP3 || uiState == STATE_STAROE || uiState == STATE_TORRENT || uiState == STATE_MDS || ((uiState == STATE_BOOK || uiState == STATE_LBOOK || uiState == STATE_PODCAST) && activeSourceSkin() != SOURCE_SKIN_CURRENT && activeSpokenSkinStyle(activeMode) < 0)) &&
(millis() - lastVuMs >= (audioPaused ? 500UL : ((uiState == STATE_RADIO && (activeSourceSkin() == 21 || activeSourceSkin() == 22)) ? 5000UL : (tft.isLarge480 ? 105UL : 85UL))))) {
lastVuMs = millis();
updateLiveElements();
if (audio.isRunning() && uiState != STATE_STANDBY) audio.loop();
} else if (uiState == STATE_TV) {
  if ((iptvSource.frameSeq != tvLastRenderedSeq && (iptvSource.localFileMode || !tvPacer.waitMs(millis()))) ||
      millis() - lastVuMs >= 500UL) {
    lastVuMs = millis();
    drawTvScreen();
  }
}
// Всегда уступаем CPU, когда сокет пуст или буфер >= 32 КБ (убирает 100% спин-луп и шквал IPC в lwIP)
serviceVolumeSave();
{
  static uint32_t s_lastLoopYieldMs = 0;
  const bool isLocalMode = (activeMode == MODE_MP3 || activeMode == MODE_LBOOK);
  const uint32_t yieldBufThresh = (uiState == STATE_TV) ? 16384UL : (isLocalMode ? 32768UL : 655360UL);
  const uint32_t nowY = millis();
  if (!audio.isRunning() || audioPaused || uiState == STATE_STANDBY || !gotNewAudioBytes ||
      audio.inBufferFilled() >= yieldBufThresh || (nowY - s_lastLoopYieldMs) >= 15UL) {
    s_lastLoopYieldMs = nowY;
    vTaskDelay(1);
  }
}
}
