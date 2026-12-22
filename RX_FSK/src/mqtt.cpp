#include <Arduino.h>
#include <time.h>

#include "mqtt.h"
#include "JsonUtil.h"
#include "Display.h"      /* gpsPos */
#include "VersionInfo.h"
#include "Uplink.h"      /* stationCallsign() */

/* defined in RX_FSK.ino */
extern unsigned long totalFrames;
#include <WiFi.h>
#include <AsyncMqttClient.h>
#include <ESPmDNS.h>
#include "RS41.h"
#include "DFM.h"   /* enum DFMSubtype, dfmSubtypeLong[] */



static char buffer[21];
void MQTT::init(const char* host, uint16_t port, const char* id, const char *username, const char *password, const char *prefix)
{
    WiFi.hostByName(host, this->ip);
    this->port = port;
    this->username = username;
    this->password = password;
    this->prefix = prefix;
    
    Serial.println("[MQTT] pubsub client");
    mqttClient.setServer(ip, port);
    snprintf(buffer, 20, "%s%04d", id, (int)random(0, 1000));
    buffer[20] = 0;
    mqttClient.setClientId(buffer);
    if (strlen(password) > 0) {
        mqttClient.setCredentials(username, password);
    }
}


/* Gateway heartbeat, byte-compatible with the OpenWXSDR status topic:
 * {"gateway_id":..,"online":true,"last_seen":..,"receiver":..,"antenna":..,
 *  "lat":..,"lon":..,"total_frames":..,"active_sondes":..,"hardware":..,
 *  "active":..,"version":..}
 * Published retained on <prefix>status, replacing the old <prefix>uptime. */
const char *MQTT::gatewayId()
{
    /* One name for the station, set on the Station tab. This used to be dug
       out of the last path element of the topic prefix, which meant the
       payload's gateway_id and the topic could disagree the moment either
       was edited. */
    return stationCallsign();
}

/* <prefix><callsign>/<leaf>. The separators are added here rather than being
   left to the configured prefix: without them the heartbeat went out on
   "OPENWXTTGO/DL2MF-7status", a sibling of the station's own tree instead of
   a child of it. checkConfig() already guarantees a trailing '/' on the
   prefix; this is belt and braces for a prefix set some other way. */
void MQTT::buildTopic(char *buf, size_t len, const char *leaf)
{
    const char *p = this->prefix ? this->prefix : "";
    int n = strlen(p);
    const char *sep = (n == 0 || p[n-1] == '/' || p[n-1] == ':') ? "" : "/";
    snprintf(buf, len, "%s%s%s/%s", p, sep, gatewayId(), leaf);
}

void MQTT::publishStatus()
{
    const char *gwid = gatewayId();
    mqttClient.connect(); // ensure we've got connection

    /* position: the GPS fix when the station is set to use it, otherwise the
       configured location. A receiver that sits on a roof has a GPS for the
       clock, not for its own position, and a marginal fix would otherwise
       walk the station marker around the map. */
    double lat = sonde.config.rxlat, lon = sonde.config.rxlon;
    if (sonde.config.rxgps && gpsPos.valid) { lat = gpsPos.lat; lon = gpsPos.lon; }

    /* channels that are currently decoding */
    int activeSondes = 0;
    for (int i = 0; i < sonde.config.maxsonde; i++) {
        SondeInfo *si = &sonde.sondeList[i];
        if (si->active && si->lastState == 1 && si->d.validID) activeSondes++;
    }

    const char *antenna = "";
#if FEATURE_OPENWX
    antenna = sonde.config.openwx.antenna;
#elif FEATURE_SONDEHUB
    antenna = sonde.config.sondehub.antenna;
#endif
    if (*antenna == 0) antenna = "Unknown";

    char jgw[80], jrx[64], jant[96], jhw[128], jver[96];
    char version[96];
    snprintf(version, sizeof(version), "%s %s", version_name, version_id);

    char payload[640];
    int n = snprintf(payload, sizeof(payload),
        "{\"gateway_id\":\"%s\",\"online\":true,\"last_seen\":%lu,"
        "\"receiver\":\"%s\",\"antenna\":\"%s\",",
        jsonstr(gwid, jgw, sizeof(jgw)),
        (unsigned long)time(NULL),
        jsonstr("SX1276/78 FSK", jrx, sizeof(jrx)),
        jsonstr(antenna, jant, sizeof(jant)));

    if (!isnan(lat) && !isnan(lon))
        n += snprintf(payload + n, sizeof(payload) - n, "\"lat\":%.5f,\"lon\":%.5f,", lat, lon);

    snprintf(payload + n, sizeof(payload) - n,
        "\"total_frames\":%lu,\"active_sondes\":%d,\"hardware\":\"%s\","
        "\"active\":%lu,\"version\":\"%s\"}",
        totalFrames, activeSondes,
        jsonstr(hardwareName(sonde.config.board, sonde.fingerprint, fingerprintValue, fingerprintText), jhw, sizeof(jhw)),
        (unsigned long)(millis() / 1000),
        jsonstr(version, jver, sizeof(jver)));

    char topic[160];
    buildTopic(topic, sizeof(topic), "status");
    Serial.printf("[MQTT] %s %s\n", topic, payload);
    mqttClient.publish(topic, 1, 1, payload);
}

