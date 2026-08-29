#include <Arduino.h>
#include "mqtt.h"
#include <WiFi.h>
#include <AsyncMqttClient.h>
#include <ESPmDNS.h>
#include "RS41.h"

TimerHandle_t mqttReconnectTimer;

void mqttCallback(char* topic, byte* payload, unsigned int length) {
  Serial.print("Message arrived [");
  Serial.print(topic);
  Serial.print("] ");
  for (int i=0;i<length;i++) {
    Serial.print((char)payload[i]);
  }
  Serial.println();
}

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

void MQTT::connectToMqtt() {
  Serial.println("Connecting to MQTT...");
  mqttClient.connect();
}

void MQTT::publishUptime(const char *username, double rxlat, double rxlon, int MQTT_VER, int MQTT_SUB, const char *MQTT_SWID)
{
    mqttClient.connect(); // ensure we've got connection

    this->username = username;
	this->rxlat = rxlat;
	this->rxlon = rxlon;
	this->MQTT_VER = MQTT_VER;
	this->MQTT_SUB = MQTT_SUB;
	this->MQTT_SWID = MQTT_SWID;	


    Serial.println("[MQTT] writing");
    char payload[1024];

    snprintf(payload, 1024, "{\"uptime\": %lu,"
        "\"user\": \"%s\"",
		millis(), 		
		username );
	
	if( !isnan(sonde.config.rxlat) && !isnan(sonde.config.rxlon) ) {
        snprintf(payload, 1024, "%s,\"rxlat\": %.5f,\"rxlon\": %.5f", payload, sonde.config.rxlat, sonde.config.rxlon);
    }
	
	if ( !isnan( MQTT_VER ) ) {
        snprintf(payload, 1024, "%s%s%d", payload, ",\"VER\": ",MQTT_VER);		
    }
    if ( !isnan( MQTT_SUB ) ) {
        snprintf(payload, 1024, "%s%s%d", payload, ",\"SUB\": ",MQTT_SUB);		
    }	
	
	snprintf(payload, 1024, "%s%s\"%s\"", payload, ",\"SW\": ",MQTT_SWID);		
	
    snprintf(payload, 1024, "%s%s", payload, "}" ); // terminate payload string	

    char topic[128];
    snprintf(topic, 128, "%s%s", this->prefix, "uptime");
    mqttClient.publish(topic, 1, 1, payload);
	
}

