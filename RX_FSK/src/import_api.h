#ifndef IMPORT_API_H
#define IMPORT_API_H
/* Automated channel import from an external sonde API.
 *
 * Supported servers (all expose the same /sondes?lat=&lon=&distance=&last=
 * endpoint and the same JSON reply):
 *   api.opnwx.de           OpenWX
 *   api.v2.sondehub.org    SondeHub v2
 *   api.wettersonde.net    Wettersonde
 *
 * The reply is parsed as a character stream, so a large answer never has to
 * be buffered in RAM.
 */

#include <WiFi.h>

enum ImportState { START, BEFOREID, COPYID, AFTERID, BEFOREKEY, COPYKEY, AFTERKEY, SKIPVAL, BEFORENUMVAL, COPYNUMVAL, BEFORESTRINGVAL, COPYSTRINGVAL, AFTERPAYLOAD, ENDORNEXT, ENDREACHED };

/* The hosts offered in the web UI; index 0 is the default. */
#define IMPORT_API_HOSTS { "api.opnwx.de", "api.v2.sondehub.org", "api.wettersonde.net" }

class ImportAPI {
public:
	/* Ask the configured server for sondes near lat/lon.
	 * lat/lon in degrees, dist in km, time in minutes.
	 * return 0: request sent; 1: failure */
	static int sendRequest(WiFiClient *client, float lat, float lon, int dist, int time);

	/* Asynchronous I/O: consume whatever has arrived.
	 * return 0: ok, need more data; 1: finished or failure, close connection */
	static int handleReply(WiFiClient *client);

	/* Short tag for the configured server, used as launchsite prefix. */
	static const char *hostTag();

private:
	static int stringToStype(const char *type);
	static void setLabel(int idx, char *id, float lat, float lon);
	static void usekeyvalue();
	static int handleChar(char c);

	/* add one entry on an available slot at or after ppos */
	static void populate(char *id, float lat, float lon, float freq, const char *type);
	static void cleanup();
};

#endif
