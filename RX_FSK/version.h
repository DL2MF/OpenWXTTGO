#if FEATURE_OPENWX       // OpenWX version
  const char *version_name = "OpenWXTTGO";
  /* Release number vMAJOR.MINOR.BUILD; count BUILD up with every release. */
  const char *version_short = "3.1.005";
  const char *version_id = "v3.1.005";
  const char *map_name = "OpenWX";  
  extern const int SPIFFS_MAJOR=2;
  extern const int SPIFFS_MINOR=60;
#else                   // DL9RDZ version
  const char *version_name = "rdzTTGOsonde";
  const char *version_short = "devel20230829";
  const char *version_id = "devel20230829";
  const char *map_name = "Map";    

  extern const int SPIFFS_MAJOR=2;
  extern const int SPIFFS_MINOR=17;
#endif
