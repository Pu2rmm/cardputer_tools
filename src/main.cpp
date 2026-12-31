// =====================================================================
//  Cardputer Tools - M5Stack Cardputer (v1.1 / ADV)
//  Menu com duas ferramentas DEFENSIVAS, que apenas ESCUTAM o ar:
//    - Radar WiFi: lista redes, sinal, canal e melhor canal.
//    - Detector de Deauth: avisa quando ha ataques de desautenticacao.
//  Nenhuma delas envia pacote, conecta ou interfere em rede nenhuma.
//
//  MENU:    ; sobe   . desce   ENTER abre
//  Dentro de uma ferramenta:  ` (tecla ESC) volta ao menu
//  Em qualquer tela:  g gira a tela (0..3)
// =====================================================================

#include <M5Cardputer.h>
#ifdef TELA_EXTERNA
#include <lgfx/v1/panel/Panel_ST7789.hpp>
#include <lgfx/v1/platforms/esp32/Bus_SPI.hpp>
#endif
#include <WiFi.h>
#include <WiFiUdp.h>
#include <WebServer.h>
#include <Update.h>
#include <qrcode.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <time.h>
#include <esp_sleep.h>
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include <ESPmDNS.h>
#include "secrets.h"
#include "icon_png.h"
#include "esp_wifi.h"
#include <NimBLEDevice.h>
#include "lwip/etharp.h"
#include "esp_netif.h"
#include "esp_netif_net_stack.h"
#include <esp_now.h>
#include <Preferences.h>
#include <time.h>
#include <vector>
#include <algorithm>
#include <cstring>
#include <cmath>
#include "splash_img.h"
#include "menu_bg.h"
#include "blueteam_img.h"
#include "driver/gpio.h"

// ---------------------------------------------------------------------
// Estado global
// ---------------------------------------------------------------------

enum Tela { MENU, RADAR, DEAUTH, ETWIN, BTRACK, SENT, CHAT, NETSCAN, DNSR, TERM, QRCODE, IA, LOGS, PAINEL, VIGIA, BLINDA, OTAUP, DAUDIO, MODEM, LOCAL, SHUTD };
static Tela tela = MENU;

static M5Canvas cv(&M5Cardputer.Display);
static int rotacao = 0;               // 0 e a orientacao certa no v1.1 do Rodrigo
static uint32_t mostrarRotAte = 0;
static uint32_t ultimoDesenho = 0;

// cores do tema do menu: caixa areia clara, borda mostarda, icone marrom
static const uint16_t COR_AREIA = 0xEF39;
static const uint16_t COR_MOSTARDA = 0xCD04;
static const uint16_t COR_ICONE = 0x49C2;
static const uint16_t COR_ICONE_FRACO = 0x9C4B;

// descanso de tela (relogio apos inatividade)
static uint32_t ultimoInput = 0;
static bool descanso = false;
static const uint32_t DESCANSO_MS = 30000;
static Preferences prefs;

// ---- tela externa 320x240 do kit do ADV (so no alvo cardputer_adv) ----
#ifdef TELA_EXTERNA
class LGFX_Ext : public lgfx::v1::LGFX_Device {
  lgfx::v1::Panel_ST7789 _panel;
  lgfx::v1::Bus_SPI _bus;
public:
  LGFX_Ext() {
    { auto c = _bus.config();
      c.spi_host = SPI2_HOST;
      c.spi_mode = 0;
      c.freq_write = 20000000;
      c.freq_read = 16000000;
      c.spi_3wire = true;
      c.use_lock = true;
      c.dma_channel = SPI_DMA_CH_AUTO;
      c.pin_sclk = 40;   // SCL
      c.pin_mosi = 14;   // SDA
      c.pin_miso = -1;
      c.pin_dc   = 6;    // DC
      _bus.config(c);
      _panel.setBus(&_bus);
    }
    { auto c = _panel.config();
      c.pin_cs   = 5;    // CS
      c.pin_rst  = 3;    // RES
      c.pin_busy = -1;
      c.panel_width  = 240;
      c.panel_height = 320;
      c.offset_x = 0;
      c.offset_y = 0;
      c.readable = false;
      c.invert = false;
      c.rgb_order = false;
      c.bus_shared = false;
      _panel.config(c);
    }
    setPanel(&_panel);
  }
};
static LGFX_Ext telaExt;
#endif

// entrega a imagem: tela nativa e, no modo ADV, tambem a tela grande (espelhada)
void flushTela() {
  cv.pushSprite(0, 0);
#ifdef TELA_EXTERNA
  // 240x135 -> centralizado na tela de 320x240 (fator ~1.33 cabe na largura)
  cv.pushRotateZoom(&telaExt, 160, 120, 0.0f, 1.333f, 1.333f);
#endif
}

// menu
static int deskSel = 0;               // icone selecionado no desktop (0..MENU_N-1)
static const char *menuItens[] = {"Radar WiFi", "Detector de Deauth", "Detector Evil Twin", "Anti-Tracker BLE", "Sentinela da Rede", "Chat ESP-NOW", "Scanner de Rede", "DNS Resolver", "Terminal", "QR Code", "Assistente IA", "Logs", "Painel Web", "Vigia de Alvos", "Blindagem", "Atualizar (OTA)", "Detector de Audio", "Modem Audio", "Localizador", "Desligar"};
static const int MENU_N = 20;
static int menuSelAtual() { return deskSel; }

// ---------------------------------------------------------------------
// Utilitarios comuns
// ---------------------------------------------------------------------

uint16_t corSinal(int rssi) {
  if (rssi >= -55) return TFT_GREEN;
  if (rssi >= -68) return TFT_GREENYELLOW;
  if (rssi >= -80) return TFT_ORANGE;
  return TFT_RED;
}

int barras(int rssi) {
  if (rssi >= -55) return 4;
  if (rssi >= -67) return 3;
  if (rssi >= -75) return 2;
  if (rssi >= -85) return 1;
  return 0;
}

String cortar(String s, int larguraMax) {
  if (cv.textWidth(s) <= larguraMax) return s;
  while (s.length() > 0 && cv.textWidth(s + "..") > larguraMax) s.remove(s.length() - 1);
  return s + "..";
}

void desenharBateria() {
  int bat = M5Cardputer.Power.getBatteryLevel();
  if (bat < 0) return;
  cv.drawRect(220, 3, 16, 9, TFT_LIGHTGREY);
  cv.fillRect(236, 5, 2, 5, TFT_LIGHTGREY);
  int w = map(constrain(bat, 0, 100), 0, 100, 0, 14);
  cv.fillRect(221, 4, w, 7, bat > 20 ? TFT_GREEN : TFT_RED);
}

void mostrarRot() {
  if (millis() < mostrarRotAte) {
    cv.setTextColor(TFT_YELLOW);
    cv.setTextDatum(top_center);
    cv.drawString("ROT " + String(rotacao), 120, 0);
    cv.setTextDatum(top_left);
  }
}

// =====================================================================
//  LOGS / NVM - historico de eventos de seguranca, salvo na memoria
//  Fica guardado mesmo desligando. As ferramentas de defesa anotam aqui.
// =====================================================================
static String  logData = "";          // linhas separadas por \n (seq|tempo|tipo|msg)
static bool    logCarregado = false;
static uint16_t logSeq = 0;

void logCarregar() {
  prefs.begin("logs", true);
  logData = prefs.getString("data", "");
  logSeq  = prefs.getUShort("seq", 0);
  prefs.end();
  logCarregado = true;
}

void logSalvar() {
  prefs.begin("logs", false);
  prefs.putString("data", logData);
  prefs.putUShort("seq", logSeq);
  prefs.end();
}

String logCarimbo() {
  time_t agora = time(nullptr);
  char b[20];
  if (agora > 1700000000) {           // relogio real sincronizado (NTP)
    struct tm t;
    localtime_r(&agora, &t);
    snprintf(b, sizeof(b), "%02d/%02d %02d:%02d", t.tm_mday, t.tm_mon + 1, t.tm_hour, t.tm_min);
  } else {                            // sem hora real: tempo ligado
    uint32_t s = millis() / 1000;
    snprintf(b, sizeof(b), "+%luh%02lu", (unsigned long)(s / 3600), (unsigned long)((s % 3600) / 60));
  }
  return String(b);
}

void logAdd(const String &tipo, const String &msg) {
  if (!logCarregado) logCarregar();
  logSeq++;
  String linha = String(logSeq) + "|" + logCarimbo() + "|" + tipo + "|" + msg;
  if (logData.length()) logData += "\n";
  logData += linha;
  while (logData.length() > 2200) {   // mantem ~2KB, descarta as mais antigas
    int nl = logData.indexOf('\n');
    if (nl < 0) break;
    logData = logData.substring(nl + 1);
  }
  logSalvar();
}

void logLimpar() {
  logData = "";
  prefs.begin("logs", false);
  prefs.remove("data");
  prefs.end();
}

int logQtd() {   // quantas linhas
  if (logData.length() == 0) return 0;
  int n = 1;
  for (int i = 0; i < (int)logData.length(); i++) if (logData[i] == '\n') n++;
  return n;
}

// sincroniza o relogio por NTP (fuso Brasil -3h); chamado quando ha WiFi
void horaSync() {
  configTime(-3 * 3600, 0, "pool.ntp.org", "a.st1.ntp.br");
}

// =====================================================================
//  RADAR WIFI (scan ativo)
// =====================================================================

struct Rede {
  String ssid;
  String bssid;
  int32_t rssi;
  uint8_t canal;
  wifi_auth_mode_t seg;
};

static std::vector<Rede> rdRedes;
static int rdSel = 0, rdTopo = 0;
static bool rdEscaneando = false;
static bool rdAuto = true;
static bool rdDetalhe = false;
static uint32_t rdUltimoScan = 0;
static const uint32_t RD_INTERVALO = 8000;

const char *nomeSeg(wifi_auth_mode_t m) {
  switch (m) {
    case WIFI_AUTH_OPEN: return "ABERTA";
    case WIFI_AUTH_WEP: return "WEP";
    case WIFI_AUTH_WPA_PSK: return "WPA";
    case WIFI_AUTH_WPA2_PSK: return "WPA2";
    case WIFI_AUTH_WPA_WPA2_PSK: return "WPA/WPA2";
    case WIFI_AUTH_WPA2_ENTERPRISE: return "WPA2-ENT";
    case WIFI_AUTH_WPA3_PSK: return "WPA3";
    case WIFI_AUTH_WPA2_WPA3_PSK: return "WPA2/WPA3";
    default: return "?";
  }
}

void rdIniciarScan() {
  if (rdEscaneando) return;
  WiFi.scanDelete();
  WiFi.scanNetworks(true, true);
  rdEscaneando = true;
}

void rdColetar() {
  if (!rdEscaneando) return;
  int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING) return;
  rdEscaneando = false;
  rdUltimoScan = millis();
  if (n < 0) return;

  rdRedes.clear();
  for (int i = 0; i < n; i++) {
    Rede r;
    r.ssid = WiFi.SSID(i);
    r.bssid = WiFi.BSSIDstr(i);
    r.rssi = WiFi.RSSI(i);
    r.canal = WiFi.channel(i);
    r.seg = WiFi.encryptionType(i);
    rdRedes.push_back(r);
  }
  WiFi.scanDelete();
  std::sort(rdRedes.begin(), rdRedes.end(),
            [](const Rede &a, const Rede &b) { return a.rssi > b.rssi; });
  if (rdSel >= (int)rdRedes.size()) rdSel = max(0, (int)rdRedes.size() - 1);
}

int rdMelhorCanal() {
  int cand[3] = {1, 6, 11}, melhor = 1;
  float menor = 1e9;
  for (int c : cand) {
    float tot = 0;
    for (auto &r : rdRedes) {
      int d = abs((int)r.canal - c);
      if (d <= 4) tot += (r.rssi + 100) * (5 - d) / 5.0f;
    }
    if (tot < menor) { menor = tot; melhor = c; }
  }
  return melhor;
}

void rdEntrar() {
  esp_wifi_set_promiscuous(false);
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  rdRedes.clear();
  rdSel = rdTopo = 0;
  rdDetalhe = false;
  rdIniciarScan();
}

void rdTeclado(char c) {
  switch (c) {
    case ';': if (rdSel > 0) rdSel--; break;
    case '.': if (rdSel < (int)rdRedes.size() - 1) rdSel++; break;
    case 'r': case 'R': rdIniciarScan(); break;
    case 'a': case 'A': rdAuto = !rdAuto; break;
  }
}

void rdDesenhar() {
  cv.fillSprite(TFT_BLACK);
  cv.fillRect(0, 0, 240, 16, 0x1082);
  cv.setTextColor(TFT_CYAN);
  cv.setTextDatum(top_left);
  cv.drawString("Radar WiFi", 4, 0);
  char info[16];
  snprintf(info, sizeof(info), "%d redes", (int)rdRedes.size());
  cv.setTextColor(TFT_LIGHTGREY);
  cv.setTextDatum(top_right);
  cv.drawString(info, 200, 0);
  uint16_t cor = rdEscaneando ? ((millis() / 250) % 2 ? TFT_BLUE : 0x1082)
                              : (rdAuto ? TFT_GREEN : TFT_DARKGREY);
  cv.fillCircle(210, 7, 4, cor);
  desenharBateria();
  mostrarRot();
  cv.setTextDatum(top_left);

  if (rdDetalhe && !rdRedes.empty()) {
    const Rede &r = rdRedes[rdSel];
    int y = 20;
    cv.setTextColor(TFT_WHITE);
    cv.drawString(cortar(r.ssid.length() ? r.ssid : "<oculta>", 232), 4, y); y += 18;
    cv.setTextColor(TFT_LIGHTGREY);
    cv.drawString("MAC:   " + r.bssid, 4, y); y += 16;
    cv.drawString("Canal: " + String(r.canal), 4, y); y += 16;
    cv.setTextColor(corSinal(r.rssi));
    cv.drawString("Sinal: " + String(r.rssi) + " dBm", 4, y); y += 16;
    cv.setTextColor(r.seg == WIFI_AUTH_OPEN ? TFT_ORANGE : TFT_LIGHTGREY);
    cv.drawString(String("Seg.:  ") + nomeSeg(r.seg), 4, y);
    cv.setTextColor(TFT_DARKGREY);
    cv.setTextDatum(bottom_right);
    cv.drawString("ENTER volta", 236, 134);
    cv.setTextDatum(top_left);
    flushTela();
    return;
  }

  if (rdRedes.empty()) {
    cv.setTextColor(TFT_LIGHTGREY);
    cv.setTextDatum(middle_center);
    cv.drawString(rdEscaneando ? "Escaneando..." : "Nenhuma rede. [r]", 120, 75);
    cv.setTextDatum(top_left);
    flushTela();
    return;
  }

  const int LINHAS = 7, ALT = 16;
  if (rdSel < rdTopo) rdTopo = rdSel;
  if (rdSel >= rdTopo + LINHAS) rdTopo = rdSel - LINHAS + 1;
  for (int i = 0; i < LINHAS; i++) {
    int idx = rdTopo + i;
    if (idx >= (int)rdRedes.size()) break;
    const Rede &r = rdRedes[idx];
    int y = 16 + i * ALT;
    if (idx == rdSel) cv.fillRect(0, y, 236, ALT, 0x2945);
    int nb = barras(r.rssi);
    uint16_t cb = corSinal(r.rssi);
    for (int b = 0; b < 4; b++) {
      int h = 3 + b * 3, bx = 3 + b * 4, by = y + 14 - h;
      if (b < nb) cv.fillRect(bx, by, 3, h, cb);
      else cv.drawRect(bx, by, 3, h, TFT_DARKGREY);
    }
    cv.setTextColor(r.seg == WIFI_AUTH_OPEN ? TFT_ORANGE : TFT_WHITE);
    cv.drawString(cortar(r.ssid.length() ? r.ssid : "<oculta>", 135), 24, y);
    char b[12];
    snprintf(b, sizeof(b), "c%d", r.canal);
    cv.setTextColor(TFT_CYAN);
    cv.drawString(b, 164, y);
    cv.setTextColor(corSinal(r.rssi));
    cv.setTextDatum(top_right);
    cv.drawString(String(r.rssi), 232, y);
    cv.setTextDatum(top_left);
  }
  flushTela();
}

void rdLoop() {
  rdColetar();
  if (rdAuto && !rdEscaneando && millis() - rdUltimoScan > RD_INTERVALO) rdIniciarScan();
}

// =====================================================================
//  DETECTOR DE DEAUTH (modo promiscuo)
// =====================================================================

struct DeauthEvt {
  uint8_t ap[6];
  uint8_t alvo[6];
  uint8_t canal;
  int8_t rssi;
  bool disassoc;
};
static const int RING = 96;
static volatile DeauthEvt ring[RING];
static volatile uint16_t ringHead = 0, ringTail = 0;

// beacons -> nomes de rede (BSSID/SSID)
struct InfoAP { uint8_t bssid[6]; char ssid[33]; };
static const int IRING = 64;
static volatile InfoAP iring[IRING];
static volatile uint16_t iHead = 0, iTail = 0;

static volatile uint32_t totalDeauth = 0, totalDisassoc = 0;
static volatile uint32_t porCanal[14] = {0};
static volatile uint8_t canalAtual = 1;

static void sniffer(void *buf, wifi_promiscuous_pkt_type_t type) {
  if (type != WIFI_PKT_MGMT) return;
  auto *pkt = (wifi_promiscuous_pkt_t *)buf;
  const uint8_t *pl = pkt->payload;
  uint16_t len = pkt->rx_ctrl.sig_len;

  uint8_t fc = pl[0];
  if ((fc & 0x0C) != 0) return;              // 0 = management
  uint8_t sub = (fc & 0xF0) >> 4;

  if (sub == 12 || sub == 10) {              // deauth / disassoc
    bool dis = (sub == 10);
    if (dis) totalDisassoc++; else totalDeauth++;
    uint8_t ch = canalAtual;
    if (ch >= 1 && ch <= 13) porCanal[ch]++;
    uint16_t h = ringHead, nx = (h + 1) % RING;
    if (nx == ringTail) return;
    DeauthEvt &e = (DeauthEvt &)ring[h];
    memcpy(e.alvo, pl + 4, 6);
    memcpy(e.ap, pl + 10, 6);
    e.canal = ch;
    e.rssi = pkt->rx_ctrl.rssi;
    e.disassoc = dis;
    ringHead = nx;
    return;
  }

  if (sub == 8 || sub == 5) {                // beacon / probe response
    if (len > 38 && pl[36] == 0) {           // tag 0 = SSID
      uint8_t sl = pl[37];
      if (sl >= 1 && sl <= 32 && 38 + sl <= len) {
        uint16_t h = iHead, nx = (h + 1) % IRING;
        if (nx == iTail) return;
        InfoAP &e = (InfoAP &)iring[h];
        memcpy(e.bssid, pl + 10, 6);
        memcpy(e.ssid, pl + 38, sl);
        e.ssid[sl] = 0;
        iHead = nx;
      }
    }
  }
}

struct Alvo {
  uint8_t ap[6];
  uint32_t qtd;
  uint8_t canal;
  int8_t rssi;
  bool disassoc;
};
static std::vector<Alvo> alvos;

struct RedeNome { uint8_t bssid[6]; String ssid; };
static std::vector<RedeNome> nomes;

enum DxVista { CANAIS, LISTA };
static DxVista dxVista = CANAIS;
static bool dxTravado = false, dxSom = true;
static int dxSel = 0;
static uint32_t dxHop = 0, dxAtaque = 0, dxBeep = 0, dxLogCd = 0;
static uint32_t dxTSeg = 0, dxUltTotal = 0, dxTaxa = 0;
static const uint32_t HOP_MS = 300, JANELA = 4000;

String macStr(const uint8_t *m) {
  char b[18];
  snprintf(b, sizeof(b), "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
  return String(b);
}

String nomeDe(const uint8_t *bssid) {
  for (auto &r : nomes) if (memcmp(r.bssid, bssid, 6) == 0) return r.ssid;
  return "";
}

void dxMudarCanal(int ch) {
  if (ch < 1) ch = 13;
  if (ch > 13) ch = 1;
  canalAtual = ch;
  esp_wifi_set_channel(canalAtual, WIFI_SECOND_CHAN_NONE);
}

void dxEntrar() {
  WiFi.scanDelete();
  WiFi.mode(WIFI_MODE_STA);
  WiFi.disconnect();
  delay(60);
  alvos.clear();
  nomes.clear();
  totalDeauth = totalDisassoc = 0;
  for (int i = 0; i < 14; i++) porCanal[i] = 0;
  ringTail = ringHead;
  iTail = iHead;
  dxSel = 0;
  dxAtaque = 0;
  dxUltTotal = 0;
  dxTaxa = 0;
  dxTSeg = millis();

  esp_wifi_set_promiscuous(false);
  wifi_promiscuous_filter_t filt;
  filt.filter_mask = WIFI_PROMIS_FILTER_MASK_MGMT;
  esp_wifi_set_promiscuous_filter(&filt);
  esp_wifi_set_promiscuous_rx_cb(&sniffer);
  esp_wifi_set_promiscuous(true);
  dxMudarCanal(1);
}

void dxSair() {
  esp_wifi_set_promiscuous(false);
}

void dxProcessarInfos() {
  while (iTail != iHead) {
    InfoAP in = (InfoAP &)iring[iTail];
    iTail = (iTail + 1) % IRING;
    bool existe = false;
    for (auto &r : nomes) if (memcmp(r.bssid, in.bssid, 6) == 0) { existe = true; break; }
    if (!existe && nomes.size() < 80) {
      RedeNome r;
      memcpy(r.bssid, in.bssid, 6);
      r.ssid = String(in.ssid);
      nomes.push_back(r);
    }
  }
}

void dxProcessarEventos() {
  bool novo = false;
  while (ringTail != ringHead) {
    DeauthEvt e = (DeauthEvt &)ring[ringTail];
    ringTail = (ringTail + 1) % RING;
    int idx = -1;
    for (size_t i = 0; i < alvos.size(); i++)
      if (memcmp(alvos[i].ap, e.ap, 6) == 0) { idx = i; break; }
    if (idx < 0) {
      if (alvos.size() >= 40) continue;
      Alvo a;
      memcpy(a.ap, e.ap, 6);
      a.qtd = 0;
      alvos.push_back(a);
      idx = alvos.size() - 1;
    }
    alvos[idx].qtd++;
    alvos[idx].canal = e.canal;
    alvos[idx].rssi = e.rssi;
    alvos[idx].disassoc = e.disassoc;
    novo = true;
    dxAtaque = millis();
  }
  if (novo) {
    std::sort(alvos.begin(), alvos.end(),
              [](const Alvo &a, const Alvo &b) { return a.qtd > b.qtd; });
    if (dxSom && millis() - dxBeep > 1000) {   // no maximo 1 bip por segundo
      M5Cardputer.Speaker.tone(2600, 70);
      dxBeep = millis();
    }
  }
}

void dxTeclado(char c) {
  switch (c) {
    case '\t': dxVista = (dxVista == CANAIS) ? LISTA : CANAIS; break;  // caso tab venha como char
    case ' ': dxTravado = !dxTravado; break;
    case ';':
      if (dxTravado) dxMudarCanal(canalAtual + 1);
      else if (dxVista == LISTA && dxSel > 0) dxSel--;
      break;
    case '.':
      if (dxTravado) dxMudarCanal(canalAtual - 1);
      else if (dxVista == LISTA && dxSel < (int)alvos.size() - 1) dxSel++;
      break;
    case 'r': case 'R':
      alvos.clear();
      totalDeauth = totalDisassoc = 0;
      for (int i = 0; i < 14; i++) porCanal[i] = 0;
      ringTail = ringHead;
      dxSel = 0;
      dxAtaque = 0;
      dxUltTotal = 0;
      dxTaxa = 0;
      break;
    case 's': case 'S': dxSom = !dxSom; break;
  }
}

void dxDesenharCanais() {
  const int x0 = 10, larg = 17, base = 128, topo = 52;
  uint32_t maxv = 1;
  for (int ch = 1; ch <= 13; ch++) if (porCanal[ch] > maxv) maxv = porCanal[ch];
  for (int ch = 1; ch <= 13; ch++) {
    int x = x0 + (ch - 1) * larg;
    uint32_t v = porCanal[ch];
    if (v > 0) {
      int h = map((long)v, 0, (long)maxv, 4, base - topo);
      cv.fillRect(x + 2, base - h, larg - 4, h, v > maxv / 2 ? TFT_RED : TFT_ORANGE);
      cv.setTextFont(0);                       // fonte pequena nos rotulos, sem colar
      cv.setTextColor(TFT_WHITE);
      cv.setTextDatum(bottom_center);
      cv.drawString(String((unsigned long)v), x + larg / 2, base - h - 1);
      cv.setFont(&fonts::Font2);
    }
    cv.setTextFont(0);
    cv.setTextColor(TFT_LIGHTGREY);
    cv.setTextDatum(top_center);
    cv.drawString(String(ch), x + larg / 2, base + 2);
    cv.setFont(&fonts::Font2);
  }
  cv.drawFastHLine(x0, base, 13 * larg, TFT_DARKGREY);
  cv.setTextColor(TFT_DARKGREY);
  cv.setTextDatum(top_left);
  cv.drawString("deauth por canal  (TAB: alvos)", 8, 48);
}

void dxDesenharLista() {
  if (alvos.empty()) {
    cv.setTextColor(TFT_LIGHTGREY);
    cv.setTextDatum(middle_center);
    cv.drawString("Nenhum ataque ainda  (TAB: canais)", 120, 90);
    cv.setTextDatum(top_left);
    return;
  }
  const int LINHAS = 5, y0 = 48;
  if (dxSel >= (int)alvos.size()) dxSel = alvos.size() - 1;
  if (dxSel < 0) dxSel = 0;
  int topo = dxSel - LINHAS + 1;
  if (topo < 0) topo = 0;
  for (int i = 0; i < LINHAS; i++) {
    int idx = topo + i;
    if (idx >= (int)alvos.size()) break;
    const Alvo &a = alvos[idx];
    int y = y0 + i * 17;
    if (idx == dxSel) cv.fillRect(0, y, 240, 17, 0x2945);
    String nome = nomeDe(a.ap);
    cv.setTextColor(TFT_WHITE);
    cv.setTextDatum(top_left);
    cv.drawString(cortar(nome.length() ? nome : macStr(a.ap), 140), 4, y);
    char d[20];
    snprintf(d, sizeof(d), "c%d x%lu", a.canal, (unsigned long)a.qtd);
    cv.setTextColor(TFT_ORANGE);
    cv.drawString(d, 150, y);
    cv.setTextColor(corSinal(a.rssi));
    cv.setTextDatum(top_right);
    cv.drawString(String(a.rssi), 236, y);
    cv.setTextDatum(top_left);
  }
}

void dxDesenhar() {
  cv.fillSprite(TFT_BLACK);
  // cabecalho
  cv.fillRect(0, 0, 240, 16, 0x1082);
  cv.setTextColor(TFT_CYAN);
  cv.setTextDatum(top_left);
  cv.drawString("Detector Deauth", 4, 0);
  char info[16];
  if (dxTravado) snprintf(info, sizeof(info), "FIXO c%d", canalAtual);
  else snprintf(info, sizeof(info), "varre c%d", canalAtual);
  cv.setTextColor(dxTravado ? TFT_YELLOW : TFT_LIGHTGREY);
  cv.setTextDatum(top_right);
  cv.drawString(info, 196, 0);
  uint16_t cor = dxTravado ? TFT_YELLOW : ((millis() / 200) % 2 ? TFT_BLUE : 0x1082);
  cv.fillCircle(206, 7, 3, cor);
  cv.setTextColor(dxSom ? TFT_GREEN : TFT_DARKGREY);
  cv.setTextDatum(top_right);
  cv.drawString("s", 215, 0);
  desenharBateria();
  mostrarRot();
  cv.setTextDatum(top_left);

  // faixa de status
  bool alerta = (millis() - dxAtaque < JANELA) && (totalDeauth + totalDisassoc > 0);
  int y = 18;
  if (alerta) {
    bool pisca = (millis() / 300) % 2;
    cv.fillRect(0, y, 240, 28, pisca ? 0x8000 : 0x4000);
    cv.setTextColor(TFT_WHITE);
    cv.setTextDatum(top_left);
    cv.drawString("! ATAQUE DETECTADO", 6, y + 2);
  } else {
    cv.fillRect(0, y, 240, 28, 0x0200);
    cv.setTextColor(TFT_GREEN);
    cv.setTextDatum(top_left);
    cv.drawString("Monitorando...", 6, y + 2);
  }
  char taxa[12];
  snprintf(taxa, sizeof(taxa), "%lu/s", (unsigned long)dxTaxa);
  cv.setTextColor(dxTaxa > 0 ? TFT_YELLOW : TFT_LIGHTGREY);
  cv.setTextDatum(top_right);
  cv.drawString(taxa, 236, y + 2);
  char tot[24];
  snprintf(tot, sizeof(tot), "D:%lu  Dis:%lu",
           (unsigned long)totalDeauth, (unsigned long)totalDisassoc);
  cv.setTextFont(0);
  cv.setTextColor(TFT_LIGHTGREY);
  cv.drawString(tot, 236, y + 19);
  cv.setFont(&fonts::Font2);
  cv.setTextDatum(top_left);

  if (dxVista == CANAIS) dxDesenharCanais();
  else dxDesenharLista();
  flushTela();
}

void dxLoop() {
  dxProcessarInfos();
  dxProcessarEventos();
  if (!dxTravado && millis() - dxHop > HOP_MS) {
    dxMudarCanal(canalAtual % 13 + 1);
    dxHop = millis();
  }
  if (millis() - dxTSeg >= 1000) {
    uint32_t t = totalDeauth + totalDisassoc;
    dxTaxa = t - dxUltTotal;
    dxUltTotal = t;
    dxTSeg = millis();
  }
  // registra no log quando ha ataque (no maximo 1 a cada 60s)
  bool atq = (millis() - dxAtaque < JANELA) && (totalDeauth + totalDisassoc > 0);
  if (atq && millis() - dxLogCd > 60000) {
    dxLogCd = millis();
    logAdd("DEAUTH", "ataque no canal " + String(canalAtual));
  }
}

// =====================================================================
//  DETECTOR DE EVIL TWIN (scan ativo, agrupa redes por nome)
// =====================================================================

static std::vector<Rede> etRedes;
static bool etEscaneando = false;
static uint32_t etUltimoScan = 0;
static int etSel = 0, etTopo = 0;
static bool etDetalhe = false;
static const uint32_t ET_INTERVALO = 6000;

struct Suspeito {
  String ssid;
  int qtd;
  bool segDif;              // seguranca diferente entre os MACs = forte indicio
  std::vector<int> membros; // indices em etRedes
};
static std::vector<Suspeito> etSusp;
static std::vector<String> etLogado;   // SSIDs ja registrados no log (evita repetir)

void etIniciarScan() {
  if (etEscaneando) return;
  WiFi.scanDelete();
  WiFi.scanNetworks(true, false);
  etEscaneando = true;
}

void etRecomputar() {
  etSusp.clear();
  std::vector<bool> usado(etRedes.size(), false);
  for (size_t i = 0; i < etRedes.size(); i++) {
    if (usado[i] || etRedes[i].ssid.length() == 0) continue;
    Suspeito s;
    s.ssid = etRedes[i].ssid;
    s.membros.push_back(i);
    usado[i] = true;
    for (size_t j = i + 1; j < etRedes.size(); j++)
      if (!usado[j] && etRedes[j].ssid == s.ssid) { s.membros.push_back(j); usado[j] = true; }
    if (s.membros.size() >= 2) {
      s.qtd = s.membros.size();
      s.segDif = false;
      wifi_auth_mode_t seg0 = etRedes[s.membros[0]].seg;
      for (int m : s.membros) if (etRedes[m].seg != seg0) s.segDif = true;
      etSusp.push_back(s);
      // registra no log os casos realmente suspeitos (mesmo SSID, seguranca diferente), 1x por SSID
      if (s.segDif) {
        bool ja = false;
        for (auto &x : etLogado) if (x == s.ssid) { ja = true; break; }
        if (!ja) { etLogado.push_back(s.ssid); logAdd("EVILTWIN", s.ssid); }
      }
    }
  }
  std::sort(etSusp.begin(), etSusp.end(), [](const Suspeito &a, const Suspeito &b) {
    if (a.segDif != b.segDif) return a.segDif;
    return a.qtd > b.qtd;
  });
}

void etColetar() {
  if (!etEscaneando) return;
  int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING) return;
  etEscaneando = false;
  etUltimoScan = millis();
  if (n < 0) return;
  etRedes.clear();
  for (int i = 0; i < n; i++) {
    Rede r;
    r.ssid = WiFi.SSID(i);
    r.bssid = WiFi.BSSIDstr(i);
    r.rssi = WiFi.RSSI(i);
    r.canal = WiFi.channel(i);
    r.seg = WiFi.encryptionType(i);
    etRedes.push_back(r);
  }
  WiFi.scanDelete();
  etRecomputar();
  if (etSel >= (int)etSusp.size()) etSel = max(0, (int)etSusp.size() - 1);
  if (etDetalhe && etSusp.empty()) etDetalhe = false;
}