void MQTT::publishPacket(SondeInfo *si)
{
    const char *gwid = gatewayId();
    SondeData *s = &(si->d);
    mqttClient.connect(); // ensure we've got connection
    this->username = gwid;	

    char payload[1024];
    payload[0] = 0;   /* RS92 and MP3H never set batteryVoltage, so the guard below
                         can be false and the buffer would stay uninitialised */
	
	if ( !isnan(si->freq) && !isnan(s->lat)  && !isnan(s->lon)  && !isnan(s->alt)  && !isnan(s->vs)  && !isnan(s->hs)  && !isnan(s->dir)  && !isnan(s->sats)  && !isnan(s->time)  && !isnan(s->frame)  && !isnan(s->launchKT)  && !isnan(s->burstKT)   && !isnan(s->batteryVoltage)) {

    snprintf(payload, 1024, "{"
        "\"gw\": \"%s\","
        "\"active\": %d,"
        "\"freq\": %.2f,"
        "\"type\": \"%s\","
        "\"id\": \"%s\","
        "\"ser\": \"%s\","
        "\"validId\": %d,"
        "\"launchsite\": \"%s\","
        "\"lat\": %.5f,"
        "\"lon\": %.5f,"
        "\"alt\": %.1f,"
        //"\"vs\": %.1f,"
        "\"vvel\": %.1f,"		
        //"\"hs\": %.1f,"
        "\"speed\": %.1f,"		
        "\"dir\": %.1f,"
        "\"sats\": %d,"
        "\"validPos\": %d,"
        "\"time\": %u,"
        "\"ms\": %u,"		/* milliseconds of time (upstream #595); time stays whole seconds */
        "\"frame\": %u,"
        "\"validTime\": %d,"
        "\"rssi\": %.1f,"
        "\"afc\": %d,"
        //"\"rxStat\": \"%s\","
        //"\"rxStart\": %u,"
        //"\"norxStart\": %u,"
        //"\"viewStart\": %u,"
        //"\"lastState\": %d,"
        "\"launchKT\": %d,"
        "\"burstKT\": %d",
        //"\"countKT\": %d,"
        //"\"crefKT\": %d",
		gwid,
        (int)si->active,
        si->freq,
        sondeTypeName(sonde.realType(si)),
        s->id,
        s->ser,
        (int)s->validID,
        si->launchsite,
        s->lat,
        s->lon,
        s->alt,
        s->vs,
        s->hs,
        s->dir,
        s->sats,
        s->validPos,
        s->time,
        (unsigned)s->ms,
        s->frame,
        (int)s->validTime,
        si->rssi / -2.0,   /* raw reading is -2 x dBm */
        si->afc,
        //si->rxStat,
        //si->rxStart,
        //si->norxStart,
        //si->viewStart,
        //si->lastState,
        s->launchKT,
        s->burstKT
        //s->countKT,
        //s->crefKT
		);
	}
    if ( !isnan( s->temperature ) ) {
        //snprintf(payload, 1024, "%s%s%.1f", payload, ",\"temp\": ", s->temperature );
        snprintf(payload + strlen(payload), sizeof(payload) - strlen(payload), "%s%.1f", ",\"tmp\": ", s->temperature );		
    }
    if ( !isnan( s->relativeHumidity ) ) {
        //snprintf(payload, 1024, "%s%s%.1f", payload, ",\"humidity\": ", s->relativeHumidity );
        snprintf(payload + strlen(payload), sizeof(payload) - strlen(payload), "%s%.1f", ",\"hum\": ", s->relativeHumidity );		
    }
    if ( !isnan( s->pressure ) ) {
        //snprintf(payload, 1024, "%s%s%.1f", payload, ",\"pressure\": ", s->pressure );
        snprintf(payload + strlen(payload), sizeof(payload) - strlen(payload), "%s%.1f", ",\"pres\": ", s->pressure );		
    }
    if ( !isnan( s->batteryVoltage ) && s->batteryVoltage > 0 ) {
        //snprintf(payload, 1024, "%s%s%.1f", payload, ",\"batt\": ", s->batteryVoltage );
        snprintf(payload + strlen(payload), sizeof(payload) - strlen(payload), "%s%.1f", ",\"batt\": ", s->batteryVoltage );		
    }
    char subtype[11];
    if ( TYPE_IS_DFM(si->type) && si->d.subtype > 0 && (si->d.subtype & 0xF) != DFM_UNK ) {
        snprintf(payload + strlen(payload), 1024 - strlen(payload),
                 ",\"subtype\": \"%s\"", dfmSubtypeLong[si->d.subtype & 0xF]);
    }
    if ( RS41::getSubtype( subtype, 11, si) == 0 ) {
        //snprintf(payload, 1024, "%s%s%s%s", payload, ",\"subtype\": \"", subtype, "\"" );
        snprintf(payload + strlen(payload), sizeof(payload) - strlen(payload), "%s%s%s", ",\"subtype\": \"", subtype, "\"" );		
    }
    snprintf(payload + strlen(payload), sizeof(payload) - strlen(payload), "%s", "}" ); // terminate payload string

    char topic[160];
    buildTopic(topic, sizeof(topic), "data");
    mqttClient.publish(topic, 1, 1, payload);
}

