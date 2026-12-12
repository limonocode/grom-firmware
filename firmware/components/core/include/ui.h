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
#define GB_PORTAL_TIP "Use 2.4 GHz Wi-Fi. The board checks the connection before saving. Setup can take a minute."
#define GB_PORTAL_PICK "Save Wi-Fi to"
#define GB_PORTAL_FIRST "Network 1"
#define GB_PORTAL_SECOND "Network 2"
#define GB_PORTAL_REPLACE "Replace the selected network? Your server and pairing will stay the same."
#define GB_PORTAL_CHOOSE "Choose a network to replace"
#define GB_PORTAL_WAIT "Checking connection..."
#define GB_PORTAL_DUPLICATE "This name belongs to the other network. Select that network to change its password."
#define GB_PORTAL_SSID "Wi-Fi name"
#define GB_PORTAL_PASSWORD "Wi-Fi password"
#define GB_PORTAL_OTA "Server URL (first setup only)"
#define GB_PORTAL_SAVE "Check and save"
#define GB_PORTAL_BAD "Invalid request"
#define GB_PORTAL_CHECK "Check the network, password and, on first setup, the HTTPS URL ending in /xiaozhi/ota/."
#define GB_PORTAL_SAVED "Watch the display. The board will save the network if the check passes."
#define GB_PORTAL_OFFLINE "Connection lost. Check the board display."
#define GB_SETUP_SAVED "WI-FI SAVED"
#define GB_SETUP_REJECTED "NOT SAVED"
#define GB_SETUP_VERIFY "CHECKING WI-FI"
#endif

extern const char gb_setup_page[];

#ifndef GB_SERVER_CHECK
#define GB_SERVER_CHECK "CHECKING SERVER"
#define GB_SERVER_FAILED "SERVER ERROR"
#define GB_HTTPS_FAILED "HTTPS FAILED"
#define GB_CLOCK_FAILED "NO CLOCK SYNC"
#define GB_WIFI_NOT_FOUND "NETWORK NOT FOUND"
#define GB_WIFI_AUTH "WI-FI LOGIN ERROR"
#define GB_WIFI_TIMEOUT "NO WI-FI"
#define GB_WIFI_NO_IP "NO IP ADDRESS"
#define GB_SETUP_HINT "BOOT 4 S"
#define GB_STANDBY_TITLE "WAKE WITH"
#define GB_STANDBY_HINT "BOOT"
#define GB_STANDBY_ABORT "SLEEP CANCELLED"
#endif

#ifndef GB_LABEL_LOCAL
#define GB_LABEL_LOCAL "GROM"
#define GB_LABEL_ARMED "WAKE ENABLED"
#define GB_LABEL_LEARN "TEACH: + AND -"
#define GB_LABEL_FIRST "SAY A PHRASE"
#define GB_LABEL_SECOND "REPEAT IT"
#define GB_LABEL_DONE "SAVED"
#define GB_LABEL_FAIL "TRY AGAIN"
#define GB_LABEL_OFF "BUTTON ONLY"
#define GB_LABEL_VOLUME "VOLUME"
#define GB_LABEL_TALK "TALK"
#endif