void etEntrar() {
  esp_wifi_set_promiscuous(false);
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  etRedes.clear();
  etSusp.clear();
  etSel = etTopo = 0;
  etDetalhe = false;
  etIniciarScan();
}

void etTeclado(char c) {
  switch (c) {
    case ';': if (etSel > 0) etSel--; break;
    case '.': if (etSel < (int)etSusp.size() - 1) etSel++; break;
    case 'r': case 'R': etIniciarScan(); break;
  }
}

void etDesenhar() {
  cv.fillSprite(TFT_BLACK);
  cv.fillRect(0, 0, 240, 16, 0x1082);
  cv.setTextColor(TFT_CYAN);
  cv.setTextDatum(top_left);
  cv.drawString("Evil Twin", 4, 0);
  uint16_t cor = etEscaneando ? ((millis() / 250) % 2 ? TFT_BLUE : 0x1082) : TFT_GREEN;
  cv.fillCircle(210, 7, 4, cor);
  desenharBateria();
  mostrarRot();
  cv.setTextDatum(top_left);

  if (etDetalhe && !etSusp.empty()) {
    const Suspeito &s = etSusp[etSel];
    cv.setTextColor(s.segDif ? TFT_RED : TFT_YELLOW);
    cv.drawString(cortar(s.ssid, 232), 4, 20);
    int y = 40;
    for (int k = 0; k < (int)s.membros.size() && k < 5; k++) {
      const Rede &r = etRedes[s.membros[k]];
      cv.setTextColor(r.seg == WIFI_AUTH_OPEN ? TFT_ORANGE : TFT_WHITE);
      cv.setTextDatum(top_left);
      cv.drawString(r.bssid, 4, y);
      cv.setTextFont(0);
      char d[18];
      snprintf(d, sizeof(d), "c%d %s", r.canal, nomeSeg(r.seg));
      cv.drawString(d, 148, y + 2);
      cv.setFont(&fonts::Font2);
      cv.setTextColor(corSinal(r.rssi));
      cv.setTextDatum(top_right);
      cv.drawString(String(r.rssi), 236, y);
      cv.setTextDatum(top_left);
      y += 17;
    }
    cv.setTextColor(TFT_DARKGREY);
    cv.setTextDatum(bottom_right);
    cv.drawString("ENTER volta", 236, 134);
    cv.setTextDatum(top_left);
    flushTela();
    return;
  }

  if (etSusp.empty()) {
    cv.setTextDatum(middle_center);
    cv.setTextColor(etEscaneando ? TFT_LIGHTGREY : TFT_GREEN);
    cv.drawString(etEscaneando ? "Escaneando..." : "Nenhum nome duplicado", 120, 72);
    cv.setTextDatum(top_left);
    flushTela();
    return;
  }

  cv.setTextFont(0);
  cv.setTextColor(TFT_DARKGREY);
  cv.setTextDatum(top_left);
  cv.drawString("mesmo nome, +1 MAC   (ENTER detalha)", 4, 17);
  cv.setFont(&fonts::Font2);

  const int LINHAS = 5, ALT = 18, y0 = 30;
  if (etSel < etTopo) etTopo = etSel;
  if (etSel >= etTopo + LINHAS) etTopo = etSel - LINHAS + 1;
  for (int i = 0; i < LINHAS; i++) {
    int idx = etTopo + i;
    if (idx >= (int)etSusp.size()) break;
    const Suspeito &s = etSusp[idx];
    int y = y0 + i * ALT;
    if (idx == etSel) cv.fillRect(0, y, 240, ALT, 0x2945);
    uint16_t cr = s.segDif ? TFT_RED : TFT_YELLOW;
    cv.fillCircle(8, y + 9, 3, cr);
    cv.setTextColor(TFT_WHITE);
    cv.setTextDatum(top_left);
    cv.drawString(cortar(s.ssid, 150), 18, y);
    char d[16];
    snprintf(d, sizeof(d), "%d APs", s.qtd);
    cv.setTextColor(cr);
    cv.setTextDatum(top_right);
    cv.drawString(d, 236, y);
    cv.setTextDatum(top_left);
  }
  flushTela();
}

void etLoop() {
  etColetar();
  if (!etEscaneando && millis() - etUltimoScan > ET_INTERVALO) etIniciarScan();
}

// =====================================================================
//  ANTI-TRACKER BLE (escuta Bluetooth, acha AirTag / Tile / SmartTag)
// =====================================================================

enum TrackTipo { T_AIRTAG, T_TILE, T_SMARTTAG };

struct BtSight { uint8_t addr[6]; int8_t rssi; uint8_t tipo; };
static const int BRING = 64;
static volatile BtSight bring[BRING];
static volatile uint16_t bHead = 0, bTail = 0;

struct Tracker {
  uint8_t addr[6];
  uint8_t tipo;
  int8_t rssi;
  uint32_t primeiraVez;
  uint32_t ultimaVez;
};
static std::vector<Tracker> btTrackers;
static NimBLEScan *btScan = nullptr;
static bool btLigado = false;
static bool btSom = true;
static int btSel = 0;
static uint32_t btBeep = 0, btAlerta = 0;
static const uint32_t PERSIST_MS = 90000;   // visto por mais que isso = suspeito de seguir
static const uint32_t SOME_MS = 30000;      // some da lista se nao for visto por isso

const char *nomeTipo(uint8_t t) {
  switch (t) {
    case T_AIRTAG: return "AirTag/FindMy";
    case T_TILE: return "Tile";
    case T_SMARTTAG: return "SmartTag";
    default: return "BLE";
  }
}

String macBLE(const uint8_t *m) {
  char b[18];
  snprintf(b, sizeof(b), "%02X:%02X:%02X:%02X:%02X:%02X", m[5], m[4], m[3], m[2], m[1], m[0]);
  return String(b);
}

class BtCB : public NimBLEAdvertisedDeviceCallbacks {
  void onResult(NimBLEAdvertisedDevice *dev) override {
    int tipo = -1;
    if (dev->haveManufacturerData()) {
      std::string md = dev->getManufacturerData();
      if (md.size() >= 3 && (uint8_t)md[0] == 0x4C && (uint8_t)md[1] == 0x00 &&
          (uint8_t)md[2] == 0x12)
        tipo = T_AIRTAG;                               // Apple Find My
    }
    if (tipo < 0 && dev->haveServiceUUID()) {
      for (int i = 0; i < dev->getServiceUUIDCount(); i++) {
        std::string u = dev->getServiceUUID(i).toString();
        if (u.find("feed") != std::string::npos || u.find("feec") != std::string::npos) tipo = T_TILE;
        else if (u.find("fd5a") != std::string::npos || u.find("fd59") != std::string::npos) tipo = T_SMARTTAG;
      }
    }
    if (tipo < 0) return;                              // so guarda trackers

    uint16_t h = bHead, nx = (h + 1) % BRING;
    if (nx == bTail) return;
    BtSight &s = (BtSight &)bring[h];
    memcpy(s.addr, dev->getAddress().getNative(), 6);
    s.rssi = dev->getRSSI();
    s.tipo = tipo;
    bHead = nx;
  }
};
static BtCB btCb;

void btEntrar() {
  esp_wifi_set_promiscuous(false);
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);               // libera RAM para o Bluetooth
  delay(60);
  btTrackers.clear();
  bTail = bHead;
  btSel = 0;
  btAlerta = 0;
  NimBLEDevice::init("");
  btScan = NimBLEDevice::getScan();
  btScan->setAdvertisedDeviceCallbacks(&btCb, true);
  btScan->setActiveScan(false);      // passivo: so escuta
  btScan->setInterval(160);
  btScan->setWindow(100);
  btScan->start(0, nullptr, false);  // continuo
  btLigado = true;
}

void btSair() {
  if (!btLigado) return;
  if (btScan) btScan->stop();
  NimBLEDevice::deinit(true);
  btScan = nullptr;
  btLigado = false;
  delay(60);
  WiFi.mode(WIFI_STA);               // devolve o WiFi para as outras ferramentas
  WiFi.disconnect();
}

void btProcessar() {
  while (bTail != bHead) {
    BtSight s = (BtSight &)bring[bTail];
    bTail = (bTail + 1) % BRING;
    int idx = -1;
    for (size_t i = 0; i < btTrackers.size(); i++)
      if (memcmp(btTrackers[i].addr, s.addr, 6) == 0) { idx = i; break; }
    if (idx < 0) {
      if (btTrackers.size() >= 30) continue;
      Tracker t;
      memcpy(t.addr, s.addr, 6);
      t.tipo = s.tipo;
      t.primeiraVez = millis();
      btTrackers.push_back(t);
      idx = btTrackers.size() - 1;
    }
    btTrackers[idx].rssi = s.rssi;
    btTrackers[idx].ultimaVez = millis();
    btTrackers[idx].tipo = s.tipo;
  }
  uint32_t agora = millis();
  for (int i = (int)btTrackers.size() - 1; i >= 0; i--)
    if (agora - btTrackers[i].ultimaVez > SOME_MS) btTrackers.erase(btTrackers.begin() + i);
  bool persist = false;
  for (auto &t : btTrackers)
    if (agora - t.primeiraVez > PERSIST_MS) persist = true;
  if (persist) {
    btAlerta = agora;
    if (btSom && agora - btBeep > 3000) { M5Cardputer.Speaker.tone(2200, 90); btBeep = agora; }
  }
}

void btTeclado(char c) {
  switch (c) {
    case ';': if (btSel > 0) btSel--; break;
    case '.': if (btSel < (int)btTrackers.size() - 1) btSel++; break;
    case 'r': case 'R': btTrackers.clear(); bTail = bHead; btSel = 0; btAlerta = 0; break;
    case 's': case 'S': btSom = !btSom; break;
  }
}

void btDesenhar() {
  cv.fillSprite(TFT_BLACK);
  cv.fillRect(0, 0, 240, 16, 0x1082);
  cv.setTextColor(TFT_CYAN);
  cv.setTextDatum(top_left);
  cv.drawString("Anti-Tracker", 4, 0);
  cv.fillCircle(210, 7, 4, (millis() / 300) % 2 ? TFT_BLUE : 0x1082);
  cv.setTextColor(btSom ? TFT_GREEN : TFT_DARKGREY);
  cv.setTextDatum(top_right);
  cv.drawString("s", 198, 0);
  desenharBateria();
  mostrarRot();
  cv.setTextDatum(top_left);

  bool alerta = (millis() - btAlerta < 4000) && !btTrackers.empty();
  int y = 18;
  if (alerta) {
    bool p = (millis() / 300) % 2;
    cv.fillRect(0, y, 240, 24, p ? 0x8000 : 0x4000);
    cv.setTextColor(TFT_WHITE);
    cv.setTextDatum(middle_left);
    cv.drawString("! TRACKER SEGUINDO?", 6, y + 12);
  } else {
    cv.fillRect(0, y, 240, 24, 0x0200);
    cv.setTextColor(TFT_GREEN);
    cv.setTextDatum(middle_left);
    cv.drawString("Vigiando BLE...", 6, y + 12);
  }
  char c[16];
  snprintf(c, sizeof(c), "%d tags", (int)btTrackers.size());
  cv.setTextColor(TFT_WHITE);
  cv.setTextDatum(middle_right);
  cv.drawString(c, 236, y + 12);
  cv.setTextDatum(top_left);

  if (btTrackers.empty()) {
    cv.setTextColor(TFT_LIGHTGREY);
    cv.setTextDatum(middle_center);
    cv.drawString("Nenhum tracker por perto", 120, 86);
    cv.setTextDatum(top_left);
    flushTela();
    return;
  }

  const int LINHAS = 4, ALT = 20, y0 = 46;
  if (btSel >= (int)btTrackers.size()) btSel = btTrackers.size() - 1;
  if (btSel < 0) btSel = 0;
  int topo = btSel - LINHAS + 1;
  if (topo < 0) topo = 0;
  uint32_t agora = millis();
  for (int i = 0; i < LINHAS; i++) {
    int idx = topo + i;
    if (idx >= (int)btTrackers.size()) break;
    const Tracker &t = btTrackers[idx];
    int yy = y0 + i * ALT;
    if (idx == btSel) cv.fillRect(0, yy, 240, ALT, 0x2945);
    bool susp = (agora - t.primeiraVez) > PERSIST_MS;
    uint32_t dur = (agora - t.primeiraVez) / 1000;

    cv.setTextColor(susp ? TFT_RED : TFT_WHITE);
    cv.setTextDatum(top_left);
    cv.drawString(nomeTipo(t.tipo), 4, yy);
    cv.setTextFont(0);
    cv.setTextColor(TFT_DARKGREY);
    cv.drawString(macBLE(t.addr), 4, yy + 11);
    cv.setFont(&fonts::Font2);

    char d[12];
    snprintf(d, sizeof(d), "%lus", (unsigned long)dur);
    cv.setTextColor(susp ? TFT_RED : TFT_ORANGE);
    cv.setTextDatum(top_right);
    cv.drawString(d, 236, yy);
    cv.setTextFont(0);
    cv.setTextColor(corSinal(t.rssi));
    cv.drawString(String(t.rssi) + " dBm", 236, yy + 12);
    cv.setFont(&fonts::Font2);
    cv.setTextDatum(top_left);
  }
  flushTela();
}

void btLoop() {
  btProcessar();
}

// --- Coordenacao entre os cards (alertas via ESP-NOW) ---
// declarado aqui porque o Sentinela (abaixo) usa; definido na secao do Chat
static const uint8_t COORD_MAGIC = 0x01;   // 1o byte marca pacote de coordenacao
static const uint8_t AUDIO_MAGIC = 0x02;   // 1o byte marca pacote de evento de audio (nivel ouvido)
static volatile bool     daRemoteNovo = false;   // chegou nivel de audio de outro card
static volatile int      daRemoteRms = 0;
static volatile char     daRemoteNome[12];
static volatile uint32_t daRemoteQuando = 0;
static volatile bool coApareceu = false;
static volatile char coTexto[80];
static volatile uint8_t coMac[6];
static uint32_t coBannerAte = 0, coBeep = 0;
static String coBannerTxt = "";
static bool coLigado = true;               // envia alertas p/ o outro card (tecla C)
void coEnviar(String t);
void coProcessar();
void pnChatLigar();      // definida na secao do Painel Web (ESP-NOW no canal do WiFi)
void espNowDesligar();   // definida na secao do Chat (encerra o ESP-NOW)

// =====================================================================
//  SENTINELA DA REDE (conecta no WiFi e avisa aparelho novo)
// =====================================================================

enum SnEstado { SN_ESCOLHER, SN_SENHA, SN_CONECTANDO, SN_MONITOR, SN_ERRO };
static SnEstado snEstado = SN_ESCOLHER;

static std::vector<Rede> snRedes;
static bool snEscaneando = false;
static uint32_t snUltScan = 0;
static int snSel = 0, snTopo = 0;

static String snSsid, snPass;
static uint32_t snConIni = 0;

struct Disp {
  uint8_t mac[6];
  IPAddress ip;
  uint32_t visto;
  bool novo;
  bool presente;    // esta na rede agora? (false = sumiu)
};
static std::vector<Disp> snDisp;
static int snMsel = 0, snMtopo = 0;
static bool snBaseline = false;
static int snIdx = 1;
static uint8_t snB0, snB1, snB2, snMeu;
static IPAddress snGw;
static bool snEnviando = true;
static uint32_t snEspAte = 0;
static bool snPausado = false;
static uint32_t snProxCiclo = 0;
static bool snSom = true;
static uint32_t snBeep = 0, snAlerta = 0;

static struct netif *snStaNetif() {
  esp_netif_t *e = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
  if (!e) return nullptr;
  return (struct netif *)esp_netif_get_netif_impl(e);
}

void snIniciarScanRedes() {
  if (snEscaneando) return;
  WiFi.scanDelete();
  WiFi.scanNetworks(true, false);
  snEscaneando = true;
}

void snColetarRedes() {
  if (!snEscaneando) return;
  int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING) return;
  snEscaneando = false;
  snUltScan = millis();
  if (n < 0) return;
  snRedes.clear();
  for (int i = 0; i < n; i++) {
    Rede r;
    r.ssid = WiFi.SSID(i);
    r.bssid = WiFi.BSSIDstr(i);
    r.rssi = WiFi.RSSI(i);
    r.canal = WiFi.channel(i);
    r.seg = WiFi.encryptionType(i);
    if (r.ssid.length()) snRedes.push_back(r);
  }
  WiFi.scanDelete();
  std::sort(snRedes.begin(), snRedes.end(),
            [](const Rede &a, const Rede &b) { return a.rssi > b.rssi; });
  if (snSel >= (int)snRedes.size()) snSel = max(0, (int)snRedes.size() - 1);
}

void snIniciarConexao() {
  esp_wifi_set_promiscuous(false);
  WiFi.mode(WIFI_STA);
  WiFi.begin(snSsid.c_str(), snPass.c_str());
  snConIni = millis();
  snEstado = SN_CONECTANDO;
}

void snPrepararMonitor() {
  IPAddress ip = WiFi.localIP();
  snB0 = ip[0]; snB1 = ip[1]; snB2 = ip[2]; snMeu = ip[3];
  snGw = WiFi.gatewayIP();
  snDisp.clear();
  snMsel = snMtopo = 0;
  snBaseline = false;
  snIdx = 1;
  snEnviando = true;
  snPausado = false;
  snAlerta = 0;
  coApareceu = false;
  coBannerAte = 0;
}

void snRegistrar(ip4_addr_t *ipp, struct eth_addr *eth) {
  uint8_t mac[6];
  memcpy(mac, eth->addr, 6);
  bool zero = true;
  for (int i = 0; i < 6; i++) if (mac[i]) zero = false;
  if (zero) return;
  IPAddress ip(ip4_addr1(ipp), ip4_addr2(ipp), ip4_addr3(ipp), ip4_addr4(ipp));
  for (auto &d : snDisp)
    if (memcmp(d.mac, mac, 6) == 0) {
      if (!d.presente && snBaseline) {          // sumiu e voltou
        snAlerta = millis();
        logAdd("REDE", "voltou: " + ip.toString());
        coEnviar("voltou " + ip.toString());
        if (snSom && millis() - snBeep > 2000) { M5Cardputer.Speaker.tone(2000, 90); snBeep = millis(); }
      }
      d.presente = true;
      d.visto = millis();
      d.ip = ip;
      return;
    }
  if (snDisp.size() >= 40) return;
  Disp d;
  memcpy(d.mac, mac, 6);
  d.ip = ip;
  d.visto = millis();
  d.novo = snBaseline;                // so marca "novo" depois da 1a varredura
  d.presente = true;
  snDisp.push_back(d);
  if (snBaseline) {
    snAlerta = millis();
    logAdd("REDE", "novo: " + d.ip.toString());
    coEnviar("novo " + d.ip.toString());
    if (snSom && millis() - snBeep > 2000) { M5Cardputer.Speaker.tone(2400, 90); snBeep = millis(); }
  }
}

void snSweep() {
  struct netif *nif = snStaNetif();
  if (!nif) return;

  if (snPausado) {
    if (millis() >= snProxCiclo) { snPausado = false; snIdx = 1; snEnviando = true; }
    return;
  }

  if (snEnviando) {
    for (int k = 0; k < 8 && snIdx <= 254; k++, snIdx++) {
      if (snIdx == snMeu) continue;
      ip4_addr_t t;
      IP4_ADDR(&t, snB0, snB1, snB2, snIdx);
      etharp_request(nif, &t);
    }
    snEnviando = false;
    snEspAte = millis() + 250;
    return;
  }

  if (millis() < snEspAte) return;
  // le a tabela ARP
  for (int i = 0; i < 10; i++) {
    ip4_addr_t *ipp;
    struct netif *n;
    struct eth_addr *eth;
    if (etharp_get_entry(i, &ipp, &n, &eth)) snRegistrar(ipp, eth);
  }
  if (snIdx > 254) {
    // checa quem sumiu da rede (ausente ha mais de 30s)
    if (snBaseline) {
      for (auto &d : snDisp) {
        if (d.presente && millis() - d.visto > 30000) {
          d.presente = false;
          snAlerta = millis();
          logAdd("REDE", "saiu: " + d.ip.toString());
          coEnviar("saiu " + d.ip.toString());
          if (snSom && millis() - snBeep > 2000) { M5Cardputer.Speaker.tone(1400, 120); snBeep = millis(); }
        }
      }
    }
    snBaseline = true;
    snPausado = true;
    snProxCiclo = millis() + 8000;    // espera antes de varrer de novo
  } else {
    snEnviando = true;
  }
}

void snEntrar() {
  esp_wifi_set_promiscuous(false);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(false);
  WiFi.disconnect();
  delay(80);
  snEstado = SN_ESCOLHER;
  snRedes.clear();
  snDisp.clear();
  snSel = snTopo = 0;
  snSsid = snPass = "";
  snIniciarScanRedes();
}

void snSair() {
  espNowDesligar();     // encerra a coordenacao (voltarMenu religa no canal do menu)
  WiFi.disconnect();
}

void snChar(char c) {
  if (c >= 32 && c < 127 && snPass.length() < 63) snPass += c;
}
void snDel() {
  if (snPass.length()) snPass.remove(snPass.length() - 1);
}
void snEnter() {
  if (snEstado == SN_ESCOLHER) {
    if (!snRedes.empty()) { snSsid = snRedes[snSel].ssid; snPass = ""; snEstado = SN_SENHA; }
  } else if (snEstado == SN_SENHA) {
    snIniciarConexao();
  } else if (snEstado == SN_ERRO) {
    snEstado = SN_ESCOLHER;
    snIniciarScanRedes();
  }
}
void snTeclado(char c) {
  if (snEstado == SN_ESCOLHER) {
    if (c == ';' && snSel > 0) snSel--;
    else if (c == '.' && snSel < (int)snRedes.size() - 1) snSel++;
    else if (c == 'r' || c == 'R') snIniciarScanRedes();
  } else if (snEstado == SN_MONITOR) {
    if (c == ';' && snMsel > 0) snMsel--;
    else if (c == '.' && snMsel < (int)snDisp.size() - 1) snMsel++;
    else if (c == 's' || c == 'S') snSom = !snSom;
    else if (c == 'c' || c == 'C') coLigado = !coLigado;
    else if (c == 'r' || c == 'R') { snDisp.clear(); snBaseline = false; snIdx = 1; snEnviando = true; snPausado = false; }
  }
}

void snLoop() {
  if (snEstado == SN_ESCOLHER) snColetarRedes();
  else if (snEstado == SN_CONECTANDO) {
    if (WiFi.status() == WL_CONNECTED) {
      // salva a rede e acerta o relogio (NTP) ao conectar
      prefs.begin("cfg", false);
      prefs.putString("ssid", snSsid);
      prefs.putString("pass", snPass);
      prefs.end();
      configTime(-3 * 3600, 0, "pool.ntp.org", "time.google.com");  // fuso de Sao Paulo (UTC-3)
      snPrepararMonitor();
      pnChatLigar();     // liga o ESP-NOW no canal do WiFi p/ coordenar com o outro card
      snEstado = SN_MONITOR;
    }
    else if (millis() - snConIni > 15000) snEstado = SN_ERRO;
  } else if (snEstado == SN_MONITOR) { snSweep(); coProcessar(); }
}

void snCabecalho() {
  cv.fillRect(0, 0, 240, 16, 0x1082);
  cv.setTextColor(TFT_CYAN);
  cv.setTextDatum(top_left);
  cv.drawString("Sentinela", 4, 0);
  desenharBateria();
  mostrarRot();
  cv.setTextDatum(top_left);
}

void snDesenhar() {
  cv.fillSprite(TFT_BLACK);

  if (snEstado == SN_ESCOLHER) {
    snCabecalho();
    uint16_t cor = snEscaneando ? ((millis() / 250) % 2 ? TFT_BLUE : 0x1082) : TFT_GREEN;
    cv.fillCircle(210, 7, 4, cor);
    cv.setTextFont(0);
    cv.setTextColor(TFT_DARKGREY);
    cv.drawString("escolha sua rede  (ENTER)", 4, 17);
    cv.setFont(&fonts::Font2);
    if (snRedes.empty()) {
      cv.setTextColor(TFT_LIGHTGREY);
      cv.setTextDatum(middle_center);
      cv.drawString(snEscaneando ? "Escaneando..." : "Nenhuma rede [r]", 120, 80);
      cv.setTextDatum(top_left);
      flushTela();
      return;
    }
    const int LINHAS = 5, ALT = 18, y0 = 30;
    if (snSel < snTopo) snTopo = snSel;
    if (snSel >= snTopo + LINHAS) snTopo = snSel - LINHAS + 1;
    for (int i = 0; i < LINHAS; i++) {
      int idx = snTopo + i;
      if (idx >= (int)snRedes.size()) break;
      const Rede &r = snRedes[idx];
      int y = y0 + i * ALT;
      if (idx == snSel) cv.fillRect(0, y, 240, ALT, 0x2945);
      cv.setTextColor(r.seg == WIFI_AUTH_OPEN ? TFT_ORANGE : TFT_WHITE);
      cv.setTextDatum(top_left);
      cv.drawString(cortar(r.ssid, 180), 6, y);
      cv.setTextColor(corSinal(r.rssi));
      cv.setTextDatum(top_right);
      cv.drawString(String(r.rssi), 236, y);
      cv.setTextDatum(top_left);
    }
    flushTela();
    return;
  }

  if (snEstado == SN_SENHA) {
    snCabecalho();
    cv.setTextColor(TFT_LIGHTGREY);
    cv.drawString("Rede:", 4, 24);
    cv.setTextColor(TFT_WHITE);
    cv.drawString(cortar(snSsid, 190), 48, 24);
    cv.setTextColor(TFT_LIGHTGREY);
    cv.drawString("Senha:", 4, 52);
    cv.drawRect(4, 70, 232, 22, TFT_DARKGREY);
    cv.setTextColor(TFT_GREEN);
    String vis = snPass;
    if ((millis() / 500) % 2) vis += "_";
    cv.setTextDatum(middle_left);
    cv.drawString(cortar(vis, 224), 10, 81);
    cv.setTextDatum(top_left);
    cv.setTextColor(TFT_DARKGREY);
    cv.setTextFont(0);
    cv.drawString("ENTER conecta   DEL apaga   ` cancela", 4, 100);
    cv.setFont(&fonts::Font2);
    flushTela();
    return;
  }

  if (snEstado == SN_CONECTANDO) {
    snCabecalho();
    cv.setTextColor(TFT_YELLOW);
    cv.setTextDatum(middle_center);
    cv.drawString("Conectando...", 120, 70);
    cv.setTextColor(TFT_LIGHTGREY);
    cv.drawString(cortar(snSsid, 220), 120, 92);
    cv.setTextDatum(top_left);
    flushTela();
    return;
  }

  if (snEstado == SN_ERRO) {
    snCabecalho();
    cv.setTextColor(TFT_RED);
    cv.setTextDatum(middle_center);
    cv.drawString("Falha ao conectar", 120, 66);
    cv.setTextColor(TFT_LIGHTGREY);
    cv.drawString("Senha errada? ENTER tenta outra", 120, 88);
    cv.setTextDatum(top_left);
    flushTela();
    return;
  }

  // SN_MONITOR
  cv.fillRect(0, 0, 240, 16, 0x1082);
  cv.setTextColor(TFT_CYAN);
  cv.setTextDatum(top_left);
  cv.drawString("Sentinela", 4, 0);
  cv.setTextColor(snSom ? TFT_GREEN : TFT_DARKGREY);
  cv.setTextDatum(top_right);
  cv.drawString("s", 196, 0);
  uint16_t cor = snPausado ? TFT_GREEN : ((millis() / 250) % 2 ? TFT_BLUE : 0x1082);
  cv.fillCircle(207, 7, 4, cor);
  desenharBateria();
  mostrarRot();
  cv.setTextFont(0);
  cv.setTextColor(coLigado ? TFT_CYAN : TFT_DARKGREY);   // indicador de coordenacao
  cv.setTextDatum(top_right);
  cv.drawString("CO", 168, 3);
  cv.setFont(&fonts::Font2);
  cv.setTextDatum(top_left);

  bool coAtivo = (millis() < coBannerAte);
  bool alerta = (millis() - snAlerta < 5000) && snBaseline;
  int y = 18;
  if (coAtivo) {
    // alerta vindo do OUTRO card: faixa roxa piscando, ocupa a largura toda
    bool p = (millis() / 300) % 2;
    cv.fillRect(0, y, 240, 22, p ? 0x780F : 0x300C);
    cv.setTextColor(TFT_WHITE);
    cv.setTextDatum(middle_left);
    cv.drawString(cortar("! " + coBannerTxt, 232), 6, y + 11);
    cv.setTextDatum(top_left);
  } else {
    if (alerta) {
      bool p = (millis() / 300) % 2;
      cv.fillRect(0, y, 240, 22, p ? 0x8000 : 0x4000);
      cv.setTextColor(TFT_WHITE);
      cv.setTextDatum(middle_left);
      cv.drawString("! APARELHO NOVO", 6, y + 11);
    } else {
      cv.fillRect(0, y, 240, 22, 0x0200);
      cv.setTextColor(snBaseline ? TFT_GREEN : TFT_YELLOW);
      cv.setTextDatum(middle_left);
      cv.drawString(snBaseline ? "Vigiando a rede" : "Mapeando...", 6, y + 11);
    }
    char c[14];
    snprintf(c, sizeof(c), "%d apar", (int)snDisp.size());
    cv.setTextColor(TFT_WHITE);
    cv.setTextDatum(middle_right);
    cv.drawString(c, 236, y + 11);
    cv.setTextDatum(top_left);
  }

  if (snDisp.empty()) {
    cv.setTextColor(TFT_LIGHTGREY);
    cv.setTextDatum(middle_center);
    cv.drawString("Procurando aparelhos...", 120, 88);
    cv.setTextDatum(top_left);
    flushTela();
    return;
  }

  const int LINHAS = 4, ALT = 20, y0 = 44;
  if (snMsel >= (int)snDisp.size()) snMsel = snDisp.size() - 1;
  if (snMsel < 0) snMsel = 0;
  if (snMsel < snMtopo) snMtopo = snMsel;
  if (snMsel >= snMtopo + LINHAS) snMtopo = snMsel - LINHAS + 1;
  for (int i = 0; i < LINHAS; i++) {
    int idx = snMtopo + i;
    if (idx >= (int)snDisp.size()) break;
    const Disp &d = snDisp[idx];
    int yy = y0 + i * ALT;
    if (idx == snMsel) cv.fillRect(0, yy, 240, ALT, 0x2945);
    bool ehGw = (d.ip == snGw);
    cv.setTextColor(!d.presente ? 0x528A : (d.novo ? TFT_RED : (ehGw ? TFT_CYAN : TFT_WHITE)));
    cv.setTextDatum(top_left);
    String tag = !d.presente ? " sumiu" : (ehGw ? " (roteador)" : (d.novo ? " NOVO" : ""));
    cv.drawString(d.ip.toString() + tag, 4, yy);
    cv.setTextFont(0);
    cv.setTextColor(TFT_DARKGREY);
    char m[20];
    snprintf(m, sizeof(m), "%02X:%02X:%02X:%02X:%02X:%02X",
             d.mac[0], d.mac[1], d.mac[2], d.mac[3], d.mac[4], d.mac[5]);
    cv.drawString(m, 4, yy + 11);
    cv.setFont(&fonts::Font2);
  }
  flushTela();
}

