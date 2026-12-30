#pragma once

// Стартовый список популярных российских радиостанций (проверено v39.22)
struct DefaultStation {
  const char* name;
  const char* url;
};

static const DefaultStation DEFAULT_STATIONS[] = {
  {"Дорога FM", "https://myradio24.org/2253"},
  {"Пионер ФМ", "https://listen10.myradio24.com/pionerfm_256"},
  {"Европа Плюс", "https://ep256.hostingradio.ru:8052/europaplus256.mp3"},
  {"Русское Радио", "http://rusradio.hostingradio.ru:80/rusradio96.aacp"},
  {"Ретро FM", "https://retro.hostingradio.ru:8043/retro256.mp3"},
  {"Дорожное Радио", "https://dorognoe.hostingradio.ru:443/radio"},
  {"НАШЕ Радио", "https://nashe1.hostingradio.ru:443/nashe-256"},
  {"Радио Шансон", "https://chanson.hostingradio.ru:8041/chanson256.mp3"},
  {"Авторадио", "http://pub0102.101.ru:8000/stream/air/aac/64/100"},
  {"Радио Рекорд", "https://radio-srv1.11one.ru:443/record192k.mp3"},
  {"DFM", "https://dfm.hostingradio.ru/dfm96.aacp"},
  {"Радио ENERGY (NRJ)", "http://pub0102.101.ru:8000/stream/air/aac/64/99"},
  {"Юмор FM", "http://pub0102.101.ru:8000/stream/air/aac/64/102"},
  {"Relax FM", "http://pub0102.101.ru:8000/stream/air/aac/64/200"},
  {"Maximum", "https://maximum.hostingradio.ru:443/maximum128.mp3"},
  {"Rock FM", "https://nashe1.hostingradio.ru/rock-128.mp3"},
  {"Радио ULTRA", "http://nashe1.hostingradio.ru/ultra-256"},
  {"Радио 7 на семи холмах", "https://emgregion.hostingradio.ru:8064/voronezh.radio7.mp3"},
  {"Новое Радио", "https://emgregion.hostingradio.ru:8064/voronezh.novoe.mp3"},
  {"Радио Monte Carlo", "https://montecarlo.hostingradio.ru/montecarlo128.mp3"},
  {"Радио Jazz", "http://jazz.streamr.ru:80/jazz-128.mp3"},
  {"Best FM", "https://nashe1.hostingradio.ru:443/best-256"},
  {"Love Radio", "http://c2.auracast.net:8097/stream?type=.aac"},
  {"Милицейская волна", "https://radiomv.hostingradio.ru:80/radiomv128.mp3"},
  {"Радио Шоколад", "http://choco.hostingradio.ru:10010/fm"},
  {"Питер FM", "http://icecast-piterfm.cdnvideo.ru/piterfm"},
  {"Эльдорадио", "http://emgspb.hostingradio.ru:80/eldoradio128.mp3"},
  {"Радио МИР", "https://icecast-mirtv.cdnvideo.ru/radio_mir_256"},
  {"Радио КНИГА", "http://bookradio.hostingradio.ru:8069/fm"},
  {"Радио Искатель", "http://iskatel.hostingradio.ru:8015/iskatel-128.mp3"},
  {"Радио Звезда", "https://radio.mediacdn.ru/radio/zvezda/zvezda_96"},
  {"Радио Маяк", "https://icecast-vgtrk.cdnvideo.ru/mayakfm_mp3_192kbps"},
  {"Вести ФМ", "https://icecast-vgtrk.cdnvideo.ru/vestifm_mp3_192kbps"},
  {"Радио России", "https://icecast-vgtrk.cdnvideo.ru/rrzonam_mp3_192kbps"},
  {"Радио Культура", "http://icecast.vgtrk.cdnvideo.ru/kulturafm_mp3_192kbps"},
  {"Радио Орфей", "http://orfeyfm.hostingradio.ru:8034/orfeyfm64.aacp"},
  {"Комсомольская Правда", "http://kpradio.hostingradio.ru:8000/128"},
  {"Коммерсант FM", "http://kommersant77.hostingradio.ru:8016/kommersant128.mp3"},
  {"Говорит Москва", "http://media.govoritmoskva.ru:8880/ru64.mp3"},
  {"Старое Радио", "http://server.audiopedia.su:8000/music128"},
  {"Модель для сборки", "http://mds-station.com:8000/mds"},
  // Популярные белорусские станции
  {"Radius FM (BY)", "http://stream2.datacenter.by/radiusfm_main"},
  {"Легенды FM (BY)", "http://live.legendy.by:8000/legendyfm"},
  {"Радио Минск (BY)", "https://radio.mk.by:8443/radiominsk"},
  {"Душевное Радио (BY)", "http://air.volna.top:80/DushevnoeRadio48"},
  // Популярные англоязычные / зарубежные станции
  {"Radio Paradise Main", "http://stream.radioparadise.com/aac-128"},
  {"Radio Paradise Rock", "http://stream.radioparadise.com/rock-128"},
  {"Radio Paradise Mellow", "http://stream.radioparadise.com/mellow-128"},
  {"SomaFM Groove Salad", "http://ice1.somafm.com/groovesalad-128-mp3"},
  {"SomaFM Drone Zone", "http://ice1.somafm.com/dronezone-128-mp3"},
  {"Dance Wave!", "http://stream.dancewave.online:8080/dance.mp3"},
  {"ANTENNE BAYERN Chillout", "http://mp3channels.webradio.antenne.de/chillout"},
  {"ANTENNE BAYERN Oldies", "http://mp3channels.webradio.antenne.de/oldies-but-goldies"}
};

static constexpr size_t DEFAULT_STATIONS_COUNT = sizeof(DEFAULT_STATIONS) / sizeof(DEFAULT_STATIONS[0]);
