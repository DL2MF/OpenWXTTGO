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

    /* Gateway id used in the payloads. For an OpenWXSDR style topic prefix
     * ("OPENWXSDR/DL2MF-6/") this is the last path segment, i.e. the same name
     * the topic tree is filed under. For a flat prefix without '/' (the legacy
     * "owx_ttgo:") it falls back to the configured mqtt.id. */
    const char *gatewayId();
private:
    void connectToMqtt();
};

#endif