// =====================================================================
//  CHAT ESP-NOW (conversa direta entre dois Cardputers, sem WiFi/internet)
// =====================================================================

static const uint8_t CH_CANAL = 1;   // os dois aparelhos precisam do mesmo canal

struct ChRx { uint8_t mac[6]; char texto[200]; };
static const int CHRING = 16;
static volatile ChRx chRing[CHRING];
static volatile uint16_t chH = 0, chT = 0;

struct ChLinha { String quem; String txt; bool meu; };
static std::vector<ChLinha> chHist;
static String chInput = "";
static String chMeuId = "----";
static bool chIniciado = false;
static uint32_t chBeep = 0;

String idMac(const uint8_t *m) {
  char b[6];
  snprintf(b, sizeof(b), "%02X%02X", m[4], m[5]);
  return String(b);
}

void chOnRecv(const uint8_t *mac, const uint8_t *data, int len) {
  if (len > 0 && data[0] == COORD_MAGIC) {     // pacote de coordenacao (nao e chat)
    int n = len - 1; if (n > 79) n = 79; if (n < 0) n = 0;
    memcpy((void *)coTexto, data + 1, n);
    coTexto[n] = 0;
    memcpy((void *)coMac, mac, 6);
    coApareceu = true;
    return;
  }
  if (len > 2 && data[0] == AUDIO_MAGIC) {     // evento de audio: a intensidade (rms) que o outro card ouviu
    daRemoteRms = ((int)data[1] << 8) | data[2];
    int n = len - 3; if (n > 10) n = 10; if (n < 0) n = 0;
    memcpy((void *)daRemoteNome, data + 3, n);
    daRemoteNome[n] = 0;
    daRemoteQuando = millis();
    daRemoteNovo = true;
    return;
  }
  uint16_t h = chH, nx = (h + 1) % CHRING;
  if (nx == chT) return;
  ChRx &r = (ChRx &)chRing[h];
  memcpy(r.mac, mac, 6);
  int n = len;
  if (n > 199) n = 199;
  if (n < 0) n = 0;
  memcpy(r.texto, data, n);
  r.texto[n] = 0;
  chH = nx;
}

// liga o ESP-NOW para escutar mensagens em segundo plano (idempotente)
// usado tanto no menu/descanso quanto no chat
void espNowLigar() {
  if (chIniciado) return;
  esp_wifi_set_promiscuous(false);
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  delay(40);
  esp_wifi_set_channel(CH_CANAL, WIFI_SECOND_CHAN_NONE);

  uint8_t mac[6];
  WiFi.macAddress(mac);
  chMeuId = idMac(mac);

  chT = chH;   // descarta o que estava pendente no buffer

  if (esp_now_init() == ESP_OK) {
    esp_now_register_recv_cb(chOnRecv);
    esp_now_peer_info_t p;
    memset(&p, 0, sizeof(p));
    memset(p.peer_addr, 0xFF, 6);      // broadcast: fala com todos no canal
    p.channel = CH_CANAL;
    p.encrypt = false;
    esp_now_add_peer(&p);
    chIniciado = true;
  }
}

void espNowDesligar() {
  if (!chIniciado) return;
  esp_now_deinit();
  chIniciado = false;
}

// Modo do chat: offline (canal 1, sem WiFi) OU conectado (WiFi, canal da rede).
// O modo conectado deixa o Chat no MESMO canal do Painel Web, entao celular,
// Chat e Painel conversam todos juntos. Cai no offline se nao houver WiFi salvo.
enum ChCon { CH_OFF, CH_CONECTANDO, CH_CONECTADO };
static ChCon chCon = CH_OFF;
static uint32_t chConIni = 0;
void pnChatLigar();   // definida na secao do Painel Web (ESP-NOW no canal do WiFi)

void chEntrar() {
  chInput = "";
  prefs.begin("cfg", true);
  String ss = prefs.getString("ssid", "");
  String pw = prefs.getString("pass", "");
  prefs.end();
  if (ss.length()) {
    espNowDesligar();
    esp_wifi_set_promiscuous(false);
    WiFi.mode(WIFI_STA);
    WiFi.begin(ss.c_str(), pw.c_str());
    chCon = CH_CONECTANDO;
    chConIni = millis();
  } else {
    espNowLigar();          // sem WiFi salvo: modo offline no canal 1
    chCon = CH_OFF;
  }
}

void chSair() {
  if (chCon != CH_OFF) {    // estava conectado: encerra e devolve o radio ao menu
    espNowDesligar();
    WiFi.disconnect(true);
    delay(40);
    WiFi.mode(WIFI_STA);
    chCon = CH_OFF;
  }
}

void chProcessar() {
  while (chT != chH) {
    ChRx r = (ChRx &)chRing[chT];
    chT = (chT + 1) % CHRING;
    ChLinha l;
    l.quem = idMac(r.mac);
    l.txt = String(r.texto);
    l.meu = false;
    chHist.push_back(l);
    if (chHist.size() > 40) chHist.erase(chHist.begin());
    if (millis() - chBeep > 400) { M5Cardputer.Speaker.tone(2000, 50); chBeep = millis(); }
  }
}

// envia um alerta de coordenacao para o(s) outro(s) card(s) no mesmo canal
void coEnviar(String t) {
  if (!chIniciado || !coLigado) return;
  if (t.length() > 70) t = t.substring(0, 70);
  uint8_t pkt[80];
  pkt[0] = COORD_MAGIC;
  memcpy(pkt + 1, t.c_str(), t.length());
  uint8_t bc[6]; memset(bc, 0xFF, 6);
  esp_now_send(bc, pkt, t.length() + 1);
}

// mostra o alerta recebido do outro card (banner + beep + log)
void coProcessar() {
  if (!coApareceu) return;
  coApareceu = false;
  String t = String((const char *)coTexto);
  String id = idMac((const uint8_t *)coMac);
  coBannerTxt = t + " (card " + id + ")";
  coBannerAte = millis() + 6000;
  if (millis() - coBeep > 500) { M5Cardputer.Speaker.tone(2600, 160); coBeep = millis(); }
  logAdd("COORD", t + " (card " + id + ")");
}

void chEnviar() {
  if (!chInput.length() || !chIniciado) return;
  uint8_t bc[6];
  memset(bc, 0xFF, 6);
  esp_now_send(bc, (const uint8_t *)chInput.c_str(), chInput.length() + 1);
  ChLinha l;
  l.quem = "voce";
  l.txt = chInput;
  l.meu = true;
  chHist.push_back(l);
  if (chHist.size() > 40) chHist.erase(chHist.begin());
  chInput = "";
}

void chChar(char c) {
  if (c >= 32 && c < 127 && chInput.length() < 180) chInput += c;
}
void chDel() {
  if (chInput.length()) chInput.remove(chInput.length() - 1);
}

void chLoop() {
  if (chCon == CH_CONECTANDO) {
    if (WiFi.status() == WL_CONNECTED) {
      pnChatLigar();          // ESP-NOW no canal do WiFi (igual ao Painel)
      chCon = CH_CONECTADO;
    } else if (millis() - chConIni > 10000) {
      WiFi.disconnect();
      delay(40);
      espNowLigar();          // falhou a conexao: cai pro offline canal 1
      chCon = CH_OFF;
    }
  }
  chProcessar();
}

void chDesenhar() {
  cv.fillSprite(TFT_BLACK);
  cv.fillRect(0, 0, 240, 16, 0x1082);
  cv.setTextColor(TFT_CYAN);
  cv.setTextDatum(top_left);
  cv.drawString("Chat ESP-NOW", 4, 0);
  cv.setTextDatum(top_right);
  if (chCon == CH_CONECTANDO) {
    cv.setTextColor(TFT_YELLOW);
    cv.drawString("conectando...", 196, 0);
  } else {
    cv.setTextColor(chIniciado ? TFT_GREEN : TFT_RED);
    cv.drawString("Eu:" + chMeuId + (chCon == CH_CONECTADO ? " (rede)" : " (local)"), 196, 0);
  }
  desenharBateria();
  mostrarRot();
  cv.setTextDatum(top_left);

  const int y0 = 20, lh = 17, maxl = 5;
  int total = chHist.size();
  int ini = total > maxl ? total - maxl : 0;
  int y = y0;
  if (total == 0) {
    cv.setTextColor(TFT_DARKGREY);
    cv.drawString("Digite e aperte ENTER", 4, y0 + 4);
  }
  for (int i = ini; i < total; i++) {
    const ChLinha &l = chHist[i];
    cv.setTextColor(l.meu ? TFT_GREENYELLOW : TFT_WHITE);
    cv.setTextDatum(top_left);
    String pre = l.meu ? "voce: " : (l.quem + ": ");
    cv.drawString(cortar(pre + l.txt, 234), 4, y);
    y += lh;
  }

  cv.drawRect(2, 112, 236, 21, TFT_DARKGREY);
  cv.setTextColor(TFT_WHITE);
  cv.setTextDatum(middle_left);
  String vis = chInput;
  if ((millis() / 500) % 2) vis += "_";
  cv.drawString(cortar(vis, 228), 6, 122);
  cv.setTextDatum(top_left);
  flushTela();
}

// =====================================================================
//  SCANNER DE REDE (host discovery + port scan + service fingerprint)
//  Usa o WiFi salvo no Sentinela; varre somente a SUA rede.
// =====================================================================
enum NsEstado { NS_CONECTANDO, NS_LISTA, NS_PORTAS, NS_SEMWIFI, NS_ERRO };
static NsEstado nsEstado = NS_CONECTANDO;

struct NsDisp { uint8_t mac[6]; IPAddress ip; };
static std::vector<NsDisp> nsDisp;
static int nsSel = 0, nsTopo = 0;
static uint8_t nsB0, nsB1, nsB2, nsMeu;
static uint32_t nsConIni = 0;
static int nsSweepIdx = 1;
static bool nsEnviando = true;
static uint32_t nsEspAte = 0, nsProxCiclo = 0;
static bool nsPausado = false;

struct NsPortaDef { uint16_t porta; const char *svc; };
static const NsPortaDef NS_PORTS[] = {
  {21, "FTP"}, {22, "SSH"}, {23, "Telnet"}, {53, "DNS"}, {80, "HTTP"},
  {110, "POP3"}, {139, "NetBIOS"}, {143, "IMAP"}, {443, "HTTPS"}, {445, "SMB"},
  {554, "RTSP"}, {1883, "MQTT"}, {3389, "RDP"}, {5900, "VNC"}, {8080, "HTTP-alt"},
  {8443, "HTTPS-alt"}, {8888, "HTTP-alt"}, {62078, "iDevice"}};
static const int NS_NPORTS = sizeof(NS_PORTS) / sizeof(NS_PORTS[0]);

struct NsPortaAberta { uint16_t porta; String svc; String banner; };
static std::vector<NsPortaAberta> nsAbertas;
static IPAddress nsAlvoIp;
static String nsAlvoMac;
static uint8_t nsAlvoMacB[6];
static int nsPorIdx = 0;

// --- Fingerprint: fabricante pelo OUI (3 primeiros bytes do MAC) ---
struct OuiDef { uint8_t p[3]; const char *nome; };
static const OuiDef OUIS[] = {
  // Espressif (ESP32 - inclui os nossos Cardputers!)
  {{0x24,0x0A,0xC4},"Espressif"},{{0x24,0x6F,0x28},"Espressif"},{{0x30,0xAE,0xA4},"Espressif"},
  {{0x3C,0x61,0x05},"Espressif"},{{0x84,0xCC,0xA8},"Espressif"},{{0xA4,0xCF,0x12},"Espressif"},
  {{0xB4,0xE6,0x2D},"Espressif"},{{0xCC,0x50,0xE3},"Espressif"},{{0xD8,0xA0,0x1D},"Espressif"},
  {{0xEC,0xFA,0xBC},"Espressif"},{{0x7C,0x9E,0xBD},"Espressif"},{{0x48,0x3F,0xDA},"Espressif"},
  // Raspberry Pi
  {{0xB8,0x27,0xEB},"RaspberryPi"},{{0xDC,0xA6,0x32},"RaspberryPi"},{{0xE4,0x5F,0x01},"RaspberryPi"},
  {{0x28,0xCD,0xC1},"RaspberryPi"},{{0x2C,0xCF,0x67},"RaspberryPi"},
  // Apple
  {{0x3C,0x07,0x54},"Apple"},{{0xA4,0x83,0xE7},"Apple"},{{0xF0,0x18,0x98},"Apple"},
  {{0xDC,0xA9,0x04},"Apple"},{{0x00,0x1C,0xB3},"Apple"},{{0x68,0x96,0x7B},"Apple"},
  {{0x90,0x84,0x0D},"Apple"},{{0xAC,0xBC,0x32},"Apple"},{{0xF4,0x1B,0xA1},"Apple"},{{0x88,0x66,0x5A},"Apple"},
  // Samsung
  {{0x00,0x16,0x6B},"Samsung"},{{0x34,0x23,0x87},"Samsung"},{{0x5C,0x0A,0x5B},"Samsung"},
  {{0x78,0x1F,0xDB},"Samsung"},{{0x8C,0x77,0x12},"Samsung"},{{0xE8,0x50,0x8B},"Samsung"},
  // Xiaomi
  {{0x28,0x6C,0x07},"Xiaomi"},{{0x50,0x8F,0x4C},"Xiaomi"},{{0x64,0x09,0x80},"Xiaomi"},
  {{0x78,0x11,0xDC},"Xiaomi"},{{0xF0,0xB4,0x29},"Xiaomi"},{{0x7C,0x49,0xEB},"Xiaomi"},
  // Amazon
  {{0x44,0x65,0x0D},"Amazon"},{{0xFC,0x65,0xDE},"Amazon"},{{0x68,0x37,0xE9},"Amazon"},
  {{0x74,0xC2,0x46},"Amazon"},{{0xF0,0x81,0x73},"Amazon"},{{0xAC,0x63,0xBE},"Amazon"},
  // Google / Nest
  {{0x54,0x60,0x09},"Google"},{{0xF4,0xF5,0xD8},"Google"},{{0x48,0xD6,0xD5},"Google"},{{0x1C,0xF2,0x9A},"Google"},
  // TP-Link
  {{0x50,0xC7,0xBF},"TP-Link"},{{0x60,0x32,0xB1},"TP-Link"},{{0xA4,0x2B,0xB0},"TP-Link"},
  {{0xEC,0x08,0x6B},"TP-Link"},{{0x54,0xAF,0x97},"TP-Link"},
  // Intel
  {{0x00,0x1E,0x67},"Intel"},{{0x3C,0xA9,0xF4},"Intel"},{{0x7C,0x7A,0x91},"Intel"},
  {{0xA0,0x88,0xB4},"Intel"},{{0x94,0xE9,0x79},"Intel"},{{0x34,0xF3,0x9A},"Intel"},
  // Huawei (roteadores comuns no Brasil)
  {{0xBC,0x7F,0x7B},"Huawei"},{{0x00,0x56,0x6D},"Huawei"},
};
static const int N_OUIS = sizeof(OUIS) / sizeof(OUIS[0]);

String nsVendor(const uint8_t *mac) {
  if (mac[0] & 0x02) return "aleatorio";      // MAC randomizado (privacidade do celular)
  for (int i = 0; i < N_OUIS; i++)
    if (mac[0] == OUIS[i].p[0] && mac[1] == OUIS[i].p[1] && mac[2] == OUIS[i].p[2])
      return OUIS[i].nome;
  char h[9];
  snprintf(h, sizeof(h), "%02X:%02X:%02X", mac[0], mac[1], mac[2]);
  return String(h);
}

// --- adivinha o tipo do aparelho pelas portas abertas ---
String nsTipo() {
  bool p139 = false, p445 = false, p554 = false, p62078 = false;
  bool p22 = false, p1883 = false, p3389 = false, p5900 = false, pWeb = false;
  for (auto &p : nsAbertas) {
    switch (p.porta) {
      case 139: p139 = true; break;
      case 445: p445 = true; break;
      case 554: p554 = true; break;
      case 62078: p62078 = true; break;
      case 22: p22 = true; break;
      case 1883: p1883 = true; break;
      case 3389: p3389 = true; break;
      case 5900: p5900 = true; break;
      case 80: case 443: case 8080: case 8443: case 8888: pWeb = true; break;
    }
  }
  if (p62078) return "iPhone/iPad";
  if (p3389 || p445 || p139) return "PC/Windows";
  if (p554) return "Camera IP";
  if (p1883) return "IoT/MQTT";
  if (p5900) return "VNC";
  if (p22) return "Linux/SSH";
  if (pWeb) return "Web/Roteador";
  return "?";
}

void nsEntrar() {
  nsDisp.clear();
  nsAbertas.clear();
  nsSel = nsTopo = 0;
  prefs.begin("cfg", true);
  String ss = prefs.getString("ssid", "");
  String pw = prefs.getString("pass", "");
  prefs.end();
  if (!ss.length()) { nsEstado = NS_SEMWIFI; return; }

  nsEstado = NS_CONECTANDO;
  cv.fillSprite(TFT_BLACK);
  cv.setFont(&fonts::Font2);
  cv.setTextColor(TFT_YELLOW);
  cv.setTextDatum(middle_center);
  cv.drawString("Conectando ao WiFi...", 120, 66);
  cv.setTextDatum(top_left);
  flushTela();

  esp_wifi_set_promiscuous(false);
  WiFi.mode(WIFI_STA);
  WiFi.begin(ss.c_str(), pw.c_str());
  horaSync();   // sincroniza o relogio p/ os logs ganharem data/hora real
  nsConIni = millis();
}

void nsSair() {
  WiFi.disconnect(true);
  delay(40);
  WiFi.mode(WIFI_STA);
}

void nsRegistrar(ip4_addr_t *ipp, struct eth_addr *eth) {
  uint8_t mac[6];
  memcpy(mac, eth->addr, 6);
  bool zero = true;
  for (int i = 0; i < 6; i++) if (mac[i]) zero = false;
  if (zero) return;
  IPAddress ip(ip4_addr1(ipp), ip4_addr2(ipp), ip4_addr3(ipp), ip4_addr4(ipp));
  for (auto &d : nsDisp)
    if (memcmp(d.mac, mac, 6) == 0) { d.ip = ip; return; }
  if (nsDisp.size() >= 40) return;
  NsDisp d;
  memcpy(d.mac, mac, 6);
  d.ip = ip;
  nsDisp.push_back(d);
}

void nsSweep() {
  struct netif *nif = snStaNetif();
  if (!nif) return;
  if (nsPausado) {
    if (millis() >= nsProxCiclo) { nsPausado = false; nsSweepIdx = 1; nsEnviando = true; }
    return;
  }
  if (nsEnviando) {
    for (int k = 0; k < 8 && nsSweepIdx <= 254; k++, nsSweepIdx++) {
      if (nsSweepIdx == nsMeu) continue;
      ip4_addr_t t;
      IP4_ADDR(&t, nsB0, nsB1, nsB2, nsSweepIdx);
      etharp_request(nif, &t);
    }
    nsEnviando = false;
    nsEspAte = millis() + 250;
    return;
  }
  if (millis() < nsEspAte) return;
  for (int i = 0; i < 10; i++) {
    ip4_addr_t *ipp; struct netif *n; struct eth_addr *eth;
    if (etharp_get_entry(i, &ipp, &n, &eth)) nsRegistrar(ipp, eth);
  }
  if (nsSweepIdx > 254) { nsPausado = true; nsProxCiclo = millis() + 8000; }
  else nsEnviando = true;
}

static bool nsEhHttp(uint16_t p) { return p == 80 || p == 8080 || p == 8888; }

void nsPortaStep() {
  if (nsPorIdx >= NS_NPORTS) return;    // ja terminou a varredura
  uint16_t porta = NS_PORTS[nsPorIdx].porta;
  WiFiClient c;
  if (c.connect(nsAlvoIp, porta, 300)) {
    NsPortaAberta pa;
    pa.porta = porta;
    pa.svc = NS_PORTS[nsPorIdx].svc;
    c.setTimeout(250);                   // tenta pegar um banner leve
    if (nsEhHttp(porta)) c.print("HEAD / HTTP/1.0\r\n\r\n");
    String b = c.readStringUntil('\n');
    b.trim();
    if (b.length() > 40) b = b.substring(0, 40);
    pa.banner = b;
    nsAbertas.push_back(pa);
    M5Cardputer.Speaker.tone(2000, 40);
    c.stop();
  }
  nsPorIdx++;
}

void nsIniciarPortas() {
  if (nsDisp.empty()) return;
  nsAlvoIp = nsDisp[nsSel].ip;
  const uint8_t *mc = nsDisp[nsSel].mac;
  memcpy(nsAlvoMacB, mc, 6);
  char m[18];
  snprintf(m, sizeof(m), "%02X:%02X:%02X:%02X:%02X:%02X", mc[0], mc[1], mc[2], mc[3], mc[4], mc[5]);
  nsAlvoMac = m;
  nsAbertas.clear();
  nsPorIdx = 0;
  nsEstado = NS_PORTAS;
}

void nsEnter() {
  if (nsEstado == NS_LISTA) nsIniciarPortas();
  else if (nsEstado == NS_PORTAS) nsEstado = NS_LISTA;
  else if (nsEstado == NS_ERRO) nsEntrar();
}

void nsTeclado(char c) {
  if (nsEstado == NS_LISTA) {
    if (c == ',' || c == ';') { if (nsSel > 0) nsSel--; }
    else if (c == '/' || c == '.') { if (nsSel < (int)nsDisp.size() - 1) nsSel++; }
    else if (c == 'r' || c == 'R') {
      nsDisp.clear(); nsSel = nsTopo = 0;
      nsSweepIdx = 1; nsEnviando = true; nsPausado = false;
    }
  } else if (nsEstado == NS_PORTAS) {
    if (c == 'r' || c == 'R') { nsAbertas.clear(); nsPorIdx = 0; }
  } else if (nsEstado == NS_ERRO) {
    if (c == 'r' || c == 'R') nsEntrar();
  }
}

void nsLoop() {
  if (nsEstado == NS_CONECTANDO) {
    if (WiFi.status() == WL_CONNECTED) {
      IPAddress ip = WiFi.localIP();
      nsB0 = ip[0]; nsB1 = ip[1]; nsB2 = ip[2]; nsMeu = ip[3];
      nsDisp.clear();
      nsSweepIdx = 1; nsEnviando = true; nsPausado = false;
      nsEstado = NS_LISTA;
    } else if (millis() - nsConIni > 15000) {
      nsEstado = NS_ERRO;
    }
  } else if (nsEstado == NS_LISTA) {
    nsSweep();
  } else if (nsEstado == NS_PORTAS) {
    nsPortaStep();
  }
}

void nsDesenhar() {
  cv.fillSprite(TFT_BLACK);
  cv.fillRect(0, 0, 240, 16, 0x1082);
  cv.setTextColor(TFT_CYAN);
  cv.setTextDatum(top_left);
  cv.drawString("Scanner de Rede", 4, 0);
  desenharBateria();
  mostrarRot();
  cv.setTextDatum(top_left);

  if (nsEstado == NS_SEMWIFI) {
    cv.setTextColor(TFT_ORANGE);
    cv.drawString("Sem WiFi salvo.", 8, 44);
    cv.drawString("Conecte no Sentinela antes.", 8, 64);
    flushTela();
    return;
  }
  if (nsEstado == NS_CONECTANDO) {
    cv.setTextColor(TFT_YELLOW);
    cv.setTextDatum(middle_center);
    cv.drawString("Conectando...", 120, 66);
    cv.setTextDatum(top_left);
    flushTela();
    return;
  }
  if (nsEstado == NS_ERRO) {
    cv.setTextColor(TFT_RED);
    cv.drawString("Falha ao conectar.", 8, 44);
    cv.setTextColor(TFT_DARKGREY);
    cv.drawString("R = tentar de novo", 8, 64);
    flushTela();
    return;
  }

  if (nsEstado == NS_LISTA) {
    char cab[44];
    snprintf(cab, sizeof(cab), "Rede %d.%d.%d.x  %d apar", nsB0, nsB1, nsB2, (int)nsDisp.size());
    cv.setTextColor(TFT_GREEN);
    cv.drawString(cab, 4, 18);
    if (!nsPausado) {
      cv.setTextColor(TFT_YELLOW);
      cv.setTextDatum(top_right);
      cv.drawString("varrendo...", 236, 18);
      cv.setTextDatum(top_left);
    }

    const int y0 = 34, lh = 15, maxl = 5;
    if (nsDisp.empty()) {
      cv.setTextColor(TFT_DARKGREY);
      cv.drawString("procurando aparelhos...", 8, y0 + 4);
    }
    if (nsSel < nsTopo) nsTopo = nsSel;
    if (nsSel >= nsTopo + maxl) nsTopo = nsSel - maxl + 1;
    for (int k = 0; k < maxl; k++) {
      int idx = nsTopo + k;
      if (idx >= (int)nsDisp.size()) break;
      const NsDisp &d = nsDisp[idx];
      int y = y0 + k * lh;
      bool sel = (idx == nsSel);
      if (sel) cv.fillRect(0, y - 1, 240, lh, 0x2104);
      cv.setTextColor(sel ? TFT_WHITE : TFT_LIGHTGREY);
      char ln[54];
      snprintf(ln, sizeof(ln), "%d.%d.%d.%d  %s",
               d.ip[0], d.ip[1], d.ip[2], d.ip[3], nsVendor(d.mac).c_str());
      cv.drawString(cortar(String(ln), 234), 4, y);
    }
    cv.setTextColor(TFT_DARKGREY);
    cv.setTextDatum(bottom_center);
    cv.drawString("ENTER=portas  R=re-scan  `=sair", 120, 133);
    cv.setTextDatum(top_left);
    flushTela();
    return;
  }

  // NS_PORTAS
  char cab[40];
  snprintf(cab, sizeof(cab), "Alvo %d.%d.%d.%d", nsAlvoIp[0], nsAlvoIp[1], nsAlvoIp[2], nsAlvoIp[3]);
  cv.setTextColor(TFT_GREEN);
  cv.drawString(cab, 4, 18);
  cv.setTextDatum(top_right);
  char pr[20];
  if (nsPorIdx < NS_NPORTS) { cv.setTextColor(TFT_YELLOW); snprintf(pr, sizeof(pr), "%d/%d", nsPorIdx, NS_NPORTS); }
  else { cv.setTextColor(TFT_DARKGREY); snprintf(pr, sizeof(pr), "fim (%d)", (int)nsAbertas.size()); }
  cv.drawString(pr, 236, 18);
  cv.setTextDatum(top_left);

  // fingerprint: fabricante (OUI) + tipo provavel (pelas portas)
  cv.setTextColor(TFT_CYAN);
  String fp = nsVendor(nsAlvoMacB) + "  |  " + nsTipo();
  cv.drawString(cortar(fp, 234), 4, 32);

  const int y0 = 47, lh = 15, maxl = 4;
  if (nsAbertas.empty()) {
    cv.setTextColor(TFT_DARKGREY);
    cv.drawString(nsPorIdx < NS_NPORTS ? "escaneando portas..." : "nenhuma porta aberta", 8, y0 + 4);
  }
  int total = nsAbertas.size();
  int ini = total > maxl ? total - maxl : 0;
  for (int k = 0; k < maxl; k++) {
    int idx = ini + k;
    if (idx >= total) break;
    const NsPortaAberta &p = nsAbertas[idx];
    int y = y0 + k * lh;
    cv.setTextColor(TFT_GREENYELLOW);
    char ln[64];
    if (p.banner.length())
      snprintf(ln, sizeof(ln), "%u %s  %s", p.porta, p.svc.c_str(), p.banner.c_str());
    else
      snprintf(ln, sizeof(ln), "%u %s", p.porta, p.svc.c_str());
    cv.drawString(cortar(String(ln), 234), 4, y);
  }
  cv.setTextColor(TFT_DARKGREY);
  cv.setTextDatum(bottom_center);
  cv.drawString("`=volta  R=repetir", 120, 133);
  cv.setTextDatum(top_left);
  flushTela();
}

// =====================================================================
//  DNS RESOLVER (ativo) - dominio->IP (hostByName) e IP->nome (PTR)
//  Usa o WiFi salvo no Sentinela.
// =====================================================================
enum DnEstado { DN_CONECTANDO, DN_PRONTO, DN_SEMWIFI, DN_ERRO };
static DnEstado dnEstado = DN_CONECTANDO;
struct DnLinha { String q; String r; bool ok; };
static std::vector<DnLinha> dnHist;
static String dnInput = "";
static uint32_t dnConIni = 0;

void dnEntrar() {
  dnHist.clear();
  dnInput = "";
  prefs.begin("cfg", true);
  String ss = prefs.getString("ssid", "");
  String pw = prefs.getString("pass", "");
  prefs.end();
  if (!ss.length()) { dnEstado = DN_SEMWIFI; return; }
  dnEstado = DN_CONECTANDO;
  cv.fillSprite(TFT_BLACK);
  cv.setFont(&fonts::Font2);
  cv.setTextColor(TFT_YELLOW);
  cv.setTextDatum(middle_center);
  cv.drawString("Conectando ao WiFi...", 120, 66);
  cv.setTextDatum(top_left);
  flushTela();
  esp_wifi_set_promiscuous(false);
  WiFi.mode(WIFI_STA);
  WiFi.begin(ss.c_str(), pw.c_str());
  horaSync();   // sincroniza o relogio p/ os logs ganharem data/hora real
  dnConIni = millis();
}

void dnSair() {
  WiFi.disconnect(true);
  delay(40);
  WiFi.mode(WIFI_STA);
}

static bool dnEhIp(const String &s) {
  int pontos = 0;
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '.') pontos++;
    else if (c < '0' || c > '9') return false;
  }
  return pontos == 3;
}

// consulta PTR (reverso) via UDP ao servidor DNS
String dnReverso(IPAddress ip) {
  WiFiUDP udp;
  IPAddress dns = WiFi.dnsIP();
  if (dns == IPAddress(0, 0, 0, 0)) dns = IPAddress(8, 8, 8, 8);
  if (!udp.begin(0)) return "";
  uint8_t pkt[300];
  int p = 0;
  uint16_t id = millis() & 0xFFFF;
  pkt[p++] = id >> 8; pkt[p++] = id & 0xFF;
  pkt[p++] = 0x01; pkt[p++] = 0x00;    // flags: recursao desejada
  pkt[p++] = 0; pkt[p++] = 1;          // QDCOUNT=1
  pkt[p++] = 0; pkt[p++] = 0;
  pkt[p++] = 0; pkt[p++] = 0;
  pkt[p++] = 0; pkt[p++] = 0;
  char nome[64];
  snprintf(nome, sizeof(nome), "%u.%u.%u.%u.in-addr.arpa", ip[3], ip[2], ip[1], ip[0]);
  int ini = 0;
  for (int i = 0;; i++) {
    if (nome[i] == '.' || nome[i] == 0) {
      int len = i - ini;
      pkt[p++] = len;
      for (int j = ini; j < i; j++) pkt[p++] = nome[j];
      ini = i + 1;
      if (nome[i] == 0) break;
    }
  }
  pkt[p++] = 0;                        // raiz
  pkt[p++] = 0; pkt[p++] = 12;         // QTYPE=PTR
  pkt[p++] = 0; pkt[p++] = 1;          // QCLASS=IN
  udp.beginPacket(dns, 53);
  udp.write(pkt, p);
  udp.endPacket();

  uint32_t t0 = millis();
  while (millis() - t0 < 1800) {
    int sz = udp.parsePacket();
    if (sz > 0) {
      uint8_t buf[300];
      int n = udp.read(buf, sizeof(buf));
      udp.stop();
      if (n < 12) return "";
      int off = 12;
      while (off < n && buf[off] != 0) {         // pula a pergunta (qname)
        if ((buf[off] & 0xC0) == 0xC0) { off += 2; goto depoisq; }
        off += buf[off] + 1;
      }
      off++;                                     // byte 0 do fim do qname
    depoisq:
      off += 4;                                  // qtype + qclass
      if (off + 2 > n) return "";
      if ((buf[off] & 0xC0) == 0xC0) off += 2;   // nome do answer (ponteiro)
      else { while (off < n && buf[off] != 0) off += buf[off] + 1; off++; }
      if (off + 10 > n) return "";
      uint16_t type = (buf[off] << 8) | buf[off + 1];
      off += 8;                                  // type(2)+class(2)+ttl(4)
      off += 2;                                  // rdlength
      if (type != 12) return "";
      String out;
      int o = off, guard = 0;
      while (o < n && buf[o] != 0 && guard++ < 40) {
        if ((buf[o] & 0xC0) == 0xC0) { o = ((buf[o] & 0x3F) << 8) | buf[o + 1]; continue; }
        int len = buf[o++];
        for (int k = 0; k < len && o < n; k++) out += (char)buf[o++];
        if (o < n && buf[o] != 0) out += ".";
      }
      return out;
    }
    delay(10);
  }
  udp.stop();
  return "";
}

