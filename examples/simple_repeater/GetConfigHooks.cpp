// `get config [page]` (L24-72): every setting the config check reads, in one answer, so a check
// over the mesh asks once instead of 28 times (lou-lib docs/get-config.md). The command, the line
// and its pages are lou-lib's (GetConfig.h); this fills them from the node's own settings on each
// request and keeps nothing. What the build lacks stays as louConfigInit() left it: empty.
// NO_FORK_GET_CONFIG leaves it out of a board whose flash it does not fit: `get config` is then
// answered `??: config`, as by a build that never had it, and the check reads one setting at a time.
#include "MyMesh.h"
#include <helpers/GetConfig.h>

#ifndef NO_FORK_GET_CONFIG

bool Fork::handleGetConfigCommand(const char* command, char* reply) {
  const int page = louConfigCommand(command);
  if (page == LOU_CONFIG_CMD_NONE) return false;
  const NodePrefs& p = _mesh._prefs;
  RegionMap& map = _mesh.region_map;

  // Scratch for one answer, refilled on every request: the wildcard, then the map in its order.
  static LouConfigRegion regions[MAX_REGION_ENTRIES + 1];
  const RegionEntry* home = map.getHomeRegion();
  const RegionEntry* dflt = map.getDefaultRegion();
  int n = 0;
  for (int i = -1; i < map.getCount() && n < MAX_REGION_ENTRIES + 1; i++) {
    const RegionEntry* r = i < 0 ? map.getRoot() : map.getByIdx(i);
    regions[n].name = r->isWildcard() ? "*" : (r->name[0] == '#' ? r->name + 1 : r->name);   // as `region` shows it
    regions[n].floods = (r->flags & REGION_DENY_FLOOD) == 0;
    regions[n].home = r == home;
    regions[n].dflt = r == dflt;
    n++;
  }

  LouConfig c;
  louConfigInit(c);
  c.board = board.getManufacturerName();
  c.name = p.node_name;
  c.lat = p.node_lat;
  c.lon = p.node_lon;
  c.regions = regions;
  c.n_regions = n;
  c.freq_mhz = p.freq;
  c.bw_khz = p.bw;
  c.sf = p.sf;
  c.cr = p.cr;
  c.tx = p.tx_power_dbm;
  c.af = p.airtime_factor;
  c.flood_max_unscoped = p.flood_max_unscoped;
  c.flood_advert_interval_h = p.flood_advert_interval;
  c.advert_interval_min = (int32_t)p.advert_interval * 2;   // stored in units of 2 minutes
  c.rx_gain = p.rx_boosted_gain ? 1 : 0;
  c.path_hash_mode = (int8_t)p.path_hash_mode;
  c.loop_detect = (int8_t)p.loop_detect;
  c.owner_info = p.owner_info;
#ifdef WITH_AUTO_SCOPE
  c.beacon_min = _as_beacon_mins;
#endif
#ifdef WITH_MQTT_COMMAND
  c.cmd = _mqtt_control.isEnabled() ? 1 : 0;
  c.cmd_key = _mqtt_control.pubkey()[0] != 0 ? 1 : 0;   // whether one is set, never the key
#ifdef WITH_MQTT_BRIDGE
  const uint8_t relay = _mqtt_control.relayMode();
  c.relay = relay == MQTTCTRL_RELAY_OFF ? 0 : relay == MQTTCTRL_RELAY_ANY ? 2 : 1;
#endif
#endif
#ifdef WITH_MQTT_BRIDGE
  static_assert(MAX_MQTT_SLOTS == LOU_CONFIG_SLOTS, "get config carries six MQTT slots");
  const MQTTPrefs* mqtt = _mesh._cli.getObserverPrefs();
  const char* slots[LOU_CONFIG_SLOTS];
  for (int i = 0; i < LOU_CONFIG_SLOTS; i++) slots[i] = mqtt->mqtt_slot_preset[i];
  c.iata = mqtt->mqtt_iata;
  c.slots = slots;
#endif
  louConfigAnswer(c, page, reply, LOU_CONFIG_PAGE_BYTES + 1);
  return true;
}
#endif
