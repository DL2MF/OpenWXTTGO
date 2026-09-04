#ifndef MQTT_h
#define MQTT_h

#include <WiFi.h>
#include <AsyncMqttClient.h>
#include "Sonde.h"
#include "RS41.h"

class MQTT
{
public:
    WiFiClient mqttWifiClient;
    AsyncMqttClient mqttClient;
    TimerHandle_t mqttReconnectTimer;
    IPAddress ip;
    uint16_t port;
    const char *username;
    const char *password;
    const char *prefix;
    const char *iot_prefix;	
    double rxlat;
    double rxlon;
	int MQTT_VER;	
	int MQTT_SUB;
	const char *MQTT_SWID;
	int icon;
	int pushIcon;
	int repeat;
	int hold;
	const char *holdmsg;
    double lat1;
    double lon1;
    double lat2;
    double lon2;
    int info_alt;
    int alarm_alt;	
	const char *color1;
	const char *color2;
	const char *color3;
	const char *color4;
	const char *color5;	

    void init(const char *host, uint16_t port, const char *id, const char *username, const char *password, const char *prefix);
    void publishPacket(SondeInfo *s);
    void publishAwtrix(SondeInfo *s, const char *username, const char *iot_prefix);	
    /* Gateway heartbeat in the OpenWXSDR status format, on <prefix>status. */
    void publishStatus();

    /* Gateway id used in the payloads and in the topic: the station callsign
     * from the Station tab, so the topic tree and the payload always agree. */
    const char *gatewayId();
private:
    /* <prefix><callsign>/<leaf>, with the separators inserted here. */
    void buildTopic(char *buf, size_t len, const char *leaf);
    void connectToMqtt();
};

#endif
