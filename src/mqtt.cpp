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

	/*snprintf(payload, 1024, "%lu,", millis()); */

    /*snprintf(payload, 1024, "{\"uptime\": ", "%lu,%s%s", millis(), 
        "\"user\": \"%s\",", username );*/
    
    snprintf(payload, 1024, "{\"uptime\": %lu,"
        "\"user\": \"%s\"",
		millis(), 		
		username );
	
	if ( !isnan( rxlat ) ) {
        snprintf(payload, 1024, "%s%s%.5f", payload, ",\"rxlat\": ",rxlat);		
    }
    if ( !isnan( rxlon ) ) {
        snprintf(payload, 1024, "%s%s%.5f", payload, ",\"rxlon\": ",rxlon);		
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
	
	if ( !isnan(si->freq) && !isnan(s->lat)  && !isnan(s->lon)  && !isnan(s->alt)  && !isnan(s->vs)  && !isnan(s->hs)  && !isnan(s->dir)  && !isnan(s->sats)  && !isnan(s->time)  && !isnan(s->frame)  && !isnan(s->launchKT)  && !isnan(s->burstKT) ) {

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
    if ( !isnan( s->batteryVoltage && s->batteryVoltage > 0 ) ) {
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
