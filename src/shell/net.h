#pragma once
#include "context.h"
#include "../proto/payloads.h"

namespace ls {

// Stamp src/msgid/chan on f, encrypt if the channel is keyed, and transmit via
// LoRaService. Returns false if the duty governor blocks it. Frames forwarded by
// the mesh relay bypass this (they keep their original src/msgid) and go straight
// to LoRaService::sendFrame.
bool netSend(Frame& f, bool urgent = false);

Frame makeText(uint16_t dst, const char* text, bool wantAck = false);

// Send a text message of up to TEXT_MAX chars: Squeeze-compressed when that
// helps, then split across FLAG_FRAGMENT frames if it still exceeds one frame.
// Prefer this over makeText+netSend for anything user-composed.
bool netSendText(uint16_t dst, const char* text, bool wantAck = false);
Frame makeAck(uint16_t dst, uint16_t ackId);
Frame makeBeacon(const Position& p);
Frame makeAlert(uint8_t code, const char* label);
Frame makeNodeInfo();
Frame makePing(uint16_t dst, uint16_t seq);
Frame makePong(uint16_t dst, uint16_t seq, int16_t rssi, int8_t snr);
Frame makeWaypoint(const Waypoint& w);
Frame makeTimeSync(uint32_t unix, uint8_t source);
Frame makeDistress(const Position& p, uint8_t battPct);
Frame makeCountdown(uint32_t unix, uint8_t code);

// Execute a fired Reflex rule action (beep / send canned text / alert / beacon).
void runRuleAction(const RuleAction& a);

// Connect to the stored WiFi network, fetch UTC via SNTP, and adopt it into the
// Clock as an NTP source (a GPS-less time fallback). Blocks up to ~13 s; returns
// true on success. WiFi is turned off again afterward.
bool ntpSyncViaWifi();

// Re-derive the channel key when the rotation epoch advances. No-op when
// rotation is off, when the channel has no key, or when UTC is unknown — a node
// without time must not guess an epoch and lock itself out of its own channel.
// Returns true when the key actually changed.
bool applyKeyRotation();

// Broadcast INTO the Meshtastic public channel (Direction B): momentarily retune to
// the Meshtastic preset, transmit an encrypted Text/Position, then restore our radio
// config. Shared by the MeshTX app and the BLE bridge. Returns false on encode/TX
// failure (or, for position, no GPS fix).
bool meshtasticSendText(const char* text);
bool meshtasticSendPosition();

// Announce ourselves as a named Meshtastic node (portnum NODEINFO). Without this
// we show up in everyone's node list — and on the map — as a bare "!xxxxxxxx".
// Names come from ctx.meshCfg, falling back to our own callsign.
bool meshtasticSendNodeInfo();

// The long/short names actually used on the air, after those fallbacks.
void meshtasticNames(char* longOut, size_t longCap, char* shortOut, size_t shortCap);

} // namespace ls