void dnResolver() {
  String s = dnInput;
  s.trim();
  if (!s.length() || dnEstado != DN_PRONTO) return;
  DnLinha l;
  l.q = s;
  if (dnEhIp(s)) {
    IPAddress ip;
    ip.fromString(s);
    String nome = dnReverso(ip);
    l.ok = nome.length() > 0;
    l.r = l.ok ? nome : "sem PTR";
  } else {
    IPAddress ip;
    if (WiFi.hostByName(s.c_str(), ip)) { l.ok = true; l.r = ip.toString(); }
    else { l.ok = false; l.r = "nao resolvido"; }
  }
  dnHist.push_back(l);
  if (dnHist.size() > 30) dnHist.erase(dnHist.begin());
  M5Cardputer.Speaker.tone(l.ok ? 2000 : 900, 50);
  dnInput = "";
}

void dnChar(char c) { if (c >= 32 && c < 127 && dnInput.length() < 60) dnInput += c; }
void dnDel() { if (dnInput.length()) dnInput.remove(dnInput.length() - 1); }

void dnLoop() {
  if (dnEstado == DN_CONECTANDO) {
    if (WiFi.status() == WL_CONNECTED) dnEstado = DN_PRONTO;
    else if (millis() - dnConIni > 15000) dnEstado = DN_ERRO;
  }
}

void dnDesenhar() {
  cv.fillSprite(TFT_BLACK);
  cv.fillRect(0, 0, 240, 16, 0x1082);
  cv.setTextColor(TFT_CYAN);
  cv.setTextDatum(top_left);
  cv.drawString("DNS Resolver", 4, 0);
  uint16_t cst = TFT_RED;
  const char *st = "sem conexao";
  if (dnEstado == DN_PRONTO) { cst = TFT_GREEN; st = "online"; }
  else if (dnEstado == DN_CONECTANDO) { cst = TFT_YELLOW; st = "conectando..."; }
  else if (dnEstado == DN_SEMWIFI) { cst = TFT_RED; st = "sem WiFi salvo"; }
  cv.setTextColor(cst);
  cv.setTextDatum(top_right);
  cv.drawString(st, 196, 0);
  desenharBateria();
  mostrarRot();
  cv.setTextDatum(top_left);

  if (dnEstado == DN_SEMWIFI) {
    cv.setTextColor(TFT_ORANGE);
    cv.drawString("Conecte no Sentinela antes.", 8, 50);
    flushTela();
    return;
  }
  if (dnEstado == DN_ERRO) {
    cv.setTextColor(TFT_RED);
    cv.drawString("Falha ao conectar.", 8, 50);
    flushTela();
    return;
  }

  const int y0 = 20, lh = 15, maxl = 6;
  int total = dnHist.size();
  int ini = total > maxl ? total - maxl : 0;
  int y = y0;
  if (total == 0) {
    cv.setTextColor(TFT_DARKGREY);
    cv.drawString("Digite dominio ou IP + ENTER", 4, y0 + 2);
    cv.drawString("ex: google.com / 8.8.8.8", 4, y0 + 17);
  }
  for (int i = ini; i < total; i++) {
    const DnLinha &l = dnHist[i];
    cv.setTextColor(l.ok ? TFT_GREENYELLOW : TFT_RED);
    cv.drawString(cortar(l.q + " -> " + l.r, 234), 4, y);
    y += lh;
  }

  cv.drawRect(2, 112, 236, 21, TFT_DARKGREY);
  cv.setTextColor(TFT_WHITE);
  cv.setTextDatum(middle_left);
  String vis = dnInput;
  if ((millis() / 500) % 2) vis += "_";
  cv.drawString(cortar(vis, 228), 6, 122);
  cv.setTextDatum(top_left);
  flushTela();
}

// =====================================================================
//  TERMINAL - uma ferramenta com 3 abas (Shell / Serial / Telnet)
//  TAB troca de aba. Etapa 1: Shell completo; Serial/Telnet em breve.
// =====================================================================
enum { ABA_SHELL = 0, ABA_SERIAL = 1, ABA_TELNET = 2 };
static int termAba = ABA_SHELL;
static std::vector<String> termOut;
static String termIn = "";

// --- aba Serial (UART) ---
static bool serAtivo = false;
static uint32_t serBaud = 115200;
static std::vector<String> serOut;
static String serLinha = "";
static int serNL = 0;                         // 0=CRLF 1=LF 2=nenhum
static const int SER_TX_PIN = 1;              // Grove G1
static const int SER_RX_PIN = 2;              // Grove G2

// --- aba Telnet ---
static WiFiClient tnCli;
static bool tnConectado = false;
static std::vector<String> tnOut;
static String tnLinha = "";
static bool tnConectando = false;

void termPrint(const String &s) {
  termOut.push_back(s);
  if (termOut.size() > 120) termOut.erase(termOut.begin());
}

void serPush(const String &s) {
  serOut.push_back(s);
  if (serOut.size() > 120) serOut.erase(serOut.begin());
}

void serIniciar() {
  serOut.clear();
  serLinha = "";
  Serial1.begin(serBaud, SERIAL_8N1, SER_RX_PIN, SER_TX_PIN);
  serAtivo = true;
  serPush("[serial " + String(serBaud) + " 8N1  RX=G2 TX=G1]");
}

void serParar() {
  if (serAtivo) { Serial1.end(); serAtivo = false; }
}

void tnPush(const String &s) {
  tnOut.push_back(s);
  if (tnOut.size() > 120) tnOut.erase(tnOut.begin());
}

void tnDesconectar() {
  if (tnConectado || tnCli.connected()) { tnCli.stop(); }
  tnConectado = false;
}

// conecta: aceita "host" (porta 23) ou "host:porta"
void tnConectar(const String &alvo) {
  if (WiFi.status() != WL_CONNECTED) {
    prefs.begin("cfg", true);
    String ss = prefs.getString("ssid", "");
    String pw = prefs.getString("pass", "");
    prefs.end();
    if (!ss.length()) { tnPush("[sem WiFi salvo - use o Sentinela]"); return; }
    tnPush("[conectando ao WiFi " + ss + "...]");
    WiFi.mode(WIFI_STA);
    WiFi.begin(ss.c_str(), pw.c_str());
  horaSync();   // sincroniza o relogio p/ os logs ganharem data/hora real
    uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - t0 < 9000) delay(150);
    if (WiFi.status() != WL_CONNECTED) { tnPush("[falha no WiFi]"); return; }
  }
  String host = alvo;
  int porta = 23;
  int dp = alvo.indexOf(':');
  if (dp > 0) { host = alvo.substring(0, dp); porta = alvo.substring(dp + 1).toInt(); }
  host.trim();
  if (!host.length()) { tnPush("[uso: host  ou  host:porta]"); return; }
  tnPush("[conectando " + host + ":" + String(porta) + "...]");
  tnDesconectar();
  if (tnCli.connect(host.c_str(), porta, 6000)) {
    tnConectado = true;
    tnPush("[conectado]");
  } else {
    tnPush("[falhou]");
  }
}

void termExec(const String &linha) {
  String cmd = linha;
  cmd.trim();
  if (!cmd.length()) return;
  String c = cmd;
  c.toLowerCase();

  if (c == "help" || c == "?" || c == "ajuda") {
    termPrint("comandos:");
    termPrint(" help, clear, info, mac, ver");
    termPrint(" scan, conectar, ip, dns <host>");
    termPrint(" reboot");
  } else if (c == "clear" || c == "cls") {
    termOut.clear();
  } else if (c == "info" || c == "sysinfo") {
    termPrint("Chip: ESP32-S3");
    termPrint("Heap livre: " + String(ESP.getFreeHeap() / 1024) + " KB");
    termPrint("Uptime: " + String(millis() / 1000) + " s");
  } else if (c == "mac") {
    termPrint("MAC: " + WiFi.macAddress());
  } else if (c == "ver") {
    termPrint("Cardputer Tools - shell");
  } else if (c == "reboot") {
    termPrint("reiniciando...");
    delay(400);
    ESP.restart();
  } else if (c == "scan" || c == "redes") {
    termPrint("escaneando...");
    int n = WiFi.scanNetworks();
    if (n <= 0) termPrint("nenhuma rede");
    for (int i = 0; i < n && i < 10; i++)
      termPrint(WiFi.SSID(i) + "  " + String(WiFi.RSSI(i)) + "dBm ch" + String(WiFi.channel(i)));
    WiFi.scanDelete();
  } else if (c == "conectar" || c == "wifi") {
    prefs.begin("cfg", true);
    String ss = prefs.getString("ssid", "");
    String pw = prefs.getString("pass", "");
    prefs.end();
    if (!ss.length()) { termPrint("sem WiFi salvo (use o Sentinela)"); return; }
    termPrint("conectando a " + ss + "...");
    WiFi.mode(WIFI_STA);
    WiFi.begin(ss.c_str(), pw.c_str());
  horaSync();   // sincroniza o relogio p/ os logs ganharem data/hora real
    uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - t0 < 9000) delay(150);
    if (WiFi.status() == WL_CONNECTED) termPrint("conectado: " + WiFi.localIP().toString());
    else termPrint("falhou");
  } else if (c == "ip") {
    if (WiFi.status() == WL_CONNECTED) {
      termPrint("IP: " + WiFi.localIP().toString());
      termPrint("GW: " + WiFi.gatewayIP().toString());
    } else termPrint("sem conexao (use: conectar)");
  } else if (c.startsWith("dns ")) {
    if (WiFi.status() != WL_CONNECTED) { termPrint("conecte antes (conectar)"); return; }
    String host = cmd.substring(4);
    host.trim();
    IPAddress ip;
    if (WiFi.hostByName(host.c_str(), ip)) termPrint(host + " -> " + ip.toString());
    else termPrint("nao resolvido");
  } else {
    termPrint("comando? digite help");
  }
}

void termEntrar() {
  termAba = ABA_SHELL;
  termOut.clear();
  termIn = "";
  termPrint("Cardputer Shell");
  termPrint("digite 'help' para os comandos");
}

void termSair() {
  serParar();
  tnDesconectar();
  WiFi.disconnect(true);
  delay(40);
  WiFi.mode(WIFI_STA);
}

void termTab() {
  termAba = (termAba + 1) % 3;
  if (termAba == ABA_SERIAL) serIniciar();
  else if (serAtivo) serParar();
}
void termChar(char c) { if (c >= 32 && c < 127 && termIn.length() < 60) termIn += c; }
void termDel() { if (termIn.length()) termIn.remove(termIn.length() - 1); }
void termEnter() {
  if (termAba == ABA_SHELL) {
    termPrint("> " + termIn);
    termExec(termIn);
    termIn = "";
  } else if (termAba == ABA_SERIAL) {
    String l = termIn;
    termIn = "";
    if (l.startsWith("/")) {                 // comandos locais (nao vao pela serial)
      String lc = l;
      lc.toLowerCase();
      if (lc.startsWith("/baud ")) { serBaud = l.substring(6).toInt(); serParar(); serIniciar(); }
      else if (lc == "/clear") { serOut.clear(); }
      else if (lc.startsWith("/nl ")) {
        String m = lc.substring(4); m.trim();
        serNL = (m == "lf") ? 1 : (m == "none" || m == "nenhum") ? 2 : 0;
        serPush("[nl=" + m + "]");
      } else serPush("[cmds: /baud <n>  /clear  /nl crlf|lf|none]");
      return;
    }
    if (serAtivo) {
      Serial1.print(l);
      if (serNL == 0) Serial1.print("\r\n");
      else if (serNL == 1) Serial1.print("\n");
      serPush("> " + l);                     // eco local
    }
  } else if (termAba == ABA_TELNET) {
    String l = termIn;
    termIn = "";
    if (l.startsWith("/")) {
      String lc = l;
      lc.toLowerCase();
      if (lc == "/close" || lc == "/sair") { tnDesconectar(); tnPush("[desconectado]"); }
      else if (lc == "/clear") { tnOut.clear(); }
      else tnPush("[cmds: /close  /clear]");
      return;
    }
    if (!tnConectado) {
      tnConectar(l);                         // ainda nao conectado: a linha e o alvo
    } else {
      tnCli.print(l);
      tnCli.print("\r\n");
      tnPush("> " + l);
    }
  }
}

void termLoop() {
  if (termAba == ABA_SERIAL && serAtivo) {
    int guard = 0;
    while (Serial1.available() && guard++ < 256) {
      char ch = (char)Serial1.read();
      if (ch == '\n') { serPush(serLinha); serLinha = ""; }
      else if (ch != '\r') {
        if (ch >= 32 || ch == '\t') serLinha += ch;
        if (serLinha.length() > 200) { serPush(serLinha); serLinha = ""; }
      }
    }
  } else if (termAba == ABA_TELNET && tnConectado) {
    if (!tnCli.connected()) { tnConectado = false; tnPush("[conexao encerrada]"); return; }
    int guard = 0;
    while (tnCli.available() && guard++ < 512) {
      int b = tnCli.read();
      if (b < 0) break;
      unsigned char ch = (unsigned char)b;
      if (ch == 0xFF) {                        // IAC - negociacao Telnet
        int cmd = tnCli.read();
        if (cmd >= 251 && cmd <= 254) {        // WILL/WONT/DO/DONT + opcao
          int opt = tnCli.read();
          unsigned char resp[3] = {0xFF, 0, (unsigned char)opt};
          if (cmd == 251) resp[1] = 254;       // WILL -> DONT (recusa)
          else if (cmd == 253) resp[1] = 252;  // DO   -> WONT (recusa)
          if (resp[1] && opt >= 0) tnCli.write(resp, 3);
        }
        continue;                              // ignora os demais comandos
      }
      if (ch == '\n') { tnPush(tnLinha); tnLinha = ""; }
      else if (ch != '\r') {
        if (ch >= 32) tnLinha += (char)ch;
        if (tnLinha.length() > 200) { tnPush(tnLinha); tnLinha = ""; }
      }
    }
  }
}

void termDesenhar() {
  cv.fillSprite(TFT_BLACK);
  cv.setFont(&fonts::Font2);

  // barra de abas (largura cheia)
  const char *abas[3] = {"Shell", "Serial", "Telnet"};
  int tw = 80;
  for (int i = 0; i < 3; i++) {
    int x = i * tw;
    if (i == termAba) { cv.fillRect(x, 0, tw, 16, 0x05A0); cv.setTextColor(TFT_BLACK); }
    else { cv.fillRect(x, 0, tw, 16, 0x1082); cv.setTextColor(TFT_LIGHTGREY); }
    cv.drawRect(x, 0, tw, 16, 0x0320);
    cv.setTextDatum(middle_center);
    cv.drawString(abas[i], x + tw / 2, 8);
  }
  cv.setTextDatum(top_left);

  if (termAba == ABA_SHELL) {
    const int y0 = 20, lh = 15, maxl = 6;
    int total = termOut.size();
    int ini = total > maxl ? total - maxl : 0;
    int y = y0;
    for (int i = ini; i < total; i++) {
      cv.setTextColor(TFT_GREEN);
      cv.drawString(cortar(termOut[i], 236), 2, y);
      y += lh;
    }
    cv.drawRect(2, 112, 236, 20, 0x05A0);
    cv.setTextColor(TFT_WHITE);
    cv.setTextDatum(middle_left);
    String vis = "> " + termIn;
    if ((millis() / 500) % 2) vis += "_";
    cv.drawString(cortar(vis, 228), 6, 122);
    cv.setTextDatum(top_left);
  } else if (termAba == ABA_SERIAL) {
    cv.setTextColor(TFT_CYAN);
    cv.drawString(String(serBaud) + " 8N1  RX=G2 TX=G1", 2, 18);
    const int y0 = 33, lh = 14, maxl = 6;
    int total = serOut.size();
    int ini = total > maxl ? total - maxl : 0;
    int y = y0;
    for (int i = ini; i < total; i++) {
      cv.setTextColor(TFT_GREEN);
      cv.drawString(cortar(serOut[i], 236), 2, y);
      y += lh;
    }
    if (serLinha.length() && y < 108) {
      cv.setTextColor(0x5FE0);
      cv.drawString(cortar(serLinha, 236), 2, y);
    }
    cv.drawRect(2, 112, 236, 20, 0x05A0);
    cv.setTextColor(TFT_WHITE);
    cv.setTextDatum(middle_left);
    String vis = "> " + termIn;
    if ((millis() / 500) % 2) vis += "_";
    cv.drawString(cortar(vis, 228), 6, 122);
    cv.setTextDatum(top_left);
  } else {   // ABA_TELNET
    cv.setTextColor(tnConectado ? TFT_GREEN : TFT_YELLOW);
    cv.drawString(tnConectado ? "[conectado]  /close p/ sair" : "host ou host:porta + ENTER", 2, 18);
    const int y0 = 33, lh = 14, maxl = 6;
    int total = tnOut.size();
    int ini = total > maxl ? total - maxl : 0;
    int y = y0;
    for (int i = ini; i < total; i++) {
      cv.setTextColor(TFT_GREEN);
      cv.drawString(cortar(tnOut[i], 236), 2, y);
      y += lh;
    }
    if (tnLinha.length() && y < 108) {
      cv.setTextColor(0x5FE0);
      cv.drawString(cortar(tnLinha, 236), 2, y);
    }
    cv.drawRect(2, 112, 236, 20, 0x05A0);
    cv.setTextColor(TFT_WHITE);
    cv.setTextDatum(middle_left);
    String vis = "> " + termIn;
    if ((millis() / 500) % 2) vis += "_";
    cv.drawString(cortar(vis, 228), 6, 122);
    cv.setTextDatum(top_left);
  }

  cv.setTextColor(TFT_DARKGREY);
  cv.setTextDatum(bottom_center);
  cv.drawString("TAB=aba   `=sair", 120, 133);
  cv.setTextDatum(top_left);
  flushTela();
}

// =====================================================================
//  QR CODE - gera QR na tela a partir de texto/URL/WiFi
// =====================================================================
static bool qrPronto = false;
static String qrInput = "";
static String qrLabel = "";
static QRCode qrcode;
static uint8_t qrbuf[512];   // suficiente ate a versao 11 (precisa de 466 bytes)

void qrGerar(const String &texto, const String &rotulo) {
  for (uint8_t v = 2; v <= 11; v++) {
    if (qrcode_initText(&qrcode, qrbuf, v, ECC_LOW, texto.c_str()) == 0) {
      qrPronto = true;
      qrLabel = rotulo;
      return;
    }
  }
  qrPronto = false;
  qrLabel = "texto grande demais";
}

void qrEntrar() { qrInput = ""; qrLabel = ""; qrPronto = false; }
void qrSair() {}
void qrLoop() {}

void qrChar(char c) { if (c >= 32 && c < 127 && qrInput.length() < 120) { qrInput += c; qrPronto = false; } }
void qrDel() { if (qrInput.length()) { qrInput.remove(qrInput.length() - 1); qrPronto = false; } }

void qrEnter() {
  String t = qrInput;
  t.trim();
  if (t == "/wifi") {
    prefs.begin("cfg", true);
    String ss = prefs.getString("ssid", "");
    String pw = prefs.getString("pass", "");
    prefs.end();
    if (!ss.length()) { qrLabel = "sem WiFi salvo (use o Sentinela)"; qrPronto = false; return; }
    qrGerar("WIFI:T:WPA;S:" + ss + ";P:" + pw + ";;", "WiFi: " + ss);
  } else if (t == "/repo") {
    qrGerar("https://github.com/Pu2rmm/cardputer_tools", "github: cardputer_tools");
  } else if (t.length()) {
    qrGerar(t, t);
  }
}

void qrDesenhar() {
  cv.fillSprite(TFT_BLACK);
  cv.fillRect(0, 0, 240, 16, 0x1082);
  cv.setFont(&fonts::Font2);
  cv.setTextColor(TFT_CYAN);
  cv.setTextDatum(top_left);
  cv.drawString("QR Code", 4, 0);
  desenharBateria();
  mostrarRot();
  cv.setTextDatum(top_left);

  if (qrPronto) {
    int sz = qrcode.size;
    int esc = 108 / (sz + 4);
    if (esc < 1) esc = 1;
    int quiet = 2 * esc;
    int total = sz * esc + 2 * quiet;
    int ox = (240 - total) / 2;
    int oy = 18 + (116 - total) / 2;
    if (oy < 18) oy = 18;
    cv.fillRect(ox, oy, total, total, TFT_WHITE);
    for (int y = 0; y < sz; y++)
      for (int x = 0; x < sz; x++)
        if (qrcode_getModule(&qrcode, x, y))
          cv.fillRect(ox + quiet + x * esc, oy + quiet + y * esc, esc, esc, TFT_BLACK);
    cv.setTextColor(TFT_LIGHTGREY);
    cv.setTextDatum(bottom_center);
    cv.drawString(cortar(qrLabel, 236), 120, 133);
    cv.setTextDatum(top_left);
  } else {
    cv.setTextColor(TFT_DARKGREY);
    cv.drawString("Digite texto/URL + ENTER", 4, 24);
    cv.setTextColor(TFT_LIGHTGREY);
    cv.drawString("Atalhos:", 4, 46);
    cv.setTextColor(TFT_GREEN);
    cv.drawString("/wifi  -> QR da sua rede", 10, 62);
    cv.drawString("/repo  -> QR do GitHub", 10, 78);
    if (qrLabel.length()) { cv.setTextColor(TFT_RED); cv.drawString(cortar(qrLabel, 232), 4, 96); }
    cv.drawRect(2, 112, 236, 20, 0x8420);
    cv.setTextColor(TFT_WHITE);
    cv.setTextDatum(middle_left);
    String vis = qrInput;
    if ((millis() / 500) % 2) vis += "_";
    cv.drawString(cortar(vis, 228), 6, 122);
    cv.setTextDatum(top_left);
  }
  flushTela();
}

// =====================================================================
//  ASSISTENTE IA - pergunta pro modelo na nuvem (Groq) via HTTPS
//  Assistente de seguranca de rede defensiva. Usa o WiFi do Sentinela.
// =====================================================================
enum IaEstado { IA_CONECTANDO, IA_PRONTO, IA_PENSANDO, IA_SEMWIFI, IA_ERRO, IA_SEMCHAVE };
static IaEstado iaEstado = IA_CONECTANDO;
static std::vector<String> iaOut;
static String iaInput = "";
static uint32_t iaConIni = 0;

void iaPush(const String &s) {
  iaOut.push_back(s);
  if (iaOut.size() > 120) iaOut.erase(iaOut.begin());
}

void iaPushWrap(String txt, int maxc) {
  txt.replace("\n", " ");
  txt.trim();
  while (txt.length()) {
    if ((int)txt.length() <= maxc) { iaPush(txt); break; }
    int sp = txt.lastIndexOf(' ', maxc);
    if (sp <= 0) sp = maxc;
    iaPush(txt.substring(0, sp));
    txt = txt.substring(sp + 1);
  }
}

// converte UTF-8 acentuado em ASCII simples (a fonte da tela nao tem acento)
String semAcento(const String &in) {
  String out;
  out.reserve(in.length());
  for (int i = 0; i < (int)in.length(); i++) {
    uint8_t c = (uint8_t)in[i];
    if (c < 0x80) { out += (char)c; continue; }
    if (c == 0xC3 && i + 1 < (int)in.length()) {
      uint8_t d = (uint8_t)in[++i];
      char r = '?';
      switch (d) {
        case 0xA1: case 0xA0: case 0xA2: case 0xA3: case 0xA4: r = 'a'; break;
        case 0x81: case 0x80: case 0x82: case 0x83: case 0x84: r = 'A'; break;
        case 0xA9: case 0xA8: case 0xAA: case 0xAB: r = 'e'; break;
        case 0x89: case 0x88: case 0x8A: case 0x8B: r = 'E'; break;
        case 0xAD: case 0xAC: case 0xAE: case 0xAF: r = 'i'; break;
        case 0x8D: case 0x8C: case 0x8E: case 0x8F: r = 'I'; break;
        case 0xB3: case 0xB2: case 0xB4: case 0xB5: case 0xB6: r = 'o'; break;
        case 0x93: case 0x92: case 0x94: case 0x95: case 0x96: r = 'O'; break;
        case 0xBA: case 0xB9: case 0xBB: case 0xBC: r = 'u'; break;
        case 0x9A: case 0x99: case 0x9B: case 0x9C: r = 'U'; break;
        case 0xA7: r = 'c'; break;
        case 0x87: r = 'C'; break;
        case 0xB1: r = 'n'; break;
        case 0x91: r = 'N'; break;
        default:   r = '?'; break;
      }
      out += r;
      continue;
    }
    if (c == 0xC2 && i + 1 < (int)in.length()) { i++; continue; }  // º ª © etc -> descarta
    if (c == 0xE2 && i + 2 < (int)in.length()) {                   // pontuacao "inteligente" (3 bytes)
      uint8_t d = (uint8_t)in[i + 1], e = (uint8_t)in[i + 2];
      i += 2;
      if (d == 0x80) {
        if (e == 0x93 || e == 0x94) out += '-';
        else if (e == 0x9C || e == 0x9D) out += '"';
        else if (e == 0x98 || e == 0x99) out += '\'';
        else if (e == 0xA6) out += "...";
        else out += ' ';
      } else out += ' ';
      continue;
    }
    // qualquer outro byte alto: ignora
  }
  return out;
}

void iaEntrar() {
  iaOut.clear();
  iaInput = "";
  if (String(GROQ_KEY) == "COLE_AQUI_SUA_CHAVE_GROQ" || strlen(GROQ_KEY) < 10) {
    iaEstado = IA_SEMCHAVE;
    return;
  }
  prefs.begin("cfg", true);
  String ss = prefs.getString("ssid", "");
  String pw = prefs.getString("pass", "");
  prefs.end();
  if (!ss.length()) { iaEstado = IA_SEMWIFI; return; }
  iaEstado = IA_CONECTANDO;
  cv.fillSprite(TFT_BLACK);
  cv.setFont(&fonts::Font2);
  cv.setTextColor(TFT_YELLOW);
  cv.setTextDatum(middle_center);
  cv.drawString("Conectando ao WiFi...", 120, 66);
  cv.setTextDatum(top_left);
  flushTela();
  esp_wifi_set_promiscuous(false);
  WiFi.mode(WIFI_STA);
  WiFi.begin(ss.c_str(), pw.c_str());
  horaSync();   // sincroniza o relogio p/ os logs ganharem data/hora real
  iaConIni = millis();
}

void iaSair() {
  WiFi.disconnect(true);
  delay(40);
  WiFi.mode(WIFI_STA);
}

void iaChar(char c) { if (c >= 32 && c < 127 && iaInput.length() < 100) iaInput += c; }
void iaDel() { if (iaInput.length()) iaInput.remove(iaInput.length() - 1); }

void iaDesenharBase();   // fwd

void iaPerguntar() {
  if (iaEstado != IA_PRONTO) return;
  String q = iaInput;
  q.trim();
  if (!q.length()) return;
  iaInput = "";
  iaPush("Voce: " + q);
  iaEstado = IA_PENSANDO;
  iaDesenharBase();      // mostra "pensando..." antes da chamada (que trava)

  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient https;
  https.setTimeout(20000);
  if (!https.begin(client, "https://api.groq.com/openai/v1/chat/completions")) {
    iaPush("[erro de conexao]");
    iaEstado = IA_PRONTO;
    return;
  }
  https.addHeader("Content-Type", "application/json");
  https.addHeader("Authorization", String("Bearer ") + GROQ_KEY);

  DynamicJsonDocument reqDoc(1024);
  reqDoc["model"] = GROQ_MODEL;
  reqDoc["temperature"] = 0.4;
  reqDoc["max_tokens"] = 280;
  JsonArray msgs = reqDoc.createNestedArray("messages");
  JsonObject sys = msgs.createNestedObject();
  sys["role"] = "system";
  sys["content"] = "Voce e um assistente de seguranca de redes defensiva embarcado num Cardputer. "
                   "Responda sempre em portugues do Brasil, curto e direto, no maximo 6 linhas. "
                   "Foco em defesa, analise e explicacao; nunca ensine a atacar.";
  JsonObject usr = msgs.createNestedObject();
  usr["role"] = "user";
  usr["content"] = q;
  String body;
  serializeJson(reqDoc, body);

  int code = https.POST(body);
  if (code == 200) {
    String resp = https.getString();
    DynamicJsonDocument rd(8192);
    DeserializationError e = deserializeJson(rd, resp);
    if (!e) {
      const char *ans = rd["choices"][0]["message"]["content"];
      if (ans && strlen(ans)) { iaPush("IA:"); iaPushWrap(semAcento(String(ans)), 38); }
      else iaPush("[resposta vazia]");
    } else {
      iaPush("[erro ao ler resposta]");
    }
  } else if (code == 401) {
    iaPush("[chave invalida (401)]");
  } else {
    iaPush("[HTTP " + String(code) + "]");
  }
  https.end();
  iaEstado = IA_PRONTO;
}

void iaLoop() {
  if (iaEstado == IA_CONECTANDO) {
    if (WiFi.status() == WL_CONNECTED) {
      iaEstado = IA_PRONTO;
      iaPush("Assistente de seguranca pronto.");
      iaPush("Pergunte algo + ENTER.");
    } else if (millis() - iaConIni > 15000) {
      iaEstado = IA_ERRO;
    }
  }
}

void iaDesenharBase() {
  cv.fillSprite(TFT_BLACK);
  cv.fillRect(0, 0, 240, 16, 0x1082);
  cv.setFont(&fonts::Font2);
  cv.setTextColor(0xF81F);
  cv.setTextDatum(top_left);
  cv.drawString("Assistente IA", 4, 0);
  uint16_t cst = TFT_RED;
  const char *st = "sem conexao";
  if (iaEstado == IA_PRONTO) { cst = TFT_GREEN; st = "online"; }
  else if (iaEstado == IA_PENSANDO) { cst = TFT_YELLOW; st = "pensando..."; }
  else if (iaEstado == IA_CONECTANDO) { cst = TFT_YELLOW; st = "conectando"; }
  else if (iaEstado == IA_SEMWIFI) { cst = TFT_RED; st = "sem WiFi"; }
  else if (iaEstado == IA_SEMCHAVE) { cst = TFT_RED; st = "sem chave"; }
  cv.setTextColor(cst);
  cv.setTextDatum(top_right);
  cv.drawString(st, 196, 0);
  desenharBateria();
  mostrarRot();
  cv.setTextDatum(top_left);

  if (iaEstado == IA_SEMCHAVE) {
    cv.setTextColor(TFT_ORANGE);
    cv.drawString("Edite o secrets.h e cole", 8, 44);
    cv.drawString("a chave do Groq.", 8, 62);
    flushTela();
    return;
  }
  if (iaEstado == IA_SEMWIFI) {
    cv.setTextColor(TFT_ORANGE);
    cv.drawString("Conecte no Sentinela antes.", 8, 50);
    flushTela();
    return;
  }
  if (iaEstado == IA_ERRO) {
    cv.setTextColor(TFT_RED);
    cv.drawString("Falha ao conectar.", 8, 50);
    flushTela();
    return;
  }

  const int y0 = 20, lh = 15, maxl = 6;
  int total = iaOut.size();
  int ini = total > maxl ? total - maxl : 0;
  int y = y0;
  for (int i = ini; i < total; i++) {
    const String &l = iaOut[i];
    if (l.startsWith("Voce:")) cv.setTextColor(TFT_GREENYELLOW);
    else if (l.startsWith("IA:") || l.startsWith("[")) cv.setTextColor(0xFD3F);
    else cv.setTextColor(TFT_WHITE);
    cv.drawString(cortar(l, 236), 4, y);
    y += lh;
  }

  cv.drawRect(2, 112, 236, 20, 0x780F);
  cv.setTextColor(TFT_WHITE);
  cv.setTextDatum(middle_left);
  String vis = "> " + iaInput;
  if ((millis() / 500) % 2) vis += "_";
  cv.drawString(cortar(vis, 228), 6, 122);
  cv.setTextDatum(top_left);
  flushTela();
}

