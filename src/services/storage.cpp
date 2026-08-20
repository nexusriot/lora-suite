#include "storage.h"
#include <Arduino.h>
#include <Preferences.h>
#include <SPI.h>
#include <SD.h>
#include <cstdlib>
#include <cstring>
#include "ff.h"          // bundled FatFs — f_mkfs() for a real card format
#include "../proto/bmp.h"
#include "../hal/pins.h"
#include "../hal/spi_bus.h"
#include "blackbox.h"
#include "../shell/context.h"

namespace ls {

static Preferences s_prefs;

void Storage::begin() {
  s_prefs.begin("lorasuite", false);
}

void Storage::loadIdentity(uint16_t& addr, char* name, uint8_t nameCap) {
  addr = (uint16_t)s_prefs.getUShort("addr", 0);
  String n = s_prefs.getString("name", "node");
  std::strncpy(name, n.c_str(), nameCap - 1);
  name[nameCap - 1] = 0;
}

void Storage::saveIdentity(uint16_t addr, const char* name) {
  s_prefs.putUShort("addr", addr);
  s_prefs.putString("name", name);
}

static void keyFor(char* buf, const char* base, uint8_t slot) {
  snprintf(buf, 16, "%s%u", base, (unsigned)slot);
}

bool Storage::loadProfile(uint8_t slot, RadioCfg& cfg, char* psk, uint8_t pskCap) {
  char k[16];
  keyFor(k, "cfg", slot);
  size_t got = s_prefs.getBytes(k, &cfg, sizeof(cfg));
  keyFor(k, "psk", slot);
  String p = s_prefs.getString(k, "");
  std::strncpy(psk, p.c_str(), pskCap - 1);
  psk[pskCap - 1] = 0;
  return got == sizeof(cfg);
}

void Storage::saveProfile(uint8_t slot, const RadioCfg& cfg, const char* psk) {
  char k[16];
  keyFor(k, "cfg", slot);
  s_prefs.putBytes(k, &cfg, sizeof(cfg));
  keyFor(k, "psk", slot);
  s_prefs.putString(k, psk ? psk : "");
}

uint8_t Storage::activeSlot() { return (uint8_t)s_prefs.getUChar("slot", 0); }
void Storage::setActiveSlot(uint8_t slot) { s_prefs.putUChar("slot", slot); }

bool Storage::loadRoster(Roster& r) {
  size_t sz = s_prefs.getBytesLength("roster");
  if (sz == 0) return false;
  static uint8_t buf[2560];
  if (sz > sizeof(buf)) return false;
  s_prefs.getBytes("roster", buf, sz);
  return r.deserialize(buf, sz);
}

void Storage::saveRoster(const Roster& r) {
  static uint8_t buf[2560];
  size_t n = r.serialize(buf, sizeof(buf));
  if (n) s_prefs.putBytes("roster", buf, n);
}

bool Storage::loadRules(RuleEngine& r) {
  size_t sz = s_prefs.getBytesLength("rules");
  if (sz == 0) return false;
  uint8_t buf[256];
  if (sz > sizeof(buf)) return false;
  s_prefs.getBytes("rules", buf, sz);
  return r.deserialize(buf, sz);
}

void Storage::saveRules(const RuleEngine& r) {
  uint8_t buf[256];
  size_t n = r.serialize(buf, sizeof(buf));
  if (n) s_prefs.putBytes("rules", buf, n);
}

bool Storage::loadMeshImport(MeshOverlay& mesh, uint32_t now) {
  if (!sd_) return false;
  static uint8_t buf[8192];
  int n = readFile("/mesh/import.csv", buf, sizeof(buf) - 1);
  if (n < 0) return false;
  buf[n] = 0;
  mesh.ingestCsv((const char*)buf, (size_t)n, now);
  return true;
}

bool Storage::loadMeshCfg(MeshtasticCfg& cfg) {
  if (s_prefs.getBytesLength("meshcfg") != sizeof(MeshtasticCfg)) return false;
  MeshtasticCfg tmp;
  if (s_prefs.getBytes("meshcfg", &tmp, sizeof(tmp)) != sizeof(tmp)) return false;
  cfg = tmp;
  return true;
}

void Storage::saveMeshCfg(const MeshtasticCfg& cfg) {
  s_prefs.putBytes("meshcfg", &cfg, sizeof(cfg));
}

void Storage::loadSettings(uint8_t& brightness, uint8_t& volume) {
  brightness = (uint8_t)s_prefs.getUChar("bright", 26);   // 10% default
  volume = (uint8_t)s_prefs.getUChar("vol", 200);
}

void Storage::saveSettings(uint8_t brightness, uint8_t volume) {
  s_prefs.putUChar("bright", brightness);
  s_prefs.putUChar("vol", volume);
}

bool Storage::loadUplink(uplink::Config& cfg) {
  if (s_prefs.getBytesLength("uplink") != sizeof(uplink::Config)) return false;
  uplink::Config tmp;
  if (s_prefs.getBytes("uplink", &tmp, sizeof(tmp)) != sizeof(tmp)) return false;
  cfg = tmp;
  return true;
}

void Storage::saveUplink(const uplink::Config& cfg) {
  s_prefs.putBytes("uplink", &cfg, sizeof(cfg));
}

void Storage::loadWifi(char* ssid, uint8_t ssidCap, char* pass, uint8_t passCap) {
  String s = s_prefs.getString("wssid", "");
  std::strncpy(ssid, s.c_str(), ssidCap - 1); ssid[ssidCap - 1] = 0;
  String p = s_prefs.getString("wpass", "");
  std::strncpy(pass, p.c_str(), passCap - 1); pass[passCap - 1] = 0;
}

void Storage::saveWifi(const char* ssid, const char* pass) {
  s_prefs.putString("wssid", ssid ? ssid : "");
  s_prefs.putString("wpass", pass ? pass : "");
}

bool Storage::loadCrashLog(CrashLog& log) {
  size_t sz = s_prefs.getBytesLength("crashes");
  if (sz == 0) return false;
  uint8_t buf[256];
  if (sz > sizeof(buf)) return false;
  s_prefs.getBytes("crashes", buf, sz);
  return log.deserialize(buf, sz);
}

void Storage::saveCrashLog(const CrashLog& log) {
  uint8_t buf[256];
  size_t n = log.serialize(buf, sizeof(buf));
  if (n) s_prefs.putBytes("crashes", buf, n);
}

uint16_t Storage::loadKeyRotation() { return (uint16_t)s_prefs.getUShort("keyrot", 0); }
void Storage::saveKeyRotation(uint16_t minutes) { s_prefs.putUShort("keyrot", minutes); }

bool Storage::loadFavorites(AppIndex& ix) {
  size_t sz = s_prefs.getBytesLength("favs");
  if (sz == 0) return false;
  uint8_t buf[256];
  if (sz > sizeof(buf)) return false;
  s_prefs.getBytes("favs", buf, sz);
  return ix.deserializeFavorites(buf, sz);
}

void Storage::saveFavorites(const AppIndex& ix) {
  uint8_t buf[256];
  size_t n = ix.serializeFavorites(buf, sizeof(buf));
  if (n) s_prefs.putBytes("favs", buf, n);
}

// Gather everything that makes this node *this node* — minus its address.
//
// The address is deliberately excluded: cloning it would put two nodes with the
// same identity on the air, which is the one mistake a provisioning feature must
// not make easy. The receiving device keeps its own address and takes the rest.
static ConfigBundle s_bundle;                       // 4 KB: far too big for the stack
static uint8_t s_cfgFile[ConfigBundle::CAP];        // shared: export and import never overlap

bool Storage::exportConfig(const char* path) {
  if (!sd_) return false;

  ConfigBundle& b = s_bundle;
  b.clear();
  b.add(CFG_MESHCFG, &ctx.meshCfg, sizeof(MeshtasticCfg));
  b.add(CFG_RADIO, &ctx.cfg, sizeof(RadioCfg));

  char psk[24] = {0};
  RadioCfg tmp;
  loadProfile(activeSlot(), tmp, psk, sizeof(psk));
  if (psk[0]) b.add(CFG_PSK, psk, (uint16_t)std::strlen(psk));

  static uint8_t scratch[2560];
  size_t n = ctx.roster.serialize(scratch, sizeof(scratch));
  if (n) b.add(CFG_ROSTER, scratch, (uint16_t)n);
  n = ctx.rules.serialize(scratch, 256);
  if (n) b.add(CFG_RULES, scratch, (uint16_t)n);
  n = ctx.irCodes.serialize(scratch, 256);
  if (n) b.add(CFG_IRCODES, scratch, (uint16_t)n);

  size_t total = b.serialize(s_cfgFile, sizeof(s_cfgFile));
  if (!total) return false;

  SpiBus::Guard g;
  File f = SD.open(path, FILE_WRITE);
  if (!f) return false;
  size_t wrote = f.write(s_cfgFile, total);
  f.close();
  return wrote == total;
}

bool Storage::importConfig(const char* path) {
  int n = readFile(path, s_cfgFile, sizeof(s_cfgFile));
  if (n <= 0) return false;

  ConfigBundle& b = s_bundle;
  if (!b.deserialize(s_cfgFile, (size_t)n)) return false;   // rejected whole if corrupt

  uint16_t len = 0;
  if (const uint8_t* d = b.find(CFG_MESHCFG, len)) {
    if (len == sizeof(MeshtasticCfg)) {
      std::memcpy(&ctx.meshCfg, d, len);
      saveMeshCfg(ctx.meshCfg);
    }
  }
  if (const uint8_t* d = b.find(CFG_RADIO, len)) {
    if (len == sizeof(RadioCfg)) std::memcpy(&ctx.cfg, d, len);
  }
  char psk[24] = {0};
  if (const uint8_t* d = b.find(CFG_PSK, len)) {
    if (len < sizeof(psk)) { std::memcpy(psk, d, len); psk[len] = 0; }
  }
  saveProfile(activeSlot(), ctx.cfg, psk);
  ctx.channel.setPSK(psk[0] ? psk : nullptr);

  if (const uint8_t* d = b.find(CFG_ROSTER, len)) {
    if (ctx.roster.deserialize(d, len)) saveRoster(ctx.roster);
  }
  if (const uint8_t* d = b.find(CFG_RULES, len)) {
    if (ctx.rules.deserialize(d, len)) saveRules(ctx.rules);
  }
  if (const uint8_t* d = b.find(CFG_IRCODES, len)) {
    if (ctx.irCodes.deserialize(d, len)) saveIrCodes(ctx.irCodes);
  }
  return true;
}

bool Storage::loadIrCodes(IrCodeSet& s) {
  size_t sz = s_prefs.getBytesLength("ircodes");
  if (sz == 0) return false;
  uint8_t buf[256];
  if (sz > sizeof(buf)) return false;
  s_prefs.getBytes("ircodes", buf, sz);
  return s.deserialize(buf, sz);
}

void Storage::saveIrCodes(const IrCodeSet& s) {
  uint8_t buf[256];
  size_t n = s.serialize(buf, sizeof(buf));
  if (n) s_prefs.putBytes("ircodes", buf, n);
}

bool Storage::writeBmp(const char* path, const uint16_t* px, uint32_t w, uint32_t h) {
  if (!sd_ || !px) return false;
  SpiBus::Guard g;
  SD.mkdir("/shots");
  File f = SD.open(path, FILE_WRITE);
  if (!f) return false;

  uint8_t hdr[BMP_HEADER_LEN];
  bmpHeader(hdr, w, h);
  f.write(hdr, BMP_HEADER_LEN);

  // BMP rows run bottom-up, so walk the framebuffer backwards.
  uint8_t row[bmpRowBytes(240)];
  size_t rowLen = bmpRowBytes(w);
  if (rowLen > sizeof(row)) { f.close(); return false; }
  for (int32_t y = (int32_t)h - 1; y >= 0; y--) {
    bmpRow565(px + (size_t)y * w, w, row);
    f.write(row, rowLen);
  }
  f.close();
  return true;
}

bool Storage::nextShotPath(char* out, size_t cap) {
  if (!sd_) return false;
  SpiBus::Guard g;
  SD.mkdir("/shots");
  for (int i = 0; i < 1000; i++) {
    snprintf(out, cap, "/shots/%03d.bmp", i);
    if (!SD.exists(out)) return true;
  }
  return false;
}

int Storage::readFile(const char* path, uint8_t* buf, int cap) {
  if (!sd_) return -1;
  SpiBus::Guard g;
  File f = SD.open(path, FILE_READ);
  if (!f) return -1;
  int n = f.read(buf, cap);
  f.close();
  return n;
}

int Storage::readTail(const char* path, uint8_t* buf, int cap) {
  if (!sd_) return -1;
  SpiBus::Guard g;
  File f = SD.open(path, FILE_READ);
  if (!f) return -1;
  size_t sz = f.size();
  if ((int)sz > cap) f.seek(sz - cap);
  int n = f.read(buf, cap);
  f.close();
  return n;
}

bool Storage::sdBegin() {
  SpiBus::Guard g;
  sd_ = SD.begin(pins::SD_CS, SPI, 20000000);
  return sd_;
}

bool Storage::sdFormat() {
  SpiBus::Guard g;
  // f_mkfs drives the card through the SD library's registered FatFs diskio, so the
  // card must be initialized first (SD.begin registers drive "0:" — the only volume
  // this firmware uses). FM_ANY = FAT/FAT32 with an MBR partition (exFAT is disabled
  // in the framework's ffconf, so large cards land on FAT32) — the layout PCs expect.
  if (!sd_) {
    sd_ = SD.begin(pins::SD_CS, SPI, 20000000);
    if (!sd_) return false;
  }
  BYTE* work = (BYTE*)malloc(FF_MAX_SS);
  if (!work) return false;
  // f_mkfs on a large card runs for seconds with no way to feed the watchdog from
  // inside it, so supervision is suspended for exactly this call rather than the
  // timeout being raised for everything.
  blackbox::pause();
  FRESULT res = f_mkfs("0:", FM_ANY, 0, work, FF_MAX_SS);
  blackbox::resume();
  free(work);

  // The old mount is stale after mkfs — cycle it so the fresh filesystem is live.
  SD.end();
  sd_ = SD.begin(pins::SD_CS, SPI, 20000000);
  return res == FR_OK;
}

bool Storage::appendLine(const char* path, const char* line) {
  if (!sd_) return false;
  SpiBus::Guard g;
  File f = SD.open(path, FILE_APPEND);
  if (!f) return false;
  f.println(line);
  f.close();
  return true;
}

} // namespace ls
