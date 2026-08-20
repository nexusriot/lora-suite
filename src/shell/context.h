#pragma once
#include <cstdint>
#include "../proto/frame.h"
#include "../proto/airtime.h"
#include "../proto/nodetable.h"
#include "../proto/meshoverlay.h"
#include "../proto/meshtastic.h"
#include "../proto/roster.h"
#include "../proto/rules.h"
#include "../proto/ircodes.h"
#include "../proto/powerpolicy.h"
#include "../proto/crashlog.h"
#include "../crypto/channel.h"
#include "archive_log.h"

namespace ls {

class LoRaService;
class GpsService;
class Storage;
class Clock;

// PowerState now lives in proto/powerpolicy.h with the plan table it selects.
enum PresenceState : uint8_t { PRES_AVAIL = 0, PRES_BUSY = 1, PRES_ENROUTE = 2, PRES_REST = 3 };

// Shared state every app reads and writes. One global instance (ctx) is wired
// up in main.cpp; apps never construct services themselves.
struct Context {
  LoRaService* lora  = nullptr;
  GpsService*  gps   = nullptr;
  Storage*     store = nullptr;
  Clock*       clock = nullptr;

  NodeTable   nodes;
  MeshOverlay mesh;       // foreign Meshtastic nodes (imported snapshot / OTA scan)
  MeshtasticCfg meshCfg;  // which Meshtastic network we speak to (MeshCfg app)
  Roster     roster;      // durable name<->address contacts
  ArchiveLog archive;     // pending message lines to persist (drained by Archive)
  RuleEngine rules;       // Reflex automation rules
  IrCodeSet  irCodes;     // user-editable IR remote codes (NVS, phone-editable)
  CrashLog   crashes;     // Blackbox: how previous runs ended
  Channel    channel;     // active channel (id + optional key)
  RadioCfg   cfg;         // active radio profile

  PowerState power    = PWR_BALANCED;   // set by Reactor
  uint8_t    presence = PRES_AVAIL;     // own availability, broadcast via the Pulse TLV
  uint8_t    timeSource = 0;            // 0 none, 1 mesh, 2 GPS, 3 NTP
  uint16_t   unread   = 0;              // undismissed incoming messages/alerts

  // Cross-app navigation intent (consumed once in the main loop): an app sets
  // navRequest to a target app's callsign to switch to it, optionally handing
  // off a peer address (e.g. Fleet -> Courier "message this node").
  const char* navRequest = nullptr;
  uint16_t    pendingPeer = ADDR_BROADCAST;

  // Countdown — a Chronos-anchored synchronized timer (absolute UTC fire time).
  uint32_t cdTarget = 0;   // 0 = none
  uint8_t  cdCode   = 0;
  uint16_t cdFrom   = 0;
  bool     cdFired  = false;
  bool       pulseEnabled = true;       // append health TLV to outbound frames
  uint32_t   lastHealthMs = 0;
  uint32_t   healthPeriodMs = 120000;   // min gap between piggybacked health TLVs

  bool     gatewayOn = false;           // Gateway app: uplink heard frames over USB-CDC
  uint32_t gatewaySent = 0;

  uint16_t myAddr    = 0; // this node's short address
  char     callName[12] = "node";
  // Channel PSK kept in RAM so the key can be re-derived when the rotation epoch
  // advances, and the rotation period (minutes; 0 = off, the default).
  char     psk[24] = {0};
  uint16_t keyRotMin = 0;
  uint32_t keyEpoch = 0;

  uint16_t nextMsgId = 1;
  bool     relayOn   = true;
  uint8_t  relayHops = DEFAULT_HOP;
  uint32_t relayForwarded = 0;
  uint32_t rxCount = 0;
  uint32_t lastRxMs = 0;

  uint16_t allocMsgId() {
    uint16_t id = nextMsgId++;
    if (nextMsgId == 0) nextMsgId = 1;   // never hand out 0
    return id;
  }
};

extern Context ctx;

} // namespace ls