void MQTT::publishPacket(SondeInfo *si, const char *username)
{
    SondeData *s = &(si->d);
    mqttClient.connect(); // ensure we've got connection
    this->username = username;	

    char payload[1024];
	
	if ( !isnan(si->freq) && !isnan(s->lat)  && !isnan(s->lon)  && !isnan(s->alt)  && !isnan(s->vs)  && !isnan(s->hs)  && !isnan(s->dir)  && !isnan(s->sats)  && !isnan(s->time)  && !isnan(s->frame)  && !isnan(s->launchKT)  && !isnan(s->burstKT)   && !isnan(s->batteryVoltage)) {

    snprintf(payload, 1024, "{"
        "\"gw\": \"%s\","
        "\"active\": %d,"
        "\"freq\": %.2f,"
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
        "\"frame\": %u,"
        "\"validTime\": %d,"
        "\"rssi\": %d,"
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
		username,
        (int)si->active,
        si->freq,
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
        s->frame,
        (int)s->validTime,
        si->rssi,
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
        snprintf(payload, 1024, "%s%s%.1f", payload, ",\"tmp\": ", s->temperature );		
    }
    if ( !isnan( s->relativeHumidity ) ) {
        //snprintf(payload, 1024, "%s%s%.1f", payload, ",\"humidity\": ", s->relativeHumidity );
        snprintf(payload, 1024, "%s%s%.1f", payload, ",\"hum\": ", s->relativeHumidity );		
    }
    if ( !isnan( s->pressure ) ) {
        //snprintf(payload, 1024, "%s%s%.1f", payload, ",\"pressure\": ", s->pressure );
        snprintf(payload, 1024, "%s%s%.1f", payload, ",\"pres\": ", s->pressure );		
    }
    if ( !isnan( s->batteryVoltage ) && s->batteryVoltage > 0 ) {
        //snprintf(payload, 1024, "%s%s%.1f", payload, ",\"batt\": ", s->batteryVoltage );
        snprintf(payload, 1024, "%s%s%.1f", payload, ",\"batt\": ", s->batteryVoltage );		
    }
    char subtype[11];
    if ( RS41::getSubtype( subtype, 11, si) == 0 ) {
        //snprintf(payload, 1024, "%s%s%s%s", payload, ",\"subtype\": \"", subtype, "\"" );
        snprintf(payload, 1024, "%s%s%s%s", payload, ",\"subtype\": \"", subtype, "\"" );		
    }
    snprintf(payload, 1024, "%s%s", payload, "}" ); // terminate payload string

    char topic[128];
    //snprintf(topic, 128, "%s%s", this->prefix, "packet");
    snprintf(topic, 128, "%s%s", this->prefix, "data");	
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
			snprintf(payload, 1024, "%s \"t\": \"OpenWX Info %s : \",\"c\": \"%s\"}, {", payload, s->id, color5);	
			snprintf(payload, 1024, "%s \"t\": \"%.2fMHz \",\"c\": \"%s\"}, {", payload, si->freq, color2);
			snprintf(payload, 1024, "%s \"t\": \"%.2f %.2f \",\"c\": \"%s\"}, {", payload, s->lat, s->lon, color3);
			snprintf(payload, 1024, "%s \"t\": \" Alt:%.0fm Vs:%.1fm/s\",\"c\": \"%s\"}", payload, s->alt, s->vs, color4);
		
		} else if( !isnan(s->lat) && !isnan(s->lon) && s->alt > 10000 ) {
			snprintf(payload, 1024, "%s \"t\": \"OpenWX Info %s : \",\"c\": \"%s\"}, {", payload, s->id, color5);		
			snprintf(payload, 1024, "%s \"t\": \"%.2fMHz %s \",\"c\": \"%s\"}, {", payload, si->freq, si->launchsite, color2);	
			snprintf(payload, 1024, "%s \"t\": \"%.3f %.3f \",\"c\": \"%s\"}, {", payload, s->lat, s->lon, color3);
			snprintf(payload, 1024, "%s \"t\": \" Alt:%.0fm Vs:%.1fm/s\",\"c\": \"%s\"}", payload, s->alt, s->vs, color4);
		
		} else if( !isnan(s->lat) && !isnan(s->lon) && s->alt > 5000 ) {
			snprintf(payload, 1024, "%s \"t\": \"OpenWX Info %s : \",\"c\": \"%s\"}, {", payload, s->id, color4);	
			snprintf(payload, 1024, "%s \"t\": \"%.2fMHz %s \",\"c\": \"%s\"}, {", payload, si->freq, si->launchsite, color2);	
			snprintf(payload, 1024, "%s \"t\": \"%.4f %.4f \",\"c\": \"%s\"}, {", payload, s->lat, s->lon, color3);
			snprintf(payload, 1024, "%s \"t\": \" Alt:%.0fm Vs:%.1fm/s\",\"c\": \"%s\"}", payload, s->alt, s->vs, color4);
			
		} else if( !isnan(s->lat) && !isnan(s->lon) && s->alt > sonde.config.iot.alarm_alt ) {
			snprintf(payload, 1024, "%s \"t\": \"OpenWX Info %s : \",\"c\": \"%s\"}, {", payload, s->id, color4);	
			snprintf(payload, 1024, "%s \"t\": \"%.2fMHz %s \",\"c\": \"%s\"}, {", payload, si->freq, si->launchsite, color2);	
			snprintf(payload, 1024, "%s \"t\": \"%.4f %.4f \",\"c\": \"%s\"}, {", payload, s->lat, s->lon, color3);
			snprintf(payload, 1024, "%s \"t\": \" Alt:%.1fm Vs:%.1fm/s\",\"c\": \"%s\"}", payload, s->alt, s->vs, color4);
		
		} else if( !isnan(s->lat) && !isnan(s->lon) && (s->alt < sonde.config.iot.alarm_alt) && (s->vs < 0)) {
			snprintf(payload, 1024, "%s \"t\": \"OpenWX Alarm %s : \",\"c\": \"%s\"}, {", payload, s->id, color1);
			snprintf(payload, 1024, "%s \"t\": \"%.2fMHz %s \",\"c\": \"%s\"}, {", payload, si->freq, si->launchsite, color2);	
			snprintf(payload, 1024, "%s \"t\": \"%.5f %.5f \",\"c\": \"%s\"}, {", payload, s->lat, s->lon, color3);
			snprintf(payload, 1024, "%s \"t\": \" Alt:%.2fm Vs:%.1fm/s\",\"c\": \"%s\"}", payload, s->alt, s->vs, color4);		
		} 	
	}
	
	/*
	if( (s->alt < sonde.config.iot.alt)) {	
		snprintf(payload, 1024, "%s \"t\": \" Alt:%.1fm Vs:%.1fm/s\",\"c\": \"%s\"}", payload, s->alt, s->vs, color4);
	}
	*/

	// AWTRIX satinize and terminate the API params
    snprintf(payload, 1024, "%s%s", payload, "]" ); // terminate text array string		
    snprintf(payload, 1024, "%s%s%d", payload, ",\"pushIcon\": ",pushIcon);		
    snprintf(payload, 1024, "%s%s%d", payload, ",\"repeat\": ",repeat);		
    snprintf(payload, 1024, "%s%s", payload, "}" ); // terminate payload string	

    char topic[256];
    snprintf(topic, 256, "%s%s", this->iot_prefix, "notify");
    mqttClient.publish(topic, 1, 1, payload);
}