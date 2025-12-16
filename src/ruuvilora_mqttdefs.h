#ifndef RUUVILORAMQTTDEFS
#define RUUVILORAMQTTDEFS

#define mqttenabled		"1"
#define mqttserver		"mosquitto"
#define mqttport		"1883"
#define mqtttimeout		"60"
#define mqttretain		"true"
#define mqttqos			"1"

#define mqttstatustopic     "kotola/lampotilat/status"
#define mqttdebugtopic      "kotola/lampotilat/debug"
#define mqttcommandtopic    "kotola/lampotilat/cmd"

#define mqttclientname  "kotola_ruuvi_receiver"

#define serialterminator    "\r"


#endif