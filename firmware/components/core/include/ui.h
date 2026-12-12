#pragma once

// User-facing strings and the setup page are selected at compile time. No
// private file is included unless the builder explicitly supplies its path.
#ifdef GB_CUSTOM_UI
#include "gb_overlay.h"
#else
#define GB_LANGUAGE "en"
#define GB_STARTING "STARTING"
#define GB_CLOCK_SYNC "SYNC CLOCK"
#define GB_WIFI "WI-FI"
#define GB_RETRY "RETRYING"
#define GB_AUDIO "AUDIO"
#define GB_AUDIO_FAILED "AUDIO ERROR"
#define GB_NETWORK_FAILED "NETWORK ERROR"
#define GB_LOW_MEMORY "LOW MEMORY"
#define GB_STORAGE_FAILED "SAVE FAILED"
#define GB_PAIR "PAIR CODE"
#define GB_SETUP_SSID "GROM-SETUP"
#define GB_WIFI_JOIN "JOIN WI-FI"
#define GB_WIFI_KEY "PASSWORD"
#define GB_WIFI_ADDRESS "OPEN PAGE"
#define GB_PORTAL_TITLE "Connect Grom"
#define GB_PORTAL_TIP "Choose a Wi-Fi network and enter the HTTPS address of your board server."
#define GB_PORTAL_SSID "Wi-Fi name"
#define GB_PORTAL_PASSWORD "Wi-Fi password"
#define GB_PORTAL_OTA "Server address"
#define GB_PORTAL_SAVE "Connect"
#define GB_PORTAL_BAD "Invalid request"
#define GB_PORTAL_CHECK "Check the network and HTTPS /xiaozhi/ota/ URL"
#define GB_PORTAL_FAILED "Could not save your settings"
#define GB_PORTAL_SAVED "Saved. The board is restarting."
#define GB_PORTAL_OFFLINE "Connection lost. Check the board display."
#endif

extern const char gb_setup_page[];