void iaDesenhar() { iaDesenharBase(); }

// =====================================================================
//  LOGS - visualizador do historico de eventos (salvo na NVM)
// =====================================================================
static int  logsScroll = 0;
static bool logsConfirmar = false;

static std::vector<String> logsLinhas() {
  std::vector<String> v;
  int start = 0;
  for (int i = 0; i <= (int)logData.length(); i++) {
    if (i == (int)logData.length() || logData[i] == '\n') {
      if (i > start) v.push_back(logData.substring(start, i));
      start = i + 1;
    }
  }
  return v;
}

void logsEntrar() {
  if (!logCarregado) logCarregar();
  logsConfirmar = false;
  int n = logQtd();
  logsScroll = n > 6 ? n - 6 : 0;    // comeca mostrando os eventos mais recentes
}

void logsDel() {                     // DEL = limpar tudo (confirma em 2 toques)
  if (!logsConfirmar) { logsConfirmar = true; return; }
  logLimpar();
  logsConfirmar = false;
  logsScroll = 0;
}

void logsTeclado(char c) {
  logsConfirmar = false;             // qualquer outra tecla cancela a limpeza
  int n = logQtd();
  int maxTop = n > 6 ? n - 6 : 0;
  if (c == ';') { if (logsScroll > 0) logsScroll--; }           // sobe (mais antigo)
  else if (c == '.') { if (logsScroll < maxTop) logsScroll++; } // desce (mais novo)
}

void logsDesenhar() {
  cv.fillSprite(TFT_BLACK);
  cv.fillRect(0, 0, 240, 16, 0x1082);
  cv.setFont(&fonts::Font2);
  cv.setTextColor(0x057F);
  cv.setTextDatum(top_left);
  cv.drawString("Logs", 4, 0);
  int n = logQtd();
  cv.setTextColor(TFT_LIGHTGREY);
  cv.setTextDatum(top_right);
  cv.drawString(String(n) + " evt", 196, 0);
  desenharBateria();
  mostrarRot();
  cv.setTextDatum(top_left);

  if (logsConfirmar) {
    cv.fillRect(0, 17, 240, 14, 0x8000);
    cv.setTextColor(TFT_WHITE);
    cv.drawString("DEL de novo p/ apagar tudo", 6, 17);
  }

  if (n == 0) {
    cv.setTextColor(TFT_DARKGREY);
    cv.drawString("Nenhum evento ainda.", 8, 52);
    cv.setTextColor(TFT_LIGHTGREY);
    cv.drawString("As defesas anotam aqui.", 8, 70);
    flushTela();
    return;
  }

  std::vector<String> ls = logsLinhas();
  if (logsScroll > (int)ls.size() - 1) logsScroll = ls.size() - 1;
  if (logsScroll < 0) logsScroll = 0;
  int y = logsConfirmar ? 33 : 20;
  const int lh = 16;
  int maxl = logsConfirmar ? 5 : 6;
  for (int i = logsScroll; i < (int)ls.size() && i < logsScroll + maxl; i++) {
    String l = ls[i];                              // formato: seq|tempo|tipo|msg
    int p1 = l.indexOf('|');
    int p2 = l.indexOf('|', p1 + 1);
    int p3 = l.indexOf('|', p2 + 1);
    String tempo = (p1 >= 0 && p2 > p1) ? l.substring(p1 + 1, p2) : "";
    String tipo  = (p2 >= 0 && p3 > p2) ? l.substring(p2 + 1, p3) : "";
    String msg   = (p3 >= 0) ? l.substring(p3 + 1) : l;
    uint16_t ct = TFT_WHITE;
    if (tipo == "DEAUTH") ct = 0x3DFF;
    else if (tipo == "EVILTWIN") ct = TFT_ORANGE;
    else if (tipo == "REDE") ct = 0x05BF;
    cv.setTextColor(TFT_DARKGREY);
    cv.drawString(cortar(tempo, 80), 4, y);
    cv.setTextColor(ct);
    cv.drawString(cortar(msg, 150), 88, y);
    y += lh;
  }
  cv.setTextColor(TFT_DARKGREY);
  cv.setTextDatum(bottom_right);
  cv.drawString(";/. rola  DEL limpa", 236, 133);
  cv.setTextDatum(top_left);
  flushTela();
}

// =====================================================================
//  DESLIGAR - power off real (se o hardware cortar a energia) ou sono profundo
// =====================================================================
void desligarAgora() {
  cv.fillSprite(TFT_BLACK);
  cv.setFont(&fonts::Font4);
  cv.setTextColor(TFT_RED);
  cv.setTextDatum(middle_center);
  cv.drawString("Ate logo! 73", 120, 58);
  cv.setFont(&fonts::Font2);
  cv.setTextColor(TFT_LIGHTGREY);
  cv.drawString("PU2RMM", 120, 90);
  cv.setTextDatum(top_left);
  flushTela();
  M5Cardputer.Speaker.tone(1400, 110); delay(130);
  M5Cardputer.Speaker.tone(900, 160);  delay(430);

  M5Cardputer.Display.setBrightness(0);
  M5Cardputer.Display.sleep();
#ifdef TELA_EXTERNA
  // mostra a tela BLUE TEAM na telona (em vez de deixar branca ao desligar)
  telaExt.setSwapBytes(true);
  telaExt.pushImage(0, 0, 320, 240, blueteamImg);
  telaExt.setSwapBytes(false);
  // segura RST (G3) e CS (G5) da tela externa em HIGH durante o sono: sem reset e
  // sem lixo no barramento, o ST7789 mantem a imagem acesa enquanto o aparelho dorme
  pinMode(3, OUTPUT); digitalWrite(3, HIGH);
  pinMode(5, OUTPUT); digitalWrite(5, HIGH);
  gpio_hold_en(GPIO_NUM_3);
  gpio_hold_en(GPIO_NUM_5);
  gpio_deep_sleep_hold_en();
#endif

  // sono profundo (consumo baixo). Com os pinos da tela segurados, a imagem BLUE TEAM
  // fica fixa na telona. Acorda apertando G0. Nao chamamos powerOff de proposito: ele
  // cortaria a energia da tela externa e apagaria a imagem.
  esp_sleep_enable_ext0_wakeup(GPIO_NUM_0, 0);
  esp_deep_sleep_start();
}

static int offSel = 0;   // 0 = Desligar, 1 = Reiniciar

// reinicia bootando a particao do M5Launcher (app0/test) -> cai na tela de selecao,
// sem precisar de cabo (resolve o ESC-no-boot que nao funciona no ADV)
void reiniciarSistema() {
  cv.fillSprite(TFT_BLACK);
  cv.setFont(&fonts::Font4);
  cv.setTextColor(TFT_CYAN);
  cv.setTextDatum(middle_center);
  cv.drawString("Reiniciando...", 120, 60);
  cv.setFont(&fonts::Font2);
  cv.setTextDatum(top_left);
  flushTela();
  M5Cardputer.Speaker.tone(1600, 100); delay(200);
  // reinicio por software. No Launcher, pra cair no menu de boot, use o
  // botao de power (desliga/liga) ou o reset: so o power-on devolve o controle
  // ao Launcher; um restart por software volta pro sistema atual.
  esp_restart();
}

void offDesenhar() {
  cv.fillSprite(TFT_BLACK);
  cv.setFont(&fonts::Font4);
  cv.setTextColor(TFT_RED);
  cv.setTextDatum(middle_center);
  cv.drawString("Saida", 120, 22);
  cv.setFont(&fonts::Font2);
  cv.setTextColor(offSel == 0 ? TFT_WHITE : TFT_DARKGREY);
  cv.drawString(offSel == 0 ? "> Desligar <" : "Desligar", 120, 56);
  cv.setTextColor(offSel == 1 ? TFT_CYAN : TFT_DARKGREY);
  cv.drawString(offSel == 1 ? "> Reiniciar <" : "Reiniciar", 120, 80);
  cv.setTextColor(TFT_DARKGREY);
  cv.drawString(";/. move   ENTER ok   ` sai", 120, 110);
  cv.setTextDatum(top_left);
  flushTela();
}

// =====================================================================
//  VIGIA DE ALVOS - watchlist de redes WiFi. Marque alvos na tela (ENTER)
//  e o aparelho bipa + registra no log quando um alvo aparece. Defesa pura:
//  so observa e avisa, nunca ataca nem interfere em nada.
// =====================================================================
struct VgRede {
  String ssid;
  String bssid;
  int32_t rssi;
  uint8_t canal;
  bool vigiado;
};
static std::vector<VgRede> vgRedes;
static std::vector<String> vgLista;       // alvos vigiados: "BSSID|SSID"
static std::vector<String> vgPresAntes;   // BSSIDs vigiados presentes no scan anterior
static bool vgCarregado = false;
static bool vgEscaneando = false;
static int vgSel = 0, vgTopo = 0;
static uint32_t vgUltScan = 0;
static const uint32_t VG_INTERVALO = 6000;

void vgCarregar() {
  vgLista.clear();
  prefs.begin("vigia", true);
  String d = prefs.getString("data", "");
  prefs.end();
  int s = 0;
  for (int i = 0; i <= (int)d.length(); i++) {
    if (i == (int)d.length() || d[i] == '\n') {
      if (i > s) vgLista.push_back(d.substring(s, i));
      s = i + 1;
    }
  }
  vgCarregado = true;
}

void vgSalvar() {
  String d = "";
  for (size_t i = 0; i < vgLista.size(); i++) { if (i) d += "\n"; d += vgLista[i]; }
  prefs.begin("vigia", false);
  prefs.putString("data", d);
  prefs.end();
}

int vgIdxBssid(const String &b) {
  for (size_t i = 0; i < vgLista.size(); i++)
    if (vgLista[i].startsWith(b + "|")) return (int)i;
  return -1;
}

void vgIniciarScan() {
  if (vgEscaneando) return;
  WiFi.scanDelete();
  WiFi.scanNetworks(true, true);
  vgEscaneando = true;
}

void vgColetar() {
  if (!vgEscaneando) return;
  int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING) return;
  vgEscaneando = false;
  vgUltScan = millis();
  if (n < 0) return;

  vgRedes.clear();
  for (int i = 0; i < n; i++) {
    VgRede r;
    r.ssid = WiFi.SSID(i);
    r.bssid = WiFi.BSSIDstr(i);
    r.rssi = WiFi.RSSI(i);
    r.canal = WiFi.channel(i);
    r.vigiado = (vgIdxBssid(r.bssid) >= 0);
    vgRedes.push_back(r);
  }
  WiFi.scanDelete();
  std::sort(vgRedes.begin(), vgRedes.end(), [](const VgRede &a, const VgRede &b) {
    if (a.vigiado != b.vigiado) return a.vigiado;   // vigiados no topo
    return a.rssi > b.rssi;
  });

  // alerta quando um alvo aparece (vigiado presente agora, ausente no scan anterior)
  std::vector<String> presAgora;
  for (auto &r : vgRedes) if (r.vigiado) {
    presAgora.push_back(r.bssid);
    bool estava = false;
    for (auto &b : vgPresAntes) if (b == r.bssid) { estava = true; break; }
    if (!estava) {
      M5Cardputer.Speaker.tone(2600, 130);
      logAdd("VIGIA", "alvo visto: " + (r.ssid.length() ? r.ssid : r.bssid));
    }
  }
  vgPresAntes = presAgora;

  if (vgSel >= (int)vgRedes.size()) vgSel = max(0, (int)vgRedes.size() - 1);
}

void vgEntrar() {
  if (!vgCarregado) vgCarregar();
  esp_wifi_set_promiscuous(false);
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  vgRedes.clear();
  vgPresAntes.clear();
  vgSel = vgTopo = 0;
  vgIniciarScan();
}

void vgSair() {
  WiFi.scanDelete();
  WiFi.disconnect(true);
  delay(20);
  WiFi.mode(WIFI_STA);
}

void vgLoop() {
  vgColetar();
  if (!vgEscaneando && millis() - vgUltScan > VG_INTERVALO) vgIniciarScan();
}

void vgToggle() {   // ENTER: marca/desmarca o alvo selecionado
  if (vgSel < 0 || vgSel >= (int)vgRedes.size()) return;
  VgRede &r = vgRedes[vgSel];
  int idx = vgIdxBssid(r.bssid);
  if (idx >= 0) vgLista.erase(vgLista.begin() + idx);
  else vgLista.push_back(r.bssid + "|" + r.ssid);
  vgSalvar();
  for (auto &x : vgRedes) x.vigiado = (vgIdxBssid(x.bssid) >= 0);
}

void vgTeclado(char c) {
  if (c == ';') { if (vgSel > 0) vgSel--; }
  else if (c == '.') { if (vgSel < (int)vgRedes.size() - 1) vgSel++; }
  else if (c == 'r' || c == 'R') vgIniciarScan();
}

void vgDesenhar() {
  cv.fillSprite(TFT_BLACK);
  cv.fillRect(0, 0, 240, 16, 0x1082);
  cv.setFont(&fonts::Font2);
  cv.setTextColor(0xFD20);
  cv.setTextDatum(top_left);
  cv.drawString("Vigia de Alvos", 4, 0);
  int npres = 0;
  for (auto &r : vgRedes) if (r.vigiado) npres++;
  cv.setTextColor(npres > 0 ? TFT_GREEN : TFT_LIGHTGREY);
  cv.setTextDatum(top_right);
  cv.drawString(String((int)vgLista.size()) + " alvos/" + String(npres) + " on", 196, 0);
  desenharBateria();
  mostrarRot();
  cv.setTextDatum(top_left);

  if (vgEscaneando && vgRedes.empty()) {
    cv.setTextColor(TFT_YELLOW);
    cv.drawString("Escaneando redes...", 8, 54);
    flushTela();
    return;
  }
  if (vgRedes.empty()) {
    cv.setTextColor(TFT_DARKGREY);
    cv.drawString("Nenhuma rede vista.", 8, 54);
    flushTela();
    return;
  }

  const int y0 = 20, lh = 15, maxl = 6;
  if (vgSel < vgTopo) vgTopo = vgSel;
  if (vgSel >= vgTopo + maxl) vgTopo = vgSel - maxl + 1;
  int y = y0;
  for (int i = vgTopo; i < (int)vgRedes.size() && i < vgTopo + maxl; i++) {
    VgRede &r = vgRedes[i];
    if (i == vgSel) cv.fillRect(0, y - 1, 240, lh, 0x18E3);
    cv.setTextColor(r.vigiado ? 0xFD20 : TFT_WHITE);
    cv.setTextDatum(top_left);
    String nome = r.ssid.length() ? r.ssid : "(oculta)";
    cv.drawString(cortar(String(r.vigiado ? "[V] " : "    ") + nome, 178), 4, y);
    cv.setTextColor(TFT_DARKGREY);
    cv.setTextDatum(top_right);
    cv.drawString(String(r.rssi) + "dBm", 236, y);
    cv.setTextDatum(top_left);
    y += lh;
  }
  cv.setTextColor(TFT_DARKGREY);
  cv.drawString(cortar("ENTER=vigia  ;/. move  R=rescan", 236), 4, 118);
  flushTela();
}

// =====================================================================
//  VERIFICADOR DE BLINDAGEM - escaneia e classifica a resistencia a deauth.
//  WPA3 = blindada (deauth nao funciona); WPA2 = vulneravel se sem PMF;
//  WEP/aberta = fraca. So analisa e recomenda, nunca ataca nada.
// =====================================================================
struct BlRede {
  String ssid;
  String bssid;
  int32_t rssi;
  uint8_t canal;
  wifi_auth_mode_t seg;
  bool minha;
};
static std::vector<BlRede> blRedes;
static bool blEscaneando = false;
static int blSel = 0, blTopo = 0;
static uint32_t blUltScan = 0;
static const uint32_t BL_INTERVALO = 8000;

int blNivel(wifi_auth_mode_t m) {   // 2=blindada  1=vulneravel  0=fraca/aberta
  switch (m) {
    case WIFI_AUTH_WPA3_PSK:
    case WIFI_AUTH_WPA2_WPA3_PSK:
      return 2;
    case WIFI_AUTH_WPA2_PSK:
    case WIFI_AUTH_WPA_WPA2_PSK:
    case WIFI_AUTH_WPA2_ENTERPRISE:
      return 1;
    default:
      return 0;
  }
}

void blIniciarScan() {
  if (blEscaneando) return;
  WiFi.scanDelete();
  WiFi.scanNetworks(true, true);
  blEscaneando = true;
}

void blColetar() {
  if (!blEscaneando) return;
  int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING) return;
  blEscaneando = false;
  blUltScan = millis();
  if (n < 0) return;
  prefs.begin("cfg", true);
  String minhaSsid = prefs.getString("ssid", "");
  prefs.end();
  blRedes.clear();
  for (int i = 0; i < n; i++) {
    BlRede r;
    r.ssid = WiFi.SSID(i);
    r.bssid = WiFi.BSSIDstr(i);
    r.rssi = WiFi.RSSI(i);
    r.canal = WiFi.channel(i);
    r.seg = WiFi.encryptionType(i);
    r.minha = (minhaSsid.length() && r.ssid == minhaSsid);
    blRedes.push_back(r);
  }
  WiFi.scanDelete();
  std::sort(blRedes.begin(), blRedes.end(), [](const BlRede &a, const BlRede &b) {
    if (a.minha != b.minha) return a.minha;      // minha rede no topo
    return a.rssi > b.rssi;
  });
  if (blSel >= (int)blRedes.size()) blSel = max(0, (int)blRedes.size() - 1);
}

void blEntrar() {
  esp_wifi_set_promiscuous(false);
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  blRedes.clear();
  blSel = blTopo = 0;
  blIniciarScan();
}

void blSair() {
  WiFi.scanDelete();
  WiFi.disconnect(true);
  delay(20);
  WiFi.mode(WIFI_STA);
}

void blLoop() {
  blColetar();
  if (!blEscaneando && millis() - blUltScan > BL_INTERVALO) blIniciarScan();
}

void blTeclado(char c) {
  if (c == ';') { if (blSel > 0) blSel--; }
  else if (c == '.') { if (blSel < (int)blRedes.size() - 1) blSel++; }
  else if (c == 'r' || c == 'R') blIniciarScan();
}

void blDesenhar() {
  cv.fillSprite(TFT_BLACK);
  cv.fillRect(0, 0, 240, 16, 0x1082);
  cv.setFont(&fonts::Font2);
  cv.setTextColor(0x05BF);
  cv.setTextDatum(top_left);
  cv.drawString("Blindagem", 4, 0);
  int vuln = 0;
  for (auto &r : blRedes) if (blNivel(r.seg) <= 1) vuln++;
  cv.setTextColor(vuln > 0 ? TFT_ORANGE : TFT_GREEN);
  cv.setTextDatum(top_right);
  cv.drawString(String(vuln) + " vulnrv", 196, 0);
  desenharBateria();
  mostrarRot();
  cv.setTextDatum(top_left);

  if (blEscaneando && blRedes.empty()) {
    cv.setTextColor(TFT_YELLOW);
    cv.drawString("Escaneando redes...", 8, 54);
    flushTela();
    return;
  }
  if (blRedes.empty()) {
    cv.setTextColor(TFT_DARKGREY);
    cv.drawString("Nenhuma rede vista.", 8, 54);
    flushTela();
    return;
  }

  const int y0 = 20, lh = 15, maxl = 5;
  if (blSel < blTopo) blTopo = blSel;
  if (blSel >= blTopo + maxl) blTopo = blSel - maxl + 1;
  int y = y0;
  for (int i = blTopo; i < (int)blRedes.size() && i < blTopo + maxl; i++) {
    BlRede &r = blRedes[i];
    if (i == blSel) cv.fillRect(0, y - 1, 240, lh, 0x18E3);
    int nv = blNivel(r.seg);
    uint16_t cor = (nv == 2) ? TFT_GREEN : (nv == 1) ? TFT_ORANGE : TFT_RED;
    const char *tag = (nv == 2) ? "OK " : (nv == 1) ? "!! " : "XX ";
    cv.setTextColor(cor);
    cv.setTextDatum(top_left);
    String nome = r.ssid.length() ? r.ssid : "(oculta)";
    cv.drawString(cortar(String(r.minha ? "*" : "") + tag + nome, 172), 4, y);
    cv.setTextColor(TFT_DARKGREY);
    cv.setTextDatum(top_right);
    cv.drawString(nomeSeg(r.seg), 236, y);
    cv.setTextDatum(top_left);
    y += lh;
  }

  // caixa de recomendacao da rede selecionada
  cv.drawRect(0, 97, 240, 36, 0x18E3);
  if (blSel >= 0 && blSel < (int)blRedes.size()) {
    BlRede &s = blRedes[blSel];
    int nv = blNivel(s.seg);
    cv.setTextColor(TFT_WHITE);
    if (nv == 2) {
      cv.drawString("Blindada: deauth nao pega.", 4, 101);
    } else if (nv == 1) {
      cv.drawString("Vulneravel a deauth (sem PMF).", 4, 101);
      cv.setTextColor(TFT_LIGHTGREY);
      cv.drawString("Ative WPA3 ou PMF no roteador.", 4, 117);
    } else {
      cv.drawString("Fraca/aberta: use WPA2 ou mais.", 4, 101);
    }
    if (s.minha) {
      cv.setTextColor(0x05BF);
      cv.setTextDatum(top_right);
      cv.drawString("SUA REDE", 236, 117);
      cv.setTextDatum(top_left);
    }
  }
  flushTela();
}

// =====================================================================
//  PAINEL WEB - controle pelo navegador do celular (mesma rede WiFi)
//  Serve um painel + API JSON. Usa o WiFi salvo no Sentinela.
// =====================================================================
enum PnEstado { PN_CONECTANDO, PN_ATIVO, PN_SEMWIFI, PN_ERRO };
static PnEstado pnEstado = PN_CONECTANDO;
static WebServer pnServer(80);
static bool pnServidorNo = false;
static uint32_t pnConIni = 0;
static uint32_t pnReqs = 0;

