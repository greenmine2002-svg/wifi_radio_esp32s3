#pragma once
// ============================================================================
// Источник «Подкасты» (RSS XML + поиск iTunes Podcast Search API)
// Подписки и точная позиция (выпуск + байты) сохраняются в LittleFS (/podcasts.txt).
// ============================================================================
#include <Arduino.h>
#include <vector>

struct PodcastEpisode {
    String title;
    String url;
    uint32_t durationSec = 0;
};

struct PodcastSub {
    String feedUrl;
    String title;
    String author;
    String coverUrl;
    int episodeIndex = 0;
    uint32_t bytePos = 0;
    String episodeTitle;
};

struct PodcastSearchItem {
    String title;
    String author;
    String feedUrl;
    String coverUrl;
};

class PodcastSource {
public:
    static constexpr const char* SUBS_PATH = "/podcasts.txt";
    static constexpr size_t MAX_SUBS = 30;
    static constexpr size_t MAX_EPISODES = 35;

    bool begin();

    // Поиск подкастов через бесплатный iTunes Podcast Search API (вызывать из netBackgroundTask)
    bool searchItunes(const String& query, std::vector<PodcastSearchItem>& outResults);

    // Загрузка RSS-ленты подкаста (потоково до 35 выпусков в PSRAM)
    bool loadFeed(const String& feedUrl, bool resumeFromSub = true);

    bool setEpisode(size_t idx);
    bool nextEpisode();
    bool prevEpisode();
    void saveProgress(uint32_t bytePos);
    bool removeSub(const String& feedUrl);

    bool hasEpisodes() const { return !_episodes.empty(); }
    size_t getEpisodeCount() const { return _episodes.size(); }
    int getCurrentIndex() const { return _currentIndex; }
    const PodcastEpisode* getCurrentEpisode() const;
    const std::vector<PodcastEpisode>& getEpisodes() const { return _episodes; }
    const std::vector<PodcastSub>& getSubs() const { return _subs; }
    const String& getFeedUrl() const { return _feedUrl; }
    const String& getTitle() const { return _title; }
    const String& getAuthor() const { return _author; }
    const String& getCoverUrl() const { return _coverUrl; }
    const String& getLastError() const { return _lastError; }
    uint32_t getSavedBytePos() const { return _savedBytePos; }

private:
    String _feedUrl;
    String _title;
    String _author;
    String _coverUrl;
    String _lastError;
    int _currentIndex = 0;
    uint32_t _savedBytePos = 0;
    std::vector<PodcastEpisode> _episodes;
    std::vector<PodcastSub> _subs;

    void loadSubs();
    void saveSubs();
    void upsertSub(const PodcastSub& sub);

    static String sanitizeTsv(String s);
    static String decodeXmlEntities(String s);
    static String stripCdataAndTags(String s);
    static uint32_t parseDurationStr(const String& s);
    static String urlEncode(const String& s);
    static String extractJsonField(const char* objStart, const char* objEnd, const char* key);
};