void MQTT::publishAwtrix(SondeInfo *si, const char *username, const char *iot_prefix)
{
    SondeData *s = &(si->d);
    mqttClient.connect(); // ensure we've got connection
    this->username = username;
    this->iot_prefix = iot_prefix;	

    char payload[1024];
	this->holdmsg = "false";
	

	/*  Sample MQTT to AWTRIX publish notification
		{"name": "OpenWX",
		"duration": 10, 
		"icon": 46475,
		"text": [ 
			{ "t": "OpenWX Alarm T1320233 : ","c": "FF0000"}, 
			{ "t": "405.70MHz Bergen ","c": "00FF00"}, 
			{ "t": "52.6108 10.2830 ","c": "0000FF"}, 
			{ "t": " Alt:86.8m Vs:0.2m/s","c": "FFFF00"}
			],
			"pushIcon": 1,
			"repeat": 2}
	*/
	this->icon = 46475;
	if (sonde.config.iot.iconid != 0) this->icon = sonde.config.iot.iconid;
	this->pushIcon = sonde.config.iot.iconmode;
	this->repeat   = sonde.config.iot.repeat;
	
	if (sonde.config.iot.hold != 0) holdmsg = "true";
	
	this->color1   = "#FF0000";
	this->color2   = "#00FF00";
	this->color3   = "#0000FF";
	this->color4   = "#FFFF00";
	this->color5   = "#FFFFFF";	

    //snprintf(payload, 1024, "{\"name\": \"OpenWX\", \"hold\":true, \"icon\": \"%lu\"," "\"text\": [ {", icon);
    // -> tested & ok! snprintf(payload, 1024, "{\"name\": \"OpenWX\", \"duration\": 10, \"icon\": %lu," "\"text\": [ {", icon);	
	snprintf(payload, 1024, "{\"name\": \"OpenWX\", \"hold\":%s, \"stack\":false, \"icon\": %lu," "\"text\": [ {", holdmsg, icon);	
	
	
	//if ((username != "") && (s->alt < sonde.config.iot.alt)) {
	if (username != "") {	
		if( !isnan(s->lat) && !isnan(s->lon) && s->alt > 15000 ) {
			snprintf(payload + strlen(payload), sizeof(payload) - strlen(payload), " \"t\": \"OpenWX Info %s : \",\"c\": \"%s\"}, {", s->id, color5);	
			snprintf(payload + strlen(payload), sizeof(payload) - strlen(payload), " \"t\": \"%.2fMHz \",\"c\": \"%s\"}, {", si->freq, color2);
			snprintf(payload + strlen(payload), sizeof(payload) - strlen(payload), " \"t\": \"%.2f %.2f \",\"c\": \"%s\"}, {", s->lat, s->lon, color3);
			snprintf(payload + strlen(payload), sizeof(payload) - strlen(payload), " \"t\": \" Alt:%.0fm Vs:%.1fm/s\",\"c\": \"%s\"}", s->alt, s->vs, color4);
		
		} else if( !isnan(s->lat) && !isnan(s->lon) && s->alt > 10000 ) {
			snprintf(payload + strlen(payload), sizeof(payload) - strlen(payload), " \"t\": \"OpenWX Info %s : \",\"c\": \"%s\"}, {", s->id, color5);		
			snprintf(payload + strlen(payload), sizeof(payload) - strlen(payload), " \"t\": \"%.2fMHz %s \",\"c\": \"%s\"}, {", si->freq, si->launchsite, color2);	
			snprintf(payload + strlen(payload), sizeof(payload) - strlen(payload), " \"t\": \"%.3f %.3f \",\"c\": \"%s\"}, {", s->lat, s->lon, color3);
			snprintf(payload + strlen(payload), sizeof(payload) - strlen(payload), " \"t\": \" Alt:%.0fm Vs:%.1fm/s\",\"c\": \"%s\"}", s->alt, s->vs, color4);
		
		} else if( !isnan(s->lat) && !isnan(s->lon) && s->alt > 5000 ) {
			snprintf(payload + strlen(payload), sizeof(payload) - strlen(payload), " \"t\": \"OpenWX Info %s : \",\"c\": \"%s\"}, {", s->id, color4);	
			snprintf(payload + strlen(payload), sizeof(payload) - strlen(payload), " \"t\": \"%.2fMHz %s \",\"c\": \"%s\"}, {", si->freq, si->launchsite, color2);	
			snprintf(payload + strlen(payload), sizeof(payload) - strlen(payload), " \"t\": \"%.4f %.4f \",\"c\": \"%s\"}, {", s->lat, s->lon, color3);
			snprintf(payload + strlen(payload), sizeof(payload) - strlen(payload), " \"t\": \" Alt:%.0fm Vs:%.1fm/s\",\"c\": \"%s\"}", s->alt, s->vs, color4);
			
		} else if( !isnan(s->lat) && !isnan(s->lon) && s->alt > sonde.config.iot.alarm_alt ) {
			snprintf(payload + strlen(payload), sizeof(payload) - strlen(payload), " \"t\": \"OpenWX Info %s : \",\"c\": \"%s\"}, {", s->id, color4);	
			snprintf(payload + strlen(payload), sizeof(payload) - strlen(payload), " \"t\": \"%.2fMHz %s \",\"c\": \"%s\"}, {", si->freq, si->launchsite, color2);	
			snprintf(payload + strlen(payload), sizeof(payload) - strlen(payload), " \"t\": \"%.4f %.4f \",\"c\": \"%s\"}, {", s->lat, s->lon, color3);
			snprintf(payload + strlen(payload), sizeof(payload) - strlen(payload), " \"t\": \" Alt:%.1fm Vs:%.1fm/s\",\"c\": \"%s\"}", s->alt, s->vs, color4);
		
		} else if( !isnan(s->lat) && !isnan(s->lon) && (s->alt < sonde.config.iot.alarm_alt) && (s->vs < 0)) {
			snprintf(payload + strlen(payload), sizeof(payload) - strlen(payload), " \"t\": \"OpenWX Alarm %s : \",\"c\": \"%s\"}, {", s->id, color1);
			snprintf(payload + strlen(payload), sizeof(payload) - strlen(payload), " \"t\": \"%.2fMHz %s \",\"c\": \"%s\"}, {", si->freq, si->launchsite, color2);	
			snprintf(payload + strlen(payload), sizeof(payload) - strlen(payload), " \"t\": \"%.5f %.5f \",\"c\": \"%s\"}, {", s->lat, s->lon, color3);
			snprintf(payload + strlen(payload), sizeof(payload) - strlen(payload), " \"t\": \" Alt:%.2fm Vs:%.1fm/s\",\"c\": \"%s\"}", s->alt, s->vs, color4);		
		} 	
	}
	
	/*
	if( (s->alt < sonde.config.iot.alt)) {	
		snprintf(payload + strlen(payload), sizeof(payload) - strlen(payload), " \"t\": \" Alt:%.1fm Vs:%.1fm/s\",\"c\": \"%s\"}", s->alt, s->vs, color4);
	}
	*/

	// AWTRIX satinize and terminate the API params
    snprintf(payload + strlen(payload), sizeof(payload) - strlen(payload), "%s", "]" ); // terminate text array string		
    snprintf(payload + strlen(payload), sizeof(payload) - strlen(payload), "%s%d", ",\"pushIcon\": ",pushIcon);		
    snprintf(payload + strlen(payload), sizeof(payload) - strlen(payload), "%s%d", ",\"repeat\": ",repeat);		
    snprintf(payload + strlen(payload), sizeof(payload) - strlen(payload), "%s", "}" ); // terminate payload string	

    char topic[256];
    snprintf(topic, 256, "%s%s", this->iot_prefix, "notify");
    mqttClient.publish(topic, 1, 1, payload);
}