static const char *PN_HTML = R"HTML(
<!doctype html><html><head><meta charset=utf-8>
<meta name=viewport content="width=device-width,initial-scale=1">
<link rel=manifest href=/manifest.json>
<meta name=theme-color content="#070b14">
<link rel=apple-touch-icon href=/icon-192.png>
<title>Cardputer Tools</title><style>
body{font-family:system-ui,sans-serif;background:#070b14;color:#cfe3ff;margin:0;padding:16px}
h1{font-size:20px;color:#3dd6ff;margin:0 0 2px}
.sub{color:#7f93b5;font-size:12px;margin-bottom:16px}
.card{background:#0e1626;border:1px solid #1d2d4a;border-radius:10px;padding:14px;margin-bottom:14px}
.row{display:flex;justify-content:space-between;padding:5px 0;border-bottom:1px solid #152238}
.row:last-child{border:0}.row b{color:#9fd0ff}
button{background:#15263f;color:#cfe3ff;border:1px solid #2a4a6a;border-radius:8px;padding:10px 14px;font-size:15px;margin:4px 4px 0 0;cursor:pointer}
button:active{background:#1d3356}
.danger{border-color:#7a2230;color:#ff9aa6}
.hd{display:flex;justify-content:space-between;align-items:center;margin-bottom:8px}
#logs{max-height:320px;overflow:auto;background:#060a12;border-radius:6px;padding:2px 10px}
.log{font-size:13px;padding:7px 2px;border-bottom:1px solid #152238;color:#dce9ff}
.log:last-child{border:0}
.tm{color:#7f93b5;font-size:11px}
.badge{display:inline-block;font-size:10px;font-weight:700;padding:1px 6px;border-radius:5px;margin:0 7px}
.DEAUTH{background:#13364a;color:#5fe0ff}.EVILTWIN{background:#4a2e10;color:#ffb060}.REDE{background:#103a2e;color:#5fe0b0}
#chat{max-height:240px;overflow:auto;margin-bottom:8px}
.m{padding:5px 9px;border-radius:9px;margin:4px 0;max-width:82%;font-size:13px;word-break:break-word}
.mine{background:#15324a;color:#bfe9ff;margin-left:auto}
.them{background:#132033;color:#dce9ff}
.who{font-size:10px;color:#7f93b5;display:block;margin-bottom:1px}
.in{display:flex;gap:6px}
.in input{flex:1;background:#060a12;border:1px solid #2a4a6a;border-radius:8px;color:#cfe3ff;padding:9px;font-size:14px}
</style></head><body>
<h1>&#128737; Cardputer Tools</h1><div class=sub id=sub>painel remoto</div>
<div class=card>
<div class=row><span>Modelo</span><b id=modelo>-</b></div>
<div class=row><span>IP</span><b id=ip>-</b></div>
<div class=row><span>Ligado ha</span><b id=uptime>-</b></div>
<div class=row><span>Bateria</span><b id=bat>-</b></div>
<div class=row><span>Eventos</span><b id=nev>-</b></div>
</div>
<div class=card>
<button onclick="cmd('beep')">&#128276; Localizar (bip)</button>
<button onclick="cmd('reboot')">&#9851; Reiniciar</button>
<button class=danger onclick="desl()">&#128268; Desligar</button>
</div>
<div class=card>
<div class=hd><b style="color:#9fd0ff">&#128172; Chat ESP-NOW</b></div>
<div id=chat></div>
<div class=in><input id=msg placeholder="mensagem..." maxlength=180><button onclick="send()">Enviar</button></div>
</div>
<div class=card>
<div class=hd><b style="color:#9fd0ff">Logs</b>
<button onclick="if(confirm('Apagar todos os logs?'))cmd('limparlogs')">limpar</button></div>
<div id=logs></div>
</div>
<script>
async function tick(){try{
let s=await(await fetch('/api/status')).json();
modelo.textContent=s.modelo;ip.textContent=s.ip;uptime.textContent=s.uptime;
bat.textContent=s.bat+'%';nev.textContent=s.eventos;sub.textContent='online';
let l=await(await fetch('/api/logs')).json();
logs.innerHTML=l.linhas.length?l.linhas.slice().reverse().map(function(x){var p=x.split('|');var tm=esc(p[1]||''),tp=p[2]||'',ms=esc(p.slice(3).join('|')||x);return '<div class=log><span class=tm>'+tm+'</span><span class="badge '+tp+'">'+tp+'</span>'+ms+'</div>';}).join(''):'<div class=log style="color:#5b6b85">(sem eventos)</div>';
chatTick();
}catch(e){sub.textContent='sem conexao...';}}
async function cmd(c){try{await fetch('/api/cmd?c='+c);}catch(e){}tick();}
function desl(){if(confirm('Desligar o Cardputer?'))cmd('desligar');}
function esc(s){return String(s).replace(/&/g,'&amp;').replace(/</g,'&lt;');}
async function chatTick(){try{let c=await(await fetch('/api/chat')).json();chat.innerHTML=c.msgs.map(function(x){return '<div class="m '+(x.meu?'mine':'them')+'"><span class=who>'+esc(x.quem)+'</span>'+esc(x.txt)+'</div>';}).join('');chat.scrollTop=chat.scrollHeight;}catch(e){}}
async function send(){var t=msg.value.trim();if(!t)return;msg.value='';try{await fetch('/api/chat/send?m='+encodeURIComponent(t));}catch(e){}chatTick();}
document.addEventListener('keydown',function(e){if(e.key=='Enter'&&document.activeElement===msg)send();});
setInterval(tick,3000);tick();
</script></body></html>
)HTML";

// liga o ESP-NOW SEM derrubar o WiFi (usa o canal atual do STA, nao força canal 1)
// assim o Chat funciona dentro do Painel. Os dois Cardputers precisam estar no
// Painel (mesma rede WiFi = mesmo canal) para conversarem.
void pnChatLigar() {
  WiFi.setSleep(false);     // desliga o power-save do WiFi, senao o ESP-NOW perde o que chega
  if (chIniciado) return;
  uint8_t mac[6];
  WiFi.macAddress(mac);
  chMeuId = idMac(mac);
  chT = chH;
  if (esp_now_init() == ESP_OK) {
    esp_now_register_recv_cb(chOnRecv);
    esp_now_peer_info_t p;
    memset(&p, 0, sizeof(p));
    memset(p.peer_addr, 0xFF, 6);
    p.channel = 0;          // 0 = canal atual (o do WiFi), nao força o canal 1
    p.encrypt = false;
    esp_now_add_peer(&p);
    chIniciado = true;
  }
}

void pnChatEnviar(String t) {
  t.trim();
  if (!t.length() || !chIniciado) return;
  if (t.length() > 180) t = t.substring(0, 180);
  uint8_t bc[6];
  memset(bc, 0xFF, 6);
  esp_now_send(bc, (const uint8_t *)t.c_str(), t.length() + 1);
  ChLinha l;
  l.quem = "voce (cel)";
  l.txt = t;
  l.meu = true;
  chHist.push_back(l);
  if (chHist.size() > 40) chHist.erase(chHist.begin());
}

void pnRotas() {
  pnServer.on("/", HTTP_GET, []() { pnReqs++; pnServer.send(200, "text/html", PN_HTML); });
  pnServer.on("/manifest.json", HTTP_GET, []() {
#ifdef TELA_EXTERNA
    const char *nome = "Cardputer ADV"; const char *curto = "CT ADV";
#else
    const char *nome = "Cardputer v1.1"; const char *curto = "CT v1.1";
#endif
    String m = "{\"name\":\"";
    m += nome;
    m += "\",\"short_name\":\"";
    m += curto;
    m += "\",\"start_url\":\"/\",\"display\":\"standalone\",\"background_color\":\"#070b14\",\"theme_color\":\"#070b14\",";
    m += "\"icons\":[{\"src\":\"/icon-192.png\",\"sizes\":\"192x192\",\"type\":\"image/png\",\"purpose\":\"any maskable\"},";
    m += "{\"src\":\"/icon-512.png\",\"sizes\":\"512x512\",\"type\":\"image/png\",\"purpose\":\"any maskable\"}]}";
    pnServer.send(200, "application/manifest+json", m);
  });
  pnServer.on("/icon-192.png", HTTP_GET, []() {
    pnServer.send_P(200, "image/png", (const char *)ICON192, ICON192_LEN);
  });
  pnServer.on("/icon-512.png", HTTP_GET, []() {
    pnServer.send_P(200, "image/png", (const char *)ICON512, ICON512_LEN);
  });
  pnServer.on("/api/status", HTTP_GET, []() {
    pnReqs++;
    uint32_t up = millis() / 1000;
    char ub[24];
    snprintf(ub, sizeof(ub), "%luh%02lum", (unsigned long)(up / 3600), (unsigned long)((up % 3600) / 60));
#ifdef TELA_EXTERNA
    const char *mod = "Cardputer ADV";
#else
    const char *mod = "Cardputer v1.1";
#endif
    String out = "{";
    out += "\"modelo\":\"" + String(mod) + "\",";
    out += "\"ip\":\"" + WiFi.localIP().toString() + "\",";
    out += "\"uptime\":\"" + String(ub) + "\",";
    out += "\"bat\":" + String(M5Cardputer.Power.getBatteryLevel()) + ",";
    out += "\"eventos\":" + String(logQtd());
    out += "}";
    pnServer.send(200, "application/json", out);
  });
  pnServer.on("/api/logs", HTTP_GET, []() {
    pnReqs++;
    std::vector<String> ls = logsLinhas();
    String out = "{\"linhas\":[";
    for (size_t i = 0; i < ls.size(); i++) {
      String l = ls[i];
      l.replace("\\", "\\\\");
      l.replace("\"", "\\\"");
      if (i) out += ",";
      out += "\"" + l + "\"";
    }
    out += "]}";
    pnServer.send(200, "application/json", out);
  });
  pnServer.on("/api/cmd", HTTP_GET, []() {
    pnReqs++;
    String c = pnServer.arg("c");
    if (c == "beep") {
      M5Cardputer.Speaker.tone(2200, 150);
    } else if (c == "limparlogs") {
      logLimpar();
    } else if (c == "reboot") {
      pnServer.send(200, "application/json", "{\"ok\":true}");
      delay(300);
      ESP.restart();
      return;
    } else if (c == "desligar") {
      pnServer.send(200, "application/json", "{\"ok\":true}");
      delay(300);
      desligarAgora();
      return;
    }
    pnServer.send(200, "application/json", "{\"ok\":true}");
  });
  pnServer.on("/api/chat", HTTP_GET, []() {
    pnReqs++;
    String out = "{\"msgs\":[";
    for (size_t i = 0; i < chHist.size(); i++) {
      String q = chHist[i].quem, t = chHist[i].txt;
      q.replace("\\", "\\\\"); q.replace("\"", "\\\"");
      t.replace("\\", "\\\\"); t.replace("\"", "\\\"");
      if (i) out += ",";
      out += "{\"quem\":\"" + q + "\",\"txt\":\"" + t + "\",\"meu\":" + (chHist[i].meu ? "true" : "false") + "}";
    }
    out += "]}";
    pnServer.send(200, "application/json", out);
  });
  pnServer.on("/api/chat/send", HTTP_GET, []() {
    pnReqs++;
    pnChatEnviar(pnServer.arg("m"));
    pnServer.send(200, "application/json", "{\"ok\":true}");
  });
}

void pnEntrar() {
  pnEstado = PN_CONECTANDO;
  pnServidorNo = false;
  pnReqs = 0;
  prefs.begin("cfg", true);
  String ss = prefs.getString("ssid", "");
  String pw = prefs.getString("pass", "");
  prefs.end();
  if (!ss.length()) { pnEstado = PN_SEMWIFI; return; }
  cv.fillSprite(TFT_BLACK);
  cv.setFont(&fonts::Font2);
  cv.setTextColor(TFT_YELLOW);
  cv.setTextDatum(middle_center);
  cv.drawString("Conectando ao WiFi...", 120, 66);
  cv.setTextDatum(top_left);
  flushTela();
  esp_wifi_set_promiscuous(false);
  WiFi.mode(WIFI_STA);
  WiFi.begin(ss.c_str(), pw.c_str());
  horaSync();
  pnConIni = millis();
}

void pnSair() {
  if (pnServidorNo) { pnServer.stop(); pnServidorNo = false; MDNS.end(); }
  espNowDesligar();           // encerra o ESP-NOW (voltarMenu religa no modo normal)
  WiFi.disconnect(true);
  delay(40);
  WiFi.mode(WIFI_STA);
}

void pnLoop() {
  if (pnEstado == PN_CONECTANDO) {
    if (WiFi.status() == WL_CONNECTED) {
      pnRotas();
      pnServer.begin();
#ifdef TELA_EXTERNA
      MDNS.begin("cardputer-adv");
#else
      MDNS.begin("cardputer-v11");
#endif
      MDNS.addService("http", "tcp", 80);
      pnChatLigar();          // ESP-NOW ativo dentro do painel (chat pelo celular)
      pnServidorNo = true;
      pnEstado = PN_ATIVO;
    } else if (millis() - pnConIni > 15000) {
      pnEstado = PN_ERRO;
    }
  } else if (pnServidorNo) {
    pnServer.handleClient();
  }
}

void pnDesenhar() {
  cv.fillSprite(TFT_BLACK);
  cv.fillRect(0, 0, 240, 16, 0x1082);
  cv.setFont(&fonts::Font2);
  cv.setTextColor(0x3DFF);
  cv.setTextDatum(top_left);
  cv.drawString("Painel Web", 4, 0);
  desenharBateria();
  mostrarRot();
  cv.setTextDatum(top_left);

  if (pnEstado == PN_SEMWIFI) {
    cv.setTextColor(TFT_ORANGE);
    cv.drawString("Sem WiFi salvo.", 8, 44);
    cv.drawString("Conecte no Sentinela antes.", 8, 64);
    flushTela();
    return;
  }
  if (pnEstado == PN_CONECTANDO) {
    cv.setTextColor(TFT_YELLOW);
    cv.drawString("Conectando ao WiFi...", 8, 54);
    flushTela();
    return;
  }
  if (pnEstado == PN_ERRO) {
    cv.setTextColor(TFT_RED);
    cv.drawString("Falha ao conectar.", 8, 54);
    flushTela();
    return;
  }
  cv.setTextColor(TFT_GREEN);
  cv.drawString("Painel no ar!", 8, 22);
  cv.setTextColor(TFT_WHITE);
  cv.drawString("No navegador do celular:", 8, 44);
  cv.setTextColor(0x3DFF);
  cv.setFont(&fonts::Font4);
  cv.drawString("http://" + WiFi.localIP().toString(), 8, 62);
  cv.setFont(&fonts::Font2);
  cv.setTextColor(TFT_LIGHTGREY);
#ifdef TELA_EXTERNA
  cv.drawString("ou http://cardputer-adv.local", 8, 88);
#else
  cv.drawString("ou http://cardputer-v11.local", 8, 88);
#endif
  cv.setTextColor(TFT_DARKGREY);
  cv.drawString("(mesma rede WiFi)   acessos: " + String(pnReqs), 8, 110);
  flushTela();
}

// =====================================================================
//  ATUALIZAR (OTA) - grava firmware novo pela WiFi, via navegador
//  Usa o WiFi salvo no Sentinela. Precisa de particao com OTA.
// =====================================================================
enum OtEstado { OT_CONECTANDO, OT_PRONTO, OT_SEMWIFI, OT_ERRO, OT_GRAVANDO, OT_OK, OT_FALHA };
static OtEstado otEstado = OT_CONECTANDO;
static WebServer otServer(80);
static bool otServidorNo = false;
static uint32_t otConIni = 0;
static uint32_t otBytes = 0;

static const char *OT_HTML =
  "<!doctype html><html><head><meta name='viewport' content='width=device-width,initial-scale=1'>"
  "<title>Cardputer OTA</title></head>"
  "<body style='font-family:sans-serif;background:#0a0f18;color:#cfe3ff;text-align:center;padding:24px'>"
  "<h2>Cardputer Tools &mdash; OTA</h2>"
  "<p>Escolha o <b>firmware.bin</b> e clique em Atualizar.</p>"
  "<form method='POST' action='/update' enctype='multipart/form-data'>"
  "<input type='file' name='fw' accept='.bin'><br><br>"
  "<input type='submit' value='Atualizar' style='padding:10px 24px;font-size:16px'>"
  "</form></body></html>";

void otRotas() {
  otServer.on("/", HTTP_GET, []() { otServer.send(200, "text/html", OT_HTML); });
  otServer.on("/update", HTTP_POST,
    []() {
      otServer.send(200, "text/html",
        Update.hasError() ? "<h3>FALHOU</h3>" : "<h3>OK! Reiniciando...</h3>");
      delay(500);
      if (!Update.hasError()) ESP.restart();
    },
    []() {
      HTTPUpload &up = otServer.upload();
      if (up.status == UPLOAD_FILE_START) {
        otEstado = OT_GRAVANDO;
        otBytes = 0;
        Update.begin(UPDATE_SIZE_UNKNOWN);
      } else if (up.status == UPLOAD_FILE_WRITE) {
        Update.write(up.buf, up.currentSize);
        otBytes += up.currentSize;
      } else if (up.status == UPLOAD_FILE_END) {
        otEstado = Update.end(true) ? OT_OK : OT_FALHA;
      }
    });
}

void otEntrar() {
  otEstado = OT_CONECTANDO;
  otServidorNo = false;
  prefs.begin("cfg", true);
  String ss = prefs.getString("ssid", "");
  String pw = prefs.getString("pass", "");
  prefs.end();
  if (!ss.length()) { otEstado = OT_SEMWIFI; return; }
  cv.fillSprite(TFT_BLACK);
  cv.setFont(&fonts::Font2);
  cv.setTextColor(TFT_YELLOW);
  cv.setTextDatum(middle_center);
  cv.drawString("Conectando ao WiFi...", 120, 66);
  cv.setTextDatum(top_left);
  flushTela();
  esp_wifi_set_promiscuous(false);
  WiFi.mode(WIFI_STA);
  WiFi.begin(ss.c_str(), pw.c_str());
  horaSync();   // sincroniza o relogio p/ os logs ganharem data/hora real
  otConIni = millis();
}

void otSair() {
  if (otServidorNo) { otServer.stop(); otServidorNo = false; }
  WiFi.disconnect(true);
  delay(40);
  WiFi.mode(WIFI_STA);
}

void otLoop() {
  if (otEstado == OT_CONECTANDO) {
    if (WiFi.status() == WL_CONNECTED) {
      otRotas();
      otServer.begin();
      otServidorNo = true;
      otEstado = OT_PRONTO;
    } else if (millis() - otConIni > 15000) {
      otEstado = OT_ERRO;
    }
  } else if (otServidorNo) {
    otServer.handleClient();
  }
}

void otDesenhar() {
  cv.fillSprite(TFT_BLACK);
  cv.fillRect(0, 0, 240, 16, 0x1082);
  cv.setTextColor(TFT_CYAN);
  cv.setTextDatum(top_left);
  cv.drawString("Atualizar (OTA)", 4, 0);
  desenharBateria();
  mostrarRot();
  cv.setTextDatum(top_left);

  if (otEstado == OT_SEMWIFI) {
    cv.setTextColor(TFT_ORANGE);
    cv.drawString("Sem WiFi salvo.", 8, 44);
    cv.drawString("Conecte no Sentinela antes.", 8, 64);
    flushTela();
    return;
  }
  if (otEstado == OT_CONECTANDO) {
    cv.setTextColor(TFT_YELLOW);
    cv.setTextDatum(middle_center);
    cv.drawString("Conectando...", 120, 66);
    cv.setTextDatum(top_left);
    flushTela();
    return;
  }
  if (otEstado == OT_ERRO) {
    cv.setTextColor(TFT_RED);
    cv.drawString("Falha ao conectar.", 8, 50);
    flushTela();
    return;
  }
  if (otEstado == OT_OK) {
    cv.setTextColor(TFT_GREEN);
    cv.setTextDatum(middle_center);
    cv.drawString("Atualizado! Reiniciando...", 120, 66);
    cv.setTextDatum(top_left);
    flushTela();
    return;
  }
  if (otEstado == OT_FALHA) {
    cv.setTextColor(TFT_RED);
    cv.setTextDatum(middle_center);
    cv.drawString("Falha na gravacao.", 120, 66);
    cv.setTextDatum(top_left);
    flushTela();
    return;
  }
  if (otEstado == OT_GRAVANDO) {
    cv.setTextColor(TFT_GREENYELLOW);
    cv.setTextDatum(middle_center);
    char b[32];
    snprintf(b, sizeof(b), "Gravando... %u KB", (unsigned)(otBytes / 1024));
    cv.drawString(b, 120, 66);
    cv.setTextDatum(top_left);
    flushTela();
    return;
  }

  // OT_PRONTO
  cv.setTextColor(TFT_GREEN);
#ifdef TELA_EXTERNA
  cv.drawString("Pronto  -  modelo ADV", 8, 26);
#else
  cv.drawString("Pronto  -  modelo v1.1", 8, 26);
#endif
  cv.setTextColor(TFT_WHITE);
  cv.setFont(&fonts::Font4);
  cv.setTextDatum(middle_center);
  cv.drawString("http://" + WiFi.localIP().toString(), 120, 60);
  cv.setFont(&fonts::Font2);
  cv.setTextDatum(top_left);
  cv.setTextColor(TFT_LIGHTGREY);
  cv.drawString("Abra no navegador e envie", 8, 86);
#ifdef TELA_EXTERNA
  cv.setTextColor(0xFD20);
  cv.drawString(".bin de: cardputer_adv", 8, 101);
#else
  cv.setTextColor(0x3DFF);
  cv.drawString(".bin de: cardputer", 8, 101);
#endif
  cv.setTextColor(TFT_DARKGREY);
  cv.setTextDatum(bottom_center);
  cv.drawString("`=sair", 120, 133);
  cv.setTextDatum(top_left);
  flushTela();
}

// =====================================================================
//  DETECTOR DE AUDIO - usa o microfone embutido pra medir o nivel de som
//  e avisar (bip + log) quando detecta um estouro forte (tiro/palma/impacto).
//  NIVEL 2: os cards trocam por ESP-NOW a intensidade (rms) que cada um ouviu
//  e apontam qual ouviu mais forte (o mais perto). So escuta; nao grava audio.
// =====================================================================
static int16_t daBuf[512];
static bool    daLigado = false;
static int     daNivel = 0;        // nivel atual 0..100 (p/ a barra/limiar)
static int     daPico = 0;         // pico recente 0..100
static int     daLimiar = 70;      // limiar de disparo (ajustavel com ; e .)
static uint32_t daEventos = 0;
static uint32_t daUltEvento = 0;
static bool    daSom = true;
static String  daUltHora = "";
static int     daHist[120];        // historico do nivel p/ o grafico
static int     daHistPos = 0;
static uint32_t daPicoCd = 0;

// nome deste card, p/ a comparacao entre os dois
#ifdef TELA_EXTERNA
static const char *DA_NOME = "ADV";
#else
static const char *DA_NOME = "v1.1";
#endif

// estado da comparacao (nivel 2) - guarda a intensidade CRUA (rms) p/ comparar fino
static int      daMeuUltRms = 0;
static uint32_t daMeuUltQuando = 0;
static uint32_t daCompQuando = 0;
static String   daCompWinner = "";
static int      daCompMeuRms = 0, daCompOutroRms = 0;
static String   daCompNomeOutro = "";

// converte a intensidade crua (rms 0..32767) p/ um nivel 0..100.
// Curva de raiz quadrada: da folga no topo, entao sons altos diferentes nao
// grudam todos em 100 (era o que causava o empate 94x94).
int daNivelDe(int rms) {
  if (rms < 0) rms = 0;
  if (rms > 32767) rms = 32767;
  int n = (int)(sqrtf((float)rms / 32767.0f) * 100.0f);
  if (n > 100) n = 100;
  return n;
}

void daMicLigar() {
  auto cfg = M5Cardputer.Mic.config();
  cfg.sample_rate = 16000;
  M5Cardputer.Mic.config(cfg);
  M5Cardputer.Mic.begin();
}

// avisa os outros cards, por ESP-NOW, a intensidade CRUA (rms, 16 bits) que ouvi
void daEnviarRms(int rms) {
  if (!chIniciado) return;
  if (rms < 0) rms = 0;
  if (rms > 32767) rms = 32767;
  uint8_t pkt[16];
  pkt[0] = AUDIO_MAGIC;
  pkt[1] = (uint8_t)(rms >> 8);
  pkt[2] = (uint8_t)(rms & 0xFF);
  int n = strlen(DA_NOME); if (n > 10) n = 10;
  memcpy(pkt + 3, DA_NOME, n);
  uint8_t bc[6]; memset(bc, 0xFF, 6);
  esp_now_send(bc, pkt, 3 + n);
}

// compara a MINHA intensidade com a do outro card, se forem quase ao mesmo tempo
void daCompararEventos() {
  if (daMeuUltQuando == 0 || daRemoteQuando == 0) return;
  long dt = (long)daMeuUltQuando - (long)daRemoteQuando;
  if (dt < 0) dt = -dt;
  if (dt > 1000) return;                 // diferenca grande: nao foi o mesmo estouro
  daCompMeuRms = daMeuUltRms;
  daCompOutroRms = daRemoteRms;
  daCompNomeOutro = String((const char *)daRemoteNome);
  daCompWinner = (daCompMeuRms >= daCompOutroRms) ? String(DA_NOME) : daCompNomeOutro;
  daCompQuando = millis();
}

void daEntrar() {
  // mic e speaker dividem o I2S: paramos o speaker p/ usar o mic.
  // o ESP-NOW (WiFi) e separado do mic, entao fica ligado p/ os cards conversarem.
  M5Cardputer.Speaker.end();
  daMicLigar();
  daLigado = true;
  daNivel = daPico = 0;
  daEventos = 0;
  daUltEvento = 0;
  daUltHora = "";
  for (int i = 0; i < 120; i++) daHist[i] = 0;
  daHistPos = 0;
  daMeuUltQuando = 0;      // zera a comparacao e descarta evento remoto velho
  daRemoteQuando = 0;
  daRemoteNovo = false;
  daCompQuando = 0;
}

void daSair() {
  if (daLigado) { M5Cardputer.Mic.end(); daLigado = false; }
  M5Cardputer.Speaker.begin();     // devolve o alto-falante pro resto do sistema
}

void daLoop() {
  if (!daLigado) return;

  // chegou a intensidade do outro card? tenta casar com o meu ultimo estouro
  if (daRemoteNovo) {
    daRemoteNovo = false;
    daCompararEventos();
  }

  if (M5Cardputer.Mic.record(daBuf, 512, 16000)) {
    uint64_t soma = 0;
    for (int i = 0; i < 512; i++) { int32_t v = daBuf[i]; soma += (uint64_t)(v * v); }
    float rms = sqrtf((float)soma / 512.0f);
    int rmsI = (int)rms;
    if (rmsI > 32767) rmsI = 32767;
    daNivel = daNivelDe(rmsI);
    if (daNivel > daPico) daPico = daNivel;
    daHist[daHistPos] = daNivel;
    daHistPos = (daHistPos + 1) % 120;

    if (daNivel >= daLimiar && millis() - daUltEvento > 400) {
      daUltEvento = millis();
      daEventos++;
      daUltHora = logCarimbo();
      logAdd("AUDIO", "estouro nivel " + String(daNivel));
      daMeuUltRms = rmsI;          // guarda a intensidade CRUA p/ comparar
      daMeuUltQuando = millis();
      daEnviarRms(rmsI);           // conta pros outros cards quao forte eu ouvi
      daCompararEventos();         // talvez o outro ja tenha mandado o dele
      descanso = false;            // acorda a tela p/ mostrar o alerta
      ultimoInput = millis();
      if (daSom) {                 // bip: alterna mic -> speaker -> mic
        M5Cardputer.Mic.end();
        M5Cardputer.Speaker.begin();
        M5Cardputer.Speaker.tone(2800, 120);
        delay(130);
        M5Cardputer.Speaker.end();
        daMicLigar();
      }
    }
  }
  if (millis() - daPicoCd > 60) {
    daPicoCd = millis();
    if (daPico > daNivel) daPico--;
  }
}

void daTeclado(char c) {
  if (c == ';') { if (daLimiar < 100) daLimiar += 2; }       // sobe o limiar
  else if (c == '.') { if (daLimiar > 10) daLimiar -= 2; }   // desce o limiar
  else if (c == 's' || c == 'S') daSom = !daSom;             // liga/desliga o bip
  else if (c == 'r' || c == 'R') { daEventos = 0; daPico = 0; daUltHora = ""; daCompQuando = 0; }
}

void daDesenhar() {
  cv.fillSprite(TFT_BLACK);
  cv.fillRect(0, 0, 240, 16, 0x1082);
  cv.setFont(&fonts::Font2);
  cv.setTextColor(TFT_CYAN);
  cv.setTextDatum(top_left);
  cv.drawString("Detector de Audio", 4, 0);
  cv.setTextFont(0);                               // indicador de 2 cards (ESP-NOW)
  cv.setTextColor(chIniciado ? TFT_CYAN : TFT_DARKGREY);
  cv.setTextDatum(top_right);
  cv.drawString("2CARDS", 170, 3);
  cv.setFont(&fonts::Font2);
  cv.setTextColor(daSom ? TFT_GREEN : TFT_DARKGREY);
  cv.drawString("s", 196, 0);
  cv.setTextDatum(top_left);
  desenharBateria();
  mostrarRot();

  bool comp = (daCompQuando > 0) && (millis() - daCompQuando < 6000);
  bool alerta = (millis() - daUltEvento < 3000) && daEventos > 0;
  int y = 18;
  if (comp) {
    bool p = (millis() / 250) % 2;
    cv.fillRect(0, y, 240, 20, p ? 0x001F : 0x0208);     // azul piscando
    cv.setTextColor(TFT_WHITE);
    cv.setTextDatum(middle_left);
    cv.drawString("Mais perto: " + daCompWinner, 6, y + 10);
  } else if (alerta) {
    bool p = (millis() / 250) % 2;
    cv.fillRect(0, y, 240, 20, p ? 0x8000 : 0x4000);
    cv.setTextColor(TFT_WHITE);
    cv.setTextDatum(middle_left);
    cv.drawString("! ESTOURO DETECTADO", 6, y + 10);
  } else {
    cv.fillRect(0, y, 240, 20, 0x0200);
    cv.setTextColor(TFT_GREEN);
    cv.setTextDatum(middle_left);
    cv.drawString("Escutando o ambiente...", 6, y + 10);
  }
  cv.setTextDatum(top_left);

  // barra de nivel (VU) com pico e linha do limiar
  int bx = 6, by = 44, bw = 228, bh = 16;
  cv.drawRect(bx, by, bw, bh, TFT_DARKGREY);
  int fill = daNivel * (bw - 2) / 100;
  uint16_t cor = daNivel >= daLimiar ? TFT_RED : (daNivel > 60 ? TFT_ORANGE : TFT_GREEN);
  cv.fillRect(bx + 1, by + 1, fill, bh - 2, cor);
  int px = bx + 1 + daPico * (bw - 2) / 100;
  cv.drawFastVLine(px, by + 1, bh - 2, TFT_WHITE);
  int lx = bx + 1 + daLimiar * (bw - 2) / 100;
  cv.drawFastVLine(lx, by - 2, bh + 4, TFT_YELLOW);
  cv.setTextFont(0);
  cv.setTextColor(TFT_YELLOW);
  cv.setTextDatum(top_center);
  cv.drawString("limiar", lx, by + bh + 2);
  cv.setFont(&fonts::Font2);
  cv.setTextDatum(top_left);

  // mini grafico do historico (rola da direita p/ a esquerda)
  int gx = 6, gy = 74, gw = 228, gh = 30;
  cv.drawRect(gx, gy, gw, gh, 0x18E3);
  for (int i = 0; i < 120 && i < gw - 2; i++) {
    int idx = (daHistPos - 1 - i + 240) % 120;
    int v = daHist[idx];
    int hh = v * (gh - 2) / 100;
    int xx = gx + gw - 2 - i;
    uint16_t cc = v >= daLimiar ? TFT_RED : (v > 60 ? TFT_ORANGE : 0x05A0);
    if (hh > 0) cv.drawFastVLine(xx, gy + gh - 1 - hh, hh, cc);
  }

  // rodape: se ha comparacao recente, mostra os dois niveis; senao, os eventos
  cv.setTextFont(0);
  cv.setTextDatum(top_left);
  if (comp) {
    char b[48];
    snprintf(b, sizeof(b), "%s %d   |   %s %d", DA_NOME, daNivelDe(daCompMeuRms),
             daCompNomeOutro.c_str(), daNivelDe(daCompOutroRms));
    cv.setTextColor(TFT_WHITE);
    cv.drawString(b, 6, 108);
  } else {
    char b[40];
    snprintf(b, sizeof(b), "Eventos: %lu", (unsigned long)daEventos);
    cv.setTextColor(TFT_WHITE);
    cv.drawString(b, 6, 108);
    if (daUltHora.length()) {
      cv.setTextColor(TFT_LIGHTGREY);
      cv.drawString("ultimo: " + daUltHora, 100, 108);
    }
  }
  cv.setTextColor(TFT_DARKGREY);
  cv.drawString(";/. limiar   s som   r zera   ` sai", 6, 122);
  cv.setFont(&fonts::Font2);
  cv.setTextDatum(top_left);
  flushTela();
}

// =====================================================================
//  MODEM DE AUDIO - transmite/recebe DADOS por SOM (FSK caseiro)
//  TX: cada nibble (4 bits) vira um tom; o alto-falante toca a sequencia.
//  RX: o microfone escuta e, com Goertzel (detector de frequencia), remonta
//  os nibbles -> bytes -> texto. Half-duplex (ou manda, ou escuta).
//  EXPERIMENTAL: depende de volume/distancia/ruido -> precisa calibrar o limiar.
// =====================================================================
static const int   MO_SR = 16000;
static const int   MO_N  = 512;            // amostras por janela (~32ms)
static const int   MO_SYMB_MS = 140;       // duracao de cada tom no TX
static const int   MO_GAP_MS  = 80;        // silencio entre tons
// 16 tons (nibble 0..F) numa banda ESTREITA (< 1 oitava) p/ os HARMONICOS do
// alto-falante cairem FORA da banda e nao confundirem a deteccao dos tons.
static const float MO_FREQ[16] = {
  2100,2200,2300,2400,2500,2600,2700,2800,
  2900,3000,3100,3200,3300,3400,3500,3600};
static const float MO_FSTART = 1900.0f;    // tom de inicio da mensagem
static const float MO_FEND   = 4000.0f;    // tom de fim da mensagem
static float       MO_LIMIAR = 1.0e9f;     // limiar (ajustavel ao vivo com [ e ])
static float       MO_RAZAO  = 5.0f;       // quanto o tom tem que se destacar das outras freqs

static int16_t moBuf[MO_N];
static bool     moLigado = false;
static String   moInput = "";              // mensagem a enviar (TX)
static String   moRxTexto = "";            // ultima mensagem recebida
static String   moStatus = "Ouvindo...";
static uint32_t moRxQuando = 0;
static bool     moRecebendo = false;
static bool     moTomAntes = false;        // tinha tom na janela anterior (borda)
static String   moNibbles = "";            // nibbles (valores 0..15) recebidos ate o END
static int      moUltNibble = -1;          // ultimo nibble ouvido (p/ a tela)
static float    moUltEnergia = 0;
static float    moUltRazao = 0;

void moDesenhar();   // fwd (moEnviar usa pra mostrar "Enviando...")

// Goertzel: energia do sinal numa frequencia especifica (mais barato que FFT)
float moGoertzel(const int16_t *buf, int n, float freq) {
  float w = 2.0f * 3.14159265f * freq / MO_SR;
  float coeff = 2.0f * cosf(w);
  float s1 = 0, s2 = 0, s0;
  for (int i = 0; i < n; i++) {
    s0 = (float)buf[i] + coeff * s1 - s2;
    s2 = s1; s1 = s0;
  }
  return s1 * s1 + s2 * s2 - coeff * s1 * s2;
}

void moMicLigar() {
  auto cfg = M5Cardputer.Mic.config();
  cfg.sample_rate = MO_SR;
  M5Cardputer.Mic.config(cfg);
  M5Cardputer.Mic.begin();
}

void moTocar(float f, int ms) {   // toca um tom (TX)
  M5Cardputer.Speaker.tone(f, ms);
  delay(ms + 6);
}

// envia a mensagem como tons FSK pelo alto-falante
void moEnviar(String msg) {
  if (!msg.length()) return;
  moStatus = "Enviando...";
  moDesenhar();                   // mostra o status antes de travar tocando
  if (moLigado) { M5Cardputer.Mic.end(); moLigado = false; }
  M5Cardputer.Speaker.begin();
  M5Cardputer.Speaker.setVolume(255);
  moTocar(MO_FSTART, 170); delay(MO_GAP_MS);
  for (int i = 0; i < (int)msg.length(); i++) {
    uint8_t b = (uint8_t)msg[i];
    moTocar(MO_FREQ[(b >> 4) & 0x0F], MO_SYMB_MS); delay(MO_GAP_MS);
    moTocar(MO_FREQ[b & 0x0F], MO_SYMB_MS);        delay(MO_GAP_MS);
  }
  moTocar(MO_FEND, 170);
  M5Cardputer.Speaker.end();
  moMicLigar(); moLigado = true;  // volta pro RX
  moRecebendo = false; moTomAntes = false; moNibbles = "";
  moStatus = "Ouvindo...";
}

void moEnviarAtual() { if (moInput.length()) { moEnviar(moInput); moInput = ""; } }
void moChar(char c)  { if (c >= 32 && c < 127 && moInput.length() < 40) moInput += c; }
void moDel()         { if (moInput.length()) moInput.remove(moInput.length() - 1); }

void moEntrar() {
  M5Cardputer.Speaker.end();      // libera o I2S p/ o mic
  moMicLigar(); moLigado = true;
  moInput = ""; moRxTexto = ""; moStatus = "Ouvindo...";
  moRecebendo = false; moTomAntes = false; moNibbles = ""; moUltNibble = -1;
}

void moSair() {
  if (moLigado) { M5Cardputer.Mic.end(); moLigado = false; }
  M5Cardputer.Speaker.begin();    // devolve o alto-falante
  M5Cardputer.Speaker.setVolume(140);
}

// remonta os nibbles recebidos em texto
void moFinalizar() {
  String txt = "";
  for (int i = 0; i + 1 < (int)moNibbles.length(); i += 2) {
    uint8_t b = (((uint8_t)moNibbles[i] & 0x0F) << 4) | ((uint8_t)moNibbles[i + 1] & 0x0F);
    if (b >= 32 && b < 127) txt += (char)b;
  }
  if (txt.length()) {
    moRxTexto = txt;
    moRxQuando = millis();
    logAdd("MODEM", "rx: " + txt);
    M5Cardputer.Mic.end();
    M5Cardputer.Speaker.begin();
    M5Cardputer.Speaker.setVolume(255);
    M5Cardputer.Speaker.tone(2600, 80); delay(90);
    M5Cardputer.Speaker.end();
    moMicLigar();
  }
  moNibbles = ""; moRecebendo = false; moTomAntes = false;
}

// mede UMA janela do mic: retorna tipo (-1 silencio, 0 dado, 1 start, 2 end)
int moClassificar(int &nib, float &energia) {
  nib = -1; energia = 0;
  if (!M5Cardputer.Mic.record(moBuf, MO_N, MO_SR)) return -1;
  float pStart = moGoertzel(moBuf, MO_N, MO_FSTART);
  float pEnd   = moGoertzel(moBuf, MO_N, MO_FEND);
  float pMax = 0; int nibMax = -1;
  for (int i = 0; i < 16; i++) {
    float pp = moGoertzel(moBuf, MO_N, MO_FREQ[i]);
    if (pp > pMax) { pMax = pp; nibMax = i; }
  }
  float pico = pMax; int tipo = 0;
  if (pStart > pico) { pico = pStart; tipo = 1; }
  if (pEnd   > pico) { pico = pEnd;   tipo = 2; }
  energia = pico;
  if (pico <= MO_LIMIAR) return -1;      // abaixo da barra = silencio
  nib = (tipo == 0) ? nibMax : -1;
  return tipo;
}

// recebe a mensagem inteira num laco apertado (apos o START), com VOTO por simbolo
void moReceber() {
  moRecebendo = true;
  moStatus = "Recebendo...";
  moDesenhar();
  moNibbles = "";
  int votos[16]; for (int i = 0; i < 16; i++) votos[i] = 0;
  bool emTom = false;
  uint32_t t0 = millis();
  while (millis() - t0 < 5000) {            // timeout de 5s
    int nib; float en;
    int tipo = moClassificar(nib, en);
    moUltEnergia = en; moUltNibble = (tipo == 0) ? nib : -1;
    if (tipo == 0) {                        // tom de dado: acumula voto
      votos[nib]++; emTom = true;
    } else {                                // silencio/start/end: fecha o simbolo
      if (emTom) {
        int best = 0;
        for (int i = 1; i < 16; i++) if (votos[i] > votos[best]) best = i;
        moNibbles += (char)best;
        for (int i = 0; i < 16; i++) votos[i] = 0;
        emTom = false;
      }
      if (tipo == 2) break;                 // END encerra a recepcao
    }
  }
  moFinalizar();
  moRecebendo = false;
  moStatus = "Ouvindo...";
}

void moLoop() {
  if (!moLigado) return;
  int nib; float en;
  int tipo = moClassificar(nib, en);        // uma janela p/ monitorar/calibrar
  moUltEnergia = en; moUltNibble = (tipo == 0) ? nib : -1;
  if (tipo == 1) moReceber();               // ouviu o START -> recebe a mensagem inteira
}

void moDesenhar() {
  cv.fillSprite(TFT_BLACK);
  cv.fillRect(0, 0, 240, 16, 0x1082);
  cv.setFont(&fonts::Font2);
  cv.setTextColor(0xFFE0);
  cv.setTextDatum(top_left);
  cv.drawString("Modem Audio", 4, 0);
  cv.setTextColor(moRecebendo ? TFT_GREEN : TFT_LIGHTGREY);
  cv.setTextDatum(top_right);
  cv.drawString(moStatus, 196, 0);
  cv.setTextDatum(top_left);
  desenharBateria();
  mostrarRot();

  cv.setTextColor(TFT_DARKGREY);
  cv.drawString("Recebido:", 4, 22);
  cv.setTextColor(TFT_GREENYELLOW);
  cv.drawString(cortar(moRxTexto.length() ? moRxTexto : "(nada ainda)", 234), 4, 38);

  // calibracao: tom/nibble ouvido agora + barra de energia com marca do limiar
  cv.setTextFont(0);
  cv.setTextColor(TFT_CYAN);
  char d[40];
  if (moUltNibble >= 0) snprintf(d, sizeof(d), "ouvindo: nibble %X", moUltNibble);
  else snprintf(d, sizeof(d), "ouvindo: --");
  cv.drawString(d, 4, 60);
  int ew = (moUltEnergia > 1) ? (int)(log10f(moUltEnergia) * 18.0f) : 0;
  if (ew < 0) ew = 0; if (ew > 228) ew = 228;
  cv.drawRect(4, 72, 230, 8, TFT_DARKGREY);
  cv.fillRect(5, 73, ew, 6, moUltEnergia > MO_LIMIAR ? TFT_GREEN : TFT_ORANGE);
  int tx = (int)(log10f(MO_LIMIAR) * 18.0f);          // marca do limiar
  if (tx > 0 && tx < 228) cv.drawFastVLine(5 + tx, 70, 12, TFT_RED);
  cv.setFont(&fonts::Font2);

  // caixa de digitacao (TX)
  cv.drawRect(2, 102, 236, 20, 0x8640);
  cv.setTextColor(TFT_WHITE);
  cv.setTextDatum(middle_left);
  String vis = moInput;
  if ((millis() / 500) % 2) vis += "_";
  cv.drawString(cortar(vis, 228), 6, 112);
  cv.setTextDatum(top_left);
  cv.setTextFont(0);
  cv.setTextColor(TFT_DARKGREY);
  cv.drawString("ENTER envia  [ ] limiar  DEL  ` sai", 4, 90);
  cv.setFont(&fonts::Font2);
  flushTela();
}

// =====================================================================
//  LOCALIZADOR DE SINAL  (caca-cameras / bugs via forca de sinal)
// =====================================================================
// Varre os dispositivos WiFi E Bluetooth em volta. Ao escolher um alvo,
// vira um "medidor de temperatura": quanto mais perto da fonte (camera,
// bug, AirTag, roteador), mais forte o RSSI e mais rapido o bip (estilo
// contador Geiger). Tudo passivo - so escuta, nunca transmite ataque.
// WiFi e BLE nao ligam juntos (o BLE precisa que o WiFi desligue p/ ter
// RAM), entao a varredura e feita em 2 fases: primeiro WiFi, depois BLE.
enum LzModo { LZ_LISTA, LZ_CACA };
enum LzFase { LZ_F_IDLE, LZ_F_WIFI, LZ_F_BLE };
struct LzAlvo { String nome; uint8_t mac[6]; int rssi; uint8_t canal; bool ble; };
static std::vector<LzAlvo> lzLista;
static int        lzSel = 0, lzTopo = 0;
static LzFase     lzFase = LZ_F_IDLE;
static uint32_t   lzBleAte = 0;
static const uint32_t LZ_BLE_MS = 4000;   // janela de escuta BLE por varredura
static LzModo     lzModo = LZ_LISTA;
static uint8_t    lzAlvoMac[6];
static String     lzAlvoNome = "";
static uint8_t    lzAlvoCanal = 1;
static bool       lzAlvoBle = false;
static volatile int      lzRssiRaw = -100;   // atualizado pelos sniffers
static volatile uint32_t lzVisto   = 0;      // hora em que vimos o alvo
static float      lzRssiSuav = -100;         // suavizado p/ a barra nao tremer
static uint32_t   lzBeep = 0;

// ---- captura BLE (ring buffer, igual ao Anti-Tracker) ----
struct LzBleSight { uint8_t addr[6]; int rssi; char nome[20]; };
static const int LZ_BRING = 40;
static volatile LzBleSight lzBring[LZ_BRING];
static volatile uint16_t lzBHead = 0, lzBTail = 0;
static NimBLEScan *lzScan = nullptr;

// callback do modo promiscuo do WiFi: se o transmissor (addr2, offset 10)
// for o alvo, anota RSSI e hora. Os beacons saem ~10x/s -> atualiza rapido.
static void lzSniffer(void *buf, wifi_promiscuous_pkt_type_t type) {
  auto *pkt = (wifi_promiscuous_pkt_t *)buf;
  const uint8_t *pl = pkt->payload;
  if (memcmp(pl + 10, (const void *)lzAlvoMac, 6) == 0) {
    lzRssiRaw = pkt->rx_ctrl.rssi;
    lzVisto   = millis();
  }
}

// callback do BLE: na CACA atualiza so o alvo; na LISTA joga todo mundo no ring.
class LzBtCB : public NimBLEAdvertisedDeviceCallbacks {
  void onResult(NimBLEAdvertisedDevice *dev) override {
    uint8_t a[6];
    memcpy(a, dev->getAddress().getNative(), 6);
    int rssi = dev->getRSSI();
    if (lzModo == LZ_CACA) {
      if (lzAlvoBle && memcmp(a, (const void *)lzAlvoMac, 6) == 0) {
        lzRssiRaw = rssi;
        lzVisto   = millis();
      }
      return;
    }
    uint16_t h = lzBHead, nx = (h + 1) % LZ_BRING;
    if (nx == lzBTail) return;                 // ring cheio
    LzBleSight &s = (LzBleSight &)lzBring[h];
    memcpy(s.addr, a, 6);
    s.rssi = rssi;
    String nm = dev->getName().c_str();        // passivo pode nao ter nome
    if (nm.length() == 0) nm = macBLE(a);
    strncpy(s.nome, nm.c_str(), 19);
    s.nome[19] = 0;
    lzBHead = nx;
  }
};
static LzBtCB lzBtCb;

void lzIniciarBle() {
  WiFi.mode(WIFI_OFF);                 // libera RAM para o Bluetooth
  delay(60);
  NimBLEDevice::init("");
  lzScan = NimBLEDevice::getScan();
  lzScan->setAdvertisedDeviceCallbacks(&lzBtCb, true);
  lzScan->setActiveScan(false);       // passivo: so escuta (coerente com o projeto)
  lzScan->setInterval(160);
  lzScan->setWindow(100);
  lzScan->start(0, nullptr, false);   // continuo
  lzBTail = lzBHead;
}

void lzPararBle() {
  if (!lzScan) return;
  lzScan->stop();
  NimBLEDevice::deinit(true);
  lzScan = nullptr;
  delay(60);
}

// comeca uma varredura nova: fase 1 = WiFi (assincrono). A fase BLE entra
// sozinha quando o scan WiFi termina (ver lzColetar).
void lzIniciarScan() {
  lzPararBle();
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  WiFi.scanDelete();
  WiFi.scanNetworks(true, true);      // assincrono, incluindo ocultas
  lzLista.clear();
  lzFase = LZ_F_WIFI;
}

// toca a maquina de estados da varredura (WiFi -> BLE -> pronto).
void lzColetar() {
  if (lzFase == LZ_F_WIFI) {
    int n = WiFi.scanComplete();
    if (n == WIFI_SCAN_RUNNING) return;
    if (n > 0) {
      for (int i = 0; i < n; i++) {
        LzAlvo a;
        a.nome  = WiFi.SSID(i).length() ? WiFi.SSID(i) : "(oculta)";
        a.rssi  = WiFi.RSSI(i);
        a.canal = WiFi.channel(i);
        a.ble   = false;
        memcpy(a.mac, WiFi.BSSID(i), 6);
        lzLista.push_back(a);
      }
    }
    WiFi.scanDelete();
    lzIniciarBle();                    // fase 2: escuta BLE por LZ_BLE_MS
    lzBleAte = millis() + LZ_BLE_MS;
    lzFase = LZ_F_BLE;
  }
  else if (lzFase == LZ_F_BLE) {
    // drena o ring do BLE pra lista (dedup por endereco)
    while (lzBTail != lzBHead) {
      LzBleSight &s = (LzBleSight &)lzBring[lzBTail];
      lzBTail = (lzBTail + 1) % LZ_BRING;
      bool achou = false;
      for (auto &x : lzLista)
        if (x.ble && memcmp(x.mac, s.addr, 6) == 0) { x.rssi = s.rssi; achou = true; break; }
      if (!achou) {
        LzAlvo a;
        a.nome = String(s.nome);
        a.rssi = s.rssi;
        a.canal = 0;
        a.ble = true;
        memcpy(a.mac, s.addr, 6);
        lzLista.push_back(a);
      }
    }
    if ((int32_t)(millis() - lzBleAte) >= 0) {
      lzPararBle();
      WiFi.mode(WIFI_STA);
      WiFi.disconnect();
      std::sort(lzLista.begin(), lzLista.end(),
                [](const LzAlvo &a, const LzAlvo &b) { return a.rssi > b.rssi; });
      if (lzSel >= (int)lzLista.size()) lzSel = max(0, (int)lzLista.size() - 1);
      lzFase = LZ_F_IDLE;
    }
  }
}

// transforma RSSI (-90 dBm longe ... -35 dBm colado) numa escala 0..100
static int lzProx(int rssi) {
  int r = constrain(rssi, -90, -35);
  return map(r, -90, -35, 0, 100);
}

void lzEntrar() {
  esp_wifi_set_promiscuous(false);
  lzPararBle();
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  M5Cardputer.Speaker.begin();        // garante o alto-falante pro bip Geiger
  lzLista.clear();
  lzSel = lzTopo = 0;
  lzModo = LZ_LISTA;
  lzIniciarScan();
}

// entra no modo caca no alvo selecionado, usando o radio certo pro tipo dele.
void lzIniciarCaca() {
  if (lzSel < 0 || lzSel >= (int)lzLista.size()) return;
  LzAlvo &a = lzLista[lzSel];
  memcpy(lzAlvoMac, a.mac, 6);
  lzAlvoBle   = a.ble;
  lzAlvoNome  = a.nome.length() ? a.nome : (a.ble ? macBLE(a.mac) : macStr(a.mac));
  lzAlvoCanal = a.canal;
  lzRssiRaw   = a.rssi;
  lzRssiSuav  = a.rssi;
  lzVisto     = millis();
  lzModo = LZ_CACA;                    // antes de ligar o scan, p/ o callback rotear certo
  if (a.ble) {
    esp_wifi_set_promiscuous(false);
    lzPararBle();
    lzIniciarBle();                    // scan BLE continuo; callback persegue o alvo
  } else {
    lzPararBle();
    WiFi.mode(WIFI_STA);
    WiFi.disconnect();
    delay(30);
    esp_wifi_set_promiscuous(false);
    wifi_promiscuous_filter_t filt;
    filt.filter_mask = WIFI_PROMIS_FILTER_MASK_MGMT | WIFI_PROMIS_FILTER_MASK_DATA;
    esp_wifi_set_promiscuous_filter(&filt);
    esp_wifi_set_promiscuous_rx_cb(&lzSniffer);
    esp_wifi_set_promiscuous(true);
    esp_wifi_set_channel(lzAlvoCanal, WIFI_SECOND_CHAN_NONE);
  }
}

void lzVoltarLista() {
  esp_wifi_set_promiscuous(false);
  lzPararBle();
  lzModo = LZ_LISTA;
  lzIniciarScan();
}

void lzEnter() {
  if (lzModo == LZ_LISTA) lzIniciarCaca();
}

void lzSair() {
  esp_wifi_set_promiscuous(false);
  lzPararBle();
  WiFi.disconnect(true);
  delay(20);
  WiFi.mode(WIFI_STA);
}

void lzTeclado(char c) {
  if (lzModo == LZ_LISTA) {
    if (c == ';') { if (lzSel > 0) lzSel--; }
    else if (c == '.') { if (lzSel < (int)lzLista.size() - 1) lzSel++; }
    else if (c == 'r' || c == 'R') lzIniciarScan();
  }
}

void lzLoop() {
  if (lzModo == LZ_LISTA) {
    lzColetar();
  } else {
    // se faz +3s que nao ouvimos o alvo, trata como "sem sinal"
    int alvo = (millis() - lzVisto < 3000) ? lzRssiRaw : -100;
    lzRssiSuav = (lzRssiSuav * 3 + alvo) / 4.0f;   // media movel: barra estavel
    int prox = lzProx((int)lzRssiSuav);
    if (prox > 2) {
      uint32_t intervalo = map(prox, 0, 100, 1100, 90);
      if (millis() - lzBeep > intervalo) {
        lzBeep = millis();
        M5Cardputer.Speaker.tone(1400 + prox * 12, 35);
      }
    }
  }
}

void lzDesenhar() {
  cv.fillSprite(TFT_BLACK);
  cv.fillRect(0, 0, 240, 16, 0x1082);
  cv.setFont(&fonts::Font2);
  cv.setTextColor(0x07E0);
  cv.setTextDatum(top_left);
  cv.drawString("Localizador", 4, 0);
  desenharBateria();
  mostrarRot();

  if (lzModo == LZ_LISTA) {
    cv.setTextDatum(top_right);
    cv.setTextColor(lzFase != LZ_F_IDLE ? TFT_ORANGE : TFT_LIGHTGREY);
    if (lzFase == LZ_F_WIFI)      cv.drawString("WiFi...", 196, 0);
    else if (lzFase == LZ_F_BLE)  cv.drawString("BLE...", 196, 0);
    else                          cv.drawString(String(lzLista.size()) + " achados", 196, 0);
    cv.setTextDatum(top_left);

    if (lzLista.empty()) {
      cv.setTextColor(TFT_DARKGREY);
      cv.drawString(lzFase != LZ_F_IDLE ? "varrendo WiFi e BLE..." : "nada achado - aperte r", 4, 60);
    } else {
      const int VIS = 6, LH = 18;
      if (lzSel < lzTopo) lzTopo = lzSel;
      if (lzSel >= lzTopo + VIS) lzTopo = lzSel - VIS + 1;
      int y = 20;
      for (int i = lzTopo; i < (int)lzLista.size() && i < lzTopo + VIS; i++) {
        LzAlvo &a = lzLista[i];
        bool sel = (i == lzSel);
        if (sel) cv.fillRect(0, y, 240, LH, 0x2104);
        // etiqueta de tipo: W (ciano) ou B (azul)
        cv.setTextColor(a.ble ? 0x3DFF : 0x07FF);
        cv.drawString(a.ble ? "B" : "W", 5, y + 1);
        // nome
        cv.setTextColor(sel ? TFT_WHITE : TFT_LIGHTGREY);
        cv.drawString(cortar(a.nome, 118), 20, y + 1);
        // rssi a direita, colorido pela forca
        cv.setTextColor(corSinal(a.rssi));
        cv.setTextDatum(top_right);
        cv.drawString(String(a.rssi), 236, y + 1);
        cv.setTextDatum(top_left);
        // coluna menor: fabricante (WiFi) ou "BLE"
        cv.setTextFont(0);
        cv.setTextColor(TFT_DARKGREY);
        cv.drawString(a.ble ? "BLE" : cortar(nsVendor(a.mac), 64), 146, y + 3);
        cv.setFont(&fonts::Font2);
        y += LH;
      }
    }
    cv.setTextFont(0);
    cv.setTextColor(TFT_DARKGREY);
    cv.drawString("; . escolhe   ENTER caca   r varre   ` sai", 4, 128);
    cv.setFont(&fonts::Font2);
  } else {
    // ---- modo CACA: medidor grande de "temperatura" ----
    bool vivo = (millis() - lzVisto < 3000);
    int prox = lzProx((int)lzRssiSuav);

    cv.setTextColor(TFT_WHITE);
    cv.drawString(cortar(String(lzAlvoBle ? "[BLE] " : "[WiFi] ") + lzAlvoNome, 234), 4, 20);

    uint16_t cor = prox > 75 ? TFT_RED : prox > 45 ? TFT_ORANGE : prox > 20 ? TFT_YELLOW : 0x047F;

    int bx = 10, by = 44, bw = 220, bh = 26;
    cv.drawRoundRect(bx, by, bw, bh, 4, TFT_DARKGREY);
    if (vivo) cv.fillRoundRect(bx + 2, by + 2, (bw - 4) * prox / 100, bh - 4, 3, cor);

    const char *temp;
    if (!vivo)          temp = "SEM SINAL";
    else if (prox > 75) temp = "MUITO QUENTE!";
    else if (prox > 45) temp = "QUENTE";
    else if (prox > 20) temp = "MORNO";
    else                temp = "FRIO";
    cv.setTextDatum(middle_center);
    cv.setFont(&fonts::Font4);
    cv.setTextColor(vivo ? cor : TFT_DARKGREY);
    cv.drawString(temp, 120, 92);
    cv.setFont(&fonts::Font2);

    char d[32];
    snprintf(d, sizeof(d), "%d dBm", vivo ? (int)lzRssiSuav : -100);
    cv.setTextColor(TFT_LIGHTGREY);
    cv.setTextDatum(top_center);
    cv.drawString(d, 120, 108);
    cv.setTextDatum(top_left);

    cv.setTextFont(0);
    cv.setTextColor(TFT_DARKGREY);
    cv.drawString("aproxime: o sinal sobe e o bip acelera    ` volta", 4, 128);
    cv.setFont(&fonts::Font2);
  }
  flushTela();
}

// =====================================================================
//  MENU
// =====================================================================

// icone do Radar: circulos concentricos + linha de varredura + blip
void iconeRadar(int cx, int cy, float esc, bool on) {
  int r = (int)(24 * esc);
  if (r < 3) r = 3;
  uint16_t anel = on ? 0x07E0 : COR_ICONE_FRACO;   // verde neon
  uint16_t varr = on ? 0x5FE0 : COR_ICONE_FRACO;   // verde claro (varredura)
  uint16_t blip = on ? 0xF800 : COR_ICONE_FRACO;   // vermelho (alvo)
  cv.drawCircle(cx, cy, r, anel);
  cv.drawCircle(cx, cy, (int)(r * 0.66f), anel);
  cv.drawCircle(cx, cy, (int)(r * 0.33f), anel);
  float ang = -0.6f;
  cv.drawLine(cx, cy, cx + (int)(r * cosf(ang)), cy + (int)(r * sinf(ang)), varr);
  cv.fillCircle(cx + (int)(r * 0.5f), cy - (int)(r * 0.38f), max(1, (int)(2.5f * esc)), blip);
}

// icone do Detector: triangulo de alerta com "!"
void iconeDeauth(int cx, int cy, float esc, bool on) {
  int r = (int)(24 * esc);
  if (r < 3) r = 3;
  int ty = cy - (int)(r * 0.85f);
  int by = cy + (int)(r * 0.70f);
  uint16_t tri = on ? TFT_RED : COR_ICONE_FRACO;
  uint16_t ex = on ? TFT_YELLOW : COR_AREIA;
  cv.fillTriangle(cx, ty, cx - r, by, cx + r, by, tri);
  int exH = (int)(r * 0.50f);
  int exTop = ty + (int)(r * 0.48f);
  int exW = max(2, (int)(3 * esc));
  cv.fillRect(cx - exW / 2, exTop, exW, exH, ex);
  cv.fillCircle(cx, exTop + exH + (int)(3 * esc), max(1, (int)(2 * esc)), ex);
}

// icone do Evil Twin: dois cartoes sobrepostos (clone/gemeo)
void iconeEvilTwin(int cx, int cy, float esc, bool on) {
  int w = (int)(20 * esc), h = (int)(26 * esc);
  int off = (int)(6 * esc);
  int rr = max(1, (int)(3 * esc));
  uint16_t tras = on ? 0xFFE0 : COR_ICONE_FRACO;     // amarelo (combina com a moldura laranja)
  uint16_t frente = on ? 0xFD20 : COR_ICONE_FRACO;   // laranja
  cv.drawRoundRect(cx - w / 2 + off, cy - h / 2 - off, w, h, rr, tras);
  cv.fillRoundRect(cx - w / 2 - off, cy - h / 2 + off, w, h, rr, frente);
}

// icone do Anti-Tracker: mira / crosshair
void iconeTracker(int cx, int cy, float esc, bool on) {
  int r = (int)(22 * esc);
  if (r < 3) r = 3;
  uint16_t ext_c = on ? 0xF800 : COR_ICONE_FRACO;  // vermelho
  uint16_t int_c = on ? 0xFD20 : COR_ICONE_FRACO;  // laranja
  uint16_t cen = on ? 0x07FF : COR_ICONE_FRACO;    // ciano (centro)
  cv.drawCircle(cx, cy, r, ext_c);
  cv.drawCircle(cx, cy, (int)(r * 0.5f), int_c);
  int ext = r + (int)(4 * esc);
  cv.drawFastHLine(cx - ext, cy, 2 * ext, ext_c);
  cv.drawFastVLine(cx, cy - ext, 2 * ext, ext_c);
  cv.fillCircle(cx, cy, max(1, (int)(2.5f * esc)), cen);
}

// icone do Sentinela: casa (telhado + parede + porta)
void iconeSentinela(int cx, int cy, float esc, bool on) {
  int r = (int)(22 * esc);
  if (r < 3) r = 3;
  int teto = cy - r;
  int base = cy - (int)(r * 0.1f);
  uint16_t telh = on ? 0xFB40 : COR_ICONE_FRACO;   // telhado laranja
  uint16_t par = on ? 0x05BF : COR_ICONE_FRACO;    // parede azul (moldura)
  uint16_t porta = on ? 0xFFE0 : COR_ICONE_FRACO;  // porta amarela
  cv.fillTriangle(cx, teto, cx - r, base, cx + r, base, telh);
  int bw = (int)(r * 1.3f), bh = (int)(r * 0.95f);
  cv.fillRect(cx - bw / 2, base, bw, bh, par);
  cv.fillCircle(cx, base + bh / 2, max(1, (int)(3 * esc)), porta);
}

// icone do Chat: dois baloes de fala (um atras, um na frente com reticencias)
void iconeChat(int cx, int cy, float esc, bool on) {
  uint16_t balTras = on ? 0x07E0 : COR_ICONE_FRACO;    // verde neon
  uint16_t balFrente = on ? 0x07FF : COR_ICONE_FRACO;  // ciano
  // balao de tras (menor, deslocado pra cima/direita)
  int w2 = (int)(22 * esc), h2 = (int)(15 * esc);
  cv.fillRoundRect(cx - w2 / 2 + (int)(8 * esc), cy - h2 / 2 - (int)(8 * esc),
                   w2, h2, max(2, (int)(4 * esc)), balTras);
  // balao da frente
  int w = (int)(32 * esc), h = (int)(21 * esc);
  int x = cx - w / 2 - (int)(3 * esc), yb = cy - h / 2 + (int)(2 * esc);
  int rr = max(2, (int)(5 * esc));
  cv.fillRoundRect(x, yb, w, h, rr, balFrente);
  cv.fillTriangle(x + (int)(7 * esc), yb + h - 1,
                  x + (int)(7 * esc), yb + h + (int)(8 * esc),
                  x + (int)(16 * esc), yb + h - 1, balFrente);
  // reticencias no balao da frente
  int py = yb + h / 2;
  int d = max(1, (int)(2 * esc));
  int fcx = x + w / 2;
  for (int k = -1; k <= 1; k++)
    cv.fillCircle(fcx + k * (int)(7 * esc), py, d, TFT_BLACK);   // reticencias escuras sobre o balao
}

// icone do Scanner de Rede: uma lupa
void iconeScanner(int cx, int cy, float esc, bool on) {
  uint16_t cor = on ? TFT_GREENYELLOW : COR_ICONE_FRACO;
  int r = (int)(13 * esc);
  if (r < 3) r = 3;
  int ox = cx - (int)(5 * esc), oy = cy - (int)(5 * esc);
  cv.drawCircle(ox, oy, r, cor);
  cv.drawCircle(ox, oy, r - 1, cor);
  int hx = ox + (int)(r * 0.7f), hy = oy + (int)(r * 0.7f);
  int ex = cx + (int)(16 * esc), ey = cy + (int)(16 * esc);
  for (int o = -1; o <= 1; o++) cv.drawLine(hx + o, hy, ex + o, ey, cor);
}

// icone do DNS Resolver: um globo com meridianos
void iconeDns(int cx, int cy, float esc, bool on) {
  uint16_t cor = on ? TFT_CYAN : COR_ICONE_FRACO;
  int r = (int)(20 * esc);
  if (r < 4) r = 4;
  cv.drawCircle(cx, cy, r, cor);
  cv.drawLine(cx - r, cy, cx + r, cy, cor);               // equador
  cv.drawEllipse(cx, cy, (int)(r * 0.45f), r, cor);       // meridiano central
  cv.drawEllipse(cx, cy, r, (int)(r * 0.45f), cor);       // paralelo
}

// icone do OTA: seta para baixo entrando numa bandeja (download)
void iconeOta(int cx, int cy, float esc, bool on) {
  uint16_t cor = on ? TFT_WHITE : COR_ICONE_FRACO;
  int s = (int)(18 * esc);
  if (s < 4) s = 4;
  cv.drawLine(cx, cy - s, cx, cy + (int)(s * 0.3f), cor);          // haste
  cv.drawLine(cx, cy + (int)(s * 0.3f), cx - (int)(s * 0.5f), cy - (int)(s * 0.2f), cor);  // seta esq
  cv.drawLine(cx, cy + (int)(s * 0.3f), cx + (int)(s * 0.5f), cy - (int)(s * 0.2f), cor);  // seta dir
  cv.drawLine(cx - s, cy + (int)(s * 0.6f), cx - s, cy + s, cor);  // bandeja esq
  cv.drawLine(cx - s, cy + s, cx + s, cy + s, cor);                // base
  cv.drawLine(cx + s, cy + (int)(s * 0.6f), cx + s, cy + s, cor);  // bandeja dir
}

// icone da IA: cabeca de robo com antena
void iconeIa(int cx, int cy, float esc, bool on) {
  uint16_t cor = on ? 0xF81F : COR_ICONE_FRACO;          // magenta
  uint16_t olho = on ? 0x07FF : COR_ICONE_FRACO;         // ciano
  int w = (int)(16 * esc), h = (int)(14 * esc);
  if (w < 5) w = 5;
  if (h < 4) h = 4;
  int ar = (int)(3 * esc); if (ar < 1) ar = 1;
  cv.drawLine(cx, cy - h - (int)(6 * esc), cx, cy - h, cor);        // haste antena
  cv.fillCircle(cx, cy - h - (int)(6 * esc), ar, cor);             // bolinha antena
  cv.drawRoundRect(cx - w, cy - h, 2 * w, 2 * h + (int)(2 * esc), (int)(4 * esc), cor);  // cabeca
  int ex = (int)(6 * esc), ey = (int)(2 * esc), er = (int)(3 * esc);
  if (er < 2) er = 2;
  cv.fillCircle(cx - ex, cy - ey, er, olho);                       // olho esq
  cv.fillCircle(cx + ex, cy - ey, er, olho);                       // olho dir
  cv.drawLine(cx - (int)(5 * esc), cy + (int)(6 * esc), cx + (int)(5 * esc), cy + (int)(6 * esc), cor);  // boca
}

// icone dos Logs: uma folha com linhas (registro)
void iconeLogs(int cx, int cy, float esc, bool on) {
  uint16_t cor = on ? 0x057F : COR_ICONE_FRACO;   // azul
  int w = (int)(14 * esc), h = (int)(18 * esc);
  if (w < 5) w = 5;
  if (h < 6) h = 6;
  cv.drawRect(cx - w, cy - h, 2 * w, 2 * h, cor);              // folha
  int yl = cy - h + (int)(5 * esc);
  int passo = (int)(5 * esc); if (passo < 3) passo = 3;
  for (int k = 0; k < 3; k++) {                               // linhas de texto
    cv.drawLine(cx - w + (int)(4 * esc), yl, cx + w - (int)(4 * esc), yl, cor);
    yl += passo;
  }
}

// icone do Desligar: simbolo de power (circulo aberto no topo + risco)
void iconeOff(int cx, int cy, float esc, bool on) {
  uint16_t cor = on ? 0xF800 : COR_ICONE_FRACO;   // vermelho
  int r = (int)(13 * esc);
  if (r < 5) r = 5;
  for (int a = -70; a <= 250; a += 12) {            // arco com abertura no topo
    float r1 = a * 3.14159f / 180.0f;
    float r2 = (a + 12) * 3.14159f / 180.0f;
    cv.drawLine(cx + (int)(cosf(r1) * r), cy + (int)(sinf(r1) * r),
                cx + (int)(cosf(r2) * r), cy + (int)(sinf(r2) * r), cor);
  }
  cv.drawLine(cx, cy - r - (int)(2 * esc), cx, cy - (int)(2 * esc), cor);        // risco vertical
  cv.drawLine(cx - 1, cy - r - (int)(2 * esc), cx - 1, cy - (int)(2 * esc), cor);
}

// icone do Painel Web: um celular
void iconePainel(int cx, int cy, float esc, bool on) {
  uint16_t cor = on ? 0x3DFF : COR_ICONE_FRACO;
  int w = (int)(9 * esc), h = (int)(15 * esc);
  if (w < 4) w = 4;
  if (h < 7) h = 7;
  cv.drawRoundRect(cx - w, cy - h, 2 * w, 2 * h, (int)(3 * esc), cor);              // corpo
  cv.drawLine(cx - w + 2, cy - h + (int)(4 * esc), cx + w - 2, cy - h + (int)(4 * esc), cor);  // topo tela
  cv.drawLine(cx - w + 2, cy + h - (int)(5 * esc), cx + w - 2, cy + h - (int)(5 * esc), cor);  // base tela
  int br = (int)(1.5 * esc); if (br < 1) br = 1;
  cv.fillCircle(cx, cy + h - (int)(2 * esc), br, cor);                              // botao home
}

// icone da Blindagem: um escudo com check
void iconeBlinda(int cx, int cy, float esc, bool on) {
  uint16_t cor = on ? 0x05BF : COR_ICONE_FRACO;
  int w = (int)(10 * esc), h = (int)(12 * esc);
  if (w < 4) w = 4;
  if (h < 6) h = 6;
  cv.drawLine(cx - w, cy - h, cx + w, cy - h, cor);     // topo
  cv.drawLine(cx - w, cy - h, cx - w, cy, cor);         // lado esq
  cv.drawLine(cx + w, cy - h, cx + w, cy, cor);         // lado dir
  cv.drawLine(cx - w, cy, cx, cy + h, cor);             // ponta esq
  cv.drawLine(cx + w, cy, cx, cy + h, cor);             // ponta dir
  cv.drawLine(cx - (int)(4 * esc), cy - (int)(1 * esc), cx - (int)(1 * esc), cy + (int)(3 * esc), cor);  // check /
  cv.drawLine(cx - (int)(1 * esc), cy + (int)(3 * esc), cx + (int)(5 * esc), cy - (int)(4 * esc), cor);  // check \\.
}

// icone da Vigia de Alvos: uma mira (alvo)
void iconeVigia(int cx, int cy, float esc, bool on) {
  uint16_t cor = on ? 0xFD20 : COR_ICONE_FRACO;
  int r = (int)(11 * esc);
  if (r < 5) r = 5;
  cv.drawCircle(cx, cy, r, cor);
  cv.drawCircle(cx, cy, r / 2, cor);
  cv.drawLine(cx - r - (int)(2 * esc), cy, cx + r + (int)(2 * esc), cy, cor);
  cv.drawLine(cx, cy - r - (int)(2 * esc), cx, cy + r + (int)(2 * esc), cor);
  cv.fillCircle(cx, cy, (int)(1.5 * esc) >= 1 ? (int)(1.5 * esc) : 1, cor);
}

// icone do Terminal: um monitor com o prompt >_
void iconeTerminal(int cx, int cy, float esc, bool on) {
  uint16_t cor = on ? TFT_GREEN : COR_ICONE_FRACO;
  int w = (int)(24 * esc), h = (int)(18 * esc);
  if (w < 5) w = 5;
  cv.drawRect(cx - w, cy - h, 2 * w, 2 * h, cor);
  int px = cx - w + (int)(7 * esc), py = cy;
  cv.drawLine(px, py - (int)(6 * esc), px + (int)(6 * esc), py, cor);   // > topo
  cv.drawLine(px + (int)(6 * esc), py, px, py + (int)(6 * esc), cor);   // > base
  cv.drawLine(px + (int)(9 * esc), py + (int)(6 * esc), px + (int)(18 * esc), py + (int)(6 * esc), cor);  // cursor _
}

// icone do QR Code: 3 finders + alguns modulos
void iconeQr(int cx, int cy, float esc, bool on) {
  uint16_t cor = on ? TFT_WHITE : COR_ICONE_FRACO;
  int s = (int)(20 * esc);
  if (s < 6) s = 6;
  int u = s / 3;
  if (u < 2) u = 2;
  int fx[3] = {cx - s, cx + s - 2 * u, cx - s};
  int fy[3] = {cy - s, cy - s, cy + s - 2 * u};
  for (int i = 0; i < 3; i++) {
    cv.drawRect(fx[i], fy[i], 2 * u, 2 * u, cor);
    cv.fillRect(fx[i] + u / 2, fy[i] + u / 2, u, u, cor);
  }
  cv.fillRect(cx, cy, u, u, cor);
  cv.fillRect(cx + s - u, cy + s - u, u, u, cor);
  cv.fillRect(cx + u, cy - u, u / 2, u / 2, cor);
}

// icone do Detector de Audio: barras de equalizador
void iconeAudio(int cx, int cy, float esc, bool on) {
  uint16_t cor = on ? 0x07FF : COR_ICONE_FRACO;   // ciano
  int bw = max(2, (int)(4 * esc));
  int gap = max(1, (int)(3 * esc));
  const int hs[5] = {12, 24, 16, 28, 14};
  int totalW = 5 * bw + 4 * gap;
  int x = cx - totalW / 2;
  for (int i = 0; i < 5; i++) {
    int hh = (int)(hs[i] * esc);
    if (hh < 2) hh = 2;
    cv.fillRect(x, cy - hh / 2, bw, hh, cor);
    x += bw + gap;
  }
}

// icone do Modem de Audio: uma onda senoidal (sinal/som)
void iconeModem(int cx, int cy, float esc, bool on) {
  uint16_t cor = on ? 0xFFE0 : COR_ICONE_FRACO;   // amarelo
  int amp = (int)(8 * esc);
  int span = (int)(24 * esc);
  if (span < 6) span = 6;
  int prevx = cx - span / 2, prevy = cy;
  for (int i = 1; i <= span; i++) {
    float a = (float)i / span * 6.2831853f * 2.0f;  // 2 ciclos
    int x = cx - span / 2 + i;
    int yv = cy - (int)(sinf(a) * amp);
    cv.drawLine(prevx, prevy, x, yv, cor);
    prevx = x; prevy = yv;
  }
}

// icone do Localizador: uma lupa com barrinhas de sinal dentro (buscar sinal)
void iconeLocaliz(int cx, int cy, float esc, bool on) {
  uint16_t cor = on ? 0x07E0 : COR_ICONE_FRACO;   // verde
  int r = (int)(10 * esc);
  if (r < 4) r = 4;
  int ox = cx - (int)(3 * esc), oy = cy - (int)(3 * esc);
  cv.drawCircle(ox, oy, r, cor);
  cv.drawCircle(ox, oy, r - 1, cor);
  // cabo da lupa
  int hx = ox + (int)(r * 0.7f), hy = oy + (int)(r * 0.7f);
  int ex = cx + (int)(13 * esc), ey = cy + (int)(13 * esc);
  for (int o = -1; o <= 1; o++) cv.drawLine(hx + o, hy, ex, ey, cor);
  // barrinhas de sinal dentro da lente
  int bx = ox - (int)(4 * esc), by = oy + (int)(3 * esc);
  for (int k = 0; k < 3; k++) {
    int bh = (int)((3 + k * 2) * esc);
    cv.fillRect(bx + k * (int)(3 * esc), by - bh, (int)(2 * esc), bh, cor);
  }
}

// cor neon da moldura de cada ferramenta (indice = item do menu)
static const uint16_t corNeon[MENU_N] = {
  0x07E0,  // Radar        - verde
  0x3DFF,  // Deauth       - azul claro
  0xFD20,  // Evil Twin    - laranja
  0x05BF,  // Anti-Tracker - azul
  0x05BF,  // Sentinela    - azul
  0x07E0,  // Chat         - verde
  0x3DFF,  // Scanner      - azul claro
  0x07FF,  // DNS          - ciano
  0x07E0,  // Terminal     - verde
  0xFFE0,  // QR Code      - amarelo
  0xF81F,  // IA           - magenta
  0x057F,  // Logs         - azul
  0x3DFF,  // Painel Web   - azul claro
  0xFD20,  // Vigia        - laranja
  0x05BF,  // Blindagem    - ciano
  0xFFFF,  // OTA          - branco
  0x07FF,  // Audio        - ciano
  0xFFE0,  // Modem        - amarelo
  0x07E0,  // Localizador  - verde
  0xF800,  // Desligar     - vermelho
};

// moldura octogonal estilo HUD (contorno em neon)
void desenharOctagono(int cx, int cy, int r, uint16_t cor) {
  int c = (int)(r * 0.4f);
  int px[8] = {cx - r + c, cx + r - c, cx + r, cx + r, cx + r - c, cx - r + c, cx - r, cx - r};
  int py[8] = {cy - r, cy - r, cy - r + c, cy + r - c, cy + r, cy + r, cy + r - c, cy - r + c};
  for (int k = 0; k < 8; k++)
    cv.drawLine(px[k], py[k], px[(k + 1) % 8], py[(k + 1) % 8], cor);
}

// ================= DESKTOP (tela inicial estilo SO) =================
// nomes curtos p/ caber embaixo de cada icone na grade
static const char *deskNome[MENU_N] = {
  "Radar","Deauth","E.Twin","Track","Sentin","Chat","Scanner","DNS",
  "Term","QR","IA","Logs","Painel","Vigia","Blinda","OTA","Audio","Modem","Localiz","Sair"
};

#define DESK_COLS 5
#define DESK_ROWS 2
#define DESK_PP   (DESK_COLS * DESK_ROWS)   // 10 icones por pagina

// chama o icone certo pela posicao (reaproveita os icones do carrossel)
void deskIcone(int i, int cx, int cy, float esc, bool on) {
  switch (i) {
    case 0:  iconeRadar(cx, cy, esc, on); break;
    case 1:  iconeDeauth(cx, cy, esc, on); break;
    case 2:  iconeEvilTwin(cx, cy, esc, on); break;
    case 3:  iconeTracker(cx, cy, esc, on); break;
    case 4:  iconeSentinela(cx, cy, esc, on); break;
    case 5:  iconeChat(cx, cy, esc, on); break;
    case 6:  iconeScanner(cx, cy, esc, on); break;
    case 7:  iconeDns(cx, cy, esc, on); break;
    case 8:  iconeTerminal(cx, cy, esc, on); break;
    case 9:  iconeQr(cx, cy, esc, on); break;
    case 10: iconeIa(cx, cy, esc, on); break;
    case 11: iconeLogs(cx, cy, esc, on); break;
    case 12: iconePainel(cx, cy, esc, on); break;
    case 13: iconeVigia(cx, cy, esc, on); break;
    case 14: iconeBlinda(cx, cy, esc, on); break;
    case 15: iconeOta(cx, cy, esc, on); break;
    case 16: iconeAudio(cx, cy, esc, on); break;
    case 17: iconeModem(cx, cy, esc, on); break;
    case 18: iconeLocaliz(cx, cy, esc, on); break;
    default: iconeOff(cx, cy, esc, on); break;
  }
}

// papel de parede desenhado na hora (degrade + grade HUD) - barato de RAM
void deskFundo() {
  for (int y = 0; y < 135; y++) {
    int t = y * 255 / 135;
    uint16_t cor = cv.color565(4, 6 + t / 20, 14 + t / 12);   // azul escuro -> quase preto
    cv.drawFastHLine(0, y, 240, cor);
  }
  uint16_t grid = cv.color565(14, 24, 38);                    // grade bem fraca
  for (int x = 0; x <= 240; x += 24) cv.drawFastVLine(x, 0, 119, grid);
  for (int y = 0; y <= 119; y += 24) cv.drawFastHLine(0, y, 240, grid);
  // marca d'agua: escudo leve no centro
  uint16_t sc = cv.color565(20, 34, 50);
  int ex = 120, ey = 56, ew = 26, eh = 34;
  cv.drawLine(ex - ew, ey - eh / 2, ex + ew, ey - eh / 2, sc);
  cv.drawLine(ex - ew, ey - eh / 2, ex - ew, ey + 2, sc);
  cv.drawLine(ex + ew, ey - eh / 2, ex + ew, ey + 2, sc);
  cv.drawLine(ex - ew, ey + 2, ex, ey + eh / 2, sc);
  cv.drawLine(ex + ew, ey + 2, ex, ey + eh / 2, sc);
}

// barra de tarefas (nome + relogio de uptime + bateria)
void deskTaskbar() {
  int ty = 119;
  cv.fillRect(0, ty, 240, 16, cv.color565(10, 16, 28));
  cv.drawFastHLine(0, ty, 240, cv.color565(30, 90, 130));     // linha neon no topo
  cv.fillTriangle(6, ty + 3, 12, ty + 3, 9, ty + 13, TFT_CYAN);   // escudo mini
  cv.setTextFont(0);
  cv.setTextColor(TFT_CYAN);
  cv.setTextDatum(middle_left);
  cv.drawString("Cardputer Tools", 18, ty + 8);
  uint32_t s = millis() / 1000;                               // uptime (igual AdvanceOS)
  char rel[12];
  snprintf(rel, sizeof(rel), "%lu:%02lu:%02lu",
           (unsigned long)(s / 3600), (unsigned long)((s / 60) % 60), (unsigned long)(s % 60));
  cv.setTextColor(TFT_LIGHTGREY);
  cv.setTextDatum(middle_right);
  cv.drawString(rel, 196, ty + 8);
  int bat = M5Cardputer.Power.getBatteryLevel();
  if (bat >= 0) {
    cv.drawRect(216, ty + 4, 16, 8, TFT_LIGHTGREY);
    cv.fillRect(232, ty + 6, 2, 4, TFT_LIGHTGREY);
    int w = map(constrain(bat, 0, 100), 0, 100, 0, 14);
    cv.fillRect(217, ty + 5, w, 6, bat > 20 ? TFT_GREEN : TFT_RED);
  }
}

void menuDesenhar() {
  deskFundo();

  int nPag = (MENU_N + DESK_PP - 1) / DESK_PP;
  int pag = deskSel / DESK_PP;
  int base = pag * DESK_PP;
  const int cellW = 48;                  // 240 / 5 colunas
  const int rowY[DESK_ROWS] = {36, 86};  // centro vertical de cada linha

  for (int s = base; s < base + DESK_PP && s < MENU_N; s++) {
    int idx = s - base;
    int col = idx % DESK_COLS, row = idx / DESK_COLS;
    int cx = col * cellW + cellW / 2;
    int cy = rowY[row];
    bool on = (s == deskSel);

    if (on) {                            // realce atras do icone selecionado
      uint16_t cor = corNeon[s];
      cv.fillRoundRect(cx - 22, cy - 22, 44, 42, 6, (cor >> 3) & 0x18E3);
      cv.drawRoundRect(cx - 22, cy - 22, 44, 42, 6, cor);
    }
    deskIcone(s, cx, cy - 4, 0.60f, on);

    cv.setTextFont(0);
    cv.setTextColor(on ? TFT_WHITE : cv.color565(150, 160, 180));
    cv.setTextDatum(middle_center);
    cv.drawString(deskNome[s], cx, cy + 15);
  }

  for (int p = 0; p < nPag; p++)         // indicador de pagina
    cv.fillCircle(120 - (nPag - 1) * 5 + p * 10, 112, 2, p == pag ? TFT_WHITE : TFT_DARKGREY);

  deskTaskbar();
  cv.setTextDatum(top_left);
  cv.setFont(&fonts::Font2);
  flushTela();
}

void menuTeclado(char c) {
  // navegacao em grade: setas movem o icone selecionado
  if (c == ',') { if (deskSel > 0) deskSel--; }                             // esquerda
  else if (c == '/') { if (deskSel < MENU_N - 1) deskSel++; }               // direita
  else if (c == ';') { if (deskSel - DESK_COLS >= 0) deskSel -= DESK_COLS; }   // cima
  else if (c == '.') { if (deskSel + DESK_COLS < MENU_N) deskSel += DESK_COLS; } // baixo
}

void abrir(int item) {
  // as ferramentas de WiFi precisam do radio livre, entao desligam o ESP-NOW
  if (item == 0) { espNowDesligar(); tela = RADAR; rdEntrar(); }
  else if (item == 1) { espNowDesligar(); tela = DEAUTH; dxEntrar(); }
  else if (item == 2) { espNowDesligar(); tela = ETWIN; etEntrar(); }
  else if (item == 3) { espNowDesligar(); tela = BTRACK; btEntrar(); }
  else if (item == 4) { espNowDesligar(); tela = SENT; snEntrar(); }
  else if (item == 5) { tela = CHAT; chEntrar(); }
  else if (item == 6) { espNowDesligar(); tela = NETSCAN; nsEntrar(); }
  else if (item == 7) { espNowDesligar(); tela = DNSR; dnEntrar(); }
  else if (item == 8) { espNowDesligar(); tela = TERM; termEntrar(); }
  else if (item == 9) { espNowDesligar(); tela = QRCODE; qrEntrar(); }
  else if (item == 10) { espNowDesligar(); tela = IA; iaEntrar(); }
  else if (item == 11) { tela = LOGS; logsEntrar(); }   // passivo: mantem a escuta ESP-NOW
  else if (item == 12) { espNowDesligar(); tela = PAINEL; pnEntrar(); }
  else if (item == 13) { espNowDesligar(); tela = VIGIA; vgEntrar(); }
  else if (item == 14) { espNowDesligar(); tela = BLINDA; blEntrar(); }
  else if (item == 15) { espNowDesligar(); tela = OTAUP; otEntrar(); }
  else if (item == 16) { espNowLigar(); tela = DAUDIO; daEntrar(); }
  else if (item == 17) { espNowDesligar(); tela = MODEM; moEntrar(); }
  else if (item == 18) { espNowDesligar(); tela = LOCAL; lzEntrar(); }
  else { espNowDesligar(); offSel = 0; tela = SHUTD; offDesenhar(); }
}

void voltarMenu() {
  if (tela == DEAUTH) dxSair();
  else if (tela == BTRACK) btSair();
  else if (tela == SENT) snSair();
  else if (tela == CHAT) chSair();
  else if (tela == NETSCAN) nsSair();
  else if (tela == DNSR) dnSair();
  else if (tela == TERM) termSair();
  else if (tela == QRCODE) qrSair();
  else if (tela == IA) iaSair();
  else if (tela == PAINEL) pnSair();
  else if (tela == VIGIA) vgSair();
  else if (tela == BLINDA) blSair();
  else if (tela == OTAUP) otSair();
  else if (tela == DAUDIO) daSair();
  else if (tela == MODEM) moSair();
  else if (tela == LOCAL) lzSair();
  tela = MENU;
  espNowLigar();   // de volta ao menu, religa a escuta do ESP-NOW
}

// =====================================================================
//  TECLADO GERAL + SETUP/LOOP
// =====================================================================

void tratarTeclado() {
  if (!M5Cardputer.Keyboard.isChange() || !M5Cardputer.Keyboard.isPressed()) return;

  // qualquer tecla reseta o timer; se estava em descanso, so acorda (ignora a tecla)
  ultimoInput = millis();
  if (descanso) { descanso = false; return; }

  auto st = M5Cardputer.Keyboard.keysState();

  // TAB: troca a vista do detector
  if (st.tab && tela == DEAUTH) { dxVista = (dxVista == CANAIS) ? LISTA : CANAIS; return; }

  // DEL apaga texto no Sentinela (senha) e no Chat
  if (st.del && tela == SENT && snEstado == SN_SENHA) { snDel(); return; }
  if (st.del && tela == CHAT) { chDel(); return; }
  if (st.del && tela == MODEM) { moDel(); return; }
  if (st.del && tela == DNSR) { dnDel(); return; }
  if (st.del && tela == TERM) { termDel(); return; }
  if (st.tab && tela == TERM) { termTab(); return; }
  if (st.del && tela == QRCODE) { qrDel(); return; }
  if (st.del && tela == IA) { iaDel(); return; }
  if (st.del && tela == LOGS) { logsDel(); return; }

  // ENTER
  if (st.enter) {
    if (tela == MENU) abrir(menuSelAtual());
    else if (tela == RADAR) {
      if (!rdRedes.empty()) rdDetalhe = !rdDetalhe;
    }
    else if (tela == ETWIN) {
      if (!etSusp.empty()) etDetalhe = !etDetalhe;
    }
    else if (tela == SENT) snEnter();
    else if (tela == CHAT) chEnviar();
    else if (tela == NETSCAN) nsEnter();
    else if (tela == DNSR) dnResolver();
    else if (tela == TERM) termEnter();
    else if (tela == QRCODE) qrEnter();
    else if (tela == IA) iaPerguntar();
    else if (tela == VIGIA) vgToggle();
    else if (tela == MODEM) moEnviarAtual();
    else if (tela == LOCAL) lzEnter();
    else if (tela == SHUTD) { if (offSel == 1) reiniciarSistema(); else desligarAgora(); }
    return;
  }

  for (char c : st.word) {
    // no chat, as teclas sao digitacao (` volta ao menu)
    if (tela == CHAT) {
      if (c == '`') voltarMenu();
      else chChar(c);
      continue;
    }
    if (tela == MODEM) {
      if (c == '`') voltarMenu();
      else if (c == '[') { MO_LIMIAR *= 0.75f; if (MO_LIMIAR < 1.0e6f) MO_LIMIAR = 1.0e6f; }  // desce a barra (+ sensivel)
      else if (c == ']') { MO_LIMIAR *= 1.33f; }                                               // sobe a barra (- sensivel)
      else moChar(c);
      continue;
    }
    if (tela == LOCAL) {
      if (c == '`') { if (lzModo == LZ_CACA) lzVoltarLista(); else voltarMenu(); }
      else lzTeclado(c);
      continue;
    }
    if (tela == DNSR) {
      if (c == '`') voltarMenu();
      else dnChar(c);
      continue;
    }
    if (tela == TERM) {
      if (c == '`') voltarMenu();
      else termChar(c);
      continue;
    }
    if (tela == QRCODE) {
      if (c == '`') voltarMenu();
      else qrChar(c);
      continue;
    }
    if (tela == IA) {
      if (c == '`') voltarMenu();
      else iaChar(c);
      continue;
    }
    if (tela == LOGS) {
      if (c == '`') voltarMenu();
      else logsTeclado(c);
      continue;
    }
    if (tela == SHUTD) {
      if (c == '`') voltarMenu();
      else if (c == ';' || c == '.' || c == ',' || c == '/') offSel = !offSel;   // alterna opcao
      continue;
    }
    if (tela == PAINEL) {
      if (c == '`') voltarMenu();     // controle e pelo navegador; aqui so sai
      continue;
    }
    if (tela == VIGIA) {
      if (c == '`') voltarMenu();
      else vgTeclado(c);
      continue;
    }
    if (tela == BLINDA) {
      if (c == '`') voltarMenu();
      else blTeclado(c);
      continue;
    }
    if (tela == DAUDIO) {
      if (c == '`') voltarMenu();
      else daTeclado(c);
      continue;
    }
    // na tela de senha do Sentinela, as teclas sao digitacao
    if (tela == SENT && snEstado == SN_SENHA) {
      if (c == '`') snEstado = SN_ESCOLHER;   // cancela e volta a escolher a rede
      else snChar(c);
      continue;
    }
    // g gira a tela em qualquer lugar
    if (c == 'g' || c == 'G') {
      rotacao = (rotacao + 1) % 4;
      M5Cardputer.Display.setRotation(rotacao);
      M5Cardputer.Display.fillScreen(TFT_BLACK);
      mostrarRotAte = millis() + 3000;
      continue;
    }
    // ` (tecla ESC) volta ao menu
    if (c == '`') {
      if (tela != MENU) voltarMenu();
      continue;
    }
    if (tela == MENU) menuTeclado(c);
    else if (tela == RADAR) rdTeclado(c);
    else if (tela == DEAUTH) dxTeclado(c);
    else if (tela == ETWIN) etTeclado(c);
    else if (tela == BTRACK) btTeclado(c);
    else if (tela == SENT) snTeclado(c);
    else if (tela == NETSCAN) nsTeclado(c);
    // CHAT ja tratado no inicio do laco
  }
}

// --- relogio analogico (ponteiros) ---
void ponteiro(int cx, int cy, float ang, int comp, int cauda, int esp, uint16_t cor) {
  float a = ang * 0.0174533f;          // graus -> rad
  float dx = sinf(a), dy = -cosf(a);
  float px = -dy, py = dx;             // vetor perpendicular (espessura)
  int x1 = cx + (int)(dx * comp), y1 = cy + (int)(dy * comp);
  int x0 = cx - (int)(dx * cauda), y0 = cy - (int)(dy * cauda);
  for (int e = -esp; e <= esp; e++)
    cv.drawLine(x0 + (int)(px * e), y0 + (int)(py * e),
                x1 + (int)(px * e), y1 + (int)(py * e), cor);
}

void desenharDescanso() {
  cv.fillSprite(TFT_BLACK);
  struct tm ti;
  bool ok = getLocalTime(&ti, 5) && (ti.tm_year + 1900) >= 2024;

  const int cx = 120, cy = 60, R = 55;

  // mostrador
  cv.fillCircle(cx, cy, R, 0x10A2);          // fundo azul-escuro
  cv.drawCircle(cx, cy, R, TFT_WHITE);
  cv.drawCircle(cx, cy, R - 1, 0xAD55);
  cv.drawCircle(cx, cy, R - 7, 0x3186);

  // marcas: horas (traco) e minutos (pontinho)
  for (int i = 0; i < 60; i++) {
    float a = i * 6 * 0.0174533f;
    float sx = sinf(a), sy = -cosf(a);
    if (i % 5 == 0) {
      int r1 = R - 13, r2 = R - 4;
      cv.drawLine(cx + (int)(sx * r1), cy + (int)(sy * r1),
                  cx + (int)(sx * r2), cy + (int)(sy * r2), TFT_CYAN);
      cv.drawLine(cx + (int)(sx * r1) + 1, cy + (int)(sy * r1),
                  cx + (int)(sx * r2) + 1, cy + (int)(sy * r2), TFT_CYAN);
    } else {
      cv.fillCircle(cx + (int)(sx * (R - 5)), cy + (int)(sy * (R - 5)), 1, 0x8410);
    }
  }

  // numeros 12 / 3 / 6 / 9
  cv.setFont(&fonts::Font2);
  cv.setTextColor(TFT_WHITE);
  cv.setTextDatum(middle_center);
  cv.drawString("12", cx, cy - R + 15);
  cv.drawString("6", cx, cy + R - 14);
  cv.drawString("3", cx + R - 13, cy);
  cv.drawString("9", cx - R + 13, cy);

  if (ok) {
    float angH = (ti.tm_hour % 12) * 30 + ti.tm_min * 0.5f;
    float angM = ti.tm_min * 6 + ti.tm_sec * 0.1f;
    float angS = ti.tm_sec * 6;
    ponteiro(cx, cy, angH, R - 30, 9, 1, TFT_WHITE);   // hora (curto/grosso)
    ponteiro(cx, cy, angM, R - 16, 11, 1, TFT_WHITE);  // minuto (longo)
    ponteiro(cx, cy, angS, R - 12, 15, 0, TFT_RED);    // segundo (fino/vermelho)
    cv.fillCircle(cx, cy, 3, TFT_RED);
    cv.fillCircle(cx, cy, 1, TFT_WHITE);

    const char *dias[] = {"Dom", "Seg", "Ter", "Qua", "Qui", "Sex", "Sab"};
    char data[16];
    strftime(data, sizeof(data), "%d/%m/%Y", &ti);
    cv.setTextColor(TFT_CYAN);
    cv.setTextDatum(middle_center);
    cv.drawString(String(dias[ti.tm_wday]) + "  " + data, 120, 126);
  } else {
    cv.fillCircle(cx, cy, 3, TFT_DARKGREY);
    cv.setTextColor(TFT_DARKGREY);
    cv.setTextDatum(middle_center);
    cv.drawString("abra o Sentinela p/ ajustar", 120, 126);
  }
  cv.setTextDatum(top_left);
  flushTela();
}

// --- apresentacao inicial (boot splash com imagem de fundo) ---
// se as cores da imagem sairem estranhas, troque true por false abaixo
#define SPLASH_SWAP true

// texto com contorno preto p/ ficar legivel sobre a imagem
void textoContorno(const char *s, int x, int y, uint16_t cor, const lgfx::IFont *fnt) {
  cv.setFont(fnt);
  cv.setTextDatum(middle_center);
  cv.setTextColor(TFT_BLACK);
  for (int dx = -2; dx <= 2; dx++)
    for (int dy = -1; dy <= 1; dy++)
      if (dx || dy) cv.drawString(s, x + dx, y + dy);
  cv.setTextColor(cor);
  cv.drawString(s, x, y);
}

void splashInicial() {
  const char *titulo = "Hand Tools";
  int n = strlen(titulo);
  char buf[20];

  cv.setSwapBytes(SPLASH_SWAP);

  // 1) texto surge letra por letra sobre a imagem
  for (int i = 1; i <= n; i++) {
    cv.pushImage(0, 0, 240, 135, splashImg);
    strncpy(buf, titulo, i);
    buf[i] = 0;
    textoContorno(buf, 120, 26, TFT_CYAN, &fonts::Font4);
    flushTela();
    if (buf[i - 1] != ' ') M5Cardputer.Speaker.tone(1600, 7);
    delay(75);
  }
  delay(200);

  // 2) pulso de brilho no titulo + indicativo embaixo
  for (int p = 0; p < 20; p++) {
    cv.pushImage(0, 0, 240, 135, splashImg);
    int g = 150 + (int)(100 * sinf(p * 0.45f));
    textoContorno(titulo, 120, 26, cv.color565(0, g, 255), &fonts::Font4);
    textoContorno("PU2RMM", 120, 122, 0xFD20, &fonts::Font2);
    flushTela();
    delay(45);
  }

  cv.setSwapBytes(false);
  cv.setTextDatum(top_left);

  M5Cardputer.Speaker.tone(1200, 80);
  delay(110);
  M5Cardputer.Speaker.tone(1800, 130);
  delay(500);
}

void setup() {
  auto cfg = M5.config();
  M5Cardputer.begin(cfg, true);
  M5Cardputer.Display.setRotation(rotacao);
  M5Cardputer.Display.setBrightness(100);
  M5Cardputer.Speaker.setVolume(140);

  cv.setColorDepth(16);
  cv.createSprite(240, 135);
  cv.setFont(&fonts::Font2);

#ifdef TELA_EXTERNA
  // libera as travas de pino que o modo Desligar deixou no sono (tela BLUE TEAM),
  // senao a tela externa nao reinicia direito ao acordar
  gpio_hold_dis(GPIO_NUM_3);
  gpio_hold_dis(GPIO_NUM_5);
  gpio_deep_sleep_hold_dis();
  telaExt.init();
  telaExt.setRotation(1);          // 320x240 deitada
  telaExt.fillScreen(TFT_BLACK);
#endif

  splashInicial();

  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  delay(100);

  // se ja tem rede salva, conecta rapido so para acertar o relogio e ja desconecta
  // (deixa o WiFi livre para as varreduras do Radar/Sentinela/Evil Twin)
  prefs.begin("cfg", true);
  String ss = prefs.getString("ssid", "");
  String pw = prefs.getString("pass", "");
  prefs.end();
  if (ss.length()) {
    configTime(-3 * 3600, 0, "pool.ntp.org", "time.google.com");
    WiFi.begin(ss.c_str(), pw.c_str());
    uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - t0 < 5000) delay(100);
    if (WiFi.status() == WL_CONNECTED) { struct tm ti; getLocalTime(&ti, 3000); }
    WiFi.disconnect(true);
    delay(50);
    WiFi.mode(WIFI_STA);
  }
  WiFi.setAutoReconnect(false);   // nada de reconexao automatica atrapalhando o scan

  ultimoInput = millis();
  logCarregar();   // carrega o historico de eventos salvo na NVM
  espNowLigar();   // ja comeca escutando o ESP-NOW no menu
}

void loop() {
  M5Cardputer.update();
  tratarTeclado();

  if (tela == RADAR) rdLoop();
  else if (tela == DEAUTH) dxLoop();
  else if (tela == ETWIN) etLoop();
  else if (tela == BTRACK) btLoop();
  else if (tela == SENT) snLoop();
  else if (tela == CHAT) chLoop();
  else if (tela == NETSCAN) nsLoop();
  else if (tela == DNSR) dnLoop();
  else if (tela == TERM) termLoop();
  else if (tela == IA) iaLoop();
  else if (tela == PAINEL) pnLoop();
  else if (tela == VIGIA) vgLoop();
  else if (tela == BLINDA) blLoop();
  else if (tela == OTAUP) otLoop();
  else if (tela == DAUDIO) daLoop();
  else if (tela == MODEM) moLoop();
  else if (tela == LOCAL) lzLoop();

  // ESP-NOW escuta por baixo (menu e chat); mensagem nova acorda e abre o chat
  if (chIniciado) {
    bool chegou = (chT != chH);
    chProcessar();
    if (chegou && (descanso || tela != CHAT) && tela != PAINEL) {
      descanso = false;
      if (tela != CHAT) { tela = CHAT; chInput = ""; }
      ultimoInput = millis();
    }
  }

  // entra em descanso apos inatividade (as ferramentas continuam rodando por baixo)
  if (!descanso && millis() - ultimoInput > DESCANSO_MS) descanso = true;

  if (millis() - ultimoDesenho > 60) {
    ultimoDesenho = millis();
    if (descanso) {
      desenharDescanso();
    } else if (tela == MENU) menuDesenhar();
    else if (tela == RADAR) rdDesenhar();
    else if (tela == DEAUTH) dxDesenhar();
    else if (tela == ETWIN) etDesenhar();
    else if (tela == BTRACK) btDesenhar();
    else if (tela == SENT) snDesenhar();
    else if (tela == CHAT) chDesenhar();
    else if (tela == NETSCAN) nsDesenhar();
    else if (tela == DNSR) dnDesenhar();
    else if (tela == TERM) termDesenhar();
    else if (tela == QRCODE) qrDesenhar();
    else if (tela == IA) iaDesenhar();
    else if (tela == LOGS) logsDesenhar();
    else if (tela == PAINEL) pnDesenhar();
    else if (tela == VIGIA) vgDesenhar();
    else if (tela == BLINDA) blDesenhar();
    else if (tela == DAUDIO) daDesenhar();
    else if (tela == MODEM) moDesenhar();
    else if (tela == LOCAL) lzDesenhar();
    else if (tela == SHUTD) offDesenhar();
    else otDesenhar();
  }
}
