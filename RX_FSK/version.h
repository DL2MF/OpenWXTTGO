#if FEATURE_OPENWX       // OpenWX version
  const char *version_name = "OpenWXTTGO";
  const char *version_id = "DL2MF-20260901";
  const char *map_name = "OpenWX";  
  extern const int SPIFFS_MAJOR=2;
  extern const int SPIFFS_MINOR=42;
#else                   // DL9RDZ version
  const char *version_name = "rdzTTGOsonde";
  const char *version_id = "devel20230829";
  const char *map_name = "Map";    

  extern const int SPIFFS_MAJOR=2;
  extern const int SPIFFS_MINOR=17;
#endif